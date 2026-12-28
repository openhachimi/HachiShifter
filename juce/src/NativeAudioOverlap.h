#pragma once
#include "NativeAudioLink.h"
#include "NativeAudioTrim.h"
#include <set>
namespace hachi
{
struct NativeAudioWindow { juce::String owner; double start=0,end=0; };
// Absolute target-time range of one physical recording. For an expanded
// part the parent-relative offset is already in audioStartSeconds.
inline juce::Range<double> nativeRecordingWindow(const ClipData& source,double origin)
{
    if(!(source.audioLength()>1.e-9)||source.sourceFile==juce::File{})return {};
    const auto start=origin+source.audioStartSeconds;
    return {start,start+source.audioLength()};
}
inline void appendNativeAudioWindows(std::vector<NativeAudioWindow>& windows,const ClipData& owner)
{
    const auto add=[&](const ClipData& source,double origin){
        const auto range=nativeRecordingWindow(source,origin);
        if(!range.isEmpty())windows.push_back({owner.id,range.getStart(),range.getEnd()});
    };
    if(owner.parts.empty())add(owner,owner.startSeconds);
    else for(const auto& part:owner.parts)add(part,owner.startSeconds+part.startSeconds);
}
inline std::vector<NativeAudioWindow> nativeAudioWindows(const TrackData& track)
{
    std::vector<NativeAudioWindow> result;
    for(const auto& clip:track.clips)appendNativeAudioWindows(result,clip);
    return result;
}
// Count of physically overlapping audio-window pairs (different owners). Used
// only for UI/editing policy, never to change render requests.
inline int nativeAudioOverlapCount(const TrackData& track)
{
    auto windows=nativeAudioWindows(track);
    std::sort(windows.begin(),windows.end(),[](const auto& a,const auto& b){return a.start<b.start;});
    int count=0;
    for(std::size_t i=0;i<windows.size();++i)for(std::size_t j=i+1;j<windows.size()&&windows[j].start<windows[i].end-1.e-7;++j)
        ++count;
    return count;
}
using NativeOwnerOverlapExemptions=std::set<std::pair<juce::String,juce::String>>;
inline NativeOwnerOverlapExemptions nativeVirtualOverlapExemptions(const TrackData& track,const std::vector<NativeVirtualGroup>* groups)
{
    NativeOwnerOverlapExemptions exempt;if(!groups)return exempt;
    for(const auto& group:*groups)if(group.trackId==track.id)
    {
        std::set<juce::String> owners;
        const std::unordered_set<juce::String> members(group.orderedNoteIds.begin(),group.orderedNoteIds.end());
        for(const auto& clip:track.clips)
            if(!clip.notes.empty()&&std::all_of(clip.notes.begin(),clip.notes.end(),[&](const auto& note){return members.contains(note.id);}))owners.insert(clip.id);
        for(const auto& a:owners)for(const auto& b:owners)if(a!=b)exempt.emplace(a,b);
    }
    return exempt;
}
inline double nativeCollisionScale(const std::vector<NativeAudioWindow>& before,const std::vector<NativeAudioWindow>& after,const NativeOwnerOverlapExemptions* exempt=nullptr)
{
    if(before.size()!=after.size())return 0;
    double scale=1;
    for(std::size_t i=0;i<before.size();++i)
    {
        if(std::abs(before[i].start-after[i].start)<1.e-9&&std::abs(before[i].end-after[i].end)<1.e-9)continue;
        for(std::size_t j=0;j<before.size();++j)
        {
            if(i==j)continue;
            const auto constrain=[&](double gap,double nextGap){if(gap>=-1.e-7&&nextGap< -1.e-9&&(!exempt||!exempt->count({before[i].owner,before[j].owner})))
                scale=std::min(scale,std::max(0.0,gap)/(gap-nextGap));};
            if(before[i].end<=before[j].start+1.e-7)constrain(before[j].start-before[i].end,after[j].start-after[i].end);
            if(before[j].end<=before[i].start+1.e-7)constrain(before[i].start-before[j].end,after[i].start-after[j].end);
        }
    }
    return juce::jlimit(0.0,1.0,scale);
}
inline double constrainedNativeNoteDelta(const TrackData& track,const std::vector<juce::String>& ids,double delta,
                                         NativeNoteTimeEdit edit=NativeNoteTimeEdit::move,const std::vector<NativeVirtualGroup>* groups=nullptr,
                                         NativeSharedNaturalMemo* naturalMemo=nullptr,
                                         const SharedPitchLines* knownLines=nullptr,const ClipData* plannedSource=nullptr,
                                         const NativeNoteMovePlan* planned=nullptr)
{
    if(!trackShowsAllNativeRegions(track)||track.allowNativeAudioOverlap)return delta;
    const auto touches=[&](const ClipData& c){return std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return std::find(ids.begin(),ids.end(),n.id)!=ids.end();});};
    if(std::none_of(track.clips.begin(),track.clips.end(),touches))return delta;
    const auto localLines=knownLines?SharedPitchLines{}:sharedPitchLines(track);
    const auto& authoringLines=knownLines?*knownLines:localLines;
    std::vector<NativeAudioWindow> after;
    for(const auto& clip:track.clips)
    {
        std::optional<NativeNoteMovePlan> plan;
        const bool reuse=planned&&plannedSource==&clip&&clip.nativeAudioLinked&&!clip.parts.empty()&&planned->delta==delta;
        if(!reuse&&touches(clip))plan=planNativeNoteMove(clip,ids,delta,0,edit,false,&authoringLines,
            naturalMemo!=nullptr&&naturalMemo->clipId==clip.id?naturalMemo:nullptr);
        // The caller may hold a plan which the track-wide lines cannot make.
        const bool given=!reuse&&!plan&&planned&&plannedSource==&clip&&planned->delta==delta;
        const auto& owner=reuse||given?planned->clip:plan?plan->clip:clip;
        appendNativeAudioWindows(after,owner);
    }
    // A neighbour's audio window is an immovable obstacle unless overlap was
    // explicitly enabled. Group members are exempt because their shared clock
    // already constrains them.
    const auto before=nativeAudioWindows(track);
    if(before.size()!=after.size())return delta;
    if(nativeCollisionScale(before,after)==1.)return delta;
    const auto exempt=nativeVirtualOverlapExemptions(track,groups);
    if(edit==NativeNoteTimeEdit::move)return delta*nativeCollisionScale(before,after,&exempt);
    // An edge stretch legitimately grows the edited window. Clamp only against
    // collisions with OTHER owners: the growing window must not be treated as
    // its own obstacle, while a neighbour's window remains immovable.
    std::set<juce::String> moving;
    for(std::size_t i=0;i<before.size();++i)
        if(std::abs(before[i].start-after[i].start)>1.e-9||std::abs(before[i].end-after[i].end)>1.e-9)
            moving.insert(before[i].owner);
    double scale=1;
    for(std::size_t i=0;i<before.size();++i)
    {
        if(!moving.count(before[i].owner))continue;
        for(std::size_t j=0;j<before.size();++j)
        {
            if(i==j||moving.count(before[j].owner))continue;
            if(exempt.count({before[i].owner,before[j].owner}))continue;
            const auto constrain=[&](double gap,double nextGap){if(gap>=-1.e-7&&nextGap< -1.e-9)
                scale=std::min(scale,std::max(0.0,gap)/(gap-nextGap));};
            if(before[i].end<=before[j].start+1.e-7)constrain(before[j].start-before[i].end,after[j].start-after[i].end);
            if(before[j].end<=before[i].start+1.e-7)constrain(before[i].start-before[j].end,after[i].start-after[j].end);
        }
    }
    return delta*juce::jlimit(0.0,1.0,scale);
}
inline double constrainedNativeClipDelta(const TrackData& track,const std::vector<juce::String>& ids,double delta)
{
    if(track.allowNativeAudioOverlap||!trackShowsAllNativeRegions(track))return delta;
    auto candidate=track;for(auto& clip:candidate.clips)if(std::find(ids.begin(),ids.end(),clip.id)!=ids.end())clip.startSeconds+=delta;
    return delta*nativeCollisionScale(nativeAudioWindows(track),nativeAudioWindows(candidate));
}

