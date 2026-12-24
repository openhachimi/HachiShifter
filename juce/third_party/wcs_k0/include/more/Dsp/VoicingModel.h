#pragma once

#include <vector>

namespace more::dsp {

    float fastExpFromLog2(float log2Value);

    float frameEntropyDeficit(const float *logProbabilities, int channelCount);

    float voicedProbability(float value, float mean, float variance, bool biased);

    std::vector<float> voicedProbabilityTrack(const std::vector<float> &values,
                                              float transitionProbability, int iterations = 5,
                                              float initialMean = -2.0F,
                                              float initialVariance = 1.0F,
                                              float *kernelProbability = nullptr);

}
