#pragma once
#include "../OttoMaterialIO.h"
namespace hachi
{
inline void MainComponent::diagnosticUnsavedProject(const juce::File& folder, std::function<void(bool)> finished)
{
    struct Run : juce::Timer
    {
        MainComponent& e; juce::File dir, first, second; std::function<void(bool)> done;
        std::shared_ptr<Run> lifetime; int phase=0, continued=0, blankContinued=0; bool ok=true;
        juce::Array<juce::var> checks; juce::MemoryBlock before;
        std::unique_ptr<juce::PropertiesFile> originalPreferences;
        juce::File pendingWav;
        juce::MemoryBlock wavBytes, annotationBytes;
        double exportDeadline = 0;
        int keptContinuation = 0, undoContinued = 0;
        Run(MainComponent& editor, juce::File path, std::function<void(bool)> completion)
            : e(editor),dir(path),first(path.getChildFile("first.hjpx")),second(path.getChildFile("second.hjpx")),done(std::move(completion)) {}
        void check(const char* name,bool pass)
        {
            ok &= pass; std::cout<<name<<'='<<pass<<std::endl;
            auto* row=new juce::DynamicObject();row->setProperty("name",name);row->setProperty("passed",pass);checks.add(row);
        }
        void edit(const char* name) {auto d=e.project.snapshot();d.name=name;e.project.replace(std::move(d));}
        void receiveMaterial()
        {
            auto stage=AssetManagerComponent::pendingTtsFolder(e.preferences->getFile(),e.project.ttsStagingId());
            pendingWav=stage.getChildFile("single.wav");
            check("tts_fixture_folder_ready",stage.createDirectory().wasOk());
            juce::AudioBuffer<float> pcm(1, 800);
            pcm.clear();
            pcm.setSample(0, 12, .25f);
            juce::WavAudioFormat format;
            auto output = pendingWav.createOutputStream();
            std::unique_ptr<juce::AudioFormatWriter> writer(output ? format.createWriterFor(output.release(), 16000, 1, 16, {}, 0) : nullptr);
            check("tts_fixture_recording_ready",writer && writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()));
            writer.reset();
            const auto manifest = stage.getChildFile("otto.ini");
            OttoMaterialIO::Document annotations;
            annotations.audio.push_back({"syllable-one", pendingWav.getFileName(), {}});
            juce::String error;
            wavBytes.reset(); annotationBytes.reset();
            check("tts_fixture_annotations_ready",OttoMaterialIO::saveDocument(manifest,annotations,error)
                && pendingWav.loadFileAsData(wavBytes) && manifest.loadFileAsData(annotationBytes));
            auto state=std::make_unique<juce::DynamicObject>();
            state->setProperty("folders",stage.getFullPathName()+"\tTTS");
            e.project.setMaterialBrowserState(juce::JSON::toString(juce::var(state.release())));
        }
        void returnFolder(const juce::File& selected)
        {
            // Drive the same completion invoked by the native folder chooser.
            exportDeadline = juce::Time::getMillisecondCounterHiRes() + 10000;
            e.unsavedCheckPending = true;
            e.finishTtsMaterialChoice(selected, e.project.snapshot().materialBrowserSessionId, [this] {
                ++keptContinuation;
                e.discardUnsavedDocument([this] { e.loadProjectFile(second,false,false); },false);
            });
        }
        bool waitingForExport()
        {
            if (!e.unsavedCheckPending || juce::Time::getMillisecondCounterHiRes() >= exportDeadline) return false;
            --phase;
            return true;
        }
        void choose(int value)
        {
            auto* dialog=e.unsavedProjectDialog.getComponent();
            check("prompt_is_visible_and_modal",dialog!=nullptr&&dialog->isVisible()&&dialog->isCurrentlyModal());
            if(dialog)
            {
                stopTimer();
                juce::ModalComponentManager::getInstance()->attachCallback(dialog,
                    juce::ModalCallbackFunction::create([self=lifetime](int){self->startTimer(150);}));
                dialog->exitModalState(value);
            }
        }
        void timerCallback() override
        {
            juce::String error;
            switch(phase++)
            {
                case 0:
                {
                    check("actual_startup_blank_is_clean",!e.hasUnsavedProject());
                    e.stopTimer();dir.createDirectory();
                    originalPreferences=std::move(e.preferences);
                    juce::PropertiesFile::Options options;options.applicationName="hachi-unsaved-test";
                    e.preferences=std::make_unique<juce::PropertiesFile>(dir.getChildFile("unsaved.settings"),options);
                    e.requestClose([this]{++blankContinued;});
                    check("untouched_blank_exit_has_no_prompt",blankContinued==1&&!e.unsavedCheckPending);
                    ProjectModel target;ProjectData d;d.name="second";target.resetDocument(d);
                    check("blank_open_target_saved",target.save(second,error));
                    e.openExternalFile(second);
                    check("blank_opens_other_project_without_prompt",e.currentProjectFile==second&&e.project.snapshot().name=="second"&&!e.unsavedCheckPending);
                    e.newProject();
                    check("fresh_new_project_is_clean",e.currentProjectFile==juce::File{}&&!e.hasUnsavedProject());
                    e.newProject();
                    check("blank_can_create_another_new_project_without_prompt",!e.unsavedCheckPending&&!e.hasUnsavedProject());
                    receiveMaterial();
                    e.requestClose([this]{++continued;});
                    check("edited_unsaved_document_still_requires_prompt",e.hasUnsavedProject()&&continued==0);
                    if(auto* d=e.unsavedProjectDialog.getComponent())
                    {
                        auto stream=dir.getChildFile("unsaved-dialog.png").createOutputStream();
                        if(stream)juce::PNGImageFormat().writeImageToStream(d->createComponentSnapshot(d->getLocalBounds()),*stream);
                    }
                    choose(0);break;
                }
                case 1:
                {
                    check("cancel_exit_keeps_document",continued==0&&!e.unsavedCheckPending&&e.currentProjectFile==juce::File{});
                    check("cancel_exit_keeps_asset_only_staging",pendingWav.existsAsFile()&&e.project.snapshot().tracks.empty());
                    edit("saved-first");check("first_save",e.saveProjectTo(first));
                    e.requestClose([this]{++continued;});check("saved_unchanged_does_not_prompt",continued==1&&!e.unsavedCheckPending);
                    edit("edited-first");
                    check("undo_reaches_saved_document",e.project.undo()&&!e.hasUnsavedProject()&&e.project.snapshot().name=="saved-first");
                    e.requestClose([this]{++undoContinued;});
                    check("undo_to_save_skips_exit_prompt",undoContinued==1&&!e.unsavedCheckPending);
                    check("redo_restores_unsaved_document",e.project.redo()&&e.hasUnsavedProject()&&e.project.snapshot().name=="edited-first");
                    e.requestClose([this]{++continued;});
                    check("redo_away_from_save_prompts",e.unsavedCheckPending&&continued==1);
                    auto* one=e.unsavedProjectDialog.getComponent();e.requestClose([this]{continued+=100;});
                    check("repeated_exit_has_one_prompt",one&&one==e.unsavedProjectDialog.getComponent());choose(0);break;
                }
                case 2:
                {
                    check("cancel_preserves_edits",continued==1&&e.project.snapshot().name=="edited-first"&&!e.unsavedCheckPending);
                    ProjectModel target;ProjectData d;d.name="second";target.resetDocument(d);check("target_fixture_saved",target.save(second,error));
                    e.openExternalFile(second);choose(0);break;
                }
                case 3:
                    check("cancel_open_preserves_path_and_content",e.currentProjectFile==first&&e.project.snapshot().name=="edited-first");
                    e.openExternalFile(second);choose(1);break;
                case 4:
                {
                    ProjectModel disk;check("save_overwrites_current_before_open",disk.load(first,error)&&disk.snapshot().name=="edited-first");
                    check("save_then_open_target",e.currentProjectFile==second&&e.project.snapshot().name=="second"&&!e.unsavedCheckPending);
                    second.loadFileAsData(before);edit("discarded-edit");e.requestClose([this]{++continued;});choose(2);break;
                }
                case 5:
                {
                    juce::MemoryBlock after;second.loadFileAsData(after);
                    check("dont_save_continues_without_overwrite",continued==2&&before==after&&!e.unsavedCheckPending);
                    e.newProject();choose(0);break;
                }
                case 6:
                    check("cancel_new_preserves_current",e.currentProjectFile==second&&e.project.snapshot().name=="discarded-edit");
                    e.newProject();choose(2);break;
                case 7:
                {
                    check("dont_save_new_creates_clean_blank_document",e.currentProjectFile==juce::File{}&&e.project.snapshot().tracks.empty()&&!e.hasUnsavedProject());
                    auto blocker=dir.getChildFile("not-a-folder");blocker.replaceWithText("keep");
                    e.currentProjectFile=blocker.getChildFile("failed.hjpx");edit("unsavable");
                    e.requestClose([this]{++continued;});choose(1);break;
                }
                case 8:
                    check("save_failure_aborts_exit_and_releases_guard",continued==2&&!e.unsavedCheckPending&&e.project.snapshot().name=="unsavable"&&e.hasUnsavedProject());
                    if(auto* alert=juce::Component::getCurrentlyModalComponent())alert->exitModalState(0);
                    break;
                case 9:
                {
                    e.currentProjectFile=second;e.addRecentProject(first);e.menuItemSelected(1000,0);choose(0);break;
                }
                case 10:
                    check("recent_project_cancel_keeps_current",e.currentProjectFile==second&&e.project.snapshot().name=="unsavable");
                    e.menuItemSelected(1000,0);choose(2);break;
                case 11:
                {
                    check("recent_project_discard_opens_target",e.currentProjectFile==first&&e.project.snapshot().name=="edited-first");
                    ProjectData d;d.name="inline";TrackData t;t.id="t";t.trackType=TrackType::utau;t.compose=true;
                    ClipData c;c.id="c";c.durationSeconds=c.sourceDurationSeconds=1;NoteData n;n.id="n";n.label="a";n.durationSeconds=1;c.notes={n};t.clips={c};d.tracks={t};
                    e.project.resetDocument(d);e.project.dispatchPendingMessages();e.selectedTrackId="t";e.pianoRoll.setFocusedTrack("t");e.pianoRoll.setFocusedClip("c");e.pianoRoll.diagnosticRefresh();
                    check("inline_fixture_saved",e.saveProjectTo(first));
                    check("inline_editor_opened",e.pianoRoll.diagnosticBeginAliasEdit("n"));
                    e.pianoRoll.diagnosticTypeInAliasEditor("edited-alias");e.requestClose([this]{++continued;});
                    check("inline_lyric_committed_before_dirty_check",e.project.snapshot().tracks[0].clips[0].notes[0].label=="edited-alias");choose(1);break;
                }
                case 12:
                {
                    ProjectModel disk;check("save_exit_persists_pending_lyric",continued==3&&disk.load(first,error)&&disk.snapshot().tracks[0].clips[0].notes[0].label=="edited-alias");
                    e.newProject();
                    receiveMaterial();e.openExternalFile(second);choose(2);break;
                }
                case 13:
                {
                    const auto* prompt = e.unsavedProjectDialog.getComponent();
                    check("asset_only_discard_requires_material_decision",prompt && prompt->getName()==e.strings.text("tts.keepTitle")
                        && e.unsavedCheckPending && e.currentProjectFile==juce::File{} && pendingWav.existsAsFile());
                    e.requestClose([this]{continued+=100;});
                    check("repeated_exit_preserves_material_prompt",prompt && prompt==e.unsavedProjectDialog.getComponent());
                    choose(0);break;
                }
                case 14:
                    check("cancel_material_decision_keeps_document",e.currentProjectFile==juce::File{} && e.hasUnsavedProject()
                        && !e.unsavedCheckPending && continued==3 && pendingWav.existsAsFile());
                    e.openExternalFile(second);choose(2);break;
                case 15:
                    choose(2);break;
                case 16:
                    check("dont_save_open_removes_asset_only_staging",e.currentProjectFile==second&&!pendingWav.getParentDirectory().exists());
                    e.newProject();edit("empty-materials");e.openExternalFile(second);choose(2);break;
                case 17:
                    check("no_extra_decision_without_tts",e.currentProjectFile==second && !e.unsavedCheckPending);
                    e.newProject();receiveMaterial();returnFolder({});break;
                case 18:
                    if (waitingForExport()) break;
                    check("cancel_folder_picker_keeps_document",keptContinuation==0 && !e.unsavedCheckPending
                        && e.currentProjectFile==juce::File{} && pendingWav.existsAsFile());
                    returnFolder(dir.getChildFile("not-a-folder"));break;
                case 19:
                {
                    if (waitingForExport()) break;
                    check("failed_material_export_keeps_document",keptContinuation==0 && !e.unsavedCheckPending
                        && e.currentProjectFile==juce::File{} && pendingWav.existsAsFile());
                    if(auto* alert=juce::Component::getCurrentlyModalComponent())alert->exitModalState(0);
                    const auto destination = dir.getChildFile("kept-materials");
                    check("material_export_destination_ready",destination.createDirectory().wasOk());
                    returnFolder(destination);break;
                }
                default:
                {
                    if (waitingForExport()) break;
                    check("keeping_tts_then_discard_opens_target_once",keptContinuation==1 && !e.unsavedCheckPending
                        && e.currentProjectFile==second && !pendingWav.getParentDirectory().exists());
                    const auto destination = dir.getChildFile("kept-materials").getChildFile(juce::String::fromUTF8("无中生有"));
                    juce::MemoryBlock keptWav, keptAnnotations;
                    check("kept_materials_preserve_audio_and_annotations",destination.getChildFile("single.wav").loadFileAsData(keptWav)
                        && keptWav==wavBytes && destination.getChildFile("otto.ini").loadFileAsData(keptAnnotations)
                        && keptAnnotations==annotationBytes);
                    e.preferences=std::move(originalPreferences);
                    stopTimer();auto keeper=lifetime;lifetime.reset();
                    auto* report=new juce::DynamicObject();report->setProperty("passed",ok);report->setProperty("checks",checks);
                    const auto written=dir.getChildFile("report.json").replaceWithText(juce::JSON::toString(juce::var(report),true));done(ok&&written);break;
                }
            }
        }
    };
    auto run=std::make_shared<Run>(*this,folder,std::move(finished));run->lifetime=run;run->startTimer(150);
}
}
