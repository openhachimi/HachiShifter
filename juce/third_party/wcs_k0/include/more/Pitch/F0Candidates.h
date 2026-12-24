#pragma once

#include <vector>

namespace more::pitch {

    std::vector<float> periodicityEnvelope(const float *signal8k, int sampleCount, float f0Min,
                                           std::vector<float> *filtered = nullptr);

    struct PeriodicityFrontEnd {
        std::vector<float> signal;
        std::vector<float> envelope;
    };

    PeriodicityFrontEnd periodicityFrontEnd(const float *signal8k, int sampleCount, float f0Min,
                                            float noiseThreshold, unsigned int seed = 0U,
                                            unsigned int *rngState = nullptr);

    struct F0CandidateOptions {
        float f0Min = 70.0F;
        float f0Max = 800.0F;
        float mixTime = 256.0F / 44100.0F;
        int biasedMode = 1;
        int suppressSubharmonics = 0;
        float noiseThreshold = 0.1F;
        float transitionScale = 0.2F;
        float transitionWidth = 2.0F;
        float subharmonicWeight = 2.0F;
        float initialMean = 0.0F;
        float initialVariance = 0.0F;
    };

    struct F0CandidateResult {

        std::vector<float> f0;

        std::vector<std::vector<float>> scoreRows;

        std::vector<float> entropyDeficit;

        std::vector<float> frequencies;
    };

    F0CandidateResult estimateF0Candidates(const float *samples, int sampleCount, int sampleRate,
                                           const F0CandidateOptions &options,
                                           unsigned int *rngState = nullptr);

    F0CandidateResult estimateF0CandidatesFrom8kSignal(const float *signal8k, int count8k,
                                                       const F0CandidateOptions &options);

}
