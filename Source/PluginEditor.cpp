#include "PluginEditor.h"

using namespace ui;

ZMackityEditor::ZMackityEditor (ZMackityProcessor& p)
    : AudioProcessorEditor (&p),
      proc (p),
      response (p),
      lfoDisplay (p),
      cutoff (p.apvts, params::cutoff, "Cutoff", colours::filter),
      morph (p.apvts, params::morph, "Morph", colours::filter),
      poles (p.apvts, params::poles, "Poles", colours::filter),
      filterDrive (p.apvts, params::filterDrive, "Drive", colours::filter),
      filterLevel (p.apvts, params::filterLevel, "Level", colours::filter),
      mackDrive (p.apvts, params::mackDrive, "Drive", colours::mackity),
      mackOut (p.apvts, params::mackOut, "Out", colours::mackity),
      lfoRate (p.apvts, params::lfoRate, "Rate", colours::lfo),
      lfoDivision (p.apvts, params::lfoDivision, "Rate", colours::lfo),
      lfoDepth (p.apvts, params::lfoDepth, "Depth", colours::lfo),
      mix (p.apvts, params::mix, "Mix", colours::text),
      output (p.apvts, params::output, "Output", colours::text),
      postAmount (p.apvts, params::postAmount, "Amount", colours::post),
      postCutoff (p.apvts, params::postCutoff, "Cutoff", colours::post),
      postMorph (p.apvts, params::postMorph, "Morph", colours::post),
      postPoles (p.apvts, params::postPoles, "Poles", colours::post),
      feedback (p.apvts, params::feedback, "Feedback", colours::feedback),
      mackOnAttachment (p.apvts, params::mackOn, mackOn),
      lfoSyncAttachment (p.apvts, params::lfoSync, lfoSync)
{
    setLookAndFeel (&lnf);

    for (auto* c : std::initializer_list<juce::Component*> { &response, &lfoDisplay, &cutoff, &morph, &poles, &filterDrive,
                                                            &filterLevel, &mackDrive, &mackOut, &lfoRate, &lfoDivision,
                                                            &lfoDepth, &mix, &output, &mackOn, &lfoSync, &lfoShape,
                                                            &postAmount, &postCutoff, &postMorph, &postPoles, &feedback })
        addAndMakeVisible (c);

    mackOn.setColour (juce::ToggleButton::tickColourId, colours::mackity);
    lfoSync.setColour (juce::ToggleButton::tickColourId, colours::lfo);

    for (size_t i = 0; i < zm::lfoShapeNames.size(); ++i)
        lfoShape.addItem (zm::lfoShapeNames[i], (int) i + 1);
    shapeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, params::lfoShape, lfoShape);

    for (size_t i = 0; i < targetButtons.size(); ++i)
    {
        auto& b = targetButtons[i];
        b.setButtonText (params::lfoTargetNames[(int) i].toUpperCase());
        b.setColour (juce::TextButton::buttonOnColourId, colours::lfo);
        b.onClick = [this, i] {
            if (auto* param = proc.apvts.getParameter (params::lfoTarget))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->convertTo0to1 ((float) i));
                param->endChangeGesture();
            }
        };
        addAndMakeVisible (b);
    }

    setResizable (true, true);
    setResizeLimits (baseWidth * 3 / 4, baseHeight * 3 / 4, baseWidth * 2, baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) baseWidth / baseHeight);
    setSize (baseWidth, baseHeight);

    timerCallback();
    startTimerHz (30);
}

ZMackityEditor::~ZMackityEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void ZMackityEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    const float s = scale;
    g.setColour (colours::text);
    g.setFont (lnf.font (26.0f, true));
    g.drawText ("Z-MACKITY", juce::Rectangle<float> (24 * s, 12 * s, 200 * s, 34 * s), juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.setFont (lnf.font (13.0f));
    g.drawText (juce::CharPointer_UTF8 ("Z-plane morph filter  \xe2\x86\x92  Mackity drive"),
                juce::Rectangle<float> (184 * s, 12 * s, 400 * s, 34 * s), juce::Justification::centredLeft);
    g.drawText (juce::String (juce::CharPointer_UTF8 ("Airwindows DSP \xc2\xb7 v")) + JucePlugin_VersionString, juce::Rectangle<float> (640 * s, 12 * s, 296 * s, 34 * s),
                juce::Justification::centredRight);

    for (const auto& panel : panels)
    {
        g.setColour (colours::panel);
        g.fillRoundedRectangle (panel.bounds, 8.0f * s);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (panel.bounds.reduced (0.5f), 8.0f * s, 1.0f);
        if (panel.title.isNotEmpty())
        {
            g.setColour (panel.accent);
            g.fillRect (panel.bounds.getX() + 16 * s, panel.bounds.getY() + 14 * s, 3 * s, 14 * s);
            g.setFont (lnf.font (13.0f, true));
            g.drawText (panel.title, juce::Rectangle<float> (panel.bounds.getX() + 26 * s, panel.bounds.getY() + 10 * s, 200 * s, 22 * s),
                        juce::Justification::centredLeft);
        }
    }

    drawRouting (g, routingArea);
}

