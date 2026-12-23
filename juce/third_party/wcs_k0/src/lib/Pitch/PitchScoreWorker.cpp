#include <more/Pitch/PitchScoreWorker.h>

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <more/Dsp/VoicingModel.h>

namespace more::pitch {

    namespace {

        constexpr float kLog2E = 1.44269502F;
        constexpr float kHalfLog2E = 0.721347511F;
        constexpr float kWeightExponentFloor = -10.0F;
        constexpr float kVarianceFloor = 4.0F;
        constexpr float kGaussianSkip = 50.0F;
        constexpr double kTwoPi = 6.283185307179586476925286766559;

        constexpr double kLnTwoPi = 1.8378770664093453;
        constexpr double kFiveLnTwoPi = 9.189385332046726;

        constexpr double kComponentWeightFloorDouble = 1.0e-5;

    }

    float exponentialFromLog2(double log2Value) {

            const double clamped = std::max(log2Value, -126.0);
            const double scaled = (clamped + 126.94269561767578) * 8388608.0;
            const std::int64_t rounded = static_cast<std::int64_t>(scaled);
            const std::uint32_t bits = static_cast<std::uint32_t>(rounded);
            float result = 0.0F;
            std::memcpy(&result, &bits, sizeof(result));
            return result;
    }

    float fastExpFromLog2Extended(double log2Value) {
            const double clamped = std::max(log2Value, -126.0);
            const double fraction = clamped - std::floor(clamped);

            const double polynomial =
                ((27.728023529052734 / (4.842525482177734 - fraction) -
                  fraction * 1.4901291131973267) +
                 121.27405548095703 + clamped) *
                8388608.0;
            const std::int64_t rounded = static_cast<std::int64_t>(polynomial);
            const std::uint32_t bits = static_cast<std::uint32_t>(rounded);
            float result = 0.0F;
            std::memcpy(&result, &bits, sizeof(result));
            return result;
    }

