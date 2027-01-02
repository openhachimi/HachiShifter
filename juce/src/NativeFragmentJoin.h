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
    if(n.sourceF0)return 1.; // A repaired syllable must not be absorbed as a short consonant.
    if(n.contour.size()<2)return 1.;
    double voiced=0.,total=0.;
    for(std::size_t i=1;i<n.contour.size();++i)
    {
        const auto width=n.contour[i].timeSeconds-n.contour[i-1].timeSeconds;total+=width;
        if(n.contour[i].voiced&&n.contour[i-1].voiced)voiced+=width;
    }
    return total>0.?voiced/total:1.;
}

// The menu asks for the nearest eligible neighbour; the edit revalidates
// that exact pair under the same model lock. Look up the source just once,
// even on a track with many disjoint clips from the same recording.
inline std::optional<NativeFragmentJoin> findNativeFragmentJoin(
    const ProjectData& data, const juce::String& id, const juce::String* otherId)
{
    if (id.isEmpty() || (otherId && (otherId->isEmpty() || *otherId == id))) return {};
    for (const auto& track : data.tracks)
    {
        if (!trackShowsAllNativeRegions(track)) continue;
        const ClipData* owner = nullptr;
        const NoteData* note = nullptr;
        for (const auto& clip : track.clips)
        {
            const auto found = std::find_if(clip.notes.begin(), clip.notes.end(),
                [&](const auto& n) { return n.id == id; });
            if (found != clip.notes.end()) { owner = &clip; note = &*found; break; }
        }
        if (!owner) continue;
        const auto editable = [&](const ClipData& c) {
            return c.parts.empty() && !c.nativeAudioLinked && !c.materialSourceAnalysisPending
                && !isRawSpliceClip(track, c);
        };
        const auto normal = [](const NoteData& n) {
            return !n.nativeScoreMaterialAligned && n.materialRegionId.isEmpty()
                && n.pronunciationKind == PronunciationKind::normal && n.melodyneVowelNoteId.isEmpty();
        };
        if (!editable(*owner) || !normal(*note) || owner->sourceFile == juce::File{}) return {};
        const auto clock = nativeClipClock(*owner);
        if (clock.size() < 2) return {};
        const double from = owner->sourceOffsetSeconds + nativeSourceTimeAt(clock,note->startSeconds);
        const double to = owner->sourceOffsetSeconds + nativeSourceTimeAt(clock,note->startSeconds + note->durationSeconds);
        const double at = owner->startSeconds + note->startSeconds;
        std::optional<NativeFragmentJoin> closest;
        std::pair<bool,double> best{true, std::numeric_limits<double>::infinity()};
        std::optional<double> ownVoicing;
        for (const auto& c : track.clips)
        {
            if (c.sourceFile != owner->sourceFile || !editable(c)) continue;
            if (otherId && std::none_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id == *otherId;})) continue;
            const auto otherClock = &c == owner ? decltype(nativeClipClock(c)){} : nativeClipClock(c);
            const auto& source = &c == owner ? clock : otherClock;
            if (source.size() < 2) continue;
            for (const auto& n : c.notes)
            {
                if (&n == note || (otherId && n.id != *otherId) || !normal(n)) continue;
                const double offset = c.startSeconds + n.startSeconds - at;
                const std::pair<bool,double> rank{offset <= 0.,std::abs(offset)};
                if (rank >= best) continue; // prefer the following syllable
                const double start = c.sourceOffsetSeconds + nativeSourceTimeAt(source,n.startSeconds);
                const bool first = from <= start;
                if (first ? std::abs(to-start) > 1.e-4
                          : std::abs(c.sourceOffsetSeconds + nativeSourceTimeAt(source,n.startSeconds+n.durationSeconds)-from) > 1.e-4) continue;
                const auto& left = first ? *note : n;
                const auto& right = first ? n : *note;
                if (&c == owner && std::abs(left.startSeconds+left.durationSeconds-right.startSeconds)>1.e-6) continue;
                bool before = left.nativeUnpitched;
                if (left.nativeUnpitched == right.nativeUnpitched)
                {
                    if (before || !left.sourcePitchMeasured || left.contour.size() <= 2 || left.durationSeconds > .25) continue;
                    if (!ownVoicing) ownVoicing = nativeVoicedShare(*note);
                    const double otherVoicing = nativeVoicedShare(n);
                    const double share = first ? *ownVoicing : otherVoicing;
                    if (share >= .35 || (first ? otherVoicing : *ownVoicing) <= share + .2) continue;
                    before = true;
                }
                const auto& piece = before ? left : right;
                if (&c != owner && (&piece == note ? owner->notes.size() : c.notes.size()) != 1) continue;
                const auto endpoint = [&](const auto& key) { return key == id || key == n.id; };
                if (std::any_of(data.nativeVirtualGroups.begin(),data.nativeVirtualGroups.end(),[&](const auto& group){
                    return std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),piece.id)!=group.orderedNoteIds.end();})) continue;
                if (std::any_of(data.nativeConnections.begin(),data.nativeConnections.end(),[&](const auto& edge){
                    return endpoint(edge.leftNoteId)||endpoint(edge.rightNoteId);})) continue;
                if (std::any_of(data.logicalTransitions.begin(),data.logicalTransitions.end(),[&](const auto& link){
                    return endpoint(link.evidence.frontNoteId)||endpoint(link.evidence.backNoteId);})) continue;
                if (std::any_of(data.consonantMerges.begin(),data.consonantMerges.end(),[&](const auto& merge){
                    return endpoint(merge.mergedNoteId)||endpoint(merge.onsetNoteId);})) continue;
                closest = NativeFragmentJoin{before ? right.id : left.id, piece.id, before};
                if (otherId) return closest;
                best = rank;
            }
        }
        return closest;
    }
    return {};
}

inline std::optional<NativeFragmentJoin> nativeFragmentJoin(const ProjectData& data,const juce::String& a,const juce::String& b)
{
    return findNativeFragmentJoin(data,a,&b);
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
        if(before.sourceF0)
        {
            auto correction=*before.sourceF0;
            const auto add=join.before?n.durationSeconds-before.durationSeconds:0.;
            for(auto& point:correction.points)
                point.x=std::clamp((add+point.x*before.durationSeconds)/n.durationSeconds,0.,1.);
            if(join.before)correction.points.insert(correction.points.begin(),{0.,0.f});
            else correction.points.push_back({1.,0.f});
            if(!correction.valid())return false;
            n.sourceF0=std::make_shared<const NativeF0Curve>(std::move(correction));
        }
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
