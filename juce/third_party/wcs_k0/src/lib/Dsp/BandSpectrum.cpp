#include <more/Dsp/BandSpectrum.h>

#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstddef>
#include <cstdint>

namespace more::dsp {

    namespace {

        float fastCos(float arg) {
            constexpr float kHalfPi = 1.5707963705062866F;
            constexpr float kInvTwoPi = 0.15915493667125702F;
            constexpr float kNegHalfPi = -1.5707963705062866F;
            constexpr float kTwoPi = 6.2831854820251465F;
            constexpr float kFourOverPi = 1.2732394933700562F;
            constexpr float kFourOverPiSq = 0.40528473258018494F;
            constexpr float kA = 0.7844448685646057F;

            float x = arg + kHalfPi;
            const float bias = (arg >= kNegHalfPi) ? 0.5F : -0.5F;

            x = (static_cast<float>(static_cast<int>(kInvTwoPi * x)) + bias) * kTwoPi - x;

            const std::uint32_t sign = std::bit_cast<std::uint32_t>(x) & 0x80000000U;
            const float y = kFourOverPi * x - x * kFourOverPiSq * std::fabs(x);
            const float y2 = y * y;
            const float d = std::bit_cast<float>(sign ^ 0xBB533217U);
            const float e = std::bit_cast<float>(sign | 0x3C77CE9AU);
            const float f = std::bit_cast<float>(sign | 0x3E5086D7U);
            return y * kA + ((d * y2 + e) * y2 + f) * y2;
        }
    }

    std::vector<float> windowBank(const float *amplitudes, int amplitudeCount, int length,
                                  float scale) {
        std::vector<float> out;
        if (amplitudes == nullptr || amplitudeCount <= 0 || length <= 0) {
            return out;
        }
        out.assign(static_cast<std::size_t>(length), 0.0F);
        const int half = length / 2;

        for (int w = 0; w < 4 && w < amplitudeCount; ++w) {
            const float amplitude = amplitudes[w];
            if (!(amplitude > 0.0F)) {
                break;
            }
            for (int i = -half; i < length - half; ++i) {
                const float angle = static_cast<float>(i) * static_cast<float>(w) * scale;
                const std::size_t at = static_cast<std::size_t>(half + i);
                out[at] = fastCos(angle) * amplitude + out[at];
            }
        }

        float sum = 0.0F;
        for (float value : out) {
            sum += value;
        }
        if (sum != 0.0F) {
            const float inverse = 1.0F / sum;
            for (float &value : out) {
                value *= inverse;
            }
        }
        return out;
    }

    std::vector<float> allocTwiddleTable(int count, float step) {
        std::vector<float> table;
        if (count <= 0) {
            return table;
        }
        table.assign(static_cast<std::size_t>(count) * 2, 0.0F);

        const long double c = std::cos(static_cast<long double>(step));
        const long double s = std::sin(static_cast<long double>(step));
        const long double twoC = c + c;
        table[0] = 1.0F;
        table[1] = 0.0F;
        if (count == 1) {
            return table;
        }
        table[2] = static_cast<float>(c);
        table[3] = static_cast<float>(s);
        long double previousReal = 1.0L;
        long double previousImag = 0.0L;
        long double currentReal = c;
        long double currentImag = s;
        for (int k = 2; k < count; ++k) {
            const long double nextReal = twoC * currentReal - previousReal;
            const long double nextImag = twoC * currentImag - previousImag;
            table[static_cast<std::size_t>(k) * 2] = static_cast<float>(nextReal);
            table[static_cast<std::size_t>(k) * 2 + 1] = static_cast<float>(nextImag);
            previousReal = currentReal;
            previousImag = currentImag;
            currentReal = nextReal;
            currentImag = nextImag;
        }
        return table;
    }

}
