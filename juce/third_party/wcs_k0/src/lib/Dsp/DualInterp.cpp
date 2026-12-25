#include <more/Dsp/DualInterp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include <more/Dsp/TableLerp.h>

namespace more::dsp {
    namespace {

        constexpr int kTaps = 41;
        constexpr int kCenter = 20;
        constexpr int kOversample = 4;

        constexpr float kQuarter = 0.25f;
        constexpr float kHalf = 0.5f;
        constexpr float kThreeQuarters = 0.75f;
        constexpr float kHalfPi = 1.5707963705062866f;
        constexpr float kInvTwoPi = 0.15915493667125702f;
        constexpr float kTwoPi = 6.2831854820251465f;
        constexpr float kFourOverPi = 1.2732394933700562f;
        constexpr float kFourOverPiSq = 0.40528473258018494f;
        constexpr float kSineFixLinear = 0.7844448685646057f;
        constexpr float kCapPlateau = 0.690779983997345f;
        constexpr float kCapSlope = 0.000690779983997345f;
        constexpr float kTaperWidth = 1000.0f;
        constexpr double kWindowHigh = 0.54;
        constexpr double kWindowLow = 0.46;
        constexpr double kKernelStep = 0.15707963267948966;
        constexpr double kTapStep = 0.7853981633974483;

        constexpr float kFixC1 = -0.0032225900795310736f;
        constexpr float kFixC3 = 0.015124941244721413f;
        constexpr float kFixC4 = 0.20363937318325043f;

        float coarseSine(float phase) {
            return kFourOverPi * phase - kFourOverPiSq * phase * std::fabs(phase);
        }

        float refineSine(float phase) {
            const float coarse = coarseSine(phase);
            const float square = coarse * coarse;
            const float tail = ((kFixC1 * square + kFixC3) * square + kFixC4) * square;
            return phase >= 0.0f ? kSineFixLinear * coarse + tail
                                 : kSineFixLinear * coarse - tail;
        }

        float sineAtQuarterTap(double phase) {
            const int whole = static_cast<int>(phase * static_cast<double>(kInvTwoPi));
            const double adjustment = phase < 0.0 ? -0.5 : 0.5;
            const double wrapped =
                (static_cast<double>(whole) + adjustment) * static_cast<double>(kTwoPi) - phase;
            return refineSine(static_cast<float>(wrapped));
        }

        std::array<float, kTaps> buildKernel() {
            std::array<float, kTaps> kernel{};

            for (int i = 0; i < kTaps; ++i) {
                const double x = static_cast<double>(kHalfPi) +
                                 static_cast<double>(i) * kKernelStep;
                const int whole = static_cast<int>(x * static_cast<double>(kInvTwoPi));
                const double wrapped =
                    (static_cast<double>(whole) + 0.5) * static_cast<double>(kTwoPi) - x;
                const float sine = refineSine(static_cast<float>(wrapped));
                kernel[static_cast<std::size_t>(i)] =
                    static_cast<float>(kWindowHigh - kWindowLow * static_cast<double>(sine));
            }

            for (int i = -kCenter; i < 0; ++i) {
                const double tap = static_cast<double>(i) * kTapStep;
                const float sine = sineAtQuarterTap(tap);
                kernel[static_cast<std::size_t>(kCenter + i)] =
                    static_cast<float>(static_cast<double>(kernel[static_cast<std::size_t>(
                                           kCenter + i)]) *
                                       static_cast<double>(sine) / tap);
            }
            for (int i = 1; i < kCenter; ++i) {
                const double tap = static_cast<double>(i) * kTapStep;
                const float sine = sineAtQuarterTap(tap);
                kernel[static_cast<std::size_t>(kCenter + i)] =
                    static_cast<float>(static_cast<double>(kernel[static_cast<std::size_t>(
                                           kCenter + i)]) *
                                       static_cast<double>(sine) / tap);
            }
            return kernel;
        }

    }

    std::vector<float> interpolateDual(int n, const float *values, const float *axis,
                                       const float *queries, int queryCount,
                                       float maxFrequency) {
        if (queryCount <= 0)
            return {};
        std::vector<float> result(static_cast<std::size_t>(queryCount), 0.0f);
        if (n <= 0 || values == nullptr || axis == nullptr || queries == nullptr)
            return result;

        const int count = n * kOversample + kOversample;
        std::vector<float> grid(static_cast<std::size_t>(count), 0.0f);
        std::vector<float> out(static_cast<std::size_t>(count), 0.0f);

        grid[1] = kQuarter * axis[0];
        grid[2] = kHalf * axis[0];
        grid[3] = kThreeQuarters * axis[0];
        for (int i = 1; i < n; ++i) {
            const float previous = axis[i - 1];
            const float delta = axis[i] - previous;
            float *slot = grid.data() + kOversample * i;
            slot[0] = previous;
            slot[1] = kQuarter * delta + previous;
            slot[2] = kHalf * delta + previous;
            slot[3] = kThreeQuarters * delta + previous;
        }

        const std::array<float, kTaps> kernel = buildKernel();

        const int seed = std::min(count, kCenter);
        for (int j = 0; j < seed; ++j)
            out[static_cast<std::size_t>(j)] =
                kernel[static_cast<std::size_t>(kCenter + j)] * values[0];

        for (int i = 1; i <= n; ++i) {
            const int base = kCenter - kOversample - kOversample * (i - 1);
            const int end = (n > i + 3) ? kOversample * i + kCenter : count;
            const int start = std::max(0, kOversample * i - kCenter);
            const float value = values[i - 1];
            for (int g = start; g < end; ++g) {
                const int tap = base + g;
                if (tap < 0 || tap >= kTaps)
                    continue;
                out[static_cast<std::size_t>(g)] =
                    kernel[static_cast<std::size_t>(tap)] * value +
                    out[static_cast<std::size_t>(g)];
            }
        }

        const std::vector<float> resampled =
            lerpTable(grid.data(), out.data(), count, queries, queryCount);

        const float upperAxis = (n >= 2) ? 2.0f * axis[n - 1] - axis[n - 2] : axis[0];
        const std::vector<float> original =
            warpTableByValue(axis[0], upperAxis, values, n, queries, queryCount);

        const float taperStart = maxFrequency - kTaperWidth;
        for (int k = 0; k < queryCount; ++k) {
            const float query = queries[k];
            float allowance = 0.0f;
            if (query < maxFrequency) {
                allowance = (query < taperStart)
                                ? kCapPlateau
                                : static_cast<float>(kCapSlope * (maxFrequency - query));
            }
            const float ceiling = original[static_cast<std::size_t>(k)] + allowance;
            const float value = resampled[static_cast<std::size_t>(k)];
            result[static_cast<std::size_t>(k)] = value < ceiling ? value : ceiling;
        }
        return result;
    }

}
