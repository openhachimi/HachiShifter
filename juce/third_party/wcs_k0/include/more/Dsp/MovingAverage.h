#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> movingAverage(const float *srcTable, int tableLength, float radius);

    std::vector<float> movingAverage(const std::vector<float> &src, float radius);

}
