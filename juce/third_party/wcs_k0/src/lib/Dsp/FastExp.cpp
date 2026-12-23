#include <more/Dsp/FastExp.h>

#include <cmath>
#include <cstdint>
#include <cstring>

namespace more::dsp {

    float fastPow2(float log2Value) {
        constexpr double kPoly0 = 121.2740575;
        constexpr double kPoly1 = 27.7280233;
        constexpr double kPoly2 = 4.84252568;
        constexpr double kPoly3 = 1.49012907;
        constexpr double kFixScale = 8388608.0;
        constexpr float kExpFloor = -126.0F;

        const float offset = (log2Value < 0.0F) ? 1.0F : 0.0F;
        const float clip = (log2Value < kExpFloor) ? kExpFloor : log2Value;
        const int whole = static_cast<int>(clip);
        const float fraction = clip - static_cast<float>(whole) + offset;

        const double scaled = (static_cast<double>(clip) + kPoly0 + kPoly1 / (kPoly2 - fraction) -
                               kPoly3 * static_cast<double>(fraction)) *
                              kFixScale;
        const auto bits = static_cast<std::uint32_t>(static_cast<std::int64_t>(scaled));
        float value = 0.0F;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    long double expandLogValue(float logValue) {
        constexpr long double kLog2E = 1.4426950408889634L;
        const long double scaled = static_cast<long double>(logValue) * kLog2E;
        const long double whole = std::nearbyint(scaled);
        return std::ldexp(std::exp2(scaled - whole), static_cast<int>(whole));
    }

}
