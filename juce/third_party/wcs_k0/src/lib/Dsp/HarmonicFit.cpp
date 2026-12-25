#include <more/Dsp/HarmonicFit.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

#include <more/Dsp/FreqAxis.h>

namespace more::dsp {
    namespace {

        float leftValley(const float *spec, int bin) {
            float value = spec[bin];
            const int limit = std::max(0, bin - 100);
            while (bin > limit && spec[bin - 1] <= spec[bin]) {
                --bin;
                value = spec[bin];
            }
            return value;
        }

        float rightValley(int sampleCount, const float *spec, int bin) {
            float value = spec[bin];
            const int limit = std::min(sampleCount, bin + 100);
            while (bin < limit - 1 && spec[bin + 1] <= spec[bin]) {
                ++bin;
                value = spec[bin];
            }
            return value;
        }

        float prominenceMinimum(float a, float b) {
            if (b >= a)
                return a;
            if (std::isnan(b))
                return a;
            return b;
        }

        constexpr double kTooManyPeaksThresholdScale = 1.02;

        int scanPeaks(int sampleCount, const float *spec, int loBin, int binHi, double threshold,
                      int maxPeaks, float *outBins, int outCapacity) {

            double limit = threshold;
            for (;;) {
                int count = 0;
                bool overflowed = false;
                for (int bin = loBin; bin <= binHi; ++bin) {
                    const float value = spec[bin];

                    if (!(spec[bin - 1] <= value && spec[bin + 1] < value))
                        continue;
                    const float left = leftValley(spec, bin);
                    const float right = rightValley(sampleCount, spec, bin);
                    const float quality = prominenceMinimum(value - left, value - right);
                    if (!(static_cast<double>(quality) > limit))
                        continue;
                    if (count == maxPeaks) {
                        overflowed = true;
                        break;
                    }
                    if (count < outCapacity)
                        outBins[count] = static_cast<float>(bin);
                    ++count;
                }
                if (!overflowed)
                    return count;
                limit *= kTooManyPeaksThresholdScale;
                if (limit > 1e30)
                    return count;
            }
        }

    }

    int findPeakBin(const float *spec, int loBin, int hiBin, float scale) {
        if (spec == nullptr || loBin < 1 || hiBin < loBin)
            return loBin;
        float best = spec[loBin] * scale;
        int bestBin = loBin;
        for (int bin = loBin; bin <= hiBin; ++bin) {
            const float value = spec[bin] * scale;
            if (spec[bin - 1] * scale < value && spec[bin + 1] * scale < value && best < value) {
                bestBin = bin;
                best = value;
            }
        }
        return bestBin;
    }

    int findNearestIndex(const float *candidates, int count, float target) {
        if (candidates == nullptr || count < 1)
            return 0;
        float best = std::fabs(candidates[0] - target);
        int index = 0;
        for (int i = 0; i < count; ++i) {
            const float distance = std::fabs(candidates[i] - target);

            if (distance < best) {
                best = distance;
                index = i;
            }
        }
        return index;
    }

    int findPeakCandidates(int sampleCount, const float *spec, int loBin, int binHi,
                           float threshold, int maxPeaks, float *outBins, int outCapacity) {
        if (spec == nullptr || outBins == nullptr || outCapacity < 1)
            return 0;
        if (loBin < 1)
            loBin = 1;
        if (binHi > sampleCount - 2)
            binHi = sampleCount - 2;
        if (binHi < loBin)
            return 0;
        return scanPeaks(sampleCount, spec, loBin, binHi, static_cast<double>(threshold), maxPeaks,
                         outBins, outCapacity);
    }

    HarmonicFit fitHarmonics(const float *spectrum, const float *phaseSource, int fftSize,
                             int sampleRate, int maxHarmonics, float f0Hz, float highestHz) {
        HarmonicFit out;
        if (spectrum == nullptr || phaseSource == nullptr || fftSize < 4 || sampleRate < 1 ||
            maxHarmonics < 1) {
            return out;
        }

        constexpr float kMinF0 = 10.0F;
        if (f0Hz < kMinF0)
            return out;

        const double kHalfWidth = 0.30000001192092896;
        const int binLimit = fftSize / 2;

        const double binsPerHz = static_cast<double>(fftSize) / static_cast<double>(sampleRate);
        const double nyquist = static_cast<double>(sampleRate) * 0.5;

        std::vector<float> candidates(64, 0.0F);
        constexpr int kMaxPeaks = 20;

        out.frequency.reserve(static_cast<std::size_t>(maxHarmonics));
        out.amplitude.reserve(static_cast<std::size_t>(maxHarmonics));
        out.phase.reserve(static_cast<std::size_t>(maxHarmonics));

        for (int i = 1; i <= maxHarmonics; ++i) {
            const double harmonicHz = static_cast<double>(f0Hz) * static_cast<double>(i);

            if (highestHz < harmonicHz || nyquist < harmonicHz)
                break;

            int loBin = static_cast<int>(std::llround(
                binsPerHz * (static_cast<double>(f0Hz) * (static_cast<double>(i) - kHalfWidth))));
            int hiBin = static_cast<int>(std::llround(
                binsPerHz * (static_cast<double>(f0Hz) * (static_cast<double>(i) + kHalfWidth))));
            if (loBin < 1)
                loBin = 1;
            if (hiBin > binLimit)
                hiBin = binLimit;
            if (hiBin < loBin)
                break;

            const int count =
                findPeakCandidates(binLimit + 1, spectrum, loBin, hiBin, 0.0F, kMaxPeaks,
                                   candidates.data(), static_cast<int>(candidates.size()));
            int bin = 0;
            if (count < 1) {
                bin = findPeakBin(spectrum, loBin, hiBin, 1.0F);
            } else {

                const int index = findNearestIndex(candidates.data(), count,
                                                   static_cast<float>(harmonicHz * binsPerHz));
                bin = static_cast<int>(
                    std::llround(static_cast<double>(candidates[static_cast<std::size_t>(index)])));
            }
            if (bin < 1 || bin + 1 >= binLimit + 1)
                break;

            float peakPosition = 0.0F;
            double peakValue = 0.0;
            more::dsp::parabolaVertexOffset(spectrum, bin, &peakPosition, &peakValue);

            out.frequency.push_back(
                static_cast<float>(static_cast<double>(peakPosition) / binsPerHz));
            float amplitude = static_cast<float>(std::exp(peakValue));

            if (!(std::fabs(amplitude) >= std::numeric_limits<float>::min()))
                amplitude = 0.0F;
            out.amplitude.push_back(amplitude);

            const int base = static_cast<int>(peakPosition);
            const double fraction =
                static_cast<double>(peakPosition) - std::floor(static_cast<double>(peakPosition));
            const float p0 = phaseSource[base];
            const float p1 = phaseSource[base + 1];
            out.phase.push_back(
                static_cast<float>(static_cast<double>(p0) +
                                   (static_cast<double>(p1) - static_cast<double>(p0)) * fraction));
        }
        return out;
    }

}
