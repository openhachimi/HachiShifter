#pragma once

#include <string_view>
#include <vector>

namespace more::dsp {

    inline constexpr int kBandFilterOrder = 5;

    std::vector<float> iirFilter(const float *aCoefs, int aCount, const float *bCoefs, int bCount,
                                 const float *input, int sampleCount);

    int bandFilterOrderFor(float cutoffHz);

    void newLowpassFilter(float cutoffHz, std::string_view filterType,
                          std::vector<float> *denominatorTapsOut,
                          std::vector<float> *numeratorTapsOut);

    std::vector<float> applyBandFilter(const float *inputSamples, int sampleCount,
                                       float lowerCutoff, float upperCutoff,
                                       std::string_view filterType);

}
