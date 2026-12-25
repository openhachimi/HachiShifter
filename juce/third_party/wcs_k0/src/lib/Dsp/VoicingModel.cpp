#include <more/Dsp/VoicingModel.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <array>

namespace more::dsp {

    namespace {

        constexpr float kLog2E = 1.44269502F;
        constexpr float kMinExponent = -126.0F;
        constexpr float kPolyBase = 4.84252548F;
        constexpr float kPolyScale = 27.7280235F;
        constexpr float kPolyLinear = 1.49012911F;
        constexpr float kPolyOffset = 121.274055F;
        constexpr float kBitScale = 8388608.0F;

        constexpr float kLn128 = 4.85203028F;
        constexpr float kEntropyFloor = 1e-10F;
        constexpr float kSkipThreshold = -20.0F;

        constexpr double kTwoPi = 6.283185307179586476925286766559;
        constexpr double kBiasedQuadratic = -25.000000558793559;
        constexpr float kBiasedOffset = 4.78000021F;
        constexpr float kBiasedWeight = 2.82094789F;
        constexpr float kUnbiasedSlope = -147.213776F;
        constexpr float kUnbiasedWeight = 102.040817F;

        constexpr float kLnBitsScale = 1.1920929e-7F;
        constexpr float kLnMantissa = 1.4980303F;
        constexpr float kLnOffset = 0.35208872F;
        constexpr float kLnReciprocal = 1.72588003F;
        constexpr float kLnBias = 124.225517F;
        constexpr float kLnScale = 0.693147182F;

        float fastLnOfFloat(float value) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            const std::uint32_t mantissaBits = (bits & 0x7fffffu) | 0x3f000000u;
            float mantissa = 0.0F;
            std::memcpy(&mantissa, &mantissaBits, sizeof(mantissa));
            const double scaled = static_cast<double>(bits) * static_cast<double>(kLnBitsScale);
            const double result =
                ((scaled - static_cast<double>(kLnMantissa) * static_cast<double>(mantissa)) -
                 static_cast<double>(kLnReciprocal) /
                     (static_cast<double>(mantissa) + static_cast<double>(kLnOffset))) -
                static_cast<double>(kLnBias);
            return static_cast<float>(result * static_cast<double>(kLnScale));
        }

        float fastLogAdd(float a, float b) {
            const float high = std::max(a, b);
            const float low = std::min(a, b);
            return high + fastLnOfFloat(1.0F + fastExpFromLog2((low - high) * kLog2E));
        }

