#pragma once
#include "OrtExecution.h"
#include <functional>
#include <vector>

namespace hachi::backend::wcs_neural
{
bool available(const juce::File& model, bool hn);
juce::String identity(const juce::File& model, bool hn);

// Source-clock, mono HN-SEP harmonic signal. No stretching or normalization.
std::vector<float> separate(const float* mono, int samples, int rate, const juce::File& model,
                            const OrtExecutionConfig& execution, const std::function<bool()>& cancel);

// Frame-major one-sided bin powers (sum per frame = mean square), not PSD or dB.
// The F0 and power frame at index i share group time i * step, in seconds.
std::vector<float> decode(const std::vector<float>& power, int bins, int rate, double step,
                          const std::vector<float>& hz, int samples, const juce::File& model,
                          const OrtExecutionConfig& execution, const std::function<bool()>& cancel);
}
