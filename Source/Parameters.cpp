#include "Parameters.h"

#include "dsp/TempoLfo.h"

namespace params
{
namespace
{
    using Attributes = juce::AudioParameterFloatAttributes;

    juce::NormalisableRange<float> logRange (float lo, float hi)
    {
        juce::NormalisableRange<float> r (lo, hi);
        r.setSkewForCentre (std::sqrt (lo * hi));
        return r;
    }

    juce::String formatDb (float db)
    {
        if (std::abs (db) < 0.05f)
            return "0.0 dB"; // avoid "-0.0"
        return (db > 0.0f ? "+" : "") + juce::String (db, 1) + " dB";
    }

    juce::String formatPercent (float x) { return juce::String (juce::roundToInt (x * 100.0f)) + "%"; }

    std::unique_ptr<juce::AudioParameterFloat> dbParam (const char* id, const char* name, float lo, float hi, float def)
    {
        return std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name, juce::NormalisableRange<float> (lo, hi, 0.01f), def,
            Attributes().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return formatDb (v); }));
    }

    std::unique_ptr<juce::AudioParameterFloat> percentParam (const char* id, const char* name, float def)
    {
        return std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name, juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), def,
            Attributes()
                .withStringFromValueFunction ([] (float v, int) { return formatPercent (v); })
                .withValueFromStringFunction ([] (const juce::String& s) { return s.getFloatValue() / 100.0f; }));
    }
} // namespace

juce::String formatHz (float hz)
{
    if (hz >= 1000.0f)
        return juce::String (hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz";
    return juce::String (juce::roundToInt (hz)) + " Hz";
}

juce::String formatMorph (float m)
{
    const int pct = juce::roundToInt (m * 100.0f);
    if (pct == 0)
        return "LP";
    if (pct == 50)
        return "BP";
    if (pct == 100)
        return "HP";
    return juce::String (pct) + (pct < 50 ? "% LP>BP" : "% BP>HP");
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // Filter
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID (cutoff, 1), "Cutoff", logRange (20.0f, 20000.0f), 1000.0f,
        Attributes().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return formatHz (v); })
            .withValueFromStringFunction ([] (const juce::String& s) {
                const auto v = s.getFloatValue();
                return s.containsIgnoreCase ("k") ? v * 1000.0f : v;
            })));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID (morph, 1), "Morph", juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.0f,
        Attributes().withStringFromValueFunction ([] (float v, int) { return formatMorph (v); })
            .withValueFromStringFunction ([] (const juce::String& s) { return s.getFloatValue() / 100.0f; })));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID (poles, 1), "Poles", juce::NormalisableRange<float> (1.0f, 4.0f, 0.01f), 2.0f,
        Attributes().withStringFromValueFunction ([] (float v, int) {
            return juce::String (v, 1) + " (" + juce::String (juce::roundToInt (v * 12.0f)) + " dB/oct)";
        })));

    layout.add (dbParam (filterDrive, "Filter Drive", -24.0f, 24.0f, 0.0f));
    layout.add (dbParam (filterLevel, "Filter Level", -24.0f, 12.0f, 0.0f));

    // Mackity
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (mackOn, 1), "Mackity On", true));
    layout.add (dbParam (mackDrive, "Mackity Drive", -12.0f, 40.0f, 0.0f));
    layout.add (dbParam (mackOut, "Mackity Out", -24.0f, 0.0f, 0.0f));

    // Master
    layout.add (percentParam (mix, "Mix", 1.0f));
    layout.add (dbParam (output, "Output", -24.0f, 12.0f, 0.0f));

    // LFO
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (lfoSync, 1), "LFO Sync", true));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID (lfoRate, 1), "LFO Rate", logRange (0.02f, 20.0f), 1.0f,
        Attributes().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) {
            return juce::String (v, v < 1.0f ? 2 : 1) + " Hz";
        })));

    juce::StringArray divisionNames;
    for (const auto& d : zm::syncDivisions)
        divisionNames.add (d.name);
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID (lfoDivision, 1), "LFO Division", divisionNames, zm::defaultSyncDivision));

    juce::StringArray shapeNames;
    for (const auto* s : zm::lfoShapeNames)
        shapeNames.add (s);
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID (lfoShape, 1), "LFO Shape", shapeNames, 0));

    layout.add (percentParam (lfoDepth, "LFO Depth", 0.0f));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID (lfoTarget, 1), "LFO Target", lfoTargetNames, 0));

    // Post filter (second Z filter after Mackity) and feedback loop.
    layout.add (percentParam (postAmount, "Filter 2 Amount", 0.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID (postCutoff, 1), "Filter 2 Cutoff", logRange (20.0f, 20000.0f), 4000.0f,
        Attributes().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return formatHz (v); })
            .withValueFromStringFunction ([] (const juce::String& s) {
                const auto v = s.getFloatValue();
                return s.containsIgnoreCase ("k") ? v * 1000.0f : v;
            })));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID (postMorph, 1), "Filter 2 Morph", juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.0f,
        Attributes().withStringFromValueFunction ([] (float v, int) { return formatMorph (v); })
            .withValueFromStringFunction ([] (const juce::String& s) { return s.getFloatValue() / 100.0f; })));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID (postPoles, 1), "Filter 2 Poles", juce::NormalisableRange<float> (1.0f, 4.0f, 0.01f), 1.0f,
        Attributes().withStringFromValueFunction ([] (float v, int) {
            return juce::String (v, 1) + " (" + juce::String (juce::roundToInt (v * 12.0f)) + " dB/oct)";
        })));
    layout.add (percentParam (feedback, "Feedback", 0.0f));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID (routing, 1), "Routing", routingNames, 0));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID (lfoFilter, 1), "LFO Filter", lfoFilterNames, 0));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID (oversampling, 1), "Oversampling",
                                                              oversamplingNames, defaultOversampling));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID (lfoRetrig, 1), "LFO Retrigger", lfoRetrigNames, 0));
    layout.add (dbParam (lfoThreshold, "LFO Threshold", -60.0f, 0.0f, -24.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (filterLink, 1), "Link Filter 2", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (lfoOn, 1), "LFO On", true));

    return layout;
}
} // namespace params
