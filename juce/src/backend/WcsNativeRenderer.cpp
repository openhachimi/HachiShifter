#include "WcsNativeRenderer.h"
#include "WcsNeural.h"
#include <juce_dsp/juce_dsp.h>
#include <set>
#include "../../third_party/wcs_k0/wcs_k0.h"
#include "../../third_party/wcs_k1/wcs_k1.h"
#include "../../third_party/wcs_native/mo_voice.h"
#include "../../third_party/wcs_native/breath_gain.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>

extern "C"
{
#include <llsm.h>
float* llsm_synthesize_harmonic_frame_auto(llsm_soptions*,float*,float*,int,float,int);
int hachi_pk_source(llsm_chunk*);
int hachi_hn_glottal(float,float,float,float,float*,int);
int hachi_wcs_grains(float*,int,int,const float*,const float*,int,double);
}

namespace hachi::backend
{
namespace
{
using ChunkPtr = std::unique_ptr<llsm_chunk, decltype(&llsm_delete_chunk)>;
using AnalysisOptionsPtr = std::unique_ptr<llsm_aoptions, decltype(&llsm_delete_aoptions)>;
using SynthesisOptionsPtr = std::unique_ptr<llsm_soptions, decltype(&llsm_delete_soptions)>;
using OutputPtr = std::unique_ptr<llsm_output, decltype(&llsm_delete_output)>;

float curveAt(const std::vector<float>& curve, double frame, float fallback = 0.0f)
{
    if (curve.empty() || !std::isfinite(frame) || frame < 0.0) return fallback;
    const auto left = static_cast<std::size_t>(std::floor(frame));
    if (left >= curve.size()) return fallback;
    const auto right = std::min(left + 1, curve.size() - 1);
    const auto amount = static_cast<float>(frame - static_cast<double>(left));
    const auto a = curve[left];
    const auto b = curve[right];
    return std::isfinite(a) && std::isfinite(b) ? a + (b - a) * amount : fallback;
}

float midiToHz(float midi, double referencePitchHz)
{
    return midi > 0.0f && std::isfinite(midi) && std::isfinite(referencePitchHz)
        ? float(referencePitchHz * std::exp2((midi - 69.0f) / 12.0f)) : 0.0f;
}

bool validF0(float f0, double sampleRate)
{
    const auto maximum = static_cast<float>(std::min(8'000.0, sampleRate * 0.45));
    return f0 == 0.0f || (std::isfinite(f0) && f0 >= 40.0f && f0 < maximum);
}

double sourceTimeAt(const std::vector<TimeMapPoint>& map, double targetSeconds,
                    double sourceDuration, double targetDuration)
{
    if (map.size() < 2)
        return targetDuration > 1.0e-9
            ? juce::jlimit(0.0, sourceDuration,
                           targetSeconds / targetDuration * sourceDuration)
            : 0.0;
    auto right = std::upper_bound(map.begin(), map.end(), targetSeconds,
        [](double time,const TimeMapPoint& point)
        {
            return time < point.targetSeconds;
        });
    if (right == map.begin()) return juce::jlimit(0.0, sourceDuration, right->sourceSeconds);
    if (right == map.end()) return juce::jlimit(0.0, sourceDuration, map.back().sourceSeconds);
    const auto& left = *(right - 1);
    const auto span = right->targetSeconds - left.targetSeconds;
    const auto amount = span > 1.0e-9
        ? juce::jlimit(0.0, 1.0, (targetSeconds - left.targetSeconds) / span) : 0.0;
    return juce::jlimit(0.0, sourceDuration,
        left.sourceSeconds + (right->sourceSeconds - left.sourceSeconds) * amount);
}

double targetTimeAtSource(const std::vector<TimeMapPoint>& map, double sourceSeconds,
                          double sourceDuration, double targetDuration)
{
    if (map.size() < 2)
        return sourceDuration > 1.0e-9
            ? juce::jlimit(0.0, targetDuration,
                           sourceSeconds / sourceDuration * targetDuration)
            : 0.0;
    auto right = std::lower_bound(map.begin(), map.end(), sourceSeconds,
        [](const TimeMapPoint& point, double time)
        {
            return point.sourceSeconds < time;
        });
    if (right == map.begin()) return juce::jlimit(0.0, targetDuration, right->targetSeconds);
    if (right == map.end()) return juce::jlimit(0.0, targetDuration, map.back().targetSeconds);
    const auto& left = *(right - 1);
    const auto span = right->sourceSeconds - left.sourceSeconds;
    const auto amount = span > 1.0e-9
        ? juce::jlimit(0.0, 1.0, (sourceSeconds - left.sourceSeconds) / span) : 0.0;
    return juce::jlimit(0.0, targetDuration,
        left.targetSeconds + (right->targetSeconds - left.targetSeconds) * amount);
}

float circularInterpolate(float a, float b, float amount)
{
    const auto x = std::cos(a) + (std::cos(b) - std::cos(a)) * amount;
    const auto y = std::sin(a) + (std::sin(b) - std::sin(a)) * amount;
    return std::atan2(y, x);
}

void interpolateNoise(llsm_nmframe* destination, const llsm_nmframe* source, float amount)
{
    if (destination == nullptr || source == nullptr) return;
    const auto psdCount = std::min(destination->npsd, source->npsd);
    for (int index = 0; index < psdCount; ++index)
        destination->psd[index] += (source->psd[index] - destination->psd[index]) * amount;
    const auto channels = std::min(destination->nchannel, source->nchannel);
    for (int channel = 0; channel < channels; ++channel)
    {
        auto* destinationEnvelope = destination->eenv[channel];
        const auto* sourceEnvelope = source->eenv[channel];
        if (destinationEnvelope == nullptr || sourceEnvelope == nullptr) continue;
        destination->edc[channel] += (source->edc[channel] - destination->edc[channel]) * amount;
        const auto common = std::min(destinationEnvelope->nhar, sourceEnvelope->nhar);
        for (int harmonic = 0; harmonic < common; ++harmonic)
        {
            destinationEnvelope->ampl[harmonic] +=
                (sourceEnvelope->ampl[harmonic] - destinationEnvelope->ampl[harmonic]) * amount;
            destinationEnvelope->phse[harmonic] = circularInterpolate(
                destinationEnvelope->phse[harmonic], sourceEnvelope->phse[harmonic], amount);
        }
    }
}

void interpolateLayer1(llsm_container* destination, const llsm_container* source, float amount)
{
    if (destination == nullptr || source == nullptr || amount <= 0.0f) return;
    auto* destinationF0 = static_cast<float*>(llsm_container_get(destination, LLSM_FRAME_F0));
    const auto* sourceF0 = static_cast<const float*>(
        llsm_container_get(const_cast<llsm_container*>(source), LLSM_FRAME_F0));
    auto* destinationRd = static_cast<float*>(llsm_container_get(destination, LLSM_FRAME_RD));
    const auto* sourceRd = static_cast<const float*>(
        llsm_container_get(const_cast<llsm_container*>(source), LLSM_FRAME_RD));
    auto* destinationPhase = static_cast<float*>(llsm_container_get(destination, LLSM_FRAME_VSPHSE));
    const auto* sourcePhase = static_cast<const float*>(
        llsm_container_get(const_cast<llsm_container*>(source), LLSM_FRAME_VSPHSE));
    auto* destinationEnvelope = static_cast<float*>(llsm_container_get(destination, LLSM_FRAME_VTMAGN));
    const auto* sourceEnvelope = static_cast<const float*>(
        llsm_container_get(const_cast<llsm_container*>(source), LLSM_FRAME_VTMAGN));

    if (destinationF0 != nullptr && sourceF0 != nullptr)
    {
        if (*destinationF0 > 0.0f && *sourceF0 > 0.0f)
            *destinationF0 += (*sourceF0 - *destinationF0) * amount;
        else if (*sourceF0 > 0.0f && amount >= 0.5f)
            *destinationF0 = *sourceF0;
        else if (*destinationF0 > 0.0f && amount > 0.5f)
            *destinationF0 = 0.0f;
    }
    if (destinationRd != nullptr && sourceRd != nullptr)
        *destinationRd += (*sourceRd - *destinationRd) * amount;
    if (destinationPhase != nullptr && sourcePhase != nullptr)
    {
        const auto count = std::min(llsm_fparray_length(destinationPhase),
                                    llsm_fparray_length(const_cast<float*>(sourcePhase)));
        for (int index = 0; index < count; ++index)
            destinationPhase[index] = circularInterpolate(destinationPhase[index],
                                                          sourcePhase[index], amount);
    }
    if (destinationEnvelope != nullptr && sourceEnvelope != nullptr)
    {
        const auto count = std::min(llsm_fparray_length(destinationEnvelope),
                                    llsm_fparray_length(const_cast<float*>(sourceEnvelope)));
        for (int index = 0; index < count; ++index)
            destinationEnvelope[index] += (sourceEnvelope[index] - destinationEnvelope[index]) * amount;
    }
    interpolateNoise(static_cast<llsm_nmframe*>(llsm_container_get(destination, LLSM_FRAME_NM)),
        static_cast<const llsm_nmframe*>(llsm_container_get(
            const_cast<llsm_container*>(source), LLSM_FRAME_NM)), amount);
}

void shiftVocalTract(float* envelope, float semitones)
{
    if (envelope == nullptr || !std::isfinite(semitones)
        || std::abs(semitones) < 1.0e-4f) return;
    const auto count = llsm_fparray_length(envelope);
    if (count < 2) return;
    std::vector<float> original(envelope, envelope + count);
    const auto ratio = std::exp2(juce::jlimit(-24.0f, 24.0f, semitones) / 12.0f);
    for (int index = 0; index < count; ++index)
    {
        const auto sourceIndex = static_cast<float>(index) / ratio;
        const auto left = juce::jlimit(0, count - 1, static_cast<int>(std::floor(sourceIndex)));
        const auto right = std::min(count - 1, left + 1);
        const auto amount = juce::jlimit(0.0f, 1.0f, sourceIndex - static_cast<float>(left));
        envelope[index] = original[static_cast<std::size_t>(left)]
            + (original[static_cast<std::size_t>(right)] - original[static_cast<std::size_t>(left)])
                * amount;
    }
}

#include "WcsSynthesis.inc"
