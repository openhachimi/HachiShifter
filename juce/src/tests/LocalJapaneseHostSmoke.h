#pragma once
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
namespace hachi
{
bool materialJapaneseLanguageSmoke(const juce::File& output, const juce::File& recording, const juce::File& models)
{
    const auto root = output.getChildFile(juce::Uuid().toString());
    root.createDirectory();
    const auto audio = root.getChildFile("notes.wav"), manifest = root.getChildFile("otto.ini");
    if (!recording.copyFileTo(audio)) return false;
    const auto sourceHash = juce::SHA256(audio).toHexString();
    juce::String error;
    OttoMaterialIO::Document doc;
    SampleRegionSetting row;
    row.name = "-"; row.regionStartSeconds = .13; row.regionEndSeconds = .8;
    row.alignmentSeconds = .35; row.fixedDurationSeconds = .22; row.connectedNextRegionId = "second";
    row.materialRegionId = "first";
    auto second = row;
    second.regionStartSeconds = .8; second.regionEndSeconds = 1.43; second.alignmentSeconds = 1.01;
    second.materialRegionId = "second"; second.connectedNextRegionId.clear();
    auto manual = second; manual.name = "my-alias"; manual.materialRegionId = "manual";
    if (!OttoMaterialIO::replaceAudio(doc, manifest, audio, {row, second, manual}, error, "variant")
        || !OttoMaterialIO::replaceAudio(doc, manifest, audio, {manual}, error, "sibling")
        || !OttoMaterialIO::saveDocument(manifest, doc, error)) { std::cerr << error << std::endl; return false; }
    const auto loose = root.getChildFile("imported.wav");
    if (!recording.copyFileTo(loose)) return false;
    NoteData note; note.id = "source-note"; note.durationSeconds = .67;
    note.nativeSourceStartSeconds = .13; note.nativeSourceEndSeconds = .8;
    ClipData clip; clip.id = "source-clip"; clip.sourceFile = loose; clip.notes = {note};
    clip.durationSeconds = clip.sourceDurationSeconds = 2; clip.sourceTimeMap = {{0,0},{2,2}};
    TrackData track; track.id = "native"; track.pitchAlgorithm = PitchAlgorithm::world; track.clips = {clip};
    ProjectData imported; imported.tracks = {track};
    const auto raw = prepareMaterialJapanese(root, loose, {}, imported, models, {});
    if (raw.error.isNotEmpty() || raw.named != 1 || raw.doc.audio.size() != 3
        || raw.doc.audio.back().rows.size() != 1 || raw.doc.audio.back().originalLanguage != "ja")
    { std::cerr << "Imported material: " << raw.error << ", named=" << raw.named << std::endl; return false; }
    auto missing = prepareMaterialJapanese(root, audio, "variant", {}, root.getChildFile("missing"), {});
    auto cancelled = prepareMaterialJapanese(root, audio, "variant", {}, models, []{ return true; });
    auto ambiguous = prepareMaterialJapanese(root, audio, {}, {}, models, {});
    auto result = prepareMaterialJapanese(root, audio, "variant", {}, models, {});
    if (!missing.warning.isNotEmpty() || missing.doc.audio.front().originalLanguage != "ja" || missing.named
        || cancelled.error.isEmpty() || ambiguous.error.isEmpty() || result.error.isNotEmpty() || result.named != 2
        || !OttoMaterialIO::saveDocument(manifest, result.doc, error)
        || !OttoMaterialIO::loadDocument(manifest, doc, error)) { std::cerr << result.error << " / " << error << " named=" << result.named << std::endl; return false; }
    const auto& entry = doc.audio.front();
    const auto repeat = prepareMaterialJapanese(root, audio, "variant", {}, models, {});
    std::cout << "aliases: " << entry.rows[0].name << ", " << entry.rows[1].name << std::endl;
    return !repeat.changed && repeat.error.isEmpty() && doc.audio.size() == 2 && entry.originalLanguage == "ja"
        && doc.audio[1].originalLanguage.isEmpty() && doc.audio[1].rows[0].name == "my-alias"
        && entry.rows[2].name == "my-alias" && entry.rows[0].connectedNextRegionId == "second"
        && std::abs(entry.rows[0].alignmentSeconds - .35) < 1.e-8 && std::abs(entry.rows[0].regionEndSeconds - .8) < 1.e-8
        && juce::SHA256(audio).toHexString() == sourceHash;
}
void MainComponent::diagnosticJapaneseAnnotation(const juce::File& output,
    const juce::File& recording, const juce::File& models, std::function<void(bool)> finished)
{
    struct Run : juce::Timer, std::enable_shared_from_this<Run>
    {
        MainComponent& main;
        juce::File root, bank, wav;
        juce::String log, hash, variant;
        bool ok=true; int stage=0, ticks=0;
        std::function<void(bool)> done;
        std::shared_ptr<Run> keep;
        Run(MainComponent& m):main(m){}
        JapaneseAutoAnnotationDialog* dialog()
        {
            const auto* window=main.japaneseAnnotationWindows.findVisible<JapaneseAutoAnnotationDialog>();
            return window?dynamic_cast<JapaneseAutoAnnotationDialog*>(window->getContentComponent()):nullptr;
        }
        void check(const char* name,bool pass)
        {ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;}
        void finish()
        {
            stopTimer();auto self=shared_from_this();
            main.cancelJapaneseAutoAnnotation();
            check("owned_worker_drained",main.japaneseAnnotationWorkers.getNumJobs()==0);
            check("source_PCM_unchanged",juce::SHA256(wav).toHexString()==hash);
            root.getChildFile("main-japanese.txt").replaceWithText(log);
            auto callback=std::move(done);keep.reset();callback(ok);
        }
        void timerCallback() override
        {
            if(++ticks>12000 || !dialog()) { check("dialog_completion",false);finish();return; }
            if(dialog()->busy()) return;
            juce::String error;
            if(stage==0)
            {
                const auto* plan=dialog()->previewPlan();
                check("real_Main_preview_ready",plan&&plan->ready&&plan->results.size()==1);
                if(!plan){log+=dialog()->reportText();finish();return;}
                variant=plan->results.front().audioId;
                check("Main_preflight_and_worker_accept_publication",dialog()->publishConfirmed(error));
                log+=error+"\n";stage=1;
            }
            else
            {
                OttoMaterialIO::Document doc;
                check("Main_publication_uses_shared_OTTO_writer",OttoMaterialIO::loadDocument(bank.getChildFile("otto.ini"),doc,error)&&doc.audio.size()==2);
                check("old_author_variant_retained",!doc.audio.empty()&&doc.audio.front().id=="author"&&doc.audio.front().rows.front().name=="original");
                check("root_registered_in_current_project",main.assetManager&&main.assetManager->materialRoots().contains(bank.getFullPathName()));
                check("source_annotation_did_not_create_or_rewrite_notes",main.project.snapshot().tracks.empty());
                OtoWaveformEditorComponent* editor=nullptr;
                for(const auto& candidate:main.otoPreviews)if(candidate)
                {const auto rows=candidate->diagnosticMaterialRows();if(!rows.empty()&&rows.front().materialAudioId==variant)editor=candidate.getComponent();}
                check("shared_editor_opened_exact_new_variant",editor!=nullptr);
                if(editor)
                {
                    auto rows=editor->diagnosticMaterialRows();
                    check("new_variant_selectable_for_manual_edit",editor->selectMaterialPronunciation(rows.front().materialRegionId));
                    std::function<juce::TextEditor*(juce::Component&)> findAlias = [&](juce::Component& component)->juce::TextEditor*
                    {
                        if(auto* field=dynamic_cast<juce::TextEditor*>(&component);field&&field->isVisible()&&field->getText()==rows.front().name)return field;
                        for(auto* child:component.getChildren())if(auto* found=findAlias(*child))return found;
                        return nullptr;
                    };
                    auto* alias=findAlias(*editor);
                    check("actual_alias_field_found",alias!=nullptr);
                    if(alias){alias->setText("reviewed_ja",false);if(alias->onTextChange)alias->onTextChange();}
                    editor->diagnosticSave();
                    std::vector<SampleRegionSetting> saved;
                    check("manual_edit_saves_to_same_new_variant",OttoMaterialIO::loadAudio(bank.getChildFile("otto.ini"),wav,saved,error,nullptr,variant)&&!saved.empty()&&saved.front().name=="reviewed_ja");
                }
                finish();
            }
        }
    };
    auto run=std::make_shared<Run>(*this);run->done=std::move(finished);
    run->root=output.getChildFile("main-japanese-"+juce::Uuid().toString());run->bank=run->root.getChildFile("material");
    run->bank.createDirectory();run->wav=run->bank.getChildFile("recording.wav");
    if(!recording.copyFileTo(run->wav)){run->done(false);return;}
    run->hash=juce::SHA256(run->wav).toHexString();
    OttoMaterialIO::Document old;SampleRegionSetting row;row.name="original";row.materialAudioId="author";row.materialRegionId="author_r1";row.regionEndSeconds=.1;
    juce::String error;const auto manifest=run->bank.getChildFile("otto.ini");
    if(!OttoMaterialIO::replaceAudio(old,manifest,run->wav,{row},error,"author")||!OttoMaterialIO::saveDocument(manifest,old,error)){run->done(false);return;}
    // Exercise the visible shared-editor button, not a direct Main call.
    openMaterialEditor(run->wav,manifest,false,{},"author");
    OtoWaveformEditorComponent* origin=nullptr;
    for(const auto& candidate:otoPreviews)if(candidate)origin=candidate.getComponent();
    run->check("actual_material_editor_opened",origin!=nullptr);
    if(!origin){run->finish();return;}
    origin->setSingleSyllableMaterial(false);
    run->check("select_author_pronunciation_in_overview",origin->selectMaterialPronunciation("author_r1",false));
    std::function<juce::Component*(juce::Component&,const juce::String&)> findById = [&](juce::Component& c,const juce::String& id)->juce::Component*
    {if(c.getComponentID()==id)return &c;for(auto* child:c.getChildren())if(auto* found=findById(*child,id))return found;return nullptr;};
    auto* button=dynamic_cast<juce::Button*>(findById(*origin,"material.overview.japaneseAnnotation"));
    run->check("visible_overview_annotation_button",button&&button->isShowing()&&button->getWidth()>0);
    std::function<juce::TextEditor*(juce::Component&)> findAlias = [&](juce::Component& c)->juce::TextEditor*
    {if(auto* field=dynamic_cast<juce::TextEditor*>(&c);field&&field->isVisible()&&field->getText()=="original")return field;
     for(auto* child:c.getChildren())if(auto* found=findAlias(*child))return found;return nullptr;};
    auto* alias=findAlias(*origin);
    run->check("overview_alias_field",alias!=nullptr);
    if(alias)
    {
        alias->setText("pending draft",false);if(alias->onTextChange)alias->onTextChange();
        run->check("uncommitted_draft_not_discarded",!origin->requestJapaneseAutoAnnotation()&&!run->dialog()&&alias->getText()=="pending draft");
        alias->setText("original",false);if(alias->onTextChange)alias->onTextChange();origin->diagnosticSave();
    }
    if(auto stream=run->root.getChildFile("editor-entry.png").createOutputStream())
    {juce::PNGImageFormat png;png.writeImageToStream(origin->createComponentSnapshot(origin->getLocalBounds()),*stream);}
    if(button&&button->onClick)button->onClick();
    if(!run->dialog()){run->done(false);return;}
    JapaneseAutoAnnotationDialog::Input input;input.selectedFolderRoot=run->bank;input.currentAudio=run->wav;input.modelRoot=models;input.execution.intraOpThreads=4;
    if(!run->dialog()->setInput(input,error)){run->done(false);return;}
    run->keep=run;run->dialog()->infer(JapaneseAutoAnnotation::InferenceMode::recognizeAndAlign);run->startTimer(50);
}
}