// Small signal-flow diagram: FILTER -> MACKITY -> POST, with the feedback loop.
// Blocks and paths light up as they're engaged.
void ZMackityEditor::drawRouting (juce::Graphics& g, juce::Rectangle<float> area)
{
    const float s = scale;
    auto value = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const float fb = value (params::feedback);
    const float post = value (params::postAmount);
    const bool mackityOn = value (params::mackOn) > 0.5f;

    const float boxW = area.getWidth() * 0.62f, boxH = 22.0f * s;
    const float boxX = area.getX() + 6.0f * s;
    const float gap = (area.getHeight() - 3.0f * boxH) / 2.0f;
    auto box = [&] (int i) { return juce::Rectangle<float> (boxX, area.getY() + i * (boxH + gap), boxW, boxH); };

    auto arrowDown = [&] (juce::Rectangle<float> from, juce::Rectangle<float> to, juce::Colour c) {
        g.setColour (c);
        g.drawArrow ({ from.getCentreX(), from.getBottom() + 1.0f, to.getCentreX(), to.getY() - 1.0f }, 1.5f * s, 7.0f * s, 6.0f * s);
    };

    const auto filterBox = box (0), mackBox = box (1), postBox = box (2);
    arrowDown (filterBox, mackBox, colours::dim);
    arrowDown (mackBox, postBox, colours::post.withAlpha (0.25f + 0.75f * post).interpolatedWith (colours::dim, 1.0f - post));

    // Feedback loop on the right: Mackity out -> back up into the filter.
    const float loopX = boxX + boxW + 22.0f * s;
    const auto fbColour = fb > 0.0f ? colours::feedback.withAlpha (0.35f + 0.65f * fb) : colours::dim.withAlpha (0.35f);
    juce::Path loop;
    loop.startNewSubPath (mackBox.getRight(), mackBox.getCentreY());
    loop.lineTo (loopX, mackBox.getCentreY());
    loop.lineTo (loopX, filterBox.getCentreY());
    g.setColour (fbColour);
    g.strokePath (loop, juce::PathStrokeType ((fb > 0.0f ? 1.5f + 1.5f * fb : 1.2f) * s));
    g.drawArrow ({ loopX, filterBox.getCentreY(), filterBox.getRight() + 1.0f, filterBox.getCentreY() },
                 (fb > 0.0f ? 1.5f + 1.5f * fb : 1.2f) * s, 7.0f * s, 6.0f * s);
    g.setFont (lnf.font (10.0f, true));
    g.drawText (juce::String (juce::roundToInt (fb * 100.0f)) + "%",
                juce::Rectangle<float> (loopX - 16.0f * s, (filterBox.getBottom() + mackBox.getY()) * 0.5f - 7.0f * s, 40.0f * s, 14.0f * s)
                    .translated (12.0f * s, 0.0f),
                juce::Justification::centredLeft);

    auto drawBox = [&] (juce::Rectangle<float> r, const juce::String& name, juce::Colour c, float level) {
        g.setColour (colours::screen);
        g.fillRoundedRectangle (r, 4.0f * s);
        g.setColour (c.withAlpha (0.2f + 0.8f * level));
        g.drawRoundedRectangle (r, 4.0f * s, 1.3f * s);
        g.setColour (level > 0.0f ? colours::text : colours::dim);
        g.setFont (lnf.font (11.0f, true));
        g.drawText (name, r, juce::Justification::centred);
    };
    drawBox (filterBox, "FILTER", colours::filter, 1.0f);
    drawBox (mackBox, "MACKITY", colours::mackity, mackityOn ? 1.0f : 0.0f);
    drawBox (postBox, "POST " + juce::String (juce::roundToInt (post * 100.0f)) + "%", colours::post, post);
}

