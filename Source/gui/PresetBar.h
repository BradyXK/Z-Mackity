#pragma once

#include "../PresetManager.h"
#include "LookAndFeel.h"

namespace ui
{
// A dialog drawn inside the plugin window (separate windows misbehave in some hosts).
// Asks for a name, or just for confirmation when shown without a text field.
class Dialog : public juce::Component
{
public:
    Dialog()
    {
        addAndMakeVisible (ok);
        addAndMakeVisible (cancel);
        addChildComponent (text);
        cancel.setButtonText ("CANCEL");
        ok.setColour (juce::TextButton::buttonOnColourId, colours::text);
        ok.setToggleState (true, juce::dontSendNotification); // drawn as the primary button
        ok.onClick = [this] { close (true); };
        cancel.onClick = [this] { close (false); };
        text.setColour (juce::TextEditor::outlineColourId, colours::panelEdge);
        text.onReturnKey = [this] { close (true); };
        text.onEscapeKey = [this] { close (false); };
        setWantsKeyboardFocus (true);
        setVisible (false);
    }

    void show (const juce::String& newTitle, const juce::String& newMessage, bool withText, const juce::String& initialText,
               const juce::String& okLabel, std::function<void (bool, juce::String)> callback)
    {
        title = newTitle;
        message = newMessage;
        onClose = std::move (callback);
        ok.setButtonText (okLabel.toUpperCase());
        text.setVisible (withText);
        text.setText (initialText, false);
        text.selectAll();
        setVisible (true);
        toFront (true);
        resized();
        if (withText)
            text.grabKeyboardFocus();
        else
            grabKeyboardFocus();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
            close (false);
        else if (key == juce::KeyPress::returnKey)
            close (true);
        else
            return false;
        return true;
    }

    void paint (juce::Graphics& g) override
    {
        const float s = scale();
        g.fillAll (juce::Colours::black.withAlpha (0.55f));
        const auto box = panelBounds();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (box, 8.0f * s);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (box, 8.0f * s, 1.0f);

        auto r = box.reduced (20.0f * s, 16.0f * s);
        g.setColour (colours::text);
        g.setFont (juce::Font (juce::FontOptions (15.0f * s, juce::Font::bold)));
        g.drawText (title, r.removeFromTop (22.0f * s), juce::Justification::centredLeft);
        g.setColour (colours::dim);
        g.setFont (juce::Font (juce::FontOptions (12.5f * s)));
        g.drawFittedText (message, r.removeFromTop (36.0f * s).toNearestInt(), juce::Justification::centredLeft, 2);
    }

    void resized() override
    {
        const float s = scale();
        auto r = panelBounds().reduced (20.0f * s, 16.0f * s);
        r.removeFromTop (58.0f * s);
        text.setFont (juce::Font (juce::FontOptions (14.0f * s)));
        text.setBounds (r.removeFromTop (28.0f * s).toNearestInt());
        auto buttons = r.removeFromBottom (26.0f * s);
        ok.setBounds (buttons.removeFromRight (96.0f * s).toNearestInt());
        buttons.removeFromRight (8.0f * s);
        cancel.setBounds (buttons.removeFromRight (96.0f * s).toNearestInt());
    }

private:
    float scale() const
    {
        auto* lnf = dynamic_cast<LookAndFeel*> (&getLookAndFeel());
        return lnf != nullptr ? lnf->scale : 1.0f;
    }

    juce::Rectangle<float> panelBounds() const
    {
        const float s = scale();
        return juce::Rectangle<float> (380.0f * s, 176.0f * s).withCentre (getLocalBounds().toFloat().getCentre());
    }

    void close (bool accepted)
    {
        setVisible (false);
        if (auto callback = std::move (onClose))
            callback (accepted, text.getText());
    }

