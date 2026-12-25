#pragma once
#include <juce_data_structures/juce_data_structures.h>

namespace hachi::TtsPluginLocation
{
inline juce::File portableManifest(const juce::File& editorFolder)
{
    return editorFolder.getChildFile("plugins/tts/index-tts.json");
}

juce::File find(const juce::File& editorFolder, const juce::PropertySet& settings);
void remember(const juce::File& editorFolder, const juce::File& manifest, juce::PropertySet& settings);
}
