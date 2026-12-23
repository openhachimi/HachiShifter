#include <more/Synth/ModifyLmix.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include <more/Dsp/FastSine.h>
#include <more/Dsp/FastLog.h>
#include <more/Dsp/MsvcRand.h>
#include <more/Dsp/FrameDecode.h>
#include <more/Dsp/FreqAxis.h>
#include <more/Dsp/MovingAverage.h>

#include <more/Dsp/SpectralBands.h>
#include <more/Dsp/TableLerp.h>

namespace more::synth {
    namespace {

        constexpr float kEndSlack = 1.01f;

        void blendScalar(float *current, float next, float weight) {
            *current = (*current - next) * weight + next;
        }

        void blendVoicedFrames(llsm::Frame *dst, const llsm::Frame &next, float weight) {
            const int harmonics = dst->nhar;
            const int nextHarmonics = next.nhar;
            const int harmonicMax = std::max(harmonics, nextHarmonics);
            const int common = std::min(harmonics, nextHarmonics);
            const int ndim = dst->ndim;

            blendScalar(&dst->f0, next.f0, weight);
            blendScalar(&dst->p8, next.p8, weight);
            blendScalar(&dst->p12, next.p12, weight);
            blendScalar(&dst->p2b, next.p2b, weight);
            blendScalar(&dst->p2d, next.p2d, weight);

            dst->phase.resize(static_cast<std::size_t>(harmonicMax));
            dst->logAmp.resize(static_cast<std::size_t>(harmonicMax) * static_cast<std::size_t>(ndim));

            for (int k = 0; k < common; ++k) {
                const auto at = static_cast<std::size_t>(k);
                dst->phase[at] = blendPhase(dst->phase[at], next.phase[at], weight);
            }

            for (int k = harmonics; k < harmonicMax; ++k) {
                const auto at = static_cast<std::size_t>(k);
                dst->phase[at] = next.phase[at];
            }

            const int commonGrid = common * ndim;
            const int dstGrid = harmonics * ndim;
            const int maxGrid = harmonicMax * ndim;
            for (int k = 0; k < commonGrid; ++k) {
                const auto at = static_cast<std::size_t>(k);
                blendScalar(&dst->logAmp[at], next.logAmp[at], weight);
            }
            for (int k = dstGrid; k < maxGrid; ++k) {
                const auto at = static_cast<std::size_t>(k);
                dst->logAmp[at] = next.logAmp[at];
            }

            dst->nhar = harmonicMax;
        }

    }

    float blendPhase(float current, float next, double weight) {

        const double currentSin = dsp::sinExt(current);
        const double currentCos = dsp::cosShiftedExt(current);
        const double nextSin = dsp::sinExt(next);
        const double nextCos = dsp::cosShiftedExt(next);
        const double y = (currentSin - nextSin) * weight + nextSin;
        const double x = (currentCos - nextCos) * weight + nextCos;
        return static_cast<float>(std::atan2(y, x));
    }

    llsm::Model resampleFrameTimeline(const llsm::Model &model, const std::vector<float> &positions,
                                      int outputFrames, int hop, float outputTimeStep) {
        llsm::Model out;
        out.params = model.params;
        out.version = model.version;
        out.params.nfrm = outputFrames;
        out.params.nhop = hop;
        out.params.timeStep = outputTimeStep;
        out.duration = static_cast<float>(static_cast<double>(outputFrames) *
                                          static_cast<double>(outputTimeStep));
        out.frames.assign(static_cast<std::size_t>(std::max(outputFrames, 0)), llsm::Frame{});
        if (outputFrames < 1 || model.frames.empty() || positions.empty())
            return out;

        const auto sourceFrames = static_cast<int>(model.frames.size());
        const float endPosition = static_cast<float>(sourceFrames) - kEndSlack;

        int previousIndex = static_cast<int>(positions.front());

        for (int i = 0; i < outputFrames; ++i) {
            const auto frameAt = static_cast<std::size_t>(i);
            float position = positions[frameAt];

            if (!(position > 0.0f))
                position = 0.0f;
            if (position >= static_cast<float>(sourceFrames - 1))
                position = endPosition;
            const int index = static_cast<int>(position);

            const llsm::Frame &current = model.frames[static_cast<std::size_t>(index)];
            const llsm::Frame &next = model.frames[static_cast<std::size_t>(index) + 1];

            llsm::Frame &dst = out.frames[frameAt];
            dst = current;

            if (index == previousIndex) {

                const float fraction = position - std::floor(position);
                const float weight = 1.0f - fraction;
                const bool dstVoiced = dst.f0 > 0.0f;
                const bool nextVoiced = next.f0 > 0.0f;
                if (dstVoiced && nextVoiced) {

                    blendVoicedFrames(&dst, next, weight);
                } else if (!dstVoiced && nextVoiced) {

                    dst.f0 = next.f0;
                    dst.p8 = next.p8;
                    dst.p12 = next.p12;
                    dst.p2b = next.p2b;
                    dst.p2d = next.p2d;
                    dst.ndim = next.ndim;
                    dst.nhar = next.nhar;
                    dst.phase = next.phase;
                    dst.logAmp = next.logAmp;
                } else if (dstVoiced && !nextVoiced) {

                } else {

                    dst.f0 = 0.0f;
                    dst.p8 = 1.0f;
                    dst.p12 = 0.0f;
                    dst.p2b = 0.0f;
                    dst.p2d = 0.0f;
                }

                dst.nhar = std::max(dst.nhar, next.nhar);
                const std::size_t noiseBins =
                    std::min(dst.residual.env.size(), next.residual.env.size());
                for (std::size_t k = 0; k < noiseBins; ++k)
                    blendScalar(&dst.residual.env[k], next.residual.env[k], weight);

                const std::size_t blocks =
                    std::min(dst.residual.blocks.size(), next.residual.blocks.size());
                for (std::size_t b = 0; b < blocks; ++b) {
                    llsm::ResidualBlock &target = dst.residual.blocks[b];
                    const llsm::ResidualBlock &source = next.residual.blocks[b];
                    if (b < dst.residual.blockScale.size() && b < next.residual.blockScale.size())
                        blendScalar(&dst.residual.blockScale[b], next.residual.blockScale[b], weight);
                    const std::size_t bins = std::min(target.amplitude.size(), source.amplitude.size());
                    for (std::size_t k = 0; k < bins; ++k) {
                        blendScalar(&target.amplitude[k], source.amplitude[k], weight);
                        if (k < target.phase.size() && k < source.phase.size())
                            target.phase[k] = blendPhase(target.phase[k], source.phase[k], weight);
                    }
                }
            }

            previousIndex = index;
        }
        return out;
    }

}
