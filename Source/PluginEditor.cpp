#include "PluginEditor.h"

#include "dsp/FeedbackPredictor.h"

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
      lfoThreshold (p.apvts, params::lfoThreshold, "Thresh", colours::lfo),
      mix (p.apvts, params::mix, "Mix", colours::text),
      output (p.apvts, params::output, "Output", colours::text),
      postAmount (p.apvts, params::postAmount, "Amount", colours::post),
      postCutoff (p.apvts, params::postCutoff, "Cutoff", colours::post),
      postMorph (p.apvts, params::postMorph, "Morph", colours::post),
      postPoles (p.apvts, params::postPoles, "Poles", colours::post),
      feedback (p.apvts, params::feedback, "Feedback", colours::feedback),
      presetBar (p.presets, dialog),
      mackOnAttachment (p.apvts, params::mackOn, mackOn),
      lfoSyncAttachment (p.apvts, params::lfoSync, lfoSync),
      linkAttachment (p.apvts, params::filterLink, linkFilters),
      lfoOnAttachment (p.apvts, params::lfoOn, lfoOn)
{
    setLookAndFeel (&lnf);

    for (auto* c : std::initializer_list<juce::Component*> { &response, &lfoDisplay, &cutoff, &morph, &poles, &filterDrive,
                                                            &filterLevel, &mackDrive, &mackOut, &lfoRate, &lfoDivision,
                                                            &lfoDepth, &lfoThreshold, &mix, &output, &mackOn, &lfoSync, &lfoShape,
                                                            &postAmount, &postCutoff, &postMorph, &postPoles, &feedback })
        addAndMakeVisible (c);

    mackOn.setColour (juce::ToggleButton::tickColourId, colours::mackity);
    lfoSync.setColour (juce::ToggleButton::tickColourId, colours::lfo);

    for (size_t i = 0; i < zm::lfoShapeNames.size(); ++i)
        lfoShape.addItem (zm::lfoShapeNames[i], (int) i + 1);
    shapeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, params::lfoShape, lfoShape);

    // Retrigger: item IDs 1..3 match the parameter's choices; the heading doesn't take an ID.
    lfoRetrig.addSectionHeading ("Retrigger");
    lfoRetrig.addItem ("Free Run", 1);
    lfoRetrig.addItem ("Transient", 2);
    lfoRetrig.addItem ("MIDI Note", 3);
    retrigAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, params::lfoRetrig, lfoRetrig);
    addAndMakeVisible (lfoRetrig);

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

    for (size_t i = 0; i < lfoFilterButtons.size(); ++i)
    {
        auto& b = lfoFilterButtons[i];
        b.setButtonText (params::lfoFilterNames[(int) i].toUpperCase());
        b.setColour (juce::TextButton::buttonOnColourId, colours::lfo);
        b.onClick = [this, i] {
            if (auto* param = proc.apvts.getParameter (params::lfoFilter))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->convertTo0to1 ((float) i));
                param->endChangeGesture();
            }
        };
        addAndMakeVisible (b);
    }

    for (size_t i = 0; i < oversamplingButtons.size(); ++i)
    {
        auto& b = oversamplingButtons[i];
        b.setButtonText (params::oversamplingNames[(int) i].toUpperCase());
        b.setColour (juce::TextButton::buttonOnColourId, colours::text);
        b.onClick = [this, i] {
            if (auto* param = proc.apvts.getParameter (params::oversampling))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->convertTo0to1 ((float) i));
                param->endChangeGesture();
            }
        };
        addAndMakeVisible (b);
    }

    for (size_t i = 0; i < routingButtons.size(); ++i)
    {
        auto& b = routingButtons[i];
        b.setButtonText (params::routingNames[(int) i].toUpperCase());
        b.setColour (juce::TextButton::buttonOnColourId, colours::post);
        b.onClick = [this, i] {
            if (auto* param = proc.apvts.getParameter (params::routing))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->convertTo0to1 ((float) i));
                param->endChangeGesture();
            }
        };
        addAndMakeVisible (b);
    }

    linkFilters.setColour (juce::ToggleButton::tickColourId, colours::post);
    addAndMakeVisible (linkFilters);
    lfoOn.setColour (juce::ToggleButton::tickColourId, colours::lfo);
    addAndMakeVisible (lfoOn);

    addAndMakeVisible (presetBar);
    addChildComponent (dialog); // added last so it sits on top

    setResizable (true, true);
    setResizeLimits (baseWidth * 3 / 4, baseHeight * 3 / 4, baseWidth * 2, baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) baseWidth / baseHeight);
    setSize (baseWidth, baseHeight);

    refreshFromParameters();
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
    g.setFont (lnf.font (24.0f, true));
    g.drawText ("Z-MACKITY", juce::Rectangle<float> (24 * s, 6 * s, 220 * s, 30 * s), juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.setFont (lnf.font (10.5f));
    g.drawText (juce::String (juce::CharPointer_UTF8 ("BradyXK Designs \xc2\xb7 Airwindows DSP \xc2\xb7 v")) + JucePlugin_VersionString,
                juce::Rectangle<float> (25 * s, 34 * s, 240 * s, 16 * s), juce::Justification::centredLeft);

    g.setFont (lnf.font (11.0f, true));
    g.drawText ("OVERSAMPLING", juce::Rectangle<float> (604 * s, 12 * s, 112 * s, 34 * s), juce::Justification::centredRight);
    const int latency = proc.live.latencySamples.load();
    g.setFont (lnf.font (10.0f));
    g.drawText (latency > 0 ? juce::String (latency) + " smp latency" : juce::String ("no latency"),
                juce::Rectangle<float> (604 * s, 30 * s, 112 * s, 20 * s), juce::Justification::centredRight);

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
    drawOscillationBadge (g);
}

