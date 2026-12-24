#include <more/Synth/SynthHarmonicSegment.h>

#include <cmath>
#include <cstddef>

#include <more/Dsp/FastSine.h>

namespace more::synth {
    namespace {

        constexpr double kTwoPiLong = 6.283185307179586232;
        constexpr float kHalf = 0.5F;
        constexpr float kNegHalf = -0.5F;
        constexpr float kHalfPi = 1.570796371F;
        constexpr float kInvTwoPi = 0.1591549367F;
        constexpr float kTwoPi = 6.283185482F;
        constexpr float kFourOverPi = 1.273239493F;
        constexpr float kFourOverPi2 = 0.4052847326F;
        constexpr float kLinear = 0.7844448686F;

        constexpr double kPi = 3.14159265358979323846;

        inline float sineAt(float phase) noexcept {
            const float n = static_cast<float>(static_cast<int>(phase * kInvTwoPi));
            const float s = (phase >= 0.0F) ? kHalf : kNegHalf;
            const float t = (n + s) * kTwoPi - phase;
            const float y = t * kFourOverPi - t * std::fabs(t) * kFourOverPi2;
            const float y2 = y * y;
            const float a = (t >= 0.0F) ? -0.00322259F : 0.00322259F;
            const float b = (t >= 0.0F) ? 0.01512494F : -0.01512494F;
            const float c = (t >= 0.0F) ? 0.2036394F : -0.2036394F;
            return y * kLinear + ((a * y2 + b) * y2 + c) * y2;
        }

    }

    void synthHarmonicSegment(std::vector<float> &out, int length, const float *ampA,
                              const float *phaseA, int nharA, const float *ampB,
                              const float *phaseB, int nharB, float f0A, float f0B,
                              int sampleRate) {
        if (length <= 0 || sampleRate <= 0)
            return;
        if (out.size() < static_cast<std::size_t>(length)) {
            out.resize(static_cast<std::size_t>(length), 0.0F);
        }

        if (!(f0A > 0.0F))
            f0A = f0B;
        if (!(f0B > 0.0F))
            f0B = f0A;

        const int harmonics = nharA > nharB ? nharA : nharB;
        const float segmentSeconds = static_cast<float>(length) / static_cast<float>(sampleRate);

        for (int h = 0; h < harmonics; ++h) {
            const float freqA = (static_cast<float>(h) + 1.0F) * f0A;
            const float freqB = (static_cast<float>(h) + 1.0F) * f0B;

            const float increment = static_cast<float>(
                kTwoPiLong *
                ((static_cast<double>(freqB) - static_cast<double>(freqA)) *
                     static_cast<double>(kHalf) +
                 static_cast<double>(freqA)) *
                static_cast<double>(segmentSeconds));

            float startAmp = 0.0F;
            float startPhase = 0.0F;
            if (h < nharA) {
                startAmp = ampA[h];
                startPhase = phaseA[h];
            }
            float endAmp = 0.0F;
            float endPhase = 0.0F;
            if (h < nharB) {
                endAmp = ampB[h];
                endPhase = phaseB[h];
            }

            if (h >= nharA)
                startPhase = endPhase - increment;
            if (h >= nharB)
                endPhase = startPhase + increment;

            const float delta = endPhase - (startPhase + increment);

            const float turns = static_cast<float>(
                std::round((static_cast<double>(delta) * static_cast<double>(kHalf)) / kPi));
            const float wrappedDelta = static_cast<float>(
                static_cast<double>(delta) -
                kPi * (static_cast<double>(turns) + static_cast<double>(turns)));

            for (int i = 0; i < length; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(length);
                const float phase =
                    (startPhase + increment + wrappedDelta - startPhase) * t + startPhase +
                    kHalfPi;
                const float envelope = (endAmp - startAmp) * t + startAmp;
                out[static_cast<std::size_t>(i)] += sineAt(phase) * envelope;
            }
        }
    }

}
