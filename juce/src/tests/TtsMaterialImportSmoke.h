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
    const auto projectFile=output.getChildFile("tts.hjpx");
    juce::String error;
    const auto session=project.snapshot().materialBrowserSessionId;
    const auto file=assetManager->importGeneratedAudio(source,session,error);
    const auto folder=AssetManagerComponent::pendingTtsFolder(preferences->getFile(),project.ttsStagingId());
    state->check("unsaved_audio_registered_in_session_folder",file.existsAsFile()&&error.isEmpty()
        &&file.getParentDirectory()==folder&&assetManager->materialRoots().contains(folder.getFullPathName()));
    if (!file.existsAsFile()) { completed(false); return; }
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
    *poll=[this,state,output,projectFile,file,hash,manifest,manifestHash,start,completed,weak] {
        if(pendingNativeAnalyses>0&&juce::Time::getMillisecondCounterHiRes()-start<120000)
        { if(auto next=weak.lock())juce::Timer::callAfterDelay(50,[next]{(*next)();});return; }
        state->check("analysis_completed",pendingNativeAnalyses==0);
        const auto data=project.snapshot();int clips=0;bool pitched=true;
        for(const auto& track:data.tracks)for(const auto& clip:track.clips) {
            ++clips;pitched&=!clip.notes.empty()&&std::any_of(clip.notes.begin(),clip.notes.end(),[](const auto& note){return !note.nativeUnpitched&&!note.contour.empty();});
        }
        state->check("native_pitch_editing_available",clips==3&&pitched);
        state->check("wav_and_annotation_unchanged",juce::SHA256(file).toHexString()==hash&&juce::SHA256(manifest).toHexString()==manifestHash);
        juce::String error;
        const auto name=juce::String::fromUTF8("无中生有");
        // HJPX cannot replace a nonempty directory. Exercise rollback after staging.
        const auto invalid=output.getChildFile("failed-save").getChildFile("not-a-file.hjpx");
        state->check("first_save_failure_keeps_pending_audio",invalid.createDirectory()
            &&invalid.getChildFile("keep.txt").replaceWithText("keep")
            &&!project.saveWithPendingTts(invalid,file.getParentDirectory(),error)
            &&file.existsAsFile()&&project.snapshot().tracks.front().clips.front().sourceFile==file
            &&invalid.getSiblingFile(name).findChildFiles(juce::File::findFiles,true,"*.wav").isEmpty());
        const auto target=projectFile.getSiblingFile(name);
        const auto collision=target.getChildFile(file.getFileName());
        // This is a different recording already present beside the project.
        state->check("seed_collision",target.createDirectory()&&file.copyFileTo(collision)
            &&collision.appendData("JUNK\0\0\0\0",8));
        const auto existingHash=juce::SHA256(collision).toHexString();
        OttoMaterialIO::Document existing;
        existing.audio.push_back({"existing-recording",collision.getFileName(),{}});
        const auto finalManifest=target.getChildFile("otto.ini");
        state->check("seed_existing_annotations",OttoMaterialIO::saveDocument(finalManifest,existing,error));
        state->check("first_save",saveProjectTo(projectFile));
        project.dispatchPendingMessages();
        const auto saved=project.snapshot();
        const auto landed=saved.tracks.front().clips.front().sourceFile;
        state->check("migrate_WAV_preserving_collision",landed.getParentDirectory()==target
            &&landed!=collision&&landed.existsAsFile()&&!file.existsAsFile()
            &&juce::SHA256(landed).toHexString()==hash&&juce::SHA256(collision).toHexString()==existingHash);
        const auto allReferTo=[&](const ProjectData& snapshot) {
            return snapshot.tracks.size()==1&&snapshot.tracks.front().clips.size()==3
                &&std::all_of(snapshot.tracks.front().clips.begin(),snapshot.tracks.front().clips.end(),
                               [&](const auto& clip){ return clip.sourceFile==landed; });
        };
        ProjectModel reopened;
        state->check("first_save_reopens_materials_and_clips",allReferTo(saved)&&reopened.load(projectFile,error)
            &&allReferTo(reopened.snapshot())&&assetManager->materialRoots().contains(target.getFullPathName())
            &&!assetManager->materialRoots().contains(file.getParentDirectory().getFullPathName()));
        const bool undone=project.undo();
        const auto previous=project.snapshot();
        bool historyUsesLandedFiles=true;
        for (const auto& t:previous.tracks)
            for (const auto& clip:t.clips)
                historyUsesLandedFiles &= clip.sourceFile==landed;
        state->check("undo_redo_keep_migrated_references",undone&&historyUsesLandedFiles
            &&project.redo()&&allReferTo(project.snapshot()));
        OttoMaterialIO::Document merged;
        const auto hasVariant=[&](const juce::String& id,const juce::File& wav) {
            return std::any_of(merged.audio.begin(),merged.audio.end(),[&](const auto& entry) {
                return entry.id==id&&entry.relativePath==wav.getFileName(); });
        };
        state->check("annotations_kept_on_correct_recordings",OttoMaterialIO::loadDocument(finalManifest,merged,error)
            &&hasVariant("existing-recording",collision)&&hasVariant("tts-empty",landed)&&hasVariant("tts-authored",landed));
        const auto copy=output.getChildFile("saved-as").getChildFile("copy.hjpx");
        state->check("save_as_reuses_original_recordings",copy.getParentDirectory().createDirectory()
            &&saveProjectTo(copy)&&!copy.getSiblingFile(name).exists()&&reopened.load(copy,error)
            &&allReferTo(reopened.snapshot())&&landed.existsAsFile());
        const auto report=state->lines.joinIntoString("\n");std::cout<<report<<std::endl;output.getChildFile("report.txt").replaceWithText(report);completed(state->ok);
    };
    juce::Timer::callAfterDelay(50,[poll]{(*poll)();});
}
}
