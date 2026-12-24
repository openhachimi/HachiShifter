#pragma once

#include <vector>

#include <more/SpeechModel/LlsmFile.h>

#include <more/WaveAnalysis/WaveAnalyzer.h>

namespace more::wave_analysis {

    void estimateWeightingAndLv1(llsm::Model &model,
                                 const std::vector<std::vector<double>> &rawAmplitudes, int rate,
                                 int win, int frameCount, 
                                 const AnalyzeOptions &options);
}
