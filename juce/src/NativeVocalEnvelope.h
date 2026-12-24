#pragma once
#include "NativeLevelEnvelope.h"
#include "NativeSharedEnvelope.h"
#include "NativeMaterialContinuity.h"
#include "NativeVirtualGroupPlan.h"
#include "TrackGainEnvelope.h"
#include "NativeSourceEdgePlan.h"

namespace hachi::vocal {
// Linear gain throughout. The frame controls, sample-accurate owner weights and
// final mixer are different clocks, not three places to apply the same fade.
inline float noteLevel(const NoteData& note,double local,float base)
{
    return note.gain*base*backend::nativeEnvelopeGain(note.nativeEnvelope,std::clamp(local,0.,note.durationSeconds),note.durationSeconds);
}
inline float ramp(double elapsed,double duration,bool curved)
{
    if(duration<=0)return 1.f;
    const auto u=float(std::clamp(elapsed/duration,0.,1.));
    return curved?u*u*(3.f-2.f*u):u;
}
inline float edges(double t,double length,double in,double out,bool curved=false)
{return ramp(t,in,curved)*ramp(length-t,out,curved);}
inline float clipEdges(const ClipData& c,double local)
{
    const auto d=[](double v){return v>1.e-6?v:0.;};
    return edges(local,c.durationSeconds,d(c.crossfadeInSeconds),d(c.crossfadeOutSeconds))
         * edges(local,c.durationSeconds,d(c.fadeInSeconds),d(c.fadeOutSeconds),true);
}
inline float owner(const ClipData& c,double local,float edge)
{return c.gain*clipGainEnvelopeAt(c,local)*edge;}

// Unconnected transitions: choose only a unique adjacent physical voice on
// each side. Never re-fade a virtual route, a continuous cut or an overdub.
struct Automatic {double in=0,out=0;};
// Audio-only projection; never move pitch geometry, clocks or authored points.
inline void bindSpliceFades(NativeVirtualConnectionPlan& p)
{
    for(auto& h:p.handovers){
        if(h.reverseTime||h.to<=h.from)continue;
        const auto find=[&](const juce::String& id){return std::find_if(p.members.begin(),p.members.end(),[&](auto& m){return m.noteId==id;});};
        const auto l=find(h.leftNoteId),r=find(h.rightNoteId);
        if(l==p.members.end()||r==p.members.end()||l->spliceOut<=0||r->spliceIn<=0||l->to<=r->from)continue;
        h.outgoingEnd=l->to;h.incomingStart=r->from;
        h.outDuration=std::min(l->spliceOut,l->to-l->from);h.inDuration=std::min(r->spliceIn,r->to-r->from);
    }
}
inline Automatic remaining(const NoteData& n,const NativeVirtualConnectionPlan* plan){
    Automatic a{n.spliceFadeIn,n.spliceFadeOut};
    if(plan)for(auto& h:plan->handovers)if(h.usesSplice()){
        if(n.id==h.leftNoteId)a.out=0;
        if(n.id==h.rightNoteId)a.in=0;
    }
    return a;
}
using AutomaticMap=std::map<juce::String,Automatic>;
using SourceEdges=std::map<juce::String,NativeSourceEdgeMember>;
inline SourceEdges edgePictures(const TrackData& track,const std::vector<NativeConnection>& connections)
{
    SourceEdges edges;NativeSourceEdgePlan plan;juce::String error;
    if(!resolveNativeSourceEdgePlan(track,{},plan,error))return edges;
    std::set<size_t> skipIn,skipOut;
    for(auto& edge:connections)if(edge.type=="native-overlap")for(auto& m:plan.members){
        if(m.noteId==edge.leftNoteId)skipOut.insert(m.component);
        if(m.noteId==edge.rightNoteId)skipIn.insert(m.component);
    }
    for(auto& m:plan.members){
        if(skipIn.contains(m.component))m.entryWindowActive=false;
        if(skipOut.contains(m.component))m.exitWindowActive=false;
        edges.emplace(m.noteId,m);
    }
    return edges;
}
inline AutomaticMap automatic(const TrackData& t,const std::set<juce::String>& reserved)
{
    AutomaticMap result;
    if(!trackShowsAllNativeRegions(t)||t.referenceOnly)return result;
    struct Item {juce::String id;double a,b;bool vc;double middle;bool left,right;};
    std::vector<Item> items;
    const auto add=[&](const ClipData& c){
        if(c.muted||c.notes.size()!=1||c.sourceFile==juce::File{}||c.sourceFile.hasFileExtension("mid;midi;ust;ustx"))return;
        const auto& n=c.notes.front();if(reserved.contains(n.id)||n.pronunciationKind==PronunciationKind::breath||n.nativeRole==NativeSegmentRole::breath||n.isAmplitudeMuted())return;
        auto v=nativeNoteVisualSpan(n,c);const auto a=c.startSeconds+c.audioStartSeconds,b=a+c.audioLength();
        if(std::abs(v.from-a)>1.e-5||std::abs(v.to-b)>1.e-5||b<=a)return;
        const bool vc=v.transition||n.nativeRole==NativeSegmentRole::transition||n.nativeTransition.has_value()||(!t.spliceLanes.empty()&&c.spliceLane>=0&&c.spliceLane<int(t.spliceLanes.size())&&t.spliceLanes[c.spliceLane]==SpliceKind::transition);
        double middle=(a+b)*.5;
        if(vc&&n.nativeTransition){NativeVirtualMember m;juce::String error;if(resolveNativeVirtualMember(t,n.id,m,error)&&m.middle>a&&m.middle<b)middle=m.middle;}
        const bool manual=std::any_of(n.amplitudeEnvelope.begin(),n.amplitudeEnvelope.end(),[](auto& p){return p.nativeSeamAnchor&&p.gainDb<=-59.9f;});
        items.push_back({n.id,a,b,vc,middle,!manual&&!n.connectedToPrevious&&c.fadeInSeconds==0&&c.crossfadeInSeconds==0&&n.spliceFadeIn==0,
            !manual&&!n.connectedToNext&&c.fadeOutSeconds==0&&c.crossfadeOutSeconds==0&&n.spliceFadeOut==0});
    };
    for(const auto& c:t.clips)if(c.parts.empty())add(c);else for(auto& part:expandedClipParts(c))add(part);
    std::sort(items.begin(),items.end(),[](auto& a,auto& b){return a.a<b.a;});
    for(size_t i=0;i<items.size();++i){const auto& v=items[i];if(!v.vc)continue;
        for(bool incoming:{true,false}){
            const Item* peer=nullptr;
            for(const auto& p:items){if(p.a>=v.b)break;if(p.vc||p.b<=v.a)continue;
                if(incoming?!(p.a<v.a&&p.b<=v.middle+1.e-6):!(p.b>v.b&&p.a>=v.middle-1.e-6))continue;
                if(peer){peer=nullptr;break;}peer=&p;}
            if(!peer)continue;
            const auto& l=incoming?*peer:v;const auto& r=incoming?v:*peer;
            if(l.right&&r.left&&l.b-r.a>1.e-6){result[l.id].out=l.b-r.a;result[r.id].in=l.b-r.a;}
        }
    }
    return result;
}
inline void applyAutomatic(ClipData& c,const AutomaticMap& fades)
{
    if(c.notes.size()!=1)return;
    if(auto it=fades.find(c.notes.front().id);it!=fades.end()){
        if(it->second.in>0)c.fadeInSeconds=it->second.in;
        if(it->second.out>0)c.fadeOutSeconds=it->second.out;
    }
}

// Read-only projection. Never store group-relative coordinates or derived
// normalisation/ownership samples in a user's editable control point list.
struct Picture {std::vector<AmplitudeEnvelopePoint> points;};
inline Picture picture(const ClipData& c,const NoteData& n,const std::vector<AmplitudeEnvelopePoint>& base,
    const NativeNoteVisualSpan& span,const NativeVirtualConnectionPlan* plan,size_t index,float level,Automatic automatic={},const NativeSourceEdgeMember* source=nullptr)
{
    Picture out;const auto start=c.startSeconds+n.startSeconds;
    const auto lo=span.from,hi=span.to;if(!(hi>lo))return out;
    const auto duration=hi-lo;
    std::vector<double> times{lo,hi};
    const auto add=[&](double t){if(t>lo&&t<hi)times.push_back(t);};
    for(auto& p:base)add(start+p.timeSeconds);
    for(auto& p:c.gainEnvelope)add(c.startSeconds+p.timeSeconds);
    const auto window=[&](double a,double b){if(b<=a)return;for(int i=0;i<=16;++i)add(a+(b-a)*i/16.);};
    const auto single=remaining(n,plan);
    if(plan)for(auto& h:plan->handovers)if(h.leftNoteId==n.id||h.rightNoteId==n.id)window(h.from,h.to);
    if(automatic.in>0)window(lo,lo+automatic.in);
    if(automatic.out>0)window(hi-automatic.out,hi);
    add(lo+n.spliceFadeIn);add(hi-n.spliceFadeOut);
    const auto length=c.audioLength(),offset=c.startSeconds+c.audioStartSeconds;
    add(offset+c.fadeInSeconds);add(offset+length-c.fadeOutSeconds);
    const auto steps=std::clamp(int(duration*400.),8,512);for(int i=1;i<steps;++i)add(lo+duration*i/steps);
    std::sort(times.begin(),times.end());
    for(auto time:times){if(!out.points.empty()&&time-start<=out.points.back().timeSeconds+1.e-10)continue;
        const auto t=time==hi?std::nextafter(hi,lo):time;
        const auto local=t-offset;
        const float value=backend::envelopeGainFromDb(nativeEnvelopeDbAt(base,t-start));
        const auto part=plan?float(nativeVirtualMemberContribution(*plan,index,t)):1.f;
        const auto fade=edges(local,length,std::max(c.fadeInSeconds,automatic.in),std::max(c.fadeOutSeconds,automatic.out),true)
            *edges(local,length,c.crossfadeInSeconds,c.crossfadeOutSeconds)*edges(t-lo,duration,single.in,single.out);
        float profile=1;
        if(source){
            if(source->entryWindowActive)profile*=ramp(t-source->entryFromTargetSeconds,source->entryToTargetSeconds-source->entryFromTargetSeconds,true);
            if(source->exitWindowActive)profile*=t>=source->terminationTargetSeconds?0.f:ramp(source->exitToTargetSeconds-t,source->exitToTargetSeconds-source->exitFromTargetSeconds,true);
        }
        const auto gain=c.muted?0.f:owner(c,t-c.startSeconds,fade)*part*level*profile*noteLevel(n,t-start,value);
        out.points.push_back({time-start,backend::envelopeDbFromGain(gain),true});
    }
    return out;
}
}
