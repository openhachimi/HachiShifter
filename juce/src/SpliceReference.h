#pragma once
#include "EditorTimeGrid.h"
#include "backend/UtauRenderer.h"

namespace hachi
{
// Only the tempo map and the immutable score geometry survive a projection.
// Nothing here owns notes, recordings or a second transport.
struct SpliceReference
{
    struct Guide {double start,end;float midi;juce::String name;};
    enum Snap {off=1,tenMs=2,oneMs=3,automatic=4,grid=5,editUnit=6};
    ProjectData clock;
    std::vector<Guide> guides;
    std::vector<double> ends;
    void reload(const ProjectData& data,const TrackData& lane)
    {
        clock.bpm=data.bpm;clock.beatOriginSeconds=data.beatOriginSeconds;clock.tempoChanges=data.tempoChanges;
        clock.numerator=data.numerator;clock.denominator=data.denominator;
        clock.gridDivision=data.gridDivision;clock.noteEditDivision=data.noteEditDivision;
        guides.clear();ends.clear();
        const auto id=lane.scoreReferenceOnly?lane.id:lane.referenceTrackId;
        if(id.isEmpty())return;
        for(const auto& ref:data.tracks)if(ref.id==id)
        {
            const auto collect=[&](const ClipData& clip,double offset){
                for(const auto& n:clip.notes)
                {
                    if(n.nativeUnpitched||n.pronunciationKind!=PronunciationKind::normal||backend::isRestLyric(n.label)
                        ||n.nativeRole==NativeSegmentRole::silence||n.nativeRole==NativeSegmentRole::breath||n.nativeRole==NativeSegmentRole::noise
                        ||n.nativeRole==NativeSegmentRole::transition||n.nativeTransition||n.melodyneConsonantCandidate
                        ||!std::isfinite(n.midiNote)||n.midiNote<0||n.midiNote>127)continue;
                    const auto start=offset+clip.startSeconds+n.startSeconds,end=start+n.durationSeconds;
                    if(!std::isfinite(start)||!std::isfinite(end)||end<=start)continue;
                    auto name=juce::MidiMessage::getMidiNoteName(juce::roundToInt(n.midiNote),true,true,4);
                    if(n.label.isNotEmpty()&&n.label!="-")name+="  "+n.label;
                    guides.push_back({start,end,n.midiNote,name});ends.push_back(end);
                }
            };
            for(const auto& clip:ref.clips){collect(clip,0.);if(clip.notes.empty())for(const auto& part:clip.parts)collect(part,clip.startSeconds);}
            break;
        }
        std::stable_sort(guides.begin(),guides.end(),[](const auto& a,const auto& b){return a.start<b.start;});
        std::sort(ends.begin(),ends.end());
    }
    auto lower(double t)const{return std::lower_bound(guides.begin(),guides.end(),t,[](const auto& g,double x){return g.start<x;});}
    const Guide* nearest(double t)const
    {
        if(guides.empty())return nullptr;
        auto it=lower(t);
        if(it!=guides.begin()&&(it==guides.end()||t-std::prev(it)->start<it->start-t))--it;
        return &*it;
    }
    const Guide* pitchAt(double t)const
    {
        const auto* g=nearest(t);
        if(!g||std::abs(g->start-t)>std::min(.025,(g->end-g->start)*.35)+1.e-7)return nullptr;
        // Never silently pick a chord tone for an ambiguous line.
        for(auto it=lower(g->start-1.e-6);it!=guides.end()&&it->start<=g->start+1.e-6;++it)
            if(std::abs(it->midi-g->midi)>1.e-5f)return nullptr;
        return g;
    }
    double quantise(int mode,double t,double pps,bool right=false,std::optional<double> edge={})const
    {
        if(mode==off)return t;
        if(mode==oneMs||mode==tenMs){const double s=mode==oneMs?.001:.01;return std::round(t/s)*s;}
        if(mode==automatic&&!guides.empty())
        {
            auto candidate=nearest(t)->start;
            if(right)
            {
                const auto it=std::lower_bound(ends.begin(),ends.end(),t);
                if(it!=ends.end()&&std::abs(*it-t)<std::abs(candidate-t))candidate=*it;
                if(it!=ends.begin()&&std::abs(*std::prev(it)-t)<std::abs(candidate-t))candidate=*std::prev(it);
            }
            if(std::abs(t-candidate)<=std::min(.025,8./pps))return candidate;
        }
        if(mode==grid)return editorGrid::snap(clock,t,editorGrid::quarters(clock));
        if(edge)return *edge+editorGrid::edgeDelta(clock,*edge,t-*edge);
        return editorGrid::snap(clock,t,std::max(1./1024.,editorGrid::quantum(clock)));
    }
};
}
