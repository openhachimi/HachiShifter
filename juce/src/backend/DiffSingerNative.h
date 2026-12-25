#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>

// DiffSinger inference inside the editor through the shared ONNX Runtime.
// Request/response contract is unchanged from the former Python worker; the
// model conditioning follows OpenUtau. See docs/diffsinger.md.
namespace hachi::backend::dsNative
{
// Blocks the caller, polling `cancelled` on the calling thread. Inference runs
// on one private thread that keeps the current voicebank loaded and releases it
// after an idle period. Never throws; failures return { ok: false, error }.
[[nodiscard]] juce::var execute(const juce::var& request, const juce::File& pronunciationData,
                                const std::function<bool()>& cancelled,
                                juce::AudioBuffer<float>* audio, double* sampleRate);

// Cancels running work and joins the thread. Later calls are refused.
void shutdown();
}
