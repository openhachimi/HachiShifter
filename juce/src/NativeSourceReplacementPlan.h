#pragma once
#include "ProjectModel.h"
#include "MaterialPronunciationCatalog.h"
#include "PronunciationTiming.h"
#include "NativeSourceSustain.h"
#include "NativeAutomaticMaterialQuality.h"
#include "NativeMaterialAudibility.h"
#include "backend/UtauRenderer.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace hachi
{
// Pure source-clock planning for explicit score-to-material replacement. No
// project/editor/writer/player exists here; ProjectModel remains the committer.
struct NativeScoreMaterialSource
{
    juce::String noteId,audioId,regionId;
    juce::File audio;
    SampleRegionSetting row;
    std::shared_ptr<const std::vector<SampleRegionSetting>> completeRows;
    double scoreStart=0,scoreDuration=0;
    bool preutteranceKnown=false;
    double targetPreutterance=0;
    double consonantVelocity=100;
    juce::String retainedNextRegion;
    std::optional<NativeSustainEvidence> sustainEvidence; // validated physical SHA by the committer
    // Explicit low-level plans historically specify this value. Import adapters
    // MUST set false for absent USTX/MIDI speed instead of inventing authored 100.
    bool consonantVelocityKnown=true;
    NativeAutomaticMaterialQualityPolicy automaticQuality; // empty preserves manual/legacy clocks
};
struct NativeScoreMaterialGroup
{
    std::vector<std::size_t> members;
    double sourceBegin=0,sourceEnd=0,targetBegin=0,targetEnd=0;
    // Absolute source coordinates and parent-local target coordinates.
    std::vector<SourceTimePoint> clock;
    bool prefixBudgetEstimated=false,zeroPrefix=false,compressedC=false;
    double prefixMaximumLead=0,targetConsonantSeconds=0,targetPrefixSeconds=0;
    double prefixBudgetOverrunSeconds=0,naturalConsonantTargetSeconds=0;
    // Velocity whose exp2 scale produced targetConsonantSeconds from the natural
    // consonant. Recorded so the project can display the effective value.
    double consonantVelocityUsed=100; // bridge-clock scalar only; score groups use memberConsonants
    struct MemberConsonant
    {
        std::size_t memberIndex=0; // index into the planner's input nodes
        double targetConsonantSeconds=0,naturalConsonantSeconds=0,effectiveVelocity=100;
        bool authoredVelocity=false,explicitPreutterance=false;
    };
    std::vector<MemberConsonant> memberConsonants;
};
// Actual per-note V occupancy through the approved physical clock. Contiguous
// intervals merge only when touching; gaps, other phoneme roles, and quiet PCM
// bins never become one invented kernel. UV/whisper needs no voiced F0. This is
// a selection receipt, not a second clock, PCM edit, or articulation detector.
inline NativeArticulationBudget nativeScoreArticulationBudget(const NativeScoreMaterialSource& node,
    const NativeScoreMaterialGroup& group,const NativeMaterialRmsProfile* pcm=nullptr)
{
    NativeArticulationBudget out;
    if(group.clock.size()<2||!std::isfinite(node.scoreStart)||!std::isfinite(node.scoreDuration)||node.scoreDuration<=0)return out;
    const auto timing=pronunciationTimingFor(node.row);const auto scoreEnd=node.scoreStart+node.scoreDuration;
    out.requiredTargetVSeconds=nativeRequiredArticulationSeconds(node.scoreDuration,node.automaticQuality);
    using Span=std::pair<double,double>;std::vector<Span> vowels,support,kernel;
    const auto add=[&](std::vector<Span>& spans,double a,double b)
    {
        a=std::max(a,group.clock.front().sourceSeconds);b=std::min(b,group.clock.back().sourceSeconds);
        if(b<=a)return;
        const auto from=std::max(node.scoreStart,nativeTargetTimeAt(group.clock,a));
        const auto to=std::min(scoreEnd,nativeTargetTimeAt(group.clock,b));
        if(to>from)spans.emplace_back(from,to);
    };
    bool completePCM=pcm&&std::isfinite(pcm->frameSeconds)&&pcm->frameSeconds>0&&!pcm->rms.empty();
    juce::String evidenceError;
    out.kernelKnown=node.sustainEvidence&&validateNativeSustainEvidence(*node.sustainEvidence,node.row,node.sustainEvidence->audioSha256,evidenceError);
    for(const auto& segment:pronunciationSegmentsFor(node.row))if(segment.role==NativeSegmentRole::vowel)
    {
        const auto a=timing.sourceStartSeconds+segment.sourceStartSeconds,b=timing.sourceStartSeconds+segment.sourceEndSeconds;
        add(vowels,a,b);
        if(out.kernelKnown)add(kernel,std::max(a,node.sustainEvidence->bodyBegin),std::min(b,node.sustainEvidence->bodyEnd));
        if(!completePCM)continue;
        const auto from=std::max({a,group.clock.front().sourceSeconds,nativeSourceTimeAt(group.clock,node.scoreStart)});
        const auto to=std::min({b,group.clock.back().sourceSeconds,nativeSourceTimeAt(group.clock,scoreEnd)});
        if(to<=from)continue;
        const auto body=nativeMaterialBodyEvidence(*pcm,from,to);
        if(!body.known){completePCM=false;continue;}
        // Reuse the existing PCM evidence on each original RMS bin. No F0 gate,
        // interpolation across quiet gaps, absolute loudness floor, or new DSP.
        const auto first=std::size_t(std::floor(from/pcm->frameSeconds));
        const auto last=std::min(pcm->rms.size(),std::size_t(std::ceil(to/pcm->frameSeconds)));
        for(auto i=first;i<last;++i)
        {
            const auto lo=std::max(from,i*pcm->frameSeconds),hi=std::min(to,(i+1)*pcm->frameSeconds);
            if(hi<=lo)continue;
            const auto bin=nativeMaterialBodyEvidence(*pcm,lo,hi);
            if(!bin.known){completePCM=false;break;}
            if(bin.activeSeconds>=(hi-lo)*.5)add(support,lo,hi);
        }
    }
    const auto measure=[](std::vector<Span>& spans,double& total,double& longest)
    {
        std::sort(spans.begin(),spans.end());double begin=0,end=0;bool have=false;
        for(const auto& span:spans)
        {
            if(have&&span.first>end+1.e-9){total+=end-begin;longest=std::max(longest,end-begin);have=false;}
            if(!have){begin=span.first;end=span.second;have=true;}else end=std::max(end,span.second);
        }
        if(have){total+=end-begin;longest=std::max(longest,end-begin);}
    };
    measure(vowels,out.targetVSeconds,out.longestTargetVSeconds);
    measure(kernel,out.targetKernelSeconds,out.longestTargetKernelSeconds);
    out.supportMeasured=completePCM;
    if(completePCM)measure(support,out.targetSupportSeconds,out.longestTargetSupportSeconds);
    const auto available=completePCM?std::min(out.longestTargetVSeconds,out.longestTargetSupportSeconds):out.longestTargetVSeconds;
    out.shortfallSeconds=std::max(0.,out.requiredTargetVSeconds-available);out.known=true;return out;
}
// Shared exact budget authority for Index and Model. It intersects existing
// elastic V zones with the ACTUAL approved source clock and score interval; no
// whole-WAV duration estimate or target-duration/source-row shortcut is used.
inline NativeElasticClockBudget nativeScoreElasticBudget(const NativeScoreMaterialSource& node,
    const NativeScoreMaterialGroup& group,bool respectActualProtection=true)
{
    NativeElasticClockBudget out;if(group.clock.size()<2||!std::isfinite(node.scoreStart)||!std::isfinite(node.scoreDuration)||node.scoreDuration<=0)return out;
    const auto timing=pronunciationTimingFor(node.row);const auto scoreEnd=node.scoreStart+node.scoreDuration;
    const auto from=nativeSourceTimeAt(group.clock,node.scoreStart),to=nativeSourceTimeAt(group.clock,scoreEnd);
    auto evidence=node.sustainEvidence;
    if(respectActualProtection&&evidence&&!nativeSustainClockIsCanonical(node.row,*evidence,group.clock,0))evidence.reset();
    for(const auto& segment:nativeSustainSegmentsFor(node.row,evidence))if(segment.role==NativeSegmentRole::vowel&&segment.stretchable)
    {
        const auto a=std::max(timing.sourceStartSeconds+segment.sourceStartSeconds,from),b=std::min(timing.sourceStartSeconds+segment.sourceEndSeconds,to);
        if(b<=a)continue;const auto targetA=nativeTargetTimeAt(group.clock,a),targetB=nativeTargetTimeAt(group.clock,b);
        out.sourceSeconds+=b-a;out.targetSeconds+=targetB-targetA;
        out.targetTailSeconds+=std::max(0.,std::min(scoreEnd,targetB)-std::max(node.scoreStart+node.scoreDuration*.5,targetA));
    }
    out.tailEstimated=!evidence.has_value();
    if(out.tailEstimated)
    {
        // Without a measured sustain partition, V support is estimated from
        // the author's V span through the same actual clock, not declared zero.
        out.targetTailSeconds=0;
        for(const auto& segment:pronunciationSegmentsFor(node.row))if(segment.role==NativeSegmentRole::vowel)
        {
            const auto a=std::max(timing.sourceStartSeconds+segment.sourceStartSeconds,from),b=std::min(timing.sourceStartSeconds+segment.sourceEndSeconds,to);
            if(b>a)out.targetTailSeconds+=std::max(0.,std::min(scoreEnd,nativeTargetTimeAt(group.clock,b))-std::max(node.scoreStart+node.scoreDuration*.5,nativeTargetTimeAt(group.clock,a)));
        }
    }
    out.known=true;return out;
}
// Source C is protected at its natural speed unless the author supplied a
// velocity. For an unknown velocity, a short preceding note supplies the same
// bounded 80% lead-in budget used by automatic bridge placement. This is a
// documented native timing policy, NOT a claim to reverse-engineer Melodyne's
// proprietary phonetic predictor. Velocity <-> attack slope uses the existing
// exp2 mapping also used to import Melodyne's measured attack slope.
inline double nativeConsonantTargetScale(double sourceConsonant,double previousDuration,
    double fixedPrefix,double velocity,bool velocityKnown)
{
    if(velocityKnown)return backend::consonantVelocityScale(velocity);
    if(sourceConsonant<=1.e-9||!std::isfinite(previousDuration)||previousDuration<=0)return 1.0;
    const auto available=previousDuration*.8-fixedPrefix;
    if(available<=1.e-9)return 0.0;
    return std::min(1.0,available/sourceConsonant);
}
inline bool planNativeAutomaticBridgeClock(const SampleRegionSetting& row,double rightStart,double rightDuration,
    double previousDuration,double velocity,bool velocityKnown,NativeScoreMaterialGroup& output,juce::String& error,
    std::optional<double> leftElasticTail=std::nullopt,const NativeAutomaticMaterialQualityPolicy& quality={},bool tailEstimated=false)
{
    error.clear();const auto fail=[&](const char* why){error=why;return false;};
    if(row.pronunciationKind!=PronunciationKind::transition||!row.nativeTransition
        ||!std::isfinite(rightStart)||!std::isfinite(rightDuration)||rightDuration<=0
        ||!std::isfinite(previousDuration)||previousDuration<=0||!std::isfinite(velocity))
        return fail("Missing finite score/typed source support for a bridge");
    const auto middle=row.nativeTransition->boundarySourceSeconds;
    const auto prefix=middle-row.regionStartSeconds,consonant=row.regionEndSeconds-middle;
    if(!std::isfinite(prefix)||!std::isfinite(consonant)||prefix<=0||prefix>.070+1.e-8||consonant<=0)
        return fail("Bridge requires a real vowel prefix (at most 70 ms) and complete positive consonant");
    const auto scale=nativeConsonantTargetScale(consonant,previousDuration,prefix,velocity,velocityKnown);
    double targetC=consonant*scale,targetPrefix=prefix;NativeScoreMaterialGroup plan;
    if(!validateNativeAutomaticQualityPolicy(quality,error))return false;
    if(nativeAutomaticQualityActive(quality))
    {
        double tail=leftElasticTail.value_or(0);plan.prefixBudgetEstimated=tailEstimated||!leftElasticTail;
        if(plan.prefixBudgetEstimated&&(!std::isfinite(tail)||tail<=0))tail=std::min(previousDuration*.5,quality.defaultEstimatedTailSeconds);
        if(!std::isfinite(tail)||tail<=0)return fail("prefixBudget: measured protected release leaves zero available V tail");
        const auto maximumLead=std::min(previousDuration*.49,tail*quality.maximumLeadTailFraction);plan.prefixMaximumLead=maximumLead;
        const auto requestedC=consonant*(velocityKnown?backend::consonantVelocityScale(velocity):1.);
        if(!std::isfinite(targetC)||targetC<=0)targetC=requestedC;
        // Explicit UST/USTX/track velocity is author timing, not an automatic
        // clarity suggestion. Preserve its exact double-derived C duration.
        const auto minimumC=velocityKnown?requestedC:nativeAutomaticConsonantMinimum(requestedC,quality);
        targetC=velocityKnown?requestedC:std::max(targetC,minimumC);
        plan.naturalConsonantTargetSeconds=requestedC;
        targetPrefix=std::min({prefix,tail*quality.maximumPrefixTailFraction,maximumLead-targetC});
        if(targetPrefix+1.e-9<quality.minimumTargetPrefixSeconds)
        {
            targetPrefix=0;plan.zeroPrefix=true;
            if(!velocityKnown&&targetC>maximumLead+1.e-9)
            {
                // Never buy the prefix budget by erasing a consonant attack.
                // Other bounded bridges/continuous sources are preferred by the
                // caller before this explicit, bounded-overrun alternative.
                targetC=std::max(minimumC,std::min(targetC,maximumLead));
            }
        }
        plan.compressedC=targetC<requestedC-1.e-9;
        plan.prefixBudgetOverrunSeconds=std::max(0.,targetPrefix+targetC-maximumLead);
        if(plan.prefixBudgetOverrunSeconds>quality.maximumPrefixLeadOverrunSeconds+1.e-9)
            return fail("prefixBudget: consonant clarity floor cannot fit even with the bounded overrun");
        plan.targetConsonantSeconds=targetC;plan.targetPrefixSeconds=targetPrefix;
        plan.consonantVelocityUsed=velocityKnown?velocity:100.*(1.-std::log2(std::max(1.e-6,targetC/std::max(1.e-9,consonant))));
    }
    const auto total=targetPrefix+targetC;
    if((!nativeAutomaticQualityActive(quality)&&(!std::isfinite(scale)||scale<=0))||!std::isfinite(total)||targetC<.001
        ||(!nativeAutomaticQualityActive(quality)&&total>previousDuration*.8+1.e-8)||rightStart-total<0)
        return fail("The requested bridge consonant speed does not fit its preceding score support");
    // C-only playback crops ONLY the donor V prefix, never any C sample. The
    // immutable registered transition/raw boundaries remain unchanged elsewhere.
    plan.sourceBegin=plan.zeroPrefix?middle:row.regionStartSeconds;plan.sourceEnd=row.regionEndSeconds;
    plan.targetBegin=rightStart-total;plan.targetEnd=rightStart;
    if(plan.zeroPrefix)plan.clock={{plan.targetBegin,middle},{rightStart,plan.sourceEnd}};
    else plan.clock={{plan.targetBegin,plan.sourceBegin},{rightStart-targetC,middle},{rightStart,plan.sourceEnd}};
    output=std::move(plan);return true;
}
inline bool nativeScoreMaterialContinuous(const NativeScoreMaterialSource& left,const NativeScoreMaterialSource& right)
{
    constexpr double epsilon=1.e-8;
    if(left.row.pronunciationKind==PronunciationKind::transition||right.row.pronunciationKind==PronunciationKind::transition)return false;
    if(left.audio!=right.audio||left.audioId!=right.audioId||left.audioId.isEmpty()
        ||std::abs(left.scoreStart+left.scoreDuration-right.scoreStart)>epsilon)return false;
    juce::String error;
    if(left.completeRows&&right.completeRows&&left.completeRows==right.completeRows)
        return MaterialPronunciationCatalog::continuousRows(*left.completeRows,left.regionId,right.regionId,error);
    if(left.completeRows&&MaterialPronunciationCatalog::continuousRows(*left.completeRows,left.regionId,right.regionId,error))return true;
    if(right.completeRows&&MaterialPronunciationCatalog::continuousRows(*right.completeRows,left.regionId,right.regionId,error))return true;
    // Existing actual-use relations are usable evidence, not a filename guess.
    if(left.retainedNextRegion!=right.regionId)return false;
    const std::vector<SampleRegionSetting> retained{left.row,right.row};
    return MaterialPronunciationCatalog::continuousRows(retained,left.regionId,right.regionId,error);
}
inline bool planNativeScoreMaterialClocks(const std::vector<NativeScoreMaterialSource>& nodes,
    std::vector<NativeScoreMaterialGroup>& output,juce::String& error,juce::StringArray* diagnostics=nullptr)
{
    error.clear();std::vector<NativeScoreMaterialGroup> result;constexpr double epsilon=1.e-9;
    for(const auto& node:nodes)if(!validateNativeAutomaticQualityPolicy(node.automaticQuality,error))return false;
    const auto fail=[&](const juce::String& why){error=why;return false;};
    std::vector<std::size_t> order;for(std::size_t i=0;i<nodes.size();++i)order.push_back(i);
    std::stable_sort(order.begin(),order.end(),[&](auto a,auto b){return nodes[a].scoreStart<nodes[b].scoreStart;});
    const auto consonantScaleFor=[&](std::size_t index)
    {
        const auto& node=nodes[index];const auto timing=pronunciationTimingFor(node.row);
        double previousDuration=0;
        const auto at=std::find(order.begin(),order.end(),index);
        if(at!=order.begin()&&at!=order.end())
        {
            const auto& previous=nodes[*std::prev(at)];
            if(std::abs(previous.scoreStart+previous.scoreDuration-node.scoreStart)<=1.e-8)previousDuration=previous.scoreDuration;
        }
        // An authored final target P already anchors the whole pre-P interval;
        // its prefix branch below deliberately avoids applying velocity twice.
        const auto sourceC=timing.consonantEndSeconds-timing.sourceStartSeconds;
        const auto scale=nativeConsonantTargetScale(sourceC,node.preutteranceKnown?0.0:previousDuration,0,node.consonantVelocity,node.consonantVelocityKnown);
        if(node.consonantVelocityKnown||!nativeAutomaticQualityActive(node.automaticQuality)||sourceC<=epsilon)return scale;
        const auto natural=sourceC*(node.consonantVelocityKnown?backend::consonantVelocityScale(node.consonantVelocity):1.);
        return std::max(sourceC*scale,nativeAutomaticConsonantMinimum(natural,node.automaticQuality))/sourceC;
    };
    for(std::size_t begin=0;begin<order.size();)
    {
        std::size_t end=begin;while(end+1<order.size()&&nativeScoreMaterialContinuous(nodes[order[end]],nodes[order[end+1]]))++end;
        NativeScoreMaterialGroup group;for(auto i=begin;i<=end;++i)group.members.push_back(order[i]);
        const auto& first=nodes[group.members.front()];const auto& last=nodes[group.members.back()];
        group.sourceBegin=first.row.regionStartSeconds;group.sourceEnd=last.row.regionEndSeconds;
        const auto firstTiming=pronunciationTimingFor(first.row);
        const auto pre=firstTiming.alignmentSeconds-firstTiming.sourceStartSeconds;
        const auto sourceC=firstTiming.consonantEndSeconds-firstTiming.sourceStartSeconds;
        const auto nativeLead=std::min(pre,sourceC)*consonantScaleFor(group.members.front())+std::max(0.0,pre-sourceC);
        auto lead=first.row.pronunciationKind==PronunciationKind::transition?0.0:first.preutteranceKnown?first.targetPreutterance:nativeLead;
        // Explicit compatibility opt-in only, OFF by default. A first-row pre-P
        // fraction cannot establish any member's actual remaining V budget.
        // Selection measures that budget after solving the whole unchanged clock.
        // Explicit author P is never changed by this historical lead cap.
        if(!first.preutteranceKnown&&first.row.pronunciationKind!=PronunciationKind::transition
            &&first.automaticQuality.coverEveryScoredNote
            &&std::isfinite(first.scoreDuration)&&first.scoreDuration>1.e-6
            &&std::isfinite(first.automaticQuality.maximumIncomingLeadFraction)
            &&first.automaticQuality.maximumIncomingLeadFraction>0)
        {
            const auto cap=first.scoreDuration*first.automaticQuality.maximumIncomingLeadFraction;
            if(lead>cap+1.e-12)
            {
                if(diagnostics)diagnostics->add("Incoming lead bounded ["+first.noteId+"]: donor pre-P "+juce::String(lead,6)
                    +"s exceeds "+juce::String(first.automaticQuality.maximumIncomingLeadFraction*100.,1)+"% of its "
                    +juce::String(first.scoreDuration,6)+"s note; compressed to "+juce::String(cap,6)+"s");
                lead=cap;
            }
        }
        if(!std::isfinite(lead)||lead<0||!std::isfinite(first.scoreStart)||!std::isfinite(last.scoreDuration)||last.scoreDuration<=0)
            return fail("Invalid explicit score/preutterance timing");
        group.targetBegin=first.scoreStart-lead;group.targetEnd=last.scoreStart+last.scoreDuration;
        struct Anchor{double source,target;};std::vector<Anchor> anchors{{group.sourceBegin,group.targetBegin},{group.sourceEnd,group.targetEnd}};
        struct Zone{double begin,end,scale,weight;bool fixed,sustainProtected;};std::vector<Zone> zones;
        for(const auto index:group.members)
        {
            const auto& node=nodes[index];const auto timing=pronunciationTimingFor(node.row);
            if(!std::isfinite(node.scoreStart)||!std::isfinite(node.scoreDuration)||node.scoreDuration<.001
                ||node.row.regionStartSeconds<group.sourceBegin-epsilon||node.row.regionEndSeconds>group.sourceEnd+epsilon)
                return fail("Invalid ordered score/source support");
            anchors.push_back({timing.alignmentSeconds,node.scoreStart});
            if(node.preutteranceKnown&&node.row.pronunciationKind!=PronunciationKind::transition)anchors.push_back({timing.sourceStartSeconds,node.scoreStart-node.targetPreutterance});
            juce::String evidenceError;const bool hasEvidence=node.sustainEvidence
                &&validateNativeSustainEvidence(*node.sustainEvidence,node.row,node.sustainEvidence->audioSha256,evidenceError);
            if(diagnostics&&node.row.pronunciationKind==PronunciationKind::normal&&!node.row.nativeUnpitched&&!node.row.vowelSplitsExplicit&&!hasEvidence)
                diagnostics->add("Source sustain risk ["+node.noteId+"]: "+(evidenceError.isEmpty()?juce::String("no trusted pitch-supported source kernel; legacy clock retained"):evidenceError));
            const auto segments=nativeSustainSegmentsFor(node.row,hasEvidence?node.sustainEvidence:std::nullopt);
            for(const auto& segment:segments)
            {
                const bool consonant=segment.role==NativeSegmentRole::consonant;
                const auto scale=consonant?consonantScaleFor(index):1.0;
                if(!std::isfinite(scale)||scale<=0)return fail("Consonant velocity cannot produce a finite monotonic source clock");
                const auto sourceBegin=timing.sourceStartSeconds+segment.sourceStartSeconds;
                const bool sustainProtected=hasEvidence&&segment.role==NativeSegmentRole::vowel&&!segment.stretchable
                    &&sourceBegin>=protectedPronunciationSourceEnd(timing)-epsilon;
                zones.push_back({sourceBegin,timing.sourceStartSeconds+segment.sourceEndSeconds,
                    scale,segment.stretchWeight,!((segment.role==NativeSegmentRole::vowel||node.row.pronunciationKind==PronunciationKind::transition)&&segment.stretchable),sustainProtected});
            }
        }
        std::stable_sort(anchors.begin(),anchors.end(),[](const auto& a,const auto& b){return a.source<b.source;});
        std::vector<Anchor> unique;
        for(const auto& anchor:anchors)
        {
            if(!std::isfinite(anchor.source)||!std::isfinite(anchor.target))return fail("Non-finite source/score anchor");
            if(!unique.empty()&&std::abs(anchor.source-unique.back().source)<=epsilon)
            {if(std::abs(anchor.target-unique.back().target)>epsilon)return fail("Explicit preutterance conflicts with the shared physical-source P anchors");continue;}
            if(!unique.empty()&&anchor.target<=unique.back().target+epsilon)
                return fail("The full pronunciation/context cannot fit the requested score/P anchors without dropping source audio");
            unique.push_back(anchor);
        }
        for(std::size_t interval=1;interval<unique.size();++interval)
        {
            const auto a=unique[interval-1],b=unique[interval];const auto targetLength=b.target-a.target;
            std::vector<double> cuts{a.source,b.source};for(const auto& zone:zones)for(const auto cut:{zone.begin,zone.end})if(cut>a.source+epsilon&&cut<b.source-epsilon)cuts.push_back(cut);
            std::sort(cuts.begin(),cuts.end());cuts.erase(std::unique(cuts.begin(),cuts.end(),[&](double x,double y){return std::abs(x-y)<=epsilon;}),cuts.end());
            struct Piece{double end,length,weight;bool fixed,sustainProtected;};std::vector<Piece> pieces;double fixedLength=0,weight=0;
            for(std::size_t i=1;i<cuts.size();++i)
            {
                const auto middle=(cuts[i-1]+cuts[i])*.5;bool fixed=false,found=false,legacyFixed=false,sustainProtected=false;double scale=1,stretchWeight=1;
                for(const auto& zone:zones)if(middle>=zone.begin-epsilon&&middle<=zone.end+epsilon)
                {
                    if(zone.fixed)
                    {
                        // Existing C/author protection owns overlapping support;
                        // advisory sustain edges never conflict with its speed.
                        if(!zone.sustainProtected)
                        {
                            if(legacyFixed&&std::abs(scale-zone.scale)>epsilon)return fail("Conflicting consonant-velocity ownership in overlapping author support");
                            legacyFixed=true;scale=zone.scale;
                        }
                        else{if(!legacyFixed)scale=zone.scale;sustainProtected=true;}
                        fixed=true;
                    }
                    if(!found)stretchWeight=zone.weight;else if(!fixed&&std::abs(stretchWeight-zone.weight)>epsilon)return fail("Conflicting elastic source weights");found=true;
                }
                if(!found)fixed=true;const auto length=(cuts[i]-cuts[i-1])*(fixed?scale:1.0);const auto ownWeight=(cuts[i]-cuts[i-1])*stretchWeight;
                if(!std::isfinite(length)||!std::isfinite(ownWeight)||ownWeight<=0)return fail("Invalid protected/elastic source interval");
                pieces.push_back({cuts[i],length,ownWeight,fixed,sustainProtected&&!legacyFixed});if(fixed)fixedLength+=length;else weight+=ownWeight;
            }
            // Evidence is advisory, never a new edit/import gate. If the source
            // head/tail cannot fit these same P/outer anchors, remove ONLY the
            // derived protection and use the original vowel budget. No source
            // samples, C/P rules, or authoring cuts are dropped to make it fit.
            // An advisory head/tail can leave a positive but vanishingly small
            // sustain window. Do not squeeze the body harder than twice the
            // unavoidable whole-vowel rate (with a 4:1 allowance). Reuse the
            // existing fallback; neither consonant nor explicit P is released.
            static const bool guardBody=juce::SystemStats::getEnvironmentVariable(
                "HACHI_MLD_BODY_BUDGET",{}).trim()=="1";
            bool starved=false;
            if(guardBody&&nativeAutomaticQualityActive(first.automaticQuality)&&targetLength>fixedLength+epsilon)
            {
                double edges=0.,body=0.;
                for(const auto& piece:pieces)
                    if(piece.sustainProtected)edges+=piece.length;
                    else if(!piece.fixed)body+=piece.length;
                const double free=targetLength-fixedLength;
                starved=edges>epsilon&&body>epsilon&&body/free>std::max(4.,2.*(edges+body)/(edges+free));
            }
            if((starved||targetLength-fixedLength<=epsilon||(weight<=epsilon&&std::abs(targetLength-fixedLength)>1.e-7))
                &&std::any_of(pieces.begin(),pieces.end(),[](const auto& piece){return piece.sustainProtected;}))
            {
                if(diagnostics)diagnostics->add(starved?"Source sustain risk: derived edges starve vowel body; redistributed vowel only"
                    :"Source sustain risk: protected source head/tail cannot fit score/P budget; legacy vowel clock retained");
                for(auto& piece:pieces)if(piece.sustainProtected){piece.fixed=false;fixedLength-=piece.length;weight+=piece.weight;}
            }
            // Explicit UST preutterance is already the final TARGET lead-in;
            // do not apply consonant velocity to that final override a second
            // time. Every pre-P source sample remains inside the mapped window.
            const bool prefix=(interval==1&&std::abs(b.source-firstTiming.alignmentSeconds)<=epsilon)
                ||std::any_of(group.members.begin(),group.members.end(),[&](const auto member){const auto& node=nodes[member];return node.preutteranceKnown&&node.row.pronunciationKind!=PronunciationKind::transition&&a.source>=node.row.regionStartSeconds-epsilon&&b.source<=node.row.alignmentSeconds+epsilon;});
            if(prefix&&weight<=epsilon)
            {
                if(fixedLength<=epsilon)return fail("A positive source consonant cannot map to zero target preutterance");
                for(auto& piece:pieces)piece.length*=targetLength/fixedLength;
            }
            else
            {
                const auto budget=targetLength-fixedLength;
                if(weight<=epsilon){if(std::abs(budget)>1.e-7)return fail("Requested duration changes a protected pronunciation with no elastic vowel");}
                else{if(budget<=epsilon)return fail("Requested score interval is shorter than its full protected consonant context");for(auto& piece:pieces)if(!piece.fixed)piece.length=budget*piece.weight/weight;}
            }
            if(group.clock.empty())group.clock.push_back({a.target,a.source});double target=a.target;
            for(std::size_t i=0;i<pieces.size();++i){target+=pieces[i].length;if(i+1==pieces.size())target=b.target;group.clock.push_back({target,pieces[i].end});}
        }
        for(std::size_t i=1;i<group.clock.size();++i)if(group.clock[i].sourceSeconds<=group.clock[i-1].sourceSeconds||group.clock[i].targetSeconds<=group.clock[i-1].targetSeconds)
            return fail("Source replacement produced a non-monotonic clock");
        // A shared owner has a different actual C clock for EACH member. Measure
        // C-end (not P, which may be inside/outside C); never stamp the first
        // member's pre-P ratio onto all subsequent notes. Author controls remain
        // author controls even when an explicit P determines effective timing.
        for(const auto member:group.members)
        {
            const auto& node=nodes[member];const auto timing=pronunciationTimingFor(node.row);
            const auto donorC=timing.consonantEndSeconds-timing.sourceStartSeconds;
            if(node.row.pronunciationKind==PronunciationKind::transition||donorC<=epsilon)continue;
            const auto clockC=nativeTargetTimeAt(group.clock,timing.consonantEndSeconds)
                -nativeTargetTimeAt(group.clock,timing.sourceStartSeconds);
            if(std::isfinite(clockC)&&clockC>epsilon)
                group.memberConsonants.push_back({member,clockC,donorC,
                    100.*(1.-std::log2(clockC/donorC)),node.consonantVelocityKnown,node.preutteranceKnown});
        }

        result.push_back(std::move(group));begin=end+1;
    }
    output=std::move(result);return true;
}
}
