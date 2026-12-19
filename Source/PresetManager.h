#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Saves and loads named presets as XML files in the user's preset folder.
//
// Presets store every parameter except oversampling (a quality/CPU choice, so
// loading a preset never changes latency). Parameters missing from a preset file,
// e.g. ones added in a later version, are set to their defaults.
// The current preset name is kept in the plugin state, so sessions remember it.
// Use from the message thread.
class PresetManager : private juce::AudioProcessorValueTreeState::Listener
{
public:
    static constexpr const char* fileExtension = ".zmpreset";
    static constexpr const char* defaultName = "Default";

    explicit PresetManager (juce::AudioProcessorValueTreeState& state);
    ~PresetManager() override;

    // ~/Library/Audio/Presets/BradyXK Designs/Z-Mackity on macOS,
    // %APPDATA%/BradyXK Designs/Z-Mackity/Presets on Windows.
    static juce::File getDefaultFolder();
    void setFolder (const juce::File& newFolder) { folder = newFolder; } // for tests
    juce::File getFolder() const { return folder; }

    juce::StringArray getPresetNames() const;
    bool presetExists (const juce::String& name) const;
    static juce::String sanitiseName (const juce::String& name);

    bool savePreset (const juce::String& name);
    bool loadPreset (const juce::String& name);
    bool deletePreset (const juce::String& name);
    void loadDefault();
    void loadNext();
    void loadPrevious();

    juce::String getCurrentName() const;
    bool isCurrentUserPreset() const { return presetExists (getCurrentName()); }
    bool isModified() const { return modified.load(); }

    // Call after the host restores a session.
    void stateRestored() { modified = false; }

private:
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void applyValues (const std::function<float (juce::RangedAudioParameter&)>& valueFor);
    void setCurrentName (const juce::String& name);
    juce::File fileFor (const juce::String& name) const;

    juce::AudioProcessorValueTreeState& apvts;
    juce::File folder;
    std::atomic<bool> modified { false };
    bool applying = false;
};
