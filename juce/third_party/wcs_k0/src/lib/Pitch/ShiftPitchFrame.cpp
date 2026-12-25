#include <more/Pitch/ShiftPitchFrame.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include <more/Dsp/BiquadCurve.h>
#include <more/Dsp/CurveInterp.h>
#include <more/Dsp/DualInterp.h>
#include <more/Dsp/FastExp.h>
#include <more/Dsp/FastLog.h>
#include <more/Dsp/FreqAxis.h>
#include <more/Dsp/PerceptualWeight.h>
#include <more/Dsp/SpectralBands.h>
#include <more/Dsp/TableLerp.h>
#include <more/Dsp/MsvcRand.h>

#include <more/Pitch/PitchWarp.h>

namespace more::pitch {
    namespace {

        constexpr int kFftSize = 2048;
        constexpr float kRateScale = 1.5F;
        constexpr float kBandPadHz = 1000.0F;
        constexpr float kLog2E = 1.442695F;
        constexpr float kLn2 = 0.6931472F;
        constexpr double kLn2Wide = 0.6931471805599453;
        constexpr float kWeightFloorHz = 300.0F;
        constexpr float kWeightPole400Squared = 160000.0F;
        constexpr float kWeightPole1200Squared = 1440000.0F;
        constexpr float kWeightPole3100Squared = 9610000.0F;
        constexpr double kWeightExponent = 0.33;
        constexpr float kMaskSpanHz = 2500.0F;
        constexpr float kMaskSlope = 0.0004F;
        constexpr float kEnvelopeRampHz = 3000.0F;
        constexpr float kRandomPhaseMinimum = 0.5F;
        constexpr float kRandomPhaseScale = 3.051851e-05F;
        constexpr float kTwoPi = 6.2831855F;
        constexpr float kRampStep = 0.055555556F;
        constexpr int kRandomPhaseFirstHarmonic = 12;
        constexpr int kRandomPhaseRampEnd = 0x1F;

        float auditoryWeight(int harmonic, float f0) {
            double hz = (static_cast<double>(harmonic) + 1.0) * static_cast<double>(f0);
            if (hz < static_cast<double>(kWeightFloorHz))
                hz = static_cast<double>(kWeightFloorHz);
            const double squared = hz * hz;
            const double pole400 = squared + static_cast<double>(kWeightPole400Squared);
            const double numerator =
                (squared + static_cast<double>(kWeightPole1200Squared)) * squared * squared *
                (1.0 / (pole400 * pole400));
            const double ratio = numerator / (squared + static_cast<double>(kWeightPole3100Squared));
            return static_cast<float>(std::pow(ratio, kWeightExponent));
        }

        float harmonicAmplitude(float tilt, float magnitude, float logAmplitude) {
            return tilt * magnitude * dsp::fastPow2(logAmplitude * kLog2E);
        }

    }

