#include <more/Pitch/F0Refine.h>

#include <algorithm>
#include <cmath>

#include <more/Dsp/Kalman.h>

namespace more::pitch {

    PitchRange initPitchRange(float mixTime) {

        PitchRange range;
        range.mixTime = mixTime;
        return range;
    }

    float searchBestLogScale(const float *means, const float *baseWeights, const float *noiseVars,
                             int pointCount, float minLog10, float maxLog10, int searchLevels) {
        if (pointCount <= 0 || means == nullptr || baseWeights == nullptr ||
            noiseVars == nullptr) {
            return (maxLog10 + minLog10) * 0.5F;
        }
        if (searchLevels == 0) {

            return (maxLog10 + minLog10) * 0.5F;
        }

        const float step = (maxLog10 - minLog10) * (1.0F / 6.0F);
        float bestScore = -1.0e10F;
        int bestIndex = 1;

        std::vector<float> variances(static_cast<std::size_t>(pointCount), 0.0F);
        std::vector<float> posterior(static_cast<std::size_t>(pointCount), 0.0F);
        for (int i = 1; i <= 5; ++i) {

            const float exponent = static_cast<float>(i) * step + minLog10;
            const float scale =
                static_cast<float>(std::pow(10.0, static_cast<double>(exponent)));
            for (int k = 0; k < pointCount; ++k) {
                variances[static_cast<std::size_t>(k)] =
                    static_cast<float>(static_cast<double>(baseWeights[k]) *
                                       static_cast<double>(scale));
            }
            float score = 0.0F;
            (void)dsp::kalmanFilterForward(means, variances.data(), noiseVars, pointCount, 1.0F,
                                      &posterior, &score);
            if (bestScore < score) {
                bestScore = score;
                bestIndex = i;
            }
        }

        return searchBestLogScale(means, baseWeights, noiseVars, pointCount,
                                  static_cast<float>(bestIndex - 1) * step + minLog10,
                                  static_cast<float>(bestIndex + 1) * step + minLog10,
                                  searchLevels - 1);
    }

}
