#pragma once
#include <juce_core/juce_core.h>
#include <set>

namespace hachi
{
// Japanese vowel devocalisation (母音の無声化) as a general rule, not a per-bank
// exception. High vowels /i/ and /u/ lose voicing:
//   * between two voiceless consonants (strong: すき, した, です。), or
//   * phrase-finally right after a voiceless consonant (weak: です, ます).
// The rule is deliberately conservative: a voiced neighbour, a vowel neighbour,
// or a rest inside the phrase never devoices.
enum class JapaneseDevoicingStrength { none, weak, strong };

struct JapaneseDevoicingResult
{
    JapaneseDevoicingStrength strength = JapaneseDevoicingStrength::none;
    juce::String vowel;      // "i" or "u" when the mora ends in a high vowel
    juce::String consonant;  // onset the mora starts with (may be empty)
    bool hasPrevious = false, hasNext = false;
    [[nodiscard]] bool active() const { return strength != JapaneseDevoicingStrength::none; }
};

// Voiceless obstruents in this app's Japanese phone alphabet.
inline bool nativeJapaneseVoicelessPhone(juce::String phone)
{
    phone = phone.trim().toLowerCase();
    if (phone.isEmpty()) return false;
    // Longest match first so "sh" is not read as "s" plus junk.
    static const std::set<juce::String> voiceless{"k", "ky", "kw", "s", "sh", "sw", "t", "ty",
        "ch", "ts", "h", "hy", "f", "p", "py", "pw"};
    if (voiceless.count(phone)) return true;
    // A rest/breath/end is silence, not a voiceless consonant.
    static const std::set<juce::String> silence{"", "r", "br", "breath", "rest", "sp", "ap", "ep",
        "sil", "cl", "gs", "-"};
    if (silence.count(phone)) return false;
    return false;
}

// The onset consonant of one mora written as a romaji alias/label ("su", "tsu",
// "shi", "- su", "a su"). Empty when the mora starts with its own vowel.
inline juce::String nativeJapaneseMoraOnset(const juce::String& label)
{
    auto words = juce::StringArray::fromTokens(label.trim().toLowerCase(), " \t\"", "");
    words.removeEmptyStrings();
    if (words.isEmpty()) return {};
    // Multi-phone onsets keep all leading phones: "t s u" -> "ts", "sh i" -> "sh".
    if (words.size() >= 2)
    {
        juce::String onset;
        for (int i = 0; i < words.size() - 1; ++i) onset += words[i];
        return onset;
    }
    auto text = words[0];
    if (text.length() < 2) return {};
    const auto vowel = text.getLastCharacter();
    if (vowel != 'a' && vowel != 'i' && vowel != 'u' && vowel != 'e' && vowel != 'o') return {};
    return text.dropLastCharacters(1);
}

inline juce::String nativeJapaneseMoraVowel(const juce::String& label)
{
    auto words = juce::StringArray::fromTokens(label.trim().toLowerCase(), " \t\"", "");
    words.removeEmptyStrings();
    if (words.isEmpty()) return {};
    const auto text = words[words.size()-1];
    const auto vowel = text.getLastCharacter();
    if (vowel != 'a' && vowel != 'i' && vowel != 'u' && vowel != 'e' && vowel != 'o') return {};
    return juce::String::charToString(vowel);
}

// previousLabel/nextLabel are the neighbouring mora labels in the SAME phrase.
// Empty plus has=false means "phrase edge" (start or end of a sung phrase).
inline JapaneseDevoicingResult nativeJapaneseDevoicing(const juce::String& label,
                                                      const juce::String& previousLabel, bool hasPrevious,
                                                      const juce::String& nextLabel, bool hasNext)
{
    JapaneseDevoicingResult out;
    out.hasPrevious = hasPrevious;
    out.hasNext = hasNext;
    out.vowel = nativeJapaneseMoraVowel(label);
    out.consonant = nativeJapaneseMoraOnset(label);
    if (out.vowel != "i" && out.vowel != "u") return out;
    // The consonant that closes this mora's vowel is the NEXT mora's onset.
    const auto nextOnset = hasNext ? nativeJapaneseMoraOnset(nextLabel) : juce::String{};
    const auto prevOnset = hasPrevious ? nativeJapaneseMoraOnset(previousLabel) : juce::String{};
    const bool ownVoiceless = nativeJapaneseVoicelessPhone(out.consonant);
    const bool nextVoiceless = hasNext && nativeJapaneseVoicelessPhone(nextOnset);
    const bool prevVoiceless = hasPrevious && nativeJapaneseVoicelessPhone(prevOnset);
    const bool nextSilence = !hasNext;
    // Strong: surrounded by voiceless consonants (すき, した, つき).
    if (nextVoiceless && (ownVoiceless || prevVoiceless))
    {
        out.strength = JapaneseDevoicingStrength::strong;
        return out;
    }
    // Weak: phrase-final after a voiceless consonant (です, ます, あります).
    if (nextSilence && ownVoiceless)
    {
        out.strength = JapaneseDevoicingStrength::weak;
        return out;
    }
    return out;
}

// How well a candidate's measured vowel voicing matches the requested strength.
// 1 = ideal (devoiced material for a devoiced mora, or fully voiced material for
// a normal mora), 0 = worst. Unknown measurements stay neutral so a bank without
// measured data is never punished.
inline double nativeDevoicingAffinity(JapaneseDevoicingStrength strength,
                                      const std::optional<double>& voicedFraction)
{
    if (!voicedFraction || !std::isfinite(*voicedFraction)) return 0.5;
    const auto v = juce::jlimit(0.0, 1.0, *voicedFraction);
    switch (strength)
    {
        case JapaneseDevoicingStrength::strong: return 1.0 - v;      // want unvoiced
        case JapaneseDevoicingStrength::weak:   return 1.0 - 0.5 * v; // prefer reduced, tolerate voiced
        case JapaneseDevoicingStrength::none:
        default:                                return v;            // want voiced
    }
}
} // namespace hachi
