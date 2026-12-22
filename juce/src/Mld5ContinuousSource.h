#pragma once
#include "NativeSourceTimeMap.h"
#include "backend/RenderService.h"
#include "backend/Mld5PiecewisePitch.h"
#include <array>
#include <map>
#include <numeric>

namespace hachi
{
struct Mld5ContinuousSourcePlan
{
    // Chronological, corresponding pairs; these point at the caller's immutable clips.
    std::vector<const ClipData*> clips;
    std::vector<backend::Mld5FileRenderRequest> requests;
    backend::Mld5FileRenderRequest merged;
    double startSeconds = 0, endSeconds = 0;
    bool sliceExpression = false;
    bool ready = false;
    juce::String error;
};

namespace mld5_continuous_detail
{
using Request = backend::Mld5FileRenderRequest;
using Curve = std::vector<float> Request::*;
inline constexpr std::array<Curve, 9> curves {{ &Request::sourceMidi, &Request::targetMidi,
    &Request::formantSemitones, &Request::noteGain, &Request::tension,
    &Request::breath, &Request::robustPitchCurve,&Request::mld5SourceMidiHint,&Request::mld5TargetMidiIntent }};
inline float control(const Request& r, std::size_t lane, double local)
{
    const auto& v = r.*curves[lane];
    if (v.empty()) return lane == 3 ? 1.f : lane == 1 ? control(r, 0, local) : 0.f;
    const double x = std::clamp(local / (r.framePeriodMs * .001), 0., double(v.size() - 1));
    const auto a = std::size_t(x), b = std::min(a + 1, v.size() - 1);
    if (lane == 6) return v[x - double(a) < .5 ? a : b]; // Note IDs are discrete.
    // Match Mld5Renderer's target-grid UV rule, never interpolate a fake F0.
    if ((lane < 2||lane>=7) && (v[a] <= 0 || v[b] <= 0)) return v[a];
    return v[a] + float(x - double(a)) * (v[b] - v[a]);
}
inline double sourceAt(const Request& r, double local)
{
    const auto& m = r.timeMap;
    if (m.empty()) return r.sourceOffsetSeconds + local / r.targetDurationSeconds * r.sourceDurationSeconds;
    auto hi = std::upper_bound(m.begin(), m.end(), local,
        [](double x, const auto& p) { return x < p.targetSeconds; });
    if (hi == m.begin()) ++hi;
    if (hi == m.end()) --hi;
    const auto& a = *(hi - 1); const auto& b = *hi;
    return r.sourceOffsetSeconds + a.sourceSeconds + (local - a.targetSeconds)
        * (b.sourceSeconds - a.sourceSeconds) / (b.targetSeconds - a.targetSeconds);
}
inline bool optionsMatch(const Request& a, const Request& b)
{
    return a.pitchBackend == b.pitchBackend && a.mld5UseNativeGrid == b.mld5UseNativeGrid
        && a.mld5SpliceBeforePitch == b.mld5SpliceBeforePitch && a.stretchAlgorithm == b.stretchAlgorithm
        && a.framePeriodMs == b.framePeriodMs && a.sourceRate == b.sourceRate
        && a.sourceBuffer == b.sourceBuffer && a.sourceAssembly == b.sourceAssembly
        && a.normalizeVolume == b.normalizeVolume && a.nsfSmoothPitchTransitions == b.nsfSmoothPitchTransitions
        && a.nsfNoiseProtection == b.nsfNoiseProtection && a.matchNsfSourceLevel == b.matchNsfSourceLevel
        && a.hifiganModelDirectory == b.hifiganModelDirectory && a.exportComponent == b.exportComponent
        && a.inference.requested == b.inference.requested && a.inference.deviceIndex == b.inference.deviceIndex
        && a.inference.intraOpThreads == b.inference.intraOpThreads
        && a.nsfIncrementalRender == b.nsfIncrementalRender
        && a.neuralGuardStartSeconds == b.neuralGuardStartSeconds && a.neuralGuardEndSeconds == b.neuralGuardEndSeconds
        && a.neighborEdgeF0Start == b.neighborEdgeF0Start && a.neighborEdgeF0End == b.neighborEdgeF0End;
}
inline void uniqueTimes(std::vector<double>& times)
{
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end(), [](double a, double b) { return std::abs(a-b) < 1.e-10; }), times.end());
}
inline const char* handoverIssue(const ClipData& a, const ClipData& b, double sourceAdvance,
                                const std::map<juce::String, juce::String>& ownerKeys)
{
    const auto ownerOf = [&](const ClipData& clip) -> const juce::String&
    {
        const auto found = ownerKeys.find(clip.id);
        return found == ownerKeys.end() ? clip.id : found->second;
    };
    const auto& owner = ownerOf(a);
    const bool sameOwner = owner.isNotEmpty() && owner == ownerOf(b);
    const bool sameUsage = a.materialSourceUsageGroupId.isNotEmpty()
        && a.materialSourceUsageGroupId == b.materialSourceUsageGroupId;
    if (!sameOwner && !sameUsage && !(a.glideConnectedToNext && b.glideConnectedFromPrevious))
        return "No physical-owner/source-use/bidirectional-glide identity";
    constexpr double epsilon = 1.e-9;
    const auto end = a.startSeconds + a.durationSeconds;
    if (b.startSeconds > end + epsilon) return "Target gap";
    if (sourceAdvance <= epsilon)
        return "Source offset does not advance to a new physical slice";
    if (b.startSeconds + b.durationSeconds <= end + epsilon)
        return "Contained or duplicated owner is a layer, not source continuation";
    return nullptr;
}
}

