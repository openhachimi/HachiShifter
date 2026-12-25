#include <more/Dsp/FreqAxis.h>

#include <cmath>
#include <cstddef>

namespace more::dsp {

    std::vector<float> buildFrequencyAxis(int fftSize, int sampleRate) {
        const int count = fftSize / 2 + 1;
        std::vector<float> axis(static_cast<std::size_t>(count > 0 ? count : 0), 0.0f);
        if (fftSize <= 0)
            return axis;
        for (int i = 0; i < count; ++i) {

            axis[static_cast<std::size_t>(i)] =
                (static_cast<float>(sampleRate) * static_cast<float>(i)) /
                static_cast<float>(fftSize);
        }
        return axis;
    }

    void parabolaVertexOffset(const float *values, int peakIndex, float *outPosition,
                              double *outValue) {

        constexpr double kHalf = 0.5;

        const double y0 = static_cast<double>(values[peakIndex - 1]);
        const double y1 = static_cast<double>(values[peakIndex]);
        const double y2 = static_cast<double>(values[peakIndex + 1]);
        const double curv = (y0 + y2) * kHalf - y1;
        double offset = (-((y2 - y1) - curv) / curv) * kHalf;

        if (!(std::fabs(offset) < 1.0))
            offset = 0.0;

        const double rise = offset * ((y2 - y1) - curv + curv * offset);
        *outPosition = static_cast<float>(static_cast<double>(peakIndex) + offset);
        if (outValue != nullptr) {

            constexpr double kMaxVertexRise = 0.2;
            const double clamped = (rise < kMaxVertexRise) ? rise : kMaxVertexRise;
            *outValue = y1 + clamped;
        }
    }

    int argMinScaled(const float *table, int scale, int count) {

        const float scaleF = static_cast<float>(scale);
        float best = table[0] * scaleF;
        float index = 0.0f;
        for (int i = 0; i < count; ++i) {
            const float scaled = scaleF * table[i];

            if (best < scaled) {
                index = static_cast<float>(i);
                best = scaled;
            }
        }

        return static_cast<int>(index);
    }

}
