#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> residualBandEnvelope(const float *audio, int sampleCount,
                                            const float *bandEdges, int bandCount, int band,
                                            float sampleRate);

    int residualFftSize(float windowSeconds, int sampleRate);

    std::vector<int> residualFrameWindowLengths(const std::vector<float> &f0, int sampleRate,
                                                int nhop);

}
