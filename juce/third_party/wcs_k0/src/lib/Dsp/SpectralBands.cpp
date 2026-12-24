#include <more/Dsp/SpectralBands.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <more/Dsp/HarmonicFit.h>
#include <more/Dsp/SpectralBandsResidual.h>
#include <more/Dsp/SpectralBandsStft.h>

namespace more::dsp {

    std::vector<float> buildWarpedFrequencyAxis(float freqStart, float freqEnd, int binCount,
                                                float warpScale) {

        constexpr double kWarpLogScale = 5000.0;
        constexpr float kWarpDivisor = 5000.0f;

        std::vector<float> axis(static_cast<std::size_t>(std::max(binCount, 0)) + 1, 0.0f);
        if (binCount <= 0) {
            axis[0] = freqStart;
            return axis;
        }
        const auto a = static_cast<float>(
            kWarpLogScale * std::log(1.0 + static_cast<double>(freqStart) / warpScale));
        const auto b = static_cast<float>(kWarpLogScale *
                                          std::log(1.0 + static_cast<double>(freqEnd) / warpScale));
        for (int i = 0; i <= binCount; ++i) {
            const float along = static_cast<float>(i) / static_cast<float>(binCount);
            const float t = (a + (b - a) * along) / kWarpDivisor;
            axis[static_cast<std::size_t>(i)] = static_cast<float>(
                static_cast<double>(warpScale) * (std::exp(static_cast<double>(t)) - 1.0));
        }
        return axis;
    }

    std::vector<float> reduceSpectrumToBands(const std::vector<float> &spectrum, int fftSize,
                                             int sampleRate, const std::vector<float> &bandFreqs) {
        constexpr float kFirstBandPad = 50.0f;
        constexpr float kHalf = 0.5f;

        const int bandCount = static_cast<int>(bandFreqs.size()) - 1;
        std::vector<float> bands(static_cast<std::size_t>(std::max(bandCount, 0)), 0.0f);
        if (bandCount <= 0)
            return bands;

        const int halfBins = fftSize / 2 + 1;
        for (int i = 0; i < bandCount; ++i) {
            const float lower = (i == 0) ? (bandFreqs[0] - kFirstBandPad)
                                         : bandFreqs[static_cast<std::size_t>(i) - 1];
            const float center = bandFreqs[static_cast<std::size_t>(i)];
            const float upper = bandFreqs[static_cast<std::size_t>(i) + 1];

            const double firstBinExact =
                std::floor(static_cast<double>((lower + center) * kHalf) /
                           static_cast<double>(sampleRate) * static_cast<double>(fftSize));
            const int firstBin =
                (firstBinExact < 0.0) ? 0 : static_cast<int>(std::lround(firstBinExact));
            const double lastBinExact = std::ceil(
                static_cast<double>(fftSize) *
                (static_cast<double>((center + upper) * kHalf) / static_cast<double>(sampleRate)));
            const int lastBin = static_cast<int>(std::lround(lastBinExact));

            if (lastBin < halfBins) {
                const int count = lastBin - firstBin + 1;
                if (count <= 0) {
                    bands[static_cast<std::size_t>(i)] =
                        (i > 0) ? bands[static_cast<std::size_t>(i) - 1] : 0.0f;
                    continue;
                }
                float sum = 0.0f;
                for (int k = 0; k < count; ++k) {
                    const std::size_t at = static_cast<std::size_t>(firstBin + k);
                    if (at < spectrum.size())
                        sum += spectrum[at];
                }
                bands[static_cast<std::size_t>(i)] = sum / static_cast<float>(count);
            } else {

                bands[static_cast<std::size_t>(i)] =
                    (i > 0) ? bands[static_cast<std::size_t>(i) - 1] : 0.0f;
            }
        }
        return bands;
    }

