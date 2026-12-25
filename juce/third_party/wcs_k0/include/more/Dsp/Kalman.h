#pragma once

#include <vector>

namespace more::dsp {

    std::vector<float> kalmanFilterForward(const float *means, const float *variances,
                                           const float *noiseVars, int count, float initState,
                                           std::vector<float> *outVars, float *outLogLik);

    std::vector<float> kalmanSmoothBackward(const float *means, const float *variances,
                                            const float *noiseVars, int count);

}
