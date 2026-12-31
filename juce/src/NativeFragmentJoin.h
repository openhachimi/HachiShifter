#pragma once
#include "NativeAudioTrim.h"
#include "NativeVirtualGroupPlan.h"
#include "ClipParts.h"

namespace hachi
{
// A consonant cut in two, or recognised as a separate unpitched piece, belongs
// to the syllable next to it. The syllable survives: its pitch, tuning and
// onset stay where they are and it regains the piece as sound around them.
struct NativeFragmentJoin
{
    juce::String keep, gone;
    bool before = true; // the piece lies before the syllable
};

inline double nativeVoicedShare(const NoteData& n)
{
    if(n.nativeUnpitched)return 0.;
    if(n.contour.size()<2)return 1.;
    double voiced=0.,total=0.;
    for(std::size_t i=1;i<n.contour.size();++i)
    {
        const auto width=n.contour[i].timeSeconds-n.contour[i-1].timeSeconds;total+=width;
        if(n.contour[i].voiced&&n.contour[i-1].voiced)voiced+=width;
    }
    return total>0.?voiced/total:1.;
}

inline std::optional<NativeFragmentJoin> nativeFragmentJoin(const ProjectData& data,const juce::String& a,const juce::String& b)
{
    if(a==b||a.isEmpty()||b.isEmpty())return {};
    for(const auto& track:data.tracks)if(trackShowsAllNativeRegions(track)&&!track.referenceOnly&&!track.scoreReferenceOnly)
    {
        const ClipData* clips[2]{};const NoteData* notes[2]{};
        for(const auto& c:track.clips)for(const auto& n:c.notes)
        {if(n.id==a){clips[0]=&c;notes[0]=&n;}if(n.id==b){clips[1]=&c;notes[1]=&n;}}
        if(!notes[0]||!notes[1])continue;
        double from[2],to[2];
        for(int i=0;i<2;++i)
        {
            const auto& c=*clips[i];const auto& n=*notes[i];
            if(!c.parts.empty()||c.nativeAudioLinked||c.materialSourceAnalysisPending||n.nativeScoreMaterialAligned||n.materialRegionId.isNotEmpty()
                ||n.pronunciationKind!=PronunciationKind::normal||n.melodyneVowelNoteId.isNotEmpty())return {};
            const auto clock=nativeClipClock(c);if(clock.size()<2)return {};
            from[i]=c.sourceOffsetSeconds+nativeSourceTimeAt(clock,n.startSeconds);
            to[i]=c.sourceOffsetSeconds+nativeSourceTimeAt(clock,n.startSeconds+n.durationSeconds);
        }
        if(clips[0]->sourceFile!=clips[1]->sourceFile)return {};
        const int first=from[0]<=from[1]?0:1,second=1-first;
        if(std::abs(to[first]-from[second])>1.e-4)return {}; // must continue the same recording
        if(clips[0]==clips[1]&&std::abs(notes[first]->startSeconds+notes[first]->durationSeconds-notes[second]->startSeconds)>1.e-6)return {};
        const auto& left=*notes[first];const auto& right=*notes[second];
        int gone=-1;
        if(left.nativeUnpitched!=right.nativeUnpitched)gone=left.nativeUnpitched?first:second;
        else if(!left.nativeUnpitched&&left.sourcePitchMeasured&&left.contour.size()>2&&left.durationSeconds<=.25
            &&nativeVoicedShare(left)<.35&&nativeVoicedShare(right)>nativeVoicedShare(left)+.2)gone=first;
        if(gone<0)return {};
        const auto& piece=*notes[gone];
        if(clips[0]!=clips[1]&&clips[gone]->notes.size()!=1)return {}; // other notes own that clip's sound
        for(const auto& group:data.nativeVirtualGroups)if(std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),piece.id)!=group.orderedNoteIds.end())return {};
        for(const auto& edge:data.nativeConnections)for(const auto* n:notes)if(edge.leftNoteId==n->id||edge.rightNoteId==n->id)return {};
        return NativeFragmentJoin{notes[1-gone]->id,piece.id,gone==first};
    }
    return {};
}

