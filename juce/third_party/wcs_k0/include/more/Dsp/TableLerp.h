#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> lerpTable(const float *axisX, const float *valuesY, int pointCount,
                                 const float *queryX, int queryCount);

    std::vector<float> warpTableByValue(float valueLo, float valueHi, const float *tableToWarp,
                                        int warpCount, const float *warpValues, int warpLength);

}
