#include <more/Dsp/FftConvolve.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <more/Dsp/ComplexFft.h>

namespace more::dsp {

    namespace {

        int transformLengthFor(int kernelLength) {
            if (kernelLength <= 0) {
                return 0;
            }
            const double exponent = std::round(std::log2(static_cast<double>(kernelLength))) + 2.0;
            const long long value = std::llround(std::pow(2.0, exponent));
            return static_cast<int>(value);
        }
    }

    void fftConvolve(int count, const float *real, const float *imag,
                     const float *kernel, int kernelLength,
                     float *outReal, float *outImag) {
        if (count <= 0) {

            return;
        }
        if (kernel == nullptr || kernelLength <= 0 || outReal == nullptr) {
            return;
        }

        const int fftLength = transformLengthFor(kernelLength);
        const int hop = fftLength - kernelLength;
        if (fftLength <= 0 || hop <= 0) {
            return;
        }

        const int blockCount = count / hop + 1;
        std::vector<std::vector<float>> blockReal(static_cast<std::size_t>(blockCount));
        std::vector<std::vector<float>> blockImag(static_cast<std::size_t>(blockCount));
        for (int b = 0; b < blockCount; ++b) {
            blockReal[static_cast<std::size_t>(b)].assign(static_cast<std::size_t>(fftLength), 0.0F);
            blockImag[static_cast<std::size_t>(b)].assign(static_cast<std::size_t>(fftLength), 0.0F);
        }

        std::vector<float> work(static_cast<std::size_t>(fftLength) * 2, 0.0F);
        for (int b = 0; b < blockCount; ++b) {
            const int offset = b * hop;
            const int remaining = count - offset;
            const int copyCount = remaining < hop ? remaining : hop;
            if (copyCount > 0 && real != nullptr) {
                std::memcpy(blockReal[static_cast<std::size_t>(b)].data(), real + offset,
                            static_cast<std::size_t>(copyCount) * sizeof(float));
            }
            if (copyCount > 0 && imag != nullptr) {
                std::memcpy(blockImag[static_cast<std::size_t>(b)].data(), imag + offset,
                            static_cast<std::size_t>(copyCount) * sizeof(float));
            }

            complexFft(blockReal[static_cast<std::size_t>(b)].data(),
                       blockImag[static_cast<std::size_t>(b)].data(),
                       blockReal[static_cast<std::size_t>(b)].data(),
                       blockImag[static_cast<std::size_t>(b)].data(),
                       fftLength, work.data(), -1.0F);
        }

        std::vector<float> kernelRe(static_cast<std::size_t>(fftLength), 0.0F);
        std::vector<float> kernelIm(static_cast<std::size_t>(fftLength), 0.0F);
        std::vector<float> kernelSpecRe(static_cast<std::size_t>(fftLength), 0.0F);
        std::vector<float> kernelSpecIm(static_cast<std::size_t>(fftLength), 0.0F);
        std::memcpy(kernelRe.data(), kernel,
                    static_cast<std::size_t>(kernelLength) * sizeof(float));
        complexFft(kernelRe.data(), kernelIm.data(), kernelSpecRe.data(), kernelSpecIm.data(),
                   fftLength, work.data(), -1.0F);

        const int outputLength = count + kernelLength - 1;
        if (outputLength > 0) {
            std::memset(outReal, 0, static_cast<std::size_t>(outputLength) * sizeof(float));
            if (outImag != nullptr) {
                std::memset(outImag, 0, static_cast<std::size_t>(outputLength) * sizeof(float));
            }
        }

        std::vector<float> accRe(static_cast<std::size_t>(fftLength), 0.0F);
        std::vector<float> accIm(static_cast<std::size_t>(fftLength), 0.0F);
        for (int b = 0; b < blockCount; ++b) {
            const float *br = blockReal[static_cast<std::size_t>(b)].data();
            const float *bi = blockImag[static_cast<std::size_t>(b)].data();
            for (int i = 0; i < fftLength; ++i) {
                const float kr = kernelSpecRe[static_cast<std::size_t>(i)];
                const float ki = kernelSpecIm[static_cast<std::size_t>(i)];
                accRe[static_cast<std::size_t>(i)] = br[i] * kr - bi[i] * ki;
                accIm[static_cast<std::size_t>(i)] = br[i] * ki + bi[i] * kr;
            }
            complexFft(accRe.data(), accIm.data(), accRe.data(), accIm.data(), fftLength,
                       work.data(), 1.0F);

            const int offset = b * hop;
            for (int i = 0; i < fftLength; ++i) {
                const int at = offset + i;
                if (at >= outputLength) {
                    break;
                }
                outReal[at] += accRe[static_cast<std::size_t>(i)];
                if (outImag != nullptr) {
                    outImag[at] += accIm[static_cast<std::size_t>(i)];
                }
            }
        }

    }

}
