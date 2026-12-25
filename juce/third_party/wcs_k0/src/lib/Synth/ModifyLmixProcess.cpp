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
#include <more/Dsp/TableLerp.h>
#include <more/Dsp/SpectralBands.h>

#include <more/Synth/ModifyLmix.h>

namespace more::synth {

    void applyBandFloor(llsm::Model &model, const std::vector<float> &targetF0, int sampleRate,
                        float scalar, const float* frameStrength) {
        if (!frameStrength && scalar == 0.0f)
            return;

        constexpr int kFftSize = 2048;
        constexpr int kBinCount = kFftSize / 2 + 1;

        constexpr float kCurveX[7] = {0.0f, 400.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 192000.0f};
        constexpr float kCurveY[7] = {-5.0f, -2.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f};

        constexpr float kBandKeepHz = 400.0f;
        constexpr double kBandSubtract = 0.05;
        constexpr double kFloorScale = 0.005;
        constexpr double kLn2Wide = 0.6931471805599453;

        const std::vector<float> freqAxis = dsp::buildFrequencyAxis(kFftSize, sampleRate);
        std::vector<float> tilt = dsp::lerpTable(kCurveX, kCurveY, 7, freqAxis.data(), kBinCount);

        for (float &value : tilt)
            value = static_cast<float>(std::exp(static_cast<double>(value)));

        const std::vector<float> bandAxis = dsp::buildWarpedFrequencyAxis(
            0.0f, model.params.p11, model.params.nnos, model.params.p9);

        const std::size_t frameCount = model.frames.size();
        for (std::size_t index = 0; index < frameCount; ++index) {
            const float f31=frameStrength ? frameStrength[index] : scalar;
            if (f31<=0) continue;
            llsm::Frame &frame = model.frames[index];
            const int harmonics = frame.nhar;
            if (harmonics <= 0)
                continue;
            const float frameF0 = (index < targetF0.size()) ? targetF0[index] : frame.f0;

            const float header[4] = {frame.f0, static_cast<float>(frame.nhar),
                                     static_cast<float>(frame.ndim), frame.p8};
            const std::vector<float> decoded =
                dsp::frameDecode(header, frame.logAmp.data(), nullptr, nullptr);

            std::vector<float> scaled = dsp::warpTableByValue(
                frameF0, static_cast<float>(harmonics + 1) * frameF0, decoded.data(), harmonics,
                freqAxis.data(), kBinCount);
            for (int bin = 0; bin < kBinCount; ++bin)
                scaled[static_cast<std::size_t>(bin)] *= tilt[static_cast<std::size_t>(bin)];

            const std::vector<float> bandEnergy =
                dsp::reduceSpectrumToBands(scaled, kFftSize, sampleRate, bandAxis);

            const int bands = frame.residual.nnos;
            if (bands <= 0 ||
                static_cast<int>(frame.residual.env.size()) < bands ||
                static_cast<int>(bandEnergy.size()) < bands ||
                static_cast<int>(bandAxis.size()) < bands)
                continue;

            const float topFrequency = frameF0 * static_cast<float>(harmonics);
            if (!(bandAxis[0] <= topFrequency))
                continue;
            int band = 0;
            do {
                float value = frame.residual.env[static_cast<std::size_t>(band)];
                if (!(bandAxis[static_cast<std::size_t>(band)] >= kBandKeepHz))
                    value = static_cast<float>(static_cast<double>(value) - kBandSubtract *
                                                                          static_cast<double>(f31));
                const float floorValue = static_cast<float>(
                    std::log(std::max(1.e-30, kFloorScale * static_cast<double>(bandEnergy[static_cast<std::size_t>(band)]) * f31)));
                if (value < floorValue)
                    value = floorValue;
                frame.residual.env[static_cast<std::size_t>(band)] = value;
                ++band;
                if (band == bands)
                    break;
            } while (bandAxis[static_cast<std::size_t>(band)] <= topFrequency);
        }
    }

    template <typename ShiftFn>
    void shiftPitchMiddleWorker(int beginFrame, int endFrame, const ShiftFn &shift) {
        for (int frame = beginFrame + 1; frame < endFrame; ++frame)
            (void)shift(frame, nullptr);
    }

    void shiftPitchRuns(llsm::Model &model, const std::vector<float> &targetF0,
                        const pitch::ShiftPitchParams &params) {
        const int frameCount = static_cast<int>(model.frames.size());
        if (frameCount < 1)
            return;

        const std::vector<float> bandAxis =
            dsp::buildWarpedFrequencyAxis(0.0f, model.params.p11, model.params.nnos, model.params.p9);
        const auto at = [](int index) { return static_cast<std::size_t>(index); };
        const auto targetAt = [&targetF0, frameCount](int index) {
            return (index >= 0 && index < frameCount && static_cast<std::size_t>(index) < targetF0.size())
                       ? targetF0[static_cast<std::size_t>(index)]
                       : 0.0f;
        };
        const auto shift = [&model, &bandAxis, &params, &targetAt](int index,
                                                                  const pitch::ShiftPitchResult *reference) {
            auto frameParams=params;
            if(params.voice) {
                const auto& voice=params.voice[index];
                frameParams.opening=voice.opening;
                frameParams.p8Offset=voice.tension;
                frameParams.residualGain=voice.breath;
            }
            return shiftPitchFrame(model.frames[static_cast<std::size_t>(index)], frameParams,
                                   bandAxis.data(), targetAt(index), reference);
        };

        int index = 0;
        do {
            int runEnd = index;
            if (targetAt(index) > 0.0f) {
                if (index < frameCount) {
                    do {
                        ++runEnd;
                        if (runEnd == frameCount)
                            break;
                    } while (targetAt(runEnd) > 0.0f);
                }
                const int runStart = index;
                const int length = runEnd - runStart;
                if (length < 4) {
                    for (int frame = runStart; frame < runEnd; ++frame)
                        (void) shift(frame, nullptr);
                } else {
                    int first;
                    int last;
                    if (length < 0xB) {
                        const int step = length / 3;
                        first = runStart + step;
                        last = runEnd - step;
                    } else {
                        first = runStart + 5;
                        last = runEnd - 5;
                    }

                    std::optional<pitch::ShiftPitchResult> referenceFirst = shift(first, nullptr);
                    std::optional<pitch::ShiftPitchResult> referenceLast = shift(last, nullptr);
                    const pitch::ShiftPitchResult *firstRecord =
                        referenceFirst ? &*referenceFirst : nullptr;
                    const pitch::ShiftPitchResult *lastRecord = referenceLast ? &*referenceLast : nullptr;

                    shiftPitchMiddleWorker(first, last, shift);
                    for (int frame = runStart; frame < first; ++frame)
                        (void) shift(frame, firstRecord);
                    for (int frame = last + 1; frame < runEnd; ++frame)
                        (void) shift(frame, lastRecord);
                }
                index = runEnd;
            }
            ++index;
        } while (index < frameCount);

        int maxHarmonics = model.params.nhar;
        for (const llsm::Frame &frame : model.frames) {
            if (maxHarmonics < frame.nhar)
                maxHarmonics = frame.nhar;
        }
        model.params.nhar = maxHarmonics;
    }

}
