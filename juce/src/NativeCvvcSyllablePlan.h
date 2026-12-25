#pragma once
#include <iostream>
#include "NativeContextMaterialViews.h"
#include "NativeSourceReplacementPlan.h"

namespace hachi
{
// Complete-CV -> real VC -> complete-CV automatic routing. These helpers never
// change an annotation, invent source samples or commit a project. The existing
// material replacement clock and virtual contribution law remain authoritative.
namespace native_cvvc_syllable_detail
{
inline bool fail(juce::String& error,const juce::String& why)
{error=why;return false;}
inline bool near(double a,double b,double tolerance=1.e-8)
{return std::isfinite(a)&&std::isfinite(b)&&std::abs(a-b)<=tolerance;}
inline const SampleRegionSetting* row(const OttoMaterialIO::Audio& audio,const juce::String& id)
{
    const SampleRegionSetting* found=nullptr;
    for(const auto& value:audio.rows)if(value.materialRegionId==id)
    {if(found)return nullptr;found=&value;}
    return found;
}
inline bool clock(const std::vector<SourceTimePoint>& points)
{
    if(points.size()<2)return false;
    for(std::size_t i=0;i<points.size();++i)
        if(!std::isfinite(points[i].sourceSeconds)||!std::isfinite(points[i].targetSeconds)
            ||(i&&(points[i].sourceSeconds<=points[i-1].sourceSeconds
                ||points[i].targetSeconds<=points[i-1].targetSeconds)))return false;
    return true;
}
inline bool fullCv(const SampleRegionSetting& value)
{
    return value.pronunciationKind==PronunciationKind::normal&&!value.nativeTransition&&!value.nativeUnpitched
        &&std::isfinite(value.regionStartSeconds)&&std::isfinite(value.alignmentSeconds)&&std::isfinite(value.regionEndSeconds)
        &&value.regionStartSeconds>=0&&value.alignmentSeconds>value.regionStartSeconds+1.e-8
        &&value.regionEndSeconds>value.alignmentSeconds+1.e-8
        &&near(value.fixedDurationSeconds,value.alignmentSeconds-value.regionStartSeconds);
}
}

// Cheap operation-local ledger identity ONLY. Callers must already have checked
// generated signatures, base raw-phone evidence, physical file identity and SHA.
// Different annotation variants can share ONE physical C; matching aliases or C/P
// endpoint numbers without this exact donor/base relation is not such evidence.
inline bool nativeCvvcSyllablePairIdentity(const OttoMaterialIO::Audio& bridgeAudio,
    const juce::String& bridgeRowId,const OttoMaterialIO::Audio& cvAudio,
    const juce::String& cvRowId,juce::String& error)
{
    using namespace native_cvvc_syllable_detail;
    error.clear();const auto* bridge=row(bridgeAudio,bridgeRowId);const auto* cv=row(cvAudio,cvRowId);
    const auto& a=bridgeAudio.sourceAnnotation;const auto& b=cvAudio.sourceAnnotation;
    const auto sha=a.getProperty("audioSHA",{}).toString();
    if(!bridge||!cv||bridge->materialAudioId!=bridgeAudio.id||cv->materialAudioId!=cvAudio.id
        ||cvAudio.id.isEmpty()||cvRowId.isEmpty()||bridgeAudio.relativePath.isEmpty()
        ||bridgeAudio.relativePath!=cvAudio.relativePath||sha.length()!=64||!sha.containsOnly("0123456789abcdef")
        ||sha!=b.getProperty("audioSHA",{}).toString()
        ||a.getProperty("schema",{}).toString()!="hachi.ds-source.v1"
        ||b.getProperty("schema",{}).toString()!="hachi.ds-source.v1"
        ||a.getProperty("viewKind",{}).toString()!="bridge"
        ||a.getProperty("derivedFrom",{}).toString()!=cvAudio.id
        ||b.getProperty("derivedFrom",{}).toString().isNotEmpty())
        return fail(error,"Full-syllable CVVC needs the exact bridge donor's original base CV and recording SHA");
    juce::var description;const auto values=a.getProperty("viewRows",{});
    if(const auto* descriptors=values.getArray())for(const auto& value:*descriptors)
        if(value.getProperty("rowId",{}).toString()==bridgeRowId)
        {if(!description.isVoid())return fail(error,"Ambiguous full-syllable VC descriptor");description=value;}
    if(!description.isObject()||description.getProperty("kind",{}).toString()!="VC"
        ||description.getProperty("baseRowId",{}).toString()!=cvRowId
        ||!fullCv(*cv)||bridge->pronunciationKind!=PronunciationKind::transition
        ||bridge->nativeUnpitched||!bridge->nativeTransition
        ||!near(bridge->nativeTransition->boundarySourceSeconds,cv->regionStartSeconds)
        ||!near(bridge->regionEndSeconds,cv->alignmentSeconds)
        ||!std::isfinite(bridge->regionStartSeconds)||bridge->regionStartSeconds<0
        ||bridge->regionStartSeconds>=cv->regionStartSeconds)
        return fail(error,"Full-syllable VC/CV ledger does not share the exact complete source consonant");
    return true;
}

// Strict counterpart for untrusted selections/cold audits. No independent raw
// phone parser: both existing proof authorities are retained, then related.
inline bool validateNativeCvvcSyllablePair(const OttoMaterialIO::Audio& bridgeAudio,
    const juce::String& bridgeRowId,const OttoMaterialIO::Audio& cvAudio,
    const juce::String& cvRowId,const juce::var& provenance,juce::String& error)
{
    if(!nativeCvvcSyllablePairIdentity(bridgeAudio,bridgeRowId,cvAudio,cvRowId,error))return false;
    const auto* cv=native_cvvc_syllable_detail::row(cvAudio,cvRowId);
    return NativeContextMaterialViews::validateFullConsonantBridge(bridgeAudio,bridgeRowId,provenance,error)
        &&NativeContextMaterialViews::validateBaseRowEvidence(*cv,cvAudio.sourceAnnotation,provenance,error);
}

// Exact piecewise-linear clock equality throughout a positive shared source
// interval. Checking the union of BOTH clocks' knots proves more than matching
// C/P endpoints; no sampling grid or acoustic inference is involved.
inline bool nativeCvvcSharedClockEqual(const std::vector<SourceTimePoint>& bridgeClock,
    const std::vector<SourceTimePoint>& rightClock,double sourceBegin,double sourceEnd,
    juce::String& error,double tolerance=1.e-8)
{
    using namespace native_cvvc_syllable_detail;
    error.clear();
    if(!clock(bridgeClock)||!clock(rightClock)||!std::isfinite(sourceBegin)||!std::isfinite(sourceEnd)
        ||!std::isfinite(tolerance)||tolerance<0||sourceEnd<=sourceBegin+1.e-8
        ||sourceBegin<bridgeClock.front().sourceSeconds-tolerance||sourceEnd>bridgeClock.back().sourceSeconds+tolerance
        ||sourceBegin<rightClock.front().sourceSeconds-tolerance||sourceEnd>rightClock.back().sourceSeconds+tolerance)
        return fail(error,"Full-syllable VC/CV has no valid positive shared source-clock support");
    const auto equal=[&](double source)
    {return near(nativeTargetTimeAt(bridgeClock,source),nativeTargetTimeAt(rightClock,source),tolerance);};
    if(!equal(sourceBegin)||!equal(sourceEnd))return fail(error,"Full-syllable VC/CV consonant endpoint clocks differ");
    for(const auto* points:{&bridgeClock,&rightClock})for(const auto& point:*points)
        if(point.sourceSeconds>sourceBegin&&point.sourceSeconds<sourceEnd&&!equal(point.sourceSeconds))
            return fail(error,"Full-syllable VC/CV consonant interior clocks differ");
    return true;
}
inline bool nativeCvvcSharedClockEqual(const NativeScoreMaterialGroup& bridgeClock,
    const NativeScoreMaterialGroup& rightClock,double sourceBegin,double sourceEnd,
    juce::String& error,double tolerance=1.e-8)
{return nativeCvvcSharedClockEqual(bridgeClock.clock,rightClock.clock,sourceBegin,sourceEnd,error,tolerance);}

// rightClock is the ACTUAL approved full-CV clock in absolute target AND source
// coordinates, including every interior knot. Pair identity must be proved by
// the caller. The shared C is copied from that clock, never independently timed.
// The complete donor V prefix remains in the source domain. Only its target
// duration may shrink to fit real left-tail/lead support, never below 4 ms and
// never by cropping source samples or changing the overlapping C clock.
inline bool planNativeCvvcSyllableOverlap(const SampleRegionSetting& bridgeRow,
    const NativeScoreMaterialSource& right,const NativeScoreMaterialGroup& rightClock,
    double previousDuration,NativeScoreMaterialGroup& output,juce::String& error,
    std::optional<double> leftTail=std::nullopt,const NativeAutomaticMaterialQualityPolicy& quality={},
    bool tailEstimated=false)
{
    using namespace native_cvvc_syllable_detail;
    error.clear();if(!validateNativeAutomaticQualityPolicy(quality,error))return false;
    const auto& cv=right.row;
    if(!fullCv(cv)||bridgeRow.pronunciationKind!=PronunciationKind::transition||!bridgeRow.nativeTransition
        ||bridgeRow.nativeUnpitched||!bridgeRow.connectedNextRegionId.isEmpty()
        ||!validateNativeTransitionShape(*bridgeRow.nativeTransition,bridgeRow.regionStartSeconds,bridgeRow.regionEndSeconds,error)
        ||!near(bridgeRow.nativeTransition->boundarySourceSeconds,cv.regionStartSeconds)
        ||!near(bridgeRow.regionEndSeconds,cv.alignmentSeconds)
        ||!std::isfinite(right.scoreStart)||!std::isfinite(right.scoreDuration)||right.scoreDuration<=0
        ||!std::isfinite(previousDuration)||previousDuration<=0||!std::isfinite(right.consonantVelocity)||!clock(rightClock.clock))
        return fail(error,"Full-syllable CVVC requires an exact full-CV source, typed VC and actual monotonic right clock");
    const auto cBegin=cv.regionStartSeconds,cEnd=cv.alignmentSeconds;
    const auto& points=rightClock.clock;
    if(cBegin<points.front().sourceSeconds-1.e-8||cv.regionEndSeconds>points.back().sourceSeconds+1.e-8)
        return fail(error,"Full-syllable right clock does not contain the complete source CV");
    const auto targetCStart=nativeTargetTimeAt(points,cBegin),targetCEnd=nativeTargetTimeAt(points,cEnd);
    const auto targetC=targetCEnd-targetCStart;
    if(!near(targetCEnd,right.scoreStart)||!std::isfinite(targetC)||targetC<=1.e-8)
        return fail(error,"Full-syllable CVVC requires positive real C overlap ending at the right score P");
    const auto prefix=cBegin-bridgeRow.regionStartSeconds;
    const auto minimumPrefix=std::max(.004,nativeAutomaticQualityActive(quality)?quality.minimumTargetPrefixSeconds:0.);
    if(!std::isfinite(prefix)||prefix+1.e-9<minimumPrefix||prefix>.070+1.e-8)
        return fail(error,"prefixBudget: complete VC needs at least 4 ms of real donor V prefix (at most 70 ms)");
    if(!leftTail||!std::isfinite(*leftTail)||*leftTail<=0)
        return fail(error,"prefixBudget: full-syllable CVVC needs a positive actual left-tail clock budget");
    const bool active=nativeAutomaticQualityActive(quality);
    const auto leadCap=active?std::min(previousDuration*.49,*leftTail*quality.maximumLeadTailFraction):previousDuration*.8;
    const auto prefixCap=active?*leftTail*quality.maximumPrefixTailFraction:*leftTail;
    const auto permittedOverrun=active?quality.maximumPrefixLeadOverrunSeconds:0.;
    // The CV owns the C; it does not consume fabricated samples from the left
    // vowel. leftTail bounds the donor V prefix, not the entire incoming C.
    // Incoming C already belongs to the complete right CV. The tail taste
    // cap limits added V prefix only; real preceding score support still limits
    // the complete overlap. Subtracting C from the fractional tail cap dropped
    // valid long-consonant sources even when a real V->VC handover fits.
    const auto maximumLead=std::min(previousDuration,right.scoreStart);
    const auto targetPrefix=std::min({prefix,prefixCap,maximumLead-targetC});
    if(!std::isfinite(targetPrefix)||targetPrefix+1.e-9<minimumPrefix)
        return fail(error,"prefixBudget: actual CV consonant plus minimum complete VC prefix exceed real preceding support");
    const auto overrun=std::max(0.,targetPrefix+targetC-leadCap);
    NativeScoreMaterialGroup plan;
    plan.sourceBegin=bridgeRow.regionStartSeconds;plan.sourceEnd=bridgeRow.regionEndSeconds;
    plan.targetBegin=targetCStart-targetPrefix;plan.targetEnd=targetCEnd;
    plan.clock.push_back({plan.targetBegin,plan.sourceBegin});
    plan.clock.push_back({targetCStart,cBegin});
    for(const auto& point:points)if(point.sourceSeconds>cBegin&&point.sourceSeconds<cEnd)plan.clock.push_back(point);
    plan.clock.push_back({targetCEnd,cEnd});
    plan.prefixBudgetEstimated=tailEstimated;plan.prefixMaximumLead=leadCap;
    plan.targetConsonantSeconds=targetC;plan.targetPrefixSeconds=targetPrefix;
    plan.prefixBudgetOverrunSeconds=overrun;
    plan.naturalConsonantTargetSeconds=(cEnd-cBegin)*(right.consonantVelocityKnown
        ?backend::consonantVelocityScale(right.consonantVelocity):1.);
    plan.compressedC=targetC<plan.naturalConsonantTargetSeconds-1.e-9;
    plan.consonantVelocityUsed=right.consonantVelocityKnown?right.consonantVelocity
        :100.*(1.-std::log2(targetC/(cEnd-cBegin)));
    if(!nativeCvvcSharedClockEqual(plan.clock,points,cBegin,cEnd,error))return false;
    output=std::move(plan);return true;
}

// Runtime-only correspondence, not persisted source truth or a new source clock.
// Every paired raw consonant-phone boundary is represented. Independent donors
// do NOT prove identical physical bursts: this aligns phonemic progress inside
// real crossfades instead of playing two complete consonants serially. It is not
// an acoustic/UTAU listening-equivalence claim.
struct NativeCvvcConsonantMap
{
    struct Knot {double donorSourceSeconds=0,cvSourceSeconds=0;};
    std::vector<Knot> knots;
};
namespace native_cvvc_syllable_detail
{
inline bool consonantMapValid(const NativeCvvcConsonantMap& map)
{
    if(map.knots.size()<2)return false;
    for(std::size_t i=0;i<map.knots.size();++i)
    {
        const auto& p=map.knots[i];
        if(!std::isfinite(p.donorSourceSeconds)||!std::isfinite(p.cvSourceSeconds)
            ||p.donorSourceSeconds<0||p.cvSourceSeconds<0
            ||(i&&(p.donorSourceSeconds<=map.knots[i-1].donorSourceSeconds
                ||p.cvSourceSeconds<=map.knots[i-1].cvSourceSeconds)))return false;
    }
    return true;
}
// Caller proves monotonic map and in-domain source before projecting.
inline double consonantSourceAt(const NativeCvvcConsonantMap& map,double source,bool donorToCv)
{
    const auto input=[&](const auto& p){return donorToCv?p.donorSourceSeconds:p.cvSourceSeconds;};
    const auto output=[&](const auto& p){return donorToCv?p.cvSourceSeconds:p.donorSourceSeconds;};
    const auto at=std::lower_bound(map.knots.begin(),map.knots.end(),source,
        [&](const auto& p,double value){return input(p)<value;});
    if(at==map.knots.begin())return output(*at);
    if(at==map.knots.end())return output(map.knots.back());
    if(input(*at)==source)return output(*at);
    const auto& before=*std::prev(at);
    return output(before)+(output(*at)-output(before))*(source-input(before))/(input(*at)-input(before));
}
inline bool rawNumber(const juce::var& value,double& output)
{
    if(!(value.isInt()||value.isInt64()||value.isDouble()))return false;
    output=static_cast<double>(value);return std::isfinite(output);
}
inline bool rawIndex(const juce::var& value,int& output)
{
    if(!(value.isInt()||value.isInt64()))return false;
    const auto n=static_cast<juce::int64>(value);if(n<0||n>2147483647)return false;
    output=static_cast<int>(n);return true;
}
inline bool rawSpan(const juce::var& truth,const char* kind,const juce::String& rowId,
    int& first,int& count,int& nucleus,juce::String& error)
{
    juce::var found;const auto descriptors=truth.getProperty(kind,{});
    if(const auto* values=descriptors.getArray())for(const auto& d:*values)
        if(d.getProperty("rowId",{}).toString()==rowId)
        {if(!found.isVoid())return fail(error,"Ambiguous raw CVVC consonant descriptor");found=d;}
    if(!found.isObject()||!rawIndex(found.getProperty("firstPhone",{}),first)
        ||!rawIndex(found.getProperty("phoneCount",{}),count)||!rawIndex(found.getProperty("nucleusOffset",{}),nucleus)
        ||nucleus<1||count<2||nucleus!=count-1
        ||(juce::String(kind)=="viewRows"&&(found.getProperty("kind",{}).toString()!="VC"
            ||!bool(found.getProperty("physicalContext",false)))))
        return fail(error,"Missing exact single-nucleus raw CVVC consonant span");
    return true;
}
}

// Cheap ledger relation only. The caller has already checked source signatures,
// both recording SHAs and the original full-C/base-row evidence. No alias-based
// matching, acoustic estimates or donor-following-vowel substitution is used.
inline bool nativeCvvcConsonantMap(const OttoMaterialIO::Audio& bridgeAudio,
    const juce::String& bridgeRowId,const OttoMaterialIO::Audio& cvAudio,
    const juce::String& cvRowId,NativeCvvcConsonantMap& output,juce::String& error)
{
    using namespace native_cvvc_syllable_detail;
    error.clear();const auto* bridge=row(bridgeAudio,bridgeRowId);const auto* cv=row(cvAudio,cvRowId);
    const auto& a=bridgeAudio.sourceAnnotation;const auto& b=cvAudio.sourceAnnotation;
    const auto hasRecording=[](const juce::var& truth)
    {const auto sha=truth.getProperty("audioSHA",{}).toString();return truth.getProperty("schema",{}).toString()=="hachi.ds-source.v1"
        &&sha.length()==64&&sha.containsOnly("0123456789abcdef");};
    if(!bridge||!cv||bridge->materialAudioId!=bridgeAudio.id||cv->materialAudioId!=cvAudio.id
        ||!hasRecording(a)||!hasRecording(b)||!fullCv(*cv)
        ||a.getProperty("derivedFrom",{}).toString().isEmpty()||a.getProperty("viewKind",{}).toString()!="bridge"
        ||b.getProperty("derivedFrom",{}).toString().isNotEmpty()
        ||bridge->pronunciationKind!=PronunciationKind::transition||!bridge->nativeTransition||bridge->nativeUnpitched
        ||!bridge->connectedNextRegionId.isEmpty()
        ||!validateNativeTransitionShape(*bridge->nativeTransition,bridge->regionStartSeconds,bridge->regionEndSeconds,error))
        return fail(error,"Independent CVVC requires a proved signed VC and an entire original base CV");
    int af=0,ac=0,an=0,bf=0,bc=0,bn=0;
    if(!rawSpan(a,"viewRows",bridgeRowId,af,ac,an,error)||!rawSpan(b,"syllables",cvRowId,bf,bc,bn,error))return false;
    const auto av=a.getProperty("phones",{}),bv=b.getProperty("phones",{});
    const auto* ap=av.getArray();const auto* bp=bv.getArray();
    if(!ap||!bp||af<1||ac>ap->size()||bc>bp->size()||af>ap->size()-ac||bf>bp->size()-bc||an!=bn)
        return fail(error,"Independent CVVC raw consonant counts or phone spans differ");
    NativeCvvcConsonantMap map;double previousA=0,previousB=0;
    for(int i=0;i<an;++i)
    {
        const auto& x=(*ap)[af+i];const auto& y=(*bp)[bf+i];double fromA=0,toA=0,fromB=0,toB=0;
        const auto symbol=x.getProperty("symbol",{});
        if(!x.isObject()||!y.isObject()||!symbol.isString()||symbol.toString().isEmpty()
            ||symbol.toString()!=y.getProperty("symbol",{}).toString()
            ||x.getProperty("eventKind",{}).toString().isNotEmpty()||y.getProperty("eventKind",{}).toString().isNotEmpty()
            ||!rawNumber(x.getProperty("start",{}),fromA)||!rawNumber(x.getProperty("end",{}),toA)
            ||!rawNumber(y.getProperty("start",{}),fromB)||!rawNumber(y.getProperty("end",{}),toB)
            ||fromA<0||fromB<0||toA<=fromA||toB<=fromB
            ||(i&&(!near(fromA,previousA)||!near(fromB,previousB))))
            return fail(error,"Independent CVVC requires identical ordered C phones with positive contiguous raw domains");
        if(!i)map.knots.push_back({fromA,fromB});
        map.knots.push_back({toA,toB});previousA=toA;previousB=toB;
    }
    if(!consonantMapValid(map)||!near(map.knots.front().donorSourceSeconds,bridge->nativeTransition->boundarySourceSeconds)
        ||!near(map.knots.back().donorSourceSeconds,bridge->regionEndSeconds)
        ||!near(map.knots.front().cvSourceSeconds,cv->regionStartSeconds)
        ||!near(map.knots.back().cvSourceSeconds,cv->alignmentSeconds))
        return fail(error,"Independent CVVC raw C endpoints do not match exact VC middle/end and CV start/P");
    output=std::move(map);return true;
}
inline bool validateNativeIndependentCvvcPair(const OttoMaterialIO::Audio& bridgeAudio,
    const juce::String& bridgeRowId,const OttoMaterialIO::Audio& cvAudio,const juce::String& cvRowId,
    const juce::var& bridgeProvenance,const juce::var& cvProvenance,
    NativeCvvcConsonantMap& output,juce::String& error)
{
    error.clear();const auto* cv=native_cvvc_syllable_detail::row(cvAudio,cvRowId);
    if(!cv)return native_cvvc_syllable_detail::fail(error,"Missing exact independent full-CV source row");
    if(!NativeContextMaterialViews::validateFullConsonantBridge(bridgeAudio,bridgeRowId,bridgeProvenance,error)
        ||!NativeContextMaterialViews::validateBaseRowEvidence(*cv,cvAudio.sourceAnnotation,cvProvenance,error))return false;
    return nativeCvvcConsonantMap(bridgeAudio,bridgeRowId,cvAudio,cvRowId,output,error);
}

// Prove T_VC(donorSource) == T_CV(map(donorSource)) over the entire C domain:
// all map boundaries, all VC clock knots and inverse-mapped CV clock knots.
inline bool nativeCvvcClockCorresponds(const std::vector<SourceTimePoint>& bridgeClock,
    const std::vector<SourceTimePoint>& rightClock,const NativeCvvcConsonantMap& map,
    juce::String& error,double tolerance=1.e-8)
{
    using namespace native_cvvc_syllable_detail;
    error.clear();if(!consonantMapValid(map)||!clock(bridgeClock)||!clock(rightClock)
        ||!std::isfinite(tolerance)||tolerance<0)return fail(error,"Invalid independent CVVC clock/map");
    const auto a=map.knots.front(),b=map.knots.back();
    if(a.donorSourceSeconds<bridgeClock.front().sourceSeconds-tolerance||b.donorSourceSeconds>bridgeClock.back().sourceSeconds+tolerance
        ||a.cvSourceSeconds<rightClock.front().sourceSeconds-tolerance||b.cvSourceSeconds>rightClock.back().sourceSeconds+tolerance)
        return fail(error,"Independent CVVC clock does not contain the complete mapped C domain");
    const auto equal=[&](double donor)
    {return near(nativeTargetTimeAt(bridgeClock,donor),nativeTargetTimeAt(rightClock,consonantSourceAt(map,donor,true)),tolerance);};
    for(const auto& p:map.knots)if(!equal(p.donorSourceSeconds))return fail(error,"Independent CVVC raw-phone boundary clocks differ");
    for(const auto& p:bridgeClock)if(p.sourceSeconds>a.donorSourceSeconds&&p.sourceSeconds<b.donorSourceSeconds&&!equal(p.sourceSeconds))
        return fail(error,"Independent VC interior clock differs from the mapped full-CV clock");
    for(const auto& p:rightClock)if(p.sourceSeconds>a.cvSourceSeconds&&p.sourceSeconds<b.cvSourceSeconds
        &&!equal(consonantSourceAt(map,p.sourceSeconds,false)))
        return fail(error,"Independent CV interior clock differs from the mapped VC clock");
    return true;
}
inline bool nativeCvvcClockCorresponds(const NativeScoreMaterialGroup& bridgeClock,
    const NativeScoreMaterialGroup& rightClock,const NativeCvvcConsonantMap& map,
    juce::String& error,double tolerance=1.e-8)
{return nativeCvvcClockCorresponds(bridgeClock.clock,rightClock.clock,map,error,tolerance);}

inline bool planNativeIndependentCvvcOverlap(const SampleRegionSetting& bridgeRow,
    const NativeScoreMaterialSource& right,const NativeScoreMaterialGroup& rightClock,
    const NativeCvvcConsonantMap& map,double previousDuration,NativeScoreMaterialGroup& output,
    juce::String& error,std::optional<double> leftTail=std::nullopt,
    const NativeAutomaticMaterialQualityPolicy& quality={},bool tailEstimated=false)
{
    using namespace native_cvvc_syllable_detail;
    error.clear();if(!validateNativeAutomaticQualityPolicy(quality,error))return false;
    const auto& cv=right.row;
    if(!consonantMapValid(map)||!fullCv(cv)||!clock(rightClock.clock)
        ||bridgeRow.pronunciationKind!=PronunciationKind::transition||!bridgeRow.nativeTransition||bridgeRow.nativeUnpitched
        ||!bridgeRow.connectedNextRegionId.isEmpty()
        ||!validateNativeTransitionShape(*bridgeRow.nativeTransition,bridgeRow.regionStartSeconds,bridgeRow.regionEndSeconds,error)
        ||!std::isfinite(previousDuration)||previousDuration<=0||!std::isfinite(right.scoreStart)
        ||!std::isfinite(right.scoreDuration)||right.scoreDuration<=0||!std::isfinite(right.consonantVelocity))
        return fail(error,"Independent CVVC needs full sources, raw C correspondence and an actual monotonic right clock");
    const auto first=map.knots.front(),last=map.knots.back();const auto& points=rightClock.clock;
    if(!near(first.donorSourceSeconds,bridgeRow.nativeTransition->boundarySourceSeconds)
        ||!near(last.donorSourceSeconds,bridgeRow.regionEndSeconds)
        ||!near(first.cvSourceSeconds,cv.regionStartSeconds)||!near(last.cvSourceSeconds,cv.alignmentSeconds)
        ||cv.regionStartSeconds<points.front().sourceSeconds-1.e-8||cv.regionEndSeconds>points.back().sourceSeconds+1.e-8)
        return fail(error,"Independent CVVC map/actual clock does not preserve the complete source C and right CV");
    const auto cStart=nativeTargetTimeAt(points,first.cvSourceSeconds),cEnd=nativeTargetTimeAt(points,last.cvSourceSeconds);
    const auto targetC=cEnd-cStart,prefix=first.donorSourceSeconds-bridgeRow.regionStartSeconds;
    if(!near(cEnd,right.scoreStart)||!std::isfinite(targetC)||targetC<=1.e-8)
        return fail(error,"Independent CVVC needs positive actual C overlap ending at the right score P");
    const bool active=nativeAutomaticQualityActive(quality);
    const auto minimumPrefix=std::max(.004,active?quality.minimumTargetPrefixSeconds:0.);
    if(!std::isfinite(prefix)||prefix+1.e-9<minimumPrefix||prefix>.070+1.e-8)
        return fail(error,"prefixBudget: independent VC needs a complete real donor V prefix of at least 4 ms");
    if(!leftTail||!std::isfinite(*leftTail)||*leftTail<=0)
        return fail(error,"prefixBudget: independent CVVC needs a positive actual left-tail clock budget");
    // Same prefix policy as the exact-donor route: tail caps V, not incoming C.
    const auto leadCap=active?std::min(previousDuration*.49,*leftTail*quality.maximumLeadTailFraction):previousDuration*.8;
    const auto prefixCap=active?*leftTail*quality.maximumPrefixTailFraction:*leftTail;
    const auto permittedOverrun=active?quality.maximumPrefixLeadOverrunSeconds:0.;
    // Incoming C already belongs to the complete right CV. The tail taste
    // cap limits added V prefix only; real preceding score support still limits
    // the complete overlap. Subtracting C from the fractional tail cap dropped
    // valid long-consonant sources even when a real V->VC handover fits.
    const auto maximumLead=std::min(previousDuration,right.scoreStart);
    const auto targetPrefix=std::min({prefix,prefixCap,maximumLead-targetC});
    if(!std::isfinite(targetPrefix)||targetPrefix+1.e-9<minimumPrefix)
    {
        // Decide from measurements, never from a guess: name the binding term.
        if(juce::SystemStats::getEnvironmentVariable("HACHI_PREFIX_TRACE",{}).isNotEmpty())
            std::cerr<<"independent-vc prefix refuse"
                <<" note="<<right.noteId
                <<" prefix="<<juce::String(prefix,6)
                <<" prefixCap="<<juce::String(prefixCap,6)
                <<" maximumLead="<<juce::String(maximumLead,6)
                <<" targetC="<<juce::String(targetC,6)
                <<" previousDuration="<<juce::String(previousDuration,6)
                <<" scoreStart="<<juce::String(right.scoreStart,6)
                <<" leftTail="<<juce::String(*leftTail,6)
                <<" minimumPrefix="<<juce::String(minimumPrefix,6)
                <<" binding="<<(prefix<=minimumPrefix?"donorPrefix":
                    (prefixCap<=minimumPrefix?"tailCap":
                    (maximumLead-targetC<=minimumPrefix?"precedingSupport":"other")))
                <<" velocityKnown="<<(right.consonantVelocityKnown?1:0)<<"\n";
        return fail(error,"prefixBudget: mapped C plus minimum complete independent VC prefix exceed real preceding support");
    }
    NativeScoreMaterialGroup plan;
    plan.sourceBegin=bridgeRow.regionStartSeconds;plan.sourceEnd=bridgeRow.regionEndSeconds;
    plan.targetBegin=cStart-targetPrefix;plan.targetEnd=cEnd;
    plan.clock.push_back({plan.targetBegin,plan.sourceBegin});
    std::vector<double> cuts;cuts.reserve(map.knots.size()+points.size());
    for(const auto& p:map.knots)cuts.push_back(p.donorSourceSeconds);
    for(const auto& p:points)if(p.sourceSeconds>first.cvSourceSeconds&&p.sourceSeconds<last.cvSourceSeconds)
        cuts.push_back(consonantSourceAt(map,p.sourceSeconds,false));
    std::sort(cuts.begin(),cuts.end());cuts.erase(std::unique(cuts.begin(),cuts.end()),cuts.end());
    for(const auto source:cuts)plan.clock.push_back({nativeTargetTimeAt(points,consonantSourceAt(map,source,true)),source});
    plan.prefixBudgetEstimated=tailEstimated;plan.prefixMaximumLead=leadCap;
    plan.targetConsonantSeconds=targetC;plan.targetPrefixSeconds=targetPrefix;
    plan.prefixBudgetOverrunSeconds=std::max(0.,targetPrefix+targetC-leadCap);
    plan.naturalConsonantTargetSeconds=(last.donorSourceSeconds-first.donorSourceSeconds)
        *(right.consonantVelocityKnown?backend::consonantVelocityScale(right.consonantVelocity):1.);
    plan.compressedC=targetC<plan.naturalConsonantTargetSeconds-1.e-9;
    plan.consonantVelocityUsed=100.*(1.-std::log2(targetC/(last.donorSourceSeconds-first.donorSourceSeconds)));
    if(!nativeCvvcClockCorresponds(plan.clock,points,map,error))return false;
    output=std::move(plan);return true;
}
}
