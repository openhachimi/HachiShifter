#pragma once
#include "../PianoRollComponent.h"
#include "../NativeVirtualRenderPlan.h"
#include "../AudioEngine.h"
#include <iostream>
#include <algorithm>
#include <cmath>
#include <limits>

namespace hachi
{
// Synthetic-only: callers supply an owned output directory. No installed/user
// project, model inference, or live GUI is needed. Register in Main's CLI harness.
inline bool runNativeFinalPitchEditingSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("native-final-pitch-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;
    bool ok=true;int total=0;juce::String error,log;
    const auto check=[&](const juce::String& name,bool pass)
    {++total;ok&=pass;log+=name+"="+(pass?"PASS":"FAIL")+" | "+error+"\n";error.clear();};
    const auto finish=[&]
    {const bool written=root.getChildFile("verification.txt").replaceWithText(log);std::cout<<"native_final_pitch_editing_passed="<<ok<<"|checks="<<total<<"|fixture="<<root.getFullPathName()<<std::endl;if(!ok)std::cerr<<log<<std::endl;return ok&&written;};
    const auto near=[](double a,double b){return std::abs(a-b)<1.e-4;};
    const auto maxDifference=[](const std::vector<float>& a,const std::vector<float>& b)
    {if(a.size()!=b.size())return std::numeric_limits<double>::infinity();double d=0;for(std::size_t i=0;i<a.size();++i)d=std::max(d,double(std::abs(a[i]-b[i])));return d;};
    const auto writeAudio=[](const juce::File& file,float midi,bool twoPitchSlices=false)
    {
        juce::AudioBuffer<float> pcm(1,96000);
        for(int i=0;i<pcm.getNumSamples();++i)
        {
            const auto hz=440.*std::exp2(((twoPitchSlices?(i<48000?60.:64.):midi)-69.)/12.);
            pcm.setSample(0,i,float(.1*std::sin(juce::MathConstants<double>::twoPi*hz*i/48000.)));
        }
        auto out=file.createOutputStream();juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(out?wav.createWriterFor(out.release(),48000,1,24,{},0):nullptr);
        return writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    const auto fixture=[&](bool overlap)
    {
        ProjectData data;TrackData track;track.id="native";track.trackType=TrackType::hachi;track.compose=true;track.pitchAlgorithm=PitchAlgorithm::world;
        for(int i=0;i<2;++i)
        {
            ClipData clip;clip.id="owner-"+juce::String(i);
            clip.sourceFile=root.getChildFile(overlap?"virtual-"+juce::String(i)+".wav":"graph-shared.wav");
            clip.startSeconds=i;clip.durationSeconds=clip.sourceDurationSeconds=overlap?1.2:1.;clip.sourceTimeMap={{0,0},{clip.durationSeconds,clip.durationSeconds}};
            if(!overlap)
            {
                // Two true contiguous source slices of ONE two-second recording:
                // left source [0,1], right source [1,2], not independent copies.
                clip.sourceOffsetSeconds=i;clip.materialSourceUsageGroupId="legacy-shared-usage";
            }
            NoteData note;note.id=i?"right":"left";note.label=note.id;note.midiNote=note.sourceMidiCenter=i?64:60;note.durationSeconds=clip.durationSeconds;
            note.sourcePitchMeasured=true;note.nativePitchHandlesPlaced=true;note.utauAutoPitchTransition=false;
            // Deliberately put a hidden own control under the final graph line.
            note.pitchControlPoints={{0,note.midiNote,PitchCurveShape::linear},{.97,note.midiNote,PitchCurveShape::linear},{note.durationSeconds,note.midiNote,PitchCurveShape::linear}};
            for(int j=0;j<=int(std::round(note.durationSeconds/.005));++j)note.contour.push_back({j*.005,0,0,true});
            clip.notes={note};track.clips.push_back(clip);
        }
        data.tracks={track};return data;
    };
    I18n strings;strings.setLanguage(I18n::Language::enUS);
    for(const bool virtualGroup:{false,true})
    {
        const juce::String tag=virtualGroup?"virtual_":"graph_";
        auto seed=fixture(virtualGroup);
        if(!virtualGroup)
        {
            // A real legacy saved graph fixture. Current native portamento
            // creation intentionally routes new cross-source links to groups.
            NativeConnection edge;edge.id="legacy-pitch";edge.leftNoteId="left";edge.rightNoteId="right";edge.type="pitch-portamento";
            edge.pitchCurve={{.8,60,PitchCurveShape::linear},{1.2,64,PitchCurveShape::linear}};seed.nativeConnections={edge};
        }
        ProjectModel model;model.resetDocument(seed);
        if(virtualGroup)
        {
            for(const auto& clip:seed.tracks[0].clips)check(tag+"own_synthetic_audio_"+clip.id,writeAudio(clip.sourceFile,clip.notes[0].midiNote));
            check(tag+"portamento_authority",model.setNotesPortamento({"left","right"},true,error,.4));
        }
        else
        {
            check(tag+"same_physical_recording_two_true_slices",writeAudio(seed.tracks[0].clips[0].sourceFile,60,true)
                &&seed.tracks[0].clips[0].sourceFile==seed.tracks[0].clips[1].sourceFile
                &&seed.tracks[0].clips[0].sourceOffsetSeconds==0&&seed.tracks[0].clips[1].sourceOffsetSeconds==1);
            auto crossSource=seed;crossSource.tracks[0].clips[1].sourceFile=root.getChildFile("legacy-other-source.wav");
            model.resetDocument(crossSource);const auto before=model.contentFingerprint();const auto revision=model.revisionNumber();
            const bool rejected=!model.setConnectionPitchCurve("legacy-pitch",{{.8,60,PitchCurveShape::linear},{1.,62,PitchCurveShape::linear},{1.2,64,PitchCurveShape::linear}},error);
            check(tag+"cross_source_legacy_stays_read_only",rejected&&error.contains("Legacy cross-source curves are read-only")
                &&model.contentFingerprint()==before&&model.revisionNumber()==revision&&!model.canUndo());
            model.resetDocument(seed);
        }
        auto created=model.snapshot();juce::String id;
        if(virtualGroup&&!created.nativeVirtualGroups.empty())id=created.nativeVirtualGroups.front().id;
        else if(!created.nativeConnections.empty())id=created.nativeConnections.front().id;
        check(tag+"expected_resolved_owner",id.isNotEmpty()&&(virtualGroup?!created.nativeVirtualGroups.empty():!created.nativeConnections.empty()));
        if(id.isEmpty())return finish();
        const std::vector<PitchCurveEditPoint> controls{{.8,60,PitchCurveShape::linear},{1.,62,PitchCurveShape::linear},{1.2,64,PitchCurveShape::linear}};
        check(tag+"manual_final_curve",model.setConnectionPitchCurve(id,controls,error));
        const auto base=model.snapshot();
        const auto baseNoteHash=AudioEngine::utauNoteRenderHash(base.tracks[0].clips[0].notes[0]);
        PianoRollComponent roll(model,strings);roll.setReadsVoicebankInBackground(false);roll.setBounds(0,0,1100,1900);
        roll.setPixelsPerSecond(500);roll.setRowHeight(24);roll.setFocusedTrack("native");roll.setFocusedClip("owner-0");roll.setShowPitchLine(true);
        const auto refresh=[&]{model.dispatchPendingMessages();roll.diagnosticRefresh();};
        const auto mouse=[&](juce::Point<float> at,juce::Point<float> down,int clicks=1)
        {return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),clicks,at!=down);};
        const auto targets=[&](const ProjectData& data){return AudioEngine::diagnosticNativeTargetMidi(data,0,0);};
        std::vector<float> clipScopeTarget;
        for(const auto scope:{PianoRollComponent::PitchScope::focusedClip,PianoRollComponent::PitchScope::currentTrack})
        {
            model.resetDocument(base);refresh();roll.setPitchScope(scope);roll.setTool(PianoRollComponent::Tool::line);
            const juce::String scopeTag=tag+(scope==PianoRollComponent::PitchScope::focusedClip?"clip_":"track_");
            const auto before=targets(base);const auto fingerprint=model.contentFingerprint();const auto revision=model.revisionNumber();
            // This y is outside the note rectangle. Hit the final curve domain,
            // not the hidden underlying own controls at MIDI60.
            const juce::Point<float> from(roll.diagnosticEdgeX(.95),roll.diagnosticYForMidi(65)),to(roll.diagnosticEdgeX(.99),roll.diagnosticYForMidi(65.4f));
            roll.mouseDown(mouse(from,from));roll.mouseDrag(mouse(to,from));
            check(scopeTag+"preview_is_not_commit",model.revisionNumber()==revision&&model.contentFingerprint()==fingerprint);
            const auto preview=roll.diagnosticPitchLineAt("left",.97);
            check(scopeTag+"preview_changes_same_final_line",preview&&near(*preview,65.2));
            roll.mouseUp(mouse(to,from));refresh();const auto edited=model.snapshot();const auto after=targets(edited);
            check(scopeTag+"one_stroke_one_transaction",model.revisionNumber()==revision+1);
            check(scopeTag+"production_target_samples_change",after.size()>194&&maxDifference(before,after)>.1&&near(after[194],65.2));
            check(scopeTag+"covered_note_writer_untouched",AudioEngine::utauNoteRenderHash(edited.tracks[0].clips[0].notes[0])==baseNoteHash);
            if(scope==PianoRollComponent::PitchScope::focusedClip)clipScopeTarget=after;
            else check(scopeTag+"same_effective_domain_as_clip_scope",maxDifference(clipScopeTarget,after)<1.e-4);
            const auto save=root.getChildFile(scopeTag+"edited.hjpx");ProjectModel cold;
            check(scopeTag+"cold_reopen_preserves_final_samples",model.save(save,error)&&cold.load(save,error)&&maxDifference(after,targets(cold.snapshot()))<1.e-4);
            check(scopeTag+"single_undo_restores_all_writers",model.undo()&&model.contentFingerprint()==fingerprint&&!model.canUndo());
        }
        std::vector<float> mixedClipTarget;
        for(const auto scope:{PianoRollComponent::PitchScope::focusedClip,PianoRollComponent::PitchScope::currentTrack})
        {
            model.resetDocument(base);refresh();roll.setPitchScope(scope);roll.setTool(PianoRollComponent::Tool::line);
            const auto fingerprint=model.contentFingerprint();const auto revision=model.revisionNumber();
            const juce::Point<float> from(roll.diagnosticEdgeX(.7),roll.diagnosticYForMidi(61)),to(roll.diagnosticEdgeX(1.1),roll.diagnosticYForMidi(63));
            roll.mouseDown(mouse(from,from));roll.mouseDrag(mouse(to,from));roll.mouseUp(mouse(to,from));refresh();
            const auto mixed=model.snapshot();const auto target=targets(mixed);
            check(tag+"mixed_base_and_graph_one_transaction",model.revisionNumber()==revision+1&&maxDifference(targets(base),target)>.1);
            // Target editing may add factual interpolation support, but original
            // source F0/without-vibrato/UV tuples must remain exactly intact.
            bool facts=true;for(const auto& p:base.tracks[0].clips[0].notes[0].contour)
            {
                const auto& actual=mixed.tracks[0].clips[0].notes[0].contour;
                const auto found=std::find_if(actual.begin(),actual.end(),[&](const auto& q){return q.timeSeconds==p.timeSeconds;});
                facts&=found!=actual.end()&&found->relativeCents==p.relativeCents&&found->withoutVibratoCents==p.withoutVibratoCents&&found->voiced==p.voiced;
            }
            check(tag+"mixed_edit_preserves_source_F0_facts",facts);
            if(scope==PianoRollComponent::PitchScope::focusedClip)mixedClipTarget=target;
            else check(tag+"mixed_scopes_have_same_final_samples",maxDifference(mixedClipTarget,target)<1.e-4);
            check(tag+"mixed_single_undo",model.undo()&&model.contentFingerprint()==fingerprint&&!model.canUndo());
        }
        model.resetDocument(base);refresh();roll.setTool(PianoRollComponent::Tool::points);
        const auto offered=roll.diagnosticOfferedPitchAnchors("left");
        check(tag+"hidden_own_point_not_offered",std::none_of(offered.begin(),offered.end(),[&](const auto& p){return near(p.timeSeconds,.97);}));
        const auto at=roll.diagnosticConnectionPitchPoint(id,1);check(tag+"effective_point_owner_available",at.has_value());
        if(at)
        {
            const auto before=targets(model.snapshot());const auto revision=model.revisionNumber();const auto moved=at->translated(0,-12);
            roll.mouseDown(mouse(*at,*at));roll.mouseDrag(mouse(moved,*at));roll.mouseUp(mouse(moved,*at));refresh();
            check(tag+"point_drag_changes_final_request_only",model.revisionNumber()==revision+1&&maxDifference(before,targets(model.snapshot()))>.1
                &&AudioEngine::utauNoteRenderHash(model.snapshot().tracks[0].clips[0].notes[0])==baseNoteHash);
            const auto points=roll.diagnosticConnectionPitchCurves();const auto count=points.empty()?0:points.front().points.size();
            const auto point=roll.diagnosticConnectionPitchPoint(id,1);
            if(point){roll.mouseDown(mouse(*point,*point));roll.mouseUp(mouse(*point,*point));roll.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));refresh();}
            const auto removed=roll.diagnosticConnectionPitchCurves();
            check(tag+"point_Delete_targets_graph_not_note",!removed.empty()&&removed.front().points.size()+1==count&&model.snapshot().tracks[0].clips[0].notes.size()==1
                &&AudioEngine::utauNoteRenderHash(model.snapshot().tracks[0].clips[0].notes[0])==baseNoteHash);
        }
        if(virtualGroup)
        {
            auto automatic=seed;for(auto& clip:automatic.tracks[0].clips){auto& note=clip.notes[0];note.pitchControlPoints.clear();note.nativePitchHandlesPlaced=false;}
            model.resetDocument(automatic);refresh();roll.setSelectedNoteIds({"left","right"});
            const auto before=targets(automatic);const auto revision=model.revisionNumber();
            roll.applyNoteMenuChoice("left",24,0,{});refresh();const auto enabled=model.snapshot();
            check(tag+"GUI_portamento_enables_real_automatic_pitch",model.revisionNumber()==revision+1&&!enabled.nativeVirtualGroups.empty()&&enabled.nativeVirtualGroups.front().automaticPitch
                &&maxDifference(before,targets(enabled))>.01);
        }
    }
    return finish();
}
}
