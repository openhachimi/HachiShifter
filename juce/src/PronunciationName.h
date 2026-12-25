#pragma once

#include <juce_core/juce_core.h>

namespace hachi
{
enum class PronunciationNamePriority { fileName, declaredFileName, alias };

inline PronunciationNamePriority pronunciationNamePriority(const juce::String& declaredName,
                                                          const juce::String& recordingStem)
{
    const auto name = declaredName.trim();
    if (name.isEmpty()) return PronunciationNamePriority::fileName;
    return name.equalsIgnoreCase(recordingStem) ? PronunciationNamePriority::declaredFileName
                                                 : PronunciationNamePriority::alias;
}
}
