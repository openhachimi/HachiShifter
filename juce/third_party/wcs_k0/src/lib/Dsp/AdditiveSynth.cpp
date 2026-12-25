#include <more/Dsp/AdditiveSynth.h>

#include <cmath>

#include <more/Dsp/FastSine.h>

namespace more::dsp {
    namespace {

        inline double Seed(int sampleOffset, double w, double phase) {
            return std::cos(static_cast<double>(sampleOffset) * w + phase);
        }

    }

    std::vector<float> additiveSynth(const float *frequency, const float *amplitude,
                                     const float *phase, std::size_t count, int sampleRate,
                                     std::size_t outLen) {
        return additiveSynth(frequency, amplitude, nullptr, phase, count, sampleRate, outLen);
    }

    std::vector<float> additiveSynth(const float *frequency, const float *amplitude,
                                     const float *amplitudeEnd, const float *phase,
                                     std::size_t count, int sampleRate, std::size_t outLen) {
        std::vector<float> out(outLen, 0.0f);
        if (outLen < 2 || sampleRate <= 0)
            return out;

        const auto half = static_cast<long>(outLen / 2);
        const double span = outLen > 1 ? static_cast<double>(outLen - 1) : 1.0;

        for (std::size_t j = 0; j < count; ++j) {
            const double w =
                kTwoPi / static_cast<double>(sampleRate) * static_cast<double>(frequency[j]);

            const double c2 = 2.0 * std::cos(w);
            const double p = static_cast<double>(phase[j]);
            const double a0 = static_cast<double>(amplitude[j]);
            const double a1 = amplitudeEnd != nullptr ? static_cast<double>(amplitudeEnd[j]) : a0;
            const double da = a1 - a0;
            const bool ramp = da != 0.0;

            double s0 = Seed(static_cast<int>(-half), w, p);
            double s1 = Seed(static_cast<int>(-half + 1), w, p);

            out[0] += static_cast<float>(s0 * a0);
            out[1] += static_cast<float>(s1 * (ramp ? a0 + da / span : a0));

            for (std::size_t k = 2; k < outLen; ++k) {
                const double s = c2 * s1 - s0;
                out[k] +=
                    static_cast<float>(s * (ramp ? a0 + da * static_cast<double>(k) / span : a0));
                s0 = s1;
                s1 = s;
            }
        }
        return out;
    }

    std::vector<float> additiveSynth(const Partial *partials, std::size_t count, int sampleRate,
                                     std::size_t outLen) {
        std::vector<float> frequency(count);
        std::vector<float> amplitude(count);
        std::vector<float> phase(count);
        for (std::size_t i = 0; i < count; ++i) {
            frequency[i] = partials[i].frequency;
            amplitude[i] = partials[i].amplitude;
            phase[i] = partials[i].phase;
        }
        return additiveSynth(frequency.data(), amplitude.data(), phase.data(), count, sampleRate,
                             outLen);
    }

}
