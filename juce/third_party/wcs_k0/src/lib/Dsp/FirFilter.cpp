#include <more/Dsp/FirFilter.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <cstddef>
#include <cstring>

namespace more::dsp {

    namespace {

        constexpr double kTwoPi = 6.283185307179586476925286766559;
        constexpr double kFourPi = 12.566370614359172953850573533118;
        constexpr double kSixPi = 18.849555921538759430775860299677;

        constexpr double kOne = 1.0;
        constexpr double kHalf = 0.5;
        constexpr double kHammingA = 0.54;
        constexpr double kHammingB = 0.46;
        constexpr double kBlackmanA0 = 0.42;
        constexpr double kBlackmanA1 = 0.5;
        constexpr double kBlackmanA2 = 0.08;
        constexpr double kHarrisA0 = 0.35875;
        constexpr double kHarrisA1 = 0.48829;
        constexpr double kHarrisA2 = 0.14128;
        constexpr double kHarrisA3 = 0.01168;

        bool nameEquals(const char *lhs, const char *rhs) {
            return lhs != nullptr && std::strcmp(lhs, rhs) == 0;
        }

        std::vector<float> makeWindow(int tapCount, const char *windowName) {
            std::vector<float> window(static_cast<std::size_t>(tapCount), 1.0F);

            if (windowName == nullptr) {
                return window;
            }
            if (nameEquals(windowName, "hanning")) {
                for (int i = 0; i < tapCount; ++i) {
                    const double phase = kTwoPi * static_cast<double>(i) /
                                         static_cast<double>(tapCount - 1);
                    window[static_cast<std::size_t>(i)] =
                        static_cast<float>((kOne - std::cos(phase)) * kHalf);
                }
            } else if (nameEquals(windowName, "hamming")) {
                for (int i = 0; i < tapCount; ++i) {
                    const double phase = kTwoPi * static_cast<double>(i) /
                                         static_cast<double>(tapCount - 1);
                    window[static_cast<std::size_t>(i)] =
                        static_cast<float>(kHammingA - std::cos(phase) * kHammingB);
                }
            } else if (nameEquals(windowName, "blackman")) {
                for (int i = 0; i < tapCount; ++i) {
                    const double scaled = static_cast<double>(i) / static_cast<double>(tapCount);
                    const double c2 = std::cos(kTwoPi * scaled);
                    const double c4 = std::cos(kFourPi * scaled);
                    window[static_cast<std::size_t>(i)] = static_cast<float>(
                        kBlackmanA0 - c2 * kBlackmanA1 + c4 * kBlackmanA2);
                }
            } else if (nameEquals(windowName, "blackman_harris")) {
                for (int i = 0; i < tapCount; ++i) {
                    const double scaled = static_cast<double>(i) / static_cast<double>(tapCount);
                    const double c2 = std::cos(kTwoPi * scaled);
                    const double c4 = std::cos(kFourPi * scaled);
                    const double c6 = std::cos(kSixPi * scaled);
                    window[static_cast<std::size_t>(i)] = static_cast<float>(
                        kHarrisA0 - c2 * kHarrisA1 + c4 * kHarrisA2 - c6 * kHarrisA3);
                }
            }
            return window;
        }

    }

    std::vector<float> firFilter(const float *inputSamples, int inputLength, const float *taps,
                                 int tapCount) {
        std::vector<float> out;
        if (inputSamples == nullptr || taps == nullptr || inputLength <= 0 || tapCount <= 0) {
            return out;
        }

        const int scratchLength = inputLength + 2 * tapCount - 1;
        std::vector<float> scratch(static_cast<std::size_t>(scratchLength), 0.0F);
        std::copy(inputSamples, inputSamples + inputLength, scratch.begin() + (tapCount - 1));
        const int outLength = inputLength + tapCount - 1;
        out.assign(static_cast<std::size_t>(outLength), 0.0F);
        for (int i = 0; i < outLength; ++i) {

            double accumulator = 0.0;

            const float *window = scratch.data() + (tapCount - 1) + i;
            for (int k = 0; k < tapCount; ++k) {
                accumulator = static_cast<double>(taps[k]) * static_cast<double>(window[-k]) +
                              accumulator;
            }
            out[static_cast<std::size_t>(i)] = static_cast<float>(accumulator);
        }
        return out;
    }

