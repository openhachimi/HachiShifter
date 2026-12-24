#include <more/Dsp/FrameDecode.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstddef>

#include <more/Dsp/BiquadCurve.h>
#include <more/Dsp/MinPhaseReconstruct.h>
#include <more/Dsp/PerceptualWeight.h>

namespace more::dsp {
    namespace {

        constexpr float kRateScale = 1.5F;
        constexpr float kAmpFloor = -100.0F;
        constexpr double kLog2e = 1.4426950408889634;

        double expFromLogAmplitude(double a) {
            return std::exp(a);
        }

    }

    std::vector<float> frameDecode(const float frame[4], const float *arr2, const float *phrases,
                                   float *phaseOut) {
        const float f0 = frame[0];
        const int nhar = static_cast<int>(frame[1]);
        const float p8 = frame[3];

        std::vector<float> harmAmps(static_cast<std::size_t>(nhar > 0 ? nhar : 0), 0.0F);
        if (nhar <= 0 || !(f0 > 0.0F) || arr2 == nullptr)
            return harmAmps;

        const int count = nhar;

        const dsp::ResonatorParams params = dsp::designResonator(p8, 1.0F / f0, 1.0F);

        std::vector<float> freqAxis(static_cast<std::size_t>(count));
        for (int k = 0; k < count; ++k) {
            freqAxis[static_cast<std::size_t>(k)] = (static_cast<float>(k) + 1.0F) * f0;
        }

        std::vector<float> weights =
            dsp::weightingBlock(params.invF0, params.upper, params.bandwidth, params.lower,
                                       params.scale, freqAxis.data(), count, nullptr);

        std::vector<float> magPhase(static_cast<std::size_t>(count), 0.0F);
        const std::vector<float> mags =
            biquadMagnitudeCurve(freqAxis.data(), count, kRateScale, magPhase.data());

        if (count > 0 && weights[0] != 0.0F) {
            const float w0 = weights[0];
            for (int k = 0; k < count; ++k) {
                weights[static_cast<std::size_t>(k)] /= (static_cast<float>(k) + 1.0F) * w0;
            }
        }
        if (count > 0)
            weights[0] = 1.0F;

        const int stride = static_cast<int>(frame[2]);
        for (int k = 0; k < count; ++k) {
            const std::size_t index =
                stride > 0 ? static_cast<std::size_t>((k + 1) * stride - 1)
                           : static_cast<std::size_t>(k);
            double a = static_cast<double>(arr2[index]);
            if (a < static_cast<double>(kAmpFloor))
                a = static_cast<double>(kAmpFloor);
            harmAmps[static_cast<std::size_t>(k)] = static_cast<float>(expFromLogAmplitude(a));
        }

        const std::vector<float> minPhase = minPhaseReconstruct(harmAmps.data(), count);

        for (int k = 0; k < count; ++k) {
            const std::size_t i = static_cast<std::size_t>(k);
            harmAmps[i] *= weights[i] * mags[i];
            if (phaseOut != nullptr) {
                phaseOut[k] = minPhase[i] + magPhase[i] + (phrases != nullptr ? phrases[k] : 0.0F);
            }
        }
        return harmAmps;
    }

}
