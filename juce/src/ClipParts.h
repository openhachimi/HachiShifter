#pragma once
#include "ProjectModel.h"
#include "TrackGainEnvelope.h"
#include <algorithm>
#include <cmath>
#include <type_traits>
#include <unordered_map>

namespace hachi
{
// Editing and publication require a unique physical owner. The playback-only
// nearest-region fallback in expandOwnedParts is never a write authority.
inline const ClipData* exactMaterialOwner(const ClipData& parent,const NoteData* note)
{
    if(parent.parts.empty())return &parent;
    if(!note||note->clipPartId.isEmpty())return parent.parts.size()==1?&parent.parts.front():nullptr;
    const ClipData* result=nullptr;
    for(const auto& part:parent.parts)if(part.id==note->clipPartId){
        if(result)return nullptr;
        result=&part;
    }
    return result;
}

inline std::vector<const ClipData*> clipSourceRegions(const ClipData& clip)
{
    if(clip.parts.empty())return {&clip};
    std::vector<const ClipData*> sources;
    for(const auto& part:clip.parts)sources.push_back(&part);
    return sources;
}
// Keep source data separate while presenting one editable timeline rectangle.
template<class Parent>
inline std::vector<ClipData> expandOwnedParts(Parent& parent, bool forView)
{
    static_assert(std::is_same_v<std::remove_const_t<Parent>,ClipData>);
    std::vector<ClipData> result;
    if (parent.parts.empty()) {result.push_back(std::move(parent));return result;}
    result=std::move(parent.parts); // const parent copies; disposable view transfers ownership
    std::unordered_map<juce::String,std::size_t> byId;
    if(result.size()>8)for(std::size_t i=0;i<result.size();++i)byId.try_emplace(result[i].id,i);
    for (auto& part : result) part.notes.clear();
    for (auto& note : parent.notes)
    {
        auto owner=result.end();
        if(byId.empty())owner=std::find_if(result.begin(),result.end(),[&](const auto& p){return p.id==note.clipPartId;});
        else if(const auto match=byId.find(note.clipPartId);match!=byId.end())owner=result.begin()+match->second;
        if (owner == result.end())
            owner = std::min_element(result.begin(), result.end(), [&](const auto& a, const auto& b)
            {
                const auto distance = [&](const auto& p)
                { return std::max({p.startSeconds-note.startSeconds, note.startSeconds-p.startSeconds-p.durationSeconds, 0.0}); };
                return distance(a) < distance(b);
            });
        owner->notes.push_back(std::move(note));
    }
    for (auto& part : result)
    {
        const auto offset = part.startSeconds;
        part.showNoteHints = parent.showNoteHints;
        part.showNormalDisplay = parent.showNormalDisplay;
        part.gain *= parent.gain; part.muted = part.muted || parent.muted;
        if (offset < 1.0e-8) part.fadeInSeconds = std::max(part.fadeInSeconds, parent.fadeInSeconds);
        if (std::abs(offset+part.durationSeconds-parent.durationSeconds)<1.0e-8)
            part.fadeOutSeconds = std::max(part.fadeOutSeconds, parent.fadeOutSeconds);
        if (forView)
        {
            shiftClipGainEnvelopes(part,offset);
            if(!parent.gainEnvelope.empty())
            {
                if(!part.gainEnvelope.empty())part.inheritedGainEnvelopes.push_back(std::move(part.gainEnvelope));
                part.gainEnvelope=parent.gainEnvelope;
            }
            part.inheritedGainEnvelopes.insert(part.inheritedGainEnvelopes.end(),parent.inheritedGainEnvelopes.begin(),parent.inheritedGainEnvelopes.end());
            part.id = parent.id;
            part.audioDurationSeconds = part.audioLength();
            part.audioStartSeconds += offset;
            for (auto& point : part.sourceTimeMap) point.targetSeconds += offset;
            for (auto& point : part.nativeTrimClock) point.targetSeconds += offset;
            part.startSeconds = parent.startSeconds;
            part.durationSeconds = parent.durationSeconds;
        }
        else
        {
            const auto inherit=[&](const auto& points)
            {if(!points.empty()){auto local=points;shiftGainEnvelope(local,-offset);part.inheritedGainEnvelopes.push_back(std::move(local));}};
            inherit(parent.gainEnvelope);for(const auto& layer:parent.inheritedGainEnvelopes)inherit(layer);
            part.id = parent.id + ":" + part.id;
            part.startSeconds += parent.startSeconds;
            for (auto& note : part.notes) note.startSeconds -= offset;
            double earliest=0, latest=part.durationSeconds;
            for(const auto& note:part.notes)
            { earliest=std::min(earliest,note.startSeconds);latest=std::max(latest,note.startSeconds+note.durationSeconds); }
            part.audioDurationSeconds=part.audioLength();
            part.audioStartSeconds-=earliest;part.startSeconds+=earliest;part.durationSeconds=latest-earliest;
            for(auto& note:part.notes)note.startSeconds-=earliest;
            for(auto& point:part.sourceTimeMap)point.targetSeconds-=earliest;
            for(auto& point:part.nativeTrimClock)point.targetSeconds-=earliest;
            shiftClipGainEnvelopes(part,-earliest);
        }
    }
    return result;
}

inline std::vector<ClipData> expandedClipParts(const ClipData& parent,bool forView=false)
{
    return expandOwnedParts(parent,forView);
}

inline void expandProjectClipParts(ProjectData& data, bool forView = false)
{
    for (auto& track : data.tracks)
    {
        if(std::none_of(track.clips.begin(),track.clips.end(),[](const auto& c){return !c.parts.empty();}))continue;
        std::vector<ClipData> expanded;
        std::size_t count=0;for(const auto& clip:track.clips)count+=std::max<std::size_t>(1,clip.parts.size());
        expanded.reserve(count);
        for (auto& clip : track.clips)
        {
            if(clip.parts.empty()){expanded.push_back(std::move(clip));continue;}
            // Only the read-only expanded project carries this metadata.
            // Material assembled through expandedClipParts during real edits
            // must not retain a stale group after disconnecting or copying.
            for(auto& part:clip.parts)part.nativePitchGroupId=clip.nativeAudioLinked?clip.id:clip.id+":"+part.id;
            auto parts=expandOwnedParts(clip,forView);
            expanded.insert(expanded.end(), std::make_move_iterator(parts.begin()), std::make_move_iterator(parts.end()));
        }
        track.clips = std::move(expanded);
    }
}

// Crop a source child without changing the speed of the part that remains.
inline std::vector<ClipData> slicedClipParts(const std::vector<ClipData>& parts, double begin, double end, bool backing, bool compose)
{
    std::vector<ClipData> result;
    for (const auto& original : parts)
    {
        const auto first = std::max(begin, original.startSeconds);
        const auto last = std::min(end, original.startSeconds+original.durationSeconds);
        if (last-first < 1.0e-9) continue;
        auto part = original;
        const auto audioBegin = original.startSeconds+original.audioStartSeconds;
        const auto audioLength = original.audioLength();
        const auto cutA = juce::jlimit(0.0,audioLength,first-audioBegin);
        const auto cutB = juce::jlimit(0.0,audioLength,last-audioBegin);
        const auto sourceLength = backing ? audioLength
            : original.sourceDurationSeconds>1.0e-9 ? original.sourceDurationSeconds : audioLength;
        const auto sourceAt = [&](double audioTime)
        {
            if (audioTime<=0) return 0.0;
            if (audioTime>=audioLength) return sourceLength;
            const auto target = original.audioStartSeconds+audioTime;
            if (original.sourceTimeMap.size()>=2 && !backing && compose)
            {
                const auto next = std::upper_bound(original.sourceTimeMap.begin(),original.sourceTimeMap.end(),target,
                    [](double t,const auto& p){return t<p.targetSeconds;});
                if(next==original.sourceTimeMap.begin())return next->sourceSeconds;
                if(next==original.sourceTimeMap.end())return original.sourceTimeMap.back().sourceSeconds;
                const auto& prev=*(next-1);const auto span=next->targetSeconds-prev.targetSeconds;
                return prev.sourceSeconds+(next->sourceSeconds-prev.sourceSeconds)*(span>1.0e-9?(target-prev.targetSeconds)/span:0.0);
            }
            return audioLength>1.0e-9 ? audioTime*sourceLength/audioLength : 0.0;
        };
        const auto sourceA=sourceAt(cutA), sourceB=sourceAt(cutB);
        part.startSeconds=first-begin;part.durationSeconds=last-first;
        for(auto& point:part.nativeTrimClock)point.targetSeconds+=original.startSeconds-first;
        shiftClipGainEnvelopes(part,original.startSeconds-first);anchorClipGainEnvelope(part);
        part.audioStartSeconds=std::min(part.durationSeconds,std::max(0.0,audioBegin-first));
        part.audioDurationSeconds=cutB-cutA;
        part.sourceOffsetSeconds+=sourceA;part.sourceDurationSeconds=sourceB-sourceA;
        part.sourceTimeMap.clear();
        if(!original.sourceTimeMap.empty() && part.audioDurationSeconds>0)
        {
            part.sourceTimeMap.push_back({part.audioStartSeconds,0});
            for(const auto& point:original.sourceTimeMap)
                if(point.targetSeconds>first-original.startSeconds && point.targetSeconds<last-original.startSeconds)
                    part.sourceTimeMap.push_back({point.targetSeconds+original.startSeconds-first,point.sourceSeconds-sourceA,point.userHandle,point.handleRest});
            part.sourceTimeMap.push_back({part.audioStartSeconds+part.audioLength(),sourceB-sourceA});
        }
        if(cutA>0){part.fadeInSeconds=part.crossfadeInSeconds=0;part.glideConnectedFromPrevious=false;}
        if(cutB<audioLength){part.fadeOutSeconds=part.crossfadeOutSeconds=0;part.glideConnectedToNext=false;}
        part.notes.clear();result.push_back(std::move(part));
    }
    return result;
}
}
