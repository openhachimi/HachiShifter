#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> interpolateCurve(const float *curve, int count, const float *queryAxis,
                                        float maxFrequency, float targetF0, float f15, float f28, float opening=0);

}
