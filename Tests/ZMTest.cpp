// Offline tests for KeyRobin's mapping tools and playback engine.
#include <juce_audio_utils/juce_audio_utils.h>
#include "../Source/PluginProcessor.h"

using namespace juce;

static int failures = 0;
static void check (bool ok, const String& what)
{
    std::cout << (ok ? "  PASS  " : "  FAIL  ") << what << "\n";
    if (! ok) ++failures;
}

static File writeTone (const File& dir, const String& name, double freq, double seconds, float amp = 0.5f)
{
    const double sr = 44100.0;
    AudioBuffer<float> b (1, (int) (sr * seconds));
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample (0, i, amp * (float) std::sin (2.0 * MathConstants<double>::pi * freq * i / sr));
    auto f = dir.getChildFile (name + ".wav");
    f.deleteFile();
    std::unique_ptr<OutputStream> os = std::make_unique<FileOutputStream> (f);
    WavAudioFormat wav;
    auto w = wav.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

static AudioBuffer<float> play (ZoneMapperProcessor& p, int note, int vel, double seconds, double sr = 48000.0)
{
    p.prepareToPlay (sr, 512);
    const int total = (int) (seconds * sr);
    AudioBuffer<float> out (2, total);
    AudioBuffer<float> buf (2, 512);
    for (int pos = 0; pos < total; pos += 512)
    {
        const int num = jmin (512, total - pos);
        buf.setSize (2, num, false, false, true);
        MidiBuffer m;
        if (pos == 0) m.addEvent (MidiMessage::noteOn (1, note, (uint8) vel), 0);
        if (pos <= total - 2048 && pos + num > total - 2048) m.addEvent (MidiMessage::noteOff (1, note), 0);
        p.processBlock (buf, m);
        for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, pos, buf, ch, 0, num);
    }
    return out;
}

static double freqOf (const AudioBuffer<float>& b, double sr)
{
    // interpolated rising zero crossings: (crossings - 1) / time between first and last
    const int s0 = (int) (0.05 * sr), s1 = (int) (0.25 * sr);
    double first = -1.0, last = -1.0; int count = 0;
    for (int i = s0 + 1; i < s1; ++i)
    {
        const float a = b.getSample (0, i - 1), c = b.getSample (0, i);
        if (a <= 0.0f && c > 0.0f)
        {
            const double t = (i - 1) + a / (a - c);
            if (first < 0.0) first = t;
            last = t; ++count;
        }
    }
    return count > 1 ? (count - 1) / ((last - first) / sr) : 0.0;
}

