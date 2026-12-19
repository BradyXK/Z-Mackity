#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Parameters.h"
#include "dsp/MackityStage.h"
#include "dsp/Smoother.h"
#include "dsp/TempoLfo.h"
#include "dsp/ZMorphFilter.h"

// Signal flow:
//   input (+ feedback) -> Z morph filter -> Mackity -> post Z morph filter (blended by Post Amount)
//   -> dry/wet mix -> output. Feedback takes Mackity's output back into the first filter's input.
// One LFO, tempo-syncable, modulates Cutoff, Morph or Mackity Drive.
class ZMackityProcessor : public juce::AudioProcessor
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
    bool acceptsMidi() const override { return false; }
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

    // Live values for the GUI, written once per block by the audio thread.
    struct LiveState
    {
        std::atomic<float> cutoffHz { 1000.0f };
        std::atomic<float> morph { 0.0f };
        std::atomic<float> mackDriveDb { 0.0f };
        std::atomic<float> lfoValue { 0.0f };
        std::atomic<float> lfoPhase { 0.0f };
        std::atomic<float> lfoHeld { 0.0f };
        std::atomic<double> sampleRate { 48000.0 };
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
    } raw;

    zm::ZMorphFilter filter, postFilter;
    zm::MackityStage mackity;
    zm::TempoLfo lfo;

    zm::Smoother smLogCutoff, smMorph, smPoles, smFilterDrive, smFilterLevel;
    zm::Smoother smMackOn, smMackDrive, smMackOut, smMix, smOutput, smDepth;
    zm::Smoother smPostAmount, smLogPostCutoff, smPostMorph, smPostPoles, smFeedback;

    // Feedback loop: last Mackity output per channel, through a one-pole highpass.
    double feedbackSample[2] = { 0.0, 0.0 };
    double feedbackHpState[2] = { 0.0, 0.0 };
    double feedbackHpCoeff = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZMackityProcessor)
};