inline double constrainedNativeTrimDelta(const TrackData& track,const juce::String& id,double delta,bool left)
{
    if(track.allowNativeAudioOverlap || (left?delta>=0:delta<=0))return delta;
    auto candidate=track;
    for(auto& clip:candidate.clips)
        if(auto plan=planNativeNoteTrim(clip,id,delta,left,false))clip=std::move(plan->clip);
    return delta*nativeCollisionScale(nativeAudioWindows(track),nativeAudioWindows(candidate));
}
inline void constrainNativeClipResize(const TrackData& track,const juce::String& id,double& start,double& duration)
{
    if(!trackShowsAllNativeRegions(track)||track.allowNativeAudioOverlap)return;
    auto candidate=track;const auto old=std::find_if(track.clips.begin(),track.clips.end(),[&](const auto& c){return c.id==id;});if(old==track.clips.end())return;
    for(auto& c:candidate.clips)if(c.id==id)
    {
        const auto ratio=duration/c.durationSeconds;c.startSeconds=start;c.durationSeconds=duration;c.audioStartSeconds*=ratio;
        if(c.audioDurationSeconds>=0)c.audioDurationSeconds*=ratio;
        for(auto& p:c.parts){p.startSeconds*=ratio;p.durationSeconds*=ratio;p.audioStartSeconds*=ratio;if(p.audioDurationSeconds>=0)p.audioDurationSeconds*=ratio;}
    }
    const auto scale=nativeCollisionScale(nativeAudioWindows(track),nativeAudioWindows(candidate));
    start=old->startSeconds+(start-old->startSeconds)*scale;duration=old->durationSeconds+(duration-old->durationSeconds)*scale;
}
inline bool nativeMovingClipsCollide(const ProjectData& data,const std::vector<juce::String>& ids,double delta,int rows)
{
    for(int row=0;row<static_cast<int>(data.tracks.size());++row)for(const auto& moving:data.tracks[static_cast<std::size_t>(row)].clips)
    {
        if(std::find(ids.begin(),ids.end(),moving.id)==ids.end())continue;
        const auto target=row+rows;if(target<0||target>=static_cast<int>(data.tracks.size()))return true;
        const auto& track=data.tracks[static_cast<std::size_t>(target)];
        if(!trackAcceptsNativeAudio(track)||track.allowNativeAudioOverlap)continue;
        auto one=track;one.clips={moving};one.clips[0].startSeconds+=delta;
        for(const auto& a:nativeAudioWindows(one))for(const auto& b:nativeAudioWindows(track))
            if(std::find(ids.begin(),ids.end(),b.owner)==ids.end()&&std::min(a.end,b.end)-std::max(a.start,b.start)>1.e-7)return true;
    }
    return false;
}
// A vertical gesture must carry a complete route. Use the same gate for the
// timeline preview and the final model transaction. No copies of clip audio.
inline bool completeClipRoutes(const ProjectData& data,const std::vector<juce::String>& ids,int rows,
                               std::map<juce::String,juce::String>& destinations)
{
    const std::set<juce::String> requested(ids.begin(),ids.end());
    std::set<juce::String> found;
    const auto moved=[&](const auto& id){return destinations.contains(id);};
    for(int i=0;i<int(data.tracks.size());++i){
        const auto& track=data.tracks[size_t(i)];
        for(const auto& clip:track.clips)if(requested.contains(clip.id)){
            const auto target=static_cast<long long>(i)+rows;
            if(!found.insert(clip.id).second||target<0||target>=int(data.tracks.size()))return false;
            const auto& dest=data.tracks[size_t(target)];
            if(dest.scoreReferenceOnly||track.scoreReferenceOnly||dest.id.isEmpty())return false;
            for(const auto& n:clip.notes)if(n.id.isNotEmpty()&&!destinations.emplace(n.id,dest.id).second)return false;
        }
    }
    if(found!=requested)return false;
    const auto together=[&](const auto& a,const auto& b){
        return moved(a)==moved(b)&&(!moved(a)||destinations.at(a)==destinations.at(b));
    };
    for(const auto& edge:data.nativeConnections)if(!together(edge.leftNoteId,edge.rightNoteId))return false;
    for(const auto& link:data.logicalTransitions)if(!together(link.evidence.frontNoteId,link.evidence.backNoteId))return false;
    for(const auto& group:data.nativeVirtualGroups)for(const auto& id:group.orderedNoteIds)
        if(!together(group.orderedNoteIds.front(),id))return false;
    // Imported read-only score notes can retain provenance links to tuning
    // notes. They do not participate in audible joins and never move here.
    for(const auto& track:data.tracks)if(!track.scoreReferenceOnly)for(const auto& clip:track.clips)for(const auto& n:clip.notes){
        for(const auto* id:{&n.originallySoftPreviousNoteId,&n.originallySoftNextNoteId,&n.melodyneVowelNoteId})
            if(id->isNotEmpty()&&!together(n.id,*id))return false;
    }
    return true;
}

