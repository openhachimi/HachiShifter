#pragma once

#include "Mld5Renderer.h" // shared TimeMapPoint
#include <algorithm>
#include <cmath>
#include <limits>
#include <span>
#include <vector>

namespace hachi::backend
{
// The caller certifies both elements refer to the SAME full mono PCM buffer.
// This planner sees only geometry and sampled controls, not PCM or MPD data.
struct Mld5SampledJoinSource
{
    double sourceRate=0., outputRate=0.;
    int sourceSamples=0;
    bool sameMonoPcmVerified=false;
};

struct Mld5SampledJoinElement
{
    double startSeconds=0., sourceStartSeconds=0., durationSeconds=0.;
    int outputSamples=0;
    double periodResolution=0., ratioResolution=0.;
    float gain=1.f, formantSemitones=0.f;
    bool joinsNext=false;
    // Original supplied sampled functions, including any endpoint samples.
    std::span<const float> periods, playbackRatios;
    // Local output and source coordinates. Both ends must be explicit.
    std::span<const TimeMapPoint> timeMap;
};

struct Mld5SampledJoinPlan
{
    const char* error="No sampled join plan";
    double durationSeconds=0., sampleRate=0.;
    int outputSamples=0;
    double periodResolution=0., ratioResolution=0.;
    // Element gain is a compatibility discriminator, NOT a post-mix gain.
    float gain=1.f, formantSemitones=0.f;
    std::vector<float> periods, playbackRatios;
    std::vector<TimeMapPoint> timeMap;
    [[nodiscard]] explicit operator bool() const noexcept { return error==nullptr; }
};

namespace mld5_sampled_join_detail
{
inline constexpr int sampleLimit=100000000;
inline constexpr std::size_t controlLimit=5000000;
inline constexpr std::size_t anchorLimit=1000000;
inline constexpr double adjacencySeconds=1.e-4;
inline constexpr double identitySeconds=1.e-9;

inline bool strictlyForward(std::span<const TimeMapPoint> map)
{
    if(map.size()<2||map.size()>anchorLimit) return false;
    double previousTarget=-1., previousSource=-1.;
    for(const auto& point:map)
    {
        if(!std::isfinite(point.targetSeconds)||!std::isfinite(point.sourceSeconds)
            ||point.targetSeconds<0.||point.sourceSeconds<0.
            ||point.targetSeconds<=previousTarget||point.sourceSeconds<=previousSource) return false;
        previousTarget=point.targetSeconds;
        previousSource=point.sourceSeconds;
    }
    return true;
}

inline const char* validateElement(const Mld5SampledJoinElement& e,double rate)
{
    if(!std::isfinite(e.startSeconds)||e.startSeconds<0.
        ||!std::isfinite(e.sourceStartSeconds)||e.sourceStartSeconds<0.
        ||!std::isfinite(e.durationSeconds)||e.durationSeconds<=0.
        ||e.outputSamples<=0||e.outputSamples>sampleLimit
        ||std::round(e.durationSeconds*rate)!=e.outputSamples)
        return "Invalid sampled element span or output sample count";
    if(!std::isfinite(e.gain)||!std::isfinite(e.formantSemitones))
        return "Non-finite sampled element gain or formant";
    if(!strictlyForward(e.timeMap)||e.timeMap.front().targetSeconds!=0.
        ||e.timeMap.front().sourceSeconds!=0.||e.timeMap.back().targetSeconds!=e.durationSeconds)
        return "Sampled element needs a complete, strictly forward local clock";
    const auto valid=[](std::span<const float> values,double resolution){
        return !values.empty()&&values.size()<=controlLimit&&std::isfinite(resolution)&&resolution>0.
            &&std::all_of(values.begin(),values.end(),[](float value){return std::isfinite(value)&&value>0.f;});
    };
    if(!valid(e.periods,e.periodResolution)||!valid(e.playbackRatios,e.ratioResolution))
        return "Invalid stored period or playback-ratio samples";
    return nullptr;
}
}

// Narrow RE-51/52 contract. A refusal returns no arrays or partial plan. This
// is not the general host overlap/session planner, and does not derive ratios.
[[nodiscard]] inline Mld5SampledJoinPlan planMld5SampledJoin(const Mld5SampledJoinSource& source,
    const Mld5SampledJoinElement& left,const Mld5SampledJoinElement& right)
{
    using namespace mld5_sampled_join_detail;
    const auto refuse=[](const char* reason){Mld5SampledJoinPlan failure;failure.error=reason;return failure;};
    const auto rate=source.sourceRate;
    if(!source.sameMonoPcmVerified||!std::isfinite(rate)||rate<8000.||rate>384000.
        ||source.outputRate!=rate||source.sourceSamples<=0||source.sourceSamples>sampleLimit)
        return refuse("Shared full mono PCM at the same input and output rate is required");
    if(!left.joinsNext||right.joinsNext)
        return refuse("Only one explicit join between exactly two elements is supported");
    if(left.startSeconds!=0.||left.sourceStartSeconds!=0.)
        return refuse("The first element must start at output and source zero");
    if(const auto* error=validateElement(left,rate)) return refuse(error);
    if(const auto* error=validateElement(right,rate)) return refuse(error);
    if(left.gain!=right.gain||left.formantSemitones!=right.formantSemitones
        ||left.periodResolution!=right.periodResolution||left.ratioResolution!=right.ratioResolution)
        return refuse("Join requires equal gain, formant and sampled-function resolutions");

    const auto sourceSeam=left.timeMap.back().sourceSeconds;
    if(right.startSeconds<=0.||right.sourceStartSeconds<=0.
        ||std::abs(right.startSeconds-left.durationSeconds)>=adjacencySeconds
        ||std::abs(right.sourceStartSeconds-sourceSeam)>=adjacencySeconds)
        return refuse("Elements are not adjacent in target and source time");
    if(left.outputSamples>source.sourceSamples
        ||right.outputSamples!=source.sourceSamples-left.outputSamples)
        return refuse("Joined output sample count must equal the complete shared source count");
    if(left.periods.size()+right.periods.size()>controlLimit
        ||left.playbackRatios.size()+right.playbackRatios.size()>controlLimit
        ||left.timeMap.size()+right.timeMap.size()-1>anchorLimit)
        return refuse("Joined function or clock exceeds the planning budget");

    const auto duration=left.durationSeconds+right.durationSeconds;
    const auto rightSourceSpan=right.timeMap.back().sourceSeconds;
    const auto joinedSourceEnd=sourceSeam+rightSourceSpan;
    const auto fileEnd=double(source.sourceSamples)/rate;
    // Source adjacency is a separate test from whole-file support. Allow only
    // floating-point noise in the composed end, not the join's 100 us tolerance.
    const auto endNoise=8.*std::numeric_limits<double>::epsilon()*std::max(1.,fileEnd);
    if(!std::isfinite(joinedSourceEnd)||std::abs(joinedSourceEnd-fileEnd)>endNoise
        ||right.sourceStartSeconds+rightSourceSpan>fileEnd+endNoise
        ||std::abs(duration-fileEnd)>endNoise)
        return refuse("Join must consume the complete shared source with no out-of-file element");

    const auto identity=[](const Mld5SampledJoinElement& e){
        return e.timeMap.size()==2&&std::abs(e.timeMap.back().sourceSeconds-e.durationSeconds)<identitySeconds;
    };
    Mld5SampledJoinPlan plan;
    if(identity(left)&&identity(right))
        plan.timeMap={{0.,0.},{duration,duration}};
    else
    {
        plan.timeMap.reserve(left.timeMap.size()+right.timeMap.size()-1);
        plan.timeMap.insert(plan.timeMap.end(),left.timeMap.begin(),left.timeMap.end());
        // Right point zero would duplicate the seam. No other point is removed.
        for(const auto& point:right.timeMap.subspan(1))
            plan.timeMap.push_back({left.durationSeconds+point.targetSeconds,sourceSeam+point.sourceSeconds});
    }
    if(!strictlyForward(plan.timeMap)||std::abs(plan.timeMap.back().sourceSeconds-fileEnd)>endNoise)
        return refuse("Joined clock cannot represent the full forward source span");

    const auto append=[](std::span<const float> a,std::span<const float> b){
        std::vector<float> values;
        values.reserve(a.size()+b.size());
        values.insert(values.end(),a.begin(),a.end());
        values.insert(values.end(),b.begin(),b.end());
        return values;
    };
    plan.periods=append(left.periods,right.periods);
    plan.playbackRatios=append(left.playbackRatios,right.playbackRatios);
    plan.durationSeconds=duration;
    plan.sampleRate=rate;
    plan.outputSamples=source.sourceSamples;
    plan.periodResolution=left.periodResolution;
    plan.ratioResolution=left.ratioResolution;
    plan.gain=left.gain;
    plan.formantSemitones=left.formantSemitones;
    plan.error=nullptr;
    return plan;
}
}
