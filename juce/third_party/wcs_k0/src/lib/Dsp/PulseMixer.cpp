#include <more/Dsp/PulseMixer.h>

#include <cmath>
#include <cstddef>
#include <vector>

#include <more/Dsp/Excitation.h>
#include <more/Dsp/Statistics.h>

namespace more::dsp {

    void mixPulseWeights(int hopSamples, float *samples, int sampleCount, float sampleRate,
                         const float *f0Track, int f0Count) {

        if (samples == nullptr || f0Track == nullptr || sampleCount <= 0 || f0Count <= 0 ||
            hopSamples < 1) {
            return;
        }

        const std::vector<int> positions = buildPulsePositions(
            f0Track, f0Count, hopSamples, sampleCount, static_cast<int>(sampleRate));
        const int segmentCount = static_cast<int>(positions.size());
        if (segmentCount <= 0) {
            return;
        }

        std::vector<float> weights(static_cast<std::size_t>(segmentCount), 0.0F);
        std::vector<std::vector<float>> windows(static_cast<std::size_t>(segmentCount));
        std::vector<int> periods(static_cast<std::size_t>(segmentCount), 0);

        for (int i = 0; i < segmentCount; ++i) {
            const std::size_t index = static_cast<std::size_t>(i);

            int frameIndex = positions[index] / hopSamples;
            if (f0Count - 1 < frameIndex) {
                frameIndex = f0Count - 1;
            }

            const double ratio =
                static_cast<double>(sampleRate) / static_cast<double>(f0Track[frameIndex]);
            int period = 0;
            if (ratio >= 0.0 && ratio < 33554432.0) {
                period = static_cast<int>(std::round(ratio));
            }
            periods[index] = period;

            const int span = period * 4;
            std::vector<float> &windowA = windows[index];
            windowA.assign(static_cast<std::size_t>(span), 0.0F);
            for (int k = 0; k < span; ++k) {
                const int source = positions[index] + k - period;
                if (source >= 0 && source < sampleCount) {
                    windowA[static_cast<std::size_t>(k)] = samples[source];
                }
            }

            std::vector<float> windowB(static_cast<std::size_t>(span), 0.0F);
            for (int k = 0; k < span; ++k) {
                const int source = positions[index] + k - period * 2;
                if (source >= 0 && source < sampleCount) {
                    windowB[static_cast<std::size_t>(k)] = samples[source];
                }
            }

            float selfA = 0.0F;
            float cross = 0.0F;
            float selfB = 0.0F;
            for (int k = 0; k < span; ++k) {
                const float a = windowA[static_cast<std::size_t>(k)];
                const float b = windowB[static_cast<std::size_t>(k)];
                selfA = static_cast<float>(static_cast<double>(selfA) +
                                           static_cast<double>(a) * static_cast<double>(a));
                cross = static_cast<float>(static_cast<double>(cross) +
                                           static_cast<double>(a) * static_cast<double>(b));
                selfB = static_cast<float>(static_cast<double>(selfB) +
                                           static_cast<double>(b) * static_cast<double>(b));
            }

            if (1e-10 <= static_cast<double>(selfA)) {

                const float p = static_cast<float>(-2.0 * static_cast<double>(selfA) -
                                                   2.0 * static_cast<double>(selfB));
                const float q = static_cast<float>(static_cast<double>(selfB) -
                                                   static_cast<double>(selfA) -
                                                   2.0 * static_cast<double>(cross));
                const float r = static_cast<float>(2.0 * static_cast<double>(cross) -
                                                   static_cast<double>(selfA) -
                                                   static_cast<double>(selfB));

                const float disc = static_cast<float>(static_cast<double>(p) * static_cast<double>(p) -
                                                      4.0 * static_cast<double>(r) *
                                                          static_cast<double>(q));

                const double root = std::sqrt(disc > 0.0 ? static_cast<double>(disc) : 0.0);

                weights[index] = static_cast<float>(-(static_cast<double>(p) + root) /
                                                    static_cast<double>(q) * 0.5);
            }
        }

        const std::vector<float> filtered = windowedSelectionFilter(
            weights.data(), segmentCount, 5);

        for (int i = 2; i < segmentCount - 2; ++i) {
            const std::size_t index = static_cast<std::size_t>(i);
            const int period = periods[index];
            const int position = positions[index];

            const int previousGap = position - positions[index - 1] - period * 2;
            if (!(std::abs(previousGap) < 0.5 * static_cast<double>(period))) {
                continue;
            }

            const int nextGap = positions[index + 1] - position - period * 2;
            if (!(std::abs(nextGap) < 0.5 * static_cast<double>(period))) {
                continue;
            }

            const float weight = filtered[index];
            if (!(static_cast<double>(weight) > 0.01)) {
                continue;
            }

            const int taperLength = period * 2;
            std::vector<float> taper(static_cast<std::size_t>(taperLength), 0.0F);

            for (int k = 0; k < taperLength; ++k) {
                const double angle = 6.283185307179586476925286766559 *
                                     static_cast<double>(k) /
                                     static_cast<double>(taperLength - 1);
                taper[static_cast<std::size_t>(k)] =
                    static_cast<float>((1.0 - std::cos(angle)) * 0.5);
            }

            for (int k = 0; k < taperLength; ++k) {
                const std::size_t slot = static_cast<std::size_t>(k);
                const float tapered = static_cast<float>(
                    static_cast<double>(taper[slot]) *
                    static_cast<double>(windows[index][static_cast<std::size_t>(period + k)]));
                taper[slot] = tapered;
                const int target = position + k - period;
                if (target >= 0 && target < sampleCount) {

                    samples[target] = static_cast<float>(
                        (static_cast<double>(tapered) * static_cast<double>(weight) +
                         static_cast<double>(samples[target])) *
                        (1.0 / (static_cast<double>(weight) + 1.0)));
                }
            }
        }
    }

}
