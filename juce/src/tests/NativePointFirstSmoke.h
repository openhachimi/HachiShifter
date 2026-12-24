#pragma once
#include "NativeLinkedPitchSmoke.h"
#include "../NativeVirtualRenderPlan.h"
namespace hachi
{
inline bool runNativePointFirstSmoke(const juce::File& folder, const juce::File& input)
{
    folder.createDirectory();bool ok=true;int checks=0;
    const auto check=[&](const juce::String& name,bool pass){ok &= pass;++checks;std::cout<<name<<'='<<pass<<std::endl;};
    const auto verify=[&](const ProjectData& data,const juce::String& tag){
        ProjectModel model;model.resetDocument(data);I18n strings;PianoRollComponent roll(model,strings);
        roll.setSize(1500,800);roll.setPixelsPerSecond(500);roll.setTool(PianoRollComponent::Tool::points);
        roll.setShowNativeWaveforms(false);roll.setShowOriginalPitchLine(false);
        auto expanded=data;expandProjectClipParts(expanded);
        juce::String issue;
        const auto owners=AudioEngine::diagnosticPreparedNativeTargetsAll(data,issue);
        check(tag+"_prepared_owners",issue.isEmpty()&&!owners.empty());
        double pointError=0,displayError=0,renderError=0;int count=0, compared=0;juce::String detail;
        for(const auto& track:expanded.tracks)if(trackShowsAllNativeRegions(track))
        {
            const auto lines=overlayNativeVirtualSingleLine(track,sharedPitchLines(track,data.nativeConnections),data.nativeVirtualGroups);roll.setFocusedTrack(track.id);
            for(const auto& clip:track.clips)
            {
                roll.setFocusedClip(clip.id);
                for(const auto& note:clip.notes)
                {
                    const auto* member=lines.memberFor(note.id);
                    if(!member||!member->line||!member->renderSharedCurve||member->connectionPitchOnly)continue;
                    const auto start=clip.startSeconds+note.startSeconds;
                    for(const auto& p:roll.diagnosticOfferedPitchAnchors(note.id))
                    {
                        const auto error=std::abs(member->line->midiAt(start+p.timeSeconds)-p.targetMidi);
                        pointError=std::max(pointError,double(error));++count;
                        const auto shown=roll.diagnosticPitchLineAt(note.id,start+p.timeSeconds);
                        displayError=std::max(displayError,shown?double(std::abs(*shown-p.targetMidi)):10000.);
                        if(error>.0002)detail+=note.id+","+juce::String(start+p.timeSeconds,9)+","+juce::String(error,6)+"\n";
                    }
                    const auto owner=std::find_if(owners.begin(),owners.end(),[&](const auto& o){
                        return o.trackId==track.id&&std::find(o.noteIds.begin(),o.noteIds.end(),note.id)!=o.noteIds.end();});
                    if(owner==owners.end()){check(tag+"_missing_owner_"+note.id,false);continue;}
                    for(const auto& [time,midi]:owner->frames)
                    {
                        if(time<start+1.e-7||time>start+note.durationSeconds-1.e-7||midi<=0)continue;
                        // Explicit connection graphs have their own later overlay.
                        if(!member->connectionPitchWindows.empty())continue;
                        const auto expected=member->line->midiAt(time)+float(vibratoCentsAt(note,time-start)/100.);
                        ++compared;renderError=std::max(renderError,double(std::abs(midi-expected)));
                    }
                }
            }
        }
        folder.getChildFile(tag+"-errors.csv").replaceWithText("note,time,midi_error\n"+detail);
        std::cout<<tag<<" points="<<count<<" point_error="<<pointError<<" display_error="<<displayError<<" render_error="<<renderError<<std::endl;
        check(tag+"_points_define_line",count>0&&pointError<.0002);
        check(tag+"_display_reads_same_line",displayError<.0002);
        check(tag+"_synthesis_reads_same_line",compared>0&&renderError<.0002);
    };
    // dev treats ordinary adjacent recordings as independent unless explicitly linked.
    check("linked_pitch_projection",runNativeLinkedPitchSmoke(folder.getChildFile("linked")));
    if(input.existsAsFile())
    {
        const auto hash=juce::SHA256(input).toHexString();ProjectModel actual;juce::String error;
        check("actual_project_load",actual.load(input,error));verify(actual.snapshot(),"actual-project");
        check("actual_project_not_modified",juce::SHA256(input).toHexString()==hash);
    }
    folder.getChildFile("result.json").replaceWithText("{\"checks\":"+juce::String(checks)+",\"ok\":"+(ok?"true":"false")+"}");return ok;
}
}
