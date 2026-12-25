#include <more/Dsp/TableLerp.h>

#include <cmath>
#include <cstddef>

namespace more::dsp {

    std::vector<float> lerpTable(const float *axisX, const float *valuesY, int pointCount,
                                 const float *queryX, int queryCount) {
        if (queryCount <= 0)
            return {};
        std::vector<float> out(static_cast<std::size_t>(queryCount), 0.0f);
        if (pointCount <= 0 || axisX == nullptr || valuesY == nullptr)
            return out;

        int seg = 0;
        int cursor = 1;

        for (int k = 0; k < queryCount; ++k) {
            const float q = queryX[k];

            if (k > 0 && q < queryX[k - 1]) {
                seg = 0;
                cursor = 1;
            }

            int probe = cursor;
            while (probe < pointCount && axisX[probe] < q) {
                seg = probe;
                probe = probe + 1;
            }
            cursor = probe;

            if (seg == pointCount - 1 || q <= axisX[0]) {
                out[static_cast<std::size_t>(k)] = valuesY[seg];
            } else {

                const int hi = (cursor < pointCount) ? cursor : pointCount - 1;

                const long double y0 = static_cast<long double>(valuesY[seg]);
                const long double y1 = static_cast<long double>(valuesY[hi]);
                const long double x0 = static_cast<long double>(axisX[seg]);
                const long double x1 = static_cast<long double>(axisX[hi]);
                out[static_cast<std::size_t>(k)] =
                    static_cast<float>(y0 + ((static_cast<long double>(q) - x0) * (y1 - y0)) /
                                                (x1 - x0));
            }
        }
        return out;
    }

    std::vector<float> warpTableByValue(float valueLo, float valueHi, const float *tableToWarp,
                                        int warpCount, const float *warpValues, int warpLength) {
        if (warpLength <= 0)
            return {};
        std::vector<float> out(static_cast<std::size_t>(warpLength), 0.0f);
        if (warpCount <= 0 || tableToWarp == nullptr || warpValues == nullptr)
            return out;

        constexpr double kTailSlack = 1.01;

        const int last = warpLength - 1;
        int i = 0;

        if (valueLo > warpValues[0]) {
            const float head = tableToWarp[0];
            do {
                out[static_cast<std::size_t>(i)] = head;
                i = i + 1;
                if (i >= warpLength)
                    break;
                if (valueLo <= warpValues[i])
                    break;
            } while (i < warpLength);
        }
        int lastIndex = last;

        if (i < lastIndex) {
            const double scale = static_cast<double>(warpCount) /
                                 (static_cast<double>(valueHi) - static_cast<double>(valueLo));
            const double tailPos =
                (static_cast<double>(warpValues[last]) - static_cast<double>(valueLo)) * scale;
            if (static_cast<double>(warpCount) <= tailPos + kTailSlack) {
                const float tail = tableToWarp[warpCount - 1];
                do {
                    out[static_cast<std::size_t>(lastIndex)] = tail;
                    lastIndex = lastIndex - 1;
                    if (lastIndex == i)
                        break;
                    const double pos = (static_cast<double>(warpValues[lastIndex]) -
                                        static_cast<double>(valueLo)) *
                                       scale;
                    if (!(static_cast<double>(warpCount) <= pos + kTailSlack))
                        break;
                } while (true);
            }
        } else if (lastIndex < i) {
            return out;
        }

        const double scale = static_cast<double>(warpCount) /
                             (static_cast<double>(valueHi) - static_cast<double>(valueLo));
        for (int k = i; k <= lastIndex; ++k) {
            const double pos =
                (static_cast<double>(warpValues[k]) - static_cast<double>(valueLo)) * scale;

            int ip = static_cast<int>(pos);
            if (ip < 0)
                ip = 0;
            if (ip > warpCount - 1)
                ip = warpCount - 1;
            const int next = (ip + 1 < warpCount) ? ip + 1 : warpCount - 1;
            const double frac = pos - static_cast<double>(ip);
            out[static_cast<std::size_t>(k)] = static_cast<float>(
                static_cast<double>(tableToWarp[ip]) +
                (static_cast<double>(tableToWarp[next]) - static_cast<double>(tableToWarp[ip])) *
                    frac);
        }
        return out;
    }

}
