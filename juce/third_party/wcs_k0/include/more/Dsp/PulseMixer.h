#pragma once

#include <vector>

namespace more::dsp {

    void mixPulseWeights(int hopSamples, float *samples, int sampleCount, float sampleRate,
                         const float *f0Track, int f0Count);

}