void ZMackityEditor::resized()
{
    scale = (float) getWidth() / (float) baseWidth;
    lnf.scale = scale;
    const float s = scale;

    auto R = [s] (float x, float y, float w, float h) {
        return juce::Rectangle<float> (x * s, y * s, w * s, h * s);
    };
    auto place = [&] (juce::Component& c, float x, float y, float w, float h) { c.setBounds (R (x, y, w, h).toNearestInt()); };

    panels = {
        { R (16, 60, 600, 564), "Z-PLANE FILTER", colours::filter },
        { R (628, 60, 316, 200), "MACKITY", colours::mackity },
        { R (628, 272, 316, 240), "LFO", colours::lfo },
        { R (628, 524, 316, 100), {}, colours::text },
        { R (16, 636, 600, 172), "POST FILTER", colours::post },
        { R (628, 636, 316, 172), "FEEDBACK", colours::feedback },
    };

    // Post filter and feedback panels.
    place (postAmount, 32, 668, 142, 132);
    place (postCutoff, 174, 668, 142, 132);
    place (postMorph, 316, 668, 142, 132);
    place (postPoles, 458, 668, 142, 132);
    place (feedback, 640, 668, 118, 132);
    routingArea = R (772, 678, 160, 116);

    // Filter panel.
    place (response, 32, 96, 568, 340);
    place (cutoff, 34, 450, 130, 166);
    place (morph, 170, 450, 130, 166);
    place (poles, 306, 466, 96, 136);
    place (filterDrive, 404, 466, 96, 136);
    place (filterLevel, 502, 466, 96, 136);

    // Mackity panel.
    place (mackOn, 862, 70, 66, 24);
    place (mackDrive, 652, 98, 140, 154);
    place (mackOut, 800, 112, 120, 132);

    // LFO panel.
    place (lfoSync, 744, 282, 74, 24);
    place (lfoShape, 826, 282, 102, 24);
    place (lfoDisplay, 644, 314, 284, 56);
    place (lfoRate, 652, 374, 130, 104);
    place (lfoDivision, 652, 374, 130, 104);
    place (lfoDepth, 798, 374, 120, 104);
    for (size_t i = 0; i < targetButtons.size(); ++i)
        place (targetButtons[i], 644 + (float) i * 96, 482, 92, 22);

    // Master.
    place (mix, 656, 528, 120, 92);
    place (output, 798, 528, 120, 92);

    for (auto* k : { &cutoff, &morph, &poles, &filterDrive, &filterLevel, &mackDrive, &mackOut, &lfoRate, &lfoDivision,
                     &lfoDepth, &mix, &output, &postAmount, &postCutoff, &postMorph, &postPoles, &feedback })
        k->setScale (s);

    // Fonts depend on scale; rebuild cached text layouts.
    lfoShape.lookAndFeelChanged();
    for (auto* k : { &cutoff, &morph, &poles, &filterDrive, &filterLevel, &mackDrive, &mackOut, &lfoRate, &lfoDivision,
                     &lfoDepth, &mix, &output, &postAmount, &postCutoff, &postMorph, &postPoles, &feedback })
        k->slider.lookAndFeelChanged();
}

void ZMackityEditor::setModulation (Knob& knob, const char* paramId, float liveValue, bool active)
{
    auto& props = knob.slider.getProperties();
    const bool had = props.contains (modPosition);
    if (active)
    {
        const auto* param = proc.apvts.getParameter (paramId);
        const auto& range = param->getNormalisableRange();
        const float clamped = juce::jlimit (range.start, range.end, liveValue);
        const double pos = param->convertTo0to1 (clamped);
        if (! had || std::abs ((double) props[modPosition] - pos) > 1e-4)
        {
            props.set (modPosition, pos);
            knob.slider.repaint();
        }
    }
    else if (had)
    {
        props.remove (modPosition);
        knob.slider.repaint();
    }
}

void ZMackityEditor::timerCallback()
{
    const bool sync = proc.apvts.getRawParameterValue (params::lfoSync)->load() > 0.5f;
    lfoRate.setVisible (! sync);
    lfoDivision.setVisible (sync);

    const int target = (int) proc.apvts.getRawParameterValue (params::lfoTarget)->load();
    for (size_t i = 0; i < targetButtons.size(); ++i)
        targetButtons[i].setToggleState ((int) i == target, juce::dontSendNotification);

    const bool lfoOn = proc.apvts.getRawParameterValue (params::lfoDepth)->load() > 0.0f;
    setModulation (cutoff, params::cutoff, proc.live.cutoffHz.load(), lfoOn && target == (int) params::LfoTarget::Cutoff);
    setModulation (morph, params::morph, proc.live.morph.load(), lfoOn && target == (int) params::LfoTarget::Morph);
    setModulation (mackDrive, params::mackDrive, proc.live.mackDriveDb.load(), lfoOn && target == (int) params::LfoTarget::Drive);

    const bool mackityOn = proc.apvts.getRawParameterValue (params::mackOn)->load() > 0.5f;
    mackDrive.setAlpha (mackityOn ? 1.0f : 0.45f);
    mackOut.setAlpha (mackityOn ? 1.0f : 0.45f);

    const bool postOn = proc.apvts.getRawParameterValue (params::postAmount)->load() > 0.0f;
    for (auto* k : { &postCutoff, &postMorph, &postPoles })
        k->setAlpha (postOn ? 1.0f : 0.45f);

    response.repaint();
    lfoDisplay.repaint();
    repaint (routingArea.expanded (4.0f).toNearestInt());
}
