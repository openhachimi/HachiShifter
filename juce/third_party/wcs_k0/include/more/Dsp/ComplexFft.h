#pragma once

namespace more::dsp {

    void complexFft(const float *inReal, const float *inImag, float *outReal, float *outImag,
                    int n, float *work, float sign);

    void complexFftKernel(float *real, float *imag, int n, bool inverseDirection);

    void complexFftKernelInPlace(int floatCount, float *interleaved, bool inverseDirection);

}