int main()
{
    ScopedJuceInitialiser_GUI init;
    const auto dir = File::getCurrentWorkingDirectory().getChildFile ("zm_test");
    dir.deleteRecursively();
    dir.createDirectory();

    std::cout << "Note names\n";
    check (noteName (60) == "C3" && noteName (0) == "C-2" && noteName (61) == "C#3", "C3 = MIDI 60 naming");
    check (parseNoteName ("F#2") == 54 && parseNoteName ("Db3") == 61 && parseNoteName ("C-1") == 12 && parseNoteName ("64") == 64,
           "parses F#2, Db3, C-1, 64");
    check (noteFromFileName ("Piano_C3_soft") == 60, "finds C3 in Piano_C3_soft");
    check (noteFromFileName ("Strings-A#2-rr1") == 58, "finds A#2 in Strings-A#2-rr1");
    check (noteFromFileName ("Bass Hit 01") == -1, "doesn't mistake 'Bass Hit 01' for a note");
    check (noteFromFileName ("Rhodes G4v3") == 79, "finds G4 in 'Rhodes G4v3'");

    std::cout << "Pitch detection\n";
    ZoneMapperProcessor p;
    auto& fm = p.getFormatManager();
    const auto a3 = writeTone (dir, "toneA", 220.0, 1.0);             // MIDI 57
    const auto c4 = writeTone (dir, "toneC", 261.6256 * 2, 1.0);      // MIDI 72
    check (AutoMap::detectPitch (a3, fm) == 57, "detects 220 Hz as A2 (MIDI 57): got " + String (AutoMap::detectPitch (a3, fm)));
    check (AutoMap::detectPitch (c4, fm) == 72, "detects 523 Hz as C4 (MIDI 72): got " + String (AutoMap::detectPitch (c4, fm)));

    std::cout << "Mapping tools\n";
    Array<File> files;
    for (int i = 0; i < 4; ++i) files.add (writeTone (dir, "layer" + String (i + 1), 220.0, 0.5, 0.1f + 0.2f * i));
    {
        auto vz = AutoMap::asVelocityLayers (files, 48, 72, 57);
        check (vz.size() == 4 && vz[0].loVel == 1 && vz[0].hiVel == 32 && vz[3].loVel == 96 && vz[3].hiVel == 127,
               "4 velocity layers split 1-32 ... 96-127");
        auto rz = AutoMap::asRoundRobins (files, 60, 60, 60);
        check (rz[2].rr == 3 && rz[2].loKey == 60, "round robins numbered 1..4 on one key");
        auto kz = AutoMap::acrossKeys (files, 36);
        check (kz[3].root == 39 && kz[3].loKey == 39 && kz[3].hiKey == 39, "across keys: one per key from C1");

        std::vector<Zone> spread = AutoMap::acrossKeys (files, 0);
        spread[0].root = 48; spread[1].root = 52; spread[2].root = 55; spread[3].root = 60;
        std::vector<Zone*> ptr; for (auto& z : spread) ptr.push_back (&z);
        AutoMap::fillKeyGaps (ptr);
        check (spread[0].hiKey == 50 && spread[1].loKey == 51 && spread[1].hiKey == 53 && spread[3].hiKey == 62
                   && spread[0].loKey == 46,
               "fill gaps meets halfway between roots");
    }
    {
        Array<File> named;
        named.add (writeTone (dir, "Keys_C3_rr1", 261.6, 0.3));
        named.add (writeTone (dir, "Keys_C3_rr2", 261.6, 0.3));
        named.add (writeTone (dir, "Keys_G3", 392.0, 0.3));
        AutoMap::sortNaturally (named);
        auto z = AutoMap::byFileName (named, fm, 60);
        check (z.size() == 3 && z[0].root == 60 && z[1].root == 60 && z[1].rr == 2 && z[2].root == 67,
               "map by file name: C3 twice becomes round robins, G3 on its own");
    }

    std::cout << "Playback\n";
    p.edit ([&] (Instrument& ins)
    {
        ins.zones = AutoMap::asVelocityLayers (files, 48, 72, 57);   // A2 root, 4 layers
    });
    {
        auto soft = play (p, 57, 20, 0.5);
        auto loud = play (p, 57, 120, 0.5);
        const float rs = soft.getRMSLevel (0, 2400, 9600), rl = loud.getRMSLevel (0, 2400, 9600);
        check (rl > rs * 4.0f, "velocity 120 plays the loud layer (" + String (rl, 4) + " vs " + String (rs, 4) + ")");
        check (std::abs (freqOf (loud, 48000.0) - 220.0) < 2.0, "root key plays original pitch: " + String (freqOf (loud, 48000.0), 1));
        auto up = play (p, 69, 120, 0.5);
        check (std::abs (freqOf (up, 48000.0) - 440.0) < 3.0, "12 keys up plays an octave higher: " + String (freqOf (up, 48000.0), 1));
        auto none = play (p, 30, 120, 0.3);
        check (none.getMagnitude (0, 0, none.getNumSamples()) < 1e-6f, "keys outside every zone are silent");
    }

    // Round robin: 3 tones with different pitch on one key -> cycle through them
    Array<File> rrFiles;
    rrFiles.add (writeTone (dir, "rrA", 200.0, 0.4));
    rrFiles.add (writeTone (dir, "rrB", 300.0, 0.4));
    rrFiles.add (writeTone (dir, "rrC", 400.0, 0.4));
    p.edit ([&] (Instrument& ins) { ins.zones = AutoMap::asRoundRobins (rrFiles, 60, 60, 60); ins.settings.rrMode = 0; });
    {
        std::vector<int> got;
        for (int i = 0; i < 6; ++i) got.push_back ((int) std::round (freqOf (play (p, 60, 100, 0.35), 48000.0) / 100.0) * 100);
        check (got == std::vector<int> { 200, 300, 400, 200, 300, 400 }, "round robins cycle 1,2,3,1,2,3");
    }
    p.edit ([&] (Instrument& ins) { ins.settings.rrMode = 1; });
    {
        int prev = -1; bool repeats = false; std::set<int> seen;
        for (int i = 0; i < 30; ++i)
        {
            const int f = (int) std::round (freqOf (play (p, 60, 100, 0.3), 48000.0) / 100.0) * 100;
            repeats |= f == prev; prev = f; seen.insert (f);
        }
        check (! repeats && seen.size() == 3, "random round robin never repeats the same sample twice in a row");
    }

    // Loop: a 0.3 s sample looping should still sound at 1 s
    p.edit ([&] (Instrument& ins)
    {
        ins.settings.rrMode = 0;
        ins.zones = AutoMap::acrossKeys (rrFiles, 60);
        ins.zones[0].loop = true; ins.zones[0].loopStart = 0.2; ins.zones[0].loopEnd = 0.9;
    });
    {
        auto o = play (p, 60, 100, 1.5);
        check (o.getRMSLevel (0, 48000, 4800) > 0.05f, "looped zone keeps sounding past the sample's end");
    }

    // Undo / redo
    const auto before = p.getInstrument().zones.size();
    p.edit ([] (Instrument& ins) { ins.zones.clear(); });
    p.undo();
    check (p.getInstrument().zones.size() == before, "undo restores deleted zones");
    p.redo();
    check (p.getInstrument().zones.empty(), "redo deletes them again");
    p.undo();

    std::cout << "Files\n";
    p.edit ([&] (Instrument& ins) { ins.zones = AutoMap::asRoundRobins (rrFiles, 60, 62, 60); ins.zones[1].gainDb = -3.0f; });
    {
        const auto proj = dir.getChildFile ("Test Kit.keyrobin");
        check (p.saveProject (proj).isEmpty() && proj.existsAsFile(), "saves a project");
        ZoneMapperProcessor p2;
        check (p2.loadProject (proj).isEmpty() && p2.getInstrument().zones.size() == 3
                   && std::abs (p2.getInstrument().zones[1].gainDb + 3.0f) < 1e-4f,
               "loads it back with zone settings");

        const auto sfz = dir.getChildFile ("Test Kit.sfz");
        check (p.getInstrument().exportSfz (sfz, fm).isEmpty(), "exports SFZ");
        const auto txt = sfz.loadFileAsString();
        check (txt.contains ("seq_length=3 seq_position=2") && txt.contains ("lokey=60 hikey=62")
                   && dir.getChildFile ("Test Kit Samples").getChildFile ("rrB.wav").existsAsFile(),
               "SFZ has round robins, key ranges, and copied samples");

        const auto ds = dir.getChildFile ("Test Kit.dspreset");
        check (p.getInstrument().exportDecentSampler (ds, fm).isEmpty(), "exports Decent Sampler preset");
        auto x = parseXML (ds);
        check (x != nullptr && x->getChildByName ("groups") != nullptr
                   && ds.loadFileAsString().contains ("seqPosition=\"3\""),
               "Decent Sampler preset is valid XML with round robins");

        MemoryBlock state;
        p.getStateInformation (state);
        ZoneMapperProcessor p3;
        p3.setStateInformation (state.getData(), (int) state.getSize());
        check (p3.getInstrument().zones.size() == 3, "plugin state round trip (Cubase project save/load)");
    }

    // Demo instrument for the UI screenshot: keys with 2 velocity layers + a snare with 4 round robins
    {
        Array<File> soft, loud, snares;
        const char* names[] = { "C1", "C2", "G2", "C3", "G3", "C4", "C5" };
        const int notes[] = { 36, 48, 55, 60, 67, 72, 84 };
        for (int i = 0; i < 7; ++i)
        {
            const double f = 440.0 * std::pow (2.0, (notes[i] - 69) / 12.0);
            soft.add (writeTone (dir, String ("EP_") + names[i] + "_soft", f, 1.2, 0.15f));
            loud.add (writeTone (dir, String ("EP_") + names[i] + "_hard", f, 1.2, 0.6f));
        }
        for (int i = 1; i <= 4; ++i) snares.add (writeTone (dir, "Snare_rr" + String (i), 180.0 + i * 7, 0.3, 0.5f));
        p.edit ([&] (Instrument& ins)
        {
            ins.zones.clear();
            auto a = AutoMap::byFileName (soft, fm, 60);
            auto b = AutoMap::byFileName (loud, fm, 60);
            for (auto& z : a) { z.loVel = 1; z.hiVel = 80; }
            for (auto& z : b) { z.loVel = 81; z.hiVel = 127; }
            auto c = AutoMap::asRoundRobins (snares, 26, 26, 26);
            for (auto* v : { &a, &b, &c }) for (auto& z : *v) ins.zones.push_back (z);
        });
        MemoryBlock st; p.getStateInformation (st);
        dir.getChildFile ("demo_state.b64").replaceWithText (st.toBase64Encoding());
    }

    std::cout << (failures == 0 ? "\nALL TESTS PASSED\n" : "\nSOME TESTS FAILED\n");
    return failures == 0 ? 0 : 1;
}
