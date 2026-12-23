#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <more/Dsp/BandSpectrumWorker.h>
#include <more/Dsp/FastExp.h>
#include <more/Dsp/FirFilter.h>
#include <more/Dsp/Kalman.h>
#include <more/Dsp/MovingAverage.h>
#include <more/Dsp/TableLerp.h>

#include <more/Pitch/F0Refine.h>

namespace more::pitch {
    namespace {

        constexpr float kHalf = 0.5F;
        constexpr float kOne = 1.0F;
        constexpr float kLog2E = 1.4426950216293335F;

        void fillGaps(std::vector<float> &values, int frameCount) {
            std::vector<float> picked(static_cast<std::size_t>(frameCount) + 2, 0.0F);
            std::vector<float> pickedIndex(static_cast<std::size_t>(frameCount) + 2, 0.0F);
            int k = 0;
            for (int i = 0; i < frameCount; ++i) {
                if (values[static_cast<std::size_t>(i)] != 0.0F) {
                    ++k;
                    picked[static_cast<std::size_t>(k)] = values[static_cast<std::size_t>(i)];
                    pickedIndex[static_cast<std::size_t>(k)] = static_cast<float>(i);
                }
            }
            if (k == 0) {
                return;
            }

            picked[0] = picked[1];
            pickedIndex[0] = 0.0F;
            picked[static_cast<std::size_t>(k) + 1] = picked[static_cast<std::size_t>(k)];
            pickedIndex[static_cast<std::size_t>(k) + 1] = static_cast<float>(frameCount);

            std::vector<float> query(static_cast<std::size_t>(frameCount));
            for (int i = 0; i < frameCount; ++i) {
                query[static_cast<std::size_t>(i)] = static_cast<float>(i);
            }
            const std::vector<float> filled =
                dsp::lerpTable(pickedIndex.data(), picked.data(), k + 2, query.data(), frameCount);
            values.assign(filled.begin(), filled.end());
        }

        float bandWeight(float out1, float metric1, float edge, float edge2, int band) {
            constexpr double kMagnitudeFloor = 1e-10;
            constexpr float kDecibelScale = 20.0F;
            constexpr float kDecibelFloor = -70.0F;
            constexpr double kHighSlope = 0.1286;
            constexpr double kHighOffset = 6.6856;
            constexpr double kLowSlope = 0.058142;
            constexpr double kLowOffset = 0.20593;
            constexpr double kSecondAdd = 0.38207;
            constexpr double kSecondBase = -1.755;

            constexpr double kLargeValue = 0.1;
            constexpr double kDistanceScale = 0.3;
            constexpr float kLargeScale = 100.0F;

            const double magnitude = std::max(static_cast<double>(out1), kMagnitudeFloor);
            const double decibels = static_cast<double>(kDecibelScale) * std::log10(magnitude);

            double value = 0.0;
            if (decibels > static_cast<double>(kDecibelFloor)) {

                const double p1 = (kHighSlope * decibels + kHighOffset) * static_cast<double>(kLog2E);
                const float q = dsp::fastPow2(static_cast<float>(p1));
                const double p2 =
                    (kSecondBase - 1.0 / (static_cast<double>(q) + kSecondAdd)) *
                    static_cast<double>(kLog2E);
                value = static_cast<double>(dsp::fastPow2(static_cast<float>(p2)));
            } else {

                const double p1 = (kLowSlope * decibels + kLowOffset) * static_cast<double>(kLog2E);
                value = static_cast<double>(dsp::fastPow2(static_cast<float>(p1)));
            }

            if (value > static_cast<double>(kLargeValue) ||
                std::fabs(metric1 - edge) > kDistanceScale * edge2) {
                const float scaled = kLargeScale * static_cast<float>(value);
                return scaled * scaled;
            }
            const float scaled = static_cast<float>(value) / static_cast<float>(band + 1);
            return scaled * scaled;
        }

    }

