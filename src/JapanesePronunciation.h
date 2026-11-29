#pragma once
#include <juce_core/juce_core.h>

namespace hachi
{
// One kana spelling authority, extracted unchanged from native catalogue matching.
// This exact-single-mora adapter intentionally preserves custom aliases and case.
[[nodiscard]] juce::String kanaMoraToRomaji(juce::String value);
enum class JapanesePronunciationMode { kanaOnly, systemReading };
struct JapanesePronunciationResult
{
    enum class Status { unchanged, converted, unsupported };
    juce::String input, reading, output, provider, diagnostic;
    Status status = Status::unchanged;
    int moraCount = 0;
    [[nodiscard]] bool supported() const { return status != Status::unsupported; }
};
// Read-only. No dictionary download, voicebank/OTO scan, source/project writes,
// note splitting or renderer changes. Unsupported input returns output == input.
// Multi-mora output is space separated, not a claim that a bank has that alias.
[[nodiscard]] JapanesePronunciationResult convertJapanesePronunciation(
    const juce::String&, JapanesePronunciationMode);
}
