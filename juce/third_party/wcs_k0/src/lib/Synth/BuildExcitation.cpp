#include <more/Synth/BuildExcitation.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include <more/Dsp/AdditiveSynth.h>
#include <more/Dsp/BandFilter.h>
#include <more/Dsp/Excitation.h>
#include <more/Dsp/FirFilter.h>
#include <more/Dsp/FramePhase.h>
#include <more/Dsp/NoiseShaping.h>
#include <more/Dsp/MsvcRand.h>

#include <more/Synth/SynthHarmonicSegment.h>

namespace more::synth {
    namespace {

        constexpr double kPi = 3.14159265358979323846;
        constexpr float kHalf = 0.5F;
        constexpr float kEnvelopeFloor = 1e-8F;
        constexpr double kEps = 1e-8;

        float roundHalfAway(double value) {
            return static_cast<float>(std::round(value));
        }

        int clampFrameCount(const dsp::RuntimeModel &model) {
            const int frames = static_cast<int>(model.frames.size());
            return std::max(0, std::min(model.nfrm, frames));
        }

    }

    Wavee buildExcitation(int sampleRate, int phaseMode, int loopMode, int trimStart, int trimEnd,
                         const dsp::RuntimeModel &model) {
        Wavee wave;
        wave.sampleRate = static_cast<float>(sampleRate);

        const int frameCount = clampFrameCount(model);
        const int hop = model.nhop;

        if (frameCount <= 0 || hop <= 0 || sampleRate <= 0)
            return wave;

        wave.length = hop * frameCount + 4 * hop;
        const std::size_t length = static_cast<std::size_t>(wave.length);
        const int startFrame = std::max(0, (trimStart - 4 * hop) / hop);
        int endFrame = frameCount;
        if (trimEnd != 0)
            endFrame = std::min(frameCount, (trimEnd + 4 * hop) / hop);

        std::vector<float> harmonics(length, 0.0F);
        std::vector<float> perFrameF0(static_cast<std::size_t>(frameCount), 0.0F);
        for (int f = 0; f < frameCount; ++f)
            perFrameF0[static_cast<std::size_t>(f)] = model.frames[static_cast<std::size_t>(f)].f0;

        std::vector<std::vector<float>> phases(static_cast<std::size_t>(frameCount));
        std::vector<float> phaseBase(static_cast<std::size_t>(frameCount), 0.0F);
        float accumulatedPhase = 0.0F;
        for (int f = 0; f < frameCount; ++f) {
            const dsp::RuntimeFrame &frame = model.frames[static_cast<std::size_t>(f)];
            const int harmonicCount = static_cast<int>(
                std::min(frame.amplitude.size(), frame.phase.size()));
            if (harmonicCount <= 0)
                continue;

            float base = 0.0F;
            if (phaseMode == 0) {
                const double turns = std::round(static_cast<double>(accumulatedPhase) * 0.5 / kPi);
                base = static_cast<float>(static_cast<double>(accumulatedPhase) -
                                          kPi * (turns + turns));
            } else {
                base = frame.phase[0];
            }
            phaseBase[static_cast<std::size_t>(f)] = base;

            float currentF0 = perFrameF0[static_cast<std::size_t>(f)];
            float otherF0 = currentF0;
            if (currentF0 == 0.0F && f != frameCount - 1)
                otherF0 = perFrameF0[static_cast<std::size_t>(f) + 1];
            if (f != frameCount - 1 && perFrameF0[static_cast<std::size_t>(f) + 1] != 0.0F)
                currentF0 = perFrameF0[static_cast<std::size_t>(f) + 1];

            const double step = static_cast<double>(hop) *
                                ((static_cast<double>(currentF0) - static_cast<double>(otherF0)) *
                                     static_cast<double>(kHalf) +
                                 static_cast<double>(otherF0)) /
                                static_cast<double>(sampleRate);

            accumulatedPhase = static_cast<float>((step + step) * kPi +
                                                  static_cast<double>(accumulatedPhase));

            phases[static_cast<std::size_t>(f)].assign(static_cast<std::size_t>(harmonicCount),
                                                       0.0F);

            for (int k = 0; k < harmonicCount; ++k) {
                phases[static_cast<std::size_t>(f)][static_cast<std::size_t>(k)] =
                    static_cast<float>((static_cast<double>(base) -
                                        static_cast<double>(frame.phase[0])) *
                                           (static_cast<double>(k) + 1.0) +
                                       static_cast<double>(frame.phase[static_cast<std::size_t>(k)]));
            }
        }

        const std::vector<float> framePhases = dsp::pickFramePhase(phases, perFrameF0);
        std::vector<float> firstPhase(static_cast<std::size_t>(frameCount), 0.0F);
        for (int f = 0; f < frameCount; ++f) {
            const auto &row = phases[static_cast<std::size_t>(f)];
            firstPhase[static_cast<std::size_t>(f)] = row.empty() ? 0.0F : row[0];
        }
        wave.schedule = dsp::buildIndexTable(framePhases, firstPhase, perFrameF0, hop,
                                        static_cast<float>(sampleRate));

        if (loopMode == 0) {
            const int stop = std::min(endFrame, frameCount - 1);
            std::vector<float> segment(static_cast<std::size_t>(hop), 0.0F);
            for (int f = startFrame; f < stop; ++f) {
                const dsp::RuntimeFrame &frameA = model.frames[static_cast<std::size_t>(f)];
                const dsp::RuntimeFrame &frameB = model.frames[static_cast<std::size_t>(f) + 1];
                const int nharA = static_cast<int>(std::min(frameA.amplitude.size(),
                                                            phases[static_cast<std::size_t>(f)].size()));
                const int nharB = static_cast<int>(
                    std::min(frameB.amplitude.size(), phases[static_cast<std::size_t>(f) + 1].size()));
                std::fill(segment.begin(), segment.end(), 0.0F);

                synthHarmonicSegment(segment, hop, frameA.amplitude.data(),
                                     phases[static_cast<std::size_t>(f)].data(), nharA,
                                     frameB.amplitude.data(),
                                     phases[static_cast<std::size_t>(f) + 1].data(), nharB,
                                     perFrameF0[static_cast<std::size_t>(f)],
                                     perFrameF0[static_cast<std::size_t>(f) + 1], sampleRate);
                const std::size_t offset = static_cast<std::size_t>(f) * static_cast<std::size_t>(hop);
                for (int i = 0; i < hop && offset + static_cast<std::size_t>(i) < length; ++i)
                    harmonics[offset + static_cast<std::size_t>(i)] = segment[static_cast<std::size_t>(i)];
            }
        }

        std::vector<float> whiteNoise(static_cast<std::size_t>(sampleRate), 0.0F);
        for (int i = 0; i < sampleRate; ++i) {
            const float value =
                static_cast<float>(dsp::crtRand()) / 32767.0F - kHalf;
            whiteNoise[static_cast<std::size_t>(i)] = value + value;
        }
        const int windowLength = 2 * hop;
        std::vector<float> window(static_cast<std::size_t>(windowLength), 0.0F);
        for (int i = 0; i < windowLength; ++i) {
            window[static_cast<std::size_t>(i)] = static_cast<float>(
                (1.0 - std::cos(2.0 * kPi * static_cast<double>(i) /
                                static_cast<double>(windowLength - 1))) *
                0.5);
        }

        std::vector<float> bandMix(length, 0.0F);

        for (int band = 0; band < model.bandCount; ++band) {
            std::vector<float> bandEnvelope(length, 0.0F);
            std::vector<float> bandNoise(length, 0.0F);

            std::vector<std::vector<float>> bandAmps(
                static_cast<std::size_t>(frameCount),
                std::vector<float>(static_cast<std::size_t>(std::max(model.nhare, 0)), 0.0F));
            for (int f = 0; f < frameCount; ++f) {
                const dsp::RuntimeFrame &frame = model.frames[static_cast<std::size_t>(f)];

                if (frame.amplitude.empty() || frame.phase.empty() ||
                    static_cast<std::size_t>(band) >= frame.residual.blocks.size())
                    continue;
                const llsm::ResidualBlock &block =
                    frame.residual.blocks[static_cast<std::size_t>(band)];
                const std::size_t count = std::min(block.phase.size(),
                                                   bandAmps[static_cast<std::size_t>(f)].size());
                for (std::size_t k = 0; k < count; ++k) {
                    bandAmps[static_cast<std::size_t>(f)][k] =
                        (phaseBase[static_cast<std::size_t>(f)] - frame.phase[0]) *
                            (static_cast<float>(k) + 1.0F) +
                        block.phase[k];
                }
            }

            for (int f = startFrame; f < endFrame; ++f) {
                if (!(perFrameF0[static_cast<std::size_t>(f)] > 0.0F))
                    continue;
                const dsp::RuntimeFrame &frame = model.frames[static_cast<std::size_t>(f)];
                if (static_cast<std::size_t>(band) >= frame.residual.blocks.size())
                    continue;
                const llsm::ResidualBlock &block =
                    frame.residual.blocks[static_cast<std::size_t>(band)];

                const int count = static_cast<int>(
                    std::min({block.amplitude.size(), block.phase.size(),
                              bandAmps[static_cast<std::size_t>(f)].size()}));
                if (count <= 0)
                    continue;

                std::vector<float> freqGrid(static_cast<std::size_t>(count), 0.0F);
                for (int k = 0; k < count; ++k) {
                    freqGrid[static_cast<std::size_t>(k)] =
                        (static_cast<float>(k) + 1.0F) * perFrameF0[static_cast<std::size_t>(f)];
                }
                const std::vector<float> shaped =
                    dsp::additiveSynth(freqGrid.data(), block.amplitude.data(),
                                  bandAmps[static_cast<std::size_t>(f)].data(),
                                  static_cast<std::size_t>(count), sampleRate,
                                  static_cast<std::size_t>(windowLength));
                const int centre = f * hop;
                for (int i = 0; i < windowLength; ++i) {
                    const int at = i + centre - hop;
                    if (at > 0 && static_cast<std::size_t>(at) < length)
                        bandEnvelope[static_cast<std::size_t>(at)] +=
                            window[static_cast<std::size_t>(i)] *
                            shaped[static_cast<std::size_t>(i)];
                }
            }

            float lowerCutoff = 0.0F;
            float upperCutoff = 0.0F;
            if (band == 0) {
                lowerCutoff = model.bandEdges.empty()
                                  ? 0.0F
                                  : model.bandEdges[0] / static_cast<float>(sampleRate);
                upperCutoff = 0.0F;
            } else if (band == model.bandCount - 1) {
                lowerCutoff = static_cast<std::size_t>(band - 1) < model.bandEdges.size()
                                  ? model.bandEdges[static_cast<std::size_t>(band - 1)] /
                                        static_cast<float>(sampleRate)
                                  : 0.0F;
                upperCutoff = model.upperFreq / static_cast<float>(sampleRate);
            } else {
                lowerCutoff = static_cast<std::size_t>(band - 1) < model.bandEdges.size()
                                  ? model.bandEdges[static_cast<std::size_t>(band - 1)] /
                                        static_cast<float>(sampleRate)
                                  : 0.0F;
                upperCutoff = static_cast<std::size_t>(band) < model.bandEdges.size()
                                  ? model.bandEdges[static_cast<std::size_t>(band)] /
                                        static_cast<float>(sampleRate)
                                  : 0.0F;
            }
            const std::vector<float> filtered = dsp::applyBandFilter(
                whiteNoise.data(), sampleRate, lowerCutoff, upperCutoff,
                (band == 0) ? "lowpass" : "bandpass");

            std::vector<float> tiled =
                dsp::loopTileNoise(filtered.data(), sampleRate, wave.length, 0x100);

            dsp::trimBandSpacing(bandEnvelope.data(), perFrameF0.data(), wave.length, hop, frameCount,
                            sampleRate);

            std::vector<float> noiseAcc(length, 0.0F);
            for (int f = startFrame; f < endFrame; ++f) {
                const int centre = f * hop;
                std::vector<float> segNoise(static_cast<std::size_t>(windowLength), 0.0F);
                std::vector<float> segEnvelope(static_cast<std::size_t>(windowLength), 0.0F);
                for (int i = 0; i < windowLength; ++i) {
                    const int at = centre + i - hop;
                    if (at >= 0 && static_cast<std::size_t>(at) < length) {
                        segNoise[static_cast<std::size_t>(i)] = tiled[static_cast<std::size_t>(at)];
                        segEnvelope[static_cast<std::size_t>(i)] =
                            bandEnvelope[static_cast<std::size_t>(at)];
                    }
                }

                float sumSquares = 0.0F;
                for (float value : segNoise)
                    sumSquares += value * value;
                const float meanSquare = sumSquares / static_cast<float>(windowLength);
                const float norm = static_cast<float>(
                    std::sqrt(1.0 / (kEps + static_cast<double>(meanSquare))));
                for (float &value : segNoise)
                    value *= norm;

                const dsp::RuntimeFrame &frame = model.frames[static_cast<std::size_t>(f)];
                const float scale =
                    (static_cast<std::size_t>(band) < frame.residual.blockScale.size())
                        ? frame.residual.blockScale[static_cast<std::size_t>(band)]
                        : 0.0F;
                for (float &value : segEnvelope) {

                    const double sum = static_cast<double>(value) + static_cast<double>(scale);
                    value = (sum < kEps) ? kEnvelopeFloor : static_cast<float>(sum);
                }
                for (int i = 0; i < windowLength; ++i) {
                    const int at = i + centre - hop;
                    if (at > 0 && static_cast<std::size_t>(at) < length) {
                        noiseAcc[static_cast<std::size_t>(at)] +=
                            window[static_cast<std::size_t>(i)] * segNoise[static_cast<std::size_t>(i)];
                        bandNoise[static_cast<std::size_t>(at)] +=
                            window[static_cast<std::size_t>(i)] *
                            segEnvelope[static_cast<std::size_t>(i)];
                    }
                }
            }
            for (std::size_t i = 0; i < length; ++i)
                bandMix[i] += bandNoise[i] * noiseAcc[i];
        }

        std::vector<std::vector<float>> frameBandEnvelopes(static_cast<std::size_t>(frameCount));
        for (int f = 0; f < frameCount; ++f)
            frameBandEnvelopes[static_cast<std::size_t>(f)] =
                model.frames[static_cast<std::size_t>(f)].residual.env;

        std::vector<float> shaped = dsp::shapeNoiseByEnvelope(
            sampleRate, trimStart, trimEnd, frameCount, hop, model.spectrumLen,
            model.warpingCurveParam, model.upperFreq, bandMix, frameBandEnvelopes);

        std::vector<float> impulse(length, 0.0F);
        for (int f = startFrame; f < endFrame; ++f) {
            const dsp::RuntimeFrame &frame = model.frames[static_cast<std::size_t>(f)];
            if (!frame.opt || frame.opt->data.empty() || frame.opt->tag == 0)
                continue;
            int kernelLength = 0;

            const float rateScale = static_cast<float>(sampleRate / frame.opt->tag);

            const int kernelCount = static_cast<int>(static_cast<float>(frame.opt->n));
            std::vector<float> kernel =
                dsp::designLowpassWindowed(frame.opt->data.data(), kernelCount, rateScale,
                                      &kernelLength);
            if (kernelLength <= 0 || kernel.size() < static_cast<std::size_t>(kernelLength))
                continue;

            const int offsetSamples = static_cast<int>(
                roundHalfAway(static_cast<double>(sampleRate) * frame.opt->offset));
            const int taper =
                (kernelLength < 0x800) ? kernelLength / 2 : 0x400;
            for (int i = 0; i < taper; ++i) {
                const float weight = static_cast<float>(i) / static_cast<float>(taper);
                kernel[static_cast<std::size_t>(i)] *= weight;
                kernel[static_cast<std::size_t>(kernelLength - i - 1)] *= weight;
            }
            for (int i = 0; i < kernelLength; ++i) {
                const int at = i + offsetSamples + f * hop;
                if (at <= 0 || static_cast<std::size_t>(at) >= length)
                    continue;
                float &sample = shaped[static_cast<std::size_t>(at)];
                if (i < taper) {
                    sample *= 1.0F - static_cast<float>(i) / static_cast<float>(taper);
                } else if (kernelLength - taper < i) {
                    sample *= static_cast<float>(i - kernelLength + taper) /
                              static_cast<float>(taper);
                } else {
                    sample = 0.0F;
                }
                impulse[static_cast<std::size_t>(at)] += kernel[static_cast<std::size_t>(i)];
            }
        }

        for (std::size_t i = 0; i < length; ++i)
            shaped[i] += impulse[i];
        std::vector<float> mixed(length, 0.0F);
        for (std::size_t i = 0; i < length; ++i)
            mixed[i] = shaped[i] + harmonics[i];

        wave.samples = std::move(mixed);
        wave.componentA = std::move(harmonics);
        wave.componentB = std::move(shaped);
        return wave;
    }

}
