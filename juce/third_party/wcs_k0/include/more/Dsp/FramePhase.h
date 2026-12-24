#pragma once

#include <vector>

namespace more::dsp {

    float phaseAngleCost(const float *harmonicPhases, int harmonicCount, float phaseOffset);

    std::vector<float> pickFramePhase(const std::vector<std::vector<float>> &harmonicPhases,
                                      const std::vector<float> &f0);

    std::vector<int> buildIndexTable(const std::vector<float> &framePhases,
                                     const std::vector<float> &prevHarmonicData,
                                     const std::vector<float> &f0, int nhop, float sampleRate);

}
