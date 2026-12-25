#include <more/Dsp/RuntimeModel.h>

#include <algorithm>
#include <cstddef>

#include <more/Dsp/FrameDecode.h>

namespace more::dsp {

    RuntimeModel lmixToLv0Llsm(const llsm::Model &model) {
        const llsm::Parameters &params = model.params;
        RuntimeModel runtime;
        runtime.nfrm = params.nfrm;
        runtime.nhop = params.nhop;
        runtime.maxHarmonics = params.nhar;
        runtime.nhare = params.nhare;
        runtime.spectrumLen = params.nnos;
        runtime.warpingCurveParam = params.p9;
        runtime.paramA = params.p10;
        runtime.upperFreq = params.p11;
        runtime.timeStep = params.timeStep;
        runtime.bandCount = params.nbands;

        if (params.nbands > 1) {
            const std::size_t edgeCount = static_cast<std::size_t>(params.nbands - 1);
            const std::size_t available = std::min(edgeCount, params.bandBoundaries.size());
            runtime.bandEdges.assign(params.bandBoundaries.begin(),
                                     params.bandBoundaries.begin() +
                                         static_cast<std::ptrdiff_t>(available));
            runtime.bandEdges.resize(edgeCount, 0.0f);
        }

        if (runtime.nfrm < 1)
            return runtime;

        const int frameCount =
            std::min(runtime.nfrm, static_cast<int>(model.frames.size()));
        runtime.frames.resize(static_cast<std::size_t>(frameCount));

        for (int frameIndex = 0; frameIndex < frameCount; ++frameIndex) {
            const llsm::Frame &source = model.frames[static_cast<std::size_t>(frameIndex)];
            RuntimeFrame &target = runtime.frames[static_cast<std::size_t>(frameIndex)];

            const int harmonicCount = source.nhar > 0 ? source.nhar : 0;
            target.amplitude.assign(static_cast<std::size_t>(harmonicCount), 0.0f);
            target.phase.assign(static_cast<std::size_t>(harmonicCount), 0.0f);

            target.residual = source.residual;

            target.opt = source.opt;

            target.f0 = source.f0;
            if (!(source.f0 > 0.0f))
                continue;

            const float header[4] = {source.f0, static_cast<float>(source.nhar),
                                     static_cast<float>(source.ndim), source.p8};
            const std::vector<float> decoded =
                frameDecode(header, source.logAmp.data(), source.phase.data(),
                            target.phase.empty() ? nullptr : target.phase.data());

            const std::size_t copied = std::min(decoded.size(), target.amplitude.size());
            for (std::size_t i = 0; i < copied; ++i)
                target.amplitude[i] = decoded[i];

            const float basePhase = target.phase.empty() ? 0.0f : target.phase[0];
            for (llsm::ResidualBlock &block : target.residual.blocks) {
                for (std::size_t k = 0; k < block.phase.size(); ++k) {
                    block.phase[k] += (static_cast<float>(k) + 1.0f) * basePhase;
                }
            }
        }
        return runtime;
    }

}
