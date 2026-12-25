#include <more/Dsp/BandSpectrumWorker.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <more/Dsp/BandSpectrum.h>
#include <more/Dsp/FftConvolve.h>
#include <more/Dsp/Resample.h>
#include <more/Dsp/TableLerp.h>
#include <more/Dsp/WindowBank.h>

namespace more::dsp {

    namespace {
        constexpr double kTwoPi = 6.283185307179586476925286766559;
        constexpr double kHalfPi = 1.5707963267948966192313216916398;

        const float kNuttall98[4] = {0.363582F, 0.489178F, 0.1366F, 0.010641F};
        const float kHanning[4] = {0.5F, 0.5F, 0.0F, 0.0F};

    }

    const float *nuttall98Coefficients() { return kNuttall98; }
    const float *hanningCoefficients() { return kHanning; }

    WindowCoefficients windowTypeFromName(const char *name) {

        const auto matches = [name](const char *candidate) {
            if (name == nullptr) {
                return false;
            }
            const std::size_t length = std::strlen(candidate) + 1;
            return std::strncmp(candidate, name, length) == 0;
        };
        if (matches("nuttall83")) {
            return WindowCoefficients{{0.338946015F, 0.481972992F, 0.161054F, 0.018027F}};
        }
        if (matches("nuttall98")) {
            return WindowCoefficients{{0.363582F, 0.489178F, 0.1366F, 0.010641F}};
        }
        if (matches("hanning")) {
            return WindowCoefficients{{0.5F, 0.5F, 0.0F, 0.0F}};
        }
        if (matches("hamming")) {
            return WindowCoefficients{{0.54F, 0.46F, 0.0F, 0.0F}};
        }
        if (matches("blackman")) {
            return WindowCoefficients{{0.42F, 0.5F, 0.08F, 0.0F}};
        }
        if (matches("blackman-harris")) {
            return WindowCoefficients{{0.35875F, 0.48829F, 0.14128F, 0.0F}};
        }
        return WindowCoefficients{{0.363582F, 0.489178F, 0.1366F, 0.010641F}};
    }