inline bool applyNativeFragmentJoin(ProjectData& data,const NativeFragmentJoin& join,juce::String& error)
{
    const auto reject=[&](const char* why){error=why;return false;};
    for(auto& track:data.tracks)
    {
        const auto owner=[&](const juce::String& id){return std::find_if(track.clips.begin(),track.clips.end(),[&](const auto& c){
            return std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==id;});});};
        const auto noteIn=[](ClipData& c,const juce::String& id){return std::find_if(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==id;});};
        auto keeper=owner(join.keep),donor=owner(join.gone);
        if(keeper==track.clips.end()||donor==track.clips.end())continue;
        const auto gone=*noteIn(*donor,join.gone);const auto before=*noteIn(*keeper,join.keep);
        const auto clock=nativeClipClock(*keeper);
        const auto onset=nativeNoteSourceTiming(before,*keeper,clock).alignmentSeconds;
        const auto consonantEnd=keeper->startSeconds+before.startSeconds+before.consonantSeconds;
        double length=gone.durationSeconds;
        if(keeper!=donor)
        {
            // Pieces may have been moved apart or stretched: continue at the
            // syllable's own speed from its edge.
            const auto other=nativeClipClock(*donor);
            const auto source=nativeSourceTimeAt(other,gone.startSeconds+gone.durationSeconds)-nativeSourceTimeAt(other,gone.startSeconds);
            const auto& p=join.before?clock[0]:clock[clock.size()-2];const auto& q=join.before?clock[1]:clock.back();
            length=source*(q.targetSeconds-p.targetSeconds)/std::max(1.e-9,q.sourceSeconds-p.sourceSeconds);
        }
        rememberNativeTrimSources(*keeper);
        if(keeper==donor)std::erase_if(keeper->notes,[&](const auto& n){return n.id==join.gone;});
        else{const auto id=keeper->id;track.clips.erase(donor);keeper=std::find_if(track.clips.begin(),track.clips.end(),[&](const auto& c){return c.id==id;});}
        auto plan=planNativeNoteTrim(*keeper,join.keep,join.before?-length:length,join.before,track.allowNativeAudioOverlap);
        if(!plan||std::abs(std::abs(plan->delta)-length)>.002)return reject("registration.edgeBlocked");
        *keeper=std::move(plan->clip);
        auto& n=*noteIn(*keeper,join.keep);
        const auto name=[](const juce::String& s){return s.trim().isNotEmpty()&&s.trim()!="-";};
        if(!name(n.label)&&name(gone.label))n.label=gone.label;
        if(join.before)
        {
            n.consonantSeconds=juce::jlimit(0.,n.durationSeconds,consonantEnd-keeper->startSeconds-n.startSeconds);
            n.originallySoftPreviousNoteId=gone.originallySoftPreviousNoteId;n.connectedToPrevious=gone.connectedToPrevious;n.connectedToNext=before.connectedToNext;
        }
        else {n.originallySoftNextNoteId=gone.originallySoftNextNoteId;n.connectedToNext=gone.connectedToNext;n.connectedToPrevious=before.connectedToPrevious;}
        n.utauAutoPitchTransition=before.utauAutoPitchTransition;
        // The onset is a place in the recording and must not follow the edge.
        const auto now=nativeNoteSourceTiming(n,*keeper,nativeClipClock(*keeper));
        if(std::abs(now.alignmentSeconds-onset)>1.e-6)
        {
            const auto base=n.nativeSourceStartSeconds>=0?n.nativeSourceStartSeconds:now.regionStartSeconds;
            n.materialSourceStartSeconds=n.materialSourceEndSeconds=-1.;
            n.utauPreutteranceOverrideEnabled=true;n.utauPreutteranceSeconds=onset-base;
        }
        for(auto& c:track.clips)for(auto& other:c.notes)if(other.id!=join.keep)
        {
            if(other.originallySoftNextNoteId==join.gone)other.originallySoftNextNoteId=join.keep;
            if(other.originallySoftPreviousNoteId==join.gone)other.originallySoftPreviousNoteId=join.keep;
        }
        for(const auto& group:data.nativeVirtualGroups)if(group.trackId==track.id&&std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),join.keep)!=group.orderedNoteIds.end())
        {NativeVirtualConnectionPlan geometry;if(!resolveNativeVirtualGroup(track,group,geometry,error,NativeVirtualResolveMode::retainedConnection))return false;}
        return true;
    }
    return reject("registration.edgeBlocked");
}
}
