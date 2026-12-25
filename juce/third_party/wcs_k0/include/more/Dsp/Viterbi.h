#pragma once

#include <vector>

namespace more::dsp {

    std::vector<int> viterbiDecode(const std::vector<std::vector<float>> &emission,
                                   const std::vector<int> &maxJump,
                                   const std::vector<float> &transitionKernel);

    std::vector<int> voicedStatePath(const std::vector<float> &voicedProbability,
                                     float transitionProbability);

}
