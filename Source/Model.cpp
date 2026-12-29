#include "Model.h"

using namespace juce;

//==============================================================================
// Note names (C3 = 60)
//==============================================================================
static const char* kNoteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

String noteName (int n)
{
    n = jlimit (0, 127, n);
    return String (kNoteNames[n % 12]) + String (n / 12 - 2);
}

/** Parses a note name at the start of s. Returns note or -1; sets consumed. */
static int parseNotePrefix (const String& s, int& consumed)
{
    consumed = 0;
    if (s.isEmpty()) return -1;
    static const int pcs[] = { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G
    const juce_wchar c = CharacterFunctions::toUpperCase (s[0]);
    if (c < 'A' || c > 'G') return -1;
    int pc = pcs[c - 'A'];
    int i = 1;
    if (s[i] == '#' || s[i] == 's' || s[i] == 'S')
    {
        // "s" for sharp only if followed by an octave ("Cs3")
        if (s[i] == '#' || CharacterFunctions::isDigit (s[i + 1]) || s[i + 1] == '-') { ++pc; ++i; }
    }
    else if (s[i] == 'b' && (CharacterFunctions::isDigit (s[i + 1]) || s[i + 1] == '-'))
    {
        --pc; ++i;
    }
    bool neg = false;
    if (s[i] == '-' && CharacterFunctions::isDigit (s[i + 1])) { neg = true; ++i; }
    if (! CharacterFunctions::isDigit (s[i])) return -1;
    int oct = 0, digits = 0;
    while (CharacterFunctions::isDigit (s[i]) && digits < 2) { oct = oct * 10 + (s[i] - '0'); ++i; ++digits; }
    if (CharacterFunctions::isDigit (s[i])) return -1; // 3+ digit numbers aren't octaves
    if (neg) oct = -oct;
    const int note = (oct + 2) * 12 + pc;
    if (note < 0 || note > 127) return -1;
    consumed = i;
    return note;
}

int parseNoteName (const String& text)
{
    const auto s = text.trim();
    if (s.containsOnly ("0123456789") && s.isNotEmpty())
    {
        const int v = s.getIntValue();
        return (v >= 0 && v <= 127) ? v : -1;
    }
    int used = 0;
    const int n = parseNotePrefix (s, used);
    return (n >= 0 && used == s.length()) ? n : -1;
}

int noteFromFileName (const String& stem)
{
    StringArray tokens;
    tokens.addTokens (stem, " _.()[]{},", "");
    tokens.removeEmptyStrings();
    // Split "Piano-C3" style too, but keep "C-1"
    StringArray parts;
    for (auto& t : tokens)
    {
        StringArray sub;
        sub.addTokens (t, "-", "");
        for (int i = 0; i < sub.size(); ++i)
        {
            // re-join a negative octave: "C" + "1" from "C-1"
            if (i + 1 < sub.size() && sub[i].length() <= 2 && CharacterFunctions::isLetter (sub[i][0])
                && sub[i + 1].containsOnly ("0123456789") && sub[i + 1].length() == 1)
            {
                parts.add (sub[i] + "-" + sub[i + 1]);
                ++i;
            }
            else
                parts.add (sub[i]);
        }
    }
    parts.removeEmptyStrings();

    for (int i = parts.size(); --i >= 0;)
    {
        int used = 0;
        const int n = parseNotePrefix (parts[i], used);
        if (n < 0) continue;
        const auto rest = parts[i].substring (used);
        // accept "C3", "C3v2", "C3_..." but not words like "Bass"
        if (rest.isEmpty() || ! CharacterFunctions::isLetter (rest[0]) || rest.startsWithIgnoreCase ("v")
            || rest.startsWithIgnoreCase ("rr"))
            return n;
    }
    return -1;
}

//==============================================================================
// Serialisation
//==============================================================================
ValueTree Zone::toTree() const
{
    ValueTree t ("Zone");
    t.setProperty ("id", id, nullptr);
    t.setProperty ("path", path, nullptr);
    t.setProperty ("name", name, nullptr);
    t.setProperty ("root", root, nullptr);
    t.setProperty ("loKey", loKey, nullptr);
    t.setProperty ("hiKey", hiKey, nullptr);
    t.setProperty ("loVel", loVel, nullptr);
    t.setProperty ("hiVel", hiVel, nullptr);
    t.setProperty ("rr", rr, nullptr);
    t.setProperty ("tune", tuneCents, nullptr);
    t.setProperty ("gain", gainDb, nullptr);
    t.setProperty ("pan", pan, nullptr);
    t.setProperty ("start", start, nullptr);
    t.setProperty ("end", end, nullptr);
    t.setProperty ("loop", loop, nullptr);
    t.setProperty ("loopStart", loopStart, nullptr);
    t.setProperty ("loopEnd", loopEnd, nullptr);
    t.setProperty ("oneShot", oneShot, nullptr);
    return t;
}

Zone Zone::fromTree (const ValueTree& t)
{
    Zone z;
    z.id = t.getProperty ("id", z.id).toString();
    z.path = t.getProperty ("path").toString();
    z.name = t.getProperty ("name").toString();
    z.root = jlimit (0, 127, (int) t.getProperty ("root", 60));
    z.loKey = jlimit (0, 127, (int) t.getProperty ("loKey", z.root));
    z.hiKey = jlimit (z.loKey, 127, (int) t.getProperty ("hiKey", z.root));
    z.loVel = jlimit (1, 127, (int) t.getProperty ("loVel", 1));
    z.hiVel = jlimit (z.loVel, 127, (int) t.getProperty ("hiVel", 127));
    z.rr = jmax (1, (int) t.getProperty ("rr", 1));
    z.tuneCents = (float) t.getProperty ("tune", 0.0);
    z.gainDb = (float) t.getProperty ("gain", 0.0);
    z.pan = (float) t.getProperty ("pan", 0.0);
    z.start = (double) t.getProperty ("start", 0.0);
    z.end = (double) t.getProperty ("end", 1.0);
    z.loop = (bool) t.getProperty ("loop", false);
    z.loopStart = (double) t.getProperty ("loopStart", 0.0);
    z.loopEnd = (double) t.getProperty ("loopEnd", 1.0);
    z.oneShot = (bool) t.getProperty ("oneShot", false);
    return z;
}

int Instrument::indexOf (const String& zoneId) const
{
    for (size_t i = 0; i < zones.size(); ++i)
        if (zones[i].id == zoneId) return (int) i;
    return -1;
}

Zone* Instrument::find (const String& zoneId)
{
    const int i = indexOf (zoneId);
    return i >= 0 ? &zones[(size_t) i] : nullptr;
}

ValueTree Instrument::toTree (const File& relativeTo) const
{
    ValueTree t ("ZoneMapperInstrument");
    t.setProperty ("version", 1, nullptr);
    t.setProperty ("name", name, nullptr);
    ValueTree g ("Settings");
    g.setProperty ("attack", settings.attackMs, nullptr);
    g.setProperty ("decay", settings.decayMs, nullptr);
    g.setProperty ("sustain", settings.sustain, nullptr);
    g.setProperty ("release", settings.releaseMs, nullptr);
    g.setProperty ("volume", settings.volumeDb, nullptr);
    g.setProperty ("velSens", settings.velocitySens, nullptr);
    g.setProperty ("rrMode", settings.rrMode, nullptr);
    t.appendChild (g, nullptr);
    for (auto& z : zones)
    {
        auto zt = z.toTree();
        if (relativeTo != File() && z.path.isNotEmpty())
            zt.setProperty ("relPath", File (z.path).getRelativePathFrom (relativeTo.getParentDirectory()), nullptr);
        t.appendChild (zt, nullptr);
    }
    return t;
}

Instrument Instrument::fromTree (const ValueTree& t, const File& relativeTo)
{
    Instrument ins;
    ins.name = t.getProperty ("name", "Untitled").toString();
    if (auto g = t.getChildWithName ("Settings"); g.isValid())
    {
        ins.settings.attackMs = (float) g.getProperty ("attack", 2.0);
        ins.settings.decayMs = (float) g.getProperty ("decay", 0.0);
        ins.settings.sustain = (float) g.getProperty ("sustain", 1.0);
        ins.settings.releaseMs = (float) g.getProperty ("release", 250.0);
        ins.settings.volumeDb = (float) g.getProperty ("volume", 0.0);
        ins.settings.velocitySens = (float) g.getProperty ("velSens", 1.0);
        ins.settings.rrMode = (int) g.getProperty ("rrMode", 0);
    }
    for (auto zt : t)
    {
        if (! zt.hasType ("Zone")) continue;
        auto z = Zone::fromTree (zt);
        // If the absolute path moved, try the path relative to the project file
        if (! File (z.path).existsAsFile() && relativeTo != File() && zt.hasProperty ("relPath"))
        {
            const auto rel = relativeTo.getParentDirectory().getChildFile (zt.getProperty ("relPath").toString());
            if (rel.existsAsFile()) z.path = rel.getFullPathName();
        }
        ins.zones.push_back (z);
    }
    return ins;
}

//==============================================================================
// Export
//==============================================================================
namespace
{
    /** Copies each sample into folder; returns zoneId -> file name inside folder. */
    std::map<String, String> collectSamples (const std::vector<Zone>& zones, const File& folder, String& error)
    {
        std::map<String, String> out;
        std::map<String, String> byPath;
        if (! folder.createDirectory()) { error = "Couldn't create " + folder.getFullPathName(); return out; }
        for (auto& z : zones)
        {
            if (auto it = byPath.find (z.path); it != byPath.end()) { out[z.id] = it->second; continue; }
            const File src (z.path);
            if (! src.existsAsFile()) { error = "Missing sample: " + z.path; continue; }
            auto dest = folder.getChildFile (src.getFileName());
            if (dest.existsAsFile() && dest != src)
                dest = folder.getNonexistentChildFile (src.getFileNameWithoutExtension(), src.getFileExtension(), false);
            if (dest != src && ! src.copyFileTo (dest)) { error = "Couldn't copy " + src.getFileName(); continue; }
            byPath[z.path] = dest.getFileName();
            out[z.id] = dest.getFileName();
        }
        return out;
    }

    /** Number of round-robin slots competing with this zone (zones overlapping its key and velocity range). */
    int rrCount (const std::vector<Zone>& zones, const Zone& z)
    {
        int n = 1;
        for (auto& o : zones)
            if (o.hiKey >= z.loKey && o.loKey <= z.hiKey && o.hiVel >= z.loVel && o.loVel <= z.hiVel)
                n = jmax (n, o.rr);
        return n;
    }

    int64 lengthOf (const String& path, AudioFormatManager& fm, double& sampleRate)
    {
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (File (path)));
        sampleRate = r ? r->sampleRate : 44100.0;
        return r ? r->lengthInSamples : 0;
    }
}

