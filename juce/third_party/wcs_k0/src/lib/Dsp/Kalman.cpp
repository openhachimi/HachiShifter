#include <more/Dsp/Kalman.h>

#include <cstdint>
#include <cstring>

#include <more/Dsp/FastLog.h>

namespace more::dsp {
    namespace {

        constexpr double kTwoPi = 6.283185307179586476925286766559;
    }

    std::vector<float> kalmanFilterForward(const float *means, const float *variances,
                                           const float *noiseVars, int count, float initState,
                                           std::vector<float> *outVars, float *outLogLik) {
        std::vector<float> filtered(static_cast<std::size_t>(count > 0 ? count : 0), 0.0F);
        std::vector<float> posterior(filtered.size(), 0.0F);

        double logLik = 0.0;
        if (count > 0 && means != nullptr && variances != nullptr && noiseVars != nullptr) {
            double predicted = static_cast<double>(variances[0]);
            double state = static_cast<double>(initState);
            for (int i = 0; i < count; ++i) {
                const double diff = static_cast<double>(means[i]) - state;
                const double denom = static_cast<double>(noiseVars[i]) + predicted;
                const double gain = predicted / denom;
                filtered[static_cast<std::size_t>(i)] = static_cast<float>(diff * gain + state);

                posterior[static_cast<std::size_t>(i)] =
                    static_cast<float>((1.0 - gain) * predicted);

                const float scaled = static_cast<float>(denom * kTwoPi);
                logLik = (logLik - (diff * diff * 0.5) / denom) + fastLn32Extended(scaled) * -0.5;
                if (i + 1 == count) {
                    break;
                }
                predicted = static_cast<double>(posterior[static_cast<std::size_t>(i)]) +
                            static_cast<double>(variances[static_cast<std::size_t>(i) + 1]);
                state = static_cast<double>(filtered[static_cast<std::size_t>(i)]);
            }
        }
        if (outVars != nullptr) {
            *outVars = std::move(posterior);
        }
        if (outLogLik != nullptr) {
            *outLogLik = static_cast<float>(logLik);
        }
        return filtered;
    }

    std::vector<float> kalmanSmoothBackward(const float *means, const float *variances,
                                            const float *noiseVars, int count) {
        std::vector<float> smoothed(static_cast<std::size_t>(count > 0 ? count : 0), 0.0F);
        if (count <= 0 || means == nullptr || variances == nullptr || noiseVars == nullptr) {
            return smoothed;
        }

        double state = static_cast<double>(means[count - 1]);
        for (int i = count - 1; i > 0; --i) {
            smoothed[static_cast<std::size_t>(i)] = static_cast<float>(state);
            const double variance = static_cast<double>(variances[i - 1]);
            const double previousMean = static_cast<double>(means[i - 1]);

            state = previousMean +
                    (variance / (static_cast<double>(noiseVars[i]) + variance)) *
                        (state - previousMean);
        }
        smoothed[0] = static_cast<float>(state);
        return smoothed;
    }

}
