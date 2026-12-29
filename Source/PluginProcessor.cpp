#include "PluginProcessor.h"

#if ! ZM_NO_EDITOR
 #include "PluginEditor.h"
#endif

using namespace juce;

ZoneMapperProcessor::ZoneMapperProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true))
{
    formatManager.registerBasicFormats();
    publish();
    startTimerHz (2);
}

ZoneMapperProcessor::~ZoneMapperProcessor()
{
    stopTimer();
    const SpinLock::ScopedLockType l (snapLock);
    for (auto& v : voices) v.snap.reset();
    audioSnap.reset();
}

bool ZoneMapperProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == AudioChannelSet::stereo() || out == AudioChannelSet::mono();
}

void ZoneMapperProcessor::prepareToPlay (double sampleRate, int)
{
    outRate = sampleRate > 0 ? sampleRate : 44100.0;
    for (auto& v : voices)
    {
        v.env.setSampleRate (outRate);
        v.active = false;
    }
}

//==============================================================================
// Samples + snapshots (message thread)
//==============================================================================
bool ZoneMapperProcessor::isAudioFile (const File& f) const
{
    return f.existsAsFile() && formatManager.findFormatForFileExtension (f.getFileExtension()) != nullptr;
}

std::shared_ptr<const SampleData> ZoneMapperProcessor::getSample (const String& path)
{
    if (auto it = sampleCache.find (path); it != sampleCache.end())
        return it->second;

    std::shared_ptr<const SampleData> result;
    std::unique_ptr<AudioFormatReader> reader (formatManager.createReaderFor (File (path)));
    if (reader != nullptr && reader->lengthInSamples > 0 && reader->sampleRate > 0
        && reader->lengthInSamples / reader->sampleRate <= 600.0)
    {
        auto s = std::make_shared<SampleData>();
        const int chans = (int) jmin (2u, reader->numChannels);
        const int len = (int) reader->lengthInSamples;
        s->buffer.setSize (chans, len);
        s->sampleRate = reader->sampleRate;
        reader->read (&s->buffer, 0, len, 0, true, chans > 1);

        constexpr int bins = 800;
        s->peaks.assign (bins, 0.0f);
        for (int b = 0; b < bins; ++b)
        {
            const int s0 = (int) ((int64) b * len / bins);
            const int s1 = jmax (s0 + 1, (int) ((int64) (b + 1) * len / bins));
            float m = 0.0f;
            for (int ch = 0; ch < chans; ++ch)
                m = jmax (m, s->buffer.getMagnitude (ch, s0, jmin (s1, len) - s0));
            s->peaks[(size_t) b] = m;
        }
        result = s;
    }
    sampleCache[path] = result;   // cache misses too, so missing files aren't retried every edit
    return result;
}

void ZoneMapperProcessor::publish()
{
    auto snap = std::make_shared<Snapshot>();
    snap->settings = instrument.settings;
    std::set<String> used;
    for (auto& z : instrument.zones)
    {
        snap->zones.push_back ({ z, getSample (z.path) });
        used.insert (z.path);
    }

    std::shared_ptr<const Snapshot> old;
    {
        const SpinLock::ScopedLockType l (snapLock);
        old = audioSnap;
        audioSnap = snap;
    }
    if (old != nullptr)
        graveyard.push_back (std::move (old));

    // forget cached audio nothing uses any more (voices still playing keep their copy alive)
    for (auto it = sampleCache.begin(); it != sampleCache.end();)
        it = used.count (it->first) ? std::next (it) : sampleCache.erase (it);
}

void ZoneMapperProcessor::timerCallback()
{
    // Free old snapshots once no voice holds them (never on the audio thread)
    graveyard.erase (std::remove_if (graveyard.begin(), graveyard.end(),
                                     [] (const std::shared_ptr<const Snapshot>& s) { return s.use_count() == 1; }),
                     graveyard.end());
}

void ZoneMapperProcessor::edit (const std::function<void (Instrument&)>& change, bool undoable)
{
    if (undoable) pushUndoPoint();
    change (instrument);
    publish();
    sendChangeMessage();
}

