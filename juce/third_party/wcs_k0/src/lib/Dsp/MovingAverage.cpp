#include <more/Dsp/MovingAverage.h>

#include <cmath>
#include <cstdlib>

namespace more::dsp {

    std::vector<float> movingAverage(const float *srcTable, int tableLength, float radius) {
        if (tableLength <= 0 || srcTable == nullptr)
            return {};

        const int half = static_cast<int>(radius);

        if (half < 0) {
            return std::vector<float>(static_cast<std::size_t>(tableLength), 0.0f);
        }

        const int warpCount = tableLength + half * 2;

        std::vector<float> prefix(static_cast<std::size_t>(warpCount), 0.0f);
        const float first = srcTable[0];

        long double running = first;
        prefix[0] = static_cast<float>(running);
        for (int k = 1; k <= half; ++k) {
            running += first;
            prefix[static_cast<std::size_t>(k)] = static_cast<float>(running);
        }

        running = prefix[static_cast<std::size_t>(half)];
        for (int i = 1; i < tableLength; ++i) {
            running += srcTable[i];
            prefix[static_cast<std::size_t>(half + i)] = static_cast<float>(running);
        }
        const float last = srcTable[tableLength - 1];
        const int tailStart = warpCount - half;
        running = prefix[static_cast<std::size_t>(tailStart - 1)];
        for (int k = 0; k < half; ++k) {
            running += last;
            prefix[static_cast<std::size_t>(tailStart + k)] = static_cast<float>(running);
        }

        const long double scale = 0.5L / static_cast<long double>(radius);

        const long double warpRatio =
            static_cast<long double>(warpCount) /
            (static_cast<long double>(tableLength) + static_cast<long double>(half) +
             static_cast<long double>(radius));
        const auto warpPosition = [warpRatio, radius](float value) {
            const long double shifted =
                static_cast<long double>(value) + static_cast<long double>(radius);
            return shifted * warpRatio;
        };
        const auto samplePrefix = [&prefix, warpCount](double position) -> double {
            if (!(position > 0.0)) {
                return static_cast<double>(prefix[0]);
            }
            if (position >= static_cast<double>(warpCount - 1)) {
                return static_cast<double>(prefix[static_cast<std::size_t>(warpCount - 1)]);
            }
            const std::size_t index = static_cast<std::size_t>(position);
            const double fraction = position - static_cast<double>(index);
            return static_cast<double>(prefix[index]) +
                   (static_cast<double>(prefix[index + 1]) - static_cast<double>(prefix[index])) *
                       fraction;
        };

        std::vector<float> out(static_cast<std::size_t>(tableLength), 0.0f);
        for (int i = 0; i < tableLength; ++i) {

            const float queryHi = static_cast<float>(i) + radius;
            const float queryLo = static_cast<float>(i) - radius;
            const float sampleHi = static_cast<float>(samplePrefix(warpPosition(queryHi)));
            const float sampleLo = static_cast<float>(samplePrefix(warpPosition(queryLo)));
            out[static_cast<std::size_t>(i)] = static_cast<float>(
                (static_cast<long double>(sampleHi) - static_cast<long double>(sampleLo)) * scale);
        }
        return out;
    }

    std::vector<float> movingAverage(const std::vector<float> &src, float radius) {
        return movingAverage(src.data(), static_cast<int>(src.size()), radius);
    }

}
