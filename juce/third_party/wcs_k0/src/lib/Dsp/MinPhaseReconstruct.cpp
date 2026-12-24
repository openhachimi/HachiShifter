#include <more/Dsp/MinPhaseReconstruct.h>

#include <cmath>
#include <cstddef>

#include <more/Dsp/ComplexFft.h>
#include <more/Dsp/TableLerp.h>

namespace more::dsp {
    namespace {

        constexpr double kLnEpsilon = 1e-10;
        constexpr float kHalf = 0.5F;
        constexpr float kMinTransform = 64.0F;
        constexpr double kTwo = 2.0;

    }

    std::vector<float> minPhaseReconstruct(const float *harmAmps, int nhar) {
        std::vector<float> phases(static_cast<std::size_t>(nhar > 0 ? nhar : 0), 0.0F);
        if (nhar <= 0 || harmAmps == nullptr)
            return phases;

        const double exponent =
            std::ceil(static_cast<double>(kTwo) + std::log2(static_cast<double>(nhar)));
        const double power = std::pow(kTwo, exponent);
        int n = (static_cast<double>(kMinTransform) <= power)
                    ? static_cast<int>(power)
                    : static_cast<int>(kMinTransform);

        std::vector<float> warpValues(static_cast<std::size_t>(nhar) + 1, 0.0F);
        std::vector<float> tableToWarp(static_cast<std::size_t>(nhar) + 1, 0.0F);
        for (int k = 0; k < nhar; ++k) {
            const double ratio =
                (static_cast<double>(k) + 1.0) / (static_cast<double>(nhar) + 1.0);
            warpValues[static_cast<std::size_t>(k) + 1] =
                static_cast<float>(static_cast<double>(n) * ratio * static_cast<double>(kHalf));
            tableToWarp[static_cast<std::size_t>(k) + 1] =
                static_cast<float>(std::log(static_cast<double>(harmAmps[k]) + kLnEpsilon));
        }

        tableToWarp[0] = tableToWarp[1];

        const int half = n / 2;

        const int count = half + 1;
        std::vector<float> binAbscissa(static_cast<std::size_t>(count), 0.0F);
        for (int i = 0; i < count; ++i) {
            binAbscissa[static_cast<std::size_t>(i)] = static_cast<float>(i);
        }

        const float valueHi = 2.0F * warpValues[static_cast<std::size_t>(nhar)] -
                              warpValues[static_cast<std::size_t>(nhar) - 1];
        std::vector<float> halfSpectrum = more::dsp::warpTableByValue(
            0.0F, valueHi, tableToWarp.data(), nhar + 1, binAbscissa.data(), count);

        std::vector<float> sequence(static_cast<std::size_t>(n), 0.0F);
        std::vector<float> cepstrum(static_cast<std::size_t>(n), 0.0F);
        std::vector<float> work(static_cast<std::size_t>(2) * static_cast<std::size_t>(n), 0.0F);

        for (int i = 0; i < count; ++i) {
            sequence[static_cast<std::size_t>(i)] = halfSpectrum[static_cast<std::size_t>(i)];
        }

        if (half == (n + 1) / 2) {
            sequence[static_cast<std::size_t>(half)] =
                sequence[static_cast<std::size_t>(half) - 1];
        }
        const int mirrorFrom = half + 1;

        for (int i = mirrorFrom; i < n; ++i) {
            sequence[static_cast<std::size_t>(i)] =
                sequence[static_cast<std::size_t>(n - i)];
        }

        more::dsp::complexFft(sequence.data(), nullptr, cepstrum.data(), nullptr, n,
                                     work.data(), 1.0F);

        for (int i = 1; i <= half; ++i) {
            cepstrum[static_cast<std::size_t>(i)] =
                cepstrum[static_cast<std::size_t>(i)] + cepstrum[static_cast<std::size_t>(i)];
        }

        for (int i = half + 2; i < n; ++i) {
            cepstrum[static_cast<std::size_t>(i)] = 0.0F;
        }

        more::dsp::complexFft(cepstrum.data(), nullptr, nullptr, sequence.data(), n,
                                     work.data(), -1.0F);

        std::vector<float> resampled = more::dsp::warpTableByValue(
            0.0F, static_cast<float>(count), sequence.data(), count, warpValues.data(), nhar + 1);

        for (int k = 1; k < nhar; ++k) {
            resampled[static_cast<std::size_t>(k) - 1] =
                resampled[static_cast<std::size_t>(k)];
        }
        for (int k = 0; k < nhar; ++k) {
            phases[static_cast<std::size_t>(k)] = resampled[static_cast<std::size_t>(k)];
        }
        return phases;
    }

}
