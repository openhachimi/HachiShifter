#include <more/WaveAnalysis/Lvl0Analysis.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <cstdint>

#include <more/Dsp/AdditiveSynth.h>
#include <more/Dsp/HarmonicFit.h>
#include <more/Dsp/PulseMixer.h>
#include <more/Dsp/SpectralBands.h>

namespace more::wave_analysis {
    namespace {

        int lvl0WindowLength(int sampleRate, float windowSeconds) {
            if (sampleRate < 1 || !(windowSeconds > 0.0F))
                return 0;
            const double target = static_cast<double>(sampleRate) *
                                  static_cast<double>(windowSeconds);
            const double lg = std::ceil(std::log2(target));
            const double w = std::exp2(lg);
            return static_cast<int>(std::llround(w));
        }

    }

    Lvl0Result lvl0Analysis(const float *audio, int sampleCount, int sampleRate,
                            const std::vector<float> &f0Track, const Lvl0Settings &settings) {
        Lvl0Result result;
        if (audio == nullptr || sampleCount <= 0 || sampleRate < 1 || settings.hop < 1)
            return result;

        const int hop = settings.hop;
        const int frameCount = static_cast<int>(f0Track.size());
        if (frameCount <= 0)
            return result;

        result.windowLength = lvl0WindowLength(sampleRate, settings.windowSeconds);
        if (result.windowLength < 4)
            return result;
        result.bins = result.windowLength / 2 + 1;

        std::vector<int> offsets(static_cast<std::size_t>(frameCount));
        std::vector<int> steps(static_cast<std::size_t>(frameCount));
        for (int f = 0; f < frameCount; ++f) {
            offsets[static_cast<std::size_t>(f)] = f * hop;
            const float f0 = f0Track[static_cast<std::size_t>(f)];
            if (!(f0 > 0.0F)) {

                steps[static_cast<std::size_t>(f)] = hop * 2;
            } else {

                const double period =
                    (static_cast<double>(sampleRate) / static_cast<double>(f0)) *
                    static_cast<double>(settings.stepPeriods);
                steps[static_cast<std::size_t>(f)] =
                    2 * static_cast<int>(std::llround(period));
            }
        }

        std::vector<std::vector<float>> phase;
        const std::vector<std::vector<float>> magnitude = dsp::stftLogMagnitudeFrames(
            std::vector<float>(audio, audio + sampleCount), sampleCount, offsets, steps, 0,
            frameCount, result.windowLength, "blackman", &phase, true, true);
        if (static_cast<int>(magnitude.size()) != frameCount)
            return result;

        result.frames.resize(static_cast<std::size_t>(frameCount));
        for (int f = 0; f < frameCount; ++f) {
            Lvl0Frame &frame = result.frames[static_cast<std::size_t>(f)];
            float f0 = f0Track[static_cast<std::size_t>(f)];
            if (!(f0 > 0.0F)) {
                frame.f0 = 0.0F;
                continue;
            }

            const auto &mag = magnitude[static_cast<std::size_t>(f)];
            const auto &ph = phase[static_cast<std::size_t>(f)];

            constexpr int kRefineHarmonics = 5;
            dsp::HarmonicFit fit = dsp::fitHarmonics(mag.data(), ph.data(), result.windowLength, sampleRate,
                                           kRefineHarmonics, f0, settings.fitUpperHz);

            if (!fit.frequency.empty()) {
                double sum = 0.0;
                for (std::size_t i = 0; i < fit.frequency.size(); ++i) {
                    sum += static_cast<double>(fit.frequency[i]) /
                           static_cast<double>(i + 1);
                }
                const double mean = sum / static_cast<double>(fit.frequency.size());

                if (std::fabs(static_cast<double>(f0) - mean) > 1.0) {
                    f0 = static_cast<float>(mean);
                }
            }

            fit = dsp::fitHarmonics(mag.data(), ph.data(), result.windowLength, sampleRate,
                               settings.maxHarmonics, f0, settings.fitUpperHz);

            if (fit.frequency.empty()) {
                frame.f0 = 0.0F;
                continue;
            }

            frame.f0 = f0;
            frame.frequency = fit.frequency;
            frame.amplitude = fit.amplitude;
            frame.phase = fit.phase;
        }

        const int segment = hop * 2;
        std::vector<float> hannWindow(static_cast<std::size_t>(segment));

        for (int i = 0; i < segment; ++i) {
            const double t = 6.28318530717958647692 * static_cast<double>(i) /
                             static_cast<double>(segment - 1);
            hannWindow[static_cast<std::size_t>(i)] = static_cast<float>((1.0 - std::cos(t)) * 0.5);
        }

        std::vector<float> recon(static_cast<std::size_t>(hop + sampleCount), 0.0F);
        for (int f = 0; f < frameCount; ++f) {
            const Lvl0Frame &frame = result.frames[static_cast<std::size_t>(f)];
            if (frame.frequency.empty())
                continue;

            const std::vector<float> seg = dsp::additiveSynth(
                frame.frequency.data(), frame.amplitude.data(), frame.phase.data(),
                frame.frequency.size(), sampleRate, static_cast<std::size_t>(segment));
            for (int i = 0; i < segment; ++i) {
                const int idx = i + f * hop - segment / 2;

                if (idx > 0) {
                    recon[static_cast<std::size_t>(idx)] +=
                        hannWindow[static_cast<std::size_t>(i)] *
                        seg[static_cast<std::size_t>(i)];
                }
            }
        }

        result.residual.resize(static_cast<std::size_t>(sampleCount));
        for (int i = 0; i < sampleCount; ++i) {
            result.residual[static_cast<std::size_t>(i)] =
                audio[i] - recon[static_cast<std::size_t>(i)];
        }

        if (settings.mixPulses != 0) {

            std::vector<float> mixingAudio(audio, audio + sampleCount);
            dsp::mixPulseWeights(hop, mixingAudio.data(), sampleCount,
                                 static_cast<float>(sampleRate), f0Track.data(), frameCount);
        }

        return result;
    }

}
