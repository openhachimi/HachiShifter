#pragma once
#include <juce_core/juce_core.h>

namespace hachi
{
// OpenUtau's +~ is an explicit continuation, never a new consonant.
// Do not consume unrelated custom aliases starting with a plus.
inline bool isNativeVowelExtension(const juce::String& lyric)
{
    const auto token=lyric.trim();
    return token=="+"||token=="+~"||token==juce::String::fromUTF8("ー");
}
}
