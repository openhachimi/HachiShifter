#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace hachi::VoicebankFolderChooser
{
juce::File initialDirectory(const juce::PropertySet&, const juce::File& fallback);
void rememberChoice(juce::PropertySet&, const juce::File& bank);
void open(juce::Component& owner, std::unique_ptr<juce::FileChooser>& chooser,
          juce::PropertiesFile& settings, const juce::String& title, const juce::File& fallback,
          std::function<void(const juce::File&)> selected);
}
