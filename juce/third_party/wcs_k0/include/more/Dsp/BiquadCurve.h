#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> biquadMagnitudeCurve(const float *freqAxis, int count, float rateScale,
                                            float *phaseOut);

}
