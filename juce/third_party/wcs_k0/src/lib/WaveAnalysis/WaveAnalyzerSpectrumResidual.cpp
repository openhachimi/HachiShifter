#include <more/WaveAnalysis/WaveAnalyzerSpectrumResidual.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <more/Dsp/DesignerBlock.h>

#include <more/Dsp/PerceptualWeight.h>
#include <more/Dsp/SpectralBands.h>
#include <more/Dsp/TableLerp.h>

#include <more/WaveAnalysis/Lv1Analysis.h>

namespace more::wave_analysis {
    void analyzeResidualStage(llsm::Model &model, const Lvl0Result& lv0Result,int rate,int hop,int frameCount,const AnalyzeOptions& options) {
        const auto& residualSignal=lv0Result.residual;
            dsp::ResidualSettings settings;
            settings.nhare = 4;
            settings.nnos = options.noiseBins;
            settings.fitUpperHz = static_cast<float>(options.maxHarmonicHz);
            settings.axisUpperHz = 24000.0F;
            settings.warpParam = 15000.0F;
            settings.nhop = hop;

            std::vector<int> offsets(static_cast<std::size_t>(frameCount));
            std::vector<float> pitches(static_cast<std::size_t>(frameCount), 0.0F);
            for (int f = 0; f < frameCount; ++f) {
                offsets[static_cast<std::size_t>(f)] = f * hop;
                pitches[static_cast<std::size_t>(f)] = model.frames[static_cast<std::size_t>(f)].f0;
            }

            const dsp::ResidualAnalysis analysis =
                dsp::analyzeResidual(residualSignal.data(), static_cast<int>(residualSignal.size()),
                                rate, offsets, pitches, settings);
            if (analysis.bandCount > 0 && static_cast<int>(analysis.env.size()) == frameCount) {
                model.params.nhare = settings.nhare;
                model.params.nnos = settings.nnos;
                model.params.p9 = settings.warpParam;
                model.params.p10 = settings.fitUpperHz;
                model.params.p11 = settings.axisUpperHz;
                model.params.nbands = analysis.bandCount;
                model.params.bandBoundaries = settings.bandEdges;

                for (int f = 0; f < frameCount; ++f) {
                    llsm::Frame &frame = model.frames[static_cast<std::size_t>(f)];
                    frame.residual.nnos = analysis.nnos;
                    frame.residual.env = analysis.env[static_cast<std::size_t>(f)];
                    frame.residual.nblk = analysis.bandCount;
                    frame.residual.blockLength.assign(static_cast<std::size_t>(analysis.bandCount),
                                                      0);

                    frame.residual.blockScale.assign(static_cast<std::size_t>(analysis.bandCount),
                                                     0.0F);
                    frame.residual.blocks.assign(static_cast<std::size_t>(analysis.bandCount), {});
                    for (int b = 0; b < analysis.bandCount; ++b) {
                        const dsp::ResidualBlockData &block =
                            analysis
                                .blocks[static_cast<std::size_t>(b)][static_cast<std::size_t>(f)];
                        frame.residual.blockLength[static_cast<std::size_t>(b)] =
                            static_cast<int>(block.amplitude.size());
                        frame.residual.blocks[static_cast<std::size_t>(b)].amplitude =
                            block.amplitude;

                        const double phaseBase =
                            frame.phase.empty() ? 0.0 : static_cast<double>(frame.phase[0]);
                        auto &storedPhase =
                            frame.residual.blocks[static_cast<std::size_t>(b)].phase;
                        storedPhase.resize(block.phase.size());
                        for (std::size_t k = 0; k < block.phase.size(); ++k) {
                            storedPhase[k] = static_cast<float>(
                                std::remainder(static_cast<double>(block.phase[k]) -
                                                   (static_cast<double>(k) + 1.0) * phaseBase,
                                               6.28318530717958647692));
                        }

                        frame.residual.blockScale[static_cast<std::size_t>(b)] = block.scale;
                    }
                }
            }
    }
}