void ZMackityEditor::updateOscillationPrediction()
{
    auto value = [this] (const char* id) { return (double) proc.apvts.getRawParameterValue (id)->load(); };
    const double rate = proc.live.processRate.load();
    const double voicing = proc.live.sampleRate.load();
    const auto routing = (params::Routing) juce::jlimit (0, 2, (int) value (params::routing));
    const double amount = value (params::postAmount);

    zm::LoopFilter f1, f2;
    f1.coeffs = zm::ZMorphFilter::computeCoeffs (proc.live.cutoffHz.load(), proc.live.morph.load(), rate, voicing);
    f1.stages = value (params::poles);
    f2.coeffs = zm::ZMorphFilter::computeCoeffs (proc.live.postCutoffHz.load(), proc.live.postMorph.load(), rate, voicing);
    f2.stages = proc.live.postPoles.load();
    f2.gain = 0.0;
    if (routing == params::Routing::Parallel)
    {
        f1.gain = juce::jmin (1.0, 2.0 * (1.0 - amount));
        f2.gain = juce::jmin (1.0, 2.0 * amount);
    }

    const double parallelScale = routing == params::Routing::Parallel ? (double) proc.live.parallelFeedbackScale.load() : 1.0;
    oscOnset = zm::FeedbackPredictor::onset (f1, f2, value (params::mackOn) > 0.5 ? 1.0 : 0.0, params::feedbackMaxGain * parallelScale,
                                             params::feedbackHighpassHz, rate);
    const double fb = proc.live.feedback.load();
    oscState = fb <= 0.0 ? 0 : fb >= oscOnset ? 2 : fb >= oscOnset - 0.08 ? 1 : 0;
}

// Status badge in the Feedback panel header: where the loop starts to self-oscillate (grey),
// close to it (amber, within 8%), or past it (red).
void ZMackityEditor::drawOscillationBadge (juce::Graphics& g)
{
    const float s = scale;
    const auto r = juce::Rectangle<float> (832 * s, 646 * s, 96 * s, 19 * s);
    const auto warn = juce::Colour (0xffffb347);
    juce::String text;
    if (oscState == 2)
    {
        g.setColour (colours::feedback.withAlpha (0.25f));
        g.fillRoundedRectangle (r.expanded (3.0f * s), 12.0f * s);
        g.setColour (colours::feedback);
        g.fillRoundedRectangle (r, 10.0f * s);
        g.setColour (colours::background);
        text = "SELF-OSC";
    }
    else
    {
        const auto c = oscState == 1 ? warn : colours::dim.withAlpha (0.8f);
        g.setColour (c);
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f * s, 1.2f * s);
        text = oscOnset > 1.0 ? juce::String ("NO SELF-OSC") : "OSC AT " + juce::String (juce::roundToInt (oscOnset * 100.0)) + "%";
    }
    g.setFont (lnf.font (10.5f, true));
    g.drawText (text, r, juce::Justification::centred);
}

