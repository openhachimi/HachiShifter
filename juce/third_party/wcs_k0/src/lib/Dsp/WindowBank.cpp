#include <more/Dsp/WindowBank.h>

#include <cmath>
#include <cstddef>

namespace more::dsp {

    namespace {
        constexpr double kTwoPi = 6.283185307179586476925286766559;
        constexpr double kInvTwoPi = 0.15915494309189533576888376337251;
        constexpr double kA0 = 0.33894601464271545;
        constexpr double kA1 = 0.48197299242019653;
        constexpr double kA2 = 0.16105400025844574;
        constexpr double kA3 = 0.01802700012922287;
    }

    WindowBank allocWindowBank(float center, float bandwidth) {
        WindowBank bank;
        bank.center = center;
        if (!(bandwidth > 0.0F)) {
            return bank;
        }

        bank.length = static_cast<int>(4.0 / static_cast<double>(bandwidth));
        if (bank.length <= 0) {
            return bank;
        }

        const int count = bank.length;
        const std::size_t size = static_cast<std::size_t>(count);
        bank.real.assign(size, 0.0F);
        bank.imag.assign(size, 0.0F);
        bank.dReal.assign(size, 0.0F);
        bank.dImag.assign(size, 0.0F);

        const double step = kTwoPi / static_cast<double>(count);
        const int half = count / 2;
        for (int n = -half; n < count - half; ++n) {
            const double theta = step * static_cast<double>(n);
            const double env = kA0 + kA1 * std::cos(theta) + kA2 * std::cos(2.0 * theta) +
                               kA3 * std::cos(3.0 * theta);

            const double denv = -step * (kA1 * std::sin(theta) + 2.0 * kA2 * std::sin(2.0 * theta) +
                                         3.0 * kA3 * std::sin(3.0 * theta));

            const double omega = kTwoPi * static_cast<double>(center);
            const double phase = omega * static_cast<double>(n);
            const double c = std::cos(phase);
            const double s = std::sin(phase);
            const std::size_t at = static_cast<std::size_t>(n + half);
            bank.real[at] = static_cast<float>(c * env);
            bank.imag[at] = static_cast<float>(s * env);
            bank.dReal[at] = static_cast<float>(c * denv - s * env * omega);
            bank.dImag[at] = static_cast<float>(s * denv + c * env * omega);
        }
        return bank;
    }

    double windowBankMetric(const WindowBank &bank, const float *signal, int offset) {
        const int count = bank.length;
        if (count > offset) {
            return 0.0;
        }
        if (count < 1) {
            return std::nan("");
        }
        double sumReal = 0.0;
        double sumImag = 0.0;
        double sumDReal = 0.0;
        double sumDImag = 0.0;
        const int start = offset / 2 - count / 2;
        for (int i = 0; i < count; ++i) {
            const double x = static_cast<double>(signal[start + i]);
            sumReal += static_cast<double>(bank.real[static_cast<std::size_t>(i)]) * x;
            sumImag += static_cast<double>(bank.imag[static_cast<std::size_t>(i)]) * x;
            sumDReal += static_cast<double>(bank.dReal[static_cast<std::size_t>(i)]) * x;
            sumDImag += static_cast<double>(bank.dImag[static_cast<std::size_t>(i)]) * x;
        }
        return kInvTwoPi * ((sumDImag * sumReal - sumDReal * sumImag) /
                            (sumImag * sumImag + sumReal * sumReal));
    }

}
