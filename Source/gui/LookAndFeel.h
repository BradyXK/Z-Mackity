#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace ui
{
namespace colours
{
    inline const juce::Colour background { 0xff111318 };
    inline const juce::Colour panel { 0xff1a1d24 };
    inline const juce::Colour panelEdge { 0xff2a2e38 };
    inline const juce::Colour track { 0xff2b303b };
    inline const juce::Colour screen { 0xff0c0e12 };
    inline const juce::Colour text { 0xffe7e9ef };
    inline const juce::Colour dim { 0xff8b91a1 };
    inline const juce::Colour filter { 0xff3fd0c9 };
    inline const juce::Colour mackity { 0xffff8a3d };
    inline const juce::Colour lfo { 0xffa77bff };
    inline const juce::Colour post { 0xffe8c35a };
    inline const juce::Colour feedback { 0xffff5d6c };
} // namespace colours

// Slider property set by the editor: the knob's live modulated position (0..1).
inline const juce::Identifier modPosition { "modPosition" };
inline const juce::Identifier oscZone { "oscZone" }; // knob position where self-oscillation starts

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        setColour (juce::Slider::textBoxTextColourId, colours::text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxHighlightColourId, colours::panelEdge);
        setColour (juce::Label::textColourId, colours::text);
        setColour (juce::Label::textWhenEditingColourId, colours::text);
        setColour (juce::TextEditor::backgroundColourId, colours::screen);
        setColour (juce::TextEditor::textColourId, colours::text);
        setColour (juce::TextEditor::highlightColourId, colours::panelEdge);
        setColour (juce::TextEditor::focusedOutlineColourId, colours::panelEdge);
        setColour (juce::CaretComponent::caretColourId, colours::text);
        setColour (juce::ComboBox::backgroundColourId, colours::track);
        setColour (juce::ComboBox::outlineColourId, colours::panelEdge);
        setColour (juce::ComboBox::textColourId, colours::text);
        setColour (juce::ComboBox::arrowColourId, colours::dim);
        setColour (juce::PopupMenu::backgroundColourId, colours::panel);
        setColour (juce::PopupMenu::textColourId, colours::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::panelEdge);
        setColour (juce::PopupMenu::highlightedTextColourId, colours::text);
        setColour (juce::TextButton::buttonColourId, colours::track);
        setColour (juce::TextButton::textColourOffId, colours::dim);
        setColour (juce::TextButton::textColourOnId, colours::background);
        setColour (juce::ToggleButton::textColourId, colours::text);
    }

    float scale = 1.0f;

    juce::Font font (float size, bool bold = false) const
    {
        return juce::Font (juce::FontOptions (size * scale, bold ? juce::Font::bold : juce::Font::plain));
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos, float startAngle,
                           float endAngle, juce::Slider& slider) override
    {
        const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 2.0f * scale;
        const auto centre = bounds.getCentre();
        const float lineW = juce::jmax (2.0f, radius * 0.1f);
        const float arcR = radius - lineW * 0.5f;
        const float angle = startAngle + pos * (endAngle - startAngle);

        auto arc = [&] (float from, float to, float r) {
            juce::Path p;
            p.addCentredArc (centre.x, centre.y, r, r, 0.0f, from, to, true);
            return p;
        };
        const juce::PathStrokeType stroke (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        g.setColour (colours::track);
        g.strokePath (arc (startAngle, endAngle, arcR), stroke);
        g.setColour (accent.withAlpha (slider.isEnabled() ? 1.0f : 0.4f));
        g.strokePath (arc (startAngle, angle, arcR), stroke);

        // Self-oscillation zone: a thin outer arc from the onset to the end, with a tick at the onset.
        const auto& zone = slider.getProperties()[oscZone];
        if (! zone.isVoid())
        {
            const float zoneAngle = startAngle + juce::jlimit (0.0f, 1.0f, (float) (double) zone) * (endAngle - startAngle);
            const float outer = arcR + lineW * 1.1f;
            const auto warn = juce::Colour (0xffffb347);
            g.setColour (warn.withAlpha (0.85f));
            g.strokePath (arc (zoneAngle, endAngle, outer),
                          juce::PathStrokeType (lineW * 0.45f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
            g.drawLine (juce::Line<float> (centre.getPointOnCircumference (arcR - lineW * 0.6f, zoneAngle),
                                           centre.getPointOnCircumference (outer + lineW * 0.6f, zoneAngle)),
                        juce::jmax (1.5f, lineW * 0.3f));
        }

        // Live modulation: a band from the set value to the modulated value, plus a dot.
        const auto& mod = slider.getProperties()[modPosition];
        if (! mod.isVoid())
        {
            const float modAngle = startAngle + juce::jlimit (0.0f, 1.0f, (float) (double) mod) * (endAngle - startAngle);
            g.setColour (colours::text.withAlpha (0.55f));
            g.strokePath (arc (juce::jmin (angle, modAngle), juce::jmax (angle, modAngle), arcR),
                          juce::PathStrokeType (lineW * 0.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const auto dot = centre.getPointOnCircumference (arcR, modAngle);
            g.setColour (colours::text);
            g.fillEllipse (juce::Rectangle<float> (lineW * 1.3f, lineW * 1.3f).withCentre (dot));
        }

        // Knob body.
        const float bodyR = arcR - lineW * 1.5f;
        const auto body = juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (centre);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff323845), centre.x, body.getY(),
                                                 juce::Colour (0xff1b1e25), centre.x, body.getBottom(), false));
        g.fillEllipse (body);
        g.setColour (juce::Colour (0xff3a404d));
        g.drawEllipse (body, 1.0f);

        // Pointer.
        const float ptrW = juce::jmax (2.0f, bodyR * 0.11f);
        juce::Path ptr;
        ptr.addRoundedRectangle (-ptrW * 0.5f, -bodyR * 0.88f, ptrW, bodyR * 0.42f, ptrW * 0.5f);
        g.setColour (accent);
        g.fillPath (ptr, juce::AffineTransform::rotation (angle).translated (centre));
    }

    // Toggles are drawn as a pill with an LED.
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool) override
    {
        const auto accent = b.findColour (juce::ToggleButton::tickColourId);
        auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const bool on = b.getToggleState();

        g.setColour (highlighted ? colours::panelEdge.brighter (0.15f) : colours::track);
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (on ? accent.withAlpha (0.8f) : colours::panelEdge);
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);

        const float led = r.getHeight() * 0.38f;
        const auto ledBounds = juce::Rectangle<float> (led, led).withCentre ({ r.getX() + r.getHeight() * 0.55f, r.getCentreY() });
        if (on)
        {
            g.setColour (accent.withAlpha (0.35f));
            g.fillEllipse (ledBounds.expanded (led * 0.4f));
        }
        g.setColour (on ? accent : colours::dim.withAlpha (0.4f));
        g.fillEllipse (ledBounds);

        g.setColour (on ? colours::text : colours::dim);
        g.setFont (font (12.0f, true));
        g.drawText (b.getButtonText(), r.withTrimmedLeft (r.getHeight() * 0.95f).withTrimmedRight (r.getHeight() * 0.3f),
                    juce::Justification::centred);
    }

    // Segmented buttons (LFO target).
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const auto accent = b.findColour (juce::TextButton::buttonOnColourId);
        auto fill = b.getToggleState() ? accent : colours::track;
        if (highlighted || down)
            fill = fill.brighter (0.12f);
        g.setColour (fill);
        g.fillRoundedRectangle (r, 4.0f * scale);
        g.setColour (b.getToggleState() ? accent.brighter (0.2f) : colours::panelEdge);
        g.drawRoundedRectangle (r, 4.0f * scale, 1.0f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (12.0f, true); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (13.0f); }
    juce::Font getPopupMenuFont() override { return font (14.0f); }

    juce::Font getLabelFont (juce::Label& label) override
    {
        if (dynamic_cast<juce::Slider*> (label.getParentComponent()) != nullptr)
            return font (12.5f);
        return label.getFont();
    }
};
} // namespace ui
