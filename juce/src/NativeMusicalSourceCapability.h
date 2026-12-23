#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace hachi::native_auto_material
{
// Intent qualification, not pronunciation quality or a source audio ban. An
// expressively moving source remains explicitly selectable as moving material.
enum class MusicalSourceIntent { unspecified, retainedHeld, expressive, authoredPitch, vowelRelease };
enum class MusicalSourceCapability { unknown, compatible, incompatible };
enum class MusicalCapabilityReason
{
    notRequested, unverifiedReference, invalidDomainOrClock, insufficientSourceSupport,
    sourceGapOrUV, budgetExceeded, substantiveSourceMultiNote, slowBaselineMismatch, observedSupportedPitchConflict, dominantProtectedEdgeMismatch, supportedHeldBody
};
inline const char* musicalCapabilityReasonName(MusicalCapabilityReason r)
{
    switch(r)
    {
        case MusicalCapabilityReason::notRequested:return "held_intent_not_requested";
        case MusicalCapabilityReason::unverifiedReference:return "full_source_reference_unverified";
        case MusicalCapabilityReason::invalidDomainOrClock:return "invalid_source_domain_or_clock";
        case MusicalCapabilityReason::insufficientSourceSupport:return "insufficient_observed_source_support";
        case MusicalCapabilityReason::sourceGapOrUV:return "source_body_has_UV_or_grid_gap";
        case MusicalCapabilityReason::budgetExceeded:return "source_capability_budget_exceeded";
        case MusicalCapabilityReason::substantiveSourceMultiNote:return "multiple_substantive_source_notes_do_not_fit_held_intent";
        case MusicalCapabilityReason::slowBaselineMismatch:return "observed_slow_baseline_does_not_fit_held_intent";
        case MusicalCapabilityReason::observedSupportedPitchConflict:return "independently_supported_source_pitches_conflict_with_held_intent";
        case MusicalCapabilityReason::dominantProtectedEdgeMismatch:return "dominant_protected_edge_pitch_does_not_fit_held_intent";
        case MusicalCapabilityReason::supportedHeldBody:return "observed_slow_baseline_supports_held_intent";
    }
    return "unknown_musical_capability";
}
struct MusicalCapabilityConfig
{
    // Declared retained-held musical tolerance, NOT an acoustic clarity score.
    double maximumBaselineExcursionSemitones=1.0;
    double maximumProtectedTargetFraction=.5; // protected timing is not an unlimited musical-intent exemption
    double minimumSourceSupportSeconds=.080,maximumSourceGapSeconds=.0125;
    std::size_t minimumSourcePoints=6,maximumSourcePoints=2048,maximumAnnotatedNotes=4096,maximumAnnotationPointWork=8192;
};
struct MusicalSourceNoteSpan
{
    double from=0,to=0;std::optional<double> midi; // rest/unknown is not fabricated UV
};
struct MusicalCapabilityDomain
{
    double vowelFrom=0,vowelTo=0;
    std::optional<double> kernelFrom,kernelTo; // existing validated protected clock's actual elastic body
};
struct MusicalCapabilityAssessment
{
    MusicalSourceCapability capability=MusicalSourceCapability::unknown;
    MusicalCapabilityReason reason=MusicalCapabilityReason::notRequested;
    double sourceSupportSeconds=0,targetBodySeconds=0,protectedTargetSeconds=0,protectedTargetFraction=0;
    std::optional<double> protectedEdgeBaselineDeviationSemitones;
    std::size_t observedSourcePoints=0,substantiveSourceNotes=0;
    std::optional<double> slowBaselineExcursionSemitones,substantiveSourcePitchSpanSemitones;
};
inline bool musicalSourceEligible(MusicalSourceIntent intent,const MusicalCapabilityAssessment& a)
{return intent!=MusicalSourceIntent::retainedHeld||a.capability!=MusicalSourceCapability::incompatible;}

// Source points stay on their ORIGINAL observed grid. targetAt invokes the
// existing approved clock; this helper neither creates/edits clocks nor source
// F0, and never uses raw vibrato amplitude or absolute transposition as a risk.
template<class Points,class TargetAt>
MusicalCapabilityAssessment assessMusicalSourceCapability(const Points& points,const MusicalCapabilityDomain& domain,
    const std::vector<MusicalSourceNoteSpan>& notes,TargetAt targetAt,MusicalSourceIntent intent,bool fullReferenceVerified,
    const MusicalCapabilityConfig& config={})
{
    MusicalCapabilityAssessment out;
    const auto unknown=[&](MusicalCapabilityReason why){out.reason=why;return out;};
    if(intent!=MusicalSourceIntent::retainedHeld)return out;
    if(!fullReferenceVerified)return unknown(MusicalCapabilityReason::unverifiedReference);
    if(!std::isfinite(domain.vowelFrom)||!std::isfinite(domain.vowelTo)||domain.vowelTo<=domain.vowelFrom
        ||!std::isfinite(config.maximumBaselineExcursionSemitones)||config.maximumBaselineExcursionSemitones<=0
        ||!std::isfinite(config.maximumProtectedTargetFraction)||config.maximumProtectedTargetFraction<0||config.maximumProtectedTargetFraction>1
        ||!std::isfinite(config.minimumSourceSupportSeconds)||config.minimumSourceSupportSeconds<=0
        ||!std::isfinite(config.maximumSourceGapSeconds)||config.maximumSourceGapSeconds<=0
        ||config.minimumSourcePoints<2||config.maximumSourcePoints<config.minimumSourcePoints)
        return unknown(MusicalCapabilityReason::invalidDomainOrClock);
    const auto fullTargetFrom=targetAt(domain.vowelFrom),fullTargetTo=targetAt(domain.vowelTo);
    if(!std::isfinite(fullTargetFrom)||!std::isfinite(fullTargetTo)||fullTargetTo<=fullTargetFrom)return unknown(MusicalCapabilityReason::invalidDomainOrClock);
    if((domain.kernelFrom||domain.kernelTo)&&(!domain.kernelFrom||!domain.kernelTo||!std::isfinite(*domain.kernelFrom)||!std::isfinite(*domain.kernelTo)
        ||*domain.kernelFrom<domain.vowelFrom-1.e-8||*domain.kernelTo>domain.vowelTo+1.e-8||*domain.kernelTo<=*domain.kernelFrom))
        return unknown(MusicalCapabilityReason::invalidDomainOrClock);
    const auto first=std::lower_bound(points.begin(),points.end(),domain.vowelFrom,[](const auto& p,double t){return p.sourceSeconds<t;});
    const auto last=std::upper_bound(first,points.end(),domain.vowelTo,[](double t,const auto& p){return t<p.sourceSeconds;});
    const auto count=std::size_t(last-first);
    if(count>config.maximumSourcePoints||notes.size()>config.maximumAnnotatedNotes)return unknown(MusicalCapabilityReason::budgetExceeded);
    if(count<config.minimumSourcePoints)return unknown(MusicalCapabilityReason::insufficientSourceSupport);
    const auto valid=[](const auto& p){return p.voiced&&std::isfinite(p.withoutVibratoMidi)&&p.withoutVibratoMidi>0&&p.withoutVibratoMidi<=127;};
    for(auto p=first;p!=last;++p)if(!std::isfinite(p->sourceSeconds)||(p!=first&&p->sourceSeconds<=(p-1)->sourceSeconds))return unknown(MusicalCapabilityReason::invalidDomainOrClock);
    const auto median=[](std::vector<double> values)
    {std::sort(values.begin(),values.end());return values.size()%2?values[values.size()/2]:(values[values.size()/2-1]+values[values.size()/2])*.5;};
    // Coarse source-note occupancy is an independent check on the WHOLE V.
    // In particular it catches an observed 130ms first musical note which a
    // central-80% crop would hide. Tiny annotation overlaps and rest do not
    // become second pitched notes, and never alter observed voicing.
    std::vector<double> notePitches,noteBaselines;std::size_t annotationWork=0,substantiveNotes=0;
    for(const auto& n:notes)
    {
        if(!n.midi||!std::isfinite(*n.midi)||!std::isfinite(n.from)||!std::isfinite(n.to))continue;
        const auto a=std::max(n.from,domain.vowelFrom),b=std::min(n.to,domain.vowelTo);
        if(b-a+1.e-9<config.minimumSourceSupportSeconds)continue;
        if(count>config.maximumAnnotationPointWork-std::min(annotationWork,config.maximumAnnotationPointWork))return unknown(MusicalCapabilityReason::budgetExceeded);
        annotationWork+=count;
        std::vector<double> base;double firstObserved=0,lastObserved=0;bool supported=false;
        const auto finishObservedRun=[&]
        {
            if(base.size()>=config.minimumSourcePoints&&lastObserved-firstObserved+1.e-9>=config.minimumSourceSupportSeconds)
            {notePitches.push_back(*n.midi);noteBaselines.push_back(median(base));supported=true;}
            base.clear();
        };
        for(auto p=std::lower_bound(first,last,a,[](const auto& q,double t){return q.sourceSeconds<t;});p!=last&&p->sourceSeconds<=b;++p)
        {
            if(!valid(*p)){finishObservedRun();continue;}
            if(!base.empty()&&p->sourceSeconds-lastObserved>config.maximumSourceGapSeconds+1.e-9)finishObservedRun();
            if(base.empty())firstObserved=p->sourceSeconds;lastObserved=p->sourceSeconds;base.push_back(p->withoutVibratoMidi);
        }
        finishObservedRun();if(supported)++substantiveNotes;
    }
    out.substantiveSourceNotes=substantiveNotes;out.observedSourcePoints=count;
    out.sourceSupportSeconds=(last-1)->sourceSeconds-first->sourceSeconds;
    if(notePitches.size()>=2)
    {
        const auto a=std::minmax_element(notePitches.begin(),notePitches.end());const auto b=std::minmax_element(noteBaselines.begin(),noteBaselines.end());
        out.substantiveSourcePitchSpanSemitones=*a.second-*a.first;
        if(*out.substantiveSourcePitchSpanSemitones>config.maximumBaselineExcursionSemitones&&*b.second-*b.first>config.maximumBaselineExcursionSemitones)
        {out.capability=MusicalSourceCapability::incompatible;out.reason=MusicalCapabilityReason::substantiveSourceMultiNote;return out;}
    }
    double bodyFrom=domain.vowelFrom,bodyTo=domain.vowelTo;
    if(domain.kernelFrom||domain.kernelTo)
    {
        if(!domain.kernelFrom||!domain.kernelTo||!std::isfinite(*domain.kernelFrom)||!std::isfinite(*domain.kernelTo)
            ||*domain.kernelFrom<domain.vowelFrom-1.e-8||*domain.kernelTo>domain.vowelTo+1.e-8||*domain.kernelTo<=*domain.kernelFrom)
            return unknown(MusicalCapabilityReason::invalidDomainOrClock);
        bodyFrom=*domain.kernelFrom;bodyTo=*domain.kernelTo;
    }
    const auto targetFrom=targetAt(bodyFrom),targetTo=targetAt(bodyTo);
    if(!std::isfinite(targetFrom)||!std::isfinite(targetTo)||!std::isfinite(fullTargetFrom)||!std::isfinite(fullTargetTo)
        ||targetTo<=targetFrom||fullTargetTo<targetTo-1.e-8||fullTargetFrom>targetFrom+1.e-8)return unknown(MusicalCapabilityReason::invalidDomainOrClock);
    out.targetBodySeconds=targetTo-targetFrom;out.protectedTargetSeconds=std::max(0.,(fullTargetTo-fullTargetFrom)-out.targetBodySeconds);
    out.protectedTargetFraction=std::clamp(out.protectedTargetSeconds/(fullTargetTo-fullTargetFrom),0.,1.);
    // Missing support is not filled or discarded. It prevents a compatible
    // certificate, but cannot erase positive >=80ms observed contradictory
    // pitches which already prove this held rendering cannot be realized.
    std::vector<double> base,window,runWindows,supportedWindows,runMedians;
    double observedFrom=0,lastObserved=0,runFrom=0,previous=0,windowFrom=0,knownExcursion=0;
    double previousTarget=-std::numeric_limits<double>::infinity();
    bool haveObserved=false,unsupported=false;std::size_t observedPoints=0;
    out.sourceSupportSeconds=0;
    const auto finishBodyRun=[&]
    {
        if(base.size()>=config.minimumSourcePoints&&previous-runFrom+1.e-9>=config.minimumSourceSupportSeconds)
        {
            auto sorted=base;std::sort(sorted.begin(),sorted.end());
            const auto quantile=[&](double q){const auto at=(sorted.size()-1)*q;const auto lo=std::size_t(at),hi=std::min(sorted.size()-1,lo+1);return sorted[lo]+(sorted[hi]-sorted[lo])*(at-lo);};
            knownExcursion=std::max(knownExcursion,quantile(.95)-quantile(.05));
            runMedians.push_back(median(base));supportedWindows.insert(supportedWindows.end(),runWindows.begin(),runWindows.end());
            out.sourceSupportSeconds+=previous-runFrom;
        }
        base.clear();window.clear();runWindows.clear();
    };
    for(auto p=std::lower_bound(first,last,bodyFrom,[](const auto& q,double t){return q.sourceSeconds<t;});p!=last&&p->sourceSeconds<=bodyTo;++p)
    {
        const auto mapped=targetAt(p->sourceSeconds);if(!std::isfinite(mapped)||mapped<=previousTarget)return unknown(MusicalCapabilityReason::invalidDomainOrClock);
        previousTarget=mapped;
        if(!valid(*p)){unsupported=true;finishBodyRun();continue;}
        if(!base.empty()&&p->sourceSeconds-previous>config.maximumSourceGapSeconds+1.e-9){unsupported=true;finishBodyRun();}
        if(!haveObserved){observedFrom=p->sourceSeconds;haveObserved=true;}
        lastObserved=p->sourceSeconds;++observedPoints;
        if(base.empty())runFrom=p->sourceSeconds;
        previous=p->sourceSeconds;base.push_back(p->withoutVibratoMidi);
        if(window.empty())windowFrom=p->sourceSeconds;window.push_back(p->withoutVibratoMidi);
        if(window.size()>=config.minimumSourcePoints&&p->sourceSeconds-windowFrom+1.e-9>=config.minimumSourceSupportSeconds)
        {runWindows.push_back(median(window));window.clear();}
    }
    finishBodyRun();out.observedSourcePoints=observedPoints;
    if(!haveObserved||observedFrom-bodyFrom>config.maximumSourceGapSeconds+1.e-9||bodyTo-lastObserved>config.maximumSourceGapSeconds+1.e-9)unsupported=true;
    if(runMedians.empty())return unknown(unsupported?MusicalCapabilityReason::sourceGapOrUV:MusicalCapabilityReason::insufficientSourceSupport);
    double runPitchSpan=0;
    if(runMedians.size()>=2){const auto mm=std::minmax_element(runMedians.begin(),runMedians.end());runPitchSpan=*mm.second-*mm.first;}
    knownExcursion=std::max(knownExcursion,runPitchSpan);
    if(supportedWindows.size()>=2){const auto mm=std::minmax_element(supportedWindows.begin(),supportedWindows.end());knownExcursion=std::max(knownExcursion,*mm.second-*mm.first);}
    out.slowBaselineExcursionSemitones=knownExcursion;
    if(knownExcursion>config.maximumBaselineExcursionSemitones)
    {
        out.capability=MusicalSourceCapability::incompatible;
        out.reason=runPitchSpan>config.maximumBaselineExcursionSemitones?MusicalCapabilityReason::observedSupportedPitchConflict:MusicalCapabilityReason::slowBaselineMismatch;
        return out;
    }
    if(unsupported)return unknown(MusicalCapabilityReason::sourceGapOrUV);
    if(domain.kernelFrom&&out.protectedTargetFraction>config.maximumProtectedTargetFraction+1.e-9)
    {
        // A stable kernel is a timing proof, not permission for most of a held
        // note to sound at another slow pitch. Compare separately supported
        // fixed head/tail runs to the observed kernel; never pool across UV.
        const auto kernelBaseline=median(runMedians);
        bool edgeIncomplete=false,edgeMismatch=false,edgeBudget=false,edgeClockInvalid=false;
        std::size_t edgeWork=0;double largestDeviation=0;
        const auto compare=[&](double pitch){const auto d=std::abs(pitch-kernelBaseline);largestDeviation=std::max(largestDeviation,d);if(d>config.maximumBaselineExcursionSemitones)edgeMismatch=true;};
        const auto inspectEdge=[&](double a,double b)
        {
            if(b-a<=1.e-9)return;
            std::vector<double> times,values;bool hasStrongRun=false,hasAny=false;double firstEdge=0,lastEdge=0,priorMapped=-std::numeric_limits<double>::infinity();
            const auto finishEdgeRun=[&]
            {
                if(values.size()>=config.minimumSourcePoints&&times.back()-times.front()+1.e-9>=config.minimumSourceSupportSeconds)
                {
                    hasStrongRun=true;compare(median(values));
                    // Sliding real-source windows also catch a coarse offset
                    // which a whole-edge median would hide. Work stays bounded.
                    std::size_t end=0;
                    for(std::size_t start=0;start<values.size()&&!edgeMismatch&&!edgeBudget;++start)
                    {
                        end=std::max(end,start);
                        while(end<values.size()&&(times[end]-times[start]+1.e-9<config.minimumSourceSupportSeconds||end-start+1<config.minimumSourcePoints))++end;
                        if(end==values.size())break;
                        const auto work=end-start+1;
                        if(work>config.maximumAnnotationPointWork-std::min(edgeWork,config.maximumAnnotationPointWork)){edgeBudget=true;break;}
                        edgeWork+=work;compare(median(std::vector<double>(values.begin()+static_cast<std::ptrdiff_t>(start),values.begin()+static_cast<std::ptrdiff_t>(end+1))));
                    }
                }
                times.clear();values.clear();
            };
            for(auto p=std::lower_bound(first,last,a,[](const auto& q,double t){return q.sourceSeconds<t;});p!=last&&p->sourceSeconds<=b;++p)
            {
                const auto mapped=targetAt(p->sourceSeconds);if(!std::isfinite(mapped)||mapped<=priorMapped)edgeClockInvalid=true;priorMapped=mapped;
                if(!valid(*p)){edgeIncomplete=true;finishEdgeRun();continue;}
                if(!values.empty()&&p->sourceSeconds-times.back()>config.maximumSourceGapSeconds+1.e-9){edgeIncomplete=true;finishEdgeRun();}
                if(!hasAny){firstEdge=p->sourceSeconds;hasAny=true;}lastEdge=p->sourceSeconds;
                times.push_back(p->sourceSeconds);values.push_back(p->withoutVibratoMidi);
            }
            finishEdgeRun();
            if(!hasStrongRun||!hasAny||firstEdge-a>config.maximumSourceGapSeconds+1.e-9||b-lastEdge>config.maximumSourceGapSeconds+1.e-9)edgeIncomplete=true;
        };
        inspectEdge(domain.vowelFrom,bodyFrom);inspectEdge(bodyTo,domain.vowelTo);
        out.protectedEdgeBaselineDeviationSemitones=largestDeviation;
        if(edgeClockInvalid)return unknown(MusicalCapabilityReason::invalidDomainOrClock);
        if(edgeMismatch){out.capability=MusicalSourceCapability::incompatible;out.reason=MusicalCapabilityReason::dominantProtectedEdgeMismatch;return out;}
        if(edgeBudget)return unknown(MusicalCapabilityReason::budgetExceeded);
        if(edgeIncomplete)return unknown(MusicalCapabilityReason::sourceGapOrUV);
    }
    out.capability=MusicalSourceCapability::compatible;out.reason=MusicalCapabilityReason::supportedHeldBody;return out;
}
}
