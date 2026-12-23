#pragma once

#include <vector>

namespace more::wave_analysis {

    struct Lvl0Settings {
        int hop = 256;

        int mixPulses = 0;
        int maxHarmonics = 80;

        float stepPeriods = 2.2F;
        float windowSeconds = 0.04F;
        float fitUpperHz = 12000.0F;
    };

    struct Lvl0Frame {
        float f0 = 0.0F;

        std::vector<float> frequency;
        std::vector<float> amplitude;
        std::vector<float> phase;
    };

    struct Lvl0Result {
        int windowLength = 0;
        int bins = 0;
        std::vector<Lvl0Frame> frames;

        std::vector<float> residual;
    };

    Lvl0Result lvl0Analysis(const float *audio, int sampleCount, int sampleRate,
                            const std::vector<float> &f0Track, const Lvl0Settings &settings);

}
