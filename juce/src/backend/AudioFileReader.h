#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>

namespace juce { class AudioThumbnail; }

namespace hachi::backend
{
// Each caller owns its reader. Only immutable PCM is shared, never a codec cursor.
void setSourceThumbnail(juce::AudioThumbnail&, juce::AudioFormatManager&, const juce::File&);
struct SharedPcm;
[[nodiscard]] bool useSequentialPcm(const juce::File&);
[[nodiscard]] juce::int64 audioSourceStamp(const juce::File&);
[[nodiscard]] const SharedPcm* sharedPcm(const juce::AudioFormatReader&) noexcept;
[[nodiscard]] bool audioReaderPending(const juce::AudioFormatReader&) noexcept;
[[nodiscard]] bool audioReaderFailed(const juce::AudioFormatReader&) noexcept;
// Transport and thumbnail setup must never launch a synchronous transcoder.
[[nodiscard]] std::unique_ptr<juce::AudioFormatReader> openProjectReader(
    juce::AudioFormatManager&, const juce::File&);
[[nodiscard]] std::unique_ptr<juce::AudioFormatReader> createAudioReader(
    juce::AudioFormatManager& formats, const juce::File& file);
}