    std::vector<float> designFirFilter(int tapCount, float cutoffLow, float cutoffHigh,
                                       const char *filterType, const char *windowName) {
        std::vector<float> taps;
        if (tapCount <= 0) {
            return taps;
        }

        const float edgeLow = static_cast<float>(tapCount) * cutoffLow;
        const int floorLow = static_cast<int>(std::floor(edgeLow));
        const int ceilLow = static_cast<int>(std::ceil(edgeLow));
        const float fracLow = edgeLow - static_cast<float>(floorLow);

        std::vector<float> magnitude(static_cast<std::size_t>(tapCount), 0.0F);
        const int lastUsable = tapCount - 1;

        if (nameEquals(filterType, "lowpass")) {
            for (int i = 0; i <= floorLow && i <= lastUsable; ++i) {
                magnitude[static_cast<std::size_t>(i)] = 1.0F;
            }
            if (ceilLow >= 0 && ceilLow <= lastUsable) {
                magnitude[static_cast<std::size_t>(ceilLow)] = fracLow;
            }
        } else if (nameEquals(filterType, "highpass")) {
            for (int i = std::max(0, floorLow + 1); i <= tapCount / 2; ++i) {
                magnitude[static_cast<std::size_t>(i)] = 1.0F;
            }
            if (floorLow >= 0 && floorLow <= lastUsable) {
                magnitude[static_cast<std::size_t>(floorLow)] = 1.0F - fracLow;
            }
        } else if (nameEquals(filterType, "bandpass") || nameEquals(filterType, "bandstop")) {
            const float edgeHigh = static_cast<float>(tapCount) * cutoffHigh;
            const int floorHigh = static_cast<int>(std::floor(edgeHigh));
            const int ceilHigh = static_cast<int>(std::ceil(edgeHigh));
            const float fracHigh = edgeHigh - static_cast<float>(floorHigh);
            const bool isPass = nameEquals(filterType, "bandpass");

            if (!isPass) {
                std::fill(magnitude.begin(), magnitude.end(), 1.0F);
            }
            for (int i = std::max(0, floorLow + 1); i <= floorHigh && i <= lastUsable; ++i) {
                magnitude[static_cast<std::size_t>(i)] = isPass ? 1.0F : 0.0F;
            }
            if (floorLow >= 0 && floorLow <= lastUsable) {
                magnitude[static_cast<std::size_t>(floorLow)] = isPass ? 1.0F - fracLow : fracLow;
            }
            if (ceilHigh >= 0 && ceilHigh <= lastUsable) {
                magnitude[static_cast<std::size_t>(ceilHigh)] = isPass ? fracHigh : 1.0F - fracHigh;
            }
        }

        const int half = tapCount / 2;
        const int upper = (tapCount + 1) / 2;
        if (upper == half) {
            magnitude[static_cast<std::size_t>(half)] = magnitude[static_cast<std::size_t>(half - 1)];
        }
        if (half + 1 < tapCount) {
            int source = tapCount - half;
            int destination = half + 1;
            while (source != 1) {
                --source;
                magnitude[static_cast<std::size_t>(destination)] =
                    magnitude[static_cast<std::size_t>(source)];
                ++destination;
            }
        }

        std::vector<float> impulse(static_cast<std::size_t>(tapCount), 0.0F);
        const double angleStep = kTwoPi / static_cast<double>(tapCount);
        for (int n = 0; n < tapCount; ++n) {
            double accumulator = 0.0;
            for (int k = 0; k < tapCount; ++k) {
                const double angle = angleStep * static_cast<double>(n) * static_cast<double>(k);
                accumulator += std::cos(angle) * static_cast<double>(magnitude[static_cast<std::size_t>(k)]);
            }
            impulse[static_cast<std::size_t>(n)] =
                static_cast<float>(accumulator * (kOne / static_cast<double>(tapCount)));
        }

        std::vector<float> out(static_cast<std::size_t>(tapCount), 0.0F);
        for (int i = 0; i < half; ++i) {
            out[static_cast<std::size_t>(i)] = impulse[static_cast<std::size_t>(upper + i)];
        }
        for (int i = 0; i < upper; ++i) {
            out[static_cast<std::size_t>(half + i)] = impulse[static_cast<std::size_t>(i)];
        }

        const std::vector<float> window = makeWindow(tapCount, windowName);
        for (int i = 0; i < tapCount; ++i) {
            out[static_cast<std::size_t>(i)] *= window[static_cast<std::size_t>(i)];
        }
        return out;
    }

namespace {