    juce::String title, message;
    juce::TextEditor text;
    juce::TextButton ok, cancel;
    std::function<void (bool, juce::String)> onClose;
};

// Preset bar: previous / name (opens the preset menu) / next / save.
class PresetBar : public juce::Component
{
public:
    PresetBar (PresetManager& manager, Dialog& dialogToUse) : presets (manager), dialog (dialogToUse)
    {
        for (auto* b : { &previous, &name, &next, &save })
            addAndMakeVisible (b);
        previous.setButtonText ("<");
        next.setButtonText (">");
        save.setButtonText ("SAVE");
        previous.setTooltip ("Previous preset");
        next.setTooltip ("Next preset");
        save.setTooltip ("Save over the current preset, or name a new one");
        previous.onClick = [this] { presets.loadPrevious(); refresh(); };
        next.onClick = [this] { presets.loadNext(); refresh(); };
        save.onClick = [this] {
            if (presets.isCurrentUserPreset())
            {
                presets.savePreset (presets.getCurrentName());
                refresh();
            }
            else
            {
                saveAs();
            }
        };
        name.onClick = [this] { showMenu(); };
        name.setColour (juce::TextButton::textColourOffId, colours::text);
        refresh();
    }

    // Updates the shown name; call regularly (the editor's timer does).
    void refresh()
    {
        auto current = presets.getCurrentName();
        if (current.isEmpty())
            current = "Untitled";
        const auto label = current + (presets.isModified() ? " *" : "");
        if (name.getButtonText() != label)
            name.setButtonText (label);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const int h = r.getHeight();
        previous.setBounds (r.removeFromLeft (h + 2));
        r.removeFromLeft (4);
        save.setBounds (r.removeFromRight (h * 2 + 8));
        r.removeFromRight (4);
        next.setBounds (r.removeFromRight (h + 2));
        r.removeFromRight (4);
        name.setBounds (r);
    }

private:
    void saveAs()
    {
        auto suggestion = presets.getCurrentName();
        if (suggestion.isEmpty() || suggestion == PresetManager::defaultName)
            suggestion = "My Preset";
        dialog.show ("Save preset", "Name for this preset:", true, suggestion, "Save", [this] (bool accepted, juce::String newName) {
            if (! accepted)
                return;
            newName = PresetManager::sanitiseName (newName);
            if (newName.isEmpty() || newName == PresetManager::defaultName)
                return;
            if (presets.presetExists (newName) && newName != presets.getCurrentName())
            {
                juce::Component::SafePointer<PresetBar> safe (this);
                juce::MessageManager::callAsync ([safe, newName] {
                    if (safe != nullptr)
                        safe->confirmOverwrite (newName);
                });
                return;
            }
            presets.savePreset (newName);
            refresh();
        });
    }

    void confirmOverwrite (const juce::String& newName)
    {
        dialog.show ("Replace preset?", "\"" + newName + "\" already exists. Replace it with the current settings?", false, {},
                     "Replace", [this, newName] (bool accepted, juce::String) {
                         if (accepted)
                             presets.savePreset (newName);
                         refresh();
                     });
    }

    void confirmDelete (const juce::String& target)
    {
        dialog.show ("Delete preset?", "Delete \"" + target + "\"? This can't be undone.", false, {}, "Delete",
                     [this, target] (bool accepted, juce::String) {
                         if (accepted)
                             presets.deletePreset (target);
                         refresh();
                     });
    }

    void showMenu()
    {
        juce::PopupMenu menu;
        const auto names = presets.getPresetNames();
        const auto current = presets.getCurrentName();

        menu.addItem (PresetManager::defaultName, [this] { presets.loadDefault(); refresh(); });
        menu.addSeparator();
        if (names.isEmpty())
            menu.addItem (juce::PopupMenu::Item ("No saved presets yet").setEnabled (false));
        for (const auto& n : names)
            menu.addItem (juce::PopupMenu::Item (n).setTicked (n == current).setAction ([this, n] {
                presets.loadPreset (n);
                refresh();
            }));
        menu.addSeparator();
        menu.addItem ("Save As...", [this] { saveAs(); });
        if (presets.isCurrentUserPreset())
            menu.addItem ("Delete \"" + current + "\"", [this, current] { confirmDelete (current); });
        menu.addItem ("Open Presets Folder", [this] {
            presets.getFolder().createDirectory();
            presets.getFolder().startAsProcess();
        });

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&name).withMinimumWidth (name.getWidth()));
    }

    PresetManager& presets;
    Dialog& dialog;
    juce::TextButton previous, name, next, save;
};
} // namespace ui