String Instrument::exportSfz (const File& sfzFile, AudioFormatManager& fm) const
{
    if (zones.empty()) return "There are no samples to export.";
    const auto folderName = sfzFile.getFileNameWithoutExtension() + " Samples";
    String err;
    auto names = collectSamples (zones, sfzFile.getParentDirectory().getChildFile (folderName), err);
    if (err.isNotEmpty() && names.empty()) return err;

    String s;
    s << "// " << name << " - exported from Zone Mapper\n\n";
    s << "<control>\ndefault_path=" << folderName << "/\n\n";
    s << "<global>\n";
    s << "ampeg_attack=" << String (settings.attackMs / 1000.0f, 4)
      << " ampeg_decay=" << String (settings.decayMs / 1000.0f, 4)
      << " ampeg_sustain=" << String (settings.sustain * 100.0f, 1)
      << " ampeg_release=" << String (settings.releaseMs / 1000.0f, 4) << "\n";
    s << "volume=" << String (settings.volumeDb, 2) << " amp_veltrack=" << String (settings.velocitySens * 100.0f, 0) << "\n\n";
    s << "<group>\n";

    for (auto& z : zones)
    {
        if (names.find (z.id) == names.end()) continue;
        double sr = 44100.0;
        const auto len = lengthOf (z.path, fm, sr);
        s << "<region> sample=" << names[z.id]
          << " pitch_keycenter=" << z.root << " lokey=" << z.loKey << " hikey=" << z.hiKey
          << " lovel=" << z.loVel << " hivel=" << z.hiVel;
        if (z.tuneCents != 0.0f) s << " tune=" << roundToInt (z.tuneCents);
        if (z.gainDb != 0.0f)    s << " volume=" << String (z.gainDb, 2);
        if (z.pan != 0.0f)       s << " pan=" << String (z.pan * 100.0f, 1);
        if (len > 0)
        {
            if (z.start > 0.0) s << " offset=" << (int64) (z.start * len);
            if (z.end < 1.0)   s << " end=" << (int64) (z.end * len);
        }
        if (z.oneShot)
            s << " loop_mode=one_shot";
        else if (z.loop && len > 0)
            s << " loop_mode=loop_continuous loop_start=" << (int64) (z.loopStart * len)
              << " loop_end=" << (int64) (z.loopEnd * len);
        const int n = rrCount (zones, z);
        if (n > 1)
        {
            if (settings.rrMode == 1)
                s << " lorand=" << String ((z.rr - 1) / (double) n, 4) << " hirand=" << String (z.rr / (double) n, 4);
            else
                s << " seq_length=" << n << " seq_position=" << jmin (z.rr, n);
        }
        s << "\n";
    }

    if (! sfzFile.replaceWithText (s)) return "Couldn't write " + sfzFile.getFullPathName();
    return err; // non-empty if some samples were missing
}

