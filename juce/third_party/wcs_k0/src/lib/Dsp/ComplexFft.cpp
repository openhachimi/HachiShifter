#include <more/Dsp/ComplexFft.h>

#include <cmath>
#include <cstddef>
#include <vector>

#include <more/Dsp/OouraFft.h>

namespace more::dsp {

    void complexFftKernel(float *real, float *imag, int n, bool inverseDirection) {
        if (n <= 0) {
            return;
        }
        std::vector<float> interleaved(static_cast<std::size_t>(n) * 2);
        for (int i = 0; i < n; ++i) {
            interleaved[static_cast<std::size_t>(i) * 2] = real[i];
            interleaved[static_cast<std::size_t>(i) * 2 + 1] = imag[i];
        }
        ooura::cdft(n * 2, interleaved.data(), inverseDirection);
        for (int i = 0; i < n; ++i) {
            real[i] = interleaved[static_cast<std::size_t>(i) * 2];
            imag[i] = interleaved[static_cast<std::size_t>(i) * 2 + 1];
        }
    }

    void complexFftKernelInPlace(int floatCount, float *interleaved, bool inverseDirection) {
        if (floatCount <= 0) {
            return;
        }
        ooura::cdft(floatCount, interleaved, inverseDirection);
    }

    void complexFft(const float *inReal, const float *inImag, float *outReal, float *outImag,
                    int n, float *work, float sign) {
        if (n <= 0) {
            return;
        }

        std::vector<float> scratch;
        if (work == nullptr) {
            scratch.assign(static_cast<std::size_t>(n) * 2, 0.0F);
            work = scratch.data();
        }

        for (int i = 0; i < n; ++i) {
            work[static_cast<std::size_t>(i) * 2] = inReal != nullptr ? inReal[i] : 0.0F;
        }
        for (int i = 0; i < n; ++i) {
            work[static_cast<std::size_t>(i) * 2 + 1] = inImag != nullptr ? inImag[i] : 0.0F;
        }

        const int truncated = static_cast<int>(sign);
        const bool forward = truncated < 0;
        ooura::cdft(n * 2, work, !forward);

        const bool scale = !(0.0F > sign);

        for (int i = 0; i < n; ++i) {
            const float re = work[static_cast<std::size_t>(i) * 2];
            const float im = work[static_cast<std::size_t>(i) * 2 + 1];
            if (scale) {

                const double inverseCount = 1.0 / static_cast<double>(n);
                if (outReal != nullptr) {
                    outReal[i] = static_cast<float>(static_cast<double>(re) * inverseCount);
                }
                if (outImag != nullptr) {
                    outImag[i] = static_cast<float>(static_cast<double>(im) * inverseCount);
                }
            } else {
                if (outReal != nullptr) {
                    outReal[i] = re;
                }
                if (outImag != nullptr) {
                    outImag[i] = im;
                }
            }
        }
    }

}