inline double constrainedNativeClipMoves(const ProjectData& data,const std::vector<juce::String>& ids,double delta,int& rows,
                                         std::map<juce::String,juce::String>* targets=nullptr)
{
    const auto count = static_cast<int>(data.tracks.size());
    for (int row = 0; row < count; ++row)
    {
        const auto& source = data.tracks[static_cast<std::size_t>(row)];
        if (!std::any_of(source.clips.begin(), source.clips.end(), [&](const auto& clip) {
                return std::find(ids.begin(), ids.end(), clip.id) != ids.end();
            })) continue;
        const auto target = static_cast<long long>(row) + rows;
        if (source.scoreReferenceOnly || (target >= 0 && target < count
            && data.tracks[static_cast<std::size_t>(target)].scoreReferenceOnly))
        {
            rows = 0;
            return 0.0;
        }
    }
    if(rows!=0){
        std::map<juce::String,juce::String> destinations;
        if(!completeClipRoutes(data,ids,rows,destinations)){rows=0;return 0.;}
        if(!nativeMovingClipsCollide(data,ids,delta,rows)){
            if(targets)*targets=std::move(destinations);
            return delta;
        }
    }
    rows=0;
    for(const auto& track:data.tracks){const auto safe=constrainedNativeClipDelta(track,ids,delta);delta=delta<0?std::max(delta,safe):std::min(delta,safe);}
    return delta;
}
inline double nativePasteStart(const TrackData& track,const std::vector<ClipData>& clips,double start)
{
    if(track.allowNativeAudioOverlap||!trackAcceptsNativeAudio(track))return start;
    auto candidate=track;candidate.clips=clips;const auto moving=nativeAudioWindows(candidate),fixed=nativeAudioWindows(track);
    for(std::size_t pass=0;pass<=moving.size()*fixed.size();++pass)
    {
        double advance=0;for(const auto& a:moving)for(const auto& b:fixed)
            if(std::min(a.end+start,b.end)-std::max(a.start+start,b.start)>1.e-7)advance=std::max(advance,b.end-a.start-start);
        if(advance<=1.e-9)break;start+=advance;
    }
    return start;
}
inline std::optional<ClipData> cropNativeAudioHead(ClipData original,double absoluteStart)
{
    const auto begin=absoluteStart-original.startSeconds;
    if(begin<=1.e-9)return original;
    if(begin>=original.durationSeconds-1.e-9)return {};
    original.startSeconds=0;original.sourceTimeMap=nativeClipClock(original);
    auto pieces=slicedClipParts({original},begin,original.durationSeconds,false,true);if(pieces.empty())return {};
    auto result=std::move(pieces.front());result.startSeconds=absoluteStart;result.nativeAudioLinked=false;
    for(auto note:original.notes)
    {
        const auto end=note.startSeconds+note.durationSeconds;
        if(end<=begin+1.e-9)continue;
        const auto cut=std::max(0.0,begin-note.startSeconds);
        if(cut>0)
        {
            note.nativeEnvelope=backend::slicedNativeEnvelope(note.nativeEnvelope,cut/note.durationSeconds,1);
            // Negative automation anchors retain the exact incoming Bezier and
            // gain interpolation at the crop. Dense source pitch starts at zero.
            const auto shift=[&](auto& points){for(auto& p:points)p.timeSeconds-=cut;};
            if(!note.contour.empty())
            {
                auto boundary=note.contour.front();const auto next=std::lower_bound(note.contour.begin(),note.contour.end(),cut,
                    [](const auto& p,double t){return p.timeSeconds<t;});
                if(next==note.contour.end())boundary=note.contour.back();
                else if(next==note.contour.begin())boundary=*next;
                else {const auto& a=*(next-1);const auto& b=*next;const auto u=static_cast<float>((cut-a.timeSeconds)/(b.timeSeconds-a.timeSeconds));
                    boundary=a;boundary.relativeCents=a.relativeCents+(b.relativeCents-a.relativeCents)*u;
                    boundary.withoutVibratoCents=a.withoutVibratoCents+(b.withoutVibratoCents-a.withoutVibratoCents)*u;
                    boundary.manualTargetCents=a.manualTargetCents+(b.manualTargetCents-a.manualTargetCents)*u;
                    boundary.hasManualTarget=a.hasManualTarget&&b.hasManualTarget;boundary.voiced=a.voiced&&b.voiced;}
                std::erase_if(note.contour,[&](const auto& p){return p.timeSeconds<=cut+1.e-9;});shift(note.contour);
                boundary.timeSeconds=0;note.contour.insert(note.contour.begin(),boundary);
            }
            shift(note.pitchControlPoints);shift(note.amplitudeEnvelope);shift(note.diffSingerPitchReference);shift(note.diffSingerPitchOffset);
            for(auto& c:note.utauFlagCurves)shift(c.points);
            for(auto& t:note.sibilantMarkers)t-=cut;std::erase_if(note.sibilantMarkers,[](double t){return t<0;});
            note.startSeconds+=cut;note.durationSeconds-=cut;note.consonantSeconds=std::max(0.0,note.consonantSeconds-cut);
            note.connectedToPrevious=false;note.utauAutoPitchTransition=false;
            bindNativeNoteSource(note,original,&original.sourceTimeMap);
        }
        note.startSeconds-=begin;note.clipPartId.clear();result.notes.push_back(std::move(note));
    }
    return result;
}
inline bool removeNativeAudioOverlaps(TrackData& track)
{
    struct Source { ClipData clip;std::size_t owner; };
    std::vector<Source> units;for(std::size_t i=0;i<track.clips.size();++i)
        for(auto source:expandedClipParts(track.clips[i]))units.push_back({std::move(source),i});
    std::stable_sort(units.begin(),units.end(),[](const auto& a,const auto& b){return a.clip.startSeconds+a.clip.audioStartSeconds<b.clip.startSeconds+b.clip.audioStartSeconds;});
    double covered=0;bool changed=false;std::vector<std::vector<ClipData>> retained(track.clips.size());
    for(auto& unit:units)
    {
        auto source=unit.clip;
        if(source.audioLength()<=1.e-9||source.sourceFile==juce::File{}){retained[unit.owner].push_back(std::move(source));continue;}
        const auto end=source.startSeconds+source.audioStartSeconds+source.audioLength();
        if(source.audioLength()>1.e-9&&source.startSeconds+source.audioStartSeconds<covered-1.e-7)
        {
            changed=true;
            if(end<=covered+1.e-9)continue;
            auto cropped=cropNativeAudioHead(source,covered);if(!cropped)continue;source=std::move(*cropped);
        }
        covered=std::max(covered,end);retained[unit.owner].push_back(std::move(source));
    }
    if(!changed)return false;
    std::vector<ClipData> clips;
    for(std::size_t i=0;i<retained.size();++i)
    {
        if(retained[i].empty())continue;
        auto value=retained[i].size()==1?retained[i].front():assembledLinkedAudio(retained[i]);
        value.id=track.clips[i].id;value.nativeAudioLinked=track.clips[i].nativeAudioLinked&&value.parts.size()>1;
        clips.push_back(std::move(value));
    }
    track.clips=std::move(clips);return true;
}
}