String Instrument::exportDecentSampler (const File& presetFile, AudioFormatManager& fm) const
{
    if (zones.empty()) return "There are no samples to export.";
    const auto folderName = presetFile.getFileNameWithoutExtension() + " Samples";
    String err;
    auto names = collectSamples (zones, presetFile.getParentDirectory().getChildFile (folderName), err);
    if (err.isNotEmpty() && names.empty()) return err;

    XmlElement root ("DecentSampler");
    root.setAttribute ("minVersion", "1.0.0");
    auto* ui = root.createNewChildElement ("ui");
    ui->setAttribute ("width", 812);
    ui->setAttribute ("height", 375);
    ui->createNewChildElement ("tab")->setAttribute ("name", "main");

    auto* groups = root.createNewChildElement ("groups");
    groups->setAttribute ("attack", settings.attackMs / 1000.0f);
    groups->setAttribute ("decay", settings.decayMs / 1000.0f);
    groups->setAttribute ("sustain", settings.sustain);
    groups->setAttribute ("release", settings.releaseMs / 1000.0f);
    groups->setAttribute ("volume", String (settings.volumeDb, 2) + "dB");
    groups->setAttribute ("ampVelTrack", settings.velocitySens);
    groups->setAttribute ("seqMode", settings.rrMode == 1 ? "random" : "round_robin");

    // One group per round-robin count, so each group can say how long its sequence is
    std::map<int, XmlElement*> byCount;
    for (auto& z : zones)
    {
        if (names.find (z.id) == names.end()) continue;
        const int n = rrCount (zones, z);
        auto*& g = byCount[n];
        if (g == nullptr)
        {
            g = groups->createNewChildElement ("group");
            g->setAttribute ("seqLength", n);
        }
        double sr = 44100.0;
        const auto len = lengthOf (z.path, fm, sr);
        auto* smp = g->createNewChildElement ("sample");
        smp->setAttribute ("path", folderName + "/" + names[z.id]);
        smp->setAttribute ("rootNote", z.root);
        smp->setAttribute ("loNote", z.loKey);
        smp->setAttribute ("hiNote", z.hiKey);
        smp->setAttribute ("loVel", z.loVel);
        smp->setAttribute ("hiVel", z.hiVel);
        smp->setAttribute ("seqPosition", jmin (z.rr, n));
        if (z.tuneCents != 0.0f) smp->setAttribute ("tuning", z.tuneCents / 100.0f);
        if (z.gainDb != 0.0f)    smp->setAttribute ("volume", String (z.gainDb, 2) + "dB");
        if (z.pan != 0.0f)       smp->setAttribute ("pan", z.pan * 100.0f);
        if (len > 0)
        {
            if (z.start > 0.0) smp->setAttribute ("start", (int) (z.start * len));
            if (z.end < 1.0)   smp->setAttribute ("end", (int) (z.end * len));
            if (z.loop && ! z.oneShot)
            {
                smp->setAttribute ("loopEnabled", "true");
                smp->setAttribute ("loopStart", (int) (z.loopStart * len));
                smp->setAttribute ("loopEnd", (int) (z.loopEnd * len));
            }
        }
    }

    if (! root.writeTo (presetFile)) return "Couldn't write " + presetFile.getFullPathName();
    return err;
}

