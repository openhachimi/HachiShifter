#pragma once

#include <array>
#include <cstddef>
#include <vector>

namespace more::pitch {

    constexpr int kPitchScoreComponents = 16;
    constexpr int kPitchScoreChannels = 128;
    constexpr int kPitchScoreBands = 36;

    struct PitchScoreComponent {
        std::array<float, 6> mean{};

        std::array<float, 5> factor{};

        std::array<float, 25> lu{};
        float logDeterminant = 0.0F;
        float variance = 0.0F;
    };

    struct PitchScoreBandModel {
        std::array<float, kPitchScoreComponents> scales{};
        std::array<PitchScoreComponent, kPitchScoreComponents> components{};
    };

    struct PitchScoreJob {
        const float *frequencyAxis = nullptr;
        int channelCount = kPitchScoreChannels;

        const float *const *out1 = nullptr;
        const float *const *metric1 = nullptr;
        const float *const *out3 = nullptr;
        const float *const *metric2 = nullptr;

        int frameCount = 0;
        int bandCount = kPitchScoreBands;
        const PitchScoreBandModel *bands = nullptr;

        const float *prior = nullptr;

        float *const *scoreRows = nullptr;
    };

    void pitchScoreWorker(const PitchScoreJob &job);

    float fastLnScore(float x);

    PitchScoreBandModel buildPitchScoreBandModel(const float *bandTable);

    PitchScoreBandModel buildPitchScoreBandModel(const float *table, int bandCount,
                                                 int bandIndex);

}
