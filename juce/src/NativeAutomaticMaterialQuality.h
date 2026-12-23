#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace hachi
{
inline constexpr const char* nativeAutomaticMaterialQualityEpoch="native-auto-215-quality-2";
inline constexpr const char* nativeAutomaticCOnlyProvenance="native-auto-215-quality-2:c-only";
inline constexpr const char* nativeAutomaticLegacyCOnlyProvenance="native-auto-215-quality-1:c-only";
inline bool nativeAutomaticCOnlyMarker(const juce::String& marker)
{return marker==nativeAutomaticCOnlyProvenance||marker==nativeAutomaticLegacyCOnlyProvenance;}
// Value receipt for NEW automatic operations only. Empty epoch is the legacy
// default for old callers/manual replacements; no saved author clock is changed.
struct NativeAutomaticMaterialQualityPolicy
{
    juce::String epoch;
    // PREFERRED stretch band, not a coverage gate: exceeding it only ranks the
    // source lower (UTAU-style resampler stretching still sings the note). A
    // normal note must never become silent merely for being longer than its
    // shortest source, which is what the old hard gate did.
    double maximumElasticStretchRatio=2.5;
    // Absolute representability ceiling. Beyond this the source no longer
    // describes the target at all; the note is honestly reported as uncovered.
    double hardMaximumElasticStretchRatio=16;
    double maximumPrefixTailFraction=.25,maximumLeadTailFraction=.5;
    double minimumTargetPrefixSeconds=.001;
    double minimumConsonantTargetSeconds=.030,defaultEstimatedTailSeconds=.060;
    // 1.0 = never shorten the source consonant for timing: like UTAU's oto fixed
    // consonant, the attack keeps its natural length and any shortfall is taken
    // from the lead/overlap instead of eating the articulation.
    double minimumNaturalConsonantFraction=1;
    double maximumPrefixLeadOverrunSeconds=.045;
    // User policy: a scored mora is never left silent for a pronunciation or
    // timing-budget reason. It travels with the batch (every choice/bridge already
    // carries this policy) so Index, Plan and the apply preflight agree exactly.
    bool coverEveryScoredNote=false;
    // Compatibility-only incoming lead cap. OFF by default: incoming pre-P C
    // does not measure the following note's V, nor the preceding note's actual
    // shared-clock budget. A positive value explicitly opts into the old cap.
    double maximumIncomingLeadFraction=0;
    // Selection policy, NOT acoustic truth or a voiced-F0 requirement. A shared
    // chain must leave this length-aware contiguous V/support budget per mora.
    // No source C/V is cut or rescaled to satisfy this preference.
    double minimumArticulationTargetSeconds=.030,minimumArticulationNoteFraction=.20;
    bool operator==(const NativeAutomaticMaterialQualityPolicy&) const=default;
};
inline bool nativeAutomaticQualityActive(const NativeAutomaticMaterialQualityPolicy& policy)
{return policy.epoch.isNotEmpty();}
inline bool validateNativeAutomaticQualityPolicy(const NativeAutomaticMaterialQualityPolicy& policy,juce::String& error)
{
    if(!nativeAutomaticQualityActive(policy))return true;
    if(policy.epoch!=nativeAutomaticMaterialQualityEpoch){error="Unsupported native automatic quality policy epoch";return false;}
    if(!std::isfinite(policy.maximumElasticStretchRatio)||policy.maximumElasticStretchRatio<1
        ||!std::isfinite(policy.hardMaximumElasticStretchRatio)||policy.hardMaximumElasticStretchRatio<policy.maximumElasticStretchRatio
        ||!std::isfinite(policy.maximumPrefixTailFraction)||policy.maximumPrefixTailFraction<=0||policy.maximumPrefixTailFraction>1
        ||!std::isfinite(policy.maximumLeadTailFraction)||policy.maximumLeadTailFraction<=0||policy.maximumLeadTailFraction>1
        ||!std::isfinite(policy.minimumTargetPrefixSeconds)||policy.minimumTargetPrefixSeconds<.001||policy.minimumTargetPrefixSeconds>.070
        ||!std::isfinite(policy.minimumConsonantTargetSeconds)||policy.minimumConsonantTargetSeconds<.030
        ||!std::isfinite(policy.defaultEstimatedTailSeconds)||policy.defaultEstimatedTailSeconds<=0
        ||!std::isfinite(policy.minimumNaturalConsonantFraction)||policy.minimumNaturalConsonantFraction<.75||policy.minimumNaturalConsonantFraction>1
        ||!std::isfinite(policy.maximumPrefixLeadOverrunSeconds)||policy.maximumPrefixLeadOverrunSeconds<0||policy.maximumPrefixLeadOverrunSeconds>.060
        ||!std::isfinite(policy.maximumIncomingLeadFraction)||policy.maximumIncomingLeadFraction<0||policy.maximumIncomingLeadFraction>1
        ||!std::isfinite(policy.minimumArticulationTargetSeconds)||policy.minimumArticulationTargetSeconds<0||policy.minimumArticulationTargetSeconds>.100
        ||!std::isfinite(policy.minimumArticulationNoteFraction)||policy.minimumArticulationNoteFraction<0||policy.minimumArticulationNoteFraction>1)
    {error="Invalid native automatic quality policy";return false;}
    return true;
}
inline double nativeAutomaticConsonantMinimum(double naturalTarget,const NativeAutomaticMaterialQualityPolicy& policy)
{return std::max(policy.minimumConsonantTargetSeconds,policy.minimumNaturalConsonantFraction*naturalTarget);}
struct NativeArticulationBudget
{
    bool known=false,supportMeasured=false,kernelKnown=false;
    double targetVSeconds=0,longestTargetVSeconds=0;
    double targetSupportSeconds=0,longestTargetSupportSeconds=0;
    double targetKernelSeconds=0,longestTargetKernelSeconds=0;
    double requiredTargetVSeconds=0,shortfallSeconds=0;
    bool usable() const {return known&&shortfallSeconds<=1.e-9;}
    bool operator==(const NativeArticulationBudget&) const=default;
};
inline double nativeRequiredArticulationSeconds(double duration,const NativeAutomaticMaterialQualityPolicy& policy)
{return std::min(policy.minimumArticulationTargetSeconds,std::max(0.,duration)*policy.minimumArticulationNoteFraction);}
struct NativeElasticClockBudget
{
    double sourceSeconds=0,targetSeconds=0,targetTailSeconds=0;
    bool known=false,tailEstimated=false;
};
inline std::optional<double> nativeElasticStretchRatio(const NativeElasticClockBudget& budget)
{
    if(!budget.known||!std::isfinite(budget.sourceSeconds)||!std::isfinite(budget.targetSeconds)
        ||budget.sourceSeconds<0||budget.targetSeconds<0)return {};
    if(budget.sourceSeconds<=0)return budget.targetSeconds>0?std::optional<double>(std::numeric_limits<double>::infinity()):std::nullopt;
    return budget.targetSeconds/budget.sourceSeconds;
}
inline bool validateNativeElasticBudget(const NativeElasticClockBudget& budget,const NativeAutomaticMaterialQualityPolicy& policy,juce::String& error)
{
    if(!validateNativeAutomaticQualityPolicy(policy,error))return false;
    if(!nativeAutomaticQualityActive(policy))return true;
    if(!budget.known||!std::isfinite(budget.sourceSeconds)||!std::isfinite(budget.targetSeconds)||!std::isfinite(budget.targetTailSeconds)
        ||budget.sourceSeconds<0||budget.targetSeconds<0||budget.targetTailSeconds<0)
    {error="Missing/invalid actual elastic-clock budget";return false;}
    const auto ratio=nativeElasticStretchRatio(budget);
    // Only the absolute ceiling rejects coverage; the preferred band is a rank
    // cost (see nativeElasticStretchPenalty), matching UTAU resampler behavior.
    if(ratio&&(!std::isfinite(*ratio)||*ratio>policy.hardMaximumElasticStretchRatio+1.e-9))
    {error="stretchLimit";return false;}
    return true;
}
// True when a legal source exists but lies outside the preferred band. Callers
// report this as an explicit quality warning, never as a silent/missing note.
inline bool nativeElasticStretchPreferred(const NativeElasticClockBudget& budget,const NativeAutomaticMaterialQualityPolicy& policy)
{
    const auto ratio=nativeElasticStretchRatio(budget);
    return ratio&&std::isfinite(*ratio)&&*ratio>policy.maximumElasticStretchRatio+1.e-9&&*ratio<=policy.hardMaximumElasticStretchRatio+1.e-9;
}
inline double nativeElasticStretchPenalty(const NativeElasticClockBudget& budget,double weight)
{
    const auto ratio=nativeElasticStretchRatio(budget);if(!ratio||!std::isfinite(*ratio))return 0;
    const auto excess=std::max(0.,*ratio-1.);return weight*excess*excess;
}

enum class NativePitchSupportStatus {unknown,measured,fullUV,insufficient};
struct NativePitchSupportEvidence
{
    NativePitchSupportStatus status=NativePitchSupportStatus::unknown;
    std::optional<double> voicedFraction,unvoicedFraction,longestUnvoicedSeconds,detrendedResidualCents,slowDriftCents;
    std::size_t observedPoints=0,voicedPoints=0;
    double coveredSeconds=0;
    bool operator==(const NativePitchSupportEvidence&) const=default;
};
// Only consumes a previously complete/SHA-verified raw reference. Nearest-grid
// support bins preserve explicit UV; gaps >20 ms remain UNOBSERVED, not filled.
// OLS/MAD use the existing without-vibrato baseline: raw vibrato is not erased,
// rendered differently, or mislabeled phonetic clarity. No PCM, models or IO.
template<class Points>
NativePitchSupportEvidence measureNativePitchSupport(const Points& points,double begin,double end)
{
    NativePitchSupportEvidence out;
    if(points.empty()||!std::isfinite(begin)||!std::isfinite(end)||begin<0||end<=begin)return out;
    out.status=NativePitchSupportStatus::insufficient;
    if(begin<points.front().sourceSeconds-1.e-8||end>points.back().sourceSeconds+1.e-8)return out;
    constexpr double gap=.020,minimumSeconds=.015;
    struct Observation{double time,midi,weight;};std::vector<Observation> voiced;
    const auto first=std::lower_bound(points.begin(),points.end(),begin,[](const auto& p,double time){return p.sourceSeconds<time;});
    auto start=std::size_t(first-points.begin());if(start) --start;
    double voicedSeconds=0,uvRun=0,longestUV=0,lastUVEnd=-1;
    for(auto i=start;i<points.size();++i)
    {
        const auto& p=points[i];const auto t=p.sourceSeconds;if(t>end+gap)break;
        if(!std::isfinite(t)||(i&&t<=points[i-1].sourceSeconds))return out;
        if(i&&t-points[i-1].sourceSeconds>gap&&points[i-1].sourceSeconds<end&&t>begin)return out;
        double a=t,b=t;
        if(i&&t-points[i-1].sourceSeconds<=gap)a=(t+points[i-1].sourceSeconds)*.5;
        if(i+1<points.size()&&points[i+1].sourceSeconds-t<=gap)b=(t+points[i+1].sourceSeconds)*.5;
        const auto lo=std::max(begin,a),hi=std::min(end,b);const auto weight=hi-lo;if(weight<=0)continue;
        ++out.observedPoints;out.coveredSeconds+=weight;
        if(p.voiced)
        {
            if(!std::isfinite(p.withoutVibratoMidi)||p.withoutVibratoMidi<0||p.withoutVibratoMidi>127)return out;
            ++out.voicedPoints;voicedSeconds+=weight;voiced.push_back({t-begin,double(p.withoutVibratoMidi),weight});uvRun=0;
        }
        else{if(lo>lastUVEnd+1.e-8)uvRun=0;uvRun+=weight;longestUV=std::max(longestUV,uvRun);lastUVEnd=hi;}
    }
    const auto duration=end-begin;
    if(out.observedPoints<3||duration<minimumSeconds||out.coveredSeconds<duration*.95)return out;
    if(out.voicedPoints==0){out.status=NativePitchSupportStatus::fullUV;out.voicedFraction=0;out.unvoicedFraction=1;out.longestUnvoicedSeconds=longestUV;return out;}
    if(out.voicedPoints<3)return out;
    double time=0,midi=0;
    for(const auto& p:voiced){time+=p.time*p.weight;midi+=p.midi*p.weight;}time/=voicedSeconds;midi/=voicedSeconds;
    double covariance=0,variance=0;
    for(const auto& p:voiced){covariance+=(p.time-time)*(p.midi-midi)*p.weight;variance+=(p.time-time)*(p.time-time)*p.weight;}
    const auto slope=variance>1.e-15?covariance/variance:0.;
    std::vector<std::pair<double,double>> residuals;residuals.reserve(voiced.size());
    for(const auto& p:voiced)residuals.push_back({std::abs(p.midi-(midi+slope*(p.time-time)))*100.,p.weight});
    std::sort(residuals.begin(),residuals.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    double accumulated=0,mad=0;for(const auto& p:residuals){accumulated+=p.second;if(accumulated>=voicedSeconds*.5){mad=p.first;break;}}
    out.status=NativePitchSupportStatus::measured;out.voicedFraction=juce::jlimit(0.,1.,voicedSeconds/out.coveredSeconds);
    out.unvoicedFraction=1-*out.voicedFraction;out.longestUnvoicedSeconds=longestUV;
    out.detrendedResidualCents=mad;out.slowDriftCents=std::abs(slope)*duration*100.;return out;
}
}
