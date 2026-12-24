#include <more/Dsp/BiquadCurve.h>

#include <cmath>
#include <cstddef>

namespace more::dsp {
    namespace {

        constexpr double kNumerator = 8.0;
        constexpr double kDivisor = 100.0;
        constexpr double kThird = 3.0;
        constexpr double kScale = 340.0;
        constexpr double kPi = 3.14159265358979323846;

        constexpr double kC = 1.441012383;
        constexpr double kDen = 2.076516687;

    }

    std::vector<float> biquadMagnitudeCurve(const float *freqAxis, int count, float rateScale,
                                            float *phaseOut) {
        if (count <= 0)
            return {};
        std::vector<float> out(static_cast<std::size_t>(count), 0.0f);
        if (freqAxis == nullptr)
            return out;

        const double rate =
            ((kNumerator * static_cast<double>(rateScale)) / kDivisor) / kThird / kPi / kScale;
        const double coefficient = kC;

        for (int i = 0; i < count; ++i) {
            const double f = static_cast<double>(freqAxis[i]);
            const double x = (f + f) * kPi * rate;

            const double denominator = x * x + kDen;
            const double re = (coefficient * x * coefficient) / denominator;
            const double im = (0.0 - x * coefficient * x) / denominator;
            out[static_cast<std::size_t>(i)] = static_cast<float>(std::sqrt(re * re + im * im));
            if (phaseOut != nullptr) {

                const double negIm = 0.0 - im;
                phaseOut[i] = static_cast<float>(std::atan2(re, negIm));
            }
        }
        return out;
    }

}
