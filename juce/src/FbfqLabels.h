#pragma once
#include "I18n.h"
#include "ProjectModel.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace hachi::fbfq
{
// The original engine number determines the pitch name, never the picker item ID. Project, cache and automation IDs remain stable.
inline const char* variantKey(PitchAlgorithm algorithm)
{
    switch (algorithm)
    {
        case PitchAlgorithm::mld5:       return "algo.pitch.mld5";
        case PitchAlgorithm::mld3:       return "algo.pitch.mld3Crisp";
        case PitchAlgorithm::mld3Smooth: return "algo.pitch.mld3Smooth";
        default:                         return nullptr;
    }
}

inline juce::String fiveToneName(int number)
{
    static constexpr const char* names[] = {"宫", "商", "角", "徵", "羽"};
    return number >= 1 && number <= 5
        ? juce::String::fromUTF8(names[number - 1])
        : juce::String{};
}

inline juce::String shortLabel(const char* key)
{
    return I18n::uiText("algo.pitch.fbfqShort").replace("{variant}", I18n::uiText(key));
}

inline void updateChoices(juce::ComboBox& picker, const I18n& strings)
{
    const auto format = strings.text("algo.pitch.fbfqChoice");
    for (auto mode : {PitchAlgorithm::mld5, PitchAlgorithm::mld3, PitchAlgorithm::mld3Smooth})
    {
        const auto id = pitchAlgorithmPickerItem(mode);
        const auto text = format.replace("{variant}", strings.text(variantKey(mode)));
        if (picker.indexOfItemId(id) < 0) picker.addItem(text, id);
        else picker.changeItemText(id, text);
    }
}

inline juce::String rendererLabel(const juce::String& id, const I18n& strings)
{
    const auto* key = id == "mld5" ? variantKey(PitchAlgorithm::mld5)
                    : id == "mld3" ? variantKey(PitchAlgorithm::mld3)
                    : id == "mld3-smooth" ? variantKey(PitchAlgorithm::mld3Smooth) : nullptr;
    return key ? strings.text("algo.pitch.fbfqShort").replace("{variant}", strings.text(key)) : id;
}

// Only format the render service's identifiers, never filenames, lyrics or logs.
inline juce::String statusText(const juce::String& backends, const I18n& strings)
{
    auto display = backends;
    if (display.contains("mld5"))
        display = display.replace("mld5", rendererLabel("mld5", strings));
    if (display.contains("mld3"))
    {
        const auto crisp = rendererLabel("mld3", strings);
        const auto smooth = rendererLabel("mld3-smooth", strings);
        display = display.replace("mld3-melodic-smooth", smooth).replace("mld3-melodic-crisp", crisp)
                         .replace("mld3-smooth", smooth).replace("mld3", crisp);
    }
    return display;
}

inline juce::String translateHistoricalMldNumbers(const juce::String& source)
{
    juce::String result;
    for (int i = 0; i < source.length();)
    {
        const bool prefix = i + 4 <= source.length() && source.substring(i, i + 3) == "MLD";
        const auto digit = prefix ? source[i + 3] : juce::juce_wchar{};
        const bool valid = prefix && digit >= '1' && digit <= '5'
            && (i + 4 == source.length() || source[i + 4] < '0' || source[i + 4] > '9');
        if (valid)
        {
            result += juce::String::fromUTF8("FBFQ·") + fiveToneName(int(digit - '0'));
            i += 4;
        }
        else
        {
            result += source.substring(i, i + 1);
            ++i;
        }
    }
    return result;
}

inline juce::String warningText(const juce::String& warning)
{
    if (!warning.contains("MLD")) return warning;
    // Limit the change to renderer diagnostics. A decode error can contain a user's filename.
    if (warning.startsWith("MLD") || warning.contains("verified MLD5") || warning.startsWith("Verified MLD5")
        || warning.startsWith("Joined MLD5") || warning.startsWith("Invalid MLD5"))
    {
        // Historical numbers are not selectable engines. Translate the complete
        // MLD1..MLD5 tokens while retaining the internal IDs everywhere else.
        return translateHistoricalMldNumbers(warning.replace("MLD assembly", "FBFQ assembly"));
    }
    return warning;
}
}