// Small signal-flow diagram for the current routing mode, with the feedback loop.
// Blocks and paths light up as they're engaged.
void ZMackityEditor::drawRouting (juce::Graphics& g, juce::Rectangle<float> area)
{
    const float s = scale;
    auto value = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const float fb = proc.live.feedback.load(); // live, so LFO movement shows
    const float amount = value (params::postAmount);
    const bool mackityOn = value (params::mackOn) > 0.5f;
    const auto routing = (params::Routing) juce::jlimit (0, 2, (int) value (params::routing));

    // Coordinates below are in base pixels inside the 160 x 116 area.
    auto at = [&] (float x, float y, float w, float h) {
        return juce::Rectangle<float> (area.getX() + x * s, area.getY() + y * s, w * s, h * s);
    };
    auto pt = [&] (float x, float y) { return juce::Point<float> (area.getX() + x * s, area.getY() + y * s); };
    auto arrow = [&] (juce::Point<float> a, juce::Point<float> b, juce::Colour c, float width = 1.5f) {
        g.setColour (c);
        g.drawArrow ({ a, b }, width * s, 7.0f * s, 6.0f * s);
    };
    auto line = [&] (std::initializer_list<juce::Point<float>> points, juce::Colour c, float width) {
        juce::Path p;
        bool first = true;
        for (auto q : points)
        {
            if (first)
                p.startNewSubPath (q);
            else
                p.lineTo (q);
            first = false;
        }
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (width * s));
    };
    auto drawBox = [&] (juce::Rectangle<float> r, const juce::String& name, juce::Colour c, float level) {
        g.setColour (colours::screen);
        g.fillRoundedRectangle (r, 4.0f * s);
        g.setColour (c.withAlpha (0.2f + 0.8f * level));
        g.drawRoundedRectangle (r, 4.0f * s, 1.3f * s);
        g.setColour (level > 0.0f ? colours::text : colours::dim);
        g.setFont (lnf.font (10.5f, true));
        g.drawText (name, r, juce::Justification::centred);
    };

    const float fbWidth = fb > 0.0f ? 1.5f + 1.5f * fb : 1.2f;
    const auto fbColour = fb > 0.0f ? colours::feedback.withAlpha (0.35f + 0.65f * fb) : colours::dim.withAlpha (0.35f);
    const juce::String fbText = juce::String (juce::roundToInt (fb * 100.0f)) + "%";
    auto fbLine = [&] (std::initializer_list<juce::Point<float>> points, juce::Point<float> arrowFrom, juce::Point<float> arrowTo) {
        line (points, fbColour, fbWidth);
        arrow (arrowFrom, arrowTo, fbColour, fbWidth);
    };
    auto fbLabel = [&] (float x, float y) {
        g.setColour (fbColour);
        g.setFont (lnf.font (10.0f, true));
        g.drawText (fbText, at (x, y, 36, 14), juce::Justification::centredLeft);
    };
    auto levelColour = [&] (float level) {
        return colours::post.withAlpha (0.25f + 0.75f * level).interpolatedWith (colours::dim, 1.0f - level);
    };

    const float gain1 = juce::jmin (1.0f, 2.0f * (1.0f - amount));
    const float gain2 = juce::jmin (1.0f, 2.0f * amount);
    const float mackLevel = mackityOn ? 1.0f : 0.0f;

    switch (routing)
    {
        case params::Routing::Serial:
        {
            const auto f1 = at (4, 0, 100, 22), mk = at (4, 47, 100, 22), f2 = at (4, 94, 100, 22);
            arrow ({ f1.getCentreX(), f1.getBottom() }, { mk.getCentreX(), mk.getY() }, colours::dim);
            arrow ({ mk.getCentreX(), mk.getBottom() }, { f2.getCentreX(), f2.getY() }, levelColour (amount));
            fbLine ({ { mk.getRight(), mk.getCentreY() }, pt (126, 58), pt (126, 11) }, pt (126, 11), { f1.getRight(), f1.getCentreY() });
            fbLabel (130, 27);
            drawBox (f1, "FILTER 1", colours::filter, 1.0f);
            drawBox (mk, "MACKITY", colours::mackity, mackLevel);
            drawBox (f2, "FILTER 2 " + juce::String (juce::roundToInt (amount * 100.0f)) + "%", colours::post, amount);
            break;
        }
        case params::Routing::Parallel:
        {
            // Input bus splits into both filters; feedback joins the bus.
            const auto f1 = at (0, 16, 66, 22), f2 = at (74, 16, 66, 22), mk = at (20, 62, 100, 22);
            line ({ pt (33, 4), pt (107, 4) }, colours::dim, 1.5f);
            arrow (pt (33, 4), { f1.getCentreX(), f1.getY() }, colours::dim);
            arrow (pt (107, 4), { f2.getCentreX(), f2.getY() }, levelColour (gain2));
            arrow ({ f1.getCentreX(), f1.getBottom() }, { mk.getX() + 22 * s, mk.getY() }, colours::filter.withAlpha (0.25f + 0.75f * gain1));
            arrow ({ f2.getCentreX(), f2.getBottom() }, { mk.getRight() - 22 * s, mk.getY() }, levelColour (gain2));
            fbLine ({ { mk.getRight(), mk.getCentreY() }, pt (152, 73), pt (152, 4) }, pt (152, 4), pt (108, 4));
            fbLabel (126, 88);
            drawBox (f1, "FILT 1", colours::filter, gain1);
            drawBox (f2, "FILT 2", colours::post, gain2);
            drawBox (mk, "MACKITY", colours::mackity, mackLevel);
            g.setColour (colours::dim);
            g.setFont (lnf.font (10.0f, true));
            g.drawText ("SUM", at (52, 42, 36, 14), juce::Justification::centred);
            break;
        }
        case params::Routing::DirtyClean:
        {
            // Dirty path on the left (with feedback), clean path on the right, summed at the bottom.
            const auto f1 = at (14, 16, 64, 22), mk = at (14, 56, 64, 22), f2 = at (88, 16, 64, 22);
            const auto sum = at (71, 92, 20, 20);
            line ({ pt (46, 4), pt (120, 4) }, colours::dim, 1.5f);
            arrow (pt (46, 4), { f1.getCentreX(), f1.getY() }, colours::dim);
            arrow (pt (120, 4), { f2.getCentreX(), f2.getY() }, levelColour (gain2));
            arrow ({ f1.getCentreX(), f1.getBottom() }, { mk.getCentreX(), mk.getY() }, colours::dim);
            line ({ { mk.getCentreX(), mk.getBottom() }, { mk.getCentreX(), sum.getCentreY() } }, colours::mackity.withAlpha (0.25f + 0.75f * gain1), 1.5f);
            arrow ({ mk.getCentreX(), sum.getCentreY() }, { sum.getX(), sum.getCentreY() }, colours::mackity.withAlpha (0.25f + 0.75f * gain1));
            line ({ { f2.getCentreX(), f2.getBottom() }, { f2.getCentreX(), sum.getCentreY() } }, levelColour (gain2), 1.5f);
            arrow ({ f2.getCentreX(), sum.getCentreY() }, { sum.getRight(), sum.getCentreY() }, levelColour (gain2));
            fbLine ({ { mk.getX(), mk.getCentreY() }, pt (4, 67), pt (4, 27) }, pt (4, 27), { f1.getX(), f1.getCentreY() });
            fbLabel (0, 76);
            drawBox (f1, "FILT 1", colours::filter, gain1);
            drawBox (mk, "MACKITY", colours::mackity, mackLevel * gain1);
            drawBox (f2, "FILT 2", colours::post, gain2);
            g.setColour (colours::screen);
            g.fillEllipse (sum);
            g.setColour (colours::text);
            g.drawEllipse (sum, 1.2f * s);
            g.setFont (lnf.font (13.0f, true));
            g.drawText ("+", sum, juce::Justification::centred);
            g.setColour (colours::dim);
            g.setFont (lnf.font (9.5f, true));
            g.drawText ("CLEAN", at (100, 42, 44, 12), juce::Justification::centred);
            break;
        }
    }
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
        { R (628, 272, 316, 240), {}, colours::lfo }, // titled by its on/off button
        { R (628, 524, 316, 100), {}, colours::text },
        { R (16, 636, 600, 172), "FILTER 2", colours::post },
        { R (628, 636, 316, 172), "FEEDBACK", colours::feedback },
    };

    for (size_t i = 0; i < oversamplingButtons.size(); ++i)
        place (oversamplingButtons[i], 724 + (float) i * 54, 19, 50, 22);
    place (presetBar, 268, 18, 324, 24);
    dialog.setBounds (getLocalBounds());

    // Filter 2 and feedback panels.
    for (size_t i = 0; i < routingButtons.size(); ++i)
        place (routingButtons[i], 300 + (float) i * 104, 645, 100, 22);
    place (linkFilters, 140, 645, 80, 22);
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
    place (lfoOn, 642, 282, 56, 24);
    place (lfoSync, 702, 282, 64, 24);
    place (lfoShape, 770, 282, 74, 24);
    place (lfoRetrig, 848, 282, 80, 24);
    place (lfoDisplay, 644, 312, 284, 42);
    place (lfoRate, 644, 356, 96, 100);
    place (lfoDivision, 644, 356, 96, 100);
    place (lfoDepth, 738, 356, 96, 100);
    place (lfoThreshold, 832, 356, 96, 100);
    for (size_t i = 0; i < targetButtons.size(); ++i)
        place (targetButtons[i], 644 + (float) i * 72, 458, 68, 21);
    for (size_t i = 0; i < lfoFilterButtons.size(); ++i)
        place (lfoFilterButtons[i], 644 + (float) i * 96, 483, 92, 21);

    // Master.
    place (mix, 656, 528, 120, 92);
    place (output, 798, 528, 120, 92);

    for (auto* k : { &cutoff, &morph, &poles, &filterDrive, &filterLevel, &mackDrive, &mackOut, &lfoRate, &lfoDivision,
                     &lfoDepth, &lfoThreshold, &mix, &output, &postAmount, &postCutoff, &postMorph, &postPoles, &feedback })
        k->setScale (s);

    // Fonts depend on scale; rebuild cached text layouts.
    lfoShape.lookAndFeelChanged();
    lfoRetrig.lookAndFeelChanged();
    for (auto* k : { &cutoff, &morph, &poles, &filterDrive, &filterLevel, &mackDrive, &mackOut, &lfoRate, &lfoDivision,
                     &lfoDepth, &lfoThreshold, &mix, &output, &postAmount, &postCutoff, &postMorph, &postPoles, &feedback })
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

