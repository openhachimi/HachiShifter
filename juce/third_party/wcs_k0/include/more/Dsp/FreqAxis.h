#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> buildFrequencyAxis(int fftSize, int sampleRate);

    void parabolaVertexOffset(const float *values, int peakIndex, float *outPosition,
                              double *outValue = nullptr);

    int argMinScaled(const float *table, int scale, int count);

}
