#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> reduceSpectrumHalf(const std::vector<float> &axisX,
                                          const std::vector<float> &valuesY, int pointCount,
                                          int fftSize, int sampleRate);

    std::vector<float> shapeNoiseByEnvelope(int sampleRate, int trimStart, int trimEnd, int nfrm,
                                            int nhop, int spectrumLen, float warpingCurveParam,
                                            float upperFreq, const std::vector<float> &noiseBuffer,
                                            const std::vector<std::vector<float>> &frameBandEnvelopes);

}
