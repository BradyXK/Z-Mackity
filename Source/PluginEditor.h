#pragma once

#include "PluginProcessor.h"
#include "gui/Displays.h"
#include "gui/LookAndFeel.h"
#include "gui/PresetBar.h"

// A rotary knob with its name above and value below, bound to one parameter.
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const char* paramId, const juce::String& name, juce::Colour accent)
        : attachment (state, paramId, slider)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        if (auto* p = state.getParameter (paramId))
            slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
        slider.setPopupDisplayEnabled (false, false, nullptr);

        label.setText (name.toUpperCase(), juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, ui::colours::dim);
        label.setInterceptsMouseClicks (false, false);

        addAndMakeVisible (slider);
        addAndMakeVisible (label);
    }

    void setScale (float newScale)
    {
        scale = newScale;
        label.setFont (juce::Font (juce::FontOptions (11.5f * scale, juce::Font::bold)));
        resized();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromTop (juce::roundToInt (16.0f * scale)));
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, r.getWidth(), juce::roundToInt (18.0f * scale));
        slider.setBounds (r);
    }

    juce::Slider slider;
    juce::Label label;

private:
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    float scale = 1.0f;
};

class ZMackityEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ZMackityEditor (ZMackityProcessor&);
    ~ZMackityEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Syncs buttons, labels and modulation rings with the parameters (runs on a 30 Hz timer).
    void refreshFromParameters();

private:
    void timerCallback() override;
    void setModulation (Knob& knob, const char* paramId, float liveValue, bool active);

    static constexpr int baseWidth = 960;
    static constexpr int baseHeight = 820;

    ZMackityProcessor& proc;
    ui::LookAndFeel lnf;

    ui::ResponseDisplay response;
    ui::LfoDisplay lfoDisplay;

    Knob cutoff, morph, poles, filterDrive, filterLevel;
    Knob mackDrive, mackOut;
    Knob lfoRate, lfoDivision, lfoDepth;
    Knob mix, output;
    Knob postAmount, postCutoff, postMorph, postPoles, feedback;

    juce::ToggleButton mackOn { "ON" }, lfoSync { "SYNC" };
    juce::ComboBox lfoShape;
    std::array<juce::TextButton, 4> targetButtons;
    std::array<juce::TextButton, 3> routingButtons;
    std::array<juce::TextButton, 3> lfoFilterButtons;
    std::array<juce::TextButton, 4> oversamplingButtons;

    ui::Dialog dialog;
    ui::PresetBar presetBar;

    juce::AudioProcessorValueTreeState::ButtonAttachment mackOnAttachment, lfoSyncAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> shapeAttachment;

    struct Panel
    {
        juce::Rectangle<float> bounds;
        juce::String title;
        juce::Colour accent;
    };
    std::vector<Panel> panels;
    juce::Rectangle<float> routingArea;
    void drawRouting (juce::Graphics&, juce::Rectangle<float>);
    float scale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZMackityEditor)
};
