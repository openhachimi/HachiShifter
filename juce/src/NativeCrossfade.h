#pragma once
#include "ClipParts.h"
#include "NativeVirtualConnectionPlan.h"

namespace hachi
{
struct NativeCrossfade
{
    NativeCrossfadeSetting setting;
    double start=0, end=0;
    juce::String leftNote, rightNote;
    float leftMidi=60, rightMidi=60;
    bool virtualGroup=false, reverseTime=false;
};

inline float nativeCrossfadeCurve(double phase,double power,bool cosine,bool smoothstep=false)
{return static_cast<float>(nativeFadeCurve(phase,power,cosine,smoothstep));}

// Real sound windows, not the editable region's padded rectangle. Touching,
// fully nested and same-start layers are not handoffs. Muted sources cannot
// attenuate a surviving voice. Explicit virtual groups own their own splice.
inline std::vector<NativeCrossfade> nativeCrossfadesFor(const TrackData& track)
{
    std::vector<NativeCrossfade> result;
    if(!trackShowsAllNativeRegions(track))return result;
    std::vector<ClipData> sources;
    for(const auto& parent:track.clips)for(auto source:expandedClipParts(parent))
        if(!source.muted&&source.sourceFile!=juce::File{}&&source.audioLength()>1.e-6)
            sources.push_back(std::move(source));
    const auto start=[](const ClipData& c){return c.startSeconds+c.audioStartSeconds;};
    std::stable_sort(sources.begin(),sources.end(),[&](const auto& a,const auto& b){return start(a)<start(b);});
    for(std::size_t i=0;i<sources.size();++i)for(std::size_t j=i+1;j<sources.size();++j)
    {
        const auto& a=sources[i];const auto& b=sources[j];
        const auto begin=start(b),end=start(a)+a.audioLength();
        if(begin>=end-1.e-6)break;
        if(begin<=start(a)+1.e-6||start(b)+b.audioLength()<=end+1.e-6)continue;
        bool virtualPair=false;
        for(const auto& group:track.nativeVirtualGroups)if(group.enabled)
        {
            const auto has=[&](const ClipData& c){return std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){
                return std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),n.id)!=group.orderedNoteIds.end();});};
            if(has(a)||has(b))virtualPair=true;
        }
        if(virtualPair)continue;
        if(a.glideConnectedToNext&&b.glideConnectedFromPrevious&&a.sourceFile==b.sourceFile)continue;
        NativeCrossfade fade;fade.setting.left=a.id;fade.setting.right=b.id;fade.start=begin;fade.end=end;
        const auto owner=[&](const ClipData& c,bool incoming){
            const NoteData* found=nullptr;
            for(const auto& n:c.notes)if(c.startSeconds+n.startSeconds<end&&c.startSeconds+n.startSeconds+n.durationSeconds>begin)
                if(!found||(incoming?n.startSeconds<found->startSeconds:n.startSeconds>found->startSeconds))found=&n;
            return found;
        };
        const auto* left=owner(a,false);const auto* right=owner(b,true);
        if(left){fade.leftNote=left->id;fade.leftMidi=left->midiNote;}
        if(right){fade.rightNote=right->id;fade.rightMidi=right->midiNote;}
        // Preserve previously authored clip/automatic envelope fades rather
        // than multiplying a new default fade over the old one.
        const auto faded=[](const NoteData* n,bool incoming){return n&&!n->amplitudeEnvelope.empty()
            &&(incoming?n->amplitudeEnvelope.front().gainDb:n->amplitudeEnvelope.back().gainDb)<=-59.f;};
        if(a.fadeOutSeconds>0||b.fadeInSeconds>0||a.crossfadeOutSeconds>0||b.crossfadeInSeconds>0||faded(left,false)||faded(right,true))
            continue;
        for(const auto& saved:track.nativeCrossfades)if(saved.left==a.id&&saved.right==b.id){fade.setting=saved;break;}
        result.push_back(std::move(fade));
    }
    return result;
}

// Editor/commit view includes virtual handovers, while ordinary mixing keeps
// excluding them. The group renderer owns these weights exactly once.
inline std::vector<NativeCrossfade> nativeCrossfadesForEditing(const TrackData& track)
{
    auto result=nativeCrossfadesFor(track);
    for(const auto& group:track.nativeVirtualGroups)if(group.enabled){
        NativeVirtualConnectionPlan plan;juce::String error;
        if(!planNativeVirtualConnection(track,group.orderedNoteIds,plan,error,NativeVirtualResolveMode::retainedConnection))continue;
        for(const auto& h:plan.handovers)if(h.to>h.from+1e-6){
            NativeCrossfade fade;fade.virtualGroup=true;fade.reverseTime=h.reverseTime;fade.start=h.from;fade.end=h.to;
            fade.leftNote=h.leftNoteId;fade.rightNote=h.rightNoteId;
            if(h.crossfade)fade.setting=*h.crossfade;
            else{fade.setting.inPower=fade.setting.outPower=1.;fade.setting.smoothstep=true;}
            fade.setting.left=h.leftNoteId;fade.setting.right=h.rightNoteId;
            result.push_back(std::move(fade));
        }
    }
    return result;
}

inline float nativeCrossfadeGain(const std::vector<NativeCrossfade>& fades,const juce::String& source,double absoluteTime)
{
    float gain=1;
    for(const auto& f:fades)
    {
        if(!f.setting.enabled||absoluteTime<f.start||absoluteTime>f.end)continue;
        const auto u=(absoluteTime-f.start)/(f.end-f.start);
        if(f.setting.left==source)gain*=nativeCrossfadeCurve(1-u,f.setting.outPower,f.setting.cosine,f.setting.smoothstep);
        if(f.setting.right==source)gain*=nativeCrossfadeCurve(u,f.setting.inPower,f.setting.cosine,f.setting.smoothstep);
    }
    return gain;
}
}
