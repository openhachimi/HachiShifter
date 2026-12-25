#pragma once

namespace more::dsp {

    void fftConvolve(int count, const float *real, const float *imag,
                     const float *kernel, int kernelLength,
                     float *outReal, float *outImag);

}
