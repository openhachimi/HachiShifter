#pragma once
// Adapted from HS-TimeHandles (see third_party/time_handles/LICENSE).
#include "NativeNoteTiming.h"
namespace hachi
{
struct TimeHandleRegion
{
    const ClipData* owner=nullptr;
    double origin=0,begin=0,end=0; // owner time at note onset; then note-relative bounds
    bool protectScore=false;
    static constexpr double eps=1.e-7,margin=.001;
    std::pair<double,double> bounds(double at) const
    {
        double l=begin,r=end;
        if(protectScore){if(at<0)r=std::min(0.,r);else l=std::max(0.,l);}
        for(auto& p:owner->sourceTimeMap)if(p.userHandle){const double x=p.targetSeconds-origin;
            if(x<at-eps)l=std::max(l,x);else if(x>at+eps)r=std::min(r,x);}
        return {l,r};
    }
};
inline TimeHandleRegion timeHandleRegion(const ClipData& clip,const NoteData& note)
{
    TimeHandleRegion result;
    if(clip.parts.empty())result.owner=&clip;
    else if(note.clipPartId.isNotEmpty())for(auto& part:clip.parts)if(part.id==note.clipPartId){
        if(result.owner||!part.parts.empty())return {};result.owner=&part;}
    if(!result.owner||result.owner->sourceFile==juce::File{}||result.owner->sourceFile.hasFileExtension("mid;midi;ust;ustx;svp;vsqx;vsq"))return {};
    const auto& owner=*result.owner;
    result.origin=note.startSeconds-(clip.parts.empty()?0.:owner.startSeconds);
    result.protectScore=note.nativeScoreMaterialAligned&&!note.nativeTransition&&note.pronunciationKind!=PronunciationKind::transition;
    result.begin=owner.audioStartSeconds-result.origin;
    result.end=std::min(note.durationSeconds,result.begin+owner.audioLength());
    if(!result.protectScore)result.begin=std::max(0.,result.begin);
    else for(auto& other:clip.notes)if(other.id!=note.id&&(clip.parts.empty()||other.clipPartId==note.clipPartId)){
        // Pre-P audio is editable only for an exclusive recording; never borrow another reader's head.
        result.begin=std::max(0.,result.begin);break;}
    return result;
}

// A consonant is a source interval, not the nearest user pin. Its bounds
// can both precede the note or straddle the score onset.
struct HandleAttack
{
    double begin=0,end=0,sourceLength=0;
    bool envelopeOnly=false;
    bool valid()const{return end-begin>1.e-7&&sourceLength>1.e-7;}
    int velocity(double duration)const{return juce::roundToInt(100.*(1.+std::log2(sourceLength/duration)));}
};
inline HandleAttack handleAttack(const NoteData& n,const TimeHandleRegion& area,const std::vector<SourceTimePoint>& clock)
{
    if(clock.size()<2)return {};
    HandleAttack a;a.end=n.consonantSeconds;
    if(n.nativeScoreMaterialAligned){
        auto local=n;local.startSeconds=area.origin;
        const auto timing=pronunciationTimingFor(nativeNoteSourceTiming(local,*area.owner,clock));
        const auto target=[&](double s){return nativeTargetTimeAt(clock,s-area.owner->sourceOffsetSeconds)-area.origin;};
        a.begin=target(timing.sourceStartSeconds);a.end=target(timing.consonantEndSeconds);
    }
    if(a.end-a.begin<=1.e-7&&n.pronunciationKind==PronunciationKind::normal&&!n.nativeTransition&&!n.nativeUnpitched){
        // A vowel-only note still has a development phase. Derive a repeatable
        // window in SOURCE time. Do not invent a consonant, segment or score P.
        a.begin=std::max(0.,area.begin);a.envelopeOnly=true;
        const auto first=nativeSourceTimeAt(clock,area.origin+a.begin);
        const auto last=nativeSourceTimeAt(clock,area.origin+area.end);
        if(last-first>.005)a.end=nativeTargetTimeAt(clock,first+std::min(.06,.25*(last-first)))-area.origin;
    }
    a.sourceLength=nativeSourceTimeAt(clock,area.origin+a.end)-nativeSourceTimeAt(clock,area.origin+a.begin);
    return a;
}
}
