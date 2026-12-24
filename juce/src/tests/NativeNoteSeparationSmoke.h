#pragma once
#include "../ClipParts.h"
#include "../NativeSourceTimeMap.h"
#include "../ProjectModel.h"
#include <iostream>

namespace hachi
{
inline bool runNativeNoteSeparationSmoke(const juce::File& output)
{
    if (output.createDirectory().failed()) return false;
    bool ok = true;
    const auto check = [&](const char* name, bool pass) {
        std::cout << "separation_" << name << "=" << pass << std::endl;
        ok &= pass;
    };
    const auto source = output.getChildFile("vibrato.wav");
    auto stream = source.createOutputStream();
    if (!stream || !stream->setPosition(0) || stream->truncate().failed()) return false;
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(), 48000., 1, 24, {}, 0));
    if (!writer) return false;
    stream.release();
    juce::AudioBuffer<float> samples(1, 48000);
    double phase = 0.;
    for (int i = 0; i < samples.getNumSamples(); ++i)
    {
        const auto t = i / 48000.;
        phase += juce::MathConstants<double>::twoPi * 220. * std::exp2(.36 * std::sin(t*10.*juce::MathConstants<double>::pi)/12.) / 48000.;
        samples.setSample(0,i,float(.2*std::sin(phase)));
    }
    if (!writer->writeFromAudioSampleBuffer(samples,0,samples.getNumSamples())) return false;
    writer.reset();
    ProjectData initial;
    TrackData track; track.id="voice"; track.trackType=TrackType::hachi; track.pitchAlgorithm=PitchAlgorithm::mld5;
    ClipData clip; clip.id="clip"; clip.sourceFile=source; clip.durationSeconds=1.; clip.sourceDurationSeconds=1.;
    clip.startSeconds=2.; clip.sourceTimeMap={{0.,0.},{1.,1.}};
    NoteData n; n.id="a"; n.label="a"; n.durationSeconds=1.; n.midiNote=n.sourceMidiCenter=57.f;
    n.consonantSeconds=.085; n.sourcePitchMeasured=true; n.nativeSourceStartSeconds=0.; n.nativeSourceEndSeconds=1.;
    auto frames=std::make_shared<std::vector<NativeSourcePitchPoint>>();
    for (int i=0;i<=200;++i)
    {
        const auto t=i*.005;
        const auto cents=float(36.*std::sin(t*10.*juce::MathConstants<double>::pi));
        frames->push_back({t,57.f+cents/100.f,57.f,!(t>.46&&t<.545)});
        n.contour.push_back({t,0,0,true}); // edited/flat note cannot hide recorded FCPE
    }
    clip.nativeSourcePitch=frames; clip.nativeSourcePitchComplete=true; clip.notes={n};
    clip.notes[0].utauFlagCurves={{"g",{{0.,-20.f},{1.,60.f,PitchCurveShape::easeIn}}}};
    track.clips={clip}; initial.tracks={track};
    ProjectModel model; model.resetDocument(initial);
    juce::String error;
    const auto before=model.contentFingerprint();
    const auto first=model.splitNativeNotesAt({"a"},2.5);
    check("shared_clock_split",first.size()==1);
    if(first.size()!=1)return false;
    const auto b=first.front();
    check("continuous_f6_cut_defaults_soft_and_can_roundtrip",ProjectModel::nativeSeparationState(model.snapshot(),"a",b)==false
        &&model.setNativeSeparationHard("a",b,true,error)
        &&model.setNativeSeparationHard("a",b,false,error));
    check("new_seam_can_be_hardened",model.setNativeSeparationHard("a",b,true,error));
    const auto hard=model.snapshot();
    {
        // Slices of one continuous take refuse a virtual group by design. A
        // glide is the connection an artist can author over this seam: F6 must
        // keep it, say why in the UI language, and work once it is removed.
        ProjectModel linked;linked.resetDocument(hard);juce::String why;
        check("continuous_slices_refuse_virtual_group",!linked.setNativeVirtualConnectionForNotes({"a",b},true,false,why)&&linked.snapshot().nativeVirtualGroups.empty());
        const bool joined=linked.setNotesPortamento({"a",b},true,why);
        check("glide_over_hard_seam",joined&&linked.snapshot().nativeConnections.size()==1);
        if(!joined)std::cout<<"glide: "<<why<<std::endl;
        const auto baseline=linked.contentFingerprint();
        check("f6_keeps_authored_glide",!linked.setNativeSeparationHard("a",b,false,why)&&linked.contentFingerprint()==baseline);
        I18n labels;const auto previous=labels.getLanguage();labels.setLanguage(I18n::Language::zhCN);
        const auto shown=I18n::message(why);labels.setLanguage(previous);
        check("f6_refusal_is_translated",why.isNotEmpty()&&shown!=why&&!shown.startsWithChar('['));
        check("f6_restores_after_removing_glide",linked.setNotesPortamento({"a",b},false,why)&&linked.snapshot().nativeConnections.empty()
            &&linked.setNativeSeparationHard("a",b,false,why)&&ProjectModel::nativeSeparationState(linked.snapshot(),"a",b)==false);
    }
    {
        ProjectModel detached;detached.resetDocument(hard);const auto baseline=detached.contentFingerprint();
        const bool moved=detached.moveNativeNotes({b},.25,0.f,&error);
        const auto after=detached.snapshot();const auto& pieces=after.tracks.front().clips;
        const auto near=[](double x,double y){return std::abs(x-y)<1.e-7;};
        check("hard_move_keeps_b_length_and_a_clock",moved&&pieces.size()==2&&pieces[0].notes.size()==1&&pieces[1].notes.size()==1
            &&near(pieces[0].startSeconds,2.)&&near(pieces[0].durationSeconds,.5)&&near(pieces[0].sourceDurationSeconds,.5)
            &&near(pieces[0].notes.front().durationSeconds,.5)&&near(pieces[1].startSeconds,2.75)
            &&near(pieces[1].notes.front().durationSeconds,.5)&&near(pieces[1].sourceOffsetSeconds,.5)&&near(pieces[1].sourceDurationSeconds,.5));
        const auto shifted=detached.contentFingerprint();
        check("hard_gap_prevents_accidental_soft_join",!detached.setNativeSeparationHard("a",b,false,error)&&detached.contentFingerprint()==shifted);
        check("hard_move_is_one_history_entry",detached.undo()&&detached.contentFingerprint()==baseline&&detached.redo()&&detached.contentFingerprint()==shifted);
        ProjectModel cold;const auto path=output.getChildFile("hard-moved.hjpx");
        check("hard_pair_restores_after_reopen_and_return",detached.save(path,error)&&cold.load(path,error)
            &&cold.moveNativeNotes({b},-.25,0.f,&error)&&cold.setNativeSeparationHard("a",b,false,error)
            &&ProjectModel::nativeSeparationState(cold.snapshot(),"a",b)==false);
    }
    const auto& pair=hard.tracks.front().clips.front().notes;
    if(pair.size()!=2||pair[0].utauFlagCurves.empty()||pair[1].utauFlagCurves.empty())return false;
    bool flagSame=true;
    for (int i=0;i<=100;++i)
    {
        const auto t=i/100.;
        const auto& part=pair[t<.5?0:1];
        flagSame &= std::abs(flagCurveValueAt(part.utauFlagCurves[0].points,t-part.startSeconds)
            - flagCurveValueAt(clip.notes[0].utauFlagCurves[0].points,t))<1.e-4f;
    }
    check("preserves_eased_flag_across_cut",flagSame);
    const auto lines=sharedPitchLines(hard.tracks.front());
    const auto l=lines.memberFor("a"),r=lines.memberFor(b);
    // dev stores singleton lines on the notes, not in the shared-line index.
    check("hard_seam_breaks_effective_pitch_curve",!l&&!r&&!pair[0].connectedToNext&&!pair[1].connectedToPrevious);
    ProjectModel reopen;
    check("hard_seam_persists",model.save(output.getChildFile("separations.hjpx"),error)
        &&reopen.load(output.getChildFile("separations.hjpx"),error)&&reopen.setNativeSeparationHard("a",b,false,error));
    const auto soft=sharedPitchLines(reopen.snapshot().tracks.front());
    check("soft_seam_rejoins_effective_curve",soft.memberFor("a")&&soft.memberFor(b)&&soft.memberFor("a")->line==soft.memberFor(b)->line);
    const auto prior=reopen.contentFingerprint();
    check("editable_boundary_motion",reopen.moveNativeSeparations("a",b,.076,{},error));
    auto moved=reopen.snapshot();
    const auto& m=moved.tracks.front().clips.front();
    check("boundary_moves_without_stretching_audio",m.notes.size()==2&&std::abs(m.notes[1].startSeconds-.576)<1.e-8
        &&std::abs(m.notes[0].durationSeconds-.576)<1.e-8&&std::abs(m.durationSeconds-1.)<1.e-8);
    check("boundary_motion_single_undo",reopen.undo()&&reopen.contentFingerprint()==prior);
    const auto tail=reopen.splitNativeNotesAt({b},2.75);
    check("third_note_created",tail.size()==1);
    const auto chainBefore=reopen.contentFingerprint();
    check("move_two_selected_boundaries",tail.size()==1&&reopen.moveNativeSeparations("a",b,.05,{"a",b},error));
    const auto chain=reopen.snapshot().tracks.front().clips.front().notes;
    check("internal_note_shifts_without_length_change",chain.size()==3&&std::abs(chain[1].startSeconds-.55)<1.e-8
        &&std::abs(chain[1].durationSeconds-.25)<1.e-8&&std::abs(chain[2].startSeconds-.8)<1.e-8);
    check("move_two_boundaries_one_undo",reopen.undo()&&reopen.contentFingerprint()==chainBefore);
    const auto surviving=reopen.removeNativeSeparations("a",b,{"a",b});
    check("remove_two_seams_one_undo",surviving.size()==1&&reopen.snapshot().tracks.front().clips.front().notes.size()==1
        &&reopen.undo()&&reopen.contentFingerprint()==chainBefore);
    check("remove_known_hard_cut",model.removeNativeSeparations("a",b,{}).size()==1&&model.snapshot().tracks.front().clips.front().notes.size()==1);
    model.resetDocument(initial);
    const auto trills=model.separateNotesAsTrills({"a"});
    const auto separated=model.snapshot();
    check("dense_fcpe_finds_real_peaks",trills.size()>=6&&trills.size()<=9);
    const auto& notes=separated.tracks.front().clips.front().notes;
    bool respects=true;
    for(size_t i=1;i<notes.size();++i)
    {
        auto t=notes[i].startSeconds;
        respects &= t>.085 && !(t>.46 && t<.545) && std::abs(t-(.05+.1*std::round((t-.05)/.1)))<.011;
    }
    check("keeps_onset_and_unvoiced_gap",respects);
    check("trill_batch_single_undo",model.undo()&&model.contentFingerprint()==before);
    // The second child starts 400 ms into the parent, has 100 ms of padding,
    // and plays only [0.2,0.9] of the recording through a nonlinear clock.
    auto joinedData=initial;
    auto& parent=joinedData.tracks.front().clips.front();
    auto head=clip, tailSource=clip;
    head.id="first-source"; head.startSeconds=0.; head.durationSeconds=.4;
    head.sourceDurationSeconds=.4; head.sourceTimeMap={{0.,0.},{.4,.4}};
    head.notes.clear(); head.nativeSourcePitch.reset();
    tailSource.id="second-source"; tailSource.startSeconds=.4; tailSource.durationSeconds=.6;
    tailSource.audioStartSeconds=.1; tailSource.audioDurationSeconds=.5;
    tailSource.sourceOffsetSeconds=.2; tailSource.sourceDurationSeconds=.7;
    tailSource.sourceTimeMap={{.1,0.},{.35,.3},{.6,.7}}; tailSource.notes.clear();
    parent.parts={head,tailSource}; parent.sourceFile=juce::File{}; parent.nativeSourcePitch.reset();
    parent.nativeAudioLinked=true; parent.sourceTimeMap.clear();
    auto headNote=n,tailNote=n;
    headNote.id="head"; headNote.clipPartId=head.id; headNote.durationSeconds=.4;
    tailNote.id="tail"; tailNote.clipPartId=tailSource.id; tailNote.startSeconds=.5; tailNote.durationSeconds=.5;
    tailNote.nativeSourceStartSeconds=.2; tailNote.nativeSourceEndSeconds=.9; tailNote.consonantSeconds=0.;
    parent.notes={headNote,tailNote};
    {
        ProjectModel nested;nested.resetDocument(joinedData);
        const auto split=nested.splitNativeNotesAt({"tail"},parent.startSeconds+.75);
        check("nested_split_has_exact_child",split.size()==1);
        if(split.size()!=1)return false;
        const auto moving=split.front();
        check("nested_soft_to_hard",nested.setNativeSeparationHard("tail",moving,true,error));
        const auto beforeMove=nested.contentFingerprint();
        const auto intact=[&]{
            const auto data=nested.snapshot();
            for(const auto& c:data.tracks.front().clips)if(c.id==parent.id&&c.parts.size()==1&&c.parts.front().id==head.id)
                return c.notes.size()==1&&c.notes.front().id=="head"&&c.notes.front().durationSeconds==.4&&c.startSeconds==parent.startSeconds;
            return false;
        };
        check("nested_move_leaves_other_source_untouched",nested.moveNativeNotes({moving},.15,0.f,&error)&&intact());
        const auto movedData=nested.snapshot();bool leftOk=false,rightOk=false;
        for(const auto& c:movedData.tracks.front().clips)for(const auto& note:c.notes){
            if(note.id=="tail")leftOk=std::abs(c.startSeconds+note.startSeconds-parent.startSeconds-.5)<1.e-7&&std::abs(note.durationSeconds-.25)<1.e-7;
            if(note.id==moving)rightOk=std::abs(c.startSeconds+note.startSeconds-parent.startSeconds-.9)<1.e-7&&std::abs(note.durationSeconds-.25)<1.e-7;
        }
        check("nested_hard_move_preserves_clock",leftOk&&rightOk);
        check("nested_move_undo",nested.undo()&&nested.contentFingerprint()==beforeMove);
        check("nested_cut_keeps_other_take",nested.cutNativeAudioNotes({moving},nested.documentIdentity(),nested.revisionNumber())&&intact());
        check("nested_cut_single_undo",nested.undo()&&nested.contentFingerprint()==beforeMove);
    }
    model.resetDocument(joinedData);
    const auto childCuts=model.separateNotesAsTrills({"tail"});
    const auto childModel=model.snapshot();
    bool correctChild=childCuts.size()>=4;
    const auto& children=childModel.tracks.front().clips.front().notes;
    for (const auto& child:children)
    {
        if(child.id=="head"){correctChild &= child.startSeconds==0. && child.durationSeconds==.4;continue;}
        if(child.id=="tail")continue;
        const auto local=child.startSeconds-.5;
        const auto sourceTime=local<=.25 ? .2 + local*1.2 : .5 + (local-.25)*1.6;
        correctChild &= child.clipPartId==tailSource.id && sourceTime>.21 && sourceTime<.89
            && std::abs(child.nativeSourceStartSeconds-sourceTime)<1.e-7
            && !(sourceTime>.46&&sourceTime<.545)
            && std::abs(sourceTime-(.05+.1*std::round((sourceTime-.05)/.1)))<.006;
    }
    check("second_linked_child_peaks_follow_its_padded_warped_source_clock",correctChild);
    auto implicit=joinedData;
    auto& implicitParent=implicit.tracks[0].clips[0];
    implicitParent.parts[1].sourceTimeMap.clear();
    implicitParent.notes[1].consonantSeconds=.085;
    implicitParent.notes[1].attackSpeed=2.f;
    const auto audioClock=[](const ClipData& c){return nativeSourceTimeMap(c,c.audioLength(),c.audioStartSeconds);};
    const auto originalWarp=audioClock(expandedClipParts(implicitParent,true)[1]);
    model.resetDocument(implicit);
    const auto editedIds=model.splitNativeNotesAt({"tail"},implicitParent.startSeconds+.8);
    const auto updated=model.snapshot();
    const auto& updatedParent=updated.tracks[0].clips[0];
    const auto updatedWarp=audioClock(expandedClipParts(updatedParent,true)[1]);
    bool clockPreserved=editedIds.size()==1 && !updatedParent.parts[1].sourceTimeMap.empty()
        && std::abs(nativeSourceTimeAt(originalWarp,.3)-.42)>.015;
    for(int i=0;i<=100;++i)
        clockPreserved &= std::abs(nativeSourceTimeAt(originalWarp,i*.005)-nativeSourceTimeAt(updatedWarp,i*.005))<1.e-8;
    check("legacy_consonant_speed_warp_preserved_across_second_child_cut",clockPreserved);
    auto both=initial; auto c2=clip;c2.id="second";c2.notes[0].id="overlapping";both.tracks[0].clips.push_back(c2);
    model.resetDocument(both);
    auto exact=model.contentFingerprint();
    check("two_notes_at_one_absolute_time",model.splitNativeNotesAt({"a","overlapping"},2.6).size()==2);
    check("two_note_batch_single_undo",model.undo()&&model.contentFingerprint()==exact);
    check("stale_selection_atomic",model.splitNativeNotesAt({"a","missing"},2.6).empty()&&model.contentFingerprint()==exact);
    auto flat=initial;
    flat.tracks[0].clips[0].nativeSourcePitch.reset();
    auto& flatNote=flat.tracks[0].clips[0].notes[0];
    flatNote.vibratoEnabled=true;flatNote.vibratoLengthPercent=100.;
    for(auto& point:flatNote.contour){point.hasManualTarget=true;point.manualTargetCents=float(80.*std::sin(point.timeSeconds*30.));}
    model.resetDocument(flat);
    check("ignores_authored_pitch_and_synth_vibrato",model.separateNotesAsTrills({"a"}).empty()&&!model.canUndo());
    return ok;
}
}
