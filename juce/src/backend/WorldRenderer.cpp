#include "WorldRenderer.h"
#include "NsfHifiganRenderer.h"

#include <world/cheaptrick.h>
#include <world/d4c.h>
#include <world/dio.h>
#include <world/harvest.h>
#include <world/synthesis.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace hachi::backend
{
namespace
{
enum class CurveKind { continuous, pitch };

template<class Sample>
double curveAt(const std::vector<Sample>& curve, double position, CurveKind kind)
{
    if (curve.empty() || !std::isfinite(position) || position < 0.0) return 0.0;
    const auto left = static_cast<std::size_t>(std::floor(position));
    if (left >= curve.size()) return 0.0;
    const auto right = std::min(left + 1, curve.size() - 1);
    const auto amount = position - static_cast<double>(left);
    const auto a = static_cast<double>(curve[left]);
    const auto b = static_cast<double>(curve[right]);
    if (!std::isfinite(a) || !std::isfinite(b)) return 0.0;
    // Zero is a voicing marker on both the source Hz and target MIDI grids.
    if (kind == CurveKind::pitch && (a <= 0.0 || b <= 0.0))
        return std::max(0.0, amount < .5 ? a : b);
    return a + (b - a) * amount;
}

double synthesisPitch(double sourceHz, const std::vector<float>& targetMidi, double frame)
{
    if (sourceHz <= 0.0 || targetMidi.empty()) return sourceHz;
    const auto midi = curveAt(targetMidi, frame, CurveKind::pitch);
    return midi > 0.0 ? 440.0 * std::exp2((midi - 69.0) / 12.0) : 0.0;
}

// Harvest can mark a very clean periodic source (even a sustained vowel) as
// noise. Only fill missing periods that DIO independently tracks on the PCM.
// Never use the requested note as evidence of voicing or replace Harvest F0.
void analysePitch(std::vector<double>& mono, int fs, const HarvestOption& options,
                  std::vector<double>& times, std::vector<double>& f0)
{
    const auto length = static_cast<int>(mono.size());
    Harvest(mono.data(), length, fs, &options, times.data(), f0.data());
    const auto minRun = std::max(3, static_cast<int>(std::ceil(20. / options.frame_period)));
    if (length < fs / 25 || std::search_n(f0.begin(), f0.end(), minRun, 0.) == f0.end()) return;
    DioOption dio;
    InitializeDioOption(&dio);
    dio.frame_period = options.frame_period;
    dio.f0_floor = options.f0_floor;
    dio.f0_ceil = options.f0_ceil;
    if (GetSamplesForDIO(fs, length, dio.frame_period) != static_cast<int>(f0.size())) return;
    std::vector<double> ticks(times.size()), pitch(f0.size());
    Dio(mono.data(), length, fs, &dio, ticks.data(), pitch.data());
    int stable = 0;
    for (std::size_t i = 0; i < pitch.size(); ++i)
    {
        if (!(pitch[i] >= dio.f0_floor && pitch[i] <= dio.f0_ceil)) { stable = 0; continue; }
        if (stable && std::abs(pitch[i] - pitch[i-1]) > .04 * pitch[i-1]) stable = 0;
        if (++stable < minRun) continue;
        const auto start = stable == minRun ? i + 1 - minRun : i;
        for (auto j = start; j <= i; ++j)
            if (f0[j] <= 0.) f0[j] = pitch[j];
    }
}

int synthesisFrames(int fs, int samples, double period)
{
    // WORLD extrapolates from the final two F0 frames, even for sub-hop cuts.
    return std::max(2, GetSamplesForHarvest(fs, samples, period));
}

double sourceTimeAt(const std::vector<WorldTimeMapPoint>& map,
                    double targetSeconds, double sourceDuration,
                    double targetDuration)
{
    if (map.size() < 2)
        return targetDuration > 0.0
            ? std::clamp(targetSeconds / targetDuration * sourceDuration, 0.0, sourceDuration)
            : 0.0;
    const auto right = std::upper_bound(map.begin(), map.end(), targetSeconds,
        [](double time, const WorldTimeMapPoint& point) { return time < point.targetSeconds; });
    if (right == map.begin()) return std::clamp(right->sourceSeconds, 0.0, sourceDuration);
    if (right == map.end()) return std::clamp(map.back().sourceSeconds, 0.0, sourceDuration);
    const auto& a = *(right - 1);
    const auto& b = *right;
    const auto amount = b.targetSeconds > a.targetSeconds
        ? std::clamp((targetSeconds - a.targetSeconds)
                     / (b.targetSeconds - a.targetSeconds), 0.0, 1.0) : 0.0;
    return std::clamp(a.sourceSeconds + (b.sourceSeconds - a.sourceSeconds) * amount,
                      0.0, sourceDuration);
}

double matrixAt(const std::vector<std::vector<double>>& matrix,
                double framePosition, double binPosition, bool logarithmic)
{
    if (matrix.empty() || matrix.front().empty()) return logarithmic ? 1.0e-12 : 1.0;
    framePosition = std::clamp(framePosition, 0.0, static_cast<double>(matrix.size() - 1));
    binPosition = std::clamp(binPosition, 0.0, static_cast<double>(matrix.front().size() - 1));
    const auto f0 = static_cast<std::size_t>(std::floor(framePosition));
    const auto f1 = std::min(f0 + 1, matrix.size() - 1);
    const auto b0 = static_cast<std::size_t>(std::floor(binPosition));
    const auto b1 = std::min(b0 + 1, matrix.front().size() - 1);
    const auto ft = framePosition - static_cast<double>(f0);
    const auto bt = binPosition - static_cast<double>(b0);
    const auto transform = [logarithmic](double value)
    {
        return logarithmic ? std::log(std::max(1.0e-12, value)) : value;
    };
    const auto a = transform(matrix[f0][b0])
        + (transform(matrix[f0][b1]) - transform(matrix[f0][b0])) * bt;
    const auto b = transform(matrix[f1][b0])
        + (transform(matrix[f1][b1]) - transform(matrix[f1][b0])) * bt;
    const auto value = a + (b - a) * ft;
    return logarithmic ? std::exp(value) : value;
}

bool hasPitchDifference(const std::vector<float>& sourceMidi,
                        const std::vector<float>& targetMidi)
{
    if (targetMidi.empty()) return false;
    for (std::size_t index = 0; index < std::max(sourceMidi.size(), targetMidi.size()); ++index)
    {
        const auto source = index < sourceMidi.size() ? sourceMidi[index] : 0.f;
        const auto target = index < targetMidi.size() ? targetMidi[index] : 0.f;
        if (std::abs(source - target) > 1.0e-4f) return true;
    }
    return false;
}
}

juce::AudioBuffer<float> WorldRenderer::renderAssembly(
    const std::vector<NsfHifiganSourcePart>& assembly, int targetSamples,
    double sampleRate, double framePeriodMs, const std::vector<float>& targetMidi,
    const std::vector<float>& formantSemitones, juce::AudioBuffer<float>* noiseOutput)
{
    if (noiseOutput != nullptr) noiseOutput->setSize(0, 0);
    if (assembly.empty() || targetSamples <= 0 || !std::isfinite(sampleRate)
        || sampleRate <= 0.0 || !std::isfinite(framePeriodMs)) return {};
    const auto fs = std::max(8000, static_cast<int>(std::llround(sampleRate)));
    const auto period = std::clamp(framePeriodMs, 1.0, 20.0);
    const auto targetFrames = synthesisFrames(fs, targetSamples, period);

    struct PartAnalysis {
        const NsfHifiganSourcePart* part = nullptr;
        int fs = 0, fft = 0, frames = 0;
        double duration = 0.0;
        std::vector<double> times, f0;
        std::vector<std::vector<double>> spectrum, ap;
    };
    std::vector<PartAnalysis> parts;
    for (const auto& part : assembly)
    {
        if (!part.source || part.source->getNumSamples() <= 0 || part.source->getNumChannels() <= 0
            || !std::isfinite(part.sampleRate) || part.sampleRate <= 0.0
            || !std::isfinite(part.supportFrom) || !std::isfinite(part.supportTo)
            || part.supportTo <= part.supportFrom) continue;
        PartAnalysis item;
        item.part = &part;
        item.fs = std::max(8000, static_cast<int>(std::llround(part.sampleRate)));
        item.duration = static_cast<double>(part.source->getNumSamples()) / item.fs;
        HarvestOption ho; InitializeHarvestOption(&ho); ho.frame_period = period;
        ho.f0_floor = 40.0; ho.f0_ceil = std::min(1600.0, item.fs * .45);
        item.frames = GetSamplesForHarvest(item.fs, part.source->getNumSamples(), period);
        if (item.frames <= 0) continue;
        item.times.resize(static_cast<size_t>(item.frames)); item.f0.resize(item.times.size());
        std::vector<double> mono(static_cast<size_t>(part.source->getNumSamples()));
        for (int s = 0; s < part.source->getNumSamples(); ++s) {
            double v = 0.0; for (int c = 0; c < part.source->getNumChannels(); ++c) v += part.source->getSample(c, s);
            mono[static_cast<size_t>(s)] = v / part.source->getNumChannels();
        }
        analysePitch(mono, item.fs, ho, item.times, item.f0);
        CheapTrickOption co; InitializeCheapTrickOption(item.fs, &co);
        co.f0_floor = ho.f0_floor; co.fft_size = GetFFTSizeForCheapTrick(item.fs, &co);
        item.fft = co.fft_size;
        const auto bins = item.fft / 2 + 1;
        item.spectrum.assign(item.frames, std::vector<double>(static_cast<size_t>(bins)));
        item.ap.assign(item.frames, std::vector<double>(static_cast<size_t>(bins)));
        std::vector<double*> sp(item.frames), ap(item.frames);
        for (int f = 0; f < item.frames; ++f) { sp[f] = item.spectrum[f].data(); ap[f] = item.ap[f].data(); }
        D4COption d4; InitializeD4COption(&d4);
        CheapTrick(mono.data(), part.source->getNumSamples(), item.fs, item.times.data(), item.f0.data(), item.frames, &co, sp.data());
        D4C(mono.data(), part.source->getNumSamples(), item.fs, item.times.data(), item.f0.data(), item.frames, item.fft, &d4, ap.data());
        parts.push_back(std::move(item));
    }
    if (parts.empty()) return {};
    CheapTrickOption outputCheapTrick; InitializeCheapTrickOption(fs, &outputCheapTrick);
    outputCheapTrick.f0_floor = 40.0;
    outputCheapTrick.fft_size = GetFFTSizeForCheapTrick(fs, &outputCheapTrick);
    const auto outBins = outputCheapTrick.fft_size / 2 + 1;
    // CheapTrick already returns power. D4C supplies an amplitude ratio,
    // which WORLD squares during synthesis to recover aperiodic power.
    std::vector<std::vector<double>> power(static_cast<size_t>(targetFrames), std::vector<double>(static_cast<size_t>(outBins), 0.0));
    auto ap = power;
    std::vector<double> targetF0(static_cast<size_t>(targetFrames), 0.0);
    std::vector<const double*> spp(targetFrames), app(targetFrames);
    std::vector<bool> active(static_cast<size_t>(targetFrames), false);
    const auto mapAt = [](const NsfHifiganSourcePart& p, double t) {
        if (p.timeMap.size() < 2) return t;
        auto r = std::upper_bound(p.timeMap.begin(), p.timeMap.end(), t,
            [](double x, const NsfHifiganTimeMapPoint& q) { return x < q.targetSeconds; });
        if (r == p.timeMap.begin()) return r->sourceSeconds;
        if (r == p.timeMap.end()) return (r - 1)->sourceSeconds;
        const auto& a = *(r - 1); const auto& b = *r;
        const auto u = b.targetSeconds > a.targetSeconds ? std::clamp((t-a.targetSeconds)/(b.targetSeconds-a.targetSeconds),0.0,1.0) : 0.0;
        return a.sourceSeconds + (b.sourceSeconds-a.sourceSeconds)*u;
    };
    for (int tf = 0; tf < targetFrames; ++tf) {
        const double t = tf * period / 1000.0;
        double voicedWeight = 0.0, weightedHz = 0.0;
        const auto groupFormant = curveAt(formantSemitones, tf, CurveKind::continuous);
        for (const auto& item : parts) {
            const auto& p = *item.part;
            if (t < p.supportFrom || t >= p.supportTo) continue;
            const double g = p.gainAt ? std::max(0.0f, p.gainAt(t)) : 1.0;
            if (g <= 0.0) continue;
            const double sf = std::clamp(mapAt(p, t) * 1000.0 / period, 0.0, double(item.frames - 1));
            const double sourceF0 = curveAt(item.f0, sf, CurveKind::pitch);
            const bool sourceVoiced = sourceF0 > 0.0 && (!p.sourceMidiAt || p.sourceMidiAt(t) > 0.f);
            active[static_cast<size_t>(tf)] = true;
            const double w = g*g;
            if (sourceVoiced) { weightedHz += w*sourceF0; voicedWeight += w; }
            const double formant = groupFormant + (p.formantAt ? p.formantAt(t) : 0.f);
            if (!std::isfinite(formant) || !std::isfinite(w)) return {};
            const double formantRatio = std::max(1.e-6, std::exp2(formant / 12.0));
            const double binRatio = (double(fs) / outputCheapTrick.fft_size) * item.fft / item.fs;
            for (int b = 0; b < outBins; ++b) {
                const auto bin = b * binRatio;
                const auto contribution = w * matrixAt(item.spectrum, sf, bin / formantRatio, true);
                // A UV member must stay aperiodic even over another member's vowel.
                const auto ratio = sourceVoiced ? matrixAt(item.ap, sf, bin, false) : 1.0;
                power[tf][b] += contribution;
                ap[tf][b] += contribution * ratio * ratio;
            }
        }
        if (voicedWeight > 0.0)
            targetF0[tf] = synthesisPitch(weightedHz / voicedWeight, targetMidi, tf);
        for (int b = 0; b < outBins; ++b) {
            const auto total = power[tf][b];
            ap[tf][b] = total > 0.0 ? std::clamp(std::sqrt(ap[tf][b] / total), .001, .999999999999) : .999999999999;
            // WORLD takes log(power) even on inactive frames. The sample mask
            // below restores exact digital silence outside the members' support.
            power[tf][b] = std::max(1.e-24, total);
        }
        spp[tf] = power[tf].data();
        app[tf] = ap[tf].data();
    }
    const int fft = outputCheapTrick.fft_size;
    std::vector<double> out(static_cast<size_t>(targetSamples)), noise(static_cast<size_t>(targetSamples));
    SynthesisWithNoiseOutput(targetF0.data(), targetFrames, spp.data(), app.data(), fft, period, fs, targetSamples, out.data(), noiseOutput ? noise.data() : nullptr);
    juce::AudioBuffer<float> result(1, targetSamples); result.clear();
    if (noiseOutput) noiseOutput->setSize(1, targetSamples, false, true, true);
    for(int s=0;s<targetSamples;++s){ const auto f=std::min(targetFrames-1,int(s/(sampleRate*period/1000.0))); result.setSample(0,s,active[static_cast<size_t>(f)]&&std::isfinite(out[s])?float(out[s]):0.f); if(noiseOutput) noiseOutput->setSample(0,s,active[static_cast<size_t>(f)]&&std::isfinite(noise[s])?float(noise[s]):0.f); }
    return result;
}

juce::AudioBuffer<float> WorldRenderer::render(
    const juce::AudioBuffer<float>& source,
    int targetSamples,
    double sampleRate,
    double framePeriodMs,
    const std::vector<float>& sourceMidi,
    const std::vector<float>& targetMidi,
    const std::vector<float>& formantSemitones,
    const std::vector<WorldTimeMapPoint>& timeMap,
    juce::AudioBuffer<float>* noiseOutput)
{
    if (noiseOutput != nullptr) noiseOutput->setSize(0, 0);
    const auto sourceSamples = source.getNumSamples();
    const auto channels = source.getNumChannels();
    if (sourceSamples <= 0 || targetSamples <= 0 || channels <= 0 || !std::isfinite(sampleRate)
        || sampleRate <= 0.0 || !std::isfinite(framePeriodMs))
        return {};

    auto timeChanged = sourceSamples != targetSamples;
    const auto sourceDuration = static_cast<double>(sourceSamples) / sampleRate;
    const auto targetDuration = static_cast<double>(targetSamples) / sampleRate;
    for (const auto& point : timeMap)
        timeChanged = timeChanged || std::abs(
            point.sourceSeconds / std::max(1.0e-9, sourceDuration)
            - point.targetSeconds / std::max(1.0e-9, targetDuration)) > 1.0e-6;
    const auto formantChanged = std::any_of(formantSemitones.begin(), formantSemitones.end(),
        [](float value) { return std::abs(value) > 1.0e-4f; });
    if (noiseOutput == nullptr && !timeChanged && !formantChanged && !hasPitchDifference(sourceMidi, targetMidi))
        return source;

    const auto fs = std::max(8'000, static_cast<int>(std::llround(sampleRate)));
    const auto period = std::clamp(framePeriodMs, 1.0, 20.0);
    HarvestOption harvestOption;
    InitializeHarvestOption(&harvestOption);
    harvestOption.frame_period = period;
    harvestOption.f0_floor = 40.0;
    harvestOption.f0_ceil = std::min(1'600.0, sampleRate * 0.45);
    const auto sourceFrames = GetSamplesForHarvest(fs, sourceSamples, period);
    const auto targetFrames = synthesisFrames(fs, targetSamples, period);
    if (sourceFrames <= 0) return {};

    std::vector<double> analysisMono(static_cast<std::size_t>(sourceSamples), 0.0);
    for (int sample = 0; sample < sourceSamples; ++sample)
    {
        double sum = 0.0;
        for (int channel = 0; channel < channels; ++channel)
            sum += source.getSample(channel, sample);
        analysisMono[static_cast<std::size_t>(sample)] = sum / channels;
    }
    std::vector<double> temporalPositions(static_cast<std::size_t>(sourceFrames), 0.0);
    std::vector<double> analysedF0(static_cast<std::size_t>(sourceFrames), 0.0);
    analysePitch(analysisMono, fs, harvestOption, temporalPositions, analysedF0);

    CheapTrickOption cheapTrickOption;
    InitializeCheapTrickOption(fs, &cheapTrickOption);
    cheapTrickOption.f0_floor = harvestOption.f0_floor;
    cheapTrickOption.fft_size = GetFFTSizeForCheapTrick(fs, &cheapTrickOption);
    const auto bins = cheapTrickOption.fft_size / 2 + 1;
    D4COption d4cOption;
    InitializeD4COption(&d4cOption);

    std::vector<double> targetF0(static_cast<std::size_t>(targetFrames), 0.0);
    std::vector<double> sourceFramePositions(static_cast<std::size_t>(targetFrames), 0.0);
    for (int frame = 0; frame < targetFrames; ++frame)
    {
        const auto targetTime = std::min(targetDuration, frame * period / 1000.0);
        const auto sourceTime = sourceTimeAt(timeMap, targetTime, sourceDuration, targetDuration);
        const auto sourceFrame = std::clamp(sourceTime * 1000.0 / period,
                                             0.0, static_cast<double>(sourceFrames - 1));
        sourceFramePositions[static_cast<std::size_t>(frame)] = sourceFrame;
        targetF0[static_cast<std::size_t>(frame)] = synthesisPitch(
            curveAt(analysedF0, sourceFrame, CurveKind::pitch), targetMidi, frame);
    }

    juce::AudioBuffer<float> output(channels, targetSamples);
    output.clear();
    if (noiseOutput != nullptr)
    {
        noiseOutput->setSize(channels, targetSamples);
        noiseOutput->clear();
    }
    for (int channel = 0; channel < channels; ++channel)
    {
        std::vector<double> input(static_cast<std::size_t>(sourceSamples));
        for (int sample = 0; sample < sourceSamples; ++sample)
            input[static_cast<std::size_t>(sample)] = source.getSample(channel, sample);

        std::vector<std::vector<double>> spectrum(static_cast<std::size_t>(sourceFrames),
                                                   std::vector<double>(static_cast<std::size_t>(bins)));
        std::vector<std::vector<double>> aperiodicity(static_cast<std::size_t>(sourceFrames),
                                                       std::vector<double>(static_cast<std::size_t>(bins)));
        std::vector<double*> spectrumPointers(static_cast<std::size_t>(sourceFrames));
        std::vector<double*> aperiodicityPointers(static_cast<std::size_t>(sourceFrames));
        for (int frame = 0; frame < sourceFrames; ++frame)
        {
            spectrumPointers[static_cast<std::size_t>(frame)] = spectrum[static_cast<std::size_t>(frame)].data();
            aperiodicityPointers[static_cast<std::size_t>(frame)] = aperiodicity[static_cast<std::size_t>(frame)].data();
        }
        CheapTrick(input.data(), sourceSamples, fs, temporalPositions.data(), analysedF0.data(),
                   sourceFrames, &cheapTrickOption, spectrumPointers.data());
        D4C(input.data(), sourceSamples, fs, temporalPositions.data(), analysedF0.data(),
            sourceFrames, cheapTrickOption.fft_size, &d4cOption, aperiodicityPointers.data());

        std::vector<std::vector<double>> warpedSpectrum(static_cast<std::size_t>(targetFrames),
                                                         std::vector<double>(static_cast<std::size_t>(bins)));
        std::vector<std::vector<double>> warpedAperiodicity(static_cast<std::size_t>(targetFrames),
                                                             std::vector<double>(static_cast<std::size_t>(bins)));
        std::vector<const double*> warpedSpectrumPointers(static_cast<std::size_t>(targetFrames));
        std::vector<const double*> warpedAperiodicityPointers(static_cast<std::size_t>(targetFrames));
        for (int frame = 0; frame < targetFrames; ++frame)
        {
            const auto formant = curveAt(formantSemitones, frame, CurveKind::continuous);
            const auto formantRatio = std::pow(2.0, formant / 12.0);
            for (int bin = 0; bin < bins; ++bin)
            {
                warpedSpectrum[static_cast<std::size_t>(frame)][static_cast<std::size_t>(bin)] =
                    matrixAt(spectrum, sourceFramePositions[static_cast<std::size_t>(frame)],
                             static_cast<double>(bin) / formantRatio, true);
                warpedAperiodicity[static_cast<std::size_t>(frame)][static_cast<std::size_t>(bin)] =
                    std::clamp(matrixAt(aperiodicity,
                                        sourceFramePositions[static_cast<std::size_t>(frame)],
                                        static_cast<double>(bin), false), 0.001, 0.999999999999);
            }
            warpedSpectrumPointers[static_cast<std::size_t>(frame)] =
                warpedSpectrum[static_cast<std::size_t>(frame)].data();
            warpedAperiodicityPointers[static_cast<std::size_t>(frame)] =
                warpedAperiodicity[static_cast<std::size_t>(frame)].data();
        }

        std::vector<double> synthesized(static_cast<std::size_t>(targetSamples), 0.0);
        std::vector<double> noise(noiseOutput != nullptr ? static_cast<std::size_t>(targetSamples) : 0);
        SynthesisWithNoiseOutput(targetF0.data(), targetFrames, warpedSpectrumPointers.data(),
                  warpedAperiodicityPointers.data(), cheapTrickOption.fft_size,
                  period, fs, targetSamples, synthesized.data(), noise.empty() ? nullptr : noise.data());
        auto* destination = output.getWritePointer(channel);
        for (int sample = 0; sample < targetSamples; ++sample)
        {
            const auto value = synthesized[static_cast<std::size_t>(sample)];
            destination[sample] = std::isfinite(value) ? static_cast<float>(value) : 0.0f;
            if (noiseOutput != nullptr)
                noiseOutput->setSample(channel, sample, std::isfinite(noise[sample]) ? static_cast<float>(noise[sample]) : 0.0f);
        }
    }
    return output;
}
}
