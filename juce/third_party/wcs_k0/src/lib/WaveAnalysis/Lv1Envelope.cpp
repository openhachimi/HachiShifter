#include <more/WaveAnalysis/Lv1Envelope.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <more/Dsp/ComplexFft.h>
#include <more/Dsp/FastLog.h>
#include <more/Dsp/FastSine.h>
#include <more/Dsp/MovingAverage.h>

namespace more::wave_analysis {
    namespace {

        constexpr double kPi = 3.14159265358979323846;
        constexpr double kTwoPiF80 = 6.283185307179586;
        constexpr double kSinFloor = 1.0e-4;
        constexpr float kWidthScale = 3.0F;
        constexpr float kHalfWidthScale = 1.5F;
        constexpr float kHarmonicOffset = 1.0F;
        constexpr double kSideLobeWeight = 0.25;
        constexpr double kMainWeight = 0.5;

        constexpr double kPiOver2 = 1.5707963267948966;
        constexpr float kSineParabola1 = 1.27323949F;
        constexpr float kSineParabola2 = 0.405284733F;
        constexpr float kSineLinear = 0.784444869F;
        constexpr float kSineCorrection2 = 0.203639373F;
        constexpr float kSineCorrection4 = 0.0151249412F;
        constexpr float kSineCorrection6 = -0.00322259008F;

    }

    namespace {

        double envelopeLobe(float x, int width) {

            const double sine = std::sin(static_cast<double>(x) * 0.5);

            if (std::fabs(static_cast<double>(static_cast<float>(sine))) >= kSinFloor)
                return std::sin(static_cast<double>(x) * static_cast<double>(width) * 0.5) / sine;
            return static_cast<double>(width);
        }

    }

    double envelopeKernel(double x, int width) {
        if (width <= 0)
            return 0.0;
        const float at = static_cast<float>(x);

        double acc = kMainWeight * envelopeLobe(at, width);

        const double shift = kTwoPiF80 / static_cast<double>(width);
        const float lo = static_cast<float>(static_cast<double>(at) - shift);
        const float hi = static_cast<float>(static_cast<double>(at) + shift);
        acc = kSideLobeWeight * envelopeLobe(lo, width) + acc;
        acc = kSideLobeWeight * envelopeLobe(hi, width) + acc;

        return static_cast<double>(static_cast<float>(acc));
    }

    std::vector<float> buildEnvelopeBins(const float *values, int count, int fftSize, float f0,
                                         float sampleRate) {
        const int bins = fftSize > 1 ? fftSize / 2 + 1 : 0;
        std::vector<float> out(static_cast<std::size_t>(bins > 0 ? bins : 0), 0.0F);
        if (bins <= 0 || values == nullptr || count <= 0 || !(f0 > 0.0F) || !(sampleRate > 0.0F))
            return out;

        const int width = static_cast<int>((sampleRate / f0) * kWidthScale);

        const double rawHalf = static_cast<double>(fftSize) *
                               (static_cast<double>(f0) / static_cast<double>(sampleRate)) *
                               static_cast<double>(kHalfWidthScale);
        const int halfWidth = static_cast<int>(std::ceil(rawHalf));
        if (width <= 0)
            return out;

        for (int harmonic = 0; harmonic < count; ++harmonic) {

            const float freq = f0 * (static_cast<float>(harmonic) + kHarmonicOffset) / sampleRate;
            const int center = static_cast<int>(std::lround(static_cast<double>(fftSize) * freq));
            int lo = center - halfWidth;
            if (lo < 0)
                lo = 0;
            int hi = center + halfWidth + 1;
            if (hi > bins)
                hi = bins;
            for (int bin = lo; bin < hi; ++bin) {

                const double offset = static_cast<double>(bin) / static_cast<double>(fftSize) -
                                      static_cast<double>(freq);
                const double x = offset * 2.0 * kPi;
                const double kernel = envelopeKernel(x, width);
                const double scaled = static_cast<double>(values[harmonic]) * kernel;

                out[static_cast<std::size_t>(bin)] = static_cast<float>(
                    std::max(static_cast<double>(out[static_cast<std::size_t>(bin)]), scaled));
            }
        }
        const double scale = static_cast<double>(f0) / static_cast<double>(sampleRate);
        for (float &value : out)
            value = static_cast<float>(static_cast<double>(value) * scale);
        return out;
    }

    std::vector<float> buildLogEnvelopeTable(const float *values, int count, float f0, int fftSize,
                                             float sampleRate) {

        const float rate = static_cast<float>(static_cast<int>(sampleRate));
        std::vector<float> bins = buildEnvelopeBins(values, count, fftSize, f0, rate);
        if (bins.empty())
            return {};

        const int half = fftSize / 2;
        float peak = bins[0];
        for (int i = 1; i <= half; ++i)
            peak = std::max(peak, bins[static_cast<std::size_t>(i)]);

        const float floorValue = static_cast<float>(1.0e-10 * static_cast<double>(peak));
        for (int i = 0; i <= half; ++i) {
            float &bin = bins[static_cast<std::size_t>(i)];
            if (!(bin > floorValue))
                bin = floorValue;
        }

        const std::vector<float> result =
            whitenedEnvelopeToLog(bins.data(), fftSize, f0 / sampleRate);
        return result;
    }

