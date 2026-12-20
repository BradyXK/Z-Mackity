#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace params
{
// Parameter IDs. Changing one breaks saved sessions, so add new ones instead.
inline constexpr auto cutoff = "cutoff";
inline constexpr auto morph = "morph";
inline constexpr auto poles = "poles";
inline constexpr auto filterDrive = "filterDrive";
inline constexpr auto filterLevel = "filterLevel";
inline constexpr auto mackOn = "mackOn";
inline constexpr auto mackDrive = "mackDrive";
inline constexpr auto mackOut = "mackOut";
inline constexpr auto mix = "mix";
inline constexpr auto output = "output";
inline constexpr auto lfoSync = "lfoSync";
inline constexpr auto lfoRate = "lfoRate";
inline constexpr auto lfoDivision = "lfoDivision";
inline constexpr auto lfoShape = "lfoShape";
inline constexpr auto lfoDepth = "lfoDepth";
inline constexpr auto lfoTarget = "lfoTarget";
inline constexpr auto postAmount = "postAmount";
inline constexpr auto postCutoff = "postCutoff";
inline constexpr auto postMorph = "postMorph";
inline constexpr auto postPoles = "postPoles";
inline constexpr auto feedback = "feedback";
inline constexpr auto routing = "routing";
inline constexpr auto lfoFilter = "lfoFilter";
inline constexpr auto oversampling = "oversampling";
inline constexpr auto lfoRetrig = "lfoRetrig";
inline constexpr auto lfoThreshold = "lfoThreshold";
inline constexpr auto lfoOn = "lfoOn";
inline constexpr auto filterLink = "filterLink"; // Filter 2 follows Filter 1's Cutoff, Morph and Poles

// Oversampling choices: index i runs the audio path at 2^i times the host rate.
inline const juce::StringArray oversamplingNames { "Off", "2x", "4x", "8x" };
inline constexpr int defaultOversampling = 1; // 2x

// Which filter(s) the LFO moves when its target is Cutoff or Morph.
enum class LfoFilter
{
    Filter1 = 0,
    Filter2,
    Both
};

inline const juce::StringArray lfoFilterNames { "Filter 1", "Filter 2", "Both" };

// What restarts the LFO cycle. Any retrigger mode overrides the host bar lock
// (Sync then sets only the rate).
enum class LfoRetrig
{
    Free = 0,  // free-running, or locked to the host bar when synced
    Transient, // input level crosses the threshold
    Midi       // MIDI note-on
};

inline const juce::StringArray lfoRetrigNames { "Free Run", "Transient", "MIDI Note" };

// Transient detector: instant-attack peak follower; re-arms once the level falls
// 6 dB below the threshold and at least the hold time has passed.
inline constexpr double retrigReleaseMs = 50.0;
inline constexpr double retrigHoldMs = 40.0;
inline constexpr double retrigRearmRatio = 0.5;

enum class Routing
{
    Serial = 0,
    Parallel,
    DirtyClean
};

inline const juce::StringArray routingNames { "Serial", "Parallel", "Dirty + Clean" };

// Feedback loop gain at 100%. Slightly above 1 so a bandpass can self-oscillate;
// the soft limiter in the loop keeps it bounded.
inline constexpr double feedbackMaxGain = 1.1;
inline constexpr double feedbackHighpassHz = 30.0;

enum class LfoTarget
{
    Cutoff = 0,
    Morph,
    Drive,
    Feedback
};

inline const juce::StringArray lfoTargetNames { "Cutoff", "Morph", "Drive", "Feedback" };

// LFO ranges at 100% depth.
inline constexpr double lfoCutoffOctaves = 4.0;
inline constexpr double lfoMorphRange = 0.5;
inline constexpr double lfoDriveDb = 24.0;
inline constexpr double lfoFeedbackRange = 0.5;

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

juce::String formatHz (float hz);
juce::String formatMorph (float morph);
} // namespace params
