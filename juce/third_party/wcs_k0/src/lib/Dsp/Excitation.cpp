#include <more/Dsp/Excitation.h>

#include <algorithm>
#include <cmath>

namespace more::dsp {
    namespace {

        float lerpTableClamped(const std::vector<float> &axisX, const std::vector<float> &valuesY,
                               float x) {
            const int count = static_cast<int>(axisX.size());
            int lower = 0;
            for (int i = 1; i < count && axisX[static_cast<std::size_t>(i)] < x; ++i)
                lower = i;
            if (lower == count - 1 || x <= axisX[0])
                return valuesY[static_cast<std::size_t>(lower)];
            const float y0 = valuesY[static_cast<std::size_t>(lower)];
            const float y1 = valuesY[static_cast<std::size_t>(lower) + 1];
            const float x0 = axisX[static_cast<std::size_t>(lower)];
            const float x1 = axisX[static_cast<std::size_t>(lower) + 1];
            return (x1 == x0) ? y0 : y0 + (x - x0) * (y1 - y0) / (x1 - x0);
        }

    }

    std::vector<float> loopTileNoise(const float *src, int srcLength, int outLength,
                                     int fadeLength) {
        if (src == nullptr || srcLength <= 0 || outLength <= 0)
            return std::vector<float>(static_cast<std::size_t>(std::max(outLength, 0)), 0.0F);

        std::vector<float> out(static_cast<std::size_t>(outLength), 0.0F);
        const int copy = std::min(outLength, srcLength);
        for (int i = 0; i < copy; ++i)
            out[static_cast<std::size_t>(i)] = src[i];

        if (srcLength >= outLength)
            return out;
        if (fadeLength <= 0 || fadeLength > srcLength)
            fadeLength = std::min(srcLength, 1);

        int written = srcLength;
        for (;;) {
            for (int i = 0; i < fadeLength; ++i) {
                const int at = written - fadeLength + i;
                if (at < 0 || at >= outLength)
                    continue;
                const float w = static_cast<float>(i) / static_cast<float>(fadeLength);

                out[static_cast<std::size_t>(at)] =
                    (1.0F - w) * out[static_cast<std::size_t>(at)] + w * src[i];
            }
            for (int i = 0; i < srcLength - fadeLength; ++i) {
                if (outLength <= written + i)
                    return out;
                out[static_cast<std::size_t>(written + i)] = src[i + fadeLength];
            }
            written += srcLength - fadeLength;
        }
    }

    std::vector<float> takeLocalEnvelope(const float *spectrum, int spectrumLength,
                                         const int *peakIndices, const int *peakWidths,
                                         int entryCount, bool takeMax) {
        std::vector<float> out(static_cast<std::size_t>(std::max(entryCount, 0)), 0.0F);
        if (spectrum == nullptr || peakIndices == nullptr || peakWidths == nullptr ||
            spectrumLength <= 0)
            return out;

        for (int band = 0; band < entryCount; ++band) {
            const int peak = peakIndices[band];
            const int width = peakWidths[band];

            const int seed = std::clamp(peak, 0, spectrumLength - 1);
            float value = spectrum[seed];
            for (int i = 0; i < width; ++i) {
                const int at = peak - width / 2 + i;
                if (at < 0 || at >= spectrumLength)
                    continue;
                const float v = spectrum[at];
                value = takeMax ? std::max(value, v) : std::min(value, v);
            }
            out[static_cast<std::size_t>(band)] = value;
        }
        return out;
    }

    std::vector<int> buildPulsePositions(const float *perFrameAmp, int f0Count, int hopSize,
                                         int sampleCount, int sampleRate) {
        std::vector<int> positions;
        if (perFrameAmp == nullptr || f0Count <= 0 || hopSize <= 0 || sampleRate <= 0 ||
            sampleCount <= 0)
            return positions;

        positions.reserve(static_cast<std::size_t>(sampleCount / std::max(1, sampleRate / 50)));
        const double total = static_cast<double>(sampleCount) / static_cast<double>(sampleRate);

        float t = 0.0F;
        while (static_cast<double>(t) < total) {
            const double pos = static_cast<double>(t) * static_cast<double>(sampleRate);

            const int index = static_cast<int>(pos / static_cast<double>(hopSize));
            positions.push_back(static_cast<int>(pos));

            const int frame = std::min(index, f0Count - 1);
            const float amp = perFrameAmp[frame];
            const double step = (amp >= 50.0F) ? 1.0 / static_cast<double>(amp) : 0.02;
            t = static_cast<float>(static_cast<double>(t) + step);
        }
        return positions;
    }

    void trimBandSpacing(float *signal, const float *perFrameAmp, int sampleCount, int hop,
                         int frameCount, int sampleRate) {
        if (signal == nullptr || perFrameAmp == nullptr || sampleCount <= 0 || frameCount <= 0 ||
            sampleRate <= 0)
            return;

        const std::vector<int> grid =
            buildPulsePositions(perFrameAmp, frameCount, hop, sampleCount, sampleRate);
        if (grid.empty())
            return;

        std::vector<int> widths(grid.size(), 0);
        for (std::size_t i = 0; i < grid.size(); ++i) {
            const int frame = std::min(static_cast<int>(i), frameCount - 1);
            const float amp = std::max(100.0F, perFrameAmp[frame]);

            widths[i] = static_cast<int>((static_cast<double>(sampleRate) /
                                          static_cast<double>(amp)) *
                                         1.5);
        }

        const std::vector<float> env = takeLocalEnvelope(
            signal, sampleCount, grid.data(), widths.data(), static_cast<int>(grid.size()), false);

        std::vector<float> axis(grid.size());
        for (std::size_t i = 0; i < grid.size(); ++i)
            axis[i] = static_cast<float>(grid[i]);
        for (int i = 0; i < sampleCount; ++i)
            signal[i] -= lerpTableClamped(axis, env, static_cast<float>(i));
    }

}
