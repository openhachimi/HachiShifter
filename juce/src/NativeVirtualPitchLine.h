#pragma once
#include "NativeVirtualConnectionPlan.h"

namespace hachi
{
// A derived view of the LOCAL point-first editor. Never writes note controls,
// never clamps a handle to a note boundary and never stores sampled F0.
inline void applyNativeVirtualPitchLines(const TrackData& track, SharedPitchLines& result,
    const juce::String& replacedId={}, const std::vector<PitchCurveEditPoint>* replaced=nullptr)
{
    for(const auto& group:track.nativeVirtualGroups) if(group.enabled)
    {
        auto plan=std::make_shared<NativeVirtualConnectionPlan>();juce::String error;
        if(!planNativeVirtualConnection(track,group.orderedNoteIds,*plan,error,NativeVirtualResolveMode::retainedConnection))continue;
        // Adjacent notes may ALREADY share a sparse local curve whose controls
        // live on other syllables. Keep that exact authority, including shapes
        // and handle ownership; do not rebuild it from only two empty middles.
        std::shared_ptr<const SharedPitchLine> existing;
        bool reuse=true;
        for(const auto& m:plan->members)
        {
            if(m.materialBridge)continue;
            const auto* member=result.memberFor(m.noteId);
            if(!member||!member->line||member->line->pieces.empty()){reuse=false;break;}
            if(!existing)existing=member->line;
            else if(existing!=member->line){reuse=false;break;}
        }
        struct OwnedPoint {PitchCurveEditPoint point;juce::String owner;};
        std::vector<OwnedPoint> points;
        struct Voice {NoteData note;double start;};
        auto voices=std::make_shared<std::vector<Voice>>();
        for(const auto& member:plan->members)
            for(const auto& parent:track.clips)for(const auto& note:parent.notes)if(note.id==member.noteId)
            {
                const double start=parent.startSeconds+note.startSeconds;
                voices->push_back({note,start});
                if(note.materialBridgeLeft.isNotEmpty())continue;
                auto own=replaced&&note.id==replacedId?*replaced:ownPitchPoints(note);
                for(auto& p:own)p.timeSeconds+=start;
                auto& target=result.byNote[note.id];
                if(!reuse){target.nativeHandleTimes.clear();target.nativeBoundaryAnchors.clear();}
                for(const auto& p:own)points.push_back({p,note.id});
            }
        if(points.empty()&&!reuse)continue;
        std::stable_sort(points.begin(),points.end(),[](const auto& a,const auto& b){return a.point.timeSeconds<b.point.timeSeconds;});
        std::vector<OwnedPoint> canonical;
        for(const auto& p:points)
            if(!canonical.empty()&&std::abs(p.point.timeSeconds-canonical.back().point.timeSeconds)<1.e-7)canonical.back()=p;
            else canonical.push_back(p);
        std::shared_ptr<const SharedPitchLine> line=existing;
        if(!reuse)
        {
            auto merged=std::make_shared<SharedPitchLine>();
            SharedPitchLine::Piece piece;piece.from=-std::numeric_limits<double>::infinity();
            for(const auto& p:canonical)
            {piece.points.push_back(p.point);result.byNote[p.owner].nativeHandleTimes.push_back(p.point.timeSeconds);}
            merged->pieces.push_back(std::move(piece));line=std::move(merged);
        }
        // Audio fade handles must not reshape the existing vibrato/pitch line.
        auto pitchPlan=std::make_shared<NativeVirtualConnectionPlan>(*plan);
        for(auto& h:pitchPlan->handovers)h.crossfade.reset();
        const auto modulation=[voices,plan=pitchPlan](double time)
        {
            float cents=0;
            const auto centsAt=[&](std::size_t i){const auto& voice=(*voices)[i];
                return vibratoCentsAt(voice.note,juce::jlimit(0.,voice.note.durationSeconds,time-voice.start));};
            for(std::size_t i=0;i<voices->size();++i)
            {
                auto modulation=centsAt(i);
                if(plan->members[i].materialBridge && i>0 && i+1<voices->size())
                {
                    const auto& vc=plan->members[i];
                    const auto u=juce::jlimit(0.,1.,(time-vc.from)/(vc.to-vc.from));
                    modulation=(1.-u)*centsAt(i-1)+u*centsAt(i+1);
                }
                cents+=float(nativeVirtualMemberContribution(*plan,i,time)*modulation);
            }
            return cents/100.f;
        };
        for(std::size_t i=0;i<plan->members.size();++i)
        {
            const auto& source=plan->members[i];auto& member=result.byNote[source.noteId];
            member.line=line;member.nativeSharedCurve=member.renderSharedCurve=true;
            member.connectionPitchOnly=false;member.connectionPitchWindows.clear();
            member.ownFrom=-std::numeric_limits<double>::infinity();member.ownTo=std::numeric_limits<double>::infinity();
            if(!reuse)
            {
                member.drawFrom=i==0?std::min(source.from,canonical.front().point.timeSeconds):source.from;
                member.drawTo=i+1==plan->members.size()?std::max(source.to,canonical.back().point.timeSeconds):source.to;
            }
            member.joinsPrevious=i>0;member.joinsNext=i+1<plan->members.size();
            member.virtualVibratoMidi=modulation;
        }
    }
}
}
