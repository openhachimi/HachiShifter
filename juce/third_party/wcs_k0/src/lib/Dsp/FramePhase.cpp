#include <more/Dsp/FramePhase.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <cmath>

#include <more/Dsp/DpPathSearch.h>
#include <more/Dsp/MovingAverage.h>

namespace more::dsp {

    namespace {
        constexpr double kPi = 3.14159265358979323846;
        constexpr double kTwoPi = 6.28318530717958647692;

        constexpr double kCandidateStep = 0.03125;

        constexpr float kSmoothRadius = 5.0F;
        constexpr int kCandidateCount = 32;

        constexpr float kUnreachable = -3.0e11F;
    }

    float phaseAngleCost(const float *harmonicPhases, int harmonicCount, float phaseOffset) {
        if (harmonicPhases == nullptr || harmonicCount < 2) {
            return 0.0F;
        }

        double sum = 0.0;
        for (int k = 1; k < harmonicCount; ++k) {
            const double difference = (static_cast<double>(harmonicPhases[k]) -
                                       static_cast<double>(harmonicPhases[k - 1]) -
                                       static_cast<double>(harmonicPhases[0])) +
                                      static_cast<double>(phaseOffset);

            const double wrapped = difference - kTwoPi * std::nearbyint(difference / kTwoPi);
            sum += std::fabs(wrapped);
        }
        return static_cast<float>(sum / static_cast<double>(harmonicCount - 1));
    }

    std::vector<float> pickFramePhase(const std::vector<std::vector<float>> &harmonicPhases,
                                      const std::vector<float> &f0) {
        const int frameCount = static_cast<int>(harmonicPhases.size());
        std::vector<float> result(static_cast<std::size_t>(frameCount), 0.0F);
        if (frameCount <= 0) {
            return result;
        }

        std::vector<float> candidates(static_cast<std::size_t>(kCandidateCount), 0.0F);
        for (int i = 0; i < kCandidateCount; ++i) {
            const double angle = static_cast<double>(i) * kCandidateStep * kPi;
            candidates[static_cast<std::size_t>(i)] = static_cast<float>(angle + angle - kPi);
        }

        std::vector<std::vector<float>> emission(
            static_cast<std::size_t>(frameCount),
            std::vector<float>(static_cast<std::size_t>(kCandidateCount), 1.0F));
        for (int f = 0; f < frameCount; ++f) {
            const auto &phases = harmonicPhases[static_cast<std::size_t>(f)];
            const int harmonicCount = static_cast<int>(phases.size());
            if (harmonicCount < 4) {
                continue;
            }
            const int used = std::min(harmonicCount, 10);
            for (int c = 0; c < kCandidateCount; ++c) {
                const float cost =
                    phaseAngleCost(phases.data(), used, candidates[static_cast<std::size_t>(c)]);
                emission[static_cast<std::size_t>(f)][static_cast<std::size_t>(c)] =
                    static_cast<float>(std::exp(-static_cast<double>(cost)));
            }
        }

        std::vector<float> penalty(static_cast<std::size_t>(kCandidateCount), 0.0F);
        for (int d = 0; d < kCandidateCount; ++d) {
            const double x = static_cast<double>(d) / static_cast<double>(kCandidateCount);
            penalty[static_cast<std::size_t>(d)] =
                static_cast<float>(std::log(std::exp(-100.0 * x * x)));
        }

        std::vector<float> cellScores(
            static_cast<std::size_t>(frameCount) * static_cast<std::size_t>(kCandidateCount), 0.0F);
        for (int f = 0; f < frameCount; ++f) {
            for (int c = 0; c < kCandidateCount; ++c) {
                cellScores[static_cast<std::size_t>(f) * static_cast<std::size_t>(kCandidateCount) +
                           static_cast<std::size_t>(c)] = static_cast<float>(std::log(
                    static_cast<double>(
                        emission[static_cast<std::size_t>(f)][static_cast<std::size_t>(c)])));
            }
        }
        const std::vector<int> path =
            dpPathSearch(cellScores, penalty, frameCount, kCandidateCount);

        std::vector<float> cosine(static_cast<std::size_t>(frameCount), 0.0F);
        std::vector<float> sine(static_cast<std::size_t>(frameCount), 0.0F);
        for (int f = 0; f < frameCount; ++f) {
            const float chosen = candidates[static_cast<std::size_t>(path[static_cast<std::size_t>(f)])];
            result[static_cast<std::size_t>(f)] = chosen;
            const bool voiced = (f < static_cast<int>(f0.size())) && f0[static_cast<std::size_t>(f)] > 0.0F;
            if (voiced) {
                cosine[static_cast<std::size_t>(f)] = static_cast<float>(std::cos(static_cast<double>(chosen)));
                sine[static_cast<std::size_t>(f)] = static_cast<float>(std::sin(static_cast<double>(chosen)));
            }
        }

        const std::vector<float> meanCos = movingAverage(cosine, kSmoothRadius);
        const std::vector<float> meanSin = movingAverage(sine, kSmoothRadius);
        for (int f = 0; f < frameCount; ++f) {
            const bool voiced = (f < static_cast<int>(f0.size())) && f0[static_cast<std::size_t>(f)] > 0.0F;
            if (voiced) {
                result[static_cast<std::size_t>(f)] = static_cast<float>(
                    std::atan2(static_cast<double>(meanSin[static_cast<std::size_t>(f)]),
                               static_cast<double>(meanCos[static_cast<std::size_t>(f)])));
            }
        }
        return result;
    }

    std::vector<int> buildIndexTable(const std::vector<float> &framePhases,
                                     const std::vector<float> &prevHarmonicData,
                                     const std::vector<float> &f0, int nhop, float sampleRate) {
        std::vector<int> out;
        const int frameCount = static_cast<int>(framePhases.size());
        if (frameCount <= 0 || nhop <= 0 || !(sampleRate > 0.0F)) {
            return out;
        }
        out.reserve(static_cast<std::size_t>(frameCount) * static_cast<std::size_t>(nhop));

        float cursor = 0.0F;
        for (int f = 0; f < frameCount; ++f) {
            const float pitch = (f < static_cast<int>(f0.size())) ? f0[static_cast<std::size_t>(f)] : 0.0F;
            float position = 0.0F;

            float nextCursor = cursor;
            if (!(pitch > 0.0F)) {
                nextCursor = static_cast<float>(f * nhop);
            } else {
                const float previous =
                    (f < static_cast<int>(prevHarmonicData.size()))
                        ? prevHarmonicData[static_cast<std::size_t>(f)]
                        : 0.0F;

                const double rounded = std::nearbyint(static_cast<double>(previous) / kTwoPi);
                const double wrappedPrevious = static_cast<double>(previous) - kTwoPi * rounded;
                const double scale = static_cast<double>(sampleRate) / static_cast<double>(pitch);
                position = static_cast<float>(
                    static_cast<double>(f * nhop) +
                    (static_cast<double>(framePhases[static_cast<std::size_t>(f)]) - wrappedPrevious) *
                        scale / kTwoPi);

                const double delta = static_cast<double>(position) - static_cast<double>(cursor);
                const int count = static_cast<int>(std::nearbyint(delta / scale));
                if (count > 0) {
                    const double step = delta / static_cast<double>(count);
                    for (int i = 0; i < count; ++i) {
                        cursor = static_cast<float>(static_cast<double>(cursor) + step);
                        out.push_back(static_cast<int>(std::nearbyint(static_cast<double>(cursor))));
                    }

                    nextCursor = position;
                }
            }
            cursor = nextCursor;
        }
        return out;
    }

}
