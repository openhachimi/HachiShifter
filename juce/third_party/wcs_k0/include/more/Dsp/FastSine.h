#pragma once

#include <cmath>

namespace more::dsp {

    inline constexpr double kTwoPi = 6.283185307179586;

    inline float wrapPi(float x) noexcept {
        const double turns = std::round(static_cast<double>(x) / kTwoPi);
        return static_cast<float>(static_cast<double>(x) - kTwoPi * turns);
    }

    inline float sinReduced(float x) noexcept {

        const float s = x * 1.27323949F - (x * 0.405284733F) * std::fabs(x);
        const float s2 = s * s;

        const float a = (x >= 0.0f) ? -0.00322259008F : 0.00322259008F;
        const float b = (x >= 0.0f) ? 0.0151249412F : -0.0151249412F;
        const float c = (x >= 0.0f) ? 0.203639373F : -0.203639373F;

        return s * 0.784444869F + ((a * s2 + b) * s2 + c) * s2;
    }

    inline double sinReducedExt(double x) noexcept {
        const double s = x * 1.27323949F - (x * 0.405284733F) * std::fabs(x);
        const double s2 = s * s;
        const double a = (x >= 0.0) ? -0.00322259008F : 0.00322259008F;
        const double b = (x >= 0.0) ? 0.0151249412F : -0.0151249412F;
        const double c = (x >= 0.0) ? 0.203639373F : -0.203639373F;
        return s * 0.784444869F + ((a * s2 + b) * s2 + c) * s2;
    }

    inline double sinExt(double x) noexcept {
        const double sign = (x >= 0.0) ? 0.5 : -0.5;
        const double turns = std::trunc(x * 0.159154937F);
        const double w = (turns + sign) * 6.28318548F - x;
        return sinReducedExt(w);
    }

    inline double cosShiftedExt(double x) noexcept {
        const double u = x + 1.570796371F;
        const double turns = std::trunc(u * 0.159154937F);
        const double f = (x < -1.570796371F) ? -0.5 : 0.5;
        const double w = (turns + f) * 6.28318548F - u;
        return sinReducedExt(w);
    }

    inline float fastCosShifted(float x) noexcept {
        constexpr float kHalfPi = 1.570796371f;
        constexpr float kInvTwoPi = 0.1591549367f;
        constexpr float kNegHalfPi = -1.570796371f;
        constexpr float kTwoPiF = 6.283185482f;
        constexpr float kHalf = 0.5f;
        constexpr float kNegHalf = -0.5f;

        const float u = x + kHalfPi;
        const float n = static_cast<float>(static_cast<int>(u * kInvTwoPi));
        const float f = (x < kNegHalfPi) ? kNegHalf : kHalf;
        const float t = (n + f) * kTwoPiF - u;

        return sinReduced(t);
    }

    inline float fastSin(float x) noexcept {

        return sinReduced(wrapPi(x));
    }

    inline float sineApprox(float x) noexcept {
        const float sign = (x >= 0.0F) ? 0.5F : -0.5F;
        const float turns = static_cast<float>(static_cast<int>(0.159154937F * x));
        const float w = (turns + sign) * 6.28318548F - x;

        const float y = 1.27323949F * w - 0.405284733F * std::fabs(w) * w;
        const float sy = (y >= 0.0F) ? 1.0F : -1.0F;
        const float ay = std::fabs(y);
        const float y2 = ay * ay;
        return sy * (0.784444869F * ay + 0.20363937F * y2 +
                     (0.01512494F - 0.00322259F * y2) * y2 * y2);
    }

}
