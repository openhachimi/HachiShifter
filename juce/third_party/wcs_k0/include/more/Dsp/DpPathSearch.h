#pragma once

#include <vector>

namespace more::dsp {

    std::vector<int> dpPathSearch(const std::vector<float> &cellScores,
                                  const std::vector<float> &distanceTable, int frameCount,
                                  int stateCount);

}
