#pragma once

#include <vector>

namespace more::pitch {

    std::vector<float> channelFrequencies(int channelCount = 128);

    std::vector<float> gaussianTransitionKernel(float sigma, int stateCount);

    std::vector<int> refinedF0Track(const std::vector<std::vector<float>> &scoreRows, float f0Min,
                                    float f0Max, float mixTime, float arg8);

    std::vector<float> voicedInputFromTrack(const std::vector<std::vector<float>> &scoreRows,
                                            const std::vector<int> &track);

}
