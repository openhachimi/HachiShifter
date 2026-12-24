#include <more/Pitch/F0Range.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <more/Dsp/FastLog.h>
#include <more/Dsp/FastSine.h>
#include <more/Dsp/MsvcRand.h>
#include <more/Dsp/Statistics.h>

#include <more/Pitch/F0Candidates.h>

namespace more::pitch {
    namespace {

        constexpr float kRandUnit = 3.05185094e-05F;
        constexpr float kHalfPi = 1.5707963705062866F;
        constexpr float kTwoPiF = 6.2831854820251465F;
        constexpr float kDitherScale = 0.01F;
        constexpr float kArgMaxFloor = -100.0F;

    }

    std::vector<float> estimateF0Range(const pitch::PitchRange &range, const float *samples,
                                       int sampleCount, int sampleRate, int *frameCountOut) {
        if (frameCountOut != nullptr) {
            *frameCountOut = 0;
        }
        if (samples == nullptr || sampleCount <= 0 || sampleRate <= 0) {
            return {};
        }

        unsigned int &rngState = dsp::crtRandState();
        dsp::crtSrand(0U);

        pitch::F0CandidateOptions options;
        options.f0Min = range.f0Min;
        options.f0Max = range.f0Max;
        options.mixTime = 0.03F;
        options.biasedMode = range.biasedMode;
        options.suppressSubharmonics = range.suppressSubharmonics;
        options.noiseThreshold = range.noiseThreshold;
        options.transitionScale = range.transitionScale;
        options.transitionWidth = range.transitionWidth;
        options.subharmonicWeight = range.subharmonicWeight;
        options.initialMean = range.initialMean;
        options.initialVariance = range.initialVariance;

        const pitch::F0CandidateResult first =
            pitch::estimateF0Candidates(samples, sampleCount, sampleRate, options, &rngState);

        float maxAbs = 0.0F;
        for (int i = 0; i < sampleCount; ++i) {
            maxAbs = std::max(maxAbs, std::fabs(samples[i]));
        }

        std::vector<float> dithered(static_cast<std::size_t>(sampleCount), 0.0F);
        for (int i = 0; i < sampleCount; ++i) {
            const unsigned int r1 = dsp::msvcRand(&rngState);
            const unsigned int r2 = dsp::msvcRand(&rngState);
            const float uniform = static_cast<float>(r1) * kRandUnit;
            std::uint32_t bits = 0;
            std::memcpy(&bits, &uniform, sizeof(bits));
            float mantissa = 0.0F;
            const std::uint32_t mantissaBits = (bits & 0x7fffffu) | 0x3f000000u;
            std::memcpy(&mantissa, &mantissaBits, sizeof(mantissa));

            const double steps = static_cast<double>(bits) * 1.1920929e-07;
            const double logValue =
                (((steps - 1.4980303 * static_cast<double>(mantissa)) -
                  1.72588003 / (static_cast<double>(mantissa) + 0.35208872)) -
                 124.225517) *
                0.693147182 * -2.0;
            const float amplitude = std::sqrt(static_cast<float>(logValue));

            const double phase =
                6.283185307179586 * (static_cast<double>(r2) * static_cast<double>(kRandUnit)) +
                1.57079637;
            const double turns = std::trunc(0.159154937 * phase);
            const float folded = static_cast<float>((turns + 0.5) * 6.28318548 - phase);
            dithered[static_cast<std::size_t>(i)] = static_cast<float>(
                0.01 * static_cast<double>(dsp::sinReduced(folded)) *
                    static_cast<double>(amplitude) * static_cast<double>(maxAbs) +
                static_cast<double>(samples[i]));
        }

        pitch::F0CandidateOptions biased = options;
        biased.mixTime = range.mixTime;
        biased.biasedMode = 1;
        biased.subharmonicWeight = 2.0F;
        const pitch::F0CandidateResult second =
            pitch::estimateF0Candidates(dithered.data(), sampleCount, sampleRate, biased, &rngState);
        const int outCount = static_cast<int>(second.f0.size());
        if (frameCountOut != nullptr) {
            *frameCountOut = outCount;
        }

        const bool allZero =
            std::all_of(second.f0.begin(), second.f0.end(), [](float v) { return v == 0.0F; });
        if (allZero) {
            return std::vector<float>(static_cast<std::size_t>(outCount), 0.0F);
        }

        std::vector<float> refined = pitch::refineF0Track(
            range, samples, sampleCount, static_cast<float>(sampleRate), second.f0.data(), outCount);

        return refined;
    }

}
