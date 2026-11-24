#include "../ProjectModel.h"
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"
#include "../ClipParts.h"
#include "../NativeVirtualConnectionPlan.h"
#include <iostream>
namespace hachi {
bool runNativeVirtualGroupSmoke(const juce::File& folder,const juce::File& input,const juce::File& modelFolder)
{
    folder.createDirectory();bool ok=true;int checks=0;juce::String error;
    const auto check=[&](const juce::String& name,bool pass){ok&=pass;++checks;std::cout<<name<<"="<<pass<<std::endl;};
    ProjectModel model;
    check("load_existing_project",model.load(input,error));if(!ok)return false;
    auto original=model.snapshot();
    check("old_project_groups_default_off",std::all_of(original.tracks.begin(),original.tracks.end(),[](const auto& t){return t.nativeVirtualGroups.empty();}));
    std::size_t trackIndex=original.tracks.size();std::vector<juce::String> ids;
    for(std::size_t ti=0;ti<original.tracks.size()&&ids.empty();++ti)
    {
        const auto& track=original.tracks[ti];if(!trackShowsAllNativeRegions(track))continue;
        std::vector<std::pair<double,juce::String>> candidates;
        for(const auto& clip:track.clips)for(const auto& n:clip.notes)if(!n.nativeUnpitched)candidates.emplace_back(clip.startSeconds+n.startSeconds,n.id);
        std::stable_sort(candidates.begin(),candidates.end());
        for(std::size_t i=1;i<candidates.size();++i)
        {
            std::vector<juce::String> pair{candidates[i-1].second,candidates[i].second};
            NativeVirtualConnectionPlan plan;juce::String issue;
            if(planNativeVirtualConnection(track,pair,plan,issue)&&nativeVirtualOwnersIndependentlyRenderable(track,plan,issue))
            {ids=pair;trackIndex=ti;break;}
        }
    }
    check("existing_project_adjacent_pair_found",ids.size()==2);if(ids.empty())return false;
    check("enable_group",model.setNativeVirtualConnection(ids,true,error));
    auto active=model.snapshot();const auto& track=active.tracks[trackIndex];
    std::cout<<"real_track="<<trackIndex<<"|members="<<ids[0]<<","<<ids[1]<<"|stretch="<<int(track.stretchAlgorithm)<<std::endl;
    check("one_enabled_group",track.nativeVirtualGroups.size()==1&&track.nativeVirtualGroups.front().enabled);
    const auto controls=[](const TrackData& t){juce::String value;for(const auto& c:t.clips)for(const auto& n:c.notes)
        {value+=n.id+":"+juce::String(n.startSeconds,12)+":"+juce::String(n.durationSeconds,12);for(const auto& p:n.pitchControlPoints)value+=juce::String(p.timeSeconds,12)+","+juce::String(p.targetMidi,7)+","+juce::String(int(p.shape))+";";}return value;};
    check("enable_preserves_authored_points_and_timing",controls(track)==controls(original.tracks[trackIndex]));
    auto lines=sharedPitchLines(track,active.nativeConnections);
    check("one_derived_line_for_both_notes",lines.memberFor(ids[0])&&lines.memberFor(ids[1])&&lines.memberFor(ids[0])->line==lines.memberFor(ids[1])->line);
    check("group_save",model.save(folder.getChildFile("group-enabled.hjpx"),error));
    ProjectModel reopened;check("group_load",reopened.load(folder.getChildFile("group-enabled.hjpx"),error));
    check("group_state_roundtrip",reopened.snapshot().tracks[trackIndex].nativeVirtualGroups.front().enabled);
    check("disable_from_one_member",model.setNativeVirtualConnection({ids[0]},false,error));
    check("disabled_group_retains_notes",controls(model.snapshot().tracks[trackIndex])==controls(track));
    check("undo_toggle",model.undo()&&model.snapshot().tracks[trackIndex].nativeVirtualGroups.front().enabled);
    check("remove_group_only",model.removeNativeVirtualConnection({ids[1]})&&model.snapshot().tracks[trackIndex].nativeVirtualGroups.empty());
    model.resetDocument(active);
    // Free handle motion crosses the former seam. A derived curve is updated,
    // while the other note's stored controls are never overwritten.
    const NoteData* first=nullptr;double firstStart=0;
    for(const auto& c:track.clips)for(const auto& n:c.notes)if(n.id==ids[0]){first=&n;firstStart=c.startSeconds+n.startSeconds;}
    auto moved=ownPitchPoints(*first);if(moved.empty())moved={{0,first->midiNote},{first->durationSeconds,first->midiNote}};
    moved.front().timeSeconds=-.05;moved.front().targetMidi+=.75f;
    check("local_free_point_edit",model.setNotePitchCurve(ids[0],moved,true,true));
    auto edited=model.snapshot();auto editedLines=sharedPitchLines(edited.tracks[trackIndex],edited.nativeConnections);
    check("moved_point_defines_group_line",std::abs(editedLines.memberFor(ids[0])->line->midiAt(firstStart-.05)-moved.front().targetMidi)<.0002f);
    check("peer_waveform_invalidated",AudioEngine::nativeClipWaveformHash(track.clips.front(),track)!=AudioEngine::nativeClipWaveformHash(edited.tracks[trackIndex].clips.front(),edited.tracks[trackIndex]));
    // Render the ACTUAL saved track with only the explicit in-memory group added.
    for(std::size_t i=0;i<active.tracks.size();++i){active.tracks[i].muted=i!=trackIndex;active.tracks[i].solo=false;}
    AudioEngine engine(false);engine.setHifiganModelDirectory(modelFolder);engine.prepareToPlay(256,48000);
    engine.syncProject(active,true);
    auto traces=engine.diagnosticVirtualTargets();check("one_whole_group_request",traces.size()==1&&traces.front().sources==2);
    if(traces.empty()){std::cout<<engine.activeRenderWarnings()<<std::endl;return false;}
    double errorMidi=0,displayError=0;
    ProjectModel visible;visible.resetDocument(active);I18n strings;PianoRollComponent roll(visible,strings);
    roll.setFocusedTrack(track.id);roll.setSize(1200,700);roll.setTool(PianoRollComponent::Tool::points);
    double handleError=0;int handles=0;
    for(const auto& c:track.clips)for(const auto& n:c.notes)if(std::find(ids.begin(),ids.end(),n.id)!=ids.end())
        for(const auto& p:roll.diagnosticOfferedPitchAnchors(n.id))
        {++handles;handleError=std::max(handleError,double(std::abs(lines.memberFor(n.id)->line->midiAt(c.startSeconds+n.startSeconds+p.timeSeconds)-p.targetMidi)));}
    check("all_offered_group_handles_lie_on_line",handles>0&&handleError<.0002);
    juce::String csv="time,midi\n";
    const auto& trace=traces.front();const auto* member=lines.memberFor(ids[0]);
    for(std::size_t i=0;i<trace.targetMidi.size();++i)
    {
        const double time=std::min(trace.to,trace.from+i*.005);
        const float expected=member->line->midiAt(time)+member->virtualVibratoMidi(time);
        errorMidi=std::max(errorMidi,double(std::abs(trace.targetMidi[i]-expected)));
        const auto shown=roll.diagnosticPitchLineAt(ids[0],time);
        if(shown)displayError=std::max(displayError,double(std::abs(*shown-member->line->midiAt(time))));
        csv+=juce::String(time,9)+","+juce::String(trace.targetMidi[i],7)+"\n";
    }
    folder.getChildFile("actual-group-target.csv").replaceWithText(csv);
    check("visible_line_equals_assembly_target",errorMidi<.0002&&displayError<.0002);
    std::cout<<"target_midi_error="<<errorMidi<<"|display_midi_error="<<displayError<<"|from="<<trace.from<<"|to="<<trace.to<<std::endl;
    for(int wait=0;wait<18000&&engine.renderProgress();++wait)juce::Thread::sleep(10);
    check("group_render_completed",!engine.renderProgress());
    check("actual_source_assembly_backend",engine.activeRenderBackends().contains("source-assembly-v1"));
    std::cout<<"backend="<<engine.activeRenderBackends()<<"|warning="<<engine.activeRenderWarnings()<<std::endl;
    engine.refreshNativeWaveforms();auto waves=engine.nativeClipWaveforms();
    check("rendered_waveforms_published",waves&&!waves->empty());
    bool waveformIdentity=true;int waveformOwners=0;
    auto viewData=active;expandProjectClipParts(viewData,true);
    for(const auto& part:viewData.tracks[trackIndex].clips)
        if(std::any_of(part.notes.begin(),part.notes.end(),[&](const auto& n){return std::find(ids.begin(),ids.end(),n.id)!=ids.end();}))
        {
            ++waveformOwners;const auto hash=AudioEngine::nativeClipWaveformHash(part,viewData.tracks[trackIndex]);
            waveformIdentity&=waves&&std::any_of(waves->begin(),waves->end(),[&](const auto& w){return w.audioHash==hash;});
        }
    check("group_waveforms_match_actual_view_identity",waveformOwners>0&&waveformIdentity);
    for(const auto& c:track.clips)if(std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==ids[0];})){roll.setFocusedClip(c.id);break;}
    roll.setPixelsPerSecond(1600);roll.setRowHeight(32);roll.setNativeClipWaveforms(waves);
    roll.setShowNativeRenderedWaveforms(true);roll.setShowOriginalPitchLine(false);
    const auto screenshot=roll.createComponentSnapshot({std::max(0,roll.pixelForSeconds(trace.from-.1)),
        int(roll.diagnosticYForMidi(64)),1200,320});
    // First paint resolves the automatic MIDI range in a headless component.
    const auto settled=roll.createComponentSnapshot({std::max(0,roll.pixelForSeconds(trace.from-.1)),
        int(roll.diagnosticYForMidi(64)),1200,320});
    if(auto stream=folder.getChildFile("actual-group-pitch.png").createOutputStream())juce::PNGImageFormat{}.writeImageToStream(settled,*stream);
    std::cout<<"capture_x="<<roll.pixelForSeconds(trace.from-.1)<<"|capture_y="<<roll.diagnosticYForMidi(64)<<"|canvas="<<roll.getWidth()<<","<<roll.getHeight()<<"|hits="<<roll.diagnosticHitCount()<<std::endl;
    roll.setShowNativeRenderedWaveforms(false);
    const auto sourceImage=roll.createComponentSnapshot({std::max(0,roll.pixelForSeconds(trace.from-.1)),int(roll.diagnosticYForMidi(64)),1200,320});
    if(auto stream=folder.getChildFile("actual-group-source.png").createOutputStream())juce::PNGImageFormat{}.writeImageToStream(sourceImage,*stream);
    WavExportOptions opts;opts.sampleRate=48000;opts.channels=2;opts.bitDepth=32;
    check("actual_group_audio_exported",engine.exportWav(folder.getChildFile("group-enabled.wav"),error,track.id,std::max(0.,trace.from-.15),trace.to+.15,opts));
    check("whole_track_with_group_exported",engine.exportWav(folder.getChildFile("track-enabled.wav"),error));
    // Same instance: disable then reenable verifies cache and playback routing.
    auto disabled=active;disabled.tracks[trackIndex].nativeVirtualGroups.front().enabled=false;engine.syncProject(disabled,true);
    check("disabled_no_assembly_requests",engine.diagnosticVirtualTargets().empty());
    for(int wait=0;wait<18000&&engine.renderProgress();++wait)juce::Thread::sleep(10);
    check("disabled_track_exported",engine.exportWav(folder.getChildFile("track-disabled.wav"),error));
    engine.syncProject(active,true);for(int wait=0;wait<18000&&engine.renderProgress();++wait)juce::Thread::sleep(10);
    check("reenabled_group_audio_exported",engine.exportWav(folder.getChildFile("group-reenabled.wav"),error,track.id,std::max(0.,trace.from-.15),trace.to+.15,opts));
    // Independent recordings with a genuine overlap, then a separated route.
    // Exercise both assembly backends and the fully-covered-owner path.
    ProjectData fixture;TrackData ft;ft.id="virtual-fixture";ft.trackType=TrackType::hachi;
    ft.compose=true;ft.pitchAlgorithm=PitchAlgorithm::world;ft.volume=.2f;
    for(int index=0;index<3;++index)
    {
        const auto file=folder.getChildFile("source-"+juce::String(index)+".wav");
        juce::AudioBuffer<float> pcm(1,33600);
        const double hz=220.*std::pow(2.,index/12.);
        for(int sample=0;sample<pcm.getNumSamples();++sample)
        {const double phase=2*juce::MathConstants<double>::pi*hz*sample/48000.;pcm.setSample(0,sample,float(.22*std::sin(phase)+.07*std::sin(phase*2)));}
        juce::WavAudioFormat format;auto stream=file.createOutputStream();stream->setPosition(0);stream->truncate();
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(),48000,1,24,{},0));
        if(!writer){check("fixture_source_written",false);return false;}stream.release();writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());writer.reset();
        ClipData clip;clip.id="source"+juce::String(index);clip.sourceFile=file;clip.startSeconds=1.+index*.5;
        clip.durationSeconds=clip.sourceDurationSeconds=.7;
        NoteData note;note.id="endpoint"+juce::String(index);note.durationSeconds=.7;note.midiNote=note.sourceMidiCenter=float(57+index);
        note.sourcePitchMeasured=true;note.nativeIndependentPitch=note.nativePitchHandlesPlaced=true;
        note.pitchControlPoints={{.05,float(60+index)},{.65,float(60+index)}};
        for(int f=0;f<=140;++f)note.contour.push_back({f*.005,0,0,true,0,true});
        clip.notes.push_back(note);ft.clips.push_back(clip);
    }
    fixture.tracks.push_back(ft);ProjectModel fm;fm.resetDocument(fixture);
    check("cross_source_three_member_group",fm.setNativeVirtualConnection({"endpoint0","endpoint1","endpoint2"},true,error));
    auto grouped=fm.snapshot();
    for(const auto algorithm:{PitchAlgorithm::world,PitchAlgorithm::nsfHifigan})
    {
        const auto name=algorithm==PitchAlgorithm::world?juce::String("world"):juce::String("nsf");
        grouped.tracks[0].pitchAlgorithm=algorithm;
        AudioEngine decoder(false);decoder.prepareToPlay(256,48000);decoder.setHifiganModelDirectory(modelFolder);decoder.syncProject(grouped,true);
        const auto targets=decoder.diagnosticVirtualTargets();
        check(name+"_three_sources_one_request",targets.size()==1&&targets.front().sources==3);
        for(int wait=0;wait<18000&&decoder.renderProgress();++wait)juce::Thread::sleep(10);
        check(name+"_whole_group_render",decoder.activeRenderBackends().contains("source-assembly-v1")&&decoder.activeRenderWarnings().isEmpty());
        check(name+"_overlap_audio_export",decoder.exportWav(folder.getChildFile(name+"-overlap.wav"),error,ft.id,1.,2.7,opts));
        decoder.refreshNativeWaveforms();auto wave=decoder.nativeClipWaveforms();
        check(name+"_all_member_waveforms",wave&&wave->size()==3);
        const auto curve=sharedPitchLines(grouped.tracks[0]);bool common=true;
        for(const auto& id:{"endpoint0","endpoint1","endpoint2"})common&=curve.memberFor(id)&&curve.memberFor(id)->line==curve.memberFor("endpoint0")->line;
        check(name+"_overlap_one_pitch_authority",common);
    }
    auto withGap=grouped;withGap.tracks[0].clips[2].startSeconds=2.5;
    NativeVirtualConnectionPlan gapPlan;
    check("moved_group_retains_identity_across_gap",planNativeVirtualConnection(withGap.tracks[0],{"endpoint0","endpoint1","endpoint2"},gapPlan,error,NativeVirtualResolveMode::retainedConnection));
    double silentWeight=0;for(std::size_t i=0;i<3;++i)silentWeight+=nativeVirtualMemberContribution(gapPlan,i,2.35);
    check("gap_does_not_invent_audio",silentWeight==0);
    auto intruder=fixture;auto other=intruder.tracks[0].clips[0];other.id="unselected-voice";other.notes[0].id="unselected-note";other.startSeconds=1.6;intruder.tracks[0].clips.push_back(other);
    ProjectModel rejected;rejected.resetDocument(intruder);
    check("unselected_crossing_voice_rejected",!rejected.setNativeVirtualConnection({"endpoint0","endpoint1"},true,error));
    std::cout<<"checks="<<checks<<"|passed="<<ok<<std::endl;return ok;
}}
