#pragma once
#include "../ProjectModel.h"
#include <iostream>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace hachi
{
inline bool runPitchOverlaySharingSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    TrackData track;track.id="overlay-sharing";track.pitchAlgorithm=PitchAlgorithm::world;
    auto primary=std::make_shared<SharedPitchLine>();primary->pieces.push_back({-std::numeric_limits<double>::infinity(),{{0,60},{10,65},{20,59}}});
    auto secondary=std::make_shared<SharedPitchLine>(*primary);secondary->pieces[0].points[0].targetMidi=72;
    SharedPitchLines input;ClipData clip;clip.id="overlay-owner";clip.durationSeconds=20;
    for(int i=0;i<80;++i){NoteData n;n.id="n-"+juce::String(i);n.startSeconds=i*.1;n.durationSeconds=.5;n.midiNote=60;n.pitchControlPoints={{0,60},{.5,62}};clip.notes.push_back(n);SharedPitchLineMember member;member.line=i<64?primary:secondary;member.drawFrom=n.startSeconds;member.drawTo=n.startSeconds+n.durationSeconds;member.renderSharedCurve=(i%2)==0;input.byNote[n.id]=member;}
    track.clips.push_back(clip);
    {
        auto overlapping=track;
        overlapping.clips.front().notes.clear();
        const auto append=[&](const char* id,double start,double end,float midi)
        {
            NoteData n;n.id=id;n.startSeconds=start;n.durationSeconds=end-start;n.midiNote=midi;
            n.nativeIndependentPitch=true;n.materialTargetPitchLocked=true;
            n.pitchControlPoints={{0,midi},{end-start,midi}};overlapping.clips.front().notes.push_back(std::move(n));
        };
        append("long",0.,3.,55);append("left",1.,2.,60);append("right",2.,2.5,64);
        const auto crossed=sharedPitchLines(overlapping);
        const auto* l=crossed.memberFor("left");const auto* r=crossed.memberFor("right");
        check("early_long_voice_blocks_join_across_short_left",l&&r&&!l->joinsNext&&!r->joinsPrevious&&l->line!=r->line);
        overlapping.clips.front().notes.erase(overlapping.clips.front().notes.begin());
        const auto alone=sharedPitchLines(overlapping);
        l=alone.memberFor("left");r=alone.memberFor("right");
        check("touching_pair_still_joins_without_third_voice",l&&r&&l->joinsNext&&r->joinsPrevious&&l->line==r->line);
    }
    ResolvedConnectionPitchCurve first;first.connectionId="first";first.active=true;first.fromSeconds=.3;first.toSeconds=7.3;first.points={{.3,60,PitchCurveShape::linear},{2,67,PitchCurveShape::natural},{7.3,62,PitchCurveShape::linear}};
    for(const auto& n:clip.notes)first.affectedNoteIds.push_back(n.id);
    auto second=first;second.connectionId="second";second.fromSeconds=1.7;second.toSeconds=2.4;second.points={{1.7,70,PitchCurveShape::linear},{2.4,66,PitchCurveShape::linear}};second.affectedNoteIds.resize(12);second.virtualSinglePitch=true;
    // Literal pre-optimization overlay for members already present in the view.
    const auto legacy=[](SharedPitchLines result,std::vector<ResolvedConnectionPitchCurve> curves)
    {
        std::stable_sort(curves.begin(),curves.end(),[](const auto& a,const auto& b){return a.fromSeconds<b.fromSeconds;});
        for(const auto& curve:curves)if(curve.active)for(const auto& id:curve.affectedNoteIds)
        {
            auto found=result.byNote.find(id);if(found==result.byNote.end())continue;const auto old=found->second.line;if(!old||old->pieces.empty())continue;
            auto line=std::make_shared<SharedPitchLine>();std::size_t restore=0;
            for(std::size_t i=0;i<old->pieces.size();++i){if(old->pieces[i].from<curve.fromSeconds)line->pieces.push_back(old->pieces[i]);if(old->pieces[i].from<=curve.toSeconds)restore=i;}
            line->pieces.push_back({curve.fromSeconds,curve.points});auto restored=old->pieces[restore];restored.from=curve.toSeconds;line->pieces.push_back(std::move(restored));for(const auto& piece:old->pieces)if(piece.from>curve.toSeconds)line->pieces.push_back(piece);
            if(found->second.connectionPitchWindows.empty())found->second.connectionPitchOnly=!found->second.renderSharedCurve;
            found->second.line=line;found->second.renderSharedCurve=true;if(curve.virtualSinglePitch)found->second.virtualSinglePitch=true;
            found->second.nativeSharedCurve=true;found->second.connectionPitchWindows.emplace_back(curve.fromSeconds,curve.toSeconds);
        }
        return result;
    };
    const auto once=overlayResolvedConnectionPitchCurves(track,input,{first});std::set<const SharedPitchLine*> identities;for(const auto& [_,m]:once.byNote)identities.insert(m.line.get());
    check("one_overlay_per_distinct_immutable_base",identities.size()==2);
    check("different_bases_never_merge",once.memberFor("n-0")->line!=once.memberFor("n-79")->line);
    const auto legacyMidi=[](const SharedPitchLine& line,double time)
    {if(line.pieces.empty())return 60.f;auto piece=line.pieces.begin();for(auto next=std::next(piece);next!=line.pieces.end();++next){if(next->from>time)break;piece=next;}return evaluatePitchCurve(piece->points,time);};
    SharedPitchLine boundaries;boundaries.pieces={{-std::numeric_limits<double>::infinity(),{{0,55}}},{1,{{0,61}}},{1,{{0,66}}},{3,{{0,70}}}};bool boundaryExact=true;
    for(double t:{-10.,0.,std::nextafter(1.,0.),1.,std::nextafter(1.,2.),std::nextafter(3.,0.),3.,9.})boundaryExact&=boundaries.midiAt(t)==legacyMidi(boundaries,t);
    check("binary_piece_lookup_keeps_last_equal_and_ULP_ownership",boundaryExact);
    const auto legacyCorners=[](const SharedPitchLine& line,double from,double to)
    {
        std::vector<double> corners{from};
        for(std::size_t i=0;i<line.pieces.size();++i){const auto start=i?line.pieces[i].from:-std::numeric_limits<double>::infinity(),end=i+1<line.pieces.size()?line.pieces[i+1].from:std::numeric_limits<double>::infinity();if(i&&start>from&&start<to)corners.push_back(start);for(const auto& p:line.pieces[i].points)if(p.timeSeconds>std::max(from,start)&&p.timeSeconds<std::min(to,end))corners.push_back(p.timeSeconds);}
        corners.push_back(to);std::sort(corners.begin(),corners.end());corners.erase(std::unique(corners.begin(),corners.end(),[](double a,double b){return std::abs(a-b)<1.e-9;}),corners.end());return corners;
    };
    bool cornersExact=true;for(const auto& range:std::vector<std::pair<double,double>>{{-5,20},{0,1},{1,3},{1,1},{std::nextafter(1.,0.),std::nextafter(3.,4.)},{5,2}})cornersExact&=boundaries.cornersBetween(range.first,range.second)==legacyCorners(boundaries,range.first,range.second);
    check("bounded_corner_lookup_matches_old_scan",cornersExact);
    const auto expected=legacy(input,{second,first}),actual=overlayResolvedConnectionPitchCurves(track,input,{second,first});bool exact=true,metadata=true;
    for(const auto& [id,a]:actual.byNote)
    {
        const auto& e=*expected.memberFor(id);exact&=a.line->pieces.size()==e.line->pieces.size();
        for(double t:{-.1,0.,.3,std::nextafter(.3,0.),1.7,2.,2.4,std::nextafter(2.4,3.),7.3,11.,20.,21.})exact&=a.line->midiAt(t)==legacyMidi(*e.line,t);
        for(int i=0;i<400;++i)exact&=a.line->midiAt(i*.051)==e.line->midiAt(i*.051);
        metadata&=a.connectionPitchOnly==e.connectionPitchOnly&&a.virtualSinglePitch==e.virtualSinglePitch&&a.renderSharedCurve==e.renderSharedCurve&&a.nativeSharedCurve==e.nativeSharedCurve&&a.drawFrom==e.drawFrom&&a.drawTo==e.drawTo&&a.connectionPitchWindows==e.connectionPitchWindows;
    }
    check("overlapping_overlays_match_legacy_values_and_endpoint_rules",exact);
    check("per_member_ownership_and_windows_unchanged",metadata);
    check("input_immutable_base_is_untouched",primary->pieces.size()==1&&primary->pieces[0].points[0].targetMidi==60);
    auto moved=first;moved.points[1].targetMidi+=1;const auto again=overlayResolvedConnectionPitchCurves(track,input,{moved});
    check("same_point_count_Y_edit_recomputes_overlay",again.memberFor("n-0")->line->midiAt(2)!=once.memberFor("n-0")->line->midiAt(2));
    return output.getChildFile("overlay-sharing-verification.txt").replaceWithText(log)&&ok;
}
}
