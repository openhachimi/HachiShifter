#pragma once
#include "../wcs_k0/wcs_k0.h"

namespace hachi::wcs_k1 {
struct Result {
    std::vector<float> harmonic, noise;
    int density = 1;
};

// Both unnormalized mono components have request.outputSamples samples at request.sampleRate.
// sourceHz describes measured source pitch on the target clock; zero denotes unvoiced PCM.
Result render(const wcs_k0::Request& request);
}
