#include <more/Dsp/NoiseShaping.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <more/Dsp/ComplexFft.h>
#include <more/Dsp/FastExp.h>
#include <more/Dsp/SpectralBands.h>
#include <more/Dsp/TableLerp.h>

namespace more::dsp {
    namespace {

        constexpr double kTwoPi = 6.283185307179586;
        constexpr double kLog2e = 1.4426950408889634;

        float shapedGain(float linearGain) {
            const float exponent = static_cast<float>(kLog2e * static_cast<double>(linearGain));
            return fastPow2(exponent) + 1e-15F;
        }

    }

    std::vector<float> reduceSpectrumHalf(const std::vector<float> &axisX,
                                          const std::vector<float> &valuesY, int pointCount,
                                          int fftSize, int sampleRate) {
        const int queryCount = fftSize / 2 + 1;
        std::vector<float> queryX(static_cast<std::size_t>(queryCount > 0 ? queryCount : 0), 0.0F);
        for (int i = 0; i < queryCount; ++i) {
            queryX[static_cast<std::size_t>(i)] =
                static_cast<float>(sampleRate) * static_cast<float>(i) / static_cast<float>(fftSize);
        }
        if (axisX.empty() || valuesY.empty() || pointCount <= 0 || queryX.empty())
            return {};
        return lerpTable(axisX.data(), valuesY.data(), pointCount, queryX.data(), queryCount);
    }

    std::vector<float> shapeNoiseByEnvelope(int sampleRate, int trimStart, int trimEnd, int nfrm,
                                            int nhop, int spectrumLen, float warpingCurveParam,
                                            float upperFreq, const std::vector<float> &noiseBuffer,
                                            const std::vector<std::vector<float>> &frameBandEnvelopes) {
        std::vector<float> out;
        if (nhop <= 0 || nfrm <= 0 || spectrumLen <= 0 || sampleRate <= 0)
            return out;

        const int fftSize = std::max(512, 2 * nhop);
        const int halfPlus1 = fftSize / 2 + 1;
        const int stride = std::min(nhop, fftSize / 4);
        if (stride <= 0)
            return out;
        const std::size_t outLength = static_cast<std::size_t>(nhop) * static_cast<std::size_t>(nfrm) +
                                      static_cast<std::size_t>(4 * fftSize);
        out.assign(outLength, 0.0F);

        std::vector<float> window(static_cast<std::size_t>(fftSize), 0.0F);
        for (int i = 0; i < fftSize; ++i) {
            window[static_cast<std::size_t>(i)] = static_cast<float>(
                (1.0 - std::cos(kTwoPi * static_cast<double>(i) /
                                static_cast<double>(fftSize - 1))) *
                0.5);
        }
        float strideSum = 0.0F;
        for (int i = 0; i < fftSize; i += stride)
            strideSum += window[static_cast<std::size_t>(i)];
        for (float &value : window)
            value = std::sqrt(value);
        float halfSum = 0.0F;
        for (float value : window)
            halfSum += value;
        halfSum *= 0.5F;

        const float magnitudeScale = (halfSum != 0.0F) ? 1.0F / halfSum : 0.0F;
        const float overlapScale = (strideSum != 0.0F) ? 1.0F / strideSum : 0.0F;

        const std::vector<float> axis =
            buildWarpedFrequencyAxis(0.0F, upperFreq, spectrumLen, warpingCurveParam);
        if (axis.size() < static_cast<std::size_t>(spectrumLen + 1))
            return out;

        const int startStep = std::max(0, (trimStart - fftSize) / stride);
        int endStep = nfrm * (nhop / stride);
        if (trimEnd != 0) {
            const int candidate = (trimEnd + fftSize) / stride;
            if (endStep == 0 || endStep > candidate)
                endStep = candidate;
        }

        std::vector<float> slice(static_cast<std::size_t>(fftSize), 0.0F);
        std::vector<float> real(static_cast<std::size_t>(fftSize), 0.0F);
        std::vector<float> imag(static_cast<std::size_t>(fftSize), 0.0F);
        std::vector<float> scratch(static_cast<std::size_t>(fftSize), 0.0F);
        std::vector<float> work(static_cast<std::size_t>(2 * fftSize), 0.0F);

        for (int step = startStep; step < endStep; ++step) {
            const int centre = step * stride;

            for (int i = 0; i < fftSize; ++i) {
                const int at = centre + i - fftSize / 2;
                float value = 0.0F;
                if (at >= 0 && static_cast<std::size_t>(at) < noiseBuffer.size())
                    value = noiseBuffer[static_cast<std::size_t>(at)];
                slice[static_cast<std::size_t>(i)] = value * window[static_cast<std::size_t>(i)];
            }

            complexFft(slice.data(), nullptr, real.data(), imag.data(), fftSize, work.data(), -1.0F);

            std::vector<float> magnitude(static_cast<std::size_t>(halfPlus1), 0.0F);
            for (int i = 0; i < halfPlus1; ++i) {
                const float re = real[static_cast<std::size_t>(i)];
                const float im = imag[static_cast<std::size_t>(i)];
                magnitude[static_cast<std::size_t>(i)] =
                    std::sqrt(re * re + im * im) * magnitudeScale;
            }

            std::vector<float> bands =
                reduceSpectrumToBands(magnitude, fftSize, sampleRate, axis);

            const int envelopeFrame = centre / nhop;
            if (envelopeFrame >= 0 && envelopeFrame < static_cast<int>(frameBandEnvelopes.size())) {
                const std::vector<float> &envelope =
                    frameBandEnvelopes[static_cast<std::size_t>(envelopeFrame)];
                const int count = std::min(spectrumLen, static_cast<int>(bands.size()));
                const int available = std::min(count, static_cast<int>(envelope.size()));
                for (int band = 0; band < available; ++band) {
                    bands[static_cast<std::size_t>(band)] =
                        envelope[static_cast<std::size_t>(band)] -
                        static_cast<float>(std::log(1e-15 + static_cast<double>(
                                                          bands[static_cast<std::size_t>(band)])));
                }
            }

            const std::vector<float> gains =
                reduceSpectrumHalf(axis, bands, spectrumLen, fftSize, sampleRate);
            const int gainCount = std::min(halfPlus1, static_cast<int>(gains.size()));
            for (int i = 0; i < gainCount; ++i) {
                const float factor = shapedGain(gains[static_cast<std::size_t>(i)]);
                real[static_cast<std::size_t>(i)] *= factor;
                imag[static_cast<std::size_t>(i)] *= factor;
            }

            const int half = fftSize / 2;
            if (half == (fftSize + 1) / 2) {
                real[static_cast<std::size_t>(half)] = real[static_cast<std::size_t>(half - 1)];
                imag[static_cast<std::size_t>(half)] = imag[static_cast<std::size_t>(half - 1)];
            }
            for (int i = half + 1; i < fftSize; ++i) {
                real[static_cast<std::size_t>(i)] = real[static_cast<std::size_t>(fftSize - i)];
                imag[static_cast<std::size_t>(i)] = -imag[static_cast<std::size_t>(fftSize - i)];
            }

            complexFft(real.data(), imag.data(), scratch.data(), nullptr, fftSize, work.data(),
                       1.0F);

            for (int i = 0; i < fftSize; ++i) {
                const int at = centre + i - fftSize / 2;
                if (at < 0 || static_cast<std::size_t>(at) >= out.size())
                    continue;
                out[static_cast<std::size_t>(at)] +=
                    window[static_cast<std::size_t>(i)] * scratch[static_cast<std::size_t>(i)] *
                    overlapScale;
            }
        }
        return out;
    }

}
