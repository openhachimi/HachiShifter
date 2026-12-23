#pragma once

#include <vector>

#include <more/SpeechModel/LlsmFile.h>

#include <more/WaveAnalysis/Lvl0Analysis.h>
#include <more/WaveAnalysis/WaveAnalyzer.h>

namespace more::wave_analysis {

    void analyzeResidualStage(llsm::Model &model, const Lvl0Result& lv0Result,int rate,int hop,int frameCount,const AnalyzeOptions& options);
}
