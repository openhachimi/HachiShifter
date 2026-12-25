#pragma once

#include <vector>

namespace more::dsp {

    int findPeakBin(const float *spec, int loBin, int hiBin, float scale = 1.0F);

    int findNearestIndex(const float *candidates, int count, float target);

    int findPeakCandidates(int sampleCount, const float *spec, int loBin, int binHi,
                           float threshold, int maxPeaks, float *outBins, int outCapacity);

    struct HarmonicFit {
        std::vector<float> frequency;
        std::vector<float> amplitude;
        std::vector<float> phase;
    };

    HarmonicFit fitHarmonics(const float *spectrum, const float *phaseSource, int fftSize,
                             int sampleRate, int maxHarmonics, float f0Hz, float highestHz);

}