void ZMackityEditor::timerCallback() { refreshFromParameters(); }

void ZMackityEditor::refreshFromParameters()
{
    const bool sync = proc.apvts.getRawParameterValue (params::lfoSync)->load() > 0.5f;
    lfoRate.setVisible (! sync);
    lfoDivision.setVisible (sync);

    const int target = (int) proc.apvts.getRawParameterValue (params::lfoTarget)->load();
    for (size_t i = 0; i < targetButtons.size(); ++i)
        targetButtons[i].setToggleState ((int) i == target, juce::dontSendNotification);

    const bool lfoEnabled = proc.apvts.getRawParameterValue (params::lfoOn)->load() > 0.5f;
    const bool lfoActive = lfoEnabled && proc.apvts.getRawParameterValue (params::lfoDepth)->load() > 0.0f;
    for (auto* c : std::initializer_list<juce::Component*> { &lfoSync, &lfoShape, &lfoRetrig, &lfoDisplay, &lfoRate, &lfoDivision,
                                                            &lfoDepth, &targetButtons[0], &targetButtons[1], &targetButtons[2],
                                                            &targetButtons[3] })
        c->setAlpha (lfoEnabled ? 1.0f : 0.45f);
    const int lfoFilter = (int) proc.apvts.getRawParameterValue (params::lfoFilter)->load();
    const bool onFilter1 = lfoFilter != (int) params::LfoFilter::Filter2;
    const bool onFilter2 = lfoFilter != (int) params::LfoFilter::Filter1;
    const bool cutoffTarget = lfoActive && target == (int) params::LfoTarget::Cutoff;
    const bool morphTarget = lfoActive && target == (int) params::LfoTarget::Morph;
    setModulation (cutoff, params::cutoff, proc.live.cutoffHz.load(), cutoffTarget && onFilter1);
    setModulation (morph, params::morph, proc.live.morph.load(), morphTarget && onFilter1);
    // Linked: Filter 2's own knobs are ignored; their rings show the values it's actually using.
    const bool linked = proc.apvts.getRawParameterValue (params::filterLink)->load() > 0.5f;
    setModulation (postCutoff, params::postCutoff, proc.live.postCutoffHz.load(), linked || (cutoffTarget && onFilter2));
    setModulation (postMorph, params::postMorph, proc.live.postMorph.load(), linked || (morphTarget && onFilter2));
    setModulation (postPoles, params::postPoles, proc.live.postPoles.load(), linked);
    auto linkedText = [&] (const char* id, float v) {
        if (! linked)
            return juce::String();
        auto* param = proc.apvts.getParameter (id);
        return param->getText (param->convertTo0to1 (juce::jlimit (param->getNormalisableRange().start,
                                                                   param->getNormalisableRange().end, v)), 0);
    };
    postCutoff.setOverrideText (linkedText (params::postCutoff, proc.live.postCutoffHz.load()));
    postMorph.setOverrideText (linkedText (params::postMorph, proc.live.postMorph.load()));
    postPoles.setOverrideText (linkedText (params::postPoles, proc.live.postPoles.load()));
    for (auto* k : { &postCutoff, &postMorph, &postPoles })
        k->slider.setEnabled (! linked);

    // The filter selector only matters for Cutoff and Morph.
    const bool filterTarget = target == (int) params::LfoTarget::Cutoff || target == (int) params::LfoTarget::Morph;
    for (size_t i = 0; i < lfoFilterButtons.size(); ++i)
    {
        lfoFilterButtons[i].setToggleState ((int) i == lfoFilter, juce::dontSendNotification);
        lfoFilterButtons[i].setAlpha (filterTarget && lfoEnabled ? 1.0f : 0.4f);
    }
    const int retrig = (int) proc.apvts.getRawParameterValue (params::lfoRetrig)->load();
    lfoThreshold.setAlpha (retrig == (int) params::LfoRetrig::Transient && lfoEnabled ? 1.0f : 0.45f);
    lfoDisplay.pollRetrigger();

    setModulation (mackDrive, params::mackDrive, proc.live.mackDriveDb.load(), lfoActive && target == (int) params::LfoTarget::Drive);
    setModulation (feedback, params::feedback, proc.live.feedback.load(), lfoActive && target == (int) params::LfoTarget::Feedback);

    updateOscillationPrediction();
    {
        auto& props = feedback.slider.getProperties();
        const bool show = oscOnset <= 1.0; // amber zone on the Feedback knob from the onset up
        const double zonePos = juce::jlimit (0.0, 1.0, oscOnset);
        if (show && (! props.contains (ui::oscZone) || std::abs ((double) props[ui::oscZone] - zonePos) > 1e-3))
        {
            props.set (ui::oscZone, zonePos);
            feedback.slider.repaint();
        }
        else if (! show && props.contains (ui::oscZone))
        {
            props.remove (ui::oscZone);
            feedback.slider.repaint();
        }
    }
    repaint (juce::Rectangle<float> (820 * scale, 640 * scale, 116 * scale, 30 * scale).toNearestInt()); // badge

    const bool mackityOn = proc.apvts.getRawParameterValue (params::mackOn)->load() > 0.5f;
    mackDrive.setAlpha (mackityOn ? 1.0f : 0.45f);
    mackOut.setAlpha (mackityOn ? 1.0f : 0.45f);

    presetBar.refresh();

    const int oversampling = (int) proc.apvts.getRawParameterValue (params::oversampling)->load();
    for (size_t i = 0; i < oversamplingButtons.size(); ++i)
        oversamplingButtons[i].setToggleState ((int) i == oversampling, juce::dontSendNotification);
    repaint (juce::Rectangle<float> (600 * scale, 10 * scale, 120 * scale, 42 * scale).toNearestInt()); // latency text

    const int routing = (int) proc.apvts.getRawParameterValue (params::routing)->load();
    for (size_t i = 0; i < routingButtons.size(); ++i)
        routingButtons[i].setToggleState ((int) i == routing, juce::dontSendNotification);
    postAmount.label.setText (routing == (int) params::Routing::Serial ? "AMOUNT" : "BALANCE", juce::dontSendNotification);

    // Filter 2 is silent only in serial mode at 0% (in the parallel modes 0% = filter 1 only, too).
    const bool postOn = proc.apvts.getRawParameterValue (params::postAmount)->load() > 0.0f;
    for (auto* k : { &postCutoff, &postMorph, &postPoles })
        k->setAlpha (postOn ? 1.0f : 0.45f);

    response.repaint();
    lfoDisplay.repaint();
    repaint (routingArea.expanded (4.0f).toNearestInt());
}
