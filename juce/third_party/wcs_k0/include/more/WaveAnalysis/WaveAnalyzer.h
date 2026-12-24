#pragma once

#include <vector>

#include <more/SpeechModel/LlsmFile.h>
#include <more/Audio/WaveFile.h>

namespace more::wave_analysis {

    struct AnalyzeOptions {
        int hop = 256;

        int windowLength = 2048;
        int maxHarmonics = 80;
        double maxHarmonicHz = 12000.0;
        int noiseBins = 96;

        const std::vector<float> *f0Track = nullptr;

        int frameCountOverride = 0;
    };

    llsm::Model analyzeWave(const audio::WaveData &wav, const AnalyzeOptions &options);

}
