#pragma once
#include "../MainComponent.h"
#include "../OttoMaterialIO.h"
#include "../OttoMaterialMigration.h"
#include <iostream>

namespace hachi
{
inline void MainComponent::diagnosticTtsMaterialImport(const juce::File& output, const juce::File& source,
                                                      std::function<void(bool)> completed)
{
    output.createDirectory(); stopTimer(); audio.stop();
    struct State {
        bool ok = true; juce::StringArray lines;
        void check(const char* key, bool value) { ok &= value; lines.add(juce::String(key)+"="+(value?"1":"0")); }
    };
    auto state = std::make_shared<State>();
    juce::PropertiesFile::Options options; options.applicationName="tts-material-smoke";
    options.storageFormat=juce::PropertiesFile::storeAsXML;
    preferences=std::make_unique<juce::PropertiesFile>(output.getChildFile("settings.xml"),options);
    preferences->setValue("algorithm.inference",2);
    project.replace(ProjectData{});
    const auto track=project.addTrack("TTS native"); project.setTrackPitchAlgorithm(track,PitchAlgorithm::world);
    selectedTrackId=track;audio.setPosition(1.25);setAssetManagerVisible(true);
    const auto folder=output.getChildFile("materials");
    juce::String error;
    const auto file=assetManager->importGeneratedAudio(source,folder,project.snapshot().materialBrowserSessionId,error);
    state->check("actual_tts_audio_registered",file.existsAsFile()&&error.isEmpty());
    const auto hash=juce::SHA256(file).toHexString();
    const auto duration=audio.probeDuration(file).value_or(0.0);
    const auto manifest=folder.getChildFile("otto.ini");
    OttoMaterialIO::Document document;
    state->check("manifest_read",OttoMaterialIO::loadDocument(manifest,document,error));
    document.audio.push_back({"tts-empty",file.getFileName(),{}});
    state->check("empty_recording_variant",OttoMaterialIO::saveDocument(manifest,document,error));
    assetManager->refreshMaterialAnnotations(file);
    assetManager->onLoadMaterialSelection({file,folder,"tts-empty",{}});
    auto data=project.snapshot();
    state->check("recording_click_imports_full_audio",data.tracks.size()==1&&data.tracks[0].clips.size()==1
        &&data.tracks[0].clips[0].sourceFile==file&&std::abs(data.tracks[0].clips[0].durationSeconds-duration)<.001);
    setSize(1320,850);resized();
    const auto payload=assetManager->audioDragDescription(file,"tts-empty");
    juce::DragAndDropTarget::SourceDetails drop(payload,assetManager.get(),pianoViewport.getPosition()+juce::Point<int>(58,40));
    state->check("empty_variant_real_drag_payload",payload["audioVariantId"].toString()=="tts-empty"&&isInterestedInDragSource(drop));
    itemDropped(drop);data=project.snapshot();
    state->check("drag_imports_same_audio",data.tracks[0].clips.size()==2&&data.tracks[0].clips[1].sourceFile==file);
    SampleRegionSetting row;row.materialAudioId="tts-authored";row.materialRegionId="authored-region";
    row.name="guang";row.regionStartSeconds=row.alignmentSeconds=.02;row.regionEndSeconds=duration-.02;row.role=NativeSegmentRole::vowel;
    document.audio.push_back({row.materialAudioId,file.getFileName(),{row}});
    state->check("authored_sibling_saved",OttoMaterialIO::saveDocument(manifest,document,error));
    assetManager->refreshMaterialAnnotations(file);
    assetManager->onLoadMaterialSelection({file,folder,row.materialAudioId,{row.materialRegionId}});
    data=project.snapshot();
    state->check("authored_variant_keeps_region_binding",data.tracks[0].clips.size()==3
        &&data.tracks[0].clips.back().notes.size()==1&&data.tracks[0].clips.back().notes[0].materialAudioId==row.materialAudioId);
    std::vector<SampleRegionSetting> rows;
    state->check("missing_identity_still_rejected",!OttoMaterialMigration::readAudioAnnotations(file,folder,UtauMode::classic,rows,error,"does-not-exist"));
    state->check("ambiguous_identity_still_rejected",!OttoMaterialMigration::readAudioAnnotations(file,folder,UtauMode::classic,rows,error));
    const auto manifestHash=juce::SHA256(manifest).toHexString();
    const auto start=juce::Time::getMillisecondCounterHiRes();
    auto poll=std::make_shared<std::function<void()>>();const auto weak=std::weak_ptr<std::function<void()>>(poll);
    *poll=[this,state,output,file,hash,manifest,manifestHash,start,completed,weak] {
        if(pendingNativeAnalyses>0&&juce::Time::getMillisecondCounterHiRes()-start<120000)
        { if(auto next=weak.lock())juce::Timer::callAfterDelay(50,[next]{(*next)();});return; }
        state->check("analysis_completed",pendingNativeAnalyses==0);
        const auto data=project.snapshot();int clips=0;bool pitched=true;
        for(const auto& track:data.tracks)for(const auto& clip:track.clips) {
            ++clips;pitched&=!clip.notes.empty()&&std::any_of(clip.notes.begin(),clip.notes.end(),[](const auto& note){return !note.nativeUnpitched&&!note.contour.empty();});
        }
        state->check("native_pitch_editing_available",clips==3&&pitched);
        state->check("wav_and_annotation_unchanged",juce::SHA256(file).toHexString()==hash&&juce::SHA256(manifest).toHexString()==manifestHash);
        juce::String error;ProjectModel reopened;
        state->check("save_reopen_imported_audio",project.save(output.getChildFile("tts.hjpx"),error)
            &&reopened.load(output.getChildFile("tts.hjpx"),error)&&reopened.snapshot().tracks[0].clips.size()==3);
        const auto report=state->lines.joinIntoString("\n");std::cout<<report<<std::endl;output.getChildFile("report.txt").replaceWithText(report);completed(state->ok);
    };
    juce::Timer::callAfterDelay(50,[poll]{(*poll)();});
}
}