        float fastExponentialOfDifference(float value) {
            const float clamped = std::min(value, 0.0F);
            return fastExpFromLog2(clamped * kLog2E);
        }

    }

    float fastExpFromLog2(float log2Value) {
        float clamped = std::max(log2Value, kMinExponent);
        const float fraction = clamped - std::floor(clamped);
        const float polynomial =
            (clamped + kPolyOffset + (kPolyScale / (kPolyBase - fraction) - fraction * kPolyLinear)) *
            kBitScale;

        const std::int64_t rounded = static_cast<std::int64_t>(polynomial);
        const std::uint32_t bits = static_cast<std::uint32_t>(rounded);
        float result = 0.0F;
        std::memcpy(&result, &bits, sizeof(result));
        return result;
    }

    float frameEntropyDeficit(const float *logProbabilities, int channelCount) {
        float accumulator = 0.0F;
        if (logProbabilities != nullptr) {
            for (int i = 0; i < channelCount; ++i) {
                const float value = logProbabilities[i];
                if (value > kSkipThreshold) {
                    accumulator -= value * fastExpFromLog2(kLog2E * value);
                }
            }
        }
        return std::max(kLn128 - accumulator, kEntropyFloor);
    }

    float voicedProbability(float value, float mean, float variance, bool biased) {
        const float exponentScale = -0.5F / variance;
        const float difference = value - mean;
        const double log2Numerator =
            static_cast<double>(difference * difference * exponentScale) * static_cast<double>(kLog2E);
        const double numerator =
            static_cast<double>(fastExpFromLog2(static_cast<float>(log2Numerator))) /
            std::sqrt(kTwoPi * static_cast<double>(variance));

        float prior = 0.0F;
        if (biased) {
            const float shifted = static_cast<float>(value + kBiasedOffset);
            const double log2Prior =
                static_cast<double>(shifted * shifted) * kBiasedQuadratic * static_cast<double>(kLog2E);
            prior = kBiasedWeight * fastExpFromLog2(static_cast<float>(log2Prior));
        } else {
            const double log2Prior =
                static_cast<double>(value * kUnbiasedSlope) * static_cast<double>(kLog2E);
            prior = kUnbiasedWeight * fastExpFromLog2(static_cast<float>(log2Prior));
        }
        const double denominator = numerator + static_cast<double>(prior);
        if (denominator == 0.0) {
            return 0.0F;
        }
        return static_cast<float>(numerator / denominator);
    }

    std::vector<float> voicedProbabilityTrack(const std::vector<float> &values,
                                              float transitionProbability, int iterations,
                                              float initialMean, float initialVariance,
                                              float *kernelProbability) {
        const std::size_t frameCount = values.size();
        std::vector<float> probabilities(frameCount, 0.0F);

        float transition = transitionProbability;
        if (frameCount == 0) {
            if (kernelProbability != nullptr) {
                *kernelProbability = transition;
            }
            return probabilities;
        }
        float mean = initialMean;
        float variance = initialVariance;

        const auto logAdd = [](float a, float b) { return fastLogAdd(a, b); };
        const auto logValue = [](float value) { return fastLnOfFloat(value); };

        std::vector<std::array<float, 2>> alpha(frameCount);
        std::vector<std::array<float, 2>> beta(frameCount);

        for (int iteration = 0; iteration < iterations; ++iteration) {

            const float logSwitch = fastLnOfFloat(transition);
            const float logStay = fastLnOfFloat(1.0F - transition);
            for (std::size_t frame = 0; frame < frameCount; ++frame) {
                probabilities[frame] = voicedProbability(values[frame], mean, variance, true);
            }
            alpha[0][0] = logValue(1.0F - probabilities[0]);
            alpha[0][1] = logValue(probabilities[0]);
            for (std::size_t frame = 1; frame < frameCount; ++frame) {
                const float emit0 = logValue(1.0F - probabilities[frame]);
                const float emit1 = logValue(probabilities[frame]);
                alpha[frame][0] = logAdd(alpha[frame - 1][0] + logStay,
                                         alpha[frame - 1][1] + logSwitch) + emit0;
                alpha[frame][1] = logAdd(alpha[frame - 1][0] + logSwitch,
                                         alpha[frame - 1][1] + logStay) + emit1;
            }
            beta[frameCount - 1] = {0.0F, 0.0F};
            for (std::size_t frame = frameCount - 1; frame-- > 0;) {
                const float emit0 = logValue(1.0F - probabilities[frame + 1]);
                const float emit1 = logValue(probabilities[frame + 1]);
                beta[frame][0] = logAdd(logStay + emit0 + beta[frame + 1][0],
                                        logSwitch + emit1 + beta[frame + 1][1]);
                beta[frame][1] = logAdd(logSwitch + emit0 + beta[frame + 1][0],
                                        logStay + emit1 + beta[frame + 1][1]);
            }

            double totalWeight = 0.0;
            double sumValue = 0.0;
            double sumSquare = 0.0;

            const float likelihood = logAdd(alpha[frameCount - 1][0], alpha[frameCount - 1][1]);
            for (std::size_t frame = 1; frame < frameCount; ++frame) {
                const double voicedWeight = static_cast<double>(fastExponentialOfDifference(
                    alpha[frame][1] + beta[frame][1] - likelihood));
                totalWeight += voicedWeight;
                sumValue += voicedWeight * static_cast<double>(values[frame]);
                sumSquare += voicedWeight * static_cast<double>(values[frame]) *
                             static_cast<double>(values[frame]);
            }
            if (totalWeight > 0.0) {
                mean = static_cast<float>(sumValue / totalWeight);
                variance = static_cast<float>(sumSquare / totalWeight -
                                              static_cast<double>(mean) * static_cast<double>(mean));
            }

            {
                double switchingMass = 0.0;
                for (std::size_t frame = 0; frame + 1 < frameCount; ++frame) {
                    const float emit0 = logValue(1.0F - probabilities[frame + 1]);
                    const float emit1 = logValue(probabilities[frame + 1]);
                    switchingMass += static_cast<double>(fastExponentialOfDifference(
                        alpha[frame][1] + logSwitch + emit0 + beta[frame + 1][0] - likelihood));
                    switchingMass += static_cast<double>(fastExponentialOfDifference(
                        alpha[frame][0] + logSwitch + emit1 + beta[frame + 1][1] - likelihood));
                }
                if (totalWeight > 0.0) {
                    transition = static_cast<float>(switchingMass / totalWeight);
                }
            }

        }
        for (std::size_t frame = 0; frame < frameCount; ++frame) {
            probabilities[frame] = voicedProbability(values[frame], mean, variance, true);
        }
        if (kernelProbability != nullptr) {
            *kernelProbability = transition;
        }
        return probabilities;
    }

}
