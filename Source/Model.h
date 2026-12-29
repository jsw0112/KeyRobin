#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>

/** C3 = MIDI 60 (Cubase / Logic convention). */
juce::String noteName (int midiNote);
/** Parses "C3", "F#2", "Db-1", or a plain MIDI number. Returns -1 if not a note. */
int parseNoteName (const juce::String& s);
/** Looks for a note name or MIDI number inside a sample's file name. Returns -1 if none. */
int noteFromFileName (const juce::String& fileNameWithoutExtension);

//==============================================================================
/** One sample placed on the keyboard. */
struct Zone
{
    juce::String id = juce::Uuid().toString();
    juce::String path;              // absolute path of the audio file
    juce::String name;

    int root  = 60;
    int loKey = 60, hiKey = 60;     // inclusive
    int loVel = 1,  hiVel = 127;    // inclusive
    int rr    = 1;                  // round-robin slot (1 = first)

    float tuneCents = 0.0f;
    float gainDb    = 0.0f;
    float pan       = 0.0f;         // -1 left .. +1 right

    double start = 0.0, end = 1.0;  // playback range (fraction of the file)
    bool   loop = false;
    double loopStart = 0.0, loopEnd = 1.0;
    bool   oneShot = false;         // ignore note-off, play to the end

    bool covers (int note, int vel) const noexcept
    {
        return note >= loKey && note <= hiKey && vel >= loVel && vel <= hiVel;
    }

    juce::ValueTree toTree() const;
    static Zone fromTree (const juce::ValueTree&);
};

struct GlobalSettings
{
    float attackMs = 2.0f, decayMs = 0.0f, sustain = 1.0f, releaseMs = 250.0f;
    float volumeDb = 0.0f;
    float velocitySens = 1.0f;      // 0 = ignore velocity, 1 = full
    int   rrMode = 0;               // 0 = cycle, 1 = random
};

//==============================================================================
struct Instrument
{
    juce::String name = "Untitled";
    std::vector<Zone> zones;
    GlobalSettings settings;

    int indexOf (const juce::String& zoneId) const;
    Zone* find (const juce::String& zoneId);

    juce::ValueTree toTree (const juce::File& relativeTo = {}) const;
    static Instrument fromTree (const juce::ValueTree&, const juce::File& relativeTo = {});

    /** Writes an .sfz file plus a "<name> Samples" folder next to it. Returns error or empty. */
    juce::String exportSfz (const juce::File& sfzFile, juce::AudioFormatManager&) const;
    /** Writes a Decent Sampler .dspreset plus samples folder. Returns error or empty. */
    juce::String exportDecentSampler (const juce::File& presetFile, juce::AudioFormatManager&) const;
};

//==============================================================================
/** Mapping helpers used by the editor's drop menu and Tools menu. */
namespace AutoMap
{
    /** Sorts files "naturally" (kick 2 before kick 10). */
    void sortNaturally (juce::Array<juce::File>&);

    /** One zone per file on consecutive keys starting at firstKey. */
    std::vector<Zone> acrossKeys (const juce::Array<juce::File>&, int firstKey);
    /** All files on one key range, as round robins 1..N. */
    std::vector<Zone> asRoundRobins (const juce::Array<juce::File>&, int loKey, int hiKey, int root);
    /** All files on one key range, splitting velocity evenly (first file = softest). */
    std::vector<Zone> asVelocityLayers (const juce::Array<juce::File>&, int loKey, int hiKey, int root);
    /** Uses note names in the file names (falls back to detected pitch, then consecutive keys). */
    std::vector<Zone> byFileName (const juce::Array<juce::File>&, juce::AudioFormatManager&, int fallbackKey);
    /** Uses detected pitch of each file. */
    std::vector<Zone> byPitch (const juce::Array<juce::File>&, juce::AudioFormatManager&, int fallbackKey);

    /** Widens each zone's key range to meet its neighbours (per velocity layer / RR slot). */
    void fillKeyGaps (std::vector<Zone*>& zones);
    /** Gives the zones (in order) equal velocity ranges, softest first. */
    void splitVelocity (std::vector<Zone*>& zones);
    /** Makes the zones round robins 1..N sharing the first zone's key/velocity range. */
    void makeRoundRobins (std::vector<Zone*>& zones);

    /** Estimates the MIDI note of a pitched sample (YIN). Returns -1 if unpitched. */
    int detectPitch (const juce::File&, juce::AudioFormatManager&);
}
