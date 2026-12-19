#include "PresetManager.h"

#include "Parameters.h"

namespace
{
const juce::Identifier presetNameProperty { "presetName" };
const juce::String rootTag { "ZMackityPreset" };

bool storedInPresets (const juce::String& id) { return id != params::oversampling; }
} // namespace

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& state) : apvts (state), folder (getDefaultFolder())
{
    for (auto* p : apvts.processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (storedInPresets (ranged->getParameterID()))
                apvts.addParameterListener (ranged->getParameterID(), this);

    if (! apvts.state.hasProperty (presetNameProperty))
        apvts.state.setProperty (presetNameProperty, defaultName, nullptr);
}

PresetManager::~PresetManager()
{
    for (auto* p : apvts.processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            apvts.removeParameterListener (ranged->getParameterID(), this);
}

juce::File PresetManager::getDefaultFolder()
{
#if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory)
        .getChildFile ("Library/Audio/Presets/BradyXK Designs/Z-Mackity");
#else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("BradyXK Designs/Z-Mackity/Presets");
#endif
}

juce::String PresetManager::sanitiseName (const juce::String& name)
{
    return juce::File::createLegalFileName (name.trim()).trim().substring (0, 64);
}

juce::File PresetManager::fileFor (const juce::String& name) const
{
    return folder.getChildFile (sanitiseName (name) + fileExtension);
}

juce::StringArray PresetManager::getPresetNames() const
{
    juce::StringArray names;
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + fileExtension))
        names.add (f.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

bool PresetManager::presetExists (const juce::String& name) const
{
    return sanitiseName (name).isNotEmpty() && fileFor (name).existsAsFile();
}

bool PresetManager::savePreset (const juce::String& name)
{
    const auto clean = sanitiseName (name);
    if (clean.isEmpty() || clean == defaultName || ! folder.createDirectory())
        return false;

    juce::XmlElement xml (rootTag);
    xml.setAttribute ("version", 1);
    xml.setAttribute ("plugin", JucePlugin_Name);
    xml.setAttribute ("pluginVersion", JucePlugin_VersionString);
    for (auto* p : apvts.processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (storedInPresets (ranged->getParameterID()))
            {
                auto* e = xml.createNewChildElement ("PARAM");
                e->setAttribute ("id", ranged->getParameterID());
                e->setAttribute ("value", (double) ranged->convertFrom0to1 (ranged->getValue()));
            }

    if (! xml.writeTo (fileFor (clean)))
        return false;

    setCurrentName (clean);
    modified = false;
    return true;
}

void PresetManager::applyValues (const std::function<float (juce::RangedAudioParameter&)>& valueFor)
{
    const juce::ScopedValueSetter<bool> guard (applying, true);
    for (auto* p : apvts.processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (storedInPresets (ranged->getParameterID()))
            {
                ranged->beginChangeGesture();
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (valueFor (*ranged)));
                ranged->endChangeGesture();
            }
}

bool PresetManager::loadPreset (const juce::String& name)
{
    auto xml = juce::XmlDocument::parse (fileFor (name));
    if (xml == nullptr || ! xml->hasTagName (rootTag))
        return false;

    std::map<juce::String, float> values;
    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        values[e->getStringAttribute ("id")] = (float) e->getDoubleAttribute ("value");

    applyValues ([&values] (juce::RangedAudioParameter& p) {
        const auto it = values.find (p.getParameterID());
        return it != values.end() ? it->second : p.convertFrom0to1 (p.getDefaultValue());
    });

    setCurrentName (sanitiseName (name));
    modified = false;
    return true;
}

void PresetManager::loadDefault()
{
    applyValues ([] (juce::RangedAudioParameter& p) { return p.convertFrom0to1 (p.getDefaultValue()); });
    setCurrentName (defaultName);
    modified = false;
}

bool PresetManager::deletePreset (const juce::String& name)
{
    if (! presetExists (name) || ! fileFor (name).deleteFile())
        return false;
    if (sanitiseName (name) == getCurrentName())
    {
        setCurrentName ({}); // settings stay as they are, now untitled
        modified = true;
    }
    return true;
}

void PresetManager::loadNext()
{
    const auto names = getPresetNames();
    if (names.isEmpty())
        return;
    const int index = names.indexOf (getCurrentName());
    loadPreset (names[(index + 1) % names.size()]);
}

void PresetManager::loadPrevious()
{
    const auto names = getPresetNames();
    if (names.isEmpty())
        return;
    const int index = names.indexOf (getCurrentName());
    loadPreset (names[index <= 0 ? names.size() - 1 : index - 1]);
}

juce::String PresetManager::getCurrentName() const
{
    return apvts.state.getProperty (presetNameProperty).toString();
}

void PresetManager::setCurrentName (const juce::String& name)
{
    apvts.state.setProperty (presetNameProperty, name, nullptr);
}

void PresetManager::parameterChanged (const juce::String&, float)
{
    if (! applying)
        modified = true;
}