    std::vector<float> refineF0Track(const PitchRange &range, const float *samples, int sampleCount,
                                     float sampleRate, const float *f0Track, int frameCount) {
        std::vector<float> result;
        if (frameCount <= 0 || f0Track == nullptr) {
            return result;
        }

        std::vector<float> forcedTrack;

        bool allSilent = true;
        for (int i = 0; i < frameCount; ++i) {
            if (f0Track[i] > 0.0F) {
                allSilent = false;
                break;
            }
        }
        result.assign(static_cast<std::size_t>(frameCount), 0.0F);
        if (allSilent) {
            return result;
        }

        std::vector<int> framePositions(static_cast<std::size_t>(frameCount), 0);
        std::vector<float> f0(static_cast<std::size_t>(frameCount), 0.0F);
        float position = 0.0F;
        for (int i = 0; i < frameCount; ++i) {

            framePositions[static_cast<std::size_t>(i)] = static_cast<int>(std::round(position));

            f0[static_cast<std::size_t>(i)] = f0Track[i] / sampleRate;
            if (i + 1 == frameCount) {
                break;
            }

            const double raw = static_cast<double>(i + 1) * static_cast<double>(range.mixTime) *
                               static_cast<double>(sampleRate);
            position = std::floor(std::fabs(raw) + kHalf);
            if (raw < 0.0F) {
                position = -position;
            }
        }

        fillGaps(f0, frameCount);

        f0 = dsp::movingAverage(f0, 5.0F);

        for (int pass = 0; pass < range.refinementPasses; ++pass) {
            fillGaps(f0, frameCount);

            std::vector<float> doubled = f0;
            for (float &value : doubled) {
                value += value;
            }

            std::vector<float> periodPositions;
            periodPositions.reserve(static_cast<std::size_t>(framePositions.back()) + 1);
            const long double lastPosition = static_cast<long double>(framePositions.back());

            long double frequency = static_cast<long double>(doubled[0]);
            long double accumulated = 0.0L;

            int segment = 0;
            while (lastPosition > 0.0L) {

                const long double probePosition = 0.5L / frequency + accumulated;
                if (frameCount <= segment) {
                    break;
                }
                if (probePosition <=
                    static_cast<long double>(framePositions[static_cast<std::size_t>(segment)])) {
                    break;
                }
                while (segment < frameCount - 1 &&
                       static_cast<long double>(framePositions[static_cast<std::size_t>(segment + 1)]) <
                           probePosition) {
                    ++segment;
                }
                if (segment >= frameCount - 1) {
                    frequency =
                        static_cast<long double>(doubled[static_cast<std::size_t>(frameCount - 1)]);
                } else {
                    const long double x0 =
                        static_cast<long double>(framePositions[static_cast<std::size_t>(segment)]);
                    const long double x1 =
                        static_cast<long double>(framePositions[static_cast<std::size_t>(segment + 1)]);
                    const long double frac = x1 > x0 ? (probePosition - x0) / (x1 - x0) : 0.0L;

                    const long double termHigh =
                        frac * static_cast<long double>(doubled[static_cast<std::size_t>(segment + 1)]);
                    const long double termLow =
                        (1.0L - frac) * static_cast<long double>(doubled[static_cast<std::size_t>(segment)]);
                    frequency = termHigh + termLow;
                }
                accumulated = 1.0L / frequency + accumulated;
                periodPositions.push_back(static_cast<float>(accumulated));

                if (!(accumulated < lastPosition)) {
                    break;
                }
                if (periodPositions.size() > static_cast<std::size_t>(lastPosition) + 2) {
                    break;
                }
            }

            if (periodPositions.size() < 2) {
                break;
            }

            const int periodCount = static_cast<int>(periodPositions.size());
            std::vector<float> gridAxis(static_cast<std::size_t>(periodCount), 0.0F);
            for (int i = 0; i < periodCount; ++i) {
                gridAxis[static_cast<std::size_t>(i)] = static_cast<float>(i) * 128.0F;
            }
            const int gridCount = static_cast<int>(gridAxis.back());
            if (gridCount <= 0) {
                break;
            }
            std::vector<float> gridQuery(static_cast<std::size_t>(gridCount), 0.0F);
            for (int i = 0; i < gridCount; ++i) {
                gridQuery[static_cast<std::size_t>(i)] = static_cast<float>(i);
            }

            std::vector<float> samplePositions = dsp::lerpTable(
                gridAxis.data(), periodPositions.data(), periodCount, gridQuery.data(), gridCount);

            std::vector<float> frameQueries(static_cast<std::size_t>(frameCount), 0.0F);
            for (int i = 0; i < frameCount; ++i) {
                frameQueries[static_cast<std::size_t>(i)] = static_cast<float>(framePositions[static_cast<std::size_t>(i)]);
            }
            const std::vector<float> gridAtFrame = dsp::lerpTable(
                periodPositions.data(), gridAxis.data(), periodCount, frameQueries.data(), frameCount);

            std::vector<float> sampleAxis(static_cast<std::size_t>(std::max(sampleCount, 0)), 0.0F);
            for (int i = 0; i < sampleCount; ++i) {
                sampleAxis[static_cast<std::size_t>(i)] = static_cast<float>(i);
            }
            const std::vector<float> resampled = dsp::lerpTable(
                sampleAxis.data(), samples, sampleCount, samplePositions.data(), gridCount);

            const int decimation = static_cast<int>(std::round(
                std::round(64.0 / static_cast<double>(std::max(range.filterLengthDivisor, 1)))));
            if (decimation <= 0) {
                break;
            }
            const std::vector<float> taps = dsp::designFirFilter(
                32, (kOne / static_cast<float>(decimation)) * kHalf, 0.0F, "lowpass", "hamming");
            const std::vector<float> filtered = dsp::firFilter(resampled.data(), gridCount, taps.data(), 32);
            const int decimatedCount = gridCount / decimation;
            std::vector<float> decimated(static_cast<std::size_t>(decimatedCount), 0.0F);
            for (int i = 0; i < decimatedCount; ++i) {
                const std::size_t at = 16 + static_cast<std::size_t>(i) * static_cast<std::size_t>(decimation);
                if (at < filtered.size()) {
                    decimated[static_cast<std::size_t>(i)] = filtered[at];
                }
            }

            const float bandBase = static_cast<float>(decimation) * 0.00390625F;
            std::vector<int> frameCenters(static_cast<std::size_t>(frameCount), 0);
            for (int i = 0; i < frameCount; ++i) {
                const float scaled = gridAtFrame[static_cast<std::size_t>(i)] / static_cast<float>(decimation);
                frameCenters[static_cast<std::size_t>(i)] = static_cast<int>(std::round(scaled));
            }
            if (decimatedCount <= 0) {
                break;
            }

            const int bandCount = std::max(range.filterLengthDivisor, 1);
            std::vector<float> edges(static_cast<std::size_t>(bandCount), bandBase);
            for (int b = 0; b < bandCount; ++b) {
                const float step = (static_cast<float>(bandCount) * bandBase - bandBase) /
                                   static_cast<float>(bandCount - 1);
                edges[static_cast<std::size_t>(b)] = static_cast<float>(b) * step + bandBase;
            }
            const std::vector<float> edge2(static_cast<std::size_t>(bandCount), bandBase);

            dsp::BandSpectrumFrameOutputs bands = dsp::bandSpectrumDispatch(
                decimated.data(), decimatedCount, frameCenters, edges, edge2, "nuttall83",
                "nuttall83");
            if (bands.out1.size() < static_cast<std::size_t>(frameCount)) {
                break;
            }

            std::vector<std::vector<float>> weights(
                static_cast<std::size_t>(frameCount),
                std::vector<float>(static_cast<std::size_t>(bandCount), 0.0F));
            std::vector<std::vector<float>> out1 = bands.out1;
            for (int f = 0; f < frameCount; ++f) {
                float sum = 0.0F;
                for (int b = 0; b < bandCount; ++b) {
                    const std::size_t fb = static_cast<std::size_t>(b);
                    weights[static_cast<std::size_t>(f)][fb] = bandWeight(
                        out1[static_cast<std::size_t>(f)][fb],
                        bands.metric1[static_cast<std::size_t>(f)][fb], edges[fb], edge2[fb], b);
                    const float inverse = kHalf / weights[static_cast<std::size_t>(f)][fb];
                    out1[static_cast<std::size_t>(f)][fb] = inverse;
                    sum += inverse;
                }
                if (sum != 0.0F) {
                    const float normalise = kOne / sum;
                    for (int b = 0; b < bandCount; ++b) {
                        out1[static_cast<std::size_t>(f)][static_cast<std::size_t>(b)] *= normalise;
                    }
                }
            }

            for (int f = 0; f < frameCount; ++f) {
                for (int b = 0; b < bandCount; ++b) {
                    bands.metric1[static_cast<std::size_t>(f)][static_cast<std::size_t>(b)] /=
                        (static_cast<float>(b) + kOne) * bandBase;
                }
            }

            std::vector<float> mean(static_cast<std::size_t>(frameCount), 0.0F);
            std::vector<float> variance(static_cast<std::size_t>(frameCount), 0.0F);
            for (int f = 0; f < frameCount; ++f) {
                float m = 0.0F;
                float v = 0.0F;
                for (int b = 0; b < bandCount; ++b) {
                    const std::size_t fb = static_cast<std::size_t>(b);
                    const float weight = out1[static_cast<std::size_t>(f)][fb];
                    m += weight * bands.metric1[static_cast<std::size_t>(f)][fb];
                    v += weight * weight * weights[static_cast<std::size_t>(f)][fb];
                }
                mean[static_cast<std::size_t>(f)] = m;
                variance[static_cast<std::size_t>(f)] = v;
            }

            const float radius = static_cast<float>(range.smoothingRadius);
            const std::vector<float> smoothedMean = dsp::movingAverage(mean, radius);
            std::vector<float> residual(static_cast<std::size_t>(frameCount), 0.0F);
            for (int i = 0; i < frameCount; ++i) {
                const float diff = mean[static_cast<std::size_t>(i)] - smoothedMean[static_cast<std::size_t>(i)];
                residual[static_cast<std::size_t>(i)] = diff * diff;
            }
            const std::vector<float> smoothedResidual = dsp::movingAverage(residual, radius);

            const float logScale = searchBestLogScale(mean.data(), smoothedResidual.data(),
                                                      variance.data(), frameCount, -3.0F, 0.0F, 5);
            const float scale = static_cast<float>(std::pow(10.0, static_cast<double>(logScale)));

            std::vector<float> processVariance(static_cast<std::size_t>(frameCount), 0.0F);
            for (int i = 0; i < frameCount; ++i) {
                processVariance[static_cast<std::size_t>(i)] =
                    smoothedResidual[static_cast<std::size_t>(i)] * scale;
            }

            std::vector<float> posterior;
            const std::vector<float> filteredMean =
                dsp::kalmanFilterForward(mean.data(), processVariance.data(), variance.data(), frameCount,
                                    mean[0], &posterior, nullptr);
            const std::vector<float> smoothedTrack = dsp::kalmanSmoothBackward(
                filteredMean.data(), posterior.data(), processVariance.data(), frameCount);
            for (int i = 0; i < frameCount; ++i) {
                f0[static_cast<std::size_t>(i)] = smoothedTrack[static_cast<std::size_t>(i)] *
                                                  f0[static_cast<std::size_t>(i)];
            }
        }

        for (int i = 0; i < frameCount; ++i) {
            result[static_cast<std::size_t>(i)] =
                f0Track[i] != 0.0F ? f0[static_cast<std::size_t>(i)] * sampleRate : 0.0F;
        }
        return result;
    }

}
