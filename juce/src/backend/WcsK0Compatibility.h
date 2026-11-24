#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include <optional>

namespace hachi::backend {
// Protocol adaptation only: keep saved WCS controls intact when switching to K0.
// Capability list for the installed K0 WCS adapter (update 270).
struct WcsK0Compatibility {
    bool active = false;
    bool reActive = false; // Same first-wins slot; RE bypasses the K0 adapter.
    juce::String flags;
    juce::StringArray inactive;
    std::optional<double> requestedValue;
};

inline bool wcsK0CurveSupported(const juce::String& key) {
    const juce::StringArray keys { "g", "MO", "MT", "MB", "Mt", "Mb", "Mr", "Mo", "ME", "QX", "Md", "Mn",
        "Mq", "MH", "Mf", "bh", "b", "Ab", "NA", "Mu", "RG", "Rd", "MY", "Mg", "Mc", "MG", "MC" };
    return keys.contains(key);
}

inline WcsK0Compatibility wcsKernelControls(const juce::String& flags, bool region = false, const juce::String& requestedKey = {}) {
    WcsK0Compatibility result;
    result.flags = flags;
    struct Token { juce::String key, raw; double value; bool number; };
    std::vector<Token> tokens;
    const juce::StringArray pairs { "bh", "SK", "LD", "PB", "Rd", "Ab", "NA", "RG",
        "DN", "JZ", "Jt", "BX", "TM", "QX", "CR", "HF", "HN", "PK", "OD", "FC", "FQ", "NG", "NC", "RE", "RL" };
    bool kernelSeen = false;
    for (int i=0; i<flags.length();) {
        if (!juce::CharacterFunctions::isLetter(flags[i]) && flags[i]!='_') { ++i; continue; }
        const auto start=i;
        auto key=flags.substring(i,i+1); ++i;
        if (i<flags.length() && juce::CharacterFunctions::isLetter(flags[i])
            && (key=="M" || key=="_" || pairs.contains(key+flags.substring(i,i+1))))
            { key+=flags.substring(i,i+1); ++i; }
        const auto numericStart=i;
        if (i<flags.length() && (flags[i]=='+' || flags[i]=='-')) ++i;
        bool number=false;
        while (i<flags.length() && (juce::CharacterFunctions::isDigit(flags[i]) || flags[i]=='.')) {
            number=number || juce::CharacterFunctions::isDigit(flags[i]); ++i;
        }
        const auto value=flags.substring(numericStart,i).getDoubleValue();
        if(key==requestedKey && number && !result.requestedValue)result.requestedValue=value;
        const auto selector=key=="K" || key=="L" || key=="V" || key=="M" || key=="HF" || key=="RE"
            || (key=="HN" && number && value==1) || (key=="PK" && (!number || value==1));
        if (!kernelSeen && selector) {
            result.active=key=="K" && number && value==0;
            result.reActive=key=="RE";
            kernelSeen=true;
        }
        tokens.push_back({key,flags.substring(start,i),value,number});
    }
    if (!result.active) return result;
    const juce::StringArray allowed { "g", "t", "e", "l", "Me", "u", "MO", "MT", "MB", "Mt", "Rd", "Mb", "Ab", "NA", "Mu", "RG", "b", "bh", "ME", "QX", "Mr", "Mo", "Md", "Mn", "Mx", "Mf", "MH", "Mq", "Mc", "Mg", "MC", "MG", "MD", "MY", "P", "ML", "p", "SK", "FQ", "A", "LD", "Ma", "Mw" };
    const juce::StringArray selectors { "K", "L", "HF", "HN", "V", "PK", "M", "RE" };
    result.flags="K0";
    for (const auto& token:tokens) {
        if (selectors.contains(token.key)) continue;
        if (allowed.contains(token.key) && (!region || (wcsK0CurveSupported(token.key) && token.key!="MY") || token.key=="Mx")) result.flags+=token.raw;
        else result.inactive.addIfNotAlreadyThere(token.key);
    }
    return result;
}
inline WcsK0Compatibility wcsK0Compatibility(const juce::File& executable,
                                             const juce::String& flags, bool region = false) {
    if(executable.getFileNameWithoutExtension().startsWithIgnoreCase("WCSNDM"))
        return wcsKernelControls(flags,region);
    WcsK0Compatibility result;
    result.flags=flags;
    return result;
}
}