    float fastLnScore(float x) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &x, sizeof(bits));
            const std::uint32_t mantissaBits = (bits & 0x7fffffu) | 0x3f000000u;
            float mantissa = 0.0F;
            std::memcpy(&mantissa, &mantissaBits, sizeof(mantissa));

            constexpr double kTwoPowNeg23 = 1.1920928955078125e-07;
            constexpr double kLinear = 1.4980303049087524;
            constexpr double kDivisorAdd = 0.35208871960639954;
            constexpr double kDivisor = 1.7258800268173218;
            constexpr double kBias = 124.22551727294922;
            constexpr double kLn2 = 0.69314718246459961;

            const double scaledBits = static_cast<double>(bits) * kTwoPowNeg23;
            const double value = ((scaledBits - kLinear * static_cast<double>(mantissa)) -
                                  kDivisor / (static_cast<double>(mantissa) + kDivisorAdd)) -
                                 kBias;
            return static_cast<float>(value * kLn2);
    }

    double fastLnScoreExtended(double value) {
            const float asFloat = static_cast<float>(value);
            std::uint32_t bits = 0;
            std::memcpy(&bits, &asFloat, sizeof(bits));
            const std::uint32_t mantissaBits = (bits & 0x7fffffu) | 0x3f000000u;
            float mantissa = 0.0F;
            std::memcpy(&mantissa, &mantissaBits, sizeof(mantissa));

            const double scaledBits = static_cast<double>(bits) * 1.1920928955078125e-07;
            const double approximation =
                ((scaledBits - 1.4980303049087524 * static_cast<double>(mantissa)) -
                 1.7258800268173218 / (static_cast<double>(mantissa) + 0.35208871960639954)) -
                124.22551727294922;
            return approximation * 0.69314718246459961;
    }

    namespace {

        void luSolve(const float *a, const float *b, int n, float *x);

    }

    void pitchScoreWorker(const PitchScoreJob &job) {
        if (job.frequencyAxis == nullptr || job.bands == nullptr || job.prior == nullptr ||
            job.scoreRows == nullptr || job.channelCount <= 0 || job.frameCount <= 0 ||
            job.bandCount <= 0) {
            return;
        }

        std::vector<float> chan(static_cast<std::size_t>(job.channelCount));
        std::array<float, kPitchScoreComponents> scores{};
        std::array<float, kPitchScoreComponents> weights{};

        const float inverseBandCount =
            static_cast<float>(1.0 / static_cast<double>(job.bandCount));

        for (int frame = 0; frame < job.frameCount; ++frame) {
            float *row = job.scoreRows[frame];
            if (row == nullptr) {
                continue;
            }
            std::fill(row, row + job.channelCount, 0.0F);

            for (int band = 0; band < job.bandCount; ++band) {
                const int neighbour = (band < 7) ? (band + 7) : (band - 7);
                const float *out1 = job.out1[frame];
                const float *metric1 = job.metric1[frame];
                const float *out3 = job.out3[frame];
                const float *metric2 = job.metric2[frame];
                if (out1 == nullptr || metric1 == nullptr || out3 == nullptr ||
                    metric2 == nullptr) {
                    continue;
                }

                const float v[5] = {out1[band], out1[neighbour], out3[band],
                                    8000.0F * metric1[band], 8000.0F * metric2[band]};
                const PitchScoreBandModel &model = job.bands[band];

                std::array<double, kPitchScoreComponents> componentMu{};
                std::array<float, kPitchScoreComponents> componentVariance{};

                std::array<double, kPitchScoreComponents> extendedScores{};

                float maximum = -1.0e10F;
                for (int g = 0; g < kPitchScoreComponents; ++g) {
                    const PitchScoreComponent &component = model.components[g];

                    double mu = static_cast<double>(component.mean[5]);
                    float d[5];
                    for (int i = 0; i < 5; ++i) {
                        const double difference = static_cast<double>(v[i]) -
                                                  static_cast<double>(component.mean[i]);
                        d[i] = static_cast<float>(difference);
                        mu += difference * static_cast<double>(component.factor[i]);
                    }
                    componentMu[static_cast<std::size_t>(g)] = mu;

                    const float variance = std::max(component.variance, kVarianceFloor);
                    componentVariance[static_cast<std::size_t>(g)] = variance;

                    float x[5];
                    luSolve(component.lu.data(), d, 5, x);

                    double q = 0.0;
                    for (int i = 0; i < 5; ++i) {
                        q += (static_cast<double>(v[i]) - static_cast<double>(component.mean[i])) *
                             static_cast<double>(x[i]);
                    }

                    const double lnScaleMinusNormalizer =
                        fastLnScoreExtended(static_cast<double>(model.scales[g])) - kFiveLnTwoPi;
                    const double score =
                        lnScaleMinusNormalizer +
                        (-0.5 * (q + static_cast<double>(component.logDeterminant)));
                    scores[g] = static_cast<float>(score);
                    extendedScores[static_cast<std::size_t>(g)] = score;
                    if (scores[g] > maximum) {
                        maximum = scores[g];
                    }
                }

                double weightSum = 0.0;
                for (int g = 0; g < kPitchScoreComponents; ++g) {
                    const double exponent =
                        std::max(static_cast<double>(scores[g]) - static_cast<double>(maximum),
                                 static_cast<double>(kWeightExponentFloor)) *
                        static_cast<double>(kLog2E);
                    weights[g] = fastExpFromLog2Extended(exponent);
                    weightSum += static_cast<double>(weights[g]);
                }
                const double inverseSum = 1.0 / weightSum;
                for (int g = 0; g < kPitchScoreComponents; ++g) {
                    weights[g] = static_cast<float>(static_cast<double>(weights[g]) * inverseSum);
                }

                std::fill(chan.begin(), chan.end(), 0.0F);

                for (int g = 0; g < kPitchScoreComponents; ++g) {
                    if (static_cast<double>(weights[g]) < kComponentWeightFloorDouble) {
                        continue;
                    }

                    const double mu = static_cast<double>(componentMu[static_cast<std::size_t>(g)]);
                    const double variance = static_cast<double>(componentVariance[static_cast<std::size_t>(g)]);

                    const double inverseVariance = 1.0 / variance;

                    const double normalisation =
                        static_cast<double>(weights[g]) / std::sqrt(kTwoPi * variance);
                    for (int channel = 0; channel < job.channelCount; ++channel) {
                        const double delta =
                            static_cast<double>(job.frequencyAxis[channel]) - mu;
                        const double exponent = delta * delta * inverseVariance;
                        if (exponent > static_cast<double>(kGaussianSkip)) {
                            continue;
                        }

                        const double term =
                            static_cast<double>(exponentialFromLog2(
                                -exponent * static_cast<double>(kHalfLog2E))) *
                            normalisation;
                        chan[static_cast<std::size_t>(channel)] = static_cast<float>(
                            static_cast<double>(chan[static_cast<std::size_t>(channel)]) + term);
                    }
                }

                for (int channel = 0; channel < job.channelCount; ++channel) {
                    row[channel] += fastLnScore(chan[static_cast<std::size_t>(channel)]);
                }
            }

            double maximum = -1.0e10F;
            for (int channel = 0; channel < job.channelCount; ++channel) {
                const double scaled = static_cast<double>(row[channel]) *
                                          static_cast<double>(inverseBandCount) -
                                      static_cast<double>(job.prior[channel]);
                row[channel] = static_cast<float>(scaled);
                if (scaled > maximum) {
                    maximum = scaled;
                }
            }

            float sum = 0.0F;
            for (int channel = 0; channel < job.channelCount; ++channel) {

                const double difference = static_cast<double>(row[channel]) - maximum;
                row[channel] = static_cast<float>(difference);
                sum += fastExpFromLog2Extended(difference * static_cast<double>(kLog2E));
            }
            const float logSum = fastLnScore(sum);
            for (int channel = 0; channel < job.channelCount; ++channel) {
                row[channel] -= logSum;
            }
        }
    }

    namespace {

        void luFactorNoPivot(float *a, int n) {
            for (int col = 0; col < n; ++col) {
                for (int row = 0; row < n; ++row) {
                    float *cell = a + row * n + col;
                    if (row < col) {
                        double sum = 0.0;
                        for (int k = 0; k < row; ++k)
                            sum += static_cast<double>(a[row * n + k]) *
                                   static_cast<double>(a[k * n + col]);
                        *cell = static_cast<float>((static_cast<double>(*cell) - sum) /
                                                   static_cast<double>(a[row * n + row]));
                    } else if (col != 0) {
                        double sum = 0.0;
                        for (int k = 0; k < col; ++k)
                            sum += static_cast<double>(a[row * n + k]) *
                                   static_cast<double>(a[k * n + col]);
                        *cell = static_cast<float>(static_cast<double>(*cell) - sum);
                    }
                }
            }
        }

        void luSolve(const float *a, const float *b, int n, float *x) {
            for (int i = 0; i < n; ++i)
                x[i] = b[i];
            for (int i = 1; i < n; ++i) {
                for (int j = i; j < n; ++j)
                    x[j] = static_cast<float>(static_cast<double>(x[j]) -
                                              static_cast<double>(a[(i - 1) * n + j]) *
                                                  static_cast<double>(x[i - 1]));
            }
            for (int i = n - 1; i >= 0; --i) {

                const double quotient = static_cast<double>(x[i]) /
                                        static_cast<double>(a[i * n + i]);
                x[i] = static_cast<float>(quotient);
                for (int j = 0; j < i; ++j) {
                    const double multiplier =
                        (j == 0) ? quotient : static_cast<double>(x[i]);
                    x[j] = static_cast<float>(static_cast<double>(x[j]) -
                                              multiplier * static_cast<double>(a[i * n + j]));
                }
            }
        }

    }

    PitchScoreBandModel buildPitchScoreBandModel(const float *bandTable) {
        PitchScoreBandModel model;
        if (bandTable == nullptr)
            return model;

        for (int g = 0; g < kPitchScoreComponents; ++g)
            model.scales[static_cast<std::size_t>(g)] = bandTable[g];

        for (int g = 0; g < kPitchScoreComponents; ++g) {
            const float *mean = bandTable + 16 + 42 * g;
            const float *matrix = mean + 6;
            PitchScoreComponent &component = model.components[static_cast<std::size_t>(g)];
            for (int i = 0; i < 6; ++i)
                component.mean[static_cast<std::size_t>(i)] = mean[i];

            float sigma[25];
            for (int i = 0; i < 5; ++i) {
                for (int j = 0; j < 5; ++j)
                    sigma[i * 5 + j] = matrix[i * 6 + j];
            }
            float cov[5];
            for (int i = 0; i < 5; ++i)
                cov[i] = matrix[30 + i];
            const float m55 = matrix[35];

            luFactorNoPivot(sigma, 5);
            double determinant = 1.0;
            for (int i = 0; i < 5; ++i) {
                component.lu[static_cast<std::size_t>(i * 5 + i)] = sigma[i * 5 + i];
                determinant *= static_cast<double>(sigma[i * 5 + i]);
            }
            for (int i = 0; i < 5; ++i) {
                for (int j = 0; j < 5; ++j) {
                    if (i != j)
                        component.lu[static_cast<std::size_t>(i * 5 + j)] = sigma[i * 5 + j];
                }
            }
            component.logDeterminant = static_cast<float>(std::log(std::fabs(determinant)));

            float factor[5] = {0.0F, 0.0F, 0.0F, 0.0F, 0.0F};
            luSolve(component.lu.data(), cov, 5, factor);
            double dot = 0.0;
            for (int i = 0; i < 5; ++i) {
                component.factor[static_cast<std::size_t>(i)] = factor[i];
                dot += static_cast<double>(cov[i]) * factor[i];
            }
            component.variance = static_cast<float>(static_cast<double>(m55) - dot);
        }
        return model;
    }

    PitchScoreBandModel buildPitchScoreBandModel(const float *table, int bandCount, int bandIndex) {
        if (table == nullptr || bandCount < 1 || bandIndex < 0 || bandIndex >= bandCount)
            return {};
        return buildPitchScoreBandModel(table + 688 * bandIndex);
    }

}
