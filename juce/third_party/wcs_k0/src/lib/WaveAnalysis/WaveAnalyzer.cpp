#include <more/WaveAnalysis/WaveAnalyzer.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <more/WaveAnalysis/Lvl0Analysis.h>
#include <more/WaveAnalysis/WaveAnalyzerSpectrumResidual.h>
#include <more/WaveAnalysis/WaveAnalyzerSpectrumWeighting.h>

namespace more::wave_analysis {
    llsm::Model analyzeWave(const audio::WaveData &wav, const AnalyzeOptions &options) {
        llsm::Model model;
        model.version = 524.0f;
        model.params.nhop = options.hop;
        model.params.nhar = options.maxHarmonics;

        const int rate = wav.sampleRate > 0 ? wav.sampleRate : 44100;

        const auto& mono=wav.samples;
        const auto total = static_cast<long>(mono.size());
        if (total <= 0)
            return model;

        const int hop = std::max(options.hop, 1);
        const int win = std::max(options.windowLength, 64);
        const int hopFrameCount = static_cast<int>(total / hop);

        const int frameCount = options.frameCountOverride > 0
                                   ? options.frameCountOverride
                                   : hopFrameCount;
        model.params.nfrm = frameCount;
        model.params.timeStep = static_cast<float>(hop) / static_cast<float>(rate);

        if(!options.f0Track || int(options.f0Track->size())!=frameCount) return model;
        const auto& lv0F0=*options.f0Track;
        wave_analysis::Lvl0Settings lv0Settings;

        lv0Settings.hop = hop;
        lv0Settings.maxHarmonics = options.maxHarmonics;
        lv0Settings.fitUpperHz = static_cast<float>(options.maxHarmonicHz);
        const wave_analysis::Lvl0Result lv0Result =
            wave_analysis::lvl0Analysis(mono.data(), static_cast<int>(mono.size()), rate, lv0F0,
                              lv0Settings);

        std::vector<std::vector<double>> rawAmplitudes(static_cast<std::size_t>(frameCount));

        for (int f = 0; f < frameCount; ++f) {
            llsm::Frame &frame = model.frames.emplace_back();
            const auto& a=lv0Result.frames[f];
            frame.ndim=3;
            frame.f0=a.f0;
            if (a.f0>0) {
                frame.nhar=int(a.frequency.size());
                frame.p12=a.f0/3.f;
                frame.phase=a.phase;
                frame.logAmp.assign(size_t(frame.nhar)*3,-100.f);
                rawAmplitudes[f].assign(a.amplitude.begin(),a.amplitude.end());
            }
        }
        analyzeResidualStage(model,lv0Result,rate,hop,frameCount,options);
        if(model.params.nnos<=0 || model.frames.front().residual.env.empty()) return {};
        estimateWeightingAndLv1(model,rawAmplitudes,rate,win,frameCount,options);
        return model;
    }

}
