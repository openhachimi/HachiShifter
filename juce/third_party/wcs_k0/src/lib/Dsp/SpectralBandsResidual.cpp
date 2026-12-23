#include <more/Dsp/SpectralBandsResidual.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include <more/Dsp/BandFilter.h>
#include <more/Dsp/MovingAverage.h>
#include <more/Dsp/SpectralBands.h>
#include <more/Dsp/SpectralBandsStft.h>

namespace more::dsp {

    std::vector<float> residualBandEnvelope(const float *audio, int sampleCount,
                                            const float *bandEdges, int bandCount, int band,
                                            float sampleRate) {
        if (audio == nullptr || bandEdges == nullptr || sampleCount <= 0 || bandCount < 1 ||
            band < 0 || band >= bandCount || sampleRate <= 0.0F) {
            return {};
        }

        constexpr float kHalf = 0.5F;
        constexpr float kRadiusScale = 5.0F;

        float lower = 0.0F;
        float upper = 0.0F;
        float centre = 0.0F;
        const char *kind = "bandpass";
        if (band == 0) {

            lower = kHalf * ((bandEdges[0] / sampleRate) + (bandEdges[0] / sampleRate));
            kind = "lowpass";
            centre = kHalf * bandEdges[0];
        } else if (band == bandCount - 1) {
            const float edge = bandEdges[band - 1] / sampleRate;
            lower = kHalf * (edge + edge);
            kind = "highpass";
            centre = kHalf * (sampleRate + bandEdges[band - 1]);
        } else {
            const float high = bandEdges[band] / sampleRate;
            const float low = bandEdges[band - 1] / sampleRate;
            lower = kHalf * (low + low);
            upper = kHalf * (high + high);
            centre = kHalf * (bandEdges[band] + bandEdges[band - 1]);
        }

        const std::vector<float> filtered = applyBandFilter(audio, sampleCount, lower, upper, kind);

        std::vector<float> squared(static_cast<std::size_t>(sampleCount), 0.0F);
        for (int i = 0; i < sampleCount; ++i) {
            const float value = filtered[static_cast<std::size_t>(i)];
            squared[static_cast<std::size_t>(i)] = value * value;
        }

        const double ratio = static_cast<double>(sampleRate) / static_cast<double>(centre);
        const float radius = static_cast<float>(static_cast<int>(ratio * kRadiusScale));
        const std::vector<float> smoothed = movingAverage(squared, radius);

        std::vector<float> envelope(static_cast<std::size_t>(sampleCount), 0.0F);
        for (int i = 0; i < sampleCount; ++i) {
            envelope[static_cast<std::size_t>(i)] = static_cast<float>(
                std::sqrt(static_cast<double>(smoothed[static_cast<std::size_t>(i)])));
        }

        return envelope;
    }

    std::vector<ResidualBandSpectrum> analyzeResidualBandSpectra(
        const std::vector<float> &audio, int sampleRate, const std::vector<float> &bandEdges,
        const std::vector<float> &bandF0, const std::vector<int> &frameOffsets,
        const std::vector<int> &frameSteps) {
        std::vector<ResidualBandSpectrum> out;
        const int bandCount = static_cast<int>(bandEdges.size());
        const int sampleCount = static_cast<int>(audio.size());
        if (bandCount < 1 || sampleCount <= 0 || frameOffsets.empty()) {
            return out;
        }
        const int frameCount = static_cast<int>(frameOffsets.size());

        for (int band = 0; band < bandCount; ++band) {

            if (band >= static_cast<int>(bandF0.size())) {
                break;
            }
            const int windowLength = residualBandWindowLength(bandF0[band], sampleRate);
            if (windowLength <= 0) {
                continue;
            }

            const std::vector<float> envelope =
                residualBandEnvelope(audio.data(), sampleCount, bandEdges.data(), bandCount, band,
                                     static_cast<float>(sampleRate));
            if (envelope.empty()) {
                continue;
            }

            ResidualBandSpectrum spectrum;
            spectrum.windowLength = windowLength;
            spectrum.magnitudes =
                stftLogMagnitudeFrames(envelope, sampleCount, frameOffsets, frameSteps, 0,
                                       frameCount, windowLength, "blackman");
            out.push_back(std::move(spectrum));
        }
        return out;
    }

