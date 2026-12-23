#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> loopTileNoise(const float *src, int srcLength, int outLength, int fadeLength);

    std::vector<float> takeLocalEnvelope(const float *spectrum, int spectrumLength,
                                         const int *peakIndices, const int *peakWidths,
                                         int entryCount, bool takeMax);

    std::vector<int> buildPulsePositions(const float *perFrameAmp, int f0Count, int hopSize,
                                         int sampleCount, int sampleRate);

    void trimBandSpacing(float *signal, const float *perFrameAmp, int sampleCount, int hop,
                         int frameCount, int sampleRate);

}