    ResidualAnalysis analyzeResidual(const float *audio, int sampleCount, int sampleRate,
                                     const std::vector<int> &frameOffsets,
                                     const std::vector<float> &f0,
                                     const ResidualSettings &settings) {
        ResidualAnalysis result;
        const int frameCount = static_cast<int>(frameOffsets.size());
        if (audio == nullptr || sampleCount <= 0 || sampleRate <= 0 || frameCount <= 0 ||
            settings.nnos <= 0 || settings.bandEdges.empty()) {
            return result;
        }

        const int fftSize = residualFftSize(settings.windowSeconds, sampleRate);
        if (fftSize < 4) {
            return result;
        }
        const int bins = fftSize / 2 + 1;
        const int bandCount = static_cast<int>(settings.bandEdges.size()) + 1;

        const std::vector<float> samples(audio, audio + sampleCount);

        result.fftSize = fftSize;
        result.nnos = settings.nnos;
        result.bandCount = bandCount;
        result.env.assign(static_cast<std::size_t>(frameCount),
                          std::vector<float>(static_cast<std::size_t>(settings.nnos), 0.0F));

        const int stageStep =
            static_cast<int>(std::nearbyint(0.01 * static_cast<double>(sampleRate)));
        const std::vector<int> stageSteps(static_cast<std::size_t>(frameCount), stageStep);
        const auto spectrum =
            stftLogMagnitudeFrames(samples, sampleCount, frameOffsets, stageSteps, 0, frameCount,
                                   fftSize, "hanning", nullptr, true);
        if (static_cast<int>(spectrum.size()) != frameCount) {
            result.env.clear();
            return result;
        }

        const std::vector<float> axis =
            buildWarpedFrequencyAxis(0.0F, settings.axisUpperHz, settings.nnos, settings.warpParam);

        std::vector<float> linear(static_cast<std::size_t>(bins), 0.0F);
        for (int f = 0; f < frameCount; ++f) {
            const auto &frame = spectrum[static_cast<std::size_t>(f)];
            for (int k = 0; k < bins && k < static_cast<int>(frame.size()); ++k) {

                linear[static_cast<std::size_t>(k)] = static_cast<float>(
                    std::exp(static_cast<double>(frame[static_cast<std::size_t>(k)])));
            }
            const std::vector<float> bands =
                reduceSpectrumToBands(linear, fftSize, sampleRate, axis);
            for (int b = 0; b < settings.nnos; ++b) {
                const float value = (b < static_cast<int>(bands.size()))
                                        ? bands[static_cast<std::size_t>(b)]
                                        : 0.0F;

                const double logValue =
                    (value > 0.0F) ? std::log(static_cast<double>(value)) : -100.0;
                result.env[static_cast<std::size_t>(f)][static_cast<std::size_t>(b)] =
                    static_cast<float>(logValue < -100.0 ? -100.0 : logValue);
            }
        }

        const int divisor = (sampleRate >= 12000) ? (sampleRate / 6000) : 1;
        const int transformDivisor =
            (divisor > 1)
                ? (1 << static_cast<int>(std::ceil(std::log2(static_cast<double>(divisor)))))
                : 1;
        const int bandFftSize = std::max(4, fftSize / transformDivisor);
        const int bandSampleRate = (divisor > 1) ? (sampleRate / divisor) : sampleRate;
        const int decimatedCount = std::max(1, sampleCount / divisor);
        std::vector<int> bandOffsets(static_cast<std::size_t>(frameCount), 0);
        for (int f = 0; f < frameCount; ++f)
            bandOffsets[static_cast<std::size_t>(f)] =
                frameOffsets[static_cast<std::size_t>(f)] / divisor;
        const std::vector<int> fullLengths =
            residualFrameWindowLengths(f0, sampleRate, settings.nhop);
        std::vector<int> windowLengths(fullLengths.size(), 0);
        for (std::size_t f = 0; f < fullLengths.size(); ++f)
            windowLengths[f] = (divisor > 1) ? (fullLengths[f] / divisor) : fullLengths[f];
        result.blocks.assign(static_cast<std::size_t>(bandCount),
                             std::vector<ResidualBlockData>(static_cast<std::size_t>(frameCount)));

        for (int band = 0; band < bandCount; ++band) {
            const std::vector<float> envelope =
                residualBandEnvelope(audio, sampleCount, settings.bandEdges.data(), bandCount, band,
                                     static_cast<float>(sampleRate));
            if (envelope.empty()) {
                continue;
            }

            std::vector<float> decimated(static_cast<std::size_t>(decimatedCount), 0.0F);
            for (int i = 0; i < decimatedCount; ++i)
                decimated[static_cast<std::size_t>(i)] =
                    envelope[static_cast<std::size_t>(i) * static_cast<std::size_t>(divisor)];

            std::vector<std::vector<float>> phases;

            std::vector<float> scales(static_cast<std::size_t>(frameCount), 0.0F);
            const auto magnitudes = stftLogMagnitudeFrames(
                decimated, decimatedCount, bandOffsets, windowLengths, 0, frameCount, bandFftSize,
                "blackman", &phases, true, false, &scales);
            if (static_cast<int>(magnitudes.size()) != frameCount) {
                continue;
            }

            for (int f = 0; f < frameCount; ++f) {
                const float pitch =
                    (f < static_cast<int>(f0.size())) ? f0[static_cast<std::size_t>(f)] : 0.0F;
                result.blocks[static_cast<std::size_t>(band)][static_cast<std::size_t>(f)].scale =
                    scales[static_cast<std::size_t>(f)];
                if (!(pitch > 0.0F)) {
                    continue;
                }

                const dsp::HarmonicFit fit =
                    dsp::fitHarmonics(magnitudes[static_cast<std::size_t>(f)].data(),
                                      phases[static_cast<std::size_t>(f)].data(), bandFftSize,
                                      bandSampleRate, settings.nhare, pitch, settings.fitUpperHz);

                constexpr double kTwoPi = 6.28318530717958647692;
                std::vector<float> wrapped = fit.phase;
                for (float &value : wrapped)
                    value = static_cast<float>(std::remainder(static_cast<double>(value), kTwoPi));
                result.blocks[static_cast<std::size_t>(band)][static_cast<std::size_t>(f)] =
                    ResidualBlockData{fit.amplitude, wrapped, scales[static_cast<std::size_t>(f)]};
            }
        }
        return result;
    }

}
