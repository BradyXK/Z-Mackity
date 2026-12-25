#pragma once

#include "../PluginProcessor.h"
#include "LookAndFeel.h"

namespace ui
{
// Filter magnitude response. Draws the set position faintly and the live
// (LFO-modulated) position on top, with a LP-BP-HP morph strip underneath.
class ResponseDisplay : public juce::Component
{
public:
    explicit ResponseDisplay (ZMackityProcessor& p) : proc (p) {}

    void paint (juce::Graphics& g) override
    {
        auto* lnf = dynamic_cast<LookAndFeel*> (&getLookAndFeel());
        const float s = lnf != nullptr ? lnf->scale : 1.0f;
        auto font = [&] (float size, bool bold = false) {
            return juce::Font (juce::FontOptions (size * s, bold ? juce::Font::bold : juce::Font::plain));
        };

        auto bounds = getLocalBounds().toFloat();
        g.setColour (colours::screen);
        g.fillRoundedRectangle (bounds, 6.0f * s);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f * s, 1.0f);

        auto strip = bounds.removeFromBottom (34.0f * s).reduced (14.0f * s, 6.0f * s);
        auto plot = bounds.reduced (10.0f * s, 10.0f * s).withTrimmedBottom (14.0f * s);

        const double sr = proc.live.sampleRate.load();      // host rate (sets the Airwindows voicing)
        const double rate = proc.live.processRate.load();   // oversampled rate the filters run at
        const float setCutoff = proc.apvts.getRawParameterValue (params::cutoff)->load();
        const float setMorph = proc.apvts.getRawParameterValue (params::morph)->load();
        const float stages = proc.apvts.getRawParameterValue (params::poles)->load();
        const float liveCutoff = proc.live.cutoffHz.load();
        const float liveMorph = proc.live.morph.load();

        auto xForHz = [&] (double hz) {
            return plot.getX() + (float) (std::log (hz / 20.0) / std::log (1000.0)) * plot.getWidth();
        };
        constexpr float topDb = 12.0f, bottomDb = -48.0f;
        auto yForDb = [&] (float db) {
            return juce::jmap (juce::jlimit (bottomDb, topDb, db), topDb, bottomDb, plot.getY(), plot.getBottom());
        };

        // Grid.
        g.setFont (font (10.5f));
        for (double hz : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            const float x = xForHz (hz);
            const bool major = hz == 100.0 || hz == 1000.0 || hz == 10000.0;
            g.setColour (colours::panelEdge.withAlpha (major ? 0.9f : 0.45f));
            g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());
            if (major)
            {
                g.setColour (colours::dim);
                g.drawText (hz >= 1000.0 ? juce::String (hz / 1000.0) + "k" : juce::String ((int) hz),
                            juce::Rectangle<float> (40.0f * s, 14.0f * s).withCentre ({ x, plot.getBottom() + 9.0f * s }),
                            juce::Justification::centred);
            }
        }
        for (float db : { 0.0f, -12.0f, -24.0f, -36.0f })
        {
            const float y = yForDb (db);
            g.setColour (colours::panelEdge.withAlpha (db == 0.0f ? 0.9f : 0.45f));
            g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
            g.setColour (colours::dim);
            g.drawText (juce::String ((int) db) + " dB", juce::Rectangle<float> (plot.getX() + 4.0f * s, y - 13.0f * s, 60.0f * s, 12.0f * s),
                        juce::Justification::centredLeft);
        }

        // In the parallel modes each filter is drawn at its balance gain; in serial, filter 2 is
        // drawn as the blend it applies after Mackity.
        const bool parallelMode = (int) proc.apvts.getRawParameterValue (params::routing)->load() != (int) params::Routing::Serial;
        const float amountParam = proc.apvts.getRawParameterValue (params::postAmount)->load();
        const double gain1 = parallelMode ? juce::jmin (1.0f, 2.0f * (1.0f - amountParam)) : 1.0;
        const double gain2 = juce::jmin (1.0f, 2.0f * amountParam);

