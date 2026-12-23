#pragma once

#include "RenderService.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace hachi::backend
{
class WcsNativeRenderer final
{
public:
    // 0.31 voicebank external companion only; native dev kernels stay in-process.
    static juce::File executable(){
        const auto path=juce::SystemStats::getEnvironmentVariable("HACHI_WCS_NATIVE_ENGINE",{});
        if(path.isNotEmpty())return juce::File(path);
        return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory().getChildFile("engines/WCSNDM-native.exe");
    }
    // Optional evidence collected from the actual assembled component buffers.
    struct Components
    {
        int harmonicDensity=1;
        int neuralDecodes=0, separatedSources=0;
        std::vector<PitchRenderBackend> kernels;
        std::vector<float> k1Harmonic,k1Noise,k2Harmonic,k2Noise;
    };
    // Each kernel synthesises the assembled group, never per-owner PCM.
    static juce::AudioBuffer<float> render(
        const juce::AudioBuffer<float>& source,
        int targetSamples,
        double sampleRate,
        const Mld5FileRenderRequest& request,
        juce::AudioBuffer<float>* noiseOutput = nullptr,
        const std::function<bool()>& cancel = {}, Components* evidence = nullptr,juce::String* route=nullptr);
};
}
