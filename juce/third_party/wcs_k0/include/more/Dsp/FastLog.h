#pragma once

#include <cstdint>
#include <cstring>

namespace more::dsp {

    inline double fastLn32Extended(float x) noexcept {
        constexpr double kTwoPowNeg23 = 1.1920928955078125e-07;
        constexpr double kLinear = 1.4980303049087524;
        constexpr double kDivisorAdd = 0.35208871960639954;
        constexpr double kDivisor = 1.7258800268173218;
        constexpr double kBias = 124.22551727294922;
        constexpr double kLn2 = 0.6931471824645996;

        std::uint32_t bits = 0;
        std::memcpy(&bits, &x, sizeof(bits));
        const std::uint32_t mantissaBits = (bits & 0x7fffffu) | 0x3f000000u;
        float mantissa = 0.0F;
        std::memcpy(&mantissa, &mantissaBits, sizeof(mantissa));

        const double k = static_cast<double>(bits) * kTwoPowNeg23;

        const double value = (k - kLinear * static_cast<double>(mantissa)) -
                             kDivisor / (static_cast<double>(mantissa) + kDivisorAdd) - kBias;
        return kLn2 * value;
    }

    inline float fastLn32(float x) noexcept {
        return static_cast<float>(fastLn32Extended(x));
    }

    inline float fastLn(float x) noexcept {

        constexpr double kExponentBias = 124.225515;
        constexpr double kMantissaLinear = 1.498030302;
        constexpr double kMantissaDivisorAdd = 0.3520887068;
        constexpr double kMantissaDivisor = 1.72587999;
        constexpr double kLn2 = 0.69314718;

        constexpr float kTwoPowNeg23 = 1.192092896e-07F;

        std::uint32_t bits = 0;

        std::memcpy(&bits, &x, sizeof(bits));

        const std::uint32_t mantissaBits = (bits & 0x7fffffu) | 0x3f000000u;
        float m = 0.0F;

        std::memcpy(&m, &mantissaBits, sizeof(m));

        const double k = static_cast<double>(bits) * static_cast<double>(kTwoPowNeg23);

        const double value = (k - kExponentBias) - kMantissaLinear * static_cast<double>(m) -
                             kMantissaDivisor / (kMantissaDivisorAdd + static_cast<double>(m));
        return static_cast<float>(kLn2 * value);
    }

}
