#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <more/Dsp/BandFilter.h>
#include <more/Dsp/BandSpectrumWorker.h>
#include <more/Dsp/FastLog.h>
#include <more/Dsp/FirFilter.h>
#include <more/Dsp/FreqAxis.h>
#include <more/Dsp/FastSine.h>
#include <more/Dsp/MovingAverage.h>
#include <more/Dsp/MsvcRand.h>
#include <more/Dsp/Viterbi.h>
#include <more/Dsp/VoicingModel.h>

#include <more/Pitch/F0Candidates.h>
#include <more/Pitch/F0Track.h>
#include <more/Pitch/PitchScoreTable.h>
#include <more/Pitch/PitchScoreWorker.h>

namespace more::pitch {

    std::vector<float> periodicityEnvelope(const float *signal8k, int sampleCount, float f0Min,
                                           std::vector<float> *filtered) {
        if (signal8k == nullptr || sampleCount <= 0 || !(f0Min > 0.0F))
            return {};

        const double c = std::cos(3.14159265358979323846 * static_cast<double>(f0Min) * 0.00025);
        const double c2 = -2.0 * c;
        const double discriminant = c2 * c2 - (8.0 * c - 7.0) * 4.0;
        const float b1 = static_cast<float>(-((-c2 - std::sqrt(std::max(0.0, discriminant))) * 0.5));

        const float a[2] = {1.0F, -1.0F};
        const float b[2] = {1.0F, b1};

        std::vector<float> forward = dsp::iirFilter(a, 2, b, 2, signal8k, sampleCount);
        forward.resize(static_cast<std::size_t>(sampleCount));
        std::vector<float> reversed(forward.rbegin(), forward.rend());
        std::vector<float> backward = dsp::iirFilter(a, 2, b, 2, reversed.data(), sampleCount);
        backward.resize(static_cast<std::size_t>(sampleCount));
        std::reverse(backward.begin(), backward.end());
        if (filtered != nullptr)
            *filtered = backward;

        std::vector<float> squares(backward.size());
        for (std::size_t i = 0; i < backward.size(); ++i) {
            squares[i] = backward[i] * backward[i];
        }
        std::vector<float> smoothed = dsp::movingAverage(squares, 256.0F);
        for (float &value : smoothed) {
            value = std::sqrt(std::max(value, 0.0F));
        }

        return smoothed;
    }

    namespace {

    }

    PeriodicityFrontEnd periodicityFrontEnd(const float *signal8k, int sampleCount, float f0Min,
                                            float noiseThreshold, unsigned int seed,
                                            unsigned int *rngState) {
        PeriodicityFrontEnd out;
        out.envelope = periodicityEnvelope(signal8k, sampleCount, f0Min, &out.signal);
        if (out.envelope.empty())
            return out;

        float peak = 0.0F;
        for (const float v : out.envelope) {
            peak = std::max(peak, v);
        }

        unsigned int localState = seed;
        unsigned int &state = rngState != nullptr ? *rngState : localState;

        for (int i = 0; i < sampleCount; ++i) {
            const float env = out.envelope[static_cast<std::size_t>(i)];
            const float gap = peak * noiseThreshold - env;
            if (gap <= 0.0F)
                continue;
            const unsigned int r1 = dsp::msvcRand(&state);
            const unsigned int r2 = dsp::msvcRand(&state);

            constexpr float kInv32768 = 3.05185094e-05F;
            const float uniform = static_cast<float>(r1) * kInv32768;
            const float logUniform = uniform > 0.0F ? dsp::fastLn32(uniform) : -80.0F;
            const float phase = 6.28318548F * static_cast<float>(r2) * kInv32768;
            const float s = dsp::sineApprox(1.57079637F + phase);

            out.signal[static_cast<std::size_t>(i)] +=
                gap * s * std::sqrt(-2.0F * logUniform);
        }
        return out;
    }

}
