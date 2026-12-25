#pragma once

namespace more::dsp {

    void resampleLinear(int count, float *real, float *imag,
                        const float *kernelA, const float *kernelB, int length);

}