    std::optional<ShiftPitchResult> shiftPitchFrame(llsm::Frame &frame,
                                                   const ShiftPitchParams &params,
                                                   const float *bandEdges, float targetF0,
                                                   const ShiftPitchResult *reference) {

        const float sourceF0 = frame.f0;
        if (sourceF0 <= 0.0F)
            return std::nullopt;
        const float sourceP8 = frame.p8;
        const int sourceNhar = frame.nhar;
        const int ndim = frame.ndim;

        const float harmonicSpan = static_cast<float>(sourceNhar) * sourceF0;
        const int scaledNhar = static_cast<int>(std::ceil(harmonicSpan / targetF0));
        int harmonicCount = sourceNhar;
        if (scaledNhar > harmonicCount)
            harmonicCount = scaledNhar;
        const std::size_t cellCount =
            static_cast<std::size_t>(ndim) * static_cast<std::size_t>(harmonicCount);

        llsm::Residual &residual = frame.residual;
        const int bandCount = residual.nnos;
        const int halfBins = kFftSize / 2;
        const int binCount = halfBins + 1;

        const int sampleRate = 2 * static_cast<int>(bandEdges[bandCount - 1] + kBandPadHz);

        std::vector<float> freqAxis = dsp::buildFrequencyAxis(kFftSize, sampleRate);

        std::vector<float> sourceGrid(cellCount, 0.0F);
        for (std::size_t i = 0; i < cellCount; ++i)
            sourceGrid[i] = (static_cast<float>(i) + 1.0F) * frame.p12;

        std::vector<float> targetGrid(static_cast<std::size_t>(harmonicCount), 0.0F);
        for (int i = 0; i < harmonicCount; ++i)
            targetGrid[static_cast<std::size_t>(i)] = (static_cast<float>(i) + 1.0F) * sourceF0;

        const float axisUpper = freqAxis[halfBins] * 2.0F - freqAxis[halfBins - 1];

        const float harmonicUpper =
            targetGrid[static_cast<std::size_t>(harmonicCount) - 1] * 2.0F -
            targetGrid[static_cast<std::size_t>(harmonicCount) - 2];

        const float newP8 = remapP8(sourceP8, params.p8Offset);
        frame.p8 = newP8;

        const float invF0 = 1.0F / sourceF0;
        const dsp::ResonatorParams designOld =
            dsp::designResonator(sourceP8, invF0, 1.0F);
        const dsp::ResonatorParams designNew =
            dsp::designResonator(newP8, invF0, 1.0F);

        std::vector<float> phaseSeed(static_cast<std::size_t>(harmonicCount), 0.0F);
        const std::vector<float> weightsOld = dsp::weightingBlock(
            designOld.invF0, designOld.upper, designOld.bandwidth, designOld.lower,
            designOld.scale, targetGrid.data(), harmonicCount, phaseSeed.data());
        const std::vector<float> weightsNew = dsp::weightingBlock(
            designNew.invF0, designNew.upper, designNew.bandwidth, designNew.lower,
            designNew.scale, targetGrid.data(), harmonicCount, nullptr);

        const std::vector<float> magnitude =
            dsp::biquadMagnitudeCurve(targetGrid.data(), sourceNhar, kRateScale, nullptr);

        const std::vector<float> envelope =
            dsp::interpolateDual(ndim * sourceNhar, frame.logAmp.data(), sourceGrid.data(),
                            freqAxis.data(), binCount, harmonicSpan);

        std::vector<float> tiltOld = weightsOld;
        std::vector<float> tiltNew = weightsNew;
        for (int i = 1; i < harmonicCount; ++i) {
            const auto at = static_cast<std::size_t>(i);
            const float divisor = (static_cast<float>(i) + 1.0F) * tiltOld[0];
            tiltOld[at] = tiltOld[at] / divisor;
            const float divisorNew = (static_cast<float>(i) + 1.0F) * tiltNew[0];
            tiltNew[at] = tiltNew[at] / divisorNew;
        }
        tiltOld[0] = 1.0F;
        tiltNew[0] = 1.0F;

        const std::vector<float> sourceWeight =
            dsp::warpTableByValue(targetGrid[0], harmonicUpper, tiltOld.data(), harmonicCount,
                             freqAxis.data(), binCount);

        const std::vector<float> bandFreqs(bandEdges, bandEdges + bandCount + 1);
        const std::vector<float> originalBands =
            dsp::reduceSpectrumToBands(envelope, kFftSize, sampleRate, bandFreqs);

        std::vector<float> work(static_cast<std::size_t>(harmonicCount), 0.0F);
        float weightedOriginal = 0.0F;
        float plainOriginal = 0.0F;
        if (sourceNhar >= 1) {
            for (int i = 0; i < sourceNhar; ++i) {
                const auto cell = static_cast<std::size_t>(i + 1) * static_cast<std::size_t>(ndim) - 1;
                work[static_cast<std::size_t>(i)] =
                    harmonicAmplitude(tiltOld[static_cast<std::size_t>(i)],
                                      magnitude[static_cast<std::size_t>(i)],
                                      frame.logAmp[cell]);
            }
            for (int i = 0; i < sourceNhar; ++i) {
                const float amplitude = work[static_cast<std::size_t>(i)];
                weightedOriginal += amplitude * amplitude * auditoryWeight(i, sourceF0);
            }
            for (int i = 0; i < sourceNhar; ++i) {
                const float amplitude = work[static_cast<std::size_t>(i)];
                plainOriginal += amplitude * amplitude;
            }
        }

        std::vector<float> curve;
        std::vector<float> shifted;
        std::size_t zeroedBands = 0;
        if (sourceF0 < targetF0) {

            const float knee = std::max(targetF0, sourceF0) + 500.0F;
            const float warpX[4] = {0.0F, targetF0, knee, axisUpper};
            const float warpY[4] = {0.0F, sourceF0, knee, axisUpper};
            const std::vector<float> warpedAxis =
                dsp::lerpTable(warpX, warpY, 4, freqAxis.data(), binCount);
            const std::vector<float> warpedCurve =
                dsp::warpTableByValue(freqAxis[0], axisUpper, envelope.data(), binCount,
                                 warpedAxis.data(), binCount);

            while (zeroedBands < static_cast<std::size_t>(bandCount) &&
                   bandEdges[zeroedBands] < knee)
                ++zeroedBands;
            curve = dsp::interpolateCurve(warpedCurve.data(), binCount, freqAxis.data(),
                                     harmonicSpan, targetF0, params.formantKnee,
                                     params.formantGain,params.opening);
            shifted = dsp::reduceSpectrumToBands(curve, kFftSize, sampleRate, bandFreqs);
        } else {
            curve = dsp::interpolateCurve(envelope.data(), binCount, freqAxis.data(), harmonicSpan,
                                     targetF0, params.formantKnee,
                                     params.formantGain,params.opening);
            shifted = dsp::reduceSpectrumToBands(curve, kFftSize, sampleRate, bandFreqs);
        }

        if (static_cast<int>(zeroedBands) < bandCount) {
            for (std::size_t i = zeroedBands; i < static_cast<std::size_t>(bandCount); ++i) {

                float difference = (reference != nullptr)
                                       ? reference->bands[i]
                                       : shifted[i] - originalBands[i];
                shifted[i] = difference;
                if (difference > 1.0F)
                    difference = 1.0F;
                residual.env[i] += difference;
            }
        }
        if (zeroedBands != 0)
            std::fill_n(shifted.begin(), zeroedBands, 0.0F);

        if (sourceNhar < scaledNhar) {
            frame.phase.resize(static_cast<std::size_t>(scaledNhar), 0.0F);
            for (int i = sourceNhar; i < scaledNhar; ++i)
                frame.phase[static_cast<std::size_t>(i)] = phaseSeed[static_cast<std::size_t>(i)];
        }

        frame.f0 = targetF0;

        frame.nhar = scaledNhar;
        frame.p12 = targetF0 / static_cast<float>(ndim);
        const std::size_t newCellCount = static_cast<std::size_t>(ndim) *
                                         static_cast<std::size_t>(scaledNhar);
        for (std::size_t i = 0; i < newCellCount; ++i)
            sourceGrid[i] = (static_cast<float>(i) + 1.0F) * frame.p12;
        for (int i = 0; i < scaledNhar; ++i)
            targetGrid[static_cast<std::size_t>(i)] = (static_cast<float>(i) + 1.0F) * targetF0;

        const float f0RatioGain = static_cast<float>(
            static_cast<long double>(kLn2Wide) *
            std::log2(static_cast<long double>(sourceF0) / static_cast<long double>(targetF0)));
        for (int i = 0; i < binCount; ++i)
            curve[static_cast<std::size_t>(i)] += f0RatioGain;

        const float targetWeightUpper =
            targetGrid[static_cast<std::size_t>(harmonicCount) - 1] * 2.0F -
            targetGrid[static_cast<std::size_t>(harmonicCount) - 2];
        const std::vector<float> targetWeight =
            dsp::warpTableByValue(targetGrid[0], targetWeightUpper, tiltNew.data(), harmonicCount,
                             freqAxis.data(), binCount);
        for (int i = 0; i < binCount; ++i) {
            const double frequency = static_cast<double>(freqAxis[static_cast<std::size_t>(i)]);
            const double edge = static_cast<double>(harmonicSpan);
            double mask = 0.0;
            if (frequency >= edge - static_cast<double>(kMaskSpanHz)) {
                if (frequency >= edge)
                    mask = 1.0;
                else
                    mask = (frequency - edge + static_cast<double>(kMaskSpanHz)) *
                           static_cast<double>(kMaskSlope);
            }
            const float logRatio = dsp::fastLn(sourceWeight[static_cast<std::size_t>(i)] /
                                          targetWeight[static_cast<std::size_t>(i)]);
            const float scaled = (1.0F - 0.01F * params.curveScale) * logRatio;
            const float masked = static_cast<float>(static_cast<double>(logRatio) * mask);
            const float limited = std::clamp(masked, -0.8F, 0.8F);

            const bool useMasked = (limited <= 0.0F || scaled <= limited) &&
                                   (0.0F < limited || limited <= scaled);
            curve[static_cast<std::size_t>(i)] += useMasked ? limited : scaled;
        }

        const std::vector<float> magnitudeNew =
            dsp::biquadMagnitudeCurve(targetGrid.data(), frame.nhar, kRateScale, nullptr);
        const std::vector<float> harmonicCurve =
            dsp::warpTableByValue(freqAxis[0], axisUpper, curve.data(), binCount, targetGrid.data(),
                             frame.nhar);

        float curveGain = 0.0F;
        float curveRatio = 0.0F;
        if (frame.nhar >= 1) {
            for (int i = 0; i < frame.nhar; ++i) {
                work[static_cast<std::size_t>(i)] =
                    harmonicAmplitude(tiltNew[static_cast<std::size_t>(i)],
                                      magnitudeNew[static_cast<std::size_t>(i)],
                                      harmonicCurve[static_cast<std::size_t>(i)]);
            }
            if (params.loudnessPreservation != 0) {
                float weightedNew = 0.0F;
                for (int i = 0; i < frame.nhar; ++i) {
                    const float amplitude = work[static_cast<std::size_t>(i)];
                    weightedNew += amplitude * amplitude * auditoryWeight(i, targetF0);
                }
                const double ratio =
                    std::sqrt(static_cast<double>(weightedOriginal) / static_cast<double>(weightedNew));
                const float clampedRatio =
                    static_cast<float>((ratio <= 2.0) ? ratio : 2.0);
                const float applied = (clampedRatio < 0.5F) ? 0.5F : clampedRatio;

                curveRatio = applied;
                curveGain = (reference != nullptr)
                                ? reference->curveGain
                                : static_cast<float>(std::log(static_cast<long double>(applied)));
                for (int i = 0; i < binCount; ++i)
                    curve[static_cast<std::size_t>(i)] += curveGain;

                for (int i = 0; i < frame.nhar; ++i)
                    work[static_cast<std::size_t>(i)] = static_cast<float>(
                        static_cast<double>(work[static_cast<std::size_t>(i)]) *
                        static_cast<double>(applied));
            }
        } else if (params.loudnessPreservation != 0) {

            curveGain = static_cast<float>(std::log(2.0L));
            for (int i = 0; i < binCount; ++i)
                curve[static_cast<std::size_t>(i)] += curveGain;
        }

        frame.logAmp = dsp::warpTableByValue(freqAxis[0], axisUpper, curve.data(), binCount,
                                        sourceGrid.data(), static_cast<int>(newCellCount));

        float energy = 0.0F;
        for (int i = 0; i < frame.nhar; ++i) {
            const float amplitude = work[static_cast<std::size_t>(i)];
            energy += amplitude * amplitude;
        }

        const float loudness =
            (reference != nullptr)
                ? reference->loudness
                : static_cast<float>(0.5L * std::log(static_cast<long double>(energy) /
                                                     static_cast<long double>(plainOriginal)));

        const long double envelopeGain =
            (params.residualGain < 0.0F)
                ? static_cast<long double>(params.residualGain + 100.0F) * 0.008L + 0.2000000001L
                : static_cast<long double>(params.residualGain) * 0.01L + 1.0000000001L;
        const float envelopeLogGain = static_cast<float>(std::log(envelopeGain));
        for (int i = 0; i < bandCount; ++i)
            residual.env[static_cast<std::size_t>(i)] += envelopeLogGain + loudness;
        if (params.residualGain > 0.0F && bandEdges[0] < kEnvelopeRampHz) {
            std::size_t rampBands = 0;
            while (rampBands < static_cast<std::size_t>(bandCount) &&
                   bandEdges[rampBands] < kEnvelopeRampHz)
                ++rampBands;
            const float keep = 1.0F - params.residualGain * 0.01F;
            for (std::size_t i = 0; i < rampBands; ++i) {
                const float ramp = static_cast<float>(i) * (1.0F - keep) *
                                   (1.0F / static_cast<float>(rampBands));

                residual.env[i] += static_cast<float>(std::log(
                    static_cast<long double>(ramp + keep) + 1e-10L));
            }
        }

        if (params.noiseGain != 0.0F) {
            const float factor =
                static_cast<float>(std::exp(0.025 * static_cast<double>(params.noiseGain)));
            for (llsm::ResidualBlock &block : residual.blocks) {
                for (float &value : block.amplitude)
                    value = static_cast<float>(static_cast<double>(value) *
                                               static_cast<double>(factor));
            }
            for (float &scale : residual.blockScale)
                scale = static_cast<float>(static_cast<double>(scale) / static_cast<double>(factor));
            if (static_cast<float>(params.noiseGain * 0.01F) < 0.0F &&
                scaledNhar > kRandomPhaseFirstHarmonic) {

                if (frame.phase.size() < static_cast<std::size_t>(scaledNhar))
                    frame.phase.resize(static_cast<std::size_t>(scaledNhar), 0.0F);
                const float amount = params.noiseGain * 0.01F;
                for (int i = kRandomPhaseFirstHarmonic; i < scaledNhar; ++i) {
                    const float ramp = (i < kRandomPhaseRampEnd)
                                           ? static_cast<float>(i - kRandomPhaseFirstHarmonic) *
                                                 kRampStep
                                           : 1.0F;
                    const int random = static_cast<int>(dsp::crtRand());
                    frame.phase[static_cast<std::size_t>(i)] +=
                        ramp * amount * kTwoPi *
                        (static_cast<float>(random) * kRandomPhaseScale - kRandomPhaseMinimum);
                }
            }
        }

        ShiftPitchResult result;
        result.bandCount = bandCount;
        result.loudness = loudness;
        result.curveGain = curveGain;
        result.bands = std::move(shifted);
        return result;
    }

}