    std::vector<float>
        residualReduceSpectrumToBands(const std::vector<std::vector<float>> &spectrum,
                                      int windowLength, int sampleRate,
                                      const std::vector<float> &bandAxis) {
        if (spectrum.empty() || spectrum.front().empty() || windowLength <= 0 || sampleRate <= 0 ||
            bandAxis.empty()) {
            return {};
        }
        const std::size_t bins = spectrum.front().size();
        std::vector<float> out(spectrum.size() * bandAxis.size(), 0.0F);

        std::vector<float> linear(bins, 0.0F);
        for (std::size_t f = 0; f < spectrum.size(); ++f) {
            const auto &frame = spectrum[f];
            if (frame.size() != bins) {
                return {};
            }
            for (std::size_t k = 0; k < bins; ++k) {

                const double stored = static_cast<double>(frame[k]);
                linear[k] = static_cast<float>(std::exp(stored > -69.0 ? stored : -69.0));
            }
            const std::vector<float> bands =
                reduceSpectrumToBands(linear, windowLength, sampleRate, bandAxis);
            for (std::size_t b = 0; b < bands.size() && b < bandAxis.size(); ++b) {
                const double value = static_cast<double>(bands[b]);
                out[f * bandAxis.size() + b] =
                    static_cast<float>(std::log(value > 1e-30 ? value : 1e-30));
            }
        }
        return out;
    }

    int residualBandWindowLength(float f0, int sampleRate) {

        if (f0 <= 0.0F || sampleRate <= 0) {
            return 0;
        }
        const double period = static_cast<double>(sampleRate) / static_cast<double>(f0);
        const double half = std::nearbyint(1.8 * period);
        return static_cast<int>(std::nearbyint(half + half));
    }

    int residualDecimationStride(int sampleRate) {

        if (sampleRate <= 0) {
            return 0;
        }
        return sampleRate / 6000;
    }

    std::vector<float> residualDecimate(const std::vector<float> &envelope, int stride) {
        if (stride <= 0 || envelope.empty()) {
            return {};
        }

        const std::size_t count = envelope.size() / static_cast<std::size_t>(stride);
        std::vector<float> out(count, 0.0F);
        for (std::size_t i = 0; i < count; ++i) {
            out[i] = envelope[i * static_cast<std::size_t>(stride)];
        }
        return out;
    }

    int residualDecimatedBandWindowLength(int windowLength, int stride) {

        if (windowLength <= 0 || stride <= 0) {
            return 0;
        }
        return windowLength / stride;
    }

    int residualDecimatedWindowLength(int fftSize, int stride) {
        if (fftSize <= 0) {
            return 0;
        }
        if (stride <= 1) {
            return fftSize;
        }

        const double exponent = std::nearbyint(std::log2(static_cast<double>(stride)));
        const double scale = std::pow(2.0, exponent);
        if (scale <= 0.0) {
            return fftSize;
        }
        return static_cast<int>(std::nearbyint(static_cast<double>(fftSize) / scale));
    }

    int residualFftSize(float windowSeconds, int sampleRate) {

        if (windowSeconds <= 0.0F || sampleRate <= 0) {
            return 0;
        }
        const double wanted = static_cast<double>(sampleRate) * static_cast<double>(windowSeconds);
        if (wanted <= 1.0) {
            return 0;
        }
        const double exponent = std::ceil(std::log2(wanted));
        if (!(exponent >= 1.0 && exponent <= 24.0)) {
            return 0;
        }
        return 1 << static_cast<int>(exponent);
    }

    std::vector<int> residualFrameWindowLengths(const std::vector<float> &f0, int sampleRate,
                                                int nhop) {

        constexpr double kPeriodsPerWindow = 1.8;
        std::vector<int> lengths(f0.size(), 0);
        for (std::size_t f = 0; f < f0.size(); ++f) {
            if (f0[f] > 0.0F && sampleRate > 0) {
                const double period = static_cast<double>(sampleRate) / static_cast<double>(f0[f]);
                const double half = std::nearbyint(kPeriodsPerWindow * period);
                lengths[f] = static_cast<int>(std::nearbyint(half + half));
            } else {
                lengths[f] = 2 * nhop;
            }
        }
        return lengths;
    }

}
