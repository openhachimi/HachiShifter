#pragma once
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
namespace hachi
{
void MainComponent::diagnosticCommunityImport(const juce::File& output, std::function<void(bool)> finished)
{
    struct Run : juce::Timer, std::enable_shared_from_this<Run>
    {
        MainComponent& main;
        juce::File root, bank, wav, csv;
        CommunityDatasetImportDialog::Input input;
        juce::String log, hash, csvHash;
        bool ok=true; int stage=0, ticks=0;
        std::shared_ptr<Run> keep;
        std::function<void(bool)> done;
        explicit Run(MainComponent& m):main(m){}
        CommunityDatasetImportDialog* dialog()
        {
            auto* window=main.communityDatasetImportWindows.findVisible<CommunityDatasetImportDialog>();
            return window?dynamic_cast<CommunityDatasetImportDialog*>(window->getContentComponent()):nullptr;
        }
        void check(const char* name,bool pass)
        {ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;}
        void finish()
        {
            auto self=shared_from_this();stopTimer();main.cancelCommunityDatasetImport();
            check("shutdown_drains_owned_worker",!main.communityDatasetImportState);
            check("source_PCM_and_CSV_unchanged",juce::SHA256(wav).toHexString()==hash&&juce::SHA256(csv).toHexString()==csvHash);
            root.getChildFile("main-community.txt").replaceWithText(log);
            auto cb=std::move(done);keep.reset();cb(ok);
        }
        void timerCallback() override
        {
            if(++ticks>1200||!dialog()){check("dialog_completes",false);finish();return;}
            if(dialog()->busy())return;
            juce::String error;
            if(stage==0)
            {
                check("confirmation_required_before_preview_ready",!dialog()->previewReady());
                input.options.confirmNucleusAsAlignmentAndConsonant=true;
                check("set_confirmed_input",dialog()->setInput(input,error));
                dialog()->preview();stage=1;
            }
            else if(stage==1)
            {
                check("real_preview_ready",dialog()->previewReady());
                if(!dialog()->previewReady()){log+=dialog()->reportText();finish();return;}
                check("preview_never_writes_OTTO",!bank.getChildFile("otto.ini").exists());
                main.project.resetDocument();
                check("stale_project_publication_rejected",!dialog()->publishConfirmed(error)&&error.contains("Project changed"));
                check("rejection_releases_gate",!main.communityDatasetImportBlocksProjectEdits()&&main.isEnabled());
                main.cancelCommunityDatasetImport();
                check("folder_context_reopens_actual_wizard",main.assetManager->diagnosticRequestCommunityDatasetImport(bank)&&dialog());
                check("new_project_input",dialog()->setInput(input,error));dialog()->preview();stage=2;
            }
            else if(stage==2)
            {
                check("new_project_preview_ready",dialog()->previewReady());
                if(!dialog()->previewReady()){log+=dialog()->reportText();finish();return;}
                if(auto stream=root.getChildFile("csv-preview.png").createOutputStream())
                {juce::PNGImageFormat png;png.writeImageToStream(dialog()->createComponentSnapshot(dialog()->getLocalBounds()),*stream);}
                check("real_Main_publication_accepted",dialog()->publishConfirmed(error));log+=error+"\n";
                check("publication_gates_main",main.communityDatasetImportBlocksProjectEdits()&&!main.isEnabled());
                bool closed=false;main.requestClose([&]{closed=true;});
                check("close_deferred_during_publication",!closed);
                stage=3;
            }
            else
            {
                OttoMaterialIO::Document doc;
                check("actual_OTTO_written",OttoMaterialIO::loadDocument(bank.getChildFile("otto.ini"),doc,error)&&doc.audio.size()==1
                    &&doc.audio.front().rows.size()==1&&doc.audio.front().rows.front().name=="ka");
                check("real_manager_registered_root",main.assetManager->materialRoots().contains(bank.getFullPathName()));
                check("project_notes_unchanged",main.project.snapshot().tracks.empty());
                check("completion_releases_main",main.isEnabled()&&!main.communityDatasetImportBlocksProjectEdits());
                const auto manifestHash=juce::SHA256(bank.getChildFile("otto.ini")).toHexString();
                main.cancelCommunityDatasetImport();
                check("top_menu_dispatch_opens_chooser",main.assetManager->diagnosticRequestCommunityDatasetImport()&&dialog());
                main.cancelCommunityDatasetImport();
                check("cancel_no_extra_write",juce::SHA256(bank.getChildFile("otto.ini")).toHexString()==manifestHash);
                finish();
            }
        }
    };
    auto run=std::make_shared<Run>(*this);run->done=std::move(finished);
    run->root=output.getChildFile("main-community-"+juce::Uuid().toString());run->bank=run->root.getChildFile("dataset");
    run->bank.getChildFile("wavs").createDirectory();run->wav=run->bank.getChildFile("wavs/one.wav");
    {juce::AudioBuffer<float> pcm(1,48000);for(int i=0;i<48000;++i)pcm.setSample(0,i,.1f*std::sin(i*.03f));
     auto stream=run->wav.createOutputStream();juce::WavAudioFormat format;
     std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
     if(!writer||!writer->writeFromAudioSampleBuffer(pcm,0,48000)){run->done(false);return;}}
    run->csv=run->bank.getChildFile("transcriptions.csv");run->csv.replaceWithText("name,ph_seq,ph_dur\none,k a,0.1 0.4\n");
    run->input.root=run->bank;run->input.dictionary=run->bank.getChildFile("dictionary.txt");run->input.dictionary.replaceWithText("ka\tk a\n");
    run->input.options.specials=CommunityDatasetIO::Specials::skipWithReport;
    run->hash=juce::SHA256(run->wav).toHexString();run->csvHash=juce::SHA256(run->csv).toHexString();
    const auto menu=getMenuForIndex(0,{});
    int matches=0;
    for(juce::PopupMenu::MenuItemIterator it(menu);it.next();)
        if(it.getItem().itemID==866 && it.getItem().isEnabled && it.getItem().text.contains("CSV"))++matches;
    run->check("visible_file_menu_CSV_entry",matches==1);
    menuItemSelected(866,0);
    run->check("file_menu_opens_real_import_wizard",run->dialog()!=nullptr);
    if(!assetManager)setAssetManagerVisible(true);
    run->check("actual_asset_callback_bound",assetManager&&assetManager->diagnosticRequestCommunityDatasetImport(run->bank)&&run->dialog());
    if(!run->dialog()){run->finish();return;}
    juce::String error;run->check("initial_input",run->dialog()->setInput(run->input,error));
    run->keep=run;run->dialog()->preview();run->startTimer(30);
}
}
