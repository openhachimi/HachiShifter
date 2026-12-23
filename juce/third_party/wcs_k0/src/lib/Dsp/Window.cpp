#include <more/Dsp/Window.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace more::dsp {

    namespace {

        constexpr float fromBits(std::uint32_t bits) noexcept {
            return std::bit_cast<float>(bits);
        }

        struct Coefficients {
            std::uint32_t a0;
            std::uint32_t a1;
            std::uint32_t a2;
            std::uint32_t a3;
        };

        constexpr Coefficients kHanning{0x3F000000U, 0x3F000000U, 0x00000000U, 0x00000000U};
        constexpr Coefficients kHamming{0x3F0A3D71U, 0x3EEB851FU, 0x00000000U, 0x00000000U};
        constexpr Coefficients kBlackman{0x3ED70A3DU, 0x3F000000U, 0x3DA3D70AU, 0x00000000U};

        constexpr Coefficients kBlackmanHarris{0x3ED94859U, 0x3EFEA36DU, 0x3DA050E6U, 0x00000000U};
        constexpr Coefficients kNuttall83{0x3EAD8A55U, 0x3EF6C52AU, 0x3E24EB57U, 0x3C93AD5CU};
        constexpr Coefficients kNuttall98{0x3EBA2768U, 0x3EFA7579U, 0x3E0BE0BDU, 0x3C2E5802U};

        constexpr Coefficients kRectangular{0x3F800000U, 0x00000000U, 0x00000000U, 0x00000000U};

        constexpr double kTwoPi = 6.283185307179586;
        constexpr double kHammingA0 = 0.54;
        constexpr double kHammingA1 = 0.46;
        constexpr float kHalfPi = 1.5707963705062866F;
        constexpr float kInvTwoPi = 0.15915493667125702F;
        constexpr float kNegHalfPi = -1.5707963705062866F;
        constexpr float kFoldBiasLow = -0.5F;
        constexpr float kHalf = 0.5F;
        constexpr float kTwoPiFloat = 6.2831854820251465F;
        constexpr float kFourOverPi = 1.2732394933700562F;
        constexpr float kFourOverPiSq = 0.40528473258018494F;
        constexpr float kCubic = 0.7844448685646057F;
        constexpr float kOne = 1.0F;
        constexpr double kBlackmanA2 = 0.07999999821186066;
        constexpr double kBlackmanA0 = 0.41999998688697815;
        constexpr double kBlackmanA1 = 0.5;

        constexpr float kBH0 = 0.35874998569488525F;
        constexpr float kBH1 = 0.488290011882782F;
        constexpr float kBH2 = 0.14127999544143677F;
        constexpr float kBH3 = 0.011680000461637974F;

        Coefficients select(std::string_view name) noexcept {

            if (name == "nuttall83") {
                return kNuttall83;
            }
            if (name == "nuttall98") {
                return kNuttall98;
            }
            if (name == "hanning") {
                return kHanning;
            }
            if (name == "hamming") {
                return kHamming;
            }
            if (name == "blackman") {
                return kBlackman;
            }
            if (name == "blackman-harris") {
                return kBlackmanHarris;
            }
            return kRectangular;
        }

        float cosineOfFolded(float r) noexcept {
            const std::uint32_t negative =
                std::bit_cast<std::uint32_t>(r) & static_cast<std::uint32_t>(0x80000000U);
            const float y = r * kFourOverPi - r * kFourOverPiSq * std::fabs(r);
            const float y2 = y * y;
            const float c1 = fromBits(negative ^ static_cast<std::uint32_t>(0xBB533217U));
            const float c2 = fromBits(negative | static_cast<std::uint32_t>(0x3C77CE9AU));
            const float c3 = fromBits(negative | static_cast<std::uint32_t>(0x3E5086D7U));
            return y * kCubic + ((c1 * y2 + c2) * y2 + c3) * y2;
        }

        float foldedCosine(float x) noexcept {
            const float t = x + kHalfPi;
            const float bias = (x >= kNegHalfPi) ? kHalf : kFoldBiasLow;
            const float n = static_cast<float>(static_cast<int>(kInvTwoPi * t));
            const float r = (n + bias) * kTwoPiFloat - t;
            return cosineOfFolded(r);
        }

    }

    float fastCosine(float radians) noexcept {
        return foldedCosine(radians);
    }

    void windowCosineCoefficients(std::string_view name, float out[4]) {
        const Coefficients chosen = select(name);
        out[0] = fromBits(chosen.a0);
        out[1] = fromBits(chosen.a1);
        out[2] = fromBits(chosen.a2);
        out[3] = fromBits(chosen.a3);
    }

    std::vector<float> makeWindow(std::string_view name, int length) {

        const bool hanning = (name == "hanning");
        const bool hamming = (name == "hamming");
        const bool blackman = (name == "blackman");
        const bool blackmanHarris = (name == "blackman_harris");
        if (name == "nuttall83" || name == "nuttall98") {
            throw std::invalid_argument(
                "makeWindow: nuttall83 and nuttall98 are not transcribed yet");
        }
        if (length <= 0) {
            return {};
        }
        if (!hanning && !hamming && !blackman && !blackmanHarris) {
            return std::vector<float>(static_cast<std::size_t>(length), 1.0F);
        }

        std::vector<float> window(static_cast<std::size_t>(length));
        if (blackmanHarris) {

            const float step = kOne / static_cast<float>(length);
            for (int i = 0; i < length; ++i) {
                const float index = static_cast<float>(i);
                const float c2 = foldedCosine((kTwoPiFloat * step) * index);
                const float c4 = foldedCosine(((2.0F * kTwoPiFloat) * step) * index);
                const float c6 = foldedCosine(((3.0F * kTwoPiFloat) * step) * index);
                window[static_cast<std::size_t>(i)] = (c4 * kBH2 + kBH0) - (c6 * kBH3 + c2 * kBH1);
            }
            return window;
        }
        if (blackman) {

            const double scale = 1.0 / static_cast<double>(length);
            for (int i = 0; i < length; ++i) {
                const double index = static_cast<double>(i);
                const double second = std::cos(2.0 * kTwoPi * scale * index);
                const double first = std::cos(kTwoPi * scale * index);
                window[static_cast<std::size_t>(i)] =
                    static_cast<float>((second * kBlackmanA2 + kBlackmanA0) - first * kBlackmanA1);
            }
            return window;
        }

        const float step = static_cast<float>(kTwoPi) / static_cast<float>(length - 1);
        for (int i = 0; i < length; ++i) {
            const float x = static_cast<float>(i) * step;
            const float cosine = foldedCosine(x);
            if (hanning) {

                window[static_cast<std::size_t>(i)] = (kOne - cosine) * kHalf;
            } else {

                window[static_cast<std::size_t>(i)] =
                    static_cast<float>(kHammingA0) - static_cast<float>(kHammingA1) * cosine;
            }
        }
        return window;
    }

}
