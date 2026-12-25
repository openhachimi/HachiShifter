#pragma once

#include <vector>

namespace more::pitch {

    struct PitchRange {
        float f0Min = 40.0F;
        float f0Max = 1000.0F;
        float mixTime = 0.0F;
        int biasedMode = 1;
        int suppressSubharmonics = 0;
        float noiseThreshold = 0.1F;
        float transitionScale = 0.2F;
        float transitionWidth = 2.0F;
        float subharmonicWeight = 1.5F;
        float initialMean = 0.0F;
        float initialVariance = 0.0F;
        int refinementPasses = 3;
        int filterLengthDivisor = 10;
        int smoothingRadius = 10;
    };

    PitchRange initPitchRange(float mixTime);

    float searchBestLogScale(const float *means, const float *baseWeights, const float *noiseVars,
                             int pointCount, float minLog10, float maxLog10, int searchLevels);

    std::vector<float> refineF0Track(const PitchRange &range, const float *samples, int sampleCount,
                                     float sampleRate, const float *f0Track, int frameCount);

}
