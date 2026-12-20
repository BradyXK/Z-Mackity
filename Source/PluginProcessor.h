#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "Parameters.h"
#include "PresetManager.h"
#include "dsp/MackityStage.h"
#include "dsp/Smoother.h"
#include "dsp/TempoLfo.h"
#include "dsp/ZMorphFilter.h"

// Signal flow depends on the routing mode (feedback = Mackity output back into the filter input):
//   Serial:      in (+fb) -> filter 1 -> Mackity -> filter 2 (blended by Amount)
//   Parallel:    in (+fb) -> filter 1 and filter 2 side by side, balanced and summed -> Mackity
//   Dirty+Clean: in (+fb) -> filter 1 -> Mackity, plus in -> filter 2 (clean), balanced and summed
// then dry/wet mix -> output.
// One LFO, tempo-syncable, modulates Cutoff/Morph of either or both filters, Mackity Drive or
// Feedback. It can be retriggered by input transients or MIDI note-ons.
// With oversampling on, the audio path above runs at 2x/4x/8x the host rate (linear-phase
// filters); the dry signal is delayed to match, and the latency is reported to the host.
// The LFO and parameter smoothing stay at the host rate.
class ZMackityProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    ZMackityProcessor();
    ~ZMackityProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; } // LFO retrigger
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    PresetManager presets { apvts };

    // Live values for the GUI, written once per block by the audio thread.
    struct LiveState
    {
        std::atomic<float> cutoffHz { 1000.0f };
        std::atomic<float> morph { 0.0f };
        std::atomic<float> mackDriveDb { 0.0f };
        std::atomic<float> postCutoffHz { 4000.0f };
        std::atomic<float> postMorph { 0.0f };
        std::atomic<float> postPoles { 1.0f };
        std::atomic<float> feedback { 0.0f };
        std::atomic<float> lfoValue { 0.0f };
        std::atomic<float> lfoPhase { 0.0f };
        std::atomic<float> lfoHeld { 0.0f };
        std::atomic<double> sampleRate { 48000.0 };  // host rate
        std::atomic<double> processRate { 48000.0 }; // rate the audio path runs at
        std::atomic<int> latencySamples { 0 };
        std::atomic<uint32_t> retrigCount { 0 }; // bumps on every LFO retrigger
        std::atomic<float> parallelFeedbackScale { 1.0f }; // see FeedbackPredictor::parallelNormalisation
    };
    LiveState live;

private:
    double dbToGain (double db) const { return std::pow (10.0, db / 20.0); }

    struct RawParams
    {
        std::atomic<float>* cutoff;
        std::atomic<float>* morph;
        std::atomic<float>* poles;
        std::atomic<float>* filterDrive;
        std::atomic<float>* filterLevel;
        std::atomic<float>* mackOn;
        std::atomic<float>* mackDrive;
        std::atomic<float>* mackOut;
        std::atomic<float>* mix;
        std::atomic<float>* output;
        std::atomic<float>* lfoSync;
        std::atomic<float>* lfoRate;
        std::atomic<float>* lfoDivision;
        std::atomic<float>* lfoShape;
        std::atomic<float>* lfoDepth;
        std::atomic<float>* lfoTarget;
        std::atomic<float>* postAmount;
        std::atomic<float>* postCutoff;
        std::atomic<float>* postMorph;
        std::atomic<float>* postPoles;
        std::atomic<float>* feedback;
        std::atomic<float>* routing;
        std::atomic<float>* lfoFilter;
        std::atomic<float>* oversampling;
        std::atomic<float>* lfoRetrig;
        std::atomic<float>* lfoThreshold;
        std::atomic<float>* filterLink;
        std::atomic<float>* lfoOn;
    } raw;

    // Per-block LFO settings used by processChunk.
    struct BlockControls
    {
        zm::LfoShape shape = zm::LfoShape::Sine;
        params::LfoTarget target = params::LfoTarget::Cutoff;
        bool modFilter1 = true, modFilter2 = false;
        double lfoIncrement = 0.0;
        params::LfoRetrig retrig = params::LfoRetrig::Free;
        double threshold = 0.0; // linear
    };

    void processChunk (juce::AudioBuffer<float>& buffer, int start, int numSamples, const BlockControls& controls);
    void configureOversampling (int index); // real-time safe: no allocation
    void handleAsyncUpdate() override;

    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 3> oversamplers; // 2x, 4x, 8x
    juce::AudioBuffer<float> work;     // 2 channels, host-rate chunk
    juce::AudioBuffer<float> dryDelay; // ring buffer aligning dry with the oversampled wet path
    int dryWritePos = 0, dryDelaySamples = 0;
    int maxChunk = 512;
    double baseRate = 48000.0;
    int activeOversampling = 0, pendingOversampling = 0;
    double oversamplingFade = 1.0, oversamplingFadeStep = 0.001;

    zm::ZMorphFilter filter, postFilter;
    zm::MackityStage mackity;
    zm::TempoLfo lfo;

    // LFO retrigger: MIDI note-on positions in the current block, and the transient detector.
    static constexpr int maxMidiTriggers = 256;
    std::array<int, maxMidiTriggers> midiTriggers {};
    int numMidiTriggers = 0, nextMidiTrigger = 0;
    double detectorEnv = 0.0, detectorRelease = 0.0;
    bool detectorArmed = true;
    int detectorHold = 0, detectorHoldSamples = 0;

    zm::Smoother smLogCutoff, smMorph, smPoles, smFilterDrive, smFilterLevel;
    zm::Smoother smMackOn, smMackDrive, smMackOut, smMix, smOutput, smDepth;
    zm::Smoother smPostAmount, smLogPostCutoff, smPostMorph, smPostPoles, smFeedback;
    zm::Smoother smParallelScale; // feedback scale for the two-filter sum in Parallel, updated per chunk

    // Feedback loop: last Mackity output per channel, through a one-pole highpass.
    double feedbackSample[2] = { 0.0, 0.0 };
    double feedbackHpState[2] = { 0.0, 0.0 };
    double feedbackHpCoeff = 0.0;

    params::Routing activeRouting = params::Routing::Serial, pendingRouting = params::Routing::Serial;
    double routingGain = 1.0, routingFadeStep = 0.001;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZMackityProcessor)
};
