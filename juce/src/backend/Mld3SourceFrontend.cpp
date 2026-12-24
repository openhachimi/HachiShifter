// MLD5 source feature front end (04_洁净见E��_v1.1 / 02_analysis.md, v1.1).
//
// Self-contained C++17: no ONNX, no WORLD/DIO, no FCPE, no GUI dependency.
// The only JUCE use is juce::AudioFormatReader for the WAV entry point, which
// the task explicitly allows.

#include "Mld3SourceFrontend.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace hachi::backend
{
namespace
{
constexpr double kCentsOriginHz = 8.1757989156;    // 440 * 2^(-69/12)
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// ---------------------------------------------------------------------------
// Radix-2 complex FFT (forward, unnormalised). Sizes are powers of two here.
// ---------------------------------------------------------------------------
void fftInPlace(std::vector<std::complex<double>>& a, bool inverse)
{
    const auto n = a.size();
    if (n < 2) return;
    for (std::size_t i = 1, j = 0; i < n; ++i)
    {
        auto bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    const double sign = inverse ? 1.0 : -1.0;
    for (std::size_t len = 2; len <= n; len <<= 1)
    {
        const auto half = len >> 1;
        const double angle = sign * 2.0 * 3.14159265358979323846 / double(len);
        for (std::size_t i = 0; i < n; i += len)
        {
            for (std::size_t k = 0; k < half; ++k)
            {
                const auto w = std::polar(1.0, angle * double(k));
                const auto u = a[i + k];
                const auto v = a[i + k + half] * w;
                a[i + k] = u + v;
                a[i + k + half] = u - v;
            }
        }
    }
    if (inverse)
        for (auto& value : a) value /= double(n);
}

std::size_t nextPowerOfTwo(std::size_t value)
{
    std::size_t result = 1;
    while (result < value) result <<= 1;
    return result;
}

double centsOf(double hz)
{
    return 1200.0 * std::log2(hz / kCentsOriginHz);
}

// ---------------------------------------------------------------------------
// Frame grid (02 §3.1). W even, Ha integer; identical seconds at every Fs.
// ---------------------------------------------------------------------------
struct FrameGrid
{
    int length = 0;   // W
    int hop = 0;      // Ha
    int count = 0;
    double seconds = 0.0; // W / Fs
};

FrameGrid makeFrameGrid(long long samples, double sampleRate)
{
    FrameGrid grid;
    // 4096 * (Fs/44100) as an even integer.
    const double scaled = 4096.0 * sampleRate / 44100.0;
    auto length = int(std::llround(scaled * 0.5) * 2);
    if (length < 8) length = 8;
    grid.length = length;
    grid.hop = std::max(1, length / 4);
    grid.seconds = double(length) / sampleRate;
    if (samples >= length)
        grid.count = int((samples - length) / grid.hop) + 1;
    else
        grid.count = 1;
    return grid;
}

// ---------------------------------------------------------------------------
// YIN period estimate on one frame (02 §3.2).
// ---------------------------------------------------------------------------
struct FramePeriod
{
    double periodSamples = kNaN;
    double confidence = 0.0;
    double difference = 1.0; // normalised d' at the chosen tau
};

// d'(tau) for integer tau in [1, tauMax]; index 0 unused.
std::vector<double> normalisedDifference(const std::vector<double>& difference,
                                         int tauMax)
{
    std::vector<double> dPrime(std::size_t(tauMax) + 1, 1.0);
    double running = 0.0;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        running += difference[std::size_t(tau)];
        if (running <= 0.0)
            dPrime[std::size_t(tau)] = 1.0;
        else
            dPrime[std::size_t(tau)] = difference[std::size_t(tau)] * double(tau) / running;
    }
    return dPrime;
}

bool isLocalMin(const std::vector<double>& curve, int tau, int tauMin, int tauMax)
{
    if (tau <= tauMin || tau >= tauMax) return false;
    return curve[std::size_t(tau)] < curve[std::size_t(tau - 1)]
        && curve[std::size_t(tau)] <= curve[std::size_t(tau + 1)];
}

// Vertex of the parabola through (tau-1, tau, tau+1); returns {tau*, value}.
std::pair<double, double> parabolicVertex(const std::vector<double>& curve, int tau)
{
    const auto a = curve[std::size_t(tau - 1)];
    const auto b = curve[std::size_t(tau)];
    const auto c = curve[std::size_t(tau + 1)];
    const auto denominator = a - 2.0 * b + c;
    if (!std::isfinite(denominator) || std::abs(denominator) < 1e-18)
        return {double(tau), b};
    auto offset = 0.5 * (a - c) / denominator;
    offset = std::clamp(offset, -0.5, 0.5);
    const auto value = b - 0.25 * (a - c) * offset;
    return {double(tau) + offset, value};
}

FramePeriod estimateFramePeriod(const float* frame, int length, double sampleRate,
                                const Mld3SourceFrontendOptions& options)
{
    FramePeriod result;
    const int tauMin = std::max(2, int(std::ceil(sampleRate / 1200.0)));
    int tauMax = std::min(length / 4, int(std::floor(sampleRate / 60.0)));
    if (tauMax <= tauMin) return result;
    const int centre = length / 2;
    // The estimate belongs to the midpoint of the two compared windows:
    //   midpoint = start + L/2 + tau/2
    // so `start` must be c - L/2 - tau/2 for the estimate to sit on the frame
    // centre. Both the earlier "start = 0" and "start = c" variants left a
    // pitch-dependent lead of (c - start - L/2 - tau/2), which is what 02 §5.1
    // measures as a whole-frame shift. L = W - tauMax keeps the pair inside the
    // window for every tau.
    // The estimate belongs to the midpoint of the two compared windows:
    //   midpoint = start + L/2 + tau/2
    // so `start` must be c - L/2 - tau/2 for the estimate to sit on the frame
    // centre. Both the earlier "start = 0" and "start = c" variants left a
    // pitch-dependent lead of (c - start - L/2 - tau/2), which is what 02 §5.1
    // measures as a whole-frame shift. L = min(W/2, W - tauMax): W/2 is the
    // YIN default span and also satisfies the centring bound.
    const auto requested = std::max(16, int(std::lround(double(length) * options.integrationFraction)));
    const int integration = std::min(requested & ~1, (length - tauMax) & ~1);
    if (integration < 16) return result;

    std::vector<double> energyPrefix(std::size_t(length) + 1, 0.0);
    for (int i = 0; i < length; ++i)
        energyPrefix[std::size_t(i) + 1] = energyPrefix[std::size_t(i)] + double(frame[i]) * double(frame[i]);

    std::vector<double> difference(std::size_t(tauMax) + 1, 0.0);
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        const int lead = tau / 2;
        const int start = centre - integration / 2 - lead;
        if (start < 0 || start + tau + integration > length)
        {
            difference[std::size_t(tau)] = difference[std::size_t(tau - 1)];
            continue;
        }
        const auto headEnergy = energyPrefix[std::size_t(start + integration)]
                              - energyPrefix[std::size_t(start)];
        const auto tailEnergy = energyPrefix[std::size_t(start + tau + integration)]
                              - energyPrefix[std::size_t(start + tau)];
        double cross = 0.0;
        for (int j = 0; j < integration; ++j)
            cross += double(frame[start + j]) * double(frame[start + j + tau]);
        difference[std::size_t(tau)] = std::max(0.0, headEnergy + tailEnergy - 2.0 * cross);
    }
    const auto dPrime = normalisedDifference(difference, tauMax);

    // Candidate selection is DECOUPLED from theta (design decision, recorded
    // here per 04 §6 "adjustment must be recorded in the implementation").
    // Taking "the first local minimum below theta" as the primary candidate made
    // voicing depend on an absolute d' value: on the real /te/ crop the global
    // minimum sits at the correct 364.5 Hz period with d' = 0.333, so every
    // theta <= 0.25 rejected the frame while the pitch was right. Instead:
    // collect ALL local minima, apply the octave recheck, then keep the shortest
    // tau within the tie tolerance of the smallest d'. thetaMax only removes
    // clearly aperiodic minima; the voiced/unvoiced decision is a separate gate
    // (voicedMaxD) applied after the level is known.
    // A tie must be NUMERICALLY tied. 0.01 was loose enough that a real
    // submultiple (d'(P/2) = d'(P) + 0.008 on speech with strong harmonics)
    // counted as a tie and the shorter tau won, producing a measured +1233 cent
    // (one octave) bias against both references.
    constexpr double kTieTolerance = 1.0e-3;
    std::vector<int> candidates;
    for (int tau = tauMin + 1; tau < tauMax; ++tau)
        if (isLocalMin(dPrime, tau, tauMin, tauMax) && dPrime[std::size_t(tau)] <= options.thetaMax)
            candidates.push_back(tau);
    if (candidates.empty())
    {
        result.confidence = 0.0;
        result.difference = 1.0;
        return result;
    }
    // Octave recheck: local minima near 1/3, 1/2, 2 and 3 times each candidate.
    std::vector<int> octave = candidates;
    for (const auto anchor : candidates)
        for (const double factor : {1.0 / 3.0, 0.5, 2.0, 3.0})
        {
            const int centre = int(std::llround(double(anchor) * factor));
            if (centre <= tauMin + 1 || centre >= tauMax) continue;
            for (int delta = -2; delta <= 2; ++delta)
            {
                const int tau = centre + delta;
                if (tau <= tauMin || tau >= tauMax) continue;
                if (!isLocalMin(dPrime, tau, tauMin, tauMax)) continue;
                if (dPrime[std::size_t(tau)] > options.thetaMax) continue;
                octave.push_back(tau);
            }
        }
    auto minimum = dPrime[std::size_t(octave.front())];
    for (const auto tau : octave) minimum = std::min(minimum, dPrime[std::size_t(tau)]);
    int best = octave.front();
    for (const auto tau : octave)
        if (dPrime[std::size_t(tau)] <= minimum + kTieTolerance && tau < best)
            best = tau;

    const auto vertex = parabolicVertex(dPrime, best);
    result.periodSamples = std::max(2.0, vertex.first);
    result.difference = std::clamp(vertex.second, 0.0, 1.0);
    result.confidence = std::clamp(1.0 - result.difference, 0.0, 1.0);
    return result;
}

// ---------------------------------------------------------------------------
// Spectral flatness / relative level on the consonant band (02 §3.4).
// ---------------------------------------------------------------------------
struct SpectralTest
{
    double flatness = 0.0;
    double relativeLevelDb = -200.0;
};

SpectralTest spectralConsonantTest(const float* frame, int length, double sampleRate,
                                   bool& degraded)
{
    const auto nfft = nextPowerOfTwo(std::size_t(length));
    std::vector<std::complex<double>> buffer(nfft, 0.0);
    const auto hannDenominator = double(std::max(1, length - 1));
    for (int i = 0; i < length; ++i)
    {
        const auto window = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * double(i) / hannDenominator);
        buffer[std::size_t(i)] = double(frame[i]) * window;
    }
    fftInPlace(buffer, false);
    const auto bins = nfft / 2 + 1;
    const auto nyquist = sampleRate * 0.5;
    double lowHz = 2000.0;
    double highHz = std::min(8000.0, 0.95 * nyquist);
    if (highHz <= lowHz)
    {
        degraded = true;
        lowHz = 0.25 * nyquist;
        highHz = 0.95 * nyquist;
    }
    if (highHz <= lowHz) return {};

    const auto binHz = sampleRate / double(nfft);
    const auto firstBin = std::max<std::size_t>(1, std::size_t(std::ceil(lowHz / binHz)));
    const auto lastBin = std::min(bins - 1, std::size_t(std::floor(highHz / binHz)));
    if (lastBin <= firstBin) return {};

    double logSum = 0.0, magnitudeSum = 0.0, bandEnergy = 0.0, fullEnergy = 0.0;
    std::size_t count = 0;
    for (std::size_t bin = 1; bin < bins; ++bin)
    {
        const auto magnitude = std::abs(buffer[bin]);
        fullEnergy += magnitude * magnitude;
        if (bin < firstBin || bin > lastBin) continue;
        const auto floored = std::max(magnitude, 1e-20);
        logSum += std::log(floored);
        magnitudeSum += magnitude;
        bandEnergy += magnitude * magnitude;
        ++count;
    }
    SpectralTest test;
    if (count == 0 || magnitudeSum <= 0.0 || fullEnergy <= 0.0)
        return test;
    test.flatness = std::exp(logSum / double(count)) / (magnitudeSum / double(count));
    test.relativeLevelDb = 10.0 * std::log10(std::max(bandEnergy, 1e-30) / fullEnergy);
    return test;
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
double medianOf(std::vector<double> values)
{
    if (values.empty()) return 0.0;
    const auto middle = values.size() / 2;
    std::nth_element(values.begin(), values.begin() + long(middle), values.end());
    auto result = values[middle];
    if (values.size() % 2 == 0)
    {
        const auto lower = *std::max_element(values.begin(), values.begin() + long(middle));
        result = 0.5 * (result + lower);
    }
    return result;
}

long long roundToSample(double seconds, double sampleRate)
{
    return std::llround(std::max(0.0, seconds) * sampleRate);
}

// Linear interpolation over frame-centre times, holding the nearest valid value
// at the edges and bridging invalid frames by holding the previous value.
double sampleFramesAt(const std::vector<double>& centres,
                      const std::vector<double>& values,
                      double time,
                      bool holdInvalid)
{
    if (centres.empty() || values.empty()) return kNaN;
    if (time <= centres.front()) return values.front();
    if (time >= centres.back()) return values.back();
    const auto upper = std::lower_bound(centres.begin(), centres.end(), time);
    const auto index = std::size_t(upper - centres.begin());
    if (index == 0) return values.front();
    const auto left = index - 1, right = index;
    const auto leftValue = values[left], rightValue = values[right];
    const auto span = centres[right] - centres[left];
    if (!(span > 0.0)) return std::isfinite(leftValue) ? leftValue : rightValue;
    const auto fraction = (time - centres[left]) / span;
    const auto leftFinite = std::isfinite(leftValue), rightFinite = std::isfinite(rightValue);
    if (leftFinite && rightFinite)
        return leftValue + (rightValue - leftValue) * fraction;
    if (holdInvalid)
        return leftFinite ? leftValue : rightValue;
    return kNaN;
}
} // namespace