    struct FoldedAngle {
        double extended;
        double asFloat;
    };

    FoldedAngle foldAngle(double x) {
        const double turns = std::trunc(x * 0.159154937F);
        const double sign = (x > 0.0) ? 0.5 : -0.5;
        const double w = (turns + sign) * 6.28318548F - x;
        return {w, static_cast<double>(static_cast<float>(w))};
    }

    double sineApproxExtended(double x, bool quadraticFromExtended) {
        constexpr float kTriangleScale = 1.2732395F;
        constexpr float kTriangleSquare = 0.40528473F;
        constexpr float kLinear = 0.78444487F;
        constexpr float kCubic = 0.20363937F;
        constexpr float kQuintic = 0.015124941F;
        constexpr float kSeptic = 0.0032225901F;
        const FoldedAngle angle = foldAngle(x);
        const double sign = std::signbit(angle.asFloat) ? -1.0 : 1.0;
        const double linear = static_cast<double>(kTriangleScale) * angle.extended;
        const double quadratic =
            quadraticFromExtended
                ? (static_cast<double>(kTriangleSquare) * angle.extended) *
                      std::fabs(angle.asFloat)
                : (static_cast<double>(kTriangleSquare) * angle.asFloat) *
                      std::fabs(angle.asFloat);
        const double y = linear - quadratic;
        const double y2 = y * y;
        const double d = -sign * static_cast<double>(kSeptic);
        const double e = sign * static_cast<double>(kQuintic);
        const double f = sign * static_cast<double>(kCubic);
        return y * static_cast<double>(kLinear) + ((d * y2 + e) * y2 + f) * y2;
    }

    double interpolationKernel(double f) {
        if (f == 0.0)
            return 1.0;
        if (f > 4.0 || f < -4.0)
            return 0.0;

        const double sineFull = sineApproxExtended(f * 3.14159265358979323846, false);
        const double sineQuarter = sineApproxExtended(f * 3.14159265358979323846 * 0.25F, true);
        return ((0.10132118364233779 / (f * f)) * sineFull) * 4.0 * sineQuarter;
    }
}

std::vector<float> designLowpassWindowed(const float *input, int sampleCount, float rateScale,
                                         int *outLength) {

    if (outLength != nullptr)
        *outLength = 0;
    if (input == nullptr || sampleCount <= 0 || !(rateScale > 0.0F))
        return {};

    if (rateScale == 1.0F) {
        if (outLength != nullptr)
            *outLength = sampleCount;
        return std::vector<float>(input, input + sampleCount);
    }

    const int outLen = static_cast<int>(std::llround(static_cast<double>(sampleCount) *
                                                     static_cast<double>(rateScale)));
    if (outLength != nullptr)
        *outLength = outLen;
    if (outLen < 1)
        return {};

    std::vector<float> filtered;
    const float *src = input;
    if (rateScale < 1.0F) {
        const std::vector<float> taps =
            designFirFilter(32, 0.5F * rateScale, 0.0F, "lowpass", "hamming");

        filtered = firFilter(input, sampleCount, taps.data(), static_cast<int>(taps.size()));

        if (filtered.size() > 16)
            src = filtered.data() + 16;
    }

    std::vector<float> out(static_cast<std::size_t>(outLen), 0.0F);
    for (int j = 0; j < outLen; ++j) {

        const double t = static_cast<double>(j) * (1.0 / static_cast<double>(rateScale));
        const int i0 = static_cast<int>(t);

        const double frac = t - static_cast<double>(i0);

        float acc = 0.0F;
        for (int d = -3; d <= 4; ++d) {
            const int idx = i0 + d;
            if (idx <= 0 || idx >= sampleCount)
                continue;
            acc = static_cast<float>(interpolationKernel(frac - static_cast<double>(d)) *
                                         static_cast<double>(src[idx]) +
                                     static_cast<double>(acc));
        }
        out[static_cast<std::size_t>(j)] = acc;
    }
    return out;
}

}
