#pragma once

#include <vector>

namespace more::wave_analysis {

    std::vector<float> buildEnvelopeBins(const float *values, int count, int fftSize, float f0,
                                         float sampleRate);

    double envelopeKernel(double x, int width);

    std::vector<float> buildLogEnvelopeTable(const float *values, int count, float f0, int fftSize,
                                             float sampleRate);

    std::vector<float> whitenedEnvelopeToLog(const float *spectrum, int fftSize, float scale);

}
