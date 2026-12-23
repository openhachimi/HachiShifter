#pragma once
#include "../ProjectModel.h"
#include "../AudioEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
inline bool runNativeUnregisteredManualSmoke(const juce::File& output)
{
    const auto base=output.getChildFile("manual-"+juce::Uuid().toString());
    const auto sourceDir=base.getChildFile("ordinary-audio");if(sourceDir.createDirectory().failed())return false;
    const auto audio=sourceDir.getChildFile("untagged-recording.wav");
    constexpr int rate=48000;constexpr double duration=.9;
    {
        auto stream=audio.createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),rate,1,24,{},0):nullptr);
        juce::AudioBuffer<float> pcm(1,int(rate*duration));double phase=0;
        for(int i=0;i<pcm.getNumSamples();++i){phase+=juce::MathConstants<double>::twoPi*juce::MidiMessage::getMidiNoteInHertz(64)/rate;pcm.setSample(0,i,float(.13*std::sin(phase)+.03*std::sin(2*phase)));}
        if(!writer||!writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()))return false;
    }
    const auto original=juce::SHA256(audio).toHexString();bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+(pass||error.isEmpty()?juce::String{}:" | "+error)+"\n";std::cout<<name<<"="<<pass<<std::endl;error.clear();};
    ProjectModel model;const auto trackId=model.addTypedTrack(TrackType::hachi,"Unregistered manual");
    const auto clipId=model.addAudioFile(audio,duration,0,trackId);
    check("raw_audio_import_needs_no_material_registration",clipId.isNotEmpty());
    NoteData note;note.id="manual-note";note.label="manually divided voice";note.midiNote=note.sourceMidiCenter=64;
    note.durationSeconds=duration;note.sourcePitchMeasured=true;
    for(int i=0;i<=180;++i){const auto t=i*.005;note.contour.push_back({t,float(30*std::sin(t*juce::MathConstants<double>::twoPi*6)),0,true});}
    check("acoustic_notes_can_live_only_in_project",model.setClipNotesIfEmpty(clipId,{note}));
    const auto unchangedSource=[&]{return juce::SHA256(audio).toHexString()==original&&sourceDir.findChildFiles(juce::File::findFiles,true).size()==1;};
    check("analysis_does_not_implicitly_publish_sidecar_or_otto",unchangedSource());
    check("raw_acoustic_reference_can_attach_without_registration",model.setNativeTrimSourceAnalysis(audio,{note},original));
    const auto rightId=model.splitNote(note.id,.4);check("manual_note_split_without_catalogue",rightId.isNotEmpty());
    const auto find=[&](const ProjectData& data,const juce::String& id)->const NoteData*
    {for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)return &n;return nullptr;};
    auto split=model.snapshot();const auto* right=find(split,rightId);
    check("split_keeps_unregistered_source_identity",right&&right->materialAudioId.isEmpty()&&right->materialRegionId.isEmpty()&&split.tracks.back().voicebankDirectory==juce::File{});
    const auto beforePitch=model.contentFingerprint();
    check("manual_pitch_curve_does_not_require_source_registration",model.setNotePitchCurve(rightId,{{0,66,PitchCurveShape::linear},{.5,65,PitchCurveShape::linear}},true,true));
    const auto painted=model.contentFingerprint();
    check("one_manual_pitch_undo_without_library_mutation",model.undo()&&model.contentFingerprint()==beforePitch&&model.redo()&&model.contentFingerprint()==painted&&unchangedSource());
    model.resizeNote(rightId,.4,.6);auto resized=model.snapshot();right=find(resized,rightId);
    check("unregistered_manual_audio_remains_time_editable",right&&std::abs(right->durationSeconds-.6)<1.e-7);
    check("manual_edit_does_not_create_registration_files",unchangedSource());
    const auto saved=base.getChildFile("manual-project.hjpx");ProjectModel cold;
    check("unregistered_manual_project_round_trip",model.save(saved,error)&&cold.load(saved,error));
    const auto data=cold.snapshot();right=find(data,rightId);
    check("cold_manual_controls_and_optional_registration_preserved",right&&!right->pitchControlPoints.empty()&&right->materialAudioId.isEmpty()&&data.tracks.back().voicebankDirectory==juce::File{}&&unchangedSource());
    bool targetAudible=false;
    for(const auto& t:data.tracks)for(const auto& c:t.clips)if(c.id==clipId)
    {
        const auto request=AudioEngine::diagnosticNativeRequest(c,t);
        targetAudible=std::any_of(request.targetMidi.begin(),request.targetMidi.end(),[](float p){return p>64.5f&&p<67.f;});
    }
    check("edited_pitch_reaches_normal_audio_request_without_catalogue",targetAudible);
    const auto brokenDir=base.getChildFile("broken-annotation");brokenDir.createDirectory();
    const auto brokenAudio=brokenDir.getChildFile("still-raw.wav"),brokenManifest=brokenDir.getChildFile("otto.ini");
    check("existing_annotation_fixture",audio.copyFileTo(brokenAudio)&&brokenManifest.replaceWithText("[otto]\nversion=999\nunit=ms\n"));
    const auto brokenBytes=brokenManifest.loadFileAsString();ProjectModel independent;
    const auto independentTrack=independent.addTypedTrack(TrackType::hachi,"Ignore registration");
    const auto independentClip=independent.addAudioFile(brokenAudio,duration,0,independentTrack,nullptr,UtauMode::classic,false);
    const auto independentData=independent.snapshot();bool bare=false;
    for(const auto& t:independentData.tracks)for(const auto& c:t.clips)if(c.id==independentClip)bare=c.notes.empty()&&c.materialSourceFingerprint.isEmpty()&&t.voicebankDirectory==juce::File{};
    check("explicit_raw_path_ignores_even_invalid_source_registration",independentClip.isNotEmpty()&&bare&&brokenManifest.loadFileAsString()==brokenBytes&&juce::SHA256(brokenAudio).toHexString()==original);
    return output.getChildFile("unregistered-manual-verification.txt").replaceWithText(log)&&ok;
}
}
