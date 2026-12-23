#pragma once
#include "../NativeVirtualPitchPlan.h"
#include <iostream>

namespace hachi
{
// Pure planning/geometry regression: no PCM files, NN, rendering or project IO.
inline bool runNativeAutomaticBodyDwellSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+" | "+error+"\n";std::cout<<name<<"="<<pass<<std::endl;error.clear();};
    const auto fixture=[&](double duration,float transpose,float jump,bool sameFile=false,double afterP=0.)
    {
        TrackData track;track.id="dwell-track";track.trackType=TrackType::hachi;track.compose=true;
        for(int index=0;index<3;++index)
        {
            const auto lead=index==0?0.:duration*(index==1?.375:.5);
            const auto fixed=index==1?afterP:0.;const auto total=duration+lead;
            const auto sourceOffset=double(index)*10.;const auto midi=(index==0?63.f:index==1?60.f:60.f+jump)+transpose;
            ClipData clip;clip.id="owner-"+juce::String(index);clip.sourceFile=output.getChildFile(sameFile?"one-source.wav":"source-"+juce::String(index)+".wav");
            clip.startSeconds=index*duration-lead;clip.sourceOffsetSeconds=sourceOffset;
            clip.durationSeconds=clip.sourceDurationSeconds=total;clip.sourceTimeMap={{0,0},{total,total}};
            clip.nativeSourcePitchComplete=true;
            auto raw=std::make_shared<std::vector<NativeSourcePitchPoint>>();
            for(int f=0;f<=int(std::ceil(total/.005));++f)raw->push_back({sourceOffset+std::min(total,f*.005),midi,midi,true});
            clip.nativeSourcePitch=raw;
            NoteData n;n.id="note-"+juce::String(index);n.label="ordinary";n.startSeconds=lead;n.durationSeconds=duration;
            n.midiNote=n.sourceMidiCenter=midi;n.sourcePitchMeasured=true;n.nativeSourceTrendTranspose=true;n.materialTargetPitchLocked=true;
            n.nativeScoreMaterialAligned=true;n.materialAudioId="audio-"+juce::String(index);n.materialRegionId="region-"+juce::String(index);
            n.nativeSourceStartSeconds=n.materialSourceStartSeconds=sourceOffset;
            n.nativeSourceEndSeconds=n.materialSourceEndSeconds=sourceOffset+total;
            if(lead+fixed>0){NativeSegment c;c.id="C";c.role=NativeSegmentRole::consonant;c.sourceEndSeconds=lead+fixed;c.alignmentSeconds=lead;c.stretchable=false;n.nativeSegments.push_back(c);}
            NativeSegment v;v.id="V";v.role=NativeSegmentRole::vowel;v.sourceStartSeconds=lead+fixed;v.sourceEndSeconds=total;v.alignmentSeconds=lead;n.nativeSegments.push_back(v);
            for(int f=0;f<=int(std::ceil(duration/.005));++f){PitchPoint p;p.timeSeconds=std::min(duration,f*.005);p.voiced=true;n.contour.push_back(p);}
            clip.notes.push_back(n);track.clips.push_back(clip);
        }
        return track;
    };
    const auto groupFor=[&](const TrackData& t){NativeVirtualGroup g;g.id="dwell-group";g.trackId=t.id;g.automaticPitch=true;g.pitchDurationSeconds=.2;for(const auto& c:t.clips)g.orderedNoteIds.push_back(c.notes.front().id);return g;};
    const auto baseline=[&](const TrackData& t,const NativeVirtualGroup& g,const NativeVirtualConnectionPlan& p)
    {return planNativeVirtualPitch(t,g,p,-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),true);};
    const auto signature=[](const NativeVirtualPitchPlan& p)
    {juce::String s;for(const auto& segment:p.segments){s+=segment.groupId+":"+(segment.active?"1":"0")+":"+segment.issue;for(const auto& q:segment.points)s+="/"+juce::String(q.timeSeconds,17)+","+juce::String(q.targetMidi,9);}return s;};
    const auto gap=[](const NativeVirtualPitchPlan& p)
    {return p.segments.size()==2&&p.segments[0].active&&p.segments[1].active?p.segments[1].points.front().timeSeconds-p.segments[0].points.back().timeSeconds:-1.;};
    auto track=fixture(.24,0,10);auto group=groupFor(track);NativeVirtualConnectionPlan geometry;
    check("three_note_real_P_C_geometry",planNativeVirtualConnection(track,group.orderedNoteIds,geometry,error));
    const auto old=baseline(track,group,geometry);const auto planned=planNativeVirtualPitch(track,group,geometry);
    check("fixture_exposes_nonoverlap_without_sufficient_own_body",gap(old)>=-1.e-8&&gap(old)<.060-1.e-8);
    check("GUI_default_auto_reaches_middle_own_target_for_60ms",planned.active&&!planned.conflictingWindows&&gap(planned)>=.060-1.e-8);
    bool endpoints=true;
    for(const auto& s:planned.segments)if(s.active)
    {
        for(const auto& id:{s.noteIds.front(),s.noteIds.back()})for(const auto& c:track.clips)for(const auto& n:c.notes)if(n.id==id)
        {
            const auto& p=id==s.noteIds.front()?s.points.front():s.points.back();
            endpoints&=std::abs(p.targetMidi-evaluatePitchCurve(ownPitchPoints(n),p.timeSeconds-c.startSeconds-n.startSeconds))<1.e-4;
        }
    }
    check("reseek_endpoints_still_equal_live_own_no_step",endpoints);
    auto shadow=track;for(auto& c:shadow.clips)for(auto& n:c.notes)n.nativeSourceTrendTranspose=false;
    const auto producer=planNativeVirtualPitch(shadow,group,geometry,-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),true,&nativeVirtualDefaultAutomaticBodyPolicy());
    check("producer_explicit_and_GUI_derived_use_same_authority",signature(producer)==signature(planned));
    bool matrix=true;
    for(const auto duration:{.060,.120,.240,.480})for(const auto transposition:{-12.f,0.f,12.f})for(const auto jump:{0.f,2.f,7.f,10.f})for(const auto sameFile:{false,true})
    {
        const auto t=fixture(duration,transposition,jump,sameFile);const auto g=groupFor(t);NativeVirtualConnectionPlan p;juce::String why;
        if(!planNativeVirtualConnection(t,g.orderedNoteIds,p,why)){matrix=false;continue;}
        const auto a=planNativeVirtualPitch(t,g,p);const auto required=std::max(.030,std::min(.060,.25*duration));
        if(a.segments.size()==2&&a.segments[0].active&&a.segments[1].active)matrix&=gap(a)>=required-1.e-8;
        else matrix&=a.issue.isNotEmpty();
    }
    check("beat_length_transposition_jump_samefile_and_multisource_matrix",matrix);
    const auto fixed=fixture(.24,0,10,false,.100);const auto fixedGroup=groupFor(fixed);NativeVirtualConnectionPlan fixedGeometry;
    planNativeVirtualConnection(fixed,fixedGroup.orderedNoteIds,fixedGeometry,error);const auto fixedPlan=planNativeVirtualPitch(fixed,fixedGroup,fixedGeometry);
    const auto fixedStart=.24+.100;const auto fixedEnd=.48;
    bool fixedPass=fixedPlan.segments.size()==2;
    if(fixedPass&&fixedPlan.segments[0].active&&fixedPlan.segments[1].active)
        fixedPass=std::min(fixedEnd,fixedPlan.segments[1].points.front().timeSeconds)-std::max(fixedStart,fixedPlan.segments[0].points.back().timeSeconds)>=.035-1.e-8;
    else fixedPass=fixedPlan.issue.isNotEmpty();
    check("fixed_C_after_actual_P_is_not_counted_as_available_V",fixedPass);
    auto holes=track;for(auto& p:holes.clips[1].notes[0].contour)p.voiced=p.timeSeconds>=.060-1.e-9&&p.timeSeconds<=.090+1.e-9;
    const auto unsupported=planNativeVirtualPitch(holes,group,geometry);
    check("30ms_island_cannot_fabricate_dwell_or_broaden_anchor_support",gap(unsupported)<0&&unsupported.issue.contains("own-body"));
    bool noUvBridge=true;
    for(const auto supported:{.020,.029,.031})
    {
        auto t=track;for(auto& p:t.clips[1].notes[0].contour)p.voiced=p.timeSeconds>=.060-1.e-9&&p.timeSeconds<=.060+supported+1.e-9;
        const auto p=planNativeVirtualPitch(t,group,geometry);noUvBridge&=gap(p)<0&&p.issue.isNotEmpty();
    }
    check("20_29_31ms_support_boundaries_withdraw_instead_of_filling_UV",noUvBridge);
    auto authored=group;const auto hops=nativeVirtualPitchHops(group,geometry);
    if(!old.segments.empty()&&!hops.empty())
    {
        NativeVirtualGroup encoded;juce::String why;
        if(prepareNativeVirtualPitchCurve(track,hops[0].group,hops[0].geometry,old.segments.front().points,encoded,why))
        {NativeVirtualHopPitchCurve h;h.leftNoteId=encoded.orderedNoteIds.front();h.rightNoteId=encoded.orderedNoteIds.back();h.pitchCurve=encoded.pitchCurve;h.pitchCurveEncoding=encoded.pitchCurveEncoding;h.pitchFromOffsetSeconds=encoded.pitchFromOffsetSeconds;h.pitchToOffsetSeconds=encoded.pitchToOffsetSeconds;authored.hopPitchCurves.push_back(h);}
    }
    check("saved_explicit_V2_hop_not_rebudgeted",!authored.hopPitchCurves.empty()&&signature(baseline(track,authored,geometry))==signature(planNativeVirtualPitch(track,authored,geometry,-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),true,&nativeVirtualDefaultAutomaticBodyPolicy())));
    auto frozen=track;for(auto& c:frozen.clips)for(auto& n:c.notes){n.nativeSourceTrendTranspose=false;n.pitchSupportAuthored=true;n.nativePitchHandlesPlaced=true;n.pitchControlPoints={{0,n.midiNote},{n.durationSeconds,n.midiNote}};}
    check("frozen_host_explicit_note_controls_not_reshaped",signature(planNativeVirtualPitch(frozen,group,geometry))==signature(baseline(frozen,group,geometry)));
    auto continuous=fixture(.24,0,7,true);
    for(int i=0;i<3;++i)
    {
        auto& c=continuous.clips[std::size_t(i)];auto& n=c.notes[0];c.startSeconds=i*.24;c.sourceOffsetSeconds=i*.24;c.durationSeconds=c.sourceDurationSeconds=.24;c.sourceTimeMap={{0,0},{.24,.24}};n.startSeconds=0;n.nativeScoreMaterialAligned=false;n.nativeSegments.clear();n.consonantSeconds=0;
    }
    NativeVirtualConnectionPlan forbidden;juce::String why;
    check("physically_continuous_same_source_stays_on_existing_authority",!planNativeVirtualConnection(continuous,group.orderedNoteIds,forbidden,why)&&why.contains("source-continuity"));
    check("source_reference_and_author_factors_unchanged",track.clips[1].notes[0].drift==1&&track.clips[1].notes[0].modulation==1&&track.clips[1].notes[0].pitchControlPoints.empty()&&track.clips[1].sourceTimeMap.size()==2&&track.clips[1].nativeSourcePitchComplete);
    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
