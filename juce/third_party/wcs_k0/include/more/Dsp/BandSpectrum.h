#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> windowBank(const float *amplitudes, int amplitudeCount, int length,
                                  float scale);

    std::vector<float> allocTwiddleTable(int count, float step);

}
