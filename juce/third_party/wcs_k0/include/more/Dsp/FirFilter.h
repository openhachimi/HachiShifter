#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> firFilter(const float *inputSamples, int inputLength, const float *taps,
                                 int tapCount);

    std::vector<float> designFirFilter(int tapCount, float cutoffLow, float cutoffHigh,
                                       const char *filterType, const char *windowName);

    std::vector<float> designLowpassWindowed(const float *input, int sampleCount, float rateScale,
                                             int *outLength);

}
