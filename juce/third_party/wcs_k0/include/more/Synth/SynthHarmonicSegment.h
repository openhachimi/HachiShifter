#pragma once

#include <vector>

namespace more::synth {

    void synthHarmonicSegment(std::vector<float> &out, int length, const float *ampA,
                              const float *phaseA, int nharA, const float *ampB,
                              const float *phaseB, int nharB, float f0A, float f0B, int sampleRate);

}