// ---------------------------------------------------------------------------
// Main analysis
// ---------------------------------------------------------------------------
Mld3SourceFrontendResult analyseMld3SourceFrontend(
    const std::vector<float>& mono,
    double sampleRate,
    const Mld3SourceFrontendOptions& options,
    const std::function<bool()>& shouldCancel)
{
    if (!(sampleRate >= 8000.0 && sampleRate <= 192000.0))
        throw std::invalid_argument("Mld3SourceFrontend requires a sample rate in 8000..192000 Hz");
    Mld3SourceFrontendResult result;
    result.sampleRate = sampleRate;
    result.durationSeconds = double(mono.size()) / sampleRate;
    result.centsOriginHz = kCentsOriginHz;
    result.controlRateHz = options.controlRateHz > 0.0 ? options.controlRateHz : sampleRate / 100.0;
    if (mono.empty())
        return result;

    const auto grid = makeFrameGrid(std::llround(mono.size()), sampleRate);
    result.frameLength = grid.length;
    result.frameHop = grid.hop;
    result.frameCount = grid.count;
    const auto length = grid.length, hop = grid.hop, count = grid.count;

    result.frameCenterSeconds.resize(std::size_t(count));
    result.framePeriodSamples.assign(std::size_t(count), kNaN);
    result.frameCents.assign(std::size_t(count), kNaN);
    result.frameConfidence.assign(std::size_t(count), 0.0);
    result.frameRms.assign(std::size_t(count), 0.0);
    result.frameDifference.assign(std::size_t(count), 1.0);
    result.frameFlatness.assign(std::size_t(count), 0.0);
    result.frameRelativeLevelDb.assign(std::size_t(count), -200.0);
    result.frameUnpitchedSpectral.assign(std::size_t(count), 0);
    result.frameUnpitched.assign(std::size_t(count), 0);
    result.frameSuspicious.assign(std::size_t(count), 0);

    std::vector<float> frame(std::size_t(length), 0.0f);
    bool degraded = false;
    for (int k = 0; k < count; ++k)
    {
        if (shouldCancel && shouldCancel()) throw std::runtime_error("Mld3SourceFrontend cancelled");
        const auto offset = std::size_t(k) * std::size_t(hop);
        std::copy(mono.begin() + std::ptrdiff_t(offset),
                  mono.begin() + std::ptrdiff_t(offset) + std::ptrdiff_t(length),
                  frame.begin());
        // Frame-centre time convention (02 §3.1, mandatory change 4).
        result.frameCenterSeconds[std::size_t(k)] =
            (double(offset) + 0.5 * double(length)) / sampleRate;

        double energy = 0.0;
        for (int i = 0; i < length; ++i) energy += double(frame[std::size_t(i)]) * double(frame[std::size_t(i)]);
        result.frameRms[std::size_t(k)] = std::sqrt(energy / double(length));

        const auto period = estimateFramePeriod(frame.data(), length, sampleRate, options);
        result.framePeriodSamples[std::size_t(k)] = period.periodSamples;
        result.frameConfidence[std::size_t(k)] = period.confidence;
        result.frameDifference[std::size_t(k)] = period.difference;
        result.framePeriodSamples[std::size_t(k)] = std::isfinite(period.periodSamples)
            ? period.periodSamples : kNaN;

        const auto spectral = spectralConsonantTest(frame.data(), length, sampleRate, degraded);
        result.frameFlatness[std::size_t(k)] = spectral.flatness;
        result.frameRelativeLevelDb[std::size_t(k)] = spectral.relativeLevelDb;
    }
    result.flatnessBandDegraded = degraded;
    result.thetaMaxUsed = options.thetaMax;
    result.integrationFractionUsed = options.integrationFraction;
    result.voicedMaxDUsed = options.voicedMaxD;
    {
        const int tauMax = std::min(length / 4, int(std::floor(sampleRate / 60.0)));
        const auto requested = std::max(16, int(std::lround(double(length) * options.integrationFraction)));
        const int effective = std::min(requested & ~1, (length - tauMax) & ~1);
        result.integrationSamplesUsed = effective;
        result.integrationMillisecondsUsed = double(effective) / sampleRate * 1000.0;
    }

    // Level and gate for the voiced decision (02 §3.4 uses level*0.02).
    {
        std::vector<double> positive;
        positive.reserve(std::size_t(count));
        for (int k = 0; k < count; ++k)
            if (result.frameRms[std::size_t(k)] > 0.0)
                positive.push_back(result.frameRms[std::size_t(k)]);
        result.level = medianOf(positive);
        result.gate = result.level * options.levelGateFraction;
    }

    // Spectral unpitched mask (02 §3.4), computed from the raw d' so that it does
    // not depend on the voicing gate below (confidence < 0.5 <=> d' > 0.5).
    for (int k = 0; k < count; ++k)
    {
        const auto index = std::size_t(k);
        const auto unpitched = result.frameFlatness[index] > options.flatnessThreshold
            && result.frameRelativeLevelDb[index] > options.relativeLevelDb
            && result.frameDifference[index] > 1.0 - options.unpitchedConfidence;
        result.frameUnpitchedSpectral[index] = unpitched ? 1 : 0;
    }

    // Voicing gate, separate from candidate selection: a periodic candidate is
    // voiced only when its own normalised difference is at or below the
    // calibrated bound, the frame carries energy, and the spectral test did not
    // already declare the frame unpitched.
    for (int k = 0; k < count; ++k)
    {
        const auto index = std::size_t(k);
        const auto periodic = std::isfinite(result.framePeriodSamples[index]);
        const auto voiced = periodic
            && result.frameDifference[index] <= options.voicedMaxD
            && result.frameRms[index] > result.gate
            && result.frameUnpitchedSpectral[index] == 0;
        if (voiced)
        {
            result.frameCents[index] = centsOf(sampleRate / result.framePeriodSamples[index]);
        }
        else
        {
            result.framePeriodSamples[index] = kNaN;
            result.frameCents[index] = kNaN;
            result.frameConfidence[index] = 0.0;
        }
    }

    // Octave suspicion: a 1.9..2.1 or 0.48..0.52 ratio marks the LATER frame
    // (02 §3.2, hard requirement).
    for (int k = 1; k < count; ++k)
    {
        const auto previous = result.framePeriodSamples[std::size_t(k - 1)];
        const auto current = result.framePeriodSamples[std::size_t(k)];
        if (!std::isfinite(previous) || !std::isfinite(current)) continue;
        const auto ratio = current / previous;
        const auto suspicious = (ratio >= 1.9 && ratio <= 2.1) || (ratio >= 0.48 && ratio <= 0.52);
        if (suspicious)
        {
            result.frameSuspicious[std::size_t(k)] = 1;
            ++result.suspiciousFrames;
        }
    }

    // Merge order (02 §3.4, v1.1 Q-02-07):
    //   closing (holes <= 1 frame) -> runs -> expand 20 ms -> clip -> merge.
    auto mask = result.frameUnpitchedSpectral;
    for (int k = 1; k + 1 < count; ++k)
        if (!mask[std::size_t(k)] && mask[std::size_t(k - 1)] && mask[std::size_t(k + 1)])
            mask[std::size_t(k)] = 1;

    const auto frameSpanSeconds = double(length) / sampleRate;
    const auto duration = result.durationSeconds;
    std::vector<Mld3SourceRange> merged;
    for (int k = 0; k < count; ++k)
    {
        if (!mask[std::size_t(k)]) continue;
        auto end = k;
        while (end + 1 < count && mask[std::size_t(end + 1)]) ++end;
        const auto rawStart = double(k) * double(hop) / sampleRate;
        const auto rawEnd = std::min(duration, double(end) * double(hop) / sampleRate + frameSpanSeconds);
        Mld3SourceRange range;
        range.startSeconds = std::max(0.0, rawStart - options.unpitchedExpandSeconds);
        range.endSeconds = std::min(duration, rawEnd + options.unpitchedExpandSeconds);
        // Integer-sample bounds (02 §5.10).
        range.startSeconds = double(roundToSample(range.startSeconds, sampleRate)) / sampleRate;
        range.endSeconds = double(roundToSample(range.endSeconds, sampleRate)) / sampleRate;
        if (range.endSeconds <= range.startSeconds) continue;
        if (!merged.empty() && range.startSeconds <= merged.back().endSeconds)
        {
            merged.back().endSeconds = std::max(merged.back().endSeconds, range.endSeconds);
            continue;
        }
        merged.push_back(range);
        k = end;
    }
    result.unvoicedRegions = merged;
    for (const auto& range : merged)
        for (int k = 0; k < count; ++k)
        {
            const auto centre = result.frameCenterSeconds[std::size_t(k)];
            if (centre >= range.startSeconds && centre < range.endSeconds)
                result.frameUnpitched[std::size_t(k)] = 1;
        }

    // -----------------------------------------------------------------
    // Note cuts (02 §3.3).
    // -----------------------------------------------------------------
    const auto totalSamples = std::llround(mono.size());
    std::vector<long long> cuts{0, totalSamples};

    // Energy break: frames below -45 dBFS lasting longer than 30 ms.
    const auto silenceFrames = options.silenceSeconds * sampleRate / double(hop);
    for (int k = 0; k < count; ++k)
    {
        const auto index = std::size_t(k);
        if (!(result.frameRms[index] > 0.0)) continue;
        const auto dbfs = 20.0 * std::log10(result.frameRms[index]);
        if (dbfs >= options.silenceDbfs) continue;
        auto end = k;
        while (end + 1 < count)
        {
            const auto next = std::size_t(end + 1);
            const auto nextDbfs = result.frameRms[next] > 0.0 ? 20.0 * std::log10(result.frameRms[next]) : -200.0;
            if (nextDbfs >= options.silenceDbfs) break;
            ++end;
        }
        if (double(end - k + 1) > silenceFrames)
        {
            cuts.push_back(std::llround(double(k) * double(hop)));
            cuts.push_back(std::min(totalSamples, std::llround(double(end) * double(hop) + double(length))));
        }
        k = end;
    }

    // Period break: adjacent frames differing by more than 300 cents.
    for (int k = 1; k < count; ++k)
    {
        const auto previous = result.frameCents[std::size_t(k - 1)];
        const auto current = result.frameCents[std::size_t(k)];
        if (!std::isfinite(previous) || !std::isfinite(current)) continue;
        if (std::abs(current - previous) <= options.periodJumpCents) continue;
        const auto middle = 0.5 * (result.frameCenterSeconds[std::size_t(k - 1)]
                                   + result.frameCenterSeconds[std::size_t(k)]);
        cuts.push_back(std::clamp<long long>(roundToSample(middle, sampleRate), 0, totalSamples));
    }

    // Cut at unpitched-region bounds so tonal notes and unpitched notes
    // partition the source instead of overlapping (01 §5.4).
    for (const auto& range : merged)
    {
        cuts.push_back(std::clamp<long long>(roundToSample(range.startSeconds, sampleRate), 0, totalSamples));
        cuts.push_back(std::clamp<long long>(roundToSample(range.endSeconds, sampleRate), 0, totalSamples));
    }

    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

    for (std::size_t c = 0; c + 1 < cuts.size(); ++c)
    {
        const auto beginSample = cuts[c], endSample = cuts[c + 1];
        if (endSample <= beginSample) continue;
        const auto beginSeconds = double(beginSample) / sampleRate;
        const auto endSeconds = double(endSample) / sampleRate;

        // Frames inside this interval, by centre.
        std::vector<std::size_t> inside;
        for (int k = 0; k < count; ++k)
        {
            const auto centre = result.frameCenterSeconds[std::size_t(k)];
            if (centre >= beginSeconds && centre < endSeconds) inside.push_back(std::size_t(k));
        }

        bool uncoveredByUnpitched = true;
        for (const auto& range : merged)
            if (beginSeconds < range.endSeconds && endSeconds > range.startSeconds)
            {
                uncoveredByUnpitched = false;
                break;
            }

        std::vector<double> voicedPeriods;
        std::vector<double> voicedConfidences;
        std::size_t suspicious = 0;
        for (const auto index : inside)
        {
            if (result.frameSuspicious[index]) ++suspicious;
            const auto period = result.framePeriodSamples[index];
            if (std::isfinite(period) && result.frameConfidence[index] > 0.0)
            {
                voicedPeriods.push_back(period);
                voicedConfidences.push_back(result.frameConfidence[index]);
            }
        }

        const bool tonal = !uncoveredByUnpitched && !voicedPeriods.empty();
        Mld3SourceNote note;
        note.kind = tonal ? Mld3SourceNoteKind::tonal : Mld3SourceNoteKind::unpitched;
        note.srcBegin = beginSample;
        note.srcEnd = endSample;
        const auto frameTotal = std::max<std::size_t>(1, inside.size());
        note.suspiciousFraction = double(suspicious) / double(frameTotal);

        if (tonal)
        {
            note.medianPeriod = medianOf(voicedPeriods);
            note.voicedConfidenceMedian = medianOf(voicedConfidences);
            note.quality = std::clamp(
                0.5 * note.voicedConfidenceMedian + 0.5 * (1.0 - note.suspiciousFraction), 0.0, 1.0);
            note.editable = note.quality >= options.editableQuality
                && note.suspiciousFraction <= options.editableSuspiciousFraction;

            // Control points strictly inside [srcBegin, srcEnd).
            const auto firstControl = std::llround(std::ceil(beginSeconds * result.controlRateHz));
            const auto lastControl = std::llround(std::floor(endSeconds * result.controlRateHz)) - 1;
            for (auto point = firstControl; point <= lastControl; ++point)
            {
                const auto time = double(point) / result.controlRateHz;
                const auto period = sampleFramesAt(result.frameCenterSeconds,
                                                   result.framePeriodSamples, time, true);
                if (!std::isfinite(period) || period <= 0.0) continue;
                note.srcCurveSeconds.push_back(time);
                note.srcCurveCents.push_back(centsOf(sampleRate / period));
            }
            if (!note.srcCurveCents.empty())
            {
                note.srcCenterCents = medianOf(note.srcCurveCents);
                for (std::size_t i = 1; i < note.srcCurveCents.size(); ++i)
                    if (std::abs(note.srcCurveCents[i] - note.srcCurveCents[i - 1]) > 100.0)
                        ++note.curveJumpsOverCents;
            }
            else
            {
                note.srcCenterCents = centsOf(sampleRate / note.medianPeriod);
            }
            // 01_note_model: a tone needs at least two periods.
            note.belowMinimumPeriods = double(endSample - beginSample) / sampleRate
                < 2.0 * note.medianPeriod / sampleRate;
            if (note.belowMinimumPeriods) note.editable = false;
            ++result.tonalNotes;
            if (note.editable) ++result.editableNotes;
        }
        result.notes.push_back(std::move(note));
    }

    // -----------------------------------------------------------------
    // Control-rate curve over the whole source (02 §3.1 / §3.5).
    // -----------------------------------------------------------------
    const auto controlCount = std::llround(std::floor(duration * result.controlRateHz)) + 1;
    result.controlSeconds.resize(std::size_t(std::max<long long>(0, controlCount)));
    result.controlPeriodSamples.resize(result.controlSeconds.size(), kNaN);
    result.controlCents.resize(result.controlSeconds.size(), kNaN);
    result.controlConfidence.resize(result.controlSeconds.size(), 0.0);
    for (std::size_t t = 0; t < result.controlSeconds.size(); ++t)
    {
        const auto time = double(t) / result.controlRateHz;
        result.controlSeconds[t] = time;
        result.controlPeriodSamples[t] = sampleFramesAt(result.frameCenterSeconds,
                                                        result.framePeriodSamples, time, false);
        result.controlConfidence[t] = sampleFramesAt(result.frameCenterSeconds,
                                                     result.frameConfidence, time, false);
        if (std::isfinite(result.controlPeriodSamples[t]) && result.controlPeriodSamples[t] > 0.0)
            result.controlCents[t] = centsOf(sampleRate / result.controlPeriodSamples[t]);
    }
    result.controlPointCount = int(result.controlSeconds.size());

    for (int k = 0; k < count; ++k)
        if (std::isfinite(result.framePeriodSamples[std::size_t(k)])
            && result.frameConfidence[std::size_t(k)] > 0.0)
            ++result.voicedFrames;

    std::vector<double> tonalQualities;
    for (const auto& note : result.notes)
        if (note.kind == Mld3SourceNoteKind::tonal)
            tonalQualities.push_back(note.quality);
    result.overallQuality = medianOf(tonalQualities);
    return result;
}

