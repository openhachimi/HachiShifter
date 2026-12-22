#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hachi::backend
{
// Only the positions of these short overlapping grains follow the time warp.
// Within a grain play at the source's natural rate. All channels use the same
// offsets and weights, including on the legacy MLD5 48 kHz output grid.
template<class Map, class Gate, class Read, class Mix>
void mixMldUnvoiced(const juce::AudioBuffer<float>& pcm, double sourceRate, double rate,
                    int count, const Map& mapped, const Gate& wetAt, const Read& read,
                    const Mix& mix, bool includeWet = false)
{
    const int channels = pcm.getNumChannels();
    const double step = sourceRate / rate;
    const auto source = [&](int i) { return mapped(double(i) / rate) * sourceRate; };
    const auto direct = [&](int i, float gate)
    {
        const double p = source(i);
        for (int ch = 0; ch < channels; ++ch) mix(ch, i, read(ch, p), gate);
    };
    for (int start = 0; start < count;)
    {
        const float gate = wetAt(start);
        if (gate >= 1.f)
        {
            if (includeWet) direct(start, gate);
            ++start;
            continue;
        }
        int end = start + 1;
        while (end < count && wetAt(end) < 1.f) ++end;
        const double lo = source(start), hi = source(end);
        // Each centre needs room for the overlaps on either side. Short
        // consonants use shorter grains, never a window from the next vowel.
        const int hop = std::max(1, int(std::min(.008 * rate, (hi - lo) / (2 * step))));
        int channel = 0;
        if (channels > 1)
        {
            const int a = int(std::clamp(lo, 0., double(pcm.getNumSamples())));
            const int b = int(std::clamp(hi, 0., double(pcm.getNumSamples())));
            for (int c = 1; b > a && c < channels; ++c)
                if (pcm.getRMSLevel(c, a, b-a) > pcm.getRMSLevel(channel, a, b-a)) channel = c;
        }
        // Divide evenly so the last fade never collapses to a few samples.
        const int blocks = 1 + (end - start - 1) / hop;
        const auto boundary = [&](int k) { return start + int(std::int64_t(k)*(end-start)/blocks); };
        double left = lo;
        for (int block = 0; block < blocks; ++block)
        {
            const int i = boundary(block);
            const int n = boundary(block+1) - i;
            const int next = block+1 < blocks ? boundary(block+2) - i-n : 0;
            const double anchor = source(i+n);
            // Do not quantise or crossfade a 1:1 clock (or a pure offset).
            if (std::abs(anchor - left - n * step) < 1.e-6
                && std::abs(source(i+n/2) - left - (n/2) * step) < 1.e-6)
            {
                for (int j = i; j < i+n; ++j) direct(j, wetAt(j));
                left = anchor;
                continue;
            }
            const double low = lo + n * step;
            const double high = hi - next * step;
            if (high < low)
            {
                // Less than two native samples of source material.
                for (int j = i; j < i+n; ++j) direct(j, wetAt(j));
                left = anchor;
                continue;
            }
            // A half-sample linear read attenuates frication even when the
            // source and output rates match. Move only the interior grain
            // centres to whole samples. Preserve exact endpoints and offsets.
            const double base = std::clamp(step == 1. && i+n < end ? std::round(anchor) : anchor, low, high);
            const auto correlation = [&](double first, double centre, int length, int stride)
            {
                double xy = 0., xx = 0., yy = 0.;
                for (int j = 0; j < length; j += stride)
                {
                    const double x = read(channel, first + j * step);
                    const double y = read(channel, centre + (j-length) * step);
                    xy += x*y;
                    xx += x*x;
                    yy += y*y;
                }
                return xx*yy > 1.e-22 ? xy / std::sqrt(xx*yy) : 0.;
            };
            // WSOLA search is bounded around the absolute clock so skipped
            // cycles cannot accumulate drift. Pin both ends of each run.
            double right = base;
            if (i+n < end && n > 8)
            {
                const int radius = int(std::min(.003 * sourceRate, n * step * .5));
                const int coarse = std::max(1, radius / 48);
                const int stride = std::max(1, n / 64);
                // The final centre is fixed. Align both sides of the last
                // movable grain to avoid phase cancellation at vowel entry.
                const auto scoreAt = [&](double p)
                {
                    const double score = correlation(left, p, n, stride);
                    return block+2 == blocks ? .5*(score + correlation(p, hi, next, stride)) : score;
                };
                double best = scoreAt(base);
                int offset = 0;
                const auto consider = [&](int k)
                {
                    if (base+k < low || base+k > high) return;
                    const double score = scoreAt(base+k) - .05 * std::abs(k) / std::max(1, radius);
                    if (score > best) { best = score; offset = k; }
                };
                if (best < .9999)
                {
                    for (int k = -radius; k <= radius; k += coarse) consider(k);
                    const int peak = offset;
                    for (int k = peak-coarse+1; k < peak+coarse; ++k) consider(k);
                }
                // A decimated match in hiss can be accidental. Keep its
                // true timing unless the full-band overlap also agrees.
                if (offset != 0)
                {
                    const auto candidate = base + offset;
                    const double before = correlation(left, candidate, n, 1);
                    const double score = block+2 == blocks
                        ? .5*(before + correlation(candidate, hi, next, 1)) : before;
                    if (score >= .45) right = candidate;
                }
            }
            // Matched waves need unity-sum fades, noise needs equal power.
            const double rho = std::clamp(correlation(left, right, n, 1), 0., 1.);
            for (int j = 0; j < n; ++j)
            {
                const auto t = (j+.5) / n;
                const auto b = t*t*(3.-2.*t), a = 1.-b;
                const auto norm = 1. / std::sqrt(a*a + b*b + 2.*rho*a*b);
                const auto wet = wetAt(i+j);
                for (int c = 0; c < channels; ++c)
                {
                    const auto v = a * read(c, left + j * step) + b * read(c, right + (j-n) * step);
                    mix(c, i+j, float(v * norm), wet);
                }
            }
            left = right;
        }
        start = end;
    }
}
}
