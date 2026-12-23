#pragma once
#include "../TtsGeneratorPlugin.h"
#include "../TtsPluginLocation.h"
#include "../TtsMaterialMove.h"
#include "../TtsMaterialExport.h"
#include "../AssetManagerComponent.h"
#include "../ProjectModel.h"
#include "../ProjectRecovery.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>

namespace hachi {
inline bool runTtsTransferSmoke(const juce::File& folder)
{
    if(folder.exists()||folder.createDirectory().failed())return false;
    bool pass=true;const auto check=[&](const char* key,bool result){pass&=result;std::cout<<key<<'='<<result<<std::endl;};
    juce::PropertySet settings;juce::String error;
    {
        juce::PropertiesFile::Options options;options.applicationName="tts-browser";options.filenameSuffix="settings";
        juce::PropertiesFile prefs(folder.getChildFile("browser.settings"),options);
        const auto shared=folder.getChildFile("shared"),local=folder.getChildFile("local"),offline=folder.getChildFile("unmounted");
        if(!shared.createDirectory()||!local.createDirectory())return false;
        prefs.setValue("assets.materialFolders",shared.getFullPathName());
        I18n strings;AssetManagerComponent manager(strings,prefs);ProjectModel model;
        manager.onBrowserStateChanged=[&](const auto& state,const auto& owner){return model.setMaterialBrowserState(state,owner);};
        ProjectData d;auto* obj=new juce::DynamicObject;obj->setProperty("folders",offline.getFullPathName()+"\tOffline");obj->setProperty("hiddenAudio","legacy");
        d.materialBrowserState=juce::JSON::toString(juce::var(obj));model.resetDocument(d);manager.setProjectVoicebanks(model.snapshot());
        const auto owner=model.snapshot().materialBrowserSessionId;const auto initial=model.savePoint();
        check("offline_root_kept",manager.materialRoots().contains(offline.getFullPathName()));
        check("register_local_folder",manager.registerProjectFolder(local,owner)&&model.savePoint()!=initial&&!model.canUndo());
        check("global_registry_isolated",prefs.getValue("assets.materialFolders")==shared.getFullPathName()&&!manager.registeredMaterialRoots().contains(local.getFullPathName()));
        const auto edited=model.savePoint();model.setTempo(155,4,4);
        check("browser_survives_musical_undo",model.undo()&&model.savePoint()==edited&&model.redo()&&model.snapshot().materialBrowserSessionId==owner);
        check("retain_upstream_metadata",juce::JSON::parse(model.snapshot().materialBrowserState)["hiddenAudio"].toString()=="legacy");
        auto file=folder.getChildFile("browser.hjpx");if(!model.save(file,error))return false;
        model.resetDocument();manager.setProjectVoicebanks(model.snapshot());
        check("new_song_only_global_root",manager.materialRoots().size()==1&&manager.materialRoots().contains(shared.getFullPathName()));
        check("stale_owner_refused",!manager.registerProjectFolder(local,owner)&&!model.setMaterialBrowserState("{}",owner));
        if(!model.load(file,error))return false;manager.setProjectVoicebanks(model.snapshot());
        check("reopen_new_session_same_roots",model.snapshot().materialBrowserSessionId!=owner&&manager.materialRoots().contains(local.getFullPathName())&&manager.materialRoots().size()==3);
        check("no_browser_rescan_on_unchanged_snapshot",!manager.setProjectVoicebanks(model.snapshot()));
        const auto active=model.trackListSnapshot();const auto clean=model.savePoint();model.setTempo(135,4,4);
        check("browser_change_after_edit",model.setMaterialBrowserState("{}",active.materialBrowserSessionId));
        check("undo_music_cannot_erase_new_browser_state",model.undo()&&model.savePoint()!=clean&&model.snapshot().materialBrowserState=="{}");
        check("restoring_browser_rejoins_clean_savepoint",model.setMaterialBrowserState(active.materialBrowserState,active.materialBrowserSessionId)&&model.savePoint()==clean);
    }
    const auto editor=folder.getChildFile("editor"),portable=TtsPluginLocation::portableManifest(editor);
    const auto standalone=folder.getChildFile("external/plugin.json");
    const auto make=[](const juce::File& file){return file.getParentDirectory().createDirectory().wasOk()
        &&file.getSiblingFile("runtime.stub").replaceWithText("fixture")&&file.getSiblingFile("script.stub").replaceWithText("fixture")
        &&file.replaceWithText(R"({"schema":1,"protocol":"hachi-tts-files-v1","executable":"runtime.stub","script":"script.stub"})");};
    if(!make(standalone))return false;
    TtsPluginLocation::remember(editor,standalone,settings);
    check("standalone_binding",TtsPluginLocation::find(editor,settings)==standalone);
    check("portable_preferred",make(portable)&&TtsPluginLocation::find(editor,settings)==portable);
    TtsPluginLocation::remember(editor,portable,settings);
    check("invalid_manifest_falls_back",portable.replaceWithText("{}")&&TtsPluginLocation::find(editor,settings)==standalone);
    juce::PropertySet legacy;legacy.setValue("tts.pluginManifest",folder.getChildFile("old/plugins/tts/index-tts.local.json").getFullPathName());
    const auto local=portable.getSiblingFile("index-tts.local.json");
    check("legacy_binding_relocated",make(local)&&TtsPluginLocation::find(editor,legacy)==local);
    TtsGeneratorPlugin plugin;int imports=0;const auto owner=juce::Uuid().toString();
    const auto receive=[&](const juce::File& src,juce::String&){++imports;const auto out=folder.getChildFile("accepted.wav");return src.copyFileTo(out)?out:juce::File{};};
    check("reject_missing_owner",!plugin.beginTransfer(folder,{},"test",receive,error));
    if(!plugin.beginTransfer(folder,owner,"test",receive,error))return false;
    const auto session=plugin.sessionDirectory();const auto state=session.getChildFile("session.json");
    check("session_published",bool(juce::JSON::parse(state)["active"]));
    const auto send=[&](const juce::String& id,const juce::String& project,const juce::String& name){
        auto* request=new juce::DynamicObject();request->setProperty("schema",1);request->setProperty("project_session",project);request->setProperty("filename",name);
        const auto packet=session.getChildFile("requests").getChildFile(id+".json");
        if(!packet.replaceWithText(juce::JSON::toString(juce::var(request))))return juce::var{};
        plugin.consumeRequests();return juce::JSON::parse(session.getChildFile("responses").getChildFile(id+".json"));
    };
    const auto id=juce::Uuid().toString();const auto source=session.getChildFile("requests").getChildFile(id).getChildFile("test.wav");
    if(source.getParentDirectory().createDirectory().failed())return false;
    {juce::WavAudioFormat fmt;auto stream=source.createOutputStream();if(!stream)return false;
        std::unique_ptr<juce::AudioFormatWriter> w(fmt.createWriterFor(stream.release(),8000,1,16,{},0));
        juce::AudioBuffer<float> pcm(1,800);pcm.clear();if(!w||!w->writeFromAudioSampleBuffer(pcm,0,800))return false;}
    check("wav_ack",bool(send(id,owner,"test.wav")["ok"])&&imports==1&&source.hasIdenticalContentTo(folder.getChildFile("accepted.wav")));
    check("replay_no_duplicate",bool(send(id,owner,"test.wav")["ok"])&&imports==1);
    const auto rejected=[&](const juce::String& sessionId,const juce::String& name){const auto result=send(juce::Uuid().toString(),sessionId,name);
        return result.isObject()&&!bool(result["ok"])&&result["error"].toString().isNotEmpty()&&imports==1;};
    check("wrong_session",rejected("old","test.wav"));check("path_rejected",rejected(owner,"../test.wav"));check("missing_audio",rejected(owner,"missing.wav"));
    plugin.projectChanged(owner);check("same_project_active",plugin.sessionDirectory()==session);
    plugin.projectChanged("other");check("changed_project_retires",plugin.sessionDirectory()==juce::File{}&&!bool(juce::JSON::parse(state)["active"]));
    {
        juce::PropertiesFile::Options opts;opts.applicationName="tts-register";opts.filenameSuffix="settings";
        juce::PropertiesFile prefs(folder.getChildFile("register.settings"),opts);I18n strings;ProjectModel model;
        AssetManagerComponent manager(strings,prefs);manager.setProjectVoicebanks(model.snapshot());
        const auto sid=model.snapshot().materialBrowserSessionId;auto target=folder.getChildFile("song").getChildFile(juce::String::fromUTF8("无中生有"));
        manager.getTtsMaterialFolder=[&](const auto& key){return key==sid?target:juce::File{};};
        manager.onBrowserStateChanged=[&](const auto& value,const auto& key){return model.setMaterialBrowserState(value,key);};
        auto menu=manager.folderActionsMenu();bool seen=false;
        for(juce::PopupMenu::MenuItemIterator it(menu);it.next();)if(it.getItem().itemID==manager.ttsAction)seen=it.getItem().isEnabled;
        check("tts_menu_distinct",seen&&manager.ttsAction!=manager.japaneseAutoAnnotationAction&&manager.ttsAction!=manager.communityDatasetImportAction);
        const auto a=manager.importGeneratedAudio(source,sid,error),b=manager.importGeneratedAudio(source,sid,error);
        check("collision_preserves_both_wavs",a!=b&&a.hasIdenticalContentTo(source)&&b.hasIdenticalContentTo(source));
        const auto visible=[&](const juce::File& f){return std::any_of(manager.treeRows.begin(),manager.treeRows.end(),[&](const auto& row){
            return row.member>=0&&manager.folders[size_t(row.folder)].children[size_t(row.member)]==f;});};
        check("hide_recording_preserves_sibling",visible(a)&&visible(b)&&manager.setProjectHidden(a,false,true)&&!visible(a)&&visible(b)&&a.existsAsFile());
        manager.searchQuery="test";manager.rebuildTreeRows();check("search_respects_hidden_recording",!visible(a)&&visible(b));manager.searchQuery.clear();
        check("hide_folder_no_disk_change",manager.setProjectHidden(target,true,true)&&manager.treeRows.empty()&&a.existsAsFile()&&b.existsAsFile());
        const auto hidden=folder.getChildFile("hidden.hjpx");ProjectModel restored;
        check("hidden_state_reopens",model.save(hidden,error)&&restored.load(hidden,error)&&manager.setProjectVoicebanks(restored.snapshot())&&manager.treeRows.empty());
        manager.setProjectVoicebanks(model.snapshot());
        check("register_new_audio_preserves_hidden_sibling",manager.registerProjectFolder(target,sid)&&!visible(a));
        if(!manager.folders.front().expanded)manager.toggleFolder(0);
        check("restore_all_without_undo",manager.restoreHiddenMaterials()&&visible(a)&&visible(b)&&!model.canUndo());
        manager.onBrowserStateChanged=[](const auto&,const auto&){return false;};
        check("failed_hide_rolled_back",!manager.setProjectHidden(a,false,true)&&visible(a));
        manager.onBrowserStateChanged=[&](const auto& value,const auto& key){return model.setMaterialBrowserState(value,key);};
        check("project_registration_not_global",manager.materialRoots().contains(target.getFullPathName())&&manager.registeredMaterialRoots().isEmpty()
            &&prefs.getValue("assets.materialFolders").isEmpty()&&!target.getChildFile("otto.ini").exists());
        const auto saved=target.getSiblingFile("song.hjpx");ProjectModel cold;
        check("registered_root_reopens",model.save(saved,error)&&cold.load(saved,error)&&cold.snapshot().materialBrowserState==model.snapshot().materialBrowserState);
        target=folder.getChildFile("saved-as");const auto redirected=manager.importGeneratedAudio(source,sid,error);
        check("new_destination_keeps_earlier_wavs",redirected.getParentDirectory()==target&&redirected.existsAsFile()&&a.existsAsFile()&&b.existsAsFile());
        manager.onBrowserStateChanged=[](const auto&,const auto&){return false;};
        check("failed_registration_rolls_back_copy",manager.importGeneratedAudio(source,sid,error)==juce::File{}&&error.isNotEmpty()
            &&target.findChildFiles(juce::File::findFiles,false,"*.wav").size()==1&&source.existsAsFile());
        check("rollback_keeps_in_place_original",manager.importGeneratedAudio(redirected,sid,error)==juce::File{}&&redirected.hasIdenticalContentTo(source));
        manager.setProjectVoicebanks(cold.snapshot());check("changed_session_rejects_audio",manager.importGeneratedAudio(source,sid,error)==juce::File{}&&error.isNotEmpty());
    }
    {
        ProjectModel model;ProjectData d;TrackData t;t.id="native";t.trackType=TrackType::hachi;
        const auto settingsFile=folder.getChildFile("staging/settings.xml");
        const auto pending=TtsMaterialMove::pendingFolder(settingsFile,owner);
        check("pending_scope_validated",pending!=juce::File{}&&pending!=TtsMaterialMove::pendingFolder(settingsFile,juce::Uuid().toString())
            &&TtsMaterialMove::pendingFolder(settingsFile,"../escape")==juce::File{});
        const auto original=pending.getChildFile("take.wav");if(!pending.createDirectory()||!source.copyFileTo(original))return false;
        auto* state=new juce::DynamicObject;state->setProperty("folders",pending.getFullPathName()+"\tGenerated");d.materialBrowserState=juce::JSON::toString(juce::var(state));
        ClipData c;c.id="recording";c.sourceFile=original;c.durationSeconds=c.sourceDurationSeconds=.1;
        auto parent=c;parent.id="parent";parent.sourceFile=juce::File{};parent.parts={c};t.clips={parent};d.tracks={t};model.resetDocument(d);
        model.setTempo(140,4,4);model.setTrackName(t.id,"edit");model.undo();
        ProjectModel::SavePoint point;std::uint64_t revision;std::shared_ptr<TtsMaterialMove> published;
        auto captured=model.persistenceSnapshot(point,revision);const auto file=folder.getChildFile("published/song.hjpx");
        const auto target=file.getSiblingFile(juce::String::fromUTF8("无中生有"));const auto existing=target.getChildFile("take.wav");
        if(!target.createDirectory()||!existing.replaceWithText("keep"))return false;
        const auto blocked=file.getSiblingFile("blocked.hjpx");blocked.createDirectory();
        check("failed_save_rolls_back_only_new_copy",!ProjectModel::saveWithPendingTts(captured,blocked,pending,published,error)&&!published&&original.existsAsFile()
            &&existing.loadFileAsString()=="keep"&&target.findChildFiles(juce::File::findFiles,false).size()==1);
        captured=model.persistenceSnapshot(point,revision);
        if(!ProjectModel::saveWithPendingTts(captured,file,pending,published,error)||!published){std::cerr<<error<<std::endl;return false;}
        const auto path=[](const ProjectModel& p){return p.snapshot().tracks[0].clips[0].parts[0].sourceFile;};
        ProjectModel disk;check("first_save_relocates_nested_clip",disk.load(file,error)&&path(disk)!=existing&&path(disk).getParentDirectory()==target&&path(disk).hasIdenticalContentTo(original));
        check("adopt_migration_preserves_savepoint",model.adoptTtsSave(*published,point,revision)&&model.savePoint()==point&&revision==model.revisionNumber()&&path(model)==path(disk));
        check("both_histories_relocated",model.redo()&&path(model)==path(disk)&&model.undo()&&model.undo()&&path(model)==path(disk)&&model.redo()&&model.savePoint()==point);
        check("browser_path_relocated",juce::JSON::parse(model.snapshot().materialBrowserState)["folders"].toString().contains(target.getFullPathName()));
        model.resetDocument(d);check("old_save_cannot_adopt_into_new_document",!model.adoptTtsSave(*published,point,revision)&&path(model)==original);
        const auto rollback=folder.getChildFile("rollback");const auto nested=pending.getChildFile("nested");
        if(!nested.createDirectory()||!original.copyFileTo(nested.getChildFile("child.wav")))return false;
        const auto foreign=rollback.getChildFile("nested/other.txt");
        {TtsMaterialMove partial(pending,rollback);if(!partial.prepare(error)||!foreign.replaceWithText("keep"))return false;}
        check("rollback_does_not_delete_unrelated_addition",foreign.loadFileAsString()=="keep"&&!foreign.getSiblingFile("child.wav").exists()&&original.existsAsFile());
        const auto selected=folder.getChildFile("export");if(!selected.createDirectory())return false;
        const auto manifest=pending.getChildFile("otto.ini");if(!manifest.replaceWithText("test metadata"))return false;
        check("reject_recursive_export",exportPendingTtsMaterials(pending,nested,error)==juce::File{}&&error.isNotEmpty());
        const auto exported=exportPendingTtsMaterials(pending,selected,error),again=exportPendingTtsMaterials(pending,selected,error);
        check("export_wav_and_annotations_without_overwrite",exported.isDirectory()&&again.isDirectory()&&exported!=again&&hasPendingTtsMaterials(pending)
            &&exported.getChildFile("take.wav").hasIdenticalContentTo(original)&&again.getChildFile("otto.ini").hasIdenticalContentTo(manifest));
        const auto recovery=folder.getChildFile("recovery.hjpx"),rescue=folder.getChildFile("rescue.hjpx");
        d.materialBrowserSessionId=owner;ProjectModel recovered,reopened;
        if(!ProjectModel::saveRecoverySnapshot(d,recovery,{},error))return false;
        ProjectRecovery scanner(folder);ProjectModel ordinary;juce::MemoryBlock bytes;
        check("ordinary_open_cannot_adopt_staging",ordinary.load(recovery,error)&&ordinary.snapshot().ttsStagingId()!=owner);
        check("memory_import_cannot_adopt_staging",recovery.loadFileAsData(bytes)&&ordinary.loadSerializedState(bytes,recovery,error)
              &&ordinary.snapshot().recoveredTtsStagingId.isEmpty());
        const auto findEntry=[&](const juce::File& path){for(const auto& entry:scanner.entries())if(entry.file==path)return entry;return ProjectRecovery::Entry{};};
        const auto entry=findEntry(recovery);
        const auto previous=ordinary.readSnapshot();
        auto stale=entry;stale.digest="wrong";
        check("stale_choice_keeps_current_document",!scanner.restore(stale,ordinary,error)&&ordinary.readSnapshot()==previous);
        ProjectRecovery outside(folder.getChildFile("other-recovery"));
        check("wrong_recovery_directory_rejected",!outside.restore(entry,ordinary,error)&&ordinary.readSnapshot()==previous);
        check("recovery_keeps_staging_but_rotates_session",scanner.restore(entry,recovered,error)
            &&recovered.snapshot().materialBrowserSessionId!=owner&&recovered.snapshot().ttsStagingId()==owner);
        recovered.setTempo(150,4,4);check("recovered_undo_keeps_staging",recovered.undo()&&recovered.snapshot().ttsStagingId()==owner);
        check("second_recovery_keeps_original_staging",ProjectModel::saveRecoverySnapshot(recovered.snapshot(),rescue,{},error)&&scanner.restore(findEntry(rescue),reopened,error)&&reopened.snapshot().ttsStagingId()==owner);
        check("normal_save_drops_recovery_identity",recovered.save(rescue,error)&&reopened.load(rescue,error)&&reopened.snapshot().recoveredTtsStagingId.isEmpty());
        scanner.discard();
        check("replacement_survives_retirement",rescue.existsAsFile()&&original.existsAsFile()&&manifest.existsAsFile());
    }
    return pass;
}
}
