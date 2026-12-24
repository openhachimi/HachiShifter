#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> interpolateDual(int n, const float *values, const float *axis,
                                       const float *queries, int queryCount,
                                       float maxFrequency);

}
