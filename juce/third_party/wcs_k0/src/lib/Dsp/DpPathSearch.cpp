#include <more/Dsp/DpPathSearch.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace more::dsp {

    namespace {

        constexpr float kUnreachable = -3.0e11F;
    }

    std::vector<int> dpPathSearch(const std::vector<float> &cellScores,
                                  const std::vector<float> &distanceTable, int frameCount,
                                  int stateCount) {
        std::vector<int> path;
        if (frameCount <= 0 || stateCount <= 0 ||
            cellScores.size() < static_cast<std::size_t>(frameCount) *
                                    static_cast<std::size_t>(stateCount) ||
            distanceTable.size() < static_cast<std::size_t>(stateCount)) {
            return path;
        }
        const std::size_t columns = static_cast<std::size_t>(stateCount);
        std::vector<float> score(cellScores.size(), 0.0F);
        std::vector<int> back(cellScores.size(), 0);

        for (int s = 0; s < stateCount; ++s) {
            score[static_cast<std::size_t>(s)] = cellScores[static_cast<std::size_t>(s)];
        }

        const int half = stateCount / 2;
        for (int t = 1; t < frameCount; ++t) {
            const std::size_t previousRow = static_cast<std::size_t>(t - 1) * columns;
            const std::size_t currentRow = static_cast<std::size_t>(t) * columns;
            for (int s = 0; s < stateCount; ++s) {

                double best = static_cast<double>(kUnreachable);
                int bestPrevious = 0;
                for (int p = 0; p < stateCount; ++p) {
                    int distance = std::abs(s - p);
                    if (distance > half)
                        distance = stateCount - distance;
                    const double candidate =
                        static_cast<double>(score[previousRow + static_cast<std::size_t>(p)]) +
                        static_cast<double>(distanceTable[static_cast<std::size_t>(distance)]);
                    if (candidate > best) {
                        best = candidate;
                        bestPrevious = p;
                    }
                }
                score[currentRow + static_cast<std::size_t>(s)] = static_cast<float>(
                    best + static_cast<double>(
                               cellScores[currentRow + static_cast<std::size_t>(s)]));
                back[currentRow + static_cast<std::size_t>(s)] = bestPrevious;
            }
        }

        const std::size_t lastRow = static_cast<std::size_t>(frameCount - 1) * columns;
        int bestLast = 0;
        double bestScore = static_cast<double>(kUnreachable);
        for (int s = 0; s < stateCount; ++s) {
            const double value =
                static_cast<double>(score[lastRow + static_cast<std::size_t>(s)]);
            if (value > bestScore) {
                bestScore = value;
                bestLast = s;
            }
        }
        path.assign(static_cast<std::size_t>(frameCount), 0);
        path[static_cast<std::size_t>(frameCount - 1)] = bestLast;
        for (int t = frameCount - 1; t > 0; --t) {
            path[static_cast<std::size_t>(t - 1)] =
                back[static_cast<std::size_t>(t) * columns +
                     static_cast<std::size_t>(path[static_cast<std::size_t>(t)])];
        }
        return path;
    }

}
