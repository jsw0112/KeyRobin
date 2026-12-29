#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Model.h"

/** Decoded audio for one file, shared by every zone that uses it. */
struct SampleData
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
    std::vector<float> peaks;   // waveform overview (max |x| per bin)
};

/** Immutable copy of the instrument that the audio thread plays from. */
struct Snapshot
{
    struct ZoneRT
    {
        Zone zone;
        std::shared_ptr<const SampleData> sample;   // null if the file is missing
    };
    std::vector<ZoneRT> zones;
    GlobalSettings settings;
};

class ZoneMapperProcessor : public juce::AudioProcessor,
                            public juce::ChangeBroadcaster,
                            private juce::Timer
{
public:
    ZoneMapperProcessor();
    ~ZoneMapperProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==============================================================================
    // Editing (message thread)
    const Instrument& getInstrument() const { return instrument; }

    /** Applies a change to the instrument, publishes it to the audio engine and notifies the editor. */
    void edit (const std::function<void (Instrument&)>& change, bool undoable = true);
    void pushUndoPoint();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void undo();
    void redo();

    void newInstrument();
    juce::String loadProject (const juce::File&);
    juce::String saveProject (const juce::File&);
    juce::File getProjectFile() const { return projectFile; }

    juce::AudioFormatManager& getFormatManager() { return formatManager; }
    bool isAudioFile (const juce::File&) const;
    std::shared_ptr<const SampleData> getSample (const juce::String& path);   // loads + caches

    /** Increments every time a zone is triggered (index = position in the instrument). */
    juce::uint32 getZoneHitCount (int zoneIndex) const noexcept
    {
        return (zoneIndex >= 0 && zoneIndex < kMaxZoneHits) ? zoneHits[(size_t) zoneIndex].load (std::memory_order_relaxed) : 0;
    }

    juce::MidiKeyboardState keyboardState;

    static constexpr int kMaxZoneHits = 4096;

private:
    void timerCallback() override;
    void publish();
    void startNote (int note, int velocity);
    void stopNote (int note);
    void renderVoices (juce::AudioBuffer<float>&, int start, int num);

    //==============================================================================
    struct Voice
    {
        bool active = false;
        int note = 0;
        std::shared_ptr<const Snapshot> snap;
        int zoneIndex = -1;
        double pos = 0.0, ratio = 1.0;
        double endPos = 0.0, loopStart = 0.0, loopEnd = 0.0;
        bool loop = false, oneShot = false, held = false, sustained = false;
        float gainL = 1.0f, gainR = 1.0f;
        float fadeIn = 1.0f;
        juce::ADSR env;
        juce::uint64 age = 0;
    };

    juce::AudioFormatManager formatManager;
    Instrument instrument;
    juce::File projectFile;
    std::vector<juce::ValueTree> undoStack, redoStack;

    std::map<juce::String, std::shared_ptr<const SampleData>> sampleCache;

    // Snapshot hand-off: audio thread copies audioSnap under the try-lock.
    juce::SpinLock snapLock;
    std::shared_ptr<const Snapshot> audioSnap;
    std::vector<std::shared_ptr<const Snapshot>> graveyard;   // freed on the message thread only

    std::array<Voice, 64> voices;
    juce::uint64 voiceCounter = 0;
    std::array<int, 128> rrPosition {};
    std::array<int, 128> lastRandom {};
    juce::Random random;
    bool sustainPedal = false;
    double bendSemis = 0.0;
    double outRate = 44100.0;
    std::array<std::atomic<juce::uint32>, kMaxZoneHits> zoneHits {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZoneMapperProcessor)
};
