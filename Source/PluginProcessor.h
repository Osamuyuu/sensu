#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "SensuDsp.h"
#include "Parameters.h"

class SensuAudioProcessor : public juce::AudioProcessor,
                             private juce::AudioProcessorParameter::Listener
{
public:
    SensuAudioProcessor();
    ~SensuAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // only DRIVE's 10 Hz high-pass rings; tests/check_sensu.py measures it
    double getTailLengthSeconds() const override { return 0.5; }

    // no presets: one entry, "None"
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "None"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorValueTreeState apvts;

    //==============================================================================
    // Undo / Redo and the A / B slots (message thread), on every setting except Bypass and Listen. A step is taken when a
    // control starts being moved (a parameter gesture), and it belongs to that control (an A / B switch: to all of
    // them, Copy to B / A: to the slot it overwrites). Automation played by the host has no gesture: it adds no step, and
    // Undo / Redo leave alone what it moved.
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();
    int getActiveSlot() const;
    void setActiveSlot (int slot);      // 0 = A, 1 = B; B starts as a copy of A the first time
    void copyActiveSlotToOther();       // (no step if both hold the same already)
    int getHistorySizeForTesting() const;
    /** Tests only: replaces the millisecond clock that tells one move of a control from the next (Undo) and
        running audio from stopped audio (reset() during the fade to Bypass). Set it before the processor is used. */
    void setClockForTesting (juce::uint32 (*clock)()) noexcept { testClock = clock; }

    //==============================================================================
    /** MATCH: sets OUTPUT so that the output is as loud as the input was, over what has played since the sound was last
        changed (at most ten seconds). One undo step. */
    enum class Match { done, limited, tooShort };
    Match matchOutput();
    static constexpr double kMatchSeconds = 1.0;   // as much has to have played
    /** Engine::loudnessChange() for the settings as they are now: false as well while what has played was another sound
        (the host has stopped, and a control was moved since). */
    bool loudnessChange (double& db, double& seconds) const noexcept;

    int getOversamplingFactor() const noexcept { return factor; }
    bool isMonoLayout() const noexcept { return monoLayout.load(); }

    // for the editor, written after every block
    std::atomic<float> attackDb { 0.0f };          // the largest gain change of ATTACK since the editor last took it (exchange (0))
    std::atomic<float> outPeak { 0.0f };           // largest |output| since the editor last took it (exchange (0))
    std::atomic<juce::uint32> blockCount { 0 };    // bumped after every block: the editor only moves its displays on new audio
    /** The engine's memory of the last samples and its loudness readings (their atomics may be read from any thread). */
    const sensu::Engine& getEngine() const noexcept { return engine; }

private:
    /** One bit per entry of compareList: the parameters an undo step belongs to; and one for the slot that is not active. */
    using Mask = juce::uint32;
    static constexpr Mask kOtherSlot = (Mask) 1 << 31, kAllParameters = ~kOtherSlot;

    struct Snapshot
    {
        std::vector<float> values;   // normalised, in the order of compareList
        std::vector<float> other;    // ... of the slot that is not active (empty = not used yet)
        int slot = 0;
        /** Another slot, or another value of something in the mask. */
        bool differsFrom (const Snapshot&, Mask) const noexcept;
    };
    struct Step
    {
        Snapshot state;
        Mask mask = kAllParameters;
    };

    void parameterValueChanged (int, float) override {}
    void parameterGestureChanged (int parameterIndex, bool gestureIsStarting) override;
    Snapshot capture() const;
    void apply (const Snapshot&, Mask);
    void applyStep (const Step&, int slotBefore);
    void pushUndoStep (const Snapshot&, Mask);
    bool changedSinceApply (const Snapshot& now) const noexcept;
    void savedStateChanged();
    juce::uint32 nowMs() const noexcept;
    void clearHistory();

    sensu::EngineSettings readSettings() const noexcept;
    template <typename Float> void processAny (juce::AudioBuffer<Float>&);
    template <typename Float> void processChunk (juce::AudioBuffer<Float>&, int start, int n, int nCh) noexcept;
    void resetState();

    std::vector<juce::RangedAudioParameter*> compareList;     // every parameter except Bypass and Listen
    juce::CriticalSection compareLock;                        // the host may save the state from another thread
    std::vector<Step> undoStack, redoStack;
    Snapshot lastApplied;                                     // what the last Undo / Redo left: Redo only while it holds
    Mask touched = 0;                                         // ... in the parameters moved in the plug-in since
    std::vector<float> slotValues[2];                         // empty = not used yet
    int activeSlot = 0;
    bool applying = false;
    int lastGestureIndex = -1;
    juce::uint32 lastGestureEndMs = 0;
    juce::uint32 (*testClock)() = nullptr;

    // A / B, Undo and loading a state write many parameters one after the other while audio may be running: the
    // engine takes the settings before or after such a change, never half of it (see SettingsChange, takeSettings)
    struct SettingsChange;
    std::atomic<int> settingsWriters { 0 };
    std::atomic<juce::uint32> settingsVersion { 0 };
    sensu::EngineSettings lastSettings;                       // audio thread
    const sensu::EngineSettings& takeSettings() noexcept;

    sensu::Engine engine;
    std::unique_ptr<juce::dsp::Oversampling<double>> oversampling;   // of the mid, for DRIVE
    double sr = 44100.0;
    int factor = 4, numCh = 2, maxBlock = 512, latency = 0;
    bool prepared = false;
    std::atomic<bool> monoLayout { false };

    juce::AudioBuffer<double> work, dryRing, dryNow, driven;
    int dryPos = 0;
    sensu::Ramp bypassRamp;
    std::atomic<bool> bypassSettled { false };   // the output is the bypassed input in full (the fade to Bypass is over)
    std::atomic<bool> audioSeen { false };       // a block has been processed since the last full reset
    std::atomic<bool> resetPending { false };    // a reset() left to the next block (see reset())
    std::atomic<juce::uint32> lastBlockMs { 0 }; // when the last block ended (nowMs())
    juce::uint32 stoppedAfterMs = 500;           // a pause this long or longer between two blocks: the audio had stopped

    double blockAttack = 0.0, blockPeak = 0.0;                // of the block being processed

    std::atomic<float>* raw[sensu::kNumParameters] {};
    float defaults[sensu::kNumParameters] {};                // plain values, taken where a host has set NaN

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SensuAudioProcessor)
};