void ZoneMapperProcessor::pushUndoPoint()
{
    undoStack.push_back (instrument.toTree());
    if (undoStack.size() > 200) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void ZoneMapperProcessor::undo()
{
    if (undoStack.empty()) return;
    redoStack.push_back (instrument.toTree());
    instrument = Instrument::fromTree (undoStack.back());
    undoStack.pop_back();
    publish();
    sendChangeMessage();
}

void ZoneMapperProcessor::redo()
{
    if (redoStack.empty()) return;
    undoStack.push_back (instrument.toTree());
    instrument = Instrument::fromTree (redoStack.back());
    redoStack.pop_back();
    publish();
    sendChangeMessage();
}

void ZoneMapperProcessor::newInstrument()
{
    pushUndoPoint();
    instrument = Instrument();
    projectFile = File();
    publish();
    sendChangeMessage();
}

String ZoneMapperProcessor::loadProject (const File& f)
{
    auto xml = parseXML (f);
    if (xml == nullptr || ! xml->hasTagName ("ZoneMapperInstrument"))
        return "That isn't a Zone Mapper instrument file.";
    pushUndoPoint();
    instrument = Instrument::fromTree (ValueTree::fromXml (*xml), f);
    projectFile = f;
    publish();
    sendChangeMessage();
    return {};
}

String ZoneMapperProcessor::saveProject (const File& f)
{
    instrument.name = f.getFileNameWithoutExtension();
    auto xml = instrument.toTree (f).createXml();
    if (xml == nullptr || ! xml->writeTo (f))
        return "Couldn't save " + f.getFullPathName();
    projectFile = f;
    sendChangeMessage();
    return {};
}

//==============================================================================
// Audio thread
//==============================================================================
void ZoneMapperProcessor::startNote (int note, int velocity)
{
    std::shared_ptr<const Snapshot> snap;
    {
        const SpinLock::ScopedTryLockType l (snapLock);
        if (! l.isLocked()) return;
        snap = audioSnap;
    }
    if (snap == nullptr) return;

    // Zones under this key + velocity, and which round-robin slots they use
    int candidates[64]; int numCand = 0;
    int slots[64]; int numSlots = 0;
    for (int i = 0; i < (int) snap->zones.size() && numCand < 64; ++i)
    {
        const auto& zr = snap->zones[(size_t) i];
        if (zr.sample == nullptr || ! zr.zone.covers (note, velocity)) continue;
        candidates[numCand++] = i;
        bool seen = false;
        for (int k = 0; k < numSlots; ++k) seen |= slots[k] == zr.zone.rr;
        if (! seen && numSlots < 64) slots[numSlots++] = zr.zone.rr;
    }
    if (numCand == 0) return;

    std::sort (slots, slots + numSlots);
    int slot = slots[0];
    if (numSlots > 1)
    {
        if (snap->settings.rrMode == 1)   // random, never the same one twice in a row
        {
            int pick = random.nextInt (numSlots);
            if (slots[pick] == lastRandom[(size_t) note]) pick = (pick + 1 + random.nextInt (numSlots - 1)) % numSlots;
            slot = slots[pick];
            lastRandom[(size_t) note] = slot;
        }
        else
        {
            slot = slots[rrPosition[(size_t) note] % numSlots];
            rrPosition[(size_t) note] = (rrPosition[(size_t) note] + 1) % numSlots;
        }
    }

    const auto& st = snap->settings;
    const float vel01 = velocity / 127.0f;
    const float velGain = (1.0f - st.velocitySens) + st.velocitySens * std::pow (vel01, 1.6f);
    const float master = Decibels::decibelsToGain (st.volumeDb);

    for (int c = 0; c < numCand; ++c)
    {
        const auto& zr = snap->zones[(size_t) candidates[c]];
        const auto& z = zr.zone;
        if (z.rr != slot) continue;

        // find a voice: free, else the oldest released, else the oldest
        Voice* v = nullptr;
        for (auto& cand : voices) if (! cand.active) { v = &cand; break; }
        if (v == nullptr)
            for (auto& cand : voices)
                if (! cand.held && (v == nullptr || cand.age < v->age)) v = &cand;
        if (v == nullptr)
            for (auto& cand : voices)
                if (v == nullptr || cand.age < v->age) v = &cand;

        const auto& b = zr.sample->buffer;
        const double len = b.getNumSamples();
        v->active = true;
        v->note = note;
        v->snap = snap;
        v->zoneIndex = candidates[c];
        v->pos = jlimit (0.0, len - 2.0, z.start * len);
        v->endPos = jlimit (v->pos + 1.0, len - 1.0, z.end * len);
        v->loop = z.loop && ! z.oneShot;
        v->loopStart = jlimit (0.0, len - 2.0, z.loopStart * len);
        v->loopEnd = jlimit (v->loopStart + 16.0, len - 1.0, z.loopEnd * len);
        if (v->loopEnd - v->loopStart < 16.0) v->loop = false;
        v->oneShot = z.oneShot;
        v->held = true;
        v->sustained = false;
        v->age = ++voiceCounter;
        v->fadeIn = 0.0f;
        const double semis = (note - z.root) + z.tuneCents / 100.0 + bendSemis;
        v->ratio = std::pow (2.0, semis / 12.0) * (zr.sample->sampleRate / outRate);

        const float g = Decibels::decibelsToGain (z.gainDb) * velGain * master;
        const float p = (jlimit (-1.0f, 1.0f, z.pan) + 1.0f) * MathConstants<float>::pi * 0.25f;
        v->gainL = g * std::cos (p) * MathConstants<float>::sqrt2;
        v->gainR = g * std::sin (p) * MathConstants<float>::sqrt2;

        ADSR::Parameters ep;
        ep.attack = st.attackMs / 1000.0f;
        ep.decay = st.decayMs / 1000.0f;
        ep.sustain = st.sustain;
        ep.release = st.releaseMs / 1000.0f;
        v->env.setSampleRate (outRate);
        v->env.setParameters (ep);
        v->env.reset();
        v->env.noteOn();

        if (candidates[c] < kMaxZoneHits)
            zoneHits[(size_t) candidates[c]].fetch_add (1, std::memory_order_relaxed);
    }
}

void ZoneMapperProcessor::stopNote (int note)
{
    for (auto& v : voices)
    {
        if (! v.active || v.note != note || ! v.held) continue;
        v.held = false;
        if (v.oneShot) continue;
        if (sustainPedal) v.sustained = true;
        else v.env.noteOff();
    }
}

static inline float hermite (const float* d, int size, double pos) noexcept
{
    const int i = (int) pos;
    const float t = (float) (pos - i);
    auto at = [d, size] (int k) { return d[jlimit (0, size - 1, k)]; };
    const float y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

void ZoneMapperProcessor::renderVoices (AudioBuffer<float>& out, int start, int num)
{
    float* L = out.getWritePointer (0);
    float* R = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;

    for (auto& v : voices)
    {
        if (! v.active) continue;
        const auto& zr = v.snap->zones[(size_t) v.zoneIndex];
        const auto& b = zr.sample->buffer;
        const int len = b.getNumSamples();
        const float* sL = b.getReadPointer (0);
        const float* sR = b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0);
        const bool stereo = b.getNumChannels() > 1;
        const float fadeStep = 1.0f / 64.0f;   // tiny fade-in avoids clicks on mid-sample starts

        for (int i = 0; i < num; ++i)
        {
            if (v.loop && v.pos >= v.loopEnd)
                v.pos -= (v.loopEnd - v.loopStart);
            if (! v.loop && v.pos >= v.endPos)
            {
                v.active = false;
                break;
            }
            const float e = v.env.getNextSample() * v.fadeIn;
            v.fadeIn = jmin (1.0f, v.fadeIn + fadeStep);
            const float l = hermite (sL, len, v.pos);
            const float r = stereo ? hermite (sR, len, v.pos) : l;
            if (R != nullptr)
            {
                L[start + i] += l * v.gainL * e;
                R[start + i] += r * v.gainR * e;
            }
            else
                L[start + i] += 0.5f * (l * v.gainL + r * v.gainR) * e;

            v.pos += v.ratio;
            if (! v.env.isActive()) { v.active = false; break; }
        }
        if (! v.active)
            v.snap.reset();   // the graveyard still holds old snapshots, so nothing is freed here
    }
}

void ZoneMapperProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    buffer.clear();
    const int n = buffer.getNumSamples();
    keyboardState.processNextMidiBuffer (midi, 0, n, true);   // adds on-screen keyboard notes

    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = jlimit (0, n, meta.samplePosition);
        if (at > pos) { renderVoices (buffer, pos, at - pos); pos = at; }

        const auto m = meta.getMessage();
        if (m.isNoteOn())
            startNote (m.getNoteNumber(), m.getVelocity());
        else if (m.isNoteOff())
            stopNote (m.getNoteNumber());
        else if (m.isSustainPedalOn())
            sustainPedal = true;
        else if (m.isSustainPedalOff())
        {
            sustainPedal = false;
            for (auto& v : voices)
                if (v.active && v.sustained) { v.sustained = false; v.env.noteOff(); }
        }
        else if (m.isPitchWheel())
            bendSemis = (m.getPitchWheelValue() - 8192) / 8192.0 * 2.0;
        else if (m.isAllNotesOff() || m.isAllSoundOff())
            for (auto& v : voices) if (v.active) v.env.noteOff();
    }
    if (pos < n) renderVoices (buffer, pos, n - pos);
}

//==============================================================================
void ZoneMapperProcessor::getStateInformation (MemoryBlock& dest)
{
    auto t = instrument.toTree();
    t.setProperty ("projectFile", projectFile.getFullPathName(), nullptr);
    if (auto xml = t.createXml())
        copyXmlToBinary (*xml, dest);
}

void ZoneMapperProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("ZoneMapperInstrument")) return;
    auto t = ValueTree::fromXml (*xml);
    const auto proj = t.getProperty ("projectFile").toString();
    projectFile = proj.isNotEmpty() ? File (proj) : File();
    instrument = Instrument::fromTree (t, projectFile);
    publish();
    sendChangeMessage();
}

bool ZoneMapperProcessor::hasEditor() const
{
   #if ZM_NO_EDITOR
    return false;
   #else
    return true;
   #endif
}

AudioProcessorEditor* ZoneMapperProcessor::createEditor()
{
   #if ZM_NO_EDITOR
    return nullptr;
   #else
    return new ZoneMapperEditor (*this);
   #endif
}

#if ! ZM_NO_EDITOR
AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ZoneMapperProcessor();
}
#endif
