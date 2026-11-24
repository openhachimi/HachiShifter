#pragma once
#include "RenderService.h"

namespace hachi::backend {
inline bool isWcsNative(PitchRenderBackend value)
{ return value==PitchRenderBackend::wcsK0 || value==PitchRenderBackend::wcsK1 || value==PitchRenderBackend::wcsK2 || value==PitchRenderBackend::wcsHF; }
class WcsNativeRenderer final {
public:
    static juce::File executable();
    static juce::AudioBuffer<float> render(const juce::AudioBuffer<float>& source,
        double sampleRate, int targetSamples, const Mld5FileRenderRequest& request,
        const std::function<bool()>& cancelled, juce::String& error);
};
}