    void bandSpectrumWorker(const BandSpectrumJob &job) {
        const float *coeffA = job.nuttall98 != nullptr ? job.nuttall98 : kNuttall98;
        const float *coeffB = job.hanning != nullptr ? job.hanning : kHanning;
        if (job.signal == nullptr || job.frequencies == nullptr || job.queryX == nullptr ||
            job.sampleCenters == nullptr || job.queryCount <= 0 || job.bandCount <= 0) {
            return;
        }

        for (int band = 0; band < job.bandCount; ++band) {

            const float freq = job.frequencies[band];
            const float bandwidth = job.bandwidths != nullptr ? job.bandwidths[band] : freq;
            if (!(freq > 0.0F)) {
                continue;
            }

            const int period = static_cast<int>(0.5 / static_cast<double>(freq));
            if (period <= 0) {
                continue;
            }
            const int count = job.sampleCount / period;

            std::vector<float> positions(static_cast<std::size_t>(std::max(count, 0)), 0.0F);
            for (int i = 0; i < count; ++i) {
                positions[static_cast<std::size_t>(i)] =
                    static_cast<float>(i * period);
            }

            const float twiddleStep = static_cast<float>(kTwoPi * static_cast<double>(freq));

            const int kernelLenA = static_cast<int>(
                std::ceil(4.0 / static_cast<double>(bandwidth)));
            const float periodBandwidth = static_cast<float>(period) * bandwidth;
            const double kernelScaleB = static_cast<double>(periodBandwidth) * kHalfPi;
            const int kernelLenB = static_cast<int>(
                std::ceil(4.0 / static_cast<double>(periodBandwidth)));
            if (kernelLenA <= 0 || kernelLenB <= 0) {
                continue;
            }

            const std::vector<float> analysisWindow =
                windowBank(coeffA, 4, kernelLenA, static_cast<float>(kHalfPi * bandwidth));
            const std::vector<float> synthWindowA =
                windowBank(coeffA, 4, kernelLenB, static_cast<float>(kernelScaleB));
            const std::vector<float> synthWindowB =
                windowBank(coeffB, 4, kernelLenB, static_cast<float>(kernelScaleB));

            std::vector<float> blockReal(static_cast<std::size_t>(job.sampleCount), 0.0F);
            std::vector<float> blockImag(static_cast<std::size_t>(job.sampleCount), 0.0F);
            const std::vector<float> twiddle = allocTwiddleTable(job.sampleCount, twiddleStep);
            for (int i = 0; i < job.sampleCount; ++i) {
                const float x = job.signal[i];
                blockReal[static_cast<std::size_t>(i)] =
                    twiddle[static_cast<std::size_t>(i) * 2] * x;
                blockImag[static_cast<std::size_t>(i)] =
                    x * twiddle[static_cast<std::size_t>(i) * 2 + 1];
            }

            const std::size_t convLength =
                static_cast<std::size_t>(job.sampleCount + kernelLenA);
            std::vector<float> convReal(convLength, 0.0F);
            std::vector<float> convImag(convLength, 0.0F);
            fftConvolve(job.sampleCount, blockReal.data(), blockImag.data(),
                        analysisWindow.data(), kernelLenA, convReal.data(), convImag.data());
            const int halfA = kernelLenA / 2;
            std::memcpy(blockReal.data(), convReal.data() + halfA,
                        static_cast<std::size_t>(job.sampleCount) * sizeof(float));
            std::memcpy(blockImag.data(), convImag.data() + halfA,
                        static_cast<std::size_t>(job.sampleCount) * sizeof(float));

            std::vector<float> valuesReal(static_cast<std::size_t>(count + 256), 0.0F);
            std::vector<float> valuesImag(static_cast<std::size_t>(count + 256), 0.0F);
            auto decimateAndResample = [&](std::vector<float> &re, std::vector<float> &im,
                                           int passIndex) {
                for (int i = 0; i < count; ++i) {
                    re[static_cast<std::size_t>(i)] = blockReal[static_cast<std::size_t>(i * period)];
                    im[static_cast<std::size_t>(i)] = blockImag[static_cast<std::size_t>(i * period)];
                }

                resampleLinear(count + 256, re.data(), im.data(), synthWindowA.data(),
                               synthWindowB.data(), kernelLenB);
            };

            decimateAndResample(valuesReal, valuesImag, 1);

            if (count > 0) {
                const std::vector<float> values =
                    lerpTable(positions.data(), valuesReal.data(), count, job.queryX,
                              job.queryCount);
                if (job.out1 != nullptr) {
                    for (int q = 0; q < job.queryCount; ++q) {
                        job.out1[q][band] = values[static_cast<std::size_t>(q)];
                    }
                }
            }

            if (job.out3 != nullptr) {
                const std::vector<float> twiddle2 =
                    allocTwiddleTable(job.sampleCount, twiddleStep + twiddleStep);
                for (int i = 0; i < job.sampleCount; ++i) {
                    const float x = job.signal[i];
                    blockReal[static_cast<std::size_t>(i)] =
                        twiddle2[static_cast<std::size_t>(i) * 2] * x;
                    blockImag[static_cast<std::size_t>(i)] =
                        x * twiddle2[static_cast<std::size_t>(i) * 2 + 1];
                }
                std::fill(convReal.begin(), convReal.end(), 0.0F);
                std::fill(convImag.begin(), convImag.end(), 0.0F);
                fftConvolve(job.sampleCount, blockReal.data(), blockImag.data(),
                            analysisWindow.data(), kernelLenA, convReal.data(),
                            convImag.data());
                std::memcpy(blockReal.data(), convReal.data() + halfA,
                            static_cast<std::size_t>(job.sampleCount) * sizeof(float));
                std::memcpy(blockImag.data(), convImag.data() + halfA,
                            static_cast<std::size_t>(job.sampleCount) * sizeof(float));
                decimateAndResample(valuesReal, valuesImag, 2);
                if (count > 0) {
                    const std::vector<float> values =
                        lerpTable(positions.data(), valuesReal.data(), count, job.queryX,
                                  job.queryCount);
                    for (int q = 0; q < job.queryCount; ++q) {
                        job.out3[q][band] = values[static_cast<std::size_t>(q)];
                    }
                }
            }

            const WindowBank bank1 = allocWindowBank(freq, bandwidth);
            const WindowBank bank2 = allocWindowBank(freq + freq, bandwidth);
            const int bankLength = bank1.length;
            if (bankLength > 0) {
                std::vector<float> window(static_cast<std::size_t>(bankLength), 0.0F);
                for (int q = 0; q < job.queryCount; ++q) {
                    const int center = job.sampleCenters[q];
                    const int start = center - bankLength / 2;
                    for (int i = 0; i < bankLength; ++i) {
                        const int at = start + i;
                        window[static_cast<std::size_t>(i)] =
                            (at >= 0 && at < job.sampleCount) ? job.signal[at] : 0.0F;
                    }

                    const auto clampLikeOriginal = [](double metric, double lower, double upper) {
                        const double low = (lower < metric || std::isnan(metric)) ? metric : lower;
                        return (upper < low || std::isnan(low)) ? upper : low;
                    };
                    double value = windowBankMetric(bank1, window.data(), bankLength);
                    value = clampLikeOriginal(value, 0.5 * static_cast<double>(freq),
                                              1.5 * static_cast<double>(freq));
                    if (job.outMetric1 != nullptr) {
                        job.outMetric1[q][band] = static_cast<float>(value);
                    }
                    if (job.outMetric2 != nullptr) {
                        double value2 = windowBankMetric(bank2, window.data(), bank2.length);
                        value2 = clampLikeOriginal(value2, 1.5 * static_cast<double>(freq),
                                                   2.5 * static_cast<double>(freq));
                        job.outMetric2[q][band] = static_cast<float>(value2);
                    }
                }
            }
        }
    }