//==============================================================================
// Auto-mapping
//==============================================================================
namespace AutoMap
{
    void sortNaturally (Array<File>& files)
    {
        std::sort (files.begin(), files.end(), [] (const File& a, const File& b)
                   { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    }

    static Zone makeZone (const File& f, int root)
    {
        Zone z;
        z.path = f.getFullPathName();
        z.name = f.getFileNameWithoutExtension();
        z.root = z.loKey = z.hiKey = jlimit (0, 127, root);
        return z;
    }

    std::vector<Zone> acrossKeys (const Array<File>& files, int firstKey)
    {
        std::vector<Zone> out;
        for (int i = 0; i < files.size(); ++i)
            out.push_back (makeZone (files[i], jmin (127, firstKey + i)));
        return out;
    }

    std::vector<Zone> asRoundRobins (const Array<File>& files, int lo, int hi, int root)
    {
        std::vector<Zone> out;
        for (int i = 0; i < files.size(); ++i)
        {
            auto z = makeZone (files[i], root);
            z.loKey = lo; z.hiKey = hi; z.rr = i + 1;
            out.push_back (z);
        }
        return out;
    }

    static void velocityRange (int i, int n, int& lo, int& hi)
    {
        lo = 1 + (int) std::round (i * 127.0 / n);
        hi = (int) std::round ((i + 1) * 127.0 / n);
        lo = jlimit (1, 127, lo);
        hi = jlimit (lo, 127, hi);
    }

    std::vector<Zone> asVelocityLayers (const Array<File>& files, int lo, int hi, int root)
    {
        std::vector<Zone> out;
        for (int i = 0; i < files.size(); ++i)
        {
            auto z = makeZone (files[i], root);
            z.loKey = lo; z.hiKey = hi;
            velocityRange (i, files.size(), z.loVel, z.hiVel);
            out.push_back (z);
        }
        return out;
    }

    static std::vector<Zone> byRoots (const Array<File>& files, std::vector<int> roots)
    {
        std::vector<Zone> out;
        std::map<int, int> countPerRoot;
        for (int i = 0; i < files.size(); ++i)
        {
            auto z = makeZone (files[i], roots[(size_t) i]);
            z.rr = ++countPerRoot[z.root];   // same note twice = round robins
            out.push_back (z);
        }
        std::vector<Zone*> ptrs;
        for (auto& z : out) ptrs.push_back (&z);
        fillKeyGaps (ptrs);
        return out;
    }

    std::vector<Zone> byFileName (const Array<File>& files, AudioFormatManager& fm, int fallbackKey)
    {
        std::vector<int> roots;
        int next = fallbackKey;
        for (auto& f : files)
        {
            int n = noteFromFileName (f.getFileNameWithoutExtension());
            if (n < 0) n = detectPitch (f, fm);
            if (n < 0) n = jmin (127, next++);
            roots.push_back (n);
        }
        return byRoots (files, roots);
    }

    std::vector<Zone> byPitch (const Array<File>& files, AudioFormatManager& fm, int fallbackKey)
    {
        std::vector<int> roots;
        int next = fallbackKey;
        for (auto& f : files)
        {
            int n = detectPitch (f, fm);
            if (n < 0) n = jmin (127, next++);
            roots.push_back (n);
        }
        return byRoots (files, roots);
    }

    void fillKeyGaps (std::vector<Zone*>& zones)
    {
        // Treat each velocity range + RR slot as its own layer
        std::map<std::tuple<int, int, int>, std::vector<Zone*>> layers;
        for (auto* z : zones) layers[{ z->loVel, z->hiVel, z->rr }].push_back (z);

        for (auto& [key, layer] : layers)
        {
            std::vector<int> roots;
            for (auto* z : layer) roots.push_back (z->root);
            std::sort (roots.begin(), roots.end());
            roots.erase (std::unique (roots.begin(), roots.end()), roots.end());
            if (roots.size() < 2) continue;

            for (auto* z : layer)
            {
                const auto it = std::find (roots.begin(), roots.end(), z->root);
                const size_t i = (size_t) (it - roots.begin());
                if (i == 0)
                    z->loKey = jmax (0, z->root - (roots[1] - roots[0]) / 2);
                else
                    z->loKey = (roots[i - 1] + roots[i]) / 2 + 1;

                if (i == roots.size() - 1)
                    z->hiKey = jmin (127, z->root + (roots[i] - roots[i - 1]) / 2);
                else
                    z->hiKey = (roots[i] + roots[i + 1]) / 2;
                z->loKey = jmin (z->loKey, z->root);
                z->hiKey = jmax (z->hiKey, z->root);
            }
        }
    }

    void splitVelocity (std::vector<Zone*>& zones)
    {
        const int n = (int) zones.size();
        for (int i = 0; i < n; ++i)
            velocityRange (i, n, zones[(size_t) i]->loVel, zones[(size_t) i]->hiVel);
    }

    void makeRoundRobins (std::vector<Zone*>& zones)
    {
        if (zones.empty()) return;
        const auto ref = *zones.front();
        for (size_t i = 0; i < zones.size(); ++i)
        {
            auto* z = zones[i];
            z->loKey = ref.loKey; z->hiKey = ref.hiKey;
            z->loVel = ref.loVel; z->hiVel = ref.hiVel;
            z->rr = (int) i + 1;
        }
    }

    int detectPitch (const File& f, AudioFormatManager& fm)
    {
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr || r->lengthInSamples < 4096) return -1;

        const int sr = (int) r->sampleRate;
        const int scanLen = (int) jmin<int64> (r->lengthInSamples, (int64) sr * 2);
        AudioBuffer<float> buf ((int) jmin (2u, r->numChannels), scanLen);
        r->read (&buf, 0, scanLen, 0, true, buf.getNumChannels() > 1);
        if (buf.getNumChannels() > 1) { buf.addFrom (0, 0, buf, 1, 0, scanLen); buf.applyGain (0, 0, scanLen, 0.5f); }
        const float* x = buf.getReadPointer (0);

        // analyse just after the loudest 50 ms (skip the attack transient)
        const int W = 4096;
        const int hop = sr / 20;
        int best = 0; float bestRms = 0.0f;
        for (int s = 0; s + hop < scanLen; s += hop)
        {
            const float rms = buf.getRMSLevel (0, s, hop);
            if (rms > bestRms) { bestRms = rms; best = s; }
        }
        if (bestRms < 1.0e-3f) return -1;
        int start = jmin (best + hop, scanLen - W - sr / 30 - 1);
        if (start < 0) start = 0;

        const int maxTau = jmin (sr / 30, scanLen - start - W - 1);   // down to 30 Hz
        const int minTau = sr / 2000;                                  // up to 2 kHz
        const int win = jmin (W, scanLen - start - maxTau - 1);
        if (maxTau <= minTau + 2 || win < 512) return -1;

        std::vector<float> d ((size_t) maxTau + 1, 0.0f);
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            double sum = 0.0;
            for (int i = 0; i < win; ++i)
            {
                const float diff = x[start + i] - x[start + i + tau];
                sum += diff * diff;
            }
            d[(size_t) tau] = (float) sum;
        }
        // cumulative mean normalised difference
        std::vector<float> cm ((size_t) maxTau + 1, 1.0f);
        double running = 0.0;
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            running += d[(size_t) tau];
            cm[(size_t) tau] = running > 0.0 ? (float) (d[(size_t) tau] * tau / running) : 1.0f;
        }
        int tauEst = -1;
        for (int tau = minTau; tau <= maxTau; ++tau)
        {
            if (cm[(size_t) tau] < 0.15f)
            {
                while (tau + 1 <= maxTau && cm[(size_t) tau + 1] < cm[(size_t) tau]) ++tau;
                tauEst = tau;
                break;
            }
        }
        if (tauEst < 0) return -1;

        double betterTau = tauEst;
        if (tauEst > 1 && tauEst < maxTau)
        {
            const double s0 = cm[(size_t) tauEst - 1], s1 = cm[(size_t) tauEst], s2 = cm[(size_t) tauEst + 1];
            const double denom = 2.0 * (2.0 * s1 - s2 - s0);
            if (std::abs (denom) > 1e-12) betterTau = tauEst + (s2 - s0) / denom;
        }
        const double freq = sr / betterTau;
        const int midi = (int) std::round (69.0 + 12.0 * std::log2 (freq / 440.0));
        return (midi >= 0 && midi <= 127) ? midi : -1;
    }
}