        auto curve = [&] (float cutoff, float morph, double gain) {
            const auto c = zm::ZMorphFilter::computeCoeffs (cutoff, morph, rate, sr);
            juce::Path p;
            const int steps = juce::jmax (64, (int) plot.getWidth() / 2);
            for (int i = 0; i <= steps; ++i)
            {
                const double hz = 20.0 * std::pow (1000.0, (double) i / steps);
                const float db = (float) juce::Decibels::gainToDecibels (gain * zm::ZMorphFilter::magnitude (c, stages, hz, rate), -120.0);
                const juce::Point<float> pt { xForHz (hz), yForDb (db) };
                if (i == 0)
                    p.startNewSubPath (pt);
                else
                    p.lineTo (pt);
            }
            return p;
        };

        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());

        const bool modulated = std::abs (liveCutoff - setCutoff) > 0.5f || std::abs (liveMorph - setMorph) > 0.002f;
        if (modulated)
        {
            g.setColour (colours::text.withAlpha (0.28f));
            g.strokePath (curve (setCutoff, setMorph, gain1), juce::PathStrokeType (1.2f * s));
        }

        auto live = curve (liveCutoff, liveMorph, gain1);
        juce::Path fill (live);
        fill.lineTo (plot.getRight(), plot.getBottom());
        fill.lineTo (plot.getX(), plot.getBottom());
        fill.closeSubPath();
        g.setGradientFill (juce::ColourGradient (colours::filter.withAlpha (0.28f), 0.0f, plot.getY(),
                                                 colours::filter.withAlpha (0.0f), 0.0f, plot.getBottom(), false));
        g.fillPath (fill);
        g.setColour (colours::filter);
        g.strokePath (live, juce::PathStrokeType (2.2f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Post filter, blended by its amount.
        const float postAmount = proc.apvts.getRawParameterValue (params::postAmount)->load();
        if (postAmount > 0.0f)
        {
            const auto pc = zm::ZMorphFilter::computeCoeffs (proc.live.postCutoffHz.load(), proc.live.postMorph.load(), rate, sr);
            const float postStages = proc.live.postPoles.load();
            juce::Path post;
            const int steps = juce::jmax (64, (int) plot.getWidth() / 2);
            for (int i = 0; i <= steps; ++i)
            {
                const double hz = 20.0 * std::pow (1000.0, (double) i / steps);
                const double h = zm::ZMorphFilter::magnitude (pc, postStages, hz, rate);
                const double m = parallelMode ? gain2 * h : (1.0 - postAmount) + postAmount * h;
                const juce::Point<float> pt { xForHz (hz), yForDb ((float) juce::Decibels::gainToDecibels (m, -120.0)) };
                if (i == 0)
                    post.startNewSubPath (pt);
                else
                    post.lineTo (pt);
            }
            g.setColour (colours::post.withAlpha (0.5f + 0.5f * postAmount));
            g.strokePath (post, juce::PathStrokeType (1.8f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Cutoff marker.
        const float cx = xForHz (liveCutoff);
        g.setColour (colours::filter.withAlpha (0.5f));
        const float dashes[] = { 3.0f * s, 4.0f * s };
        g.drawDashedLine ({ cx, plot.getY(), cx, plot.getBottom() }, dashes, 2, 1.0f);
        g.restoreState();

        g.setColour (colours::text);
        g.setFont (font (12.0f, true));
        const float labelW = 70.0f * s;
        const float lx = juce::jlimit (plot.getX(), plot.getRight() - labelW, cx + 6.0f * s);
        g.drawText (params::formatHz (liveCutoff), juce::Rectangle<float> (lx, plot.getY() + 4.0f * s, labelW, 14.0f * s),
                    juce::Justification::centredLeft);

        // Morph strip: LP ---- BP ---- HP.
        const float labelSpace = 26.0f * s;
        auto line = strip.withTrimmedLeft (labelSpace).withTrimmedRight (labelSpace);
        const float ly = line.getCentreY();
        g.setColour (colours::track);
        g.fillRoundedRectangle (line.withHeight (4.0f * s).withCentre ({ line.getCentreX(), ly }), 2.0f * s);

        auto xForMorph = [&] (float m) { return line.getX() + m * line.getWidth(); };
        g.setFont (font (11.0f, true));
        const char* names[] = { "LP", "BP", "HP" };
        for (int i = 0; i < 3; ++i)
        {
            const float x = xForMorph ((float) i * 0.5f);
            const float weight = (float) (i == 0 ? zm::morphWeights (liveMorph).lp
                                                 : i == 1 ? zm::morphWeights (liveMorph).bp : zm::morphWeights (liveMorph).hp);
            g.setColour (colours::dim.interpolatedWith (colours::filter, weight));
            if (i == 1)
            {
                g.fillRect (juce::Rectangle<float> (1.0f, 10.0f * s).withCentre ({ x, ly }));
                g.drawText (names[i], juce::Rectangle<float> (30.0f * s, 12.0f * s).withCentre ({ x, ly - 11.0f * s }),
                            juce::Justification::centred);
            }
            else
            {
                const float tx = i == 0 ? strip.getX() : strip.getRight() - labelSpace;
                g.drawText (names[i], juce::Rectangle<float> (tx, ly - 7.0f * s, labelSpace - 4.0f * s, 14.0f * s),
                            i == 0 ? juce::Justification::centredLeft : juce::Justification::centredRight);
            }
        }

        const float dotR = 6.0f * s;
        if (modulated)
        {
            g.setColour (colours::text.withAlpha (0.35f));
            g.drawEllipse (juce::Rectangle<float> (dotR * 2, dotR * 2).withCentre ({ xForMorph (setMorph), ly }), 1.2f);
        }
        g.setColour (colours::filter);
        g.fillEllipse (juce::Rectangle<float> (dotR * 2, dotR * 2).withCentre ({ xForMorph (liveMorph), ly }));
    }

private:
    ZMackityProcessor& proc;
};

// One cycle of the LFO shape with a dot at the current phase.
class LfoDisplay : public juce::Component
{
public:
    explicit LfoDisplay (ZMackityProcessor& p) : proc (p) {}

    void paint (juce::Graphics& g) override
    {
        auto* lnf = dynamic_cast<LookAndFeel*> (&getLookAndFeel());
        const float s = lnf != nullptr ? lnf->scale : 1.0f;

        auto bounds = getLocalBounds().toFloat();
        g.setColour (colours::screen);
        g.fillRoundedRectangle (bounds, 5.0f * s);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (bounds.reduced (0.5f), 5.0f * s, 1.0f);

        auto r = bounds.reduced (8.0f * s, 7.0f * s);
        const auto shape = (zm::LfoShape) juce::jlimit (0, (int) zm::lfoShapeNames.size() - 1,
                                                        (int) proc.apvts.getRawParameterValue (params::lfoShape)->load());
        const float depth = proc.apvts.getRawParameterValue (params::lfoDepth)->load();

        auto yFor = [&] (double v) { return juce::jmap ((float) v, -1.0f, 1.0f, r.getBottom(), r.getY()); };

        g.setColour (colours::panelEdge);
        g.drawHorizontalLine (juce::roundToInt (r.getCentreY()), r.getX(), r.getRight());

        // S&H: show a fixed illustrative step pattern.
        static constexpr double steps[] = { 0.6, -0.3, 0.9, -0.8, 0.1, -0.5, 0.4, -0.1 };
        juce::Path p;
        const int n = juce::jmax (32, (int) r.getWidth());
        for (int i = 0; i <= n; ++i)
        {
            const double ph = (double) i / n;
            const double v = shape == zm::LfoShape::SampleHold ? steps[juce::jmin (7, (int) (ph * 8.0))]
                                                               : zm::TempoLfo::shapeValue (shape, ph, 0.0);
            const juce::Point<float> pt { r.getX() + (float) ph * r.getWidth(), yFor (v) };
            if (i == 0)
                p.startNewSubPath (pt);
            else
                p.lineTo (pt);
        }
        const bool active = depth > 0.0f && proc.apvts.getRawParameterValue (params::lfoOn)->load() > 0.5f;
        g.setColour (colours::lfo.withAlpha (active ? 1.0f : 0.45f));
        g.strokePath (p, juce::PathStrokeType (1.8f * s, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

        const float phase = proc.live.lfoPhase.load();
        const float x = r.getX() + phase * r.getWidth();
        const float dotR = 4.5f * s;
        g.setColour (colours::text);
        g.fillEllipse (juce::Rectangle<float> (dotR * 2, dotR * 2).withCentre ({ x, yFor (proc.live.lfoValue.load()) }));

        // Retrigger lamp, top right: lit briefly on each retrigger.
        if (proc.apvts.getRawParameterValue (params::lfoRetrig)->load() > 0.5f)
        {
            const auto lamp = juce::Rectangle<float> (6.0f * s, 6.0f * s)
                                  .withCentre ({ bounds.getRight() - 8.0f * s, bounds.getY() + 8.0f * s });
            g.setColour (flash > 0 ? colours::lfo.brighter (0.6f) : colours::panelEdge);
            g.fillEllipse (lamp);
        }
    }

    // Called from the editor's timer: lights the lamp for a few frames after a retrigger.
    void pollRetrigger()
    {
        const auto count = proc.live.retrigCount.load (std::memory_order_relaxed);
        if (count != lastRetrigCount)
        {
            lastRetrigCount = count;
            flash = 4;
        }
        else if (flash > 0)
        {
            --flash;
        }
    }

private:
    ZMackityProcessor& proc;
    uint32_t lastRetrigCount = 0;
    int flash = 0;
};
} // namespace ui
