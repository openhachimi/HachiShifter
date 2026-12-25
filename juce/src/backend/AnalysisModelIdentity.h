#pragma once
#include <juce_core/juce_core.h>
#include <array>

namespace hachi::backend::AnalysisModelIdentity
{
inline constexpr std::array<const char*, 5> gameFiles {
    "encoder.onnx", "segmenter.onnx", "estimator.onnx", "bd2dur.onnx", "config.json"
};

// Content identities are shared by the on-disk analysis and live ONNX sessions.
juce::String fileHash(const juce::File& file);
// Only for scheduling in this process; persisted results always require the content hash.
juce::String fileRevisionKey(const juce::File& file);
juce::String gameHash(const juce::File& directory);
}
