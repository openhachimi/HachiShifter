#include <more/Dsp/Resample.h>

#include <cmath>
#include <cstddef>
#include <vector>

#include <more/Dsp/FftConvolve.h>

namespace more::dsp {

    void resampleLinear(int count, float *real, float *imag,
                        const float *kernelA, const float *kernelB, int length) {
        if (count <= 0 || real == nullptr || imag == nullptr || kernelA == nullptr ||
            kernelB == nullptr || length <= 0) {
            return;
        }

        const float eps = static_cast<float>(1e-10);

        std::vector<float> magnitude(static_cast<std::size_t>(count), 0.0F);
        for (int i = 0; i < count; ++i) {
            const float re = real[i];
            const float im = imag[i];
            magnitude[static_cast<std::size_t>(i)] = std::sqrt(im * im + re * re);
        }
        for (int i = 0; i < count; ++i) {
            const float denom = eps + magnitude[static_cast<std::size_t>(i)];
            real[i] /= denom;
            imag[i] /= denom;
        }

        const std::size_t bufferLength = static_cast<std::size_t>(count + length);
        std::vector<float> convolvedReal(bufferLength, 0.0F);
        std::vector<float> convolvedImag(bufferLength, 0.0F);
        fftConvolve(count, real, imag, kernelA, length, convolvedReal.data(),
                    convolvedImag.data());

        const int half = length / 2;
        const float *sliceReal = convolvedReal.data() + half;
        const float *sliceImag = convolvedImag.data() + half;

        std::vector<float> residual(static_cast<std::size_t>(count), 0.0F);
        for (int i = 0; i < count; ++i) {
            const float re = sliceReal[i];
            const float im = sliceImag[i];
            residual[static_cast<std::size_t>(i)] = std::sqrt(im * im + re * re);
        }
        for (int i = 0; i < count; ++i) {
            const float mag = residual[static_cast<std::size_t>(i)];
            const float denom = eps + mag;
            const float re = sliceReal[i] / denom;
            const float im = sliceImag[i] / denom;
            real[i] -= re;
            imag[i] -= im;
            residual[static_cast<std::size_t>(i)] = imag[i] * imag[i] + real[i] * real[i];
        }

        std::vector<float> output(bufferLength, 0.0F);
        fftConvolve(count, residual.data(), nullptr, kernelB, length, output.data(), nullptr);

        for (int i = 0; i < count; ++i) {
            real[i] = output[static_cast<std::size_t>(half + i)];
        }
    }

}