// ---------------------------------------------------------------------------
// WAV entry points
// ---------------------------------------------------------------------------
bool readMld3SourceFrontendAudio(const juce::File& file,
                                 std::vector<float>& mono,
                                 double& sampleRate,
                                 juce::String& error)
{
    mono.clear();
    sampleRate = 0.0;
    if (!file.existsAsFile())
    {
        error = "Source audio does not exist";
        return false;
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels < 1 || reader->numChannels > 2)
    {
        error = "Cannot read a mono or stereo WAV";
        return false;
    }
    sampleRate = reader->sampleRate;
    const auto frames = int(reader->lengthInSamples);
    juce::AudioBuffer<float> buffer(int(reader->numChannels), frames);
    if (!reader->read(&buffer, 0, frames, 0, true, reader->numChannels > 1))
    {
        error = "WAV read failed";
        return false;
    }
    // fold_channels(): channel mean computed in double, narrowed to float32.
    mono.resize(std::size_t(frames));
    for (int i = 0; i < frames; ++i)
    {
        double sum = 0.0;
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            sum += double(buffer.getSample(channel, i));
        mono[std::size_t(i)] = float(sum / double(buffer.getNumChannels()));
    }
    return true;
}

bool analyseMld3SourceFrontendFile(const juce::File& file,
                                   Mld3SourceFrontendResult& result,
                                   juce::String& error,
                                   const Mld3SourceFrontendOptions& options)
{
    std::vector<float> mono;
    double sampleRate = 0.0;
    if (!readMld3SourceFrontendAudio(file, mono, sampleRate, error)) return false;
    try
    {
        result = analyseMld3SourceFrontend(mono, sampleRate, options);
    }
    catch (const std::exception& failure)
    {
        error = failure.what();
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Route A: row-table reader (no detector here)
// ---------------------------------------------------------------------------
bool loadMld3SourceFrontendRows(const juce::File& rowsFile,
                               Mld3SourceFrontendResult& result,
                               juce::String& error,
                               const Mld3SourceFrontendOptions& options)
{
    result = {};
    if (!rowsFile.existsAsFile())
    {
        error = "Row table does not exist";
        return false;
    }
    juce::var document;
    if (juce::JSON::parse(rowsFile.loadFileAsString(), document).failed())
    {
        error = "Cannot parse the row table";
        return false;
    }
    const auto* root = document.getDynamicObject();
    const auto* frames = root != nullptr ? root->getProperty("frame").getArray() : nullptr;
    if (frames == nullptr || frames->isEmpty())
    {
        error = "Row table has no frames";
        return false;
    }
    result.sampleRate = double(root->getProperty("rate"));
    if (!(result.sampleRate >= 8000.0))
    {
        error = "Row table has an invalid rate";
        return false;
    }
    result.centsOriginHz = kCentsOriginHz;
    result.controlRateHz = options.controlRateHz > 0.0 ? options.controlRateHz : result.sampleRate / 100.0;
    const auto rows = frames->size();
    result.frameCount = rows;
    result.frameCenterSeconds.reserve(std::size_t(rows));
    result.framePeriodSamples.reserve(std::size_t(rows));
    result.frameCents.reserve(std::size_t(rows));
    result.frameConfidence.reserve(std::size_t(rows));
    result.frameDifference.reserve(std::size_t(rows));
    for (int i = 0; i < rows; ++i)
    {
        const auto* row = (*frames)[i].getDynamicObject();
        if (row == nullptr)
        {
            error = "Row table entry is not an object";
            return false;
        }
        const auto time = double(row->getProperty("t"));
        const auto signedValue = double(row->getProperty("signed"));
        const auto periodVar = row->getProperty("period");
        const auto voiced = bool(row->getProperty("voiced"));
        result.frameCenterSeconds.push_back(time);
        result.frameDifference.push_back(std::clamp(1.0 - std::abs(signedValue), 0.0, 1.0));
        // The producer's smoothed period exists on EVERY row, so the published
        // curve is exactly its curve. The voiced flag only decides confidence,
        // which is what the note/quality/cut machinery keys on.
        const auto period = (periodVar.isVoid() || !periodVar.isDouble()) ? kNaN : double(periodVar);
        result.framePeriodSamples.push_back(period);
        result.frameCents.push_back(std::isfinite(period) && period > 0.0
                                    ? centsOf(result.sampleRate / period) : kNaN);
        result.frameConfidence.push_back(voiced
            ? std::clamp(std::abs(signedValue), 0.0, 1.0) : 0.0);
    }
    const auto rowSeconds = result.frameCenterSeconds.size() > 1
        ? result.frameCenterSeconds[1] - result.frameCenterSeconds[0] : 1.0 / 441.0;
    result.durationSeconds = result.frameCenterSeconds.back() + rowSeconds;

    result.frameRms.assign(std::size_t(rows), 0.0);
    result.frameFlatness.assign(std::size_t(rows), 0.0);
    result.frameRelativeLevelDb.assign(std::size_t(rows), -200.0);
    result.frameUnpitchedSpectral.assign(std::size_t(rows), 0);
    result.frameUnpitched.assign(std::size_t(rows), 0);
    result.frameSuspicious.assign(std::size_t(rows), 0);

    // Unvoiced regions come straight from the producer (already merged in the
    // order required by 02 §3.4).
    if (const auto* regions = root->getProperty("unvoiced").getArray())
        for (const auto& entry : *regions)
            if (const auto* range = entry.getDynamicObject())
            {
                Mld3SourceRange out;
                out.startSeconds = double(range->getProperty("start"));
                out.endSeconds = double(range->getProperty("end"));
                if (out.endSeconds > out.startSeconds) result.unvoicedRegions.push_back(out);
            }
    for (const auto& range : result.unvoicedRegions)
        for (int i = 0; i < rows; ++i)
        {
            const auto time = result.frameCenterSeconds[std::size_t(i)];
            if (time >= range.startSeconds && time < range.endSeconds)
            {
                result.frameUnpitched[std::size_t(i)] = 1;
                result.frameUnpitchedSpectral[std::size_t(i)] = 1;
            }
        }

    // Octave suspicion and voiced bookkeeping, same rule as the analysed path.
    for (int i = 0; i < rows; ++i)
        if (result.frameConfidence[std::size_t(i)] > 0.0)
            ++result.voicedFrames;
    for (int i = 1; i < rows; ++i)
    {
        const auto previous = result.framePeriodSamples[std::size_t(i - 1)];
        const auto current = result.framePeriodSamples[std::size_t(i)];
        if (!std::isfinite(previous) || !std::isfinite(current)) continue;
        const auto ratio = current / previous;
        if ((ratio >= 1.9 && ratio <= 2.1) || (ratio >= 0.48 && ratio <= 0.52))
        {
            result.frameSuspicious[std::size_t(i)] = 1;
            ++result.suspiciousFrames;
        }
    }

    // Control points: t = k/Fc, period interpolated from the row centres.
    const auto controlCount = std::llround(std::floor(result.durationSeconds * result.controlRateHz)) + 1;
    result.controlSeconds.resize(std::size_t(std::max<long long>(0, controlCount)));
    result.controlPeriodSamples.assign(result.controlSeconds.size(), kNaN);
    result.controlCents.assign(result.controlSeconds.size(), kNaN);
    result.controlConfidence.assign(result.controlSeconds.size(), 0.0);
    for (std::size_t t = 0; t < result.controlSeconds.size(); ++t)
    {
        const auto time = double(t) / result.controlRateHz;
        result.controlSeconds[t] = time;
        result.controlPeriodSamples[t] = sampleFramesAt(result.frameCenterSeconds,
                                                        result.framePeriodSamples, time, false);
        result.controlConfidence[t] = sampleFramesAt(result.frameCenterSeconds,
                                                     result.frameConfidence, time, false);
        if (std::isfinite(result.controlPeriodSamples[t]) && result.controlPeriodSamples[t] > 0.0)
            result.controlCents[t] = centsOf(result.sampleRate / result.controlPeriodSamples[t]);
    }
    result.controlPointCount = int(result.controlSeconds.size());

    // Notes: same cut rules (energy, 300 cents, unpitched bounds) and the same
    // quality grading as the analysed path.
    const auto totalSamples = std::llround(result.durationSeconds * result.sampleRate);
    std::vector<long long> cuts{0, totalSamples};
    for (const auto& range : result.unvoicedRegions)
    {
        cuts.push_back(std::clamp<long long>(roundToSample(range.startSeconds, result.sampleRate), 0, totalSamples));
        cuts.push_back(std::clamp<long long>(roundToSample(range.endSeconds, result.sampleRate), 0, totalSamples));
    }
    for (int i = 1; i < rows; ++i)
    {
        const auto previous = result.frameCents[std::size_t(i - 1)];
        const auto current = result.frameCents[std::size_t(i)];
        if (!std::isfinite(previous) || !std::isfinite(current)) continue;
        if (std::abs(current - previous) <= options.periodJumpCents) continue;
        const auto middle = 0.5 * (result.frameCenterSeconds[std::size_t(i - 1)]
                                   + result.frameCenterSeconds[std::size_t(i)]);
        cuts.push_back(std::clamp<long long>(roundToSample(middle, result.sampleRate), 0, totalSamples));
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    for (std::size_t c = 0; c + 1 < cuts.size(); ++c)
    {
        const auto beginSample = cuts[c], endSample = cuts[c + 1];
        if (endSample <= beginSample) continue;
        const auto beginSeconds = double(beginSample) / result.sampleRate;
        const auto endSeconds = double(endSample) / result.sampleRate;
        std::vector<std::size_t> inside;
        for (int i = 0; i < rows; ++i)
        {
            const auto time = result.frameCenterSeconds[std::size_t(i)];
            if (time >= beginSeconds && time < endSeconds) inside.push_back(std::size_t(i));
        }
        bool overlapsUnpitched = false;
        for (const auto& range : result.unvoicedRegions)
            if (beginSeconds < range.endSeconds && endSeconds > range.startSeconds)
            {
                overlapsUnpitched = true;
                break;
            }
        std::vector<double> voicedPeriods, voicedConfidences;
        std::size_t suspicious = 0;
        for (const auto index : inside)
        {
            if (result.frameSuspicious[index]) ++suspicious;
            const auto period = result.framePeriodSamples[index];
            if (std::isfinite(period) && result.frameConfidence[index] > 0.0)
            {
                voicedPeriods.push_back(period);
                voicedConfidences.push_back(result.frameConfidence[index]);
            }
        }
        Mld3SourceNote note;
        const bool tonal = !overlapsUnpitched && !voicedPeriods.empty();
        note.kind = tonal ? Mld3SourceNoteKind::tonal : Mld3SourceNoteKind::unpitched;
        note.srcBegin = beginSample;
        note.srcEnd = endSample;
        note.suspiciousFraction = double(suspicious) / double(std::max<std::size_t>(1, inside.size()));
        if (tonal)
        {
            note.medianPeriod = medianOf(voicedPeriods);
            note.voicedConfidenceMedian = medianOf(voicedConfidences);
            note.quality = std::clamp(0.5 * note.voicedConfidenceMedian
                                      + 0.5 * (1.0 - note.suspiciousFraction), 0.0, 1.0);
            note.editable = note.quality >= options.editableQuality
                && note.suspiciousFraction <= options.editableSuspiciousFraction;
            const auto firstControl = std::llround(std::ceil(beginSeconds * result.controlRateHz));
            const auto lastControl = std::llround(std::floor(endSeconds * result.controlRateHz)) - 1;
            for (auto point = firstControl; point <= lastControl; ++point)
            {
                const auto time = double(point) / result.controlRateHz;
                const auto value = sampleFramesAt(result.frameCenterSeconds,
                                                  result.frameCents, time, true);
                if (!std::isfinite(value)) continue;
                note.srcCurveSeconds.push_back(time);
                note.srcCurveCents.push_back(value);
            }
            if (!note.srcCurveCents.empty()) note.srcCenterCents = medianOf(note.srcCurveCents);
            note.belowMinimumPeriods = double(endSample - beginSample) / result.sampleRate
                < 2.0 * note.medianPeriod / result.sampleRate;
            if (note.belowMinimumPeriods) note.editable = false;
            ++result.tonalNotes;
            if (note.editable) ++result.editableNotes;
        }
        result.notes.push_back(std::move(note));
    }
    std::vector<double> tonalQualities;
    for (const auto& note : result.notes)
        if (note.kind == Mld3SourceNoteKind::tonal) tonalQualities.push_back(note.quality);
    result.overallQuality = medianOf(tonalQualities);
    return true;
}

// ---------------------------------------------------------------------------
// JSON serialisation
// ---------------------------------------------------------------------------
namespace
{
juce::var numberOrNull(double value)
{
    if (!std::isfinite(value)) return {};
    return juce::var(value);
}

juce::var doublesToVar(const std::vector<double>& values)
{
    juce::Array<juce::var> array;
    for (const auto value : values) array.add(numberOrNull(value));
    return juce::var(array);
}
} // namespace

juce::var mld3SourceFrontendToVar(const Mld3SourceFrontendResult& result)
{
    auto* root = new juce::DynamicObject();
    juce::var document(root);
    root->setProperty("schema", "hachi.mld5-source-frontend.v1");
    root->setProperty("spec", "04_clean_spec_v1.1/02_analysis");
    root->setProperty("sampleRate", result.sampleRate);
    root->setProperty("durationSeconds", result.durationSeconds);
    root->setProperty("frameLength", result.frameLength);
    root->setProperty("frameHop", result.frameHop);
    root->setProperty("frameCount", result.frameCount);
    root->setProperty("controlRateHz", result.controlRateHz);
    root->setProperty("controlPointCount", result.controlPointCount);
    root->setProperty("centsOriginHz", result.centsOriginHz);
    root->setProperty("flatnessBandDegraded", result.flatnessBandDegraded);
    root->setProperty("voicedFrames", result.voicedFrames);
    root->setProperty("suspiciousFrames", result.suspiciousFrames);
    root->setProperty("tonalNotes", result.tonalNotes);
    root->setProperty("editableNotes", result.editableNotes);
    root->setProperty("overallQuality", result.overallQuality);
    root->setProperty("level", result.level);
    root->setProperty("gate", result.gate);
    root->setProperty("thetaMax", result.thetaMaxUsed);
    root->setProperty("integrationFraction", result.integrationFractionUsed);
    root->setProperty("voicedMaxD", result.voicedMaxDUsed);
    root->setProperty("integrationSamples", result.integrationSamplesUsed);
    root->setProperty("integrationMilliseconds", result.integrationMillisecondsUsed);

    juce::Array<juce::var> frames;
    for (int k = 0; k < result.frameCount; ++k)
    {
        const auto index = std::size_t(k);
        auto* frame = new juce::DynamicObject();
        juce::var item(frame);
        frame->setProperty("centerSeconds", result.frameCenterSeconds[index]);
        frame->setProperty("period", numberOrNull(result.framePeriodSamples[index]));
        frame->setProperty("cents", numberOrNull(result.frameCents[index]));
        frame->setProperty("confidence", result.frameConfidence[index]);
        frame->setProperty("rms", result.frameRms[index]);
        frame->setProperty("flatness", result.frameFlatness[index]);
        frame->setProperty("relativeLevelDb", result.frameRelativeLevelDb[index]);
        frame->setProperty("unpitchedSpectral", int(result.frameUnpitchedSpectral[index]));
        frame->setProperty("unpitched", int(result.frameUnpitched[index]));
        frame->setProperty("suspicious", int(result.frameSuspicious[index]));
        frames.add(item);
    }
    root->setProperty("frames", juce::var(frames));

    auto* controls = new juce::DynamicObject();
    juce::var controlVar(controls);
    controls->setProperty("seconds", doublesToVar(result.controlSeconds));
    controls->setProperty("period", doublesToVar(result.controlPeriodSamples));
    controls->setProperty("cents", doublesToVar(result.controlCents));
    controls->setProperty("confidence", doublesToVar(result.controlConfidence));
    root->setProperty("controls", controlVar);

    juce::Array<juce::var> unvoiced;
    for (const auto& range : result.unvoicedRegions)
    {
        auto* item = new juce::DynamicObject();
        juce::var entry(item);
        item->setProperty("startSeconds", range.startSeconds);
        item->setProperty("endSeconds", range.endSeconds);
        unvoiced.add(entry);
    }
    root->setProperty("unvoicedRegions", juce::var(unvoiced));

    juce::Array<juce::var> notes;
    for (const auto& note : result.notes)
    {
        auto* item = new juce::DynamicObject();
        juce::var entry(item);
        item->setProperty("kind", note.kind == Mld3SourceNoteKind::tonal ? "tonal" : "unpitched");
        item->setProperty("srcBegin", note.srcBegin);
        item->setProperty("srcEnd", note.srcEnd);
        item->setProperty("srcBeginSeconds", double(note.srcBegin) / result.sampleRate);
        item->setProperty("srcEndSeconds", double(note.srcEnd) / result.sampleRate);
        item->setProperty("srcCenterCents", note.srcCenterCents);
        item->setProperty("quality", note.quality);
        item->setProperty("editable", note.editable);
        item->setProperty("voicedConfidenceMedian", note.voicedConfidenceMedian);
        item->setProperty("suspiciousFraction", note.suspiciousFraction);
        item->setProperty("medianPeriod", note.medianPeriod);
        item->setProperty("curveJumpsOver100Cents", note.curveJumpsOverCents);
        item->setProperty("belowMinimumPeriods", note.belowMinimumPeriods);
        item->setProperty("srcCurveCents", doublesToVar(note.srcCurveCents));
        item->setProperty("srcCurveSeconds", doublesToVar(note.srcCurveSeconds));
        notes.add(entry);
    }
    root->setProperty("notes", juce::var(notes));
    return document;
}

// ---------------------------------------------------------------------------
// CLI diagnostics
// ---------------------------------------------------------------------------
namespace
{
// Synthesises a signal whose instantaneous frequency is given analytically and
// returns the ground-truth cents curve on the control grid.
void synthesizeFromCents(double sampleRate, double seconds,
                         const std::function<double(double)>& hzAt,
                         std::vector<float>& pcm)
{
    const auto frames = std::llround(seconds * sampleRate);
    pcm.assign(std::size_t(frames), 0.0f);
    double phase = 0.0;
    for (long long i = 0; i < frames; ++i)
    {
        const auto t = double(i) / sampleRate;
        const auto hz = hzAt(t);
        pcm[std::size_t(i)] = float(0.5 * std::sin(phase));
        phase += 2.0 * 3.14159265358979323846 * hz / sampleRate;
    }
}

// Delay between the measured curve `a` and the reference curve `b` on the shared
// control grid, in seconds; positive means `a` is late.
//
// Pearson correlation is used because it is amplitude blind, so an attenuated
// vibrato still peaks at its true phase. Two curves that are both almost linear
// are collinear at every lag and carry no absolute time reference; that is
// reported through `conditioned` instead of inventing a delay from rounding.
struct LagFit
{
    double lagSeconds = kNaN;
    double peakCorrelation = kNaN;
    double flatness = 0.0;   // peak minus the larger edge value
    bool conditioned = false;
};

LagFit fineLagFit(const std::vector<double>& a, const std::vector<double>& b,
                  double rate, double maxSeconds, double stepSeconds)
{
    LagFit fit;
    const auto size = std::min(a.size(), b.size());
    const auto search = int(std::lround(maxSeconds / stepSeconds));
    auto sampleAt = [&](std::size_t index, double shift)
    {
        const auto position = double(std::ptrdiff_t(index)) - shift * rate;
        if (position < 0.0 || position > double(size - 1)) return kNaN;
        const auto low = std::size_t(std::floor(position));
        const auto high = std::min(low + 1, size - 1);
        const auto x0 = b[low], x1 = b[high];
        if (!std::isfinite(x0) || !std::isfinite(x1)) return kNaN;
        return x0 + (x1 - x0) * (position - double(low));
    };
    std::vector<double> score(std::size_t(2 * search + 1), -2.0);
    for (int step = -search; step <= search; ++step)
    {
        const auto delay = double(step) * stepSeconds;
        double sumA = 0.0, sumB = 0.0, sumAA = 0.0, sumBB = 0.0, sumAB = 0.0, count = 0.0;
        for (std::size_t i = 0; i < size; ++i)
        {
            const auto x = a[i];
            if (!std::isfinite(x)) continue;
            const auto y = sampleAt(i, delay);
            if (!std::isfinite(y)) continue;
            sumA += x; sumB += y; sumAA += x * x; sumBB += y * y; sumAB += x * y; count += 1.0;
        }
        if (count < 8.0) continue;
        const auto varA = sumAA - sumA * sumA / count;
        const auto varB = sumBB - sumB * sumB / count;
        if (!(varA > 1e-12) || !(varB > 1e-12)) continue;
        score[std::size_t(step + search)] = (sumAB - sumA * sumB / count) / std::sqrt(varA * varB);
    }
    const auto best = std::max_element(score.begin(), score.end());
    if (best == score.end() || *best <= -1.5) return fit;
    const auto at = std::size_t(best - score.begin());
    fit.peakCorrelation = *best;
    auto refined = double(int(at)) - double(search);
    if (at > 0 && at + 1 < score.size() && score[at - 1] > -1.5 && score[at + 1] > -1.5)
    {
        const auto left = score[at - 1], centre = score[at], right = score[at + 1];
        const auto denominator = left - 2.0 * centre + right;
        if (std::abs(denominator) > 1e-12)
            refined += std::clamp(0.5 * (left - right) / denominator, -0.5, 0.5);
    }
    fit.lagSeconds = refined * stepSeconds;
    const auto leftEdge = score.front() > -1.5 ? score.front() : -2.0;
    const auto rightEdge = score.back() > -1.5 ? score.back() : -2.0;
    fit.flatness = fit.peakCorrelation - std::max(leftEdge, rightEdge);
    // A ramp has flatness ~0: every lag fits equally well within rounding.
    fit.conditioned = fit.flatness > 1e-3;
    return fit;
}
} // namespace

int runMld3SourceFrontendAnalyze(const juce::StringArray& arguments)
{
    if (arguments[0] == "--mld3-frontend-analyze")
    {
        if (arguments.size() < 3)
        {
            std::cerr << "Required: --mld3-frontend-analyze IN.wav OUT.json [frameSeconds]\n";
            return 4;
        }
        const juce::File input(arguments[1].unquoted());
        const juce::File output(arguments[2].unquoted());
        Mld3SourceFrontendOptions options;
        // Calibration/experiment overrides. The defaults are the calibrated
        // values; these only exist so a scan needs no rebuild.
        if (const auto text = juce::SystemStats::getEnvironmentVariable("HACHI_MLD3_FRONTEND_VOICED_MAX_D", {}); text.isNotEmpty())
            options.voicedMaxD = text.getDoubleValue();
        if (const auto text = juce::SystemStats::getEnvironmentVariable("HACHI_MLD3_FRONTEND_THETA_MAX", {}); text.isNotEmpty())
            options.thetaMax = text.getDoubleValue();
        if (const auto text = juce::SystemStats::getEnvironmentVariable("HACHI_MLD3_FRONTEND_INTEGRATION", {}); text.isNotEmpty())
            options.integrationFraction = text.getDoubleValue();
        if (const auto text = juce::SystemStats::getEnvironmentVariable("HACHI_MLD3_FRONTEND_THETA", {}); text.isNotEmpty())
            options.theta = text.getDoubleValue();
        Mld3SourceFrontendResult result;
        juce::String error;
        const auto began = juce::Time::getMillisecondCounterHiRes();
        if (!analyseMld3SourceFrontendFile(input, result, error, options))
        {
            std::cerr << "Analysis failed: " << error << '\n';
            return 4;
        }
        const auto elapsed = juce::Time::getMillisecondCounterHiRes() - began;
        const auto text = juce::JSON::toString(mld3SourceFrontendToVar(result), false);
        if (!output.getParentDirectory().createDirectory().failed()
            && !output.replaceWithText(text))
        {
            std::cerr << "Cannot write " << output.getFullPathName() << '\n';
            return 4;
        }
        std::cout << "analyzed=" << input.getFileName() << "|frames=" << result.frameCount
                  << "|controlPoints=" << result.controlPointCount
                  << "|Fc=" << result.controlRateHz
                  << "|voicedFrames=" << result.voicedFrames
                  << "|suspiciousFrames=" << result.suspiciousFrames
                  << "|unvoicedRegions=" << result.unvoicedRegions.size()
                  << "|tonalNotes=" << result.tonalNotes
                  << "|editableNotes=" << result.editableNotes
                  << "|quality=" << result.overallQuality
                  << "|elapsedMs=" << elapsed << '\n';
        return 0;
    }

    if (arguments[0] == "--mld3-frontend-rows")
    {
        if (arguments.size() < 3)
        {
            std::cerr << "Required: --mld3-frontend-rows ROWS.json OUT.json\n";
            return 4;
        }
        Mld3SourceFrontendResult result;
        juce::String error;
        const auto began = juce::Time::getMillisecondCounterHiRes();
        if (!loadMld3SourceFrontendRows(juce::File(arguments[1].unquoted()), result, error, {}))
        {
            std::cerr << "Row read failed: " << error << '\n';
            return 4;
        }
        const auto elapsed = juce::Time::getMillisecondCounterHiRes() - began;
        const auto output = juce::File(arguments[2].unquoted());
        if (!output.getParentDirectory().createDirectory().failed()
            && !output.replaceWithText(juce::JSON::toString(mld3SourceFrontendToVar(result), false)))
        {
            std::cerr << "Cannot write " << output.getFullPathName() << '\n';
            return 4;
        }
        std::cout << "rows=" << result.frameCount
                  << "|controlPoints=" << result.controlPointCount
                  << "|Fc=" << result.controlRateHz
                  << "|voicedFrames=" << result.voicedFrames
                  << "|unvoicedRegions=" << result.unvoicedRegions.size()
                  << "|tonalNotes=" << result.tonalNotes
                  << "|quality=" << result.overallQuality
                  << "|elapsedMs=" << elapsed << '\n';
        return 0;
    }

    if (arguments[0] == "--mld3-frontend-calibrate")
    {
        // 02 §5.1: the published curve must not carry a whole-frame delay.
        // A linear glide and a 5 Hz vibrato give a known truth to time against.
        if (arguments.size() < 2)
        {
            std::cerr << "Required: --mld3-frontend-calibrate OUT_DIR\n";
            return 4;
        }
        const juce::File directory(arguments[1].unquoted());
        if (directory.createDirectory().failed())
        {
            std::cerr << "Cannot create " << directory.getFullPathName() << '\n';
            return 4;
        }
        struct Case
        {
            const char* name;
            double seconds;
            std::function<double(double)> hz;
            // true when the curve carries an absolute time reference (a wobble
            // or a vibrato); a pure ramp is collinear at every lag.
            bool expectation;
        };
        const std::vector<Case> cases{
            {"linear_glide", 0.9, [](double t) { return 220.0 * std::exp2(0.5 * t / 0.9); }, false},
            {"glide_with_wobble", 0.9, [](double t) {
                 return 220.0 * std::exp2((0.5 * t / 0.9 + 0.03 * std::sin(2.0 * 3.14159265358979323846 * 3.0 * t)));
             }, true},
            // Same wobble on a DESCENDING ramp: a slope-dependent artefact flips
            // sign here, a genuine delay does not.
            {"glide_wobble_desc", 0.9, [](double t) {
                 return 220.0 * std::exp2((-0.5 * t / 0.9 + 0.03 * std::sin(2.0 * 3.14159265358979323846 * 3.0 * t)));
             }, true},
            {"vibrato_5hz", 0.9, [](double t) { return 220.0 * std::exp2(40.0 * std::sin(2.0 * 3.14159265358979323846 * 5.0 * t) / 1200.0); }, true},
            {"steady_220", 0.9, [](double t) { (void) t; return 220.0; }, false},
        };

        juce::Array<juce::var> reports;
        auto* root = new juce::DynamicObject();
        juce::var document(root);
        root->setProperty("schema", "hachi.mld5-source-frontend.calibration.v1");
        auto worst = 0.0;
        bool allPassed = true;
        for (const auto& testCase : cases)
        {
            auto* report = new juce::DynamicObject();
            juce::var reportVar(report);
            report->setProperty("case", testCase.name);
            report->setProperty("seconds", testCase.seconds);
            bool pass = true;
            juce::Array<juce::var> rates;
            for (const double sampleRate : {44100.0, 48000.0, 32000.0})
            {
                std::vector<float> pcm;
                synthesizeFromCents(sampleRate, testCase.seconds, testCase.hz, pcm);
                const auto analysis = analyseMld3SourceFrontend(pcm, sampleRate);
                std::vector<double> truth;
                truth.reserve(analysis.controlCents.size());
                for (const auto time : analysis.controlSeconds)
                    truth.push_back(centsOf(testCase.hz(time)));

                // Compare away from the analysis edges, where no frame exists.
                const auto margin = analysis.frameLength / sampleRate;
                std::vector<double> measured(analysis.controlCents.size(), kNaN);
                for (std::size_t t = 0; t < measured.size(); ++t)
                {
                    const auto time = analysis.controlSeconds[t];
                    if (time < margin || time > testCase.seconds - margin) continue;
                    measured[t] = analysis.controlCents[t];
                }
                const auto fit = fineLagFit(measured, truth, analysis.controlRateHz, 0.020, 0.00025);
                double worstCents = 0.0, sum = 0.0;
                std::size_t used = 0;
                for (std::size_t t = 0; t < measured.size(); ++t)
                {
                    if (!std::isfinite(measured[t])) continue;
                    const auto difference = std::abs(measured[t] - truth[t]);
                    worstCents = std::max(worstCents, difference);
                    sum += difference;
                    ++used;
                }
                // Independent of the lag fit: the mean level difference between
                // the measured curve and the analytic truth.
                double biasSum = 0.0;
                std::size_t biasUsed = 0;
                for (std::size_t t = 0; t < measured.size(); ++t)
                {
                    if (!std::isfinite(measured[t])) continue;
                    biasSum += measured[t] - truth[t];
                    ++biasUsed;
                }
                const auto delayMs = fit.lagSeconds * 1000.0;
                auto* item = new juce::DynamicObject();
                juce::var entry(item);
                item->setProperty("sampleRate", sampleRate);
                item->setProperty("frameLength", analysis.frameLength);
                item->setProperty("frameHop", analysis.frameHop);
                item->setProperty("lagConditioned", fit.conditioned);
                item->setProperty("lagMs", numberOrNull(delayMs));
                item->setProperty("absLagMs", std::isfinite(delayMs) ? std::abs(delayMs) : -1.0);
                item->setProperty("peakCorrelation", numberOrNull(fit.peakCorrelation));
                item->setProperty("lagFlatness", fit.flatness);
                item->setProperty("biasCents", biasUsed ? biasSum / double(biasUsed) : 0.0);
                item->setProperty("meanAbsCents", used ? sum / double(used) : -1.0);
                item->setProperty("maxAbsCents", worstCents);
                item->setProperty("usedPoints", int(used));
                item->setProperty("voicedFrames", analysis.voicedFrames);
                rates.add(entry);
                if (fit.conditioned)
                {
                    worst = std::max(worst, std::abs(delayMs));
                    if (std::abs(delayMs) > 1.0) pass = false;
                }
                else if (testCase.expectation)
                {
                    // This case does carry a time reference, so a flat lag
                    // surface means the measurement failed, not that it passed.
                    pass = false;
                }
                if (used == 0) pass = false;
            }
            report->setProperty("sampleRates", juce::var(rates));
            report->setProperty("withinOneMillisecond", pass);
            if (!pass) allPassed = false;
            reports.add(reportVar);
        }
        root->setProperty("cases", juce::var(reports));
        root->setProperty("worstAbsLagMs", worst);
        root->setProperty("allCasesWithinOneMillisecond", allPassed);
        root->setProperty("passed", allPassed && worst <= 1.0);
        // Mirror test: the same wobble on an ascending and on a descending ramp.
        // A genuine group delay must give the same lag for both; a slope-
        // dependent measurement artefact flips with the ramp direction.
        {
            auto collect = [&](const char* name, const double sampleRate)
            {
                for (const auto& report : reports)
                {
                    const auto* object = report.getDynamicObject();
                    if (object == nullptr || object->getProperty("case").toString() != name) continue;
                    const auto rows = object->getProperty("sampleRates");
                    if (const auto* array = rows.getArray())
                    {
                        for (const auto& entry : *array)
                        {
                            const auto* row = entry.getDynamicObject();
                            if (row != nullptr
                                && double(row->getProperty("sampleRate")) == sampleRate
                                && bool(row->getProperty("lagConditioned")))
                                return double(row->getProperty("lagMs"));
                        }
                    }
                }
                return kNaN;
            };
            juce::Array<juce::var> pairs;
            auto largest = 0.0;
            for (const double sampleRate : {44100.0, 48000.0, 32000.0})
            {
                const auto ascending = collect("glide_with_wobble", sampleRate);
                const auto descending = collect("glide_wobble_desc", sampleRate);
                auto* pair = new juce::DynamicObject();
                juce::var entry(pair);
                pair->setProperty("sampleRate", sampleRate);
                pair->setProperty("ascendingMs", numberOrNull(ascending));
                pair->setProperty("descendingMs", numberOrNull(descending));
                pair->setProperty("differenceMs", numberOrNull(descending - ascending));
                pairs.add(entry);
                if (std::isfinite(ascending) && std::isfinite(descending))
                    largest = std::max(largest, std::abs(descending - ascending));
            }
            root->setProperty("mirrorPairs", juce::var(pairs));
            root->setProperty("mirrorDifferenceMs", largest);
            root->setProperty("mirrorVerdict",
                largest > 0.5 ? "slope-dependent residue, not a group delay"
                              : "symmetric: consistent with a genuine delay");
        }
        const auto target = directory.getChildFile("calibration.json");
        target.replaceWithText(juce::JSON::toString(document, true));
        std::cout << juce::JSON::toString(document, false) << '\n';
        return (allPassed && worst <= 1.0) ? 0 : 4;
    }

    return -1;
}
} // namespace hachi::backend