// No media reads, cache changes, curve editing or DSP. The caller owns grouping,
// one synthesis, slicing back to owners, and preventing double contribution.
[[nodiscard]] inline Mld5ContinuousSourcePlan planMld5ContinuousSource(
    const std::vector<const ClipData*>& clips,
    const std::vector<backend::Mld5FileRenderRequest>& requests,
    const std::map<juce::String, juce::String>& ownerKeys, double sourceSampleRate = 48000.)
{
    using namespace mld5_continuous_detail;
    Mld5ContinuousSourcePlan result;
    const auto fail = [&](const char* why) { Mld5ContinuousSourcePlan p; p.error = why; return p; };
    if (clips.size() < 2 || clips.size() != requests.size()) return fail("Need at least two corresponding clips/requests");
    if (!std::isfinite(sourceSampleRate) || sourceSampleRate <= 0) return fail("Invalid source sample rate");
    const double sampleTolerance = .5 / sourceSampleRate, epsilon = 1.e-9;
    if (!std::isfinite(sampleTolerance)) return fail("Invalid source sample tolerance");
    std::vector<std::size_t> order(clips.size()); std::iota(order.begin(), order.end(), 0);
    for (const auto* c : clips)
        if (!c || !std::isfinite(c->startSeconds) || !std::isfinite(c->durationSeconds)
            || !std::isfinite(c->sourceOffsetSeconds) || !std::isfinite(c->sourceDurationSeconds)
            || !std::isfinite(c->startSeconds + c->durationSeconds)) return fail("Null clip or non-finite clip geometry");
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return clips[a]->startSeconds < clips[b]->startSeconds; });
    juce::String materialId, fingerprint;
    for (const auto i : order)
    {
        const auto& c = *clips[i]; const auto& r = requests[i];
        const double sourceDuration = c.sourceDurationSeconds > epsilon ? c.sourceDurationSeconds : c.durationSeconds;
        if (!std::isfinite(c.startSeconds) || !std::isfinite(c.durationSeconds) || c.durationSeconds <= 0
            || !std::isfinite(r.targetDurationSeconds) || !std::isfinite(r.sourceDurationSeconds)
            || !std::isfinite(r.sourceOffsetSeconds) || !std::isfinite(r.sourceOffsetSeconds + r.sourceDurationSeconds)
            || r.sourceOffsetSeconds < 0 || r.sourceDurationSeconds <= 0
            || r.sourceFile == juce::File{} || r.sourceFile != c.sourceFile || !c.parts.empty()
            || std::abs(r.targetDurationSeconds - c.durationSeconds) > epsilon
            || std::abs(r.sourceOffsetSeconds - c.sourceOffsetSeconds) > epsilon
            || std::abs(r.sourceDurationSeconds - sourceDuration) > epsilon)
            return fail("Clip/request source or duration mismatch");
        if ((r.pitchBackend != backend::PitchRenderBackend::mld5 && r.pitchBackend != backend::PitchRenderBackend::psola) || r.sourceAssembly
            || !std::isfinite(r.framePeriodMs) || r.framePeriodMs <= 0
            || !std::isfinite(r.sourceRate) || r.sourceRate < 0 || !optionsMatch(requests[order.front()], r))
            return fail("Incompatible engine/options/frame periods");
        if (c.sourceFile != clips[order.front()]->sourceFile) return fail("Different physical source file");
        if (c.materialSourceFingerprint.isNotEmpty())
        {
            if (fingerprint.isNotEmpty() && fingerprint != c.materialSourceFingerprint) return fail("Different source fingerprints");
            fingerprint = c.materialSourceFingerprint;
        }
        for (const auto& note : c.notes) if (note.materialAudioId.isNotEmpty())
        {
            if (materialId.isNotEmpty() && materialId != note.materialAudioId) return fail("Different annotation variants");
            materialId = note.materialAudioId;
        }
        // Validate RAW anchors before any native helper could sort/max-repair them.
        const auto validMap = [&](const auto& map)
        {
            if (map.empty()) return true;
            if (map.size() < 2 || std::abs(map.front().targetSeconds) > epsilon
                || std::abs(map.back().targetSeconds - c.durationSeconds) > epsilon) return false;
            for (std::size_t k = 0; k < map.size(); ++k)
            {
                const auto& p = map[k];
                if (!std::isfinite(p.targetSeconds) || !std::isfinite(p.sourceSeconds)
                    || p.targetSeconds < -epsilon || p.targetSeconds > c.durationSeconds + epsilon
                    || p.sourceSeconds < -epsilon || p.sourceSeconds > r.sourceDurationSeconds + sampleTolerance
                    || (k && (p.targetSeconds <= map[k-1].targetSeconds || p.sourceSeconds <= map[k-1].sourceSeconds))) return false;
            }
            return true;
        };
        if (!validMap(c.sourceTimeMap) || !validMap(r.timeMap)) return fail("Non-forward or invalid source clock");
        const auto nativeMap = nativeSourceTimeMap(c);
        // Request map is already the LOCAL read-source clock: never apply it to F0 again.
        for (const auto& p : nativeMap)
            if (std::abs(sourceAt(r, p.targetSeconds) - c.sourceOffsetSeconds - p.sourceSeconds) > sampleTolerance)
                return fail("Request/native source clock mismatch");
        for (const auto& p : r.timeMap)
            if (std::abs(sourceAt(r, p.targetSeconds) - c.sourceOffsetSeconds - nativeSourceTimeAt(nativeMap, p.targetSeconds)) > sampleTolerance)
                return fail("Request/native middle source clock mismatch");
        for (const auto member : curves) for (const float value : r.*member)
            if (!std::isfinite(value)) return fail("Non-finite authored control");
        if (r.targetDurationSeconds / (r.framePeriodMs * .001) > 10000000.) return fail("Excessive control grid");
        result.clips.push_back(&c); result.requests.push_back(r);
    }
    result.startSeconds = result.clips.front()->startSeconds;
    result.endSeconds = result.startSeconds;
    double sourceBegin = result.requests.front().sourceOffsetSeconds, sourceEnd = sourceBegin;
    for (std::size_t i = 0; i < result.clips.size(); ++i)
    {
        const auto& c = *result.clips[i]; const auto& r = result.requests[i];
        if (i)
        {
            const auto& previous = *result.clips[i-1];
            if (const auto* issue = handoverIssue(previous, c,
                r.sourceOffsetSeconds - result.requests[i-1].sourceOffsetSeconds, ownerKeys)) return fail(issue);
        }
        for (std::size_t j = 0; j < i; ++j)
        {
            const auto& p = *result.clips[j]; const auto& q = result.requests[j];
            const double from = c.startSeconds, to = std::min(c.startSeconds + c.durationSeconds, p.startSeconds + p.durationSeconds);
            if (to < from - epsilon) continue;
            std::vector<double> knots { from, std::max(from, to) };
            const auto add = [&](double t) { if (t > from && t < to) knots.push_back(t); };
            for (const auto& point : r.timeMap) add(c.startSeconds + point.targetSeconds);
            for (const auto& point : q.timeMap) add(p.startSeconds + point.targetSeconds);
            for (const auto pair : { std::make_pair(&c, &r), std::make_pair(&p, &q) })
                for (std::size_t k = 0; double(k) * pair.second->framePeriodMs * .001 < pair.first->durationSeconds; ++k)
                    add(pair.first->startSeconds + double(k) * pair.second->framePeriodMs * .001);
            uniqueTimes(knots);
            // Also sample interval interiors: UV control interpolation has one-sided steps.
            const auto nodes = knots;
            for (std::size_t k = 1; k < nodes.size(); ++k)
            {
                knots.push_back(nodes[k-1] + (nodes[k] - nodes[k-1]) * .25);
                knots.push_back(nodes[k-1] + (nodes[k] - nodes[k-1]) * .75);
            }
            for (const double t : knots)
            {
                if (std::abs(sourceAt(r, t-c.startSeconds) - sourceAt(q, t-p.startSeconds)) > sampleTolerance)
                    return fail("Conflicting overlapping/boundary source clock");
                // A mere touch may join different notes; no positive overlap to reconcile.
                if (to <= from + epsilon){
                    for(size_t lane=3;lane<=5;++lane)
                        if(std::abs(control(r,lane,t-c.startSeconds)-control(q,lane,t-p.startSeconds))>1.e-5f)
                            result.sliceExpression=true;
                    continue;
                }
                for (std::size_t lane = 0; lane < curves.size(); ++lane)
                    if (std::abs(control(r,lane,t-c.startSeconds) - control(q,lane,t-p.startSeconds)) > 1.e-5f)
                    {
                        if (lane >= 3 && lane <= 5) result.sliceExpression=true;
                        else return fail("Conflicting pitch, formant or source controls in overlap");
                    }
            }
        }
        result.endSeconds = std::max(result.endSeconds, c.startSeconds + c.durationSeconds);
        sourceEnd = std::max(sourceEnd, r.sourceOffsetSeconds + r.sourceDurationSeconds);
    }
    result.merged = result.requests.front(); auto& merged = result.merged;
    merged.sourceOffsetSeconds = sourceBegin; merged.sourceDurationSeconds = sourceEnd - sourceBegin;
    merged.targetDurationSeconds = result.endSeconds - result.startSeconds;
    merged.isGlideMerged = true; // Preserve the validated common backend from the first request.
    merged.preserveUneditedSource = std::all_of(result.requests.begin(),result.requests.end(),[](const auto& r){ return r.preserveUneditedSource; });
    merged.timeMap.clear();
    std::vector<double> times;
    for (std::size_t i = 0; i < result.clips.size(); ++i)
    {
        const auto& c = *result.clips[i]; times.push_back(c.startSeconds); times.push_back(c.startSeconds + c.durationSeconds);
        for (const auto& p : result.requests[i].timeMap) times.push_back(c.startSeconds + p.targetSeconds);
    }
    uniqueTimes(times);
    const auto ownerAt = [&](double t)
    {
        std::size_t i = 0;
        while (i + 1 < result.clips.size() && t > result.clips[i]->startSeconds + result.clips[i]->durationSeconds + epsilon) ++i;
        return i; // All overlaps were proved equal; choose, never average.
    };
    for (const double t : times)
    {
        const auto i = ownerAt(t);
        backend::TimeMapPoint point { t-result.startSeconds, sourceAt(result.requests[i], t-result.clips[i]->startSeconds)-sourceBegin };
        if (!merged.timeMap.empty() && (point.targetSeconds <= merged.timeMap.back().targetSeconds
            || point.sourceSeconds <= merged.timeMap.back().sourceSeconds)) return fail("Merged clock is not strictly forward");
        merged.timeMap.push_back(point);
    }
    const double step = merged.framePeriodMs * .001;
    const double frames = std::ceil(merged.targetDurationSeconds / step) + 1;
    if (!std::isfinite(frames) || frames > 10000000.) return fail("Excessive merged control grid");
    for (const auto member : curves) (merged.*member).clear();
    std::vector<std::size_t> noteBases(result.clips.size(), 0);
    for (std::size_t i = 1; i < result.clips.size(); ++i)
        noteBases[i] = noteBases[i-1] + result.clips[i-1]->notes.size();
    for (std::size_t frame = 0; frame < std::size_t(frames); ++frame)
    {
        const double t = result.startSeconds + std::min(merged.targetDurationSeconds, double(frame)*step);
        const auto i = ownerAt(t);
        for (std::size_t lane = 0; lane < curves.size(); ++lane)
        {
            auto value = control(result.requests[i], lane, t-result.clips[i]->startSeconds);
            if (lane == 6 && value > 0.f) value += static_cast<float>(noteBases[i]);
            (merged.*curves[lane]).push_back(value);
        }
    }
    if(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_PIECEWISE_PITCH",{})=="1"
        && merged.mld5UseNativeGrid && merged.targetDurationSeconds<=10.)
    {
        auto exact=std::make_shared<backend::Mld5PiecewisePitch>();
        const auto positive=[](const auto& lane){return !lane.empty()&&std::all_of(lane.begin(),lane.end(),[](float f){return f>0.f;});};
        for(std::size_t i=0;i<result.clips.size();++i)
        {
            const auto& clip=*result.clips[i];const auto& request=result.requests[i];
            if(!positive(request.sourceMidi)||!positive(request.targetMidi)){exact->sections.clear();break;}
            exact->sections.push_back({clip.startSeconds-result.startSeconds,
                clip.startSeconds+clip.durationSeconds-result.startSeconds,step,request.sourceMidi,request.targetMidi});
        }
        if(exact->valid())merged.diagnosticPiecewisePitch=std::move(exact);
    }
    if(result.sliceExpression){
        merged.noteGain.clear();
        merged.tension.clear();
        merged.breath.clear();
    }
    result.ready = true; return result;
}
}
