#include <more/WaveAnalysis/Lv1Analysis.h>

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>

#include <more/Dsp/BiquadCurve.h>
#include <more/Dsp/FreqAxis.h>
#include <more/Dsp/MinPhaseReconstruct.h>
#include <more/Dsp/NoiseShaping.h>
#include <more/Dsp/PerceptualWeight.h>
#include <more/Dsp/SpectralBands.h>
#include <more/Dsp/TableLerp.h>

#include <more/WaveAnalysis/Lv1Envelope.h>

namespace more::wave_analysis {
    namespace {

        constexpr float kBitsToExponent = 1.1920929e-07F;

        constexpr double kLogC1 = 124.22551499;
        constexpr double kLogC2 = 1.498030302;
        constexpr double kLogC3 = 0.3520887068;
        constexpr double kLogC4 = 1.72587999;

        constexpr double kLn2 = 0.69314718;

        constexpr float kHarmonicOffset = 1.0F;

        constexpr float kBiquadRateScale = 1.5F;

        constexpr float kDesignScale = 1.0F;

        float asFloat(std::uint32_t bits) {
            float value = 0.0F;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }

        std::uint32_t asBits(float value) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        }

    }

    float lv1FastLn(float value) {

        const std::uint32_t bits = asBits(value);
        const float exponent = static_cast<float>(static_cast<double>(bits) *
                                                 static_cast<double>(kBitsToExponent));

        const double mantissa = static_cast<double>(asFloat((bits & 0x7FFFFFu) | 0x3F000000u));

        const double log2Value = static_cast<double>(exponent) - kLogC1 - kLogC2 * mantissa -
                                 kLogC4 / (mantissa + kLogC3);

        return static_cast<float>(static_cast<double>(static_cast<float>(log2Value)) * kLn2);
    }

    void lv1EnvelopeResidual(float *env, const float *ratio, int nhar, float f0,
                             const float *freqAxis, int axisCount) {
        if (env == nullptr || ratio == nullptr || freqAxis == nullptr || nhar <= 0 ||
            axisCount <= 0)
            return;

        std::vector<float> query(static_cast<std::size_t>(nhar) + 1, 0.0F);
        for (int i = 0; i <= nhar; ++i) {
            query[static_cast<std::size_t>(i)] = static_cast<float>(i) * f0;
        }

        std::vector<float> harmonic =
            dsp::lerpTable(freqAxis, env, axisCount, query.data(), nhar + 1);

        for (int k = 1; k <= nhar; ++k) {
            harmonic[static_cast<std::size_t>(k)] = static_cast<float>(
                static_cast<double>(lv1FastLn(ratio[static_cast<std::size_t>(k - 1)])) -
                static_cast<double>(harmonic[static_cast<std::size_t>(k)]));
        }

        harmonic[0] = 0.0F;

        const std::vector<float> spread =
            dsp::lerpTable(query.data(), harmonic.data(), nhar + 1, freqAxis, axisCount);

        const float lastHarmonic =
            static_cast<float>(static_cast<double>(nhar) * static_cast<double>(f0));
        for (int bin = 0; bin < axisCount; ++bin) {
            const auto at = static_cast<std::size_t>(bin);
            if (!(lastHarmonic > freqAxis[at]))
                continue;
            env[at] = static_cast<float>(static_cast<double>(env[at]) +
                                         static_cast<double>(spread[at]));
        }
    }

    namespace {

        void firstPassFrame(int frameIndex, const Lv1FrameInput &frame, float sampleRate, int fftSize,
                            int axisCount, const std::vector<float> &axis, float axisMax,
                            const std::vector<float> &magnitude, const std::vector<float> &warped,
                            int nnos, float *outBins) {
            if (!(frame.f0 > 0.0F) || frame.amplitudes == nullptr || frame.nhar <= 0) {

                if (frame.bandEnvelope == nullptr || nnos <= 0)
                    return;
                const std::vector<float> bands = dsp::reduceSpectrumHalf(
                    warped, std::vector<float>(frame.bandEnvelope,
                                               frame.bandEnvelope + nnos),
                    nnos, fftSize, static_cast<int>(sampleRate));
                for (int bin = 0; bin < axisCount && bin < static_cast<int>(bands.size()); ++bin) {

                    const int at = bin <= 9 ? 10 : bin;
                    const float weight = magnitude[static_cast<std::size_t>(at)];
                    outBins[bin] = static_cast<float>(static_cast<double>(bands[static_cast<std::size_t>(bin)]) -
                                                      std::log(static_cast<double>(weight)));
                }
                return;
            }

            const int nhar = frame.nhar;

            std::vector<float> query(static_cast<std::size_t>(nhar) + 1, 0.0F);
            for (int k = 0; k < nhar; ++k) {
                query[static_cast<std::size_t>(k)] =
                    (static_cast<float>(k) + kHarmonicOffset) * frame.f0;
            }

            query[static_cast<std::size_t>(nhar)] = static_cast<float>(sampleRate) * 0.5F;

            const std::vector<float> weighted =
                dsp::warpTableByValue(axis[0], axisMax, magnitude.data(), axisCount, query.data(), nhar);

            std::vector<float> ratio(static_cast<std::size_t>(nhar), 0.0F);
            for (int k = 0; k < nhar; ++k) {
                const auto at = static_cast<std::size_t>(k);
                const float divisor = at < weighted.size() ? weighted[at] : 0.0F;
                ratio[at] = divisor != 0.0F
                                ? static_cast<float>(static_cast<double>(frame.amplitudes[at]) /
                                                     static_cast<double>(divisor))
                                : frame.amplitudes[at];
            }

            std::vector<float> env =
                buildLogEnvelopeTable(ratio.data(), nhar, frame.f0, fftSize, sampleRate);
            if (static_cast<int>(env.size()) < axisCount)
                env.resize(static_cast<std::size_t>(axisCount), 0.0F);

            const std::vector<float> envBefore = env;

            lv1EnvelopeResidual(env.data(), ratio.data(), nhar, frame.f0, axis.data(), axisCount);

            for (int bin = 0; bin < axisCount; ++bin)
                outBins[bin] = env[static_cast<std::size_t>(bin)];
        }

        void secondPassFrame(int frameIndex, const Lv1FrameInput &frame, float p8, float sampleRate,
                             int axisCount,
                             const std::vector<float> &axis, float axisMax,
                             const std::vector<float> &magnitude, const std::vector<float> &phaseCurve,
                             const float *column, std::vector<float> &row0, std::vector<float> &row1,
                             std::vector<float> &row2) {
            row0.assign(static_cast<std::size_t>(axisCount), 0.0F);
            row1.clear();
            row2.clear();
            if (!(frame.f0 > 0.0F) || frame.amplitudes == nullptr || frame.nhar <= 0)
                return;

            const int nhar = frame.nhar;

            std::vector<float> query(static_cast<std::size_t>(nhar) + 2, 0.0F);
            for (int k = 0; k <= nhar; ++k) {
                query[static_cast<std::size_t>(k)] = static_cast<float>(k) * frame.f0;
            }

            query[static_cast<std::size_t>(nhar) + 1] = static_cast<float>(sampleRate) * 0.5F;

            const std::vector<float> warpMagnitude =
                dsp::warpTableByValue(axis[0], axisMax, magnitude.data(), axisCount, query.data() + 1, nhar);
            const std::vector<float> warpPhase =
                dsp::warpTableByValue(axis[0], axisMax, phaseCurve.data(), axisCount, query.data() + 1, nhar);

            std::vector<float> ratio(static_cast<std::size_t>(nhar), 0.0F);
            std::vector<float> residualPhase(static_cast<std::size_t>(nhar), 0.0F);
            for (int k = 0; k < nhar; ++k) {
                const auto at = static_cast<std::size_t>(k);
                const float divisor = at < warpMagnitude.size() ? warpMagnitude[at] : 0.0F;
                ratio[at] = divisor != 0.0F
                                ? static_cast<float>(static_cast<double>(frame.amplitudes[at]) /
                                                     static_cast<double>(divisor))
                                : frame.amplitudes[at];
                const float harmonicPhase =
                    frame.phases != nullptr ? frame.phases[at] : 0.0F;
                residualPhase[at] = static_cast<float>(
                    static_cast<double>(harmonicPhase) -
                    static_cast<double>(at < warpPhase.size() ? warpPhase[at] : 0.0F));
            }

            std::vector<float> col(static_cast<std::size_t>(axisCount), 0.0F);
            for (int bin = 0; bin < axisCount; ++bin)
                col[static_cast<std::size_t>(bin)] = column[bin];

            const float invF0 = static_cast<float>(1.0 / static_cast<double>(frame.f0));
            const dsp::ResonatorParams design =
                dsp::designResonator(p8, invF0, kDesignScale);

            std::vector<float> weight =
                dsp::weightingBlock(design.invF0, design.upper, design.bandwidth, design.lower,
                                           design.scale, query.data() + 1, nhar, nullptr);
            if (static_cast<int>(weight.size()) < nhar)
                weight.resize(static_cast<std::size_t>(nhar), 0.0F);

            const float head = weight[0];
            const float weightHead = head;
            for (int k = 1; k < nhar; ++k) {
                const auto at = static_cast<std::size_t>(k);
                weight[at] = static_cast<float>(
                    static_cast<double>(weight[at]) /
                    ((static_cast<double>(k) + 1.0) * static_cast<double>(head)));
            }
            weight[0] = 1.0F;

            std::vector<float> logWeight(static_cast<std::size_t>(nhar) + 2, 0.0F);
            for (int k = 0; k < nhar; ++k) {
                logWeight[static_cast<std::size_t>(k + 1)] =
                    static_cast<float>(std::log(static_cast<double>(weight[static_cast<std::size_t>(k)])));
            }
            logWeight[0] = logWeight[1];
            logWeight[static_cast<std::size_t>(nhar) + 1] = logWeight[static_cast<std::size_t>(nhar)];

            const std::vector<float> interpolated = dsp::lerpTable(
                query.data(), logWeight.data(), nhar + 2, axis.data(), axisCount);

            for (int bin = 0; bin < axisCount; ++bin) {
                const auto at = static_cast<std::size_t>(bin);
                const float sub = at < interpolated.size() ? interpolated[at] : 0.0F;
                col[at] = static_cast<float>(static_cast<double>(col[at]) - static_cast<double>(sub));
            }

            for (int k = 0; k < nhar; ++k) {
                const auto at = static_cast<std::size_t>(k);
                const double divisor =
                    std::exp(static_cast<double>(logWeight[static_cast<std::size_t>(k + 1)]));
                ratio[at] = static_cast<float>(static_cast<double>(ratio[at]) / divisor);
            }

            const std::vector<float> minPhase = dsp::minPhaseReconstruct(ratio.data(), nhar);
            for (int k = 0; k < nhar; ++k) {
                const auto at = static_cast<std::size_t>(k);
                const float sub = at < minPhase.size() ? minPhase[at] : 0.0F;
                residualPhase[at] = static_cast<float>(static_cast<double>(residualPhase[at]) -
                                                       static_cast<double>(sub));
            }

            row0 = col;

            row1.assign(static_cast<std::size_t>(nhar), 0.0F);
            for (int k = 0; k < nhar; ++k) {
                row1[static_cast<std::size_t>(k)] =
                    static_cast<float>(std::exp(static_cast<double>(logWeight[static_cast<std::size_t>(k + 1)])));
            }

            row2.assign(static_cast<std::size_t>(nhar), 0.0F);
            const float phaseHead = residualPhase[0];
            row2[0] = phaseHead;
            for (int k = 1; k < nhar; ++k) {
                const auto at = static_cast<std::size_t>(k);
                row2[at] = static_cast<float>(
                    static_cast<double>(residualPhase[at]) -
                    (static_cast<double>(k) + 1.0) * static_cast<double>(phaseHead));
            }

            {
            }
        }

    }

    Lv1Result lv1Analyze(const std::vector<Lv1FrameInput> &frames, const std::vector<float> &p8,
                         const Lv1Settings &settings) {
        Lv1Result result;
        const int axisCount = settings.fftSize / 2 + 1;
        const int nfrm = static_cast<int>(frames.size());
        if (settings.fftSize < 2 || axisCount < 2 || nfrm <= 0)
            return result;

        result.axis = dsp::buildFrequencyAxis(settings.fftSize, settings.sampleRate);
        const int half = settings.fftSize / 2;

        result.axisMax = static_cast<float>(static_cast<double>(result.axis[static_cast<std::size_t>(half)]) * 2.0 -
                                            static_cast<double>(result.axis[static_cast<std::size_t>(half - 1)]));

        const std::vector<float> warped = dsp::buildWarpedFrequencyAxis(0.0F, settings.upperFreq,
                                                                  settings.nnos, settings.warpParam);

        std::vector<float> phaseCurve(static_cast<std::size_t>(axisCount), 0.0F);
        const std::vector<float> magnitude = dsp::biquadMagnitudeCurve(
            result.axis.data(), axisCount, kBiquadRateScale, phaseCurve.data());

        std::vector<std::vector<float>> scratch(static_cast<std::size_t>(axisCount),
                                                std::vector<float>(static_cast<std::size_t>(nfrm), 0.0F));

        for (int f = 0; f < nfrm; ++f) {
            std::vector<float> column(static_cast<std::size_t>(axisCount), 0.0F);
            firstPassFrame(f, frames[static_cast<std::size_t>(f)],
                           static_cast<float>(settings.sampleRate), settings.fftSize, axisCount,
                           result.axis, result.axisMax, magnitude, warped, settings.nnos,
                           column.data());
            for (int bin = 0; bin < axisCount; ++bin)
                scratch[static_cast<std::size_t>(bin)][static_cast<std::size_t>(f)] =
                    column[static_cast<std::size_t>(bin)];
        }

        result.row0.resize(static_cast<std::size_t>(nfrm));
        result.row1.resize(static_cast<std::size_t>(nfrm));
        result.row2.resize(static_cast<std::size_t>(nfrm));
        for (int f = 0; f < nfrm; ++f) {
            std::vector<float> column(static_cast<std::size_t>(axisCount), 0.0F);
            for (int bin = 0; bin < axisCount; ++bin)
                column[static_cast<std::size_t>(bin)] =
                    scratch[static_cast<std::size_t>(bin)][static_cast<std::size_t>(f)];
            const float p8Frame = f < static_cast<int>(p8.size()) ? p8[static_cast<std::size_t>(f)] : 0.0F;
            secondPassFrame(f, frames[static_cast<std::size_t>(f)], p8Frame,
                            static_cast<float>(settings.sampleRate), axisCount, result.axis,
                            result.axisMax, magnitude, phaseCurve, column.data(),
                            result.row0[static_cast<std::size_t>(f)],
                            result.row1[static_cast<std::size_t>(f)],
                            result.row2[static_cast<std::size_t>(f)]);
        }
        return result;
    }

}
