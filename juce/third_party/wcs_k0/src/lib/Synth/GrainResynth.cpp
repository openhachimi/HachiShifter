#include <more/Synth/GrainResynth.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <more/Dsp/FirFilter.h>
#include <more/Dsp/MsvcRand.h>

namespace more::synth {
    namespace {

        constexpr double kPi = 3.14159265358979323846;
        constexpr double kTwoPi = 6.28318530717958647692;
        constexpr float kRandScale = 0x1p-15F;
        constexpr float kHalf = 0.5F;
        constexpr float kBlendCoefficient = 1.5F;
        constexpr double kTimeJitterThreshold = 0.2;
        constexpr float kTimeJitterScale = 0.03F;
        constexpr float kAmplitudeJitterScale = 0.3F;

        constexpr float kPhaseGainTable[6] = {
            -0.89830506F, -0.69491524F, -0.1864407F,
            0.62711865F, 0.8305084F, 0.32203388F
        };

        float randomUnit() {
            return static_cast<float>(dsp::crtRand()) * kRandScale;
        }

    }

    std::vector<float> grainResynthesize(const Wavee &wave, const llsm::Model &model,
                                         std::span<const float> src, float blend) {
        const int sampleCount = wave.length;
        if (sampleCount <= 0 || static_cast<std::size_t>(sampleCount) > src.size())
            return {};

        std::vector<float> output(static_cast<std::size_t>(sampleCount), 0.0F);
        std::vector<float> mask(static_cast<std::size_t>(sampleCount), 0.0F);
        const int grainCount = static_cast<int>(wave.schedule.size());
        const int frameCount = model.params.nfrm;
        const int hop = model.params.nhop;
        if (grainCount < 2 || frameCount <= 0 || hop <= 0 || model.frames.empty())
            return std::vector<float>(src.begin(), src.begin() + sampleCount);

        for (int grainIndex = 0; grainIndex < grainCount; ++grainIndex) {
            const int position = wave.schedule[static_cast<std::size_t>(grainIndex)];
            int halfLength = 0;
            if (grainIndex < 2) {
                if (grainIndex == 0) {
                    halfLength = wave.schedule[1] - position;
                } else {
                    halfLength = position - wave.schedule[0];
                }
            } else if (grainIndex < grainCount - 1) {
                halfLength = position - wave.schedule[static_cast<std::size_t>(grainIndex - 1)];
                const int nextGap = wave.schedule[static_cast<std::size_t>(grainIndex + 1)] -
                                    position;
                if (nextGap <= halfLength)
                    halfLength = nextGap;
            } else {
                halfLength = position - wave.schedule[static_cast<std::size_t>(grainIndex - 1)];
            }

            const int windowLength = halfLength * 2;
            if (windowLength <= 0)
                continue;

            std::vector<float> window(static_cast<std::size_t>(windowLength), 0.0F);
            for (int k = 0; k < windowLength; ++k) {
                window[static_cast<std::size_t>(k)] = static_cast<float>(
                    (1.0 - std::cos(static_cast<double>(k) * kTwoPi /
                                    static_cast<double>(windowLength - 1))) *
                    kHalf);
            }

            int frameIndex = position / hop;
            if (frameIndex >= frameCount)
                frameIndex = frameCount - 1;
            if (frameIndex < 0)
                frameIndex = 0;
            const llsm::Frame &frame = model.frames[static_cast<std::size_t>(frameIndex)];

            int shiftSamples = 0;
            if (static_cast<double>(blend) > kTimeJitterThreshold) {
                const float phase = static_cast<float>(
                    std::cos(static_cast<double>(grainIndex) * kPi / 3.0));
                const float jitter = kTimeJitterScale * frame.p2b *
                                     static_cast<float>(halfLength) *
                                     (phase - 0.5F + randomUnit());
                shiftSamples = static_cast<int>(std::lround(jitter));
            }

            const float phaseGain = kPhaseGainTable[grainIndex % 6];
            const float amplitude =
                kBlendCoefficient * frame.p2b *
                    ((randomUnit() - 0.5F) * kAmplitudeJitterScale +
                     blend * phaseGain) +
                1.0F;
            const float alternate = (grainIndex & 1) ? -1.5F : 0.5F;
            const float dice = randomUnit();
            const float weight = blend * kBlendCoefficient * frame.p2d * (alternate + dice) +
                                 amplitude;
            const int firstIndex = position - halfLength;
            for (int k = 0; k < windowLength; ++k) {
                const int index = firstIndex + k;
                const int shifted = index + shiftSamples;

                if (index >= 0 && index < sampleCount - 1 && shifted >= 0 &&
                    shifted < sampleCount - 1) {
                    const float windowValue = window[static_cast<std::size_t>(k)];
                    mask[static_cast<std::size_t>(index)] += windowValue;
                    output[static_cast<std::size_t>(shifted)] +=
                        windowValue * src[static_cast<std::size_t>(index)] * weight;
                }
            }
        }

        for (int i = 0; i < sampleCount; ++i) {
            const float coverage = mask[static_cast<std::size_t>(i)];
            if (coverage <= 1.0F)
                output[static_cast<std::size_t>(i)] +=
                    (1.0F - coverage) * src[static_cast<std::size_t>(i)];
        }
        return output;
    }

    std::vector<float> synthesizeWavee(const Wavee &wave, const llsm::Model &model) {
        const int sampleCount = wave.length;
        if (sampleCount <= 0 || static_cast<std::size_t>(sampleCount) > wave.samples.size() ||
            !(wave.sampleRate > 0.0F)) {
            return {};
        }

        const std::vector<float> taps =
            dsp::designFirFilter(32, 1500.0F / wave.sampleRate, 0.0F, "lowpass", "hanning");
        const std::vector<float> filtered =
            dsp::firFilter(wave.samples.data(), sampleCount, taps.data(),
                      static_cast<int>(taps.size()));
        const std::size_t delay = 16;
        if (filtered.size() < delay + static_cast<std::size_t>(sampleCount))
            return {};

        std::vector<float> residual(static_cast<std::size_t>(sampleCount), 0.0F);
        for (int i = 0; i < sampleCount; ++i) {
            residual[static_cast<std::size_t>(i)] =
                wave.samples[static_cast<std::size_t>(i)] -
                filtered[delay + static_cast<std::size_t>(i)];
        }

        std::vector<float> lowBand = grainResynthesize(
            wave, model, std::span<const float>(filtered.data() + delay, sampleCount), 0.1F);
        std::vector<float> residualBand = grainResynthesize(
            wave, model, std::span<const float>(residual.data(), sampleCount), 0.5F);
        if (lowBand.size() != static_cast<std::size_t>(sampleCount) ||
            residualBand.size() != static_cast<std::size_t>(sampleCount)) {
            return {};
        }
        for (int i = 0; i < sampleCount; ++i) {
            lowBand[static_cast<std::size_t>(i)] += residualBand[static_cast<std::size_t>(i)];
        }
        return lowBand;
    }

}
