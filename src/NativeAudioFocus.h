#pragma once
#include "NativeAudioOverlap.h"
#include <juce_gui_basics/juce_gui_basics.h>
namespace hachi
{
inline bool nativeAudioClipsOverlap(const ClipData& a,const ClipData& b)
{
    if(a.parts.empty()&&b.parts.empty())
    {
        const auto x=a.startSeconds+a.audioStartSeconds,y=b.startSeconds+b.audioStartSeconds;
        return std::min(x+a.audioLength(),y+b.audioLength())-std::max(x,y)>1.e-7
            &&a.sourceFile!=juce::File{}&&b.sourceFile!=juce::File{};
    }
    const auto windows=[](const ClipData& c){std::vector<juce::Range<double>> result;
        const auto add=[&](const ClipData& source,double base){if(source.audioLength()>1.e-9&&source.sourceFile!=juce::File{})
            result.emplace_back(base+source.audioStartSeconds,base+source.audioStartSeconds+source.audioLength());};
        if(c.parts.empty())add(c,c.startSeconds);else for(const auto& part:c.parts)add(part,c.startSeconds+part.startSeconds);
        return result;};
    for(const auto& x:windows(a))for(const auto& y:windows(b))if(x.getIntersectionWith(y).getLength()>1.e-7)return true;
    return false;
}
// View children of a linked parent share a clip ID. A note ID distinguishes
// their source ownership; the arrangement instead focuses a complete region.
struct NativeFocusPass
{
    std::vector<const ClipData*> active;
    std::unordered_set<const ClipData*> owned;
    std::vector<std::pair<double,double>> spans;
    NativeFocusPass(const TrackData& track,const juce::String& noteId,const juce::String& clipId)
    {
        if(!trackShowsAllNativeRegions(track))return;
        if(noteId.isNotEmpty())for(const auto& c:track.clips)
            if(std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==noteId;}))active.push_back(&c);
        if(active.empty()&&clipId.isNotEmpty())for(const auto& c:track.clips)if(c.id==clipId)active.push_back(&c);
        if(active.size()>4)
        {
            const auto add=[&](const auto& c,double origin){if(c.audioLength()>1.e-7&&c.sourceFile!=juce::File{}){
                const auto start=origin+c.audioStartSeconds;spans.emplace_back(start,start+c.audioLength());}};
            for(const auto* c:active)
            {
                owned.insert(c);
                if(c->parts.empty())add(*c,c->startSeconds);
                else for(const auto& part:c->parts)add(part,c->startSeconds+part.startSeconds);
            }
            std::sort(spans.begin(),spans.end());
            for(size_t i=1;i<spans.size();++i)spans[i].second=std::max(spans[i].second,spans[i-1].second);
        }
    }
    float opacity(const ClipData& candidate) const
    {
        if(!owned.empty())
        {
            if(owned.contains(&candidate))return 1.f;
            const auto overlaps=[&](const auto& c,double origin){
                if(c.sourceFile==juce::File{}||c.audioLength()<=1.e-7)return false;
                const auto start=origin+c.audioStartSeconds,end=start+c.audioLength();
                const auto it=std::partition_point(spans.begin(),spans.end(),[&](const auto& p){return end-p.first>1.e-7;});
                return it!=spans.begin()&&std::prev(it)->second-start>1.e-7;
            };
            if(candidate.parts.empty())return overlaps(candidate,candidate.startSeconds)?.27f:1.f;
            for(const auto& part:candidate.parts)if(overlaps(part,candidate.startSeconds+part.startSeconds))return .27f;
            return 1.f;
        }
        if(active.empty()||std::find(active.begin(),active.end(),&candidate)!=active.end())return 1.f;
        for(const auto* c:active)if(nativeAudioClipsOverlap(candidate,*c))return .27f;
        return 1.f;
    }
};
inline float nativeOverlapFocusOpacity(const TrackData& track,const ClipData& candidate,
                                       const juce::String& noteId,const juce::String& clipId)
{
    return NativeFocusPass(track,noteId,clipId).opacity(candidate);
}
inline std::vector<const ClipData*> nativeAudioFocusOrder(const TrackData& track,const juce::String& noteId,const juce::String& clipId)
{
    std::vector<const ClipData*> result;for(const auto& c:track.clips)result.push_back(&c);
    const NativeFocusPass focus(track,noteId,clipId);
    if(!focus.active.empty())std::stable_partition(result.begin(),result.end(),[&](const auto* c){return focus.opacity(*c)<1.f;});
    return result;
}
struct NativeAudioFocusLayer
{
    juce::Graphics& graphics;bool dim;
    NativeAudioFocusLayer(juce::Graphics& g,float opacity):graphics(g),dim(opacity<.999f){if(dim)graphics.beginTransparencyLayer(opacity);}
    ~NativeAudioFocusLayer(){if(dim)graphics.endTransparencyLayer();}
};
}
