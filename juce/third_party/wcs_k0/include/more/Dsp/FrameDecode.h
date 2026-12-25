#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> frameDecode(const float frame[4], const float *arr2, const float *phrases,
                                   float *phaseOut);

}