    BandSpectrumFrameOutputs bandSpectrumDispatch(const float *signal, int sampleCount,
                                                  const std::vector<int> &sampleCenters,
                                                  const std::vector<float> &frequencies,
                                                  const std::vector<float> &bandwidths,
                                                  const char *windowA, const char *windowB) {
        BandSpectrumFrameOutputs out;
        const int queryCount = static_cast<int>(sampleCenters.size());
        const int bandCount = static_cast<int>(frequencies.size());
        if (signal == nullptr || sampleCount <= 0 || queryCount <= 0 || bandCount <= 0)
            return out;

        std::vector<float> queryX(static_cast<std::size_t>(queryCount));
        for (int q = 0; q < queryCount; ++q)
            queryX[static_cast<std::size_t>(q)] = static_cast<float>(sampleCenters[static_cast<std::size_t>(q)]);

        const auto allocate = [&](std::vector<std::vector<float>> &rows) {
            rows.assign(static_cast<std::size_t>(queryCount),
                        std::vector<float>(static_cast<std::size_t>(bandCount), 0.0F));
        };
        allocate(out.out1);
        allocate(out.metric1);
        allocate(out.out3);
        allocate(out.metric2);

        std::vector<float *> p1(static_cast<std::size_t>(queryCount));
        std::vector<float *> p2(static_cast<std::size_t>(queryCount));
        std::vector<float *> p3(static_cast<std::size_t>(queryCount));
        std::vector<float *> p4(static_cast<std::size_t>(queryCount));
        for (int q = 0; q < queryCount; ++q) {
            p1[static_cast<std::size_t>(q)] = out.out1[static_cast<std::size_t>(q)].data();
            p2[static_cast<std::size_t>(q)] = out.metric1[static_cast<std::size_t>(q)].data();
            p3[static_cast<std::size_t>(q)] = out.out3[static_cast<std::size_t>(q)].data();
            p4[static_cast<std::size_t>(q)] = out.metric2[static_cast<std::size_t>(q)].data();
        }

        BandSpectrumJob job;
        job.signal = signal;
        job.sampleCount = sampleCount;
        job.sampleCenters = sampleCenters.data();
        job.queryCount = queryCount;
        job.frequencies = frequencies.data();
        job.bandwidths = bandwidths.data();
        job.bandCount = bandCount;
        job.out1 = p1.data();
        job.outMetric1 = p2.data();
        job.out3 = p3.data();
        job.outMetric2 = p4.data();

        const WindowCoefficients coeffA = windowTypeFromName(windowA);
        const WindowCoefficients coeffB = windowTypeFromName(windowB);
        job.nuttall98 = coeffA.values;
        job.hanning = coeffB.values;
        job.queryX = queryX.data();
        bandSpectrumWorker(job);
        return out;
    }

}