    float envelopeRefinedSine(float angle) {

        const float sine = kSineParabola1 * angle - kSineParabola2 * angle * std::fabs(angle);
        const float square = sine * sine;
        const float sign = std::signbit(sine) ? -1.0F : 1.0F;
        const float poly = ((sign * kSineCorrection6 * square + sign * kSineCorrection4) * square +
                            sign * kSineCorrection2) *
                           square;
        return kSineLinear * sine + poly;
    }

    float envelopeWrapAngle(double angle) {

        const double turns = angle / dsp::kTwoPi;
        const int whole = static_cast<int>(turns);
        const float halfTurn = (angle >= 0.0) ? 0.5F : -0.5F;
        return static_cast<float>((static_cast<double>(whole) + static_cast<double>(halfTurn)) *
                                      dsp::kTwoPi -
                                  angle);
    }

    std::vector<float> whitenedEnvelopeToLog(const float *spectrum, int fftSize, float scale) {
        std::vector<float> out;
        if (spectrum == nullptr || fftSize < 2)
            return out;
        const int half = fftSize / 2;
        const std::size_t bins = static_cast<std::size_t>(half) + 1;

        std::vector<float> table(static_cast<std::size_t>(fftSize) + 1, 0.0F);
        std::memcpy(table.data(), spectrum, sizeof(float) * bins);

        const int repeat = static_cast<int>(std::ceil(static_cast<double>(fftSize) *
                                                      static_cast<double>(scale)));
        const int mirrorCount = repeat / 2;
        for (int i = 0; i < mirrorCount; ++i)
            table[static_cast<std::size_t>(i)] = table[static_cast<std::size_t>(repeat - i)];

        const float radius = static_cast<float>(static_cast<double>(fftSize) *
                                                static_cast<double>(scale) * (1.0 / 3.0));
        const std::vector<float> averaged = dsp::movingAverage(table.data(), half + 1, radius);

        for (int i = 0; i <= half; ++i) {
            const float guarded = static_cast<float>(1.0e-15 +
                                                     static_cast<double>(averaged[static_cast<std::size_t>(i)]));
            table[static_cast<std::size_t>(i)] = dsp::fastLn32(guarded);
        }

        for (int t = 0; t < half; ++t)
            table[static_cast<std::size_t>(half + 1 + t)] =
                table[static_cast<std::size_t>(half - 1 - t)];

        std::vector<float> spectrumReal(table.begin(), table.begin() + fftSize);
        std::vector<float> spectrumImag(static_cast<std::size_t>(fftSize), 0.0F);
        dsp::complexFftKernel(spectrumReal.data(), spectrumImag.data(), fftSize,
                         true);
        const float inverseSize = 1.0F / static_cast<float>(fftSize);

        std::vector<float> cepstrum(static_cast<std::size_t>(fftSize) + 1, 0.0F);
        for (int i = 0; i < fftSize; ++i)
            cepstrum[static_cast<std::size_t>(i)] =
                spectrumReal[static_cast<std::size_t>(i)] * inverseSize;

        const double twoPiScale = dsp::kTwoPi * static_cast<double>(scale);
        for (int i = 1; i <= half; ++i) {
            const double w1 = kPi * (static_cast<double>(i) * static_cast<double>(scale));
            const float gain = envelopeRefinedSine(envelopeWrapAngle(w1));
            const double iTwoPiScale = static_cast<double>(i) * twoPiScale;
            const float rise = static_cast<float>(1.18 - 0.18 * static_cast<double>(
                                                              envelopeRefinedSine(
                                                                  envelopeWrapAngle(kPiOver2 + iTwoPiScale))));
            cepstrum[static_cast<std::size_t>(i)] = static_cast<float>(
                static_cast<double>(rise) * (static_cast<double>(gain) / w1) *
                static_cast<double>(cepstrum[static_cast<std::size_t>(i)]));
        }

        for (int t = 0; t < half; ++t)
            cepstrum[static_cast<std::size_t>(half + 1 + t)] =
                cepstrum[static_cast<std::size_t>(half - 1 - t)];
        std::fill(spectrumImag.begin(), spectrumImag.end(), 0.0F);
        dsp::complexFftKernel(cepstrum.data(), spectrumImag.data(), fftSize,
                         false);
        out.assign(cepstrum.begin(), cepstrum.begin() + fftSize);
        return out;
    }

}
