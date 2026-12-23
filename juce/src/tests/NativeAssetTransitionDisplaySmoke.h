#pragma once
#include "../AssetManagerComponent.h"
#include "../NativeContextMaterialViews.h"
#include "../NativeMaterialContinuity.h"
#include "../ProjectModel.h"
#include "../Theme.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// Actual manager tree/read-only projection. No DSP, no user files, no fabricated
// source metadata: context signatures come from the real import/view authority.
inline bool runNativeAssetTransitionDisplaySmoke(const juce::File& output)
{
    using IO=CommunityDatasetIO;using Otto=OttoMaterialIO;
    const auto root=output.getChildFile("native-asset-transition-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;
    struct RestoreRoots{juce::StringArray roots=SampleSettings::materialRoots();~RestoreRoots(){SampleSettings::setMaterialRoots(roots);}} restore;
    bool ok=true;juce::String log,error;int checks=0;
    const auto check=[&](const char* label,bool pass){++checks;ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+label+"\n";};
    const auto finish=[&]{std::cout<<"native_asset_transition_display="<<ok<<"|checks="<<checks<<"|output="<<root.getFullPathName()<<std::endl;if(!ok)std::cerr<<log<<error<<std::endl;return root.getChildFile("verification.txt").replaceWithText(log+error)&&ok;};
    const auto writeWave=[](const juce::File& file)
    {
        if(file.getParentDirectory().createDirectory().failed())return false;
        auto stream=file.createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        juce::AudioBuffer<float> pcm(1,52800);pcm.clear();return writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    const auto bytes=[](const juce::File& file){juce::MemoryBlock value;file.loadFileAsData(value);return value;};
    const auto raw=root.getChildFile("raw-unregistered"),bank=root.getChildFile("bank");
    const auto rawAudio=raw.getChildFile("plain.wav"),audio=bank.getChildFile("wavs/record.wav");
    check("owned_raw_and_dataset_waves",writeWave(rawAudio)&&writeWave(audio));
    const auto csv=bank.getChildFile("transcriptions.csv"),dictionary=bank.getChildFile("dictionary.json");
    check("owned_source_annotations",csv.replaceWithText("name,ph_seq,ph_dur,ph_num,note_seq,note_dur,note_slur\nrecord,d a r e g a,.05 .30 .05 .30 .05 .25,2 2 2,C4 D4 E4,.35 .35 .30,0 0 0\n")
        &&dictionary.replaceWithText(R"({"syllables":{"da":["d","a"],"re":["r","e"],"ga":["g","a"]},"vowels":["a","e"],"consonants":["d","r","g"],"special":["SP","AP","EP","GS","cl"]})"));
    IO::Dataset dataset;IO::Dictionary dict;IO::Report report;IO::Plan plan;IO::Options options;options.confirmNucleusAsAlignmentAndConsonant=true;options.specials=IO::Specials::preserveDeclaredEvents;
    check("real_dataset_reader_and_native_plan",IO::read(bank,dataset,report)&&IO::readDictionary(dictionary,dict,report)&&IO::planImport(dataset,dict,{},options,plan,report));
    if(!plan.ready){error=report.errors.joinIntoString("\n");return finish();}
    const auto baseId=plan.audio.front().audioId;
    NativeContextMaterialViews::Report views;
    check("real_signed_VC_projection",NativeContextMaterialViews::append(plan,{},views,error)&&views.bridges==2&&IO::publish(plan,report));
    if(!ok){error+=report.errors.joinIntoString("\n");return finish();}
    const auto manifest=bank.getChildFile("otto.ini");const auto manifestBefore=bytes(manifest),waveBefore=bytes(audio),csvBefore=bytes(csv);
    juce::String vcId,arId,egId,daId;
    for(const auto& a:plan.document.audio)
    {
        if(a.id==baseId)for(const auto& row:a.rows)if(row.name=="da")daId=row.materialRegionId;
        if(a.sourceAnnotation.getProperty("viewKind",{}).toString()=="bridge")
        {vcId=a.id;for(const auto& row:a.rows){if(row.name=="a_r")arId=row.materialRegionId;if(row.name=="e_g")egId=row.materialRegionId;}}
    }
    check("true_native_aliases_and_ids",!baseId.isEmpty()&&!vcId.isEmpty()&&!arId.isEmpty()&&!egId.isEmpty()&&!daId.isEmpty());
    juce::PropertiesFile::Options prefOptions;prefOptions.applicationName="native-asset-transition";prefOptions.storageFormat=juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile preferences(root.getChildFile("settings.xml"),prefOptions);I18n strings;HachiLookAndFeel look;AssetManagerComponent manager(strings,preferences);manager.setLookAndFeel(&look);manager.setSize(520,720);
    const auto beforePrefs=preferences.getValue("assets.materialFolders");
    ProjectData project;TrackData track;track.id="native";track.trackType=TrackType::hachi;track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;track.nativeNsfAudio=true;track.voicebankDirectory=raw;project.tracks={track};
    check("native_project_root_transiently_visible",manager.setProjectVoicebanks(project)&&manager.materialRoots().contains(raw.getFullPathName())&&manager.registeredMaterialRoots().isEmpty());
    check("transient_root_never_persists_or_creates_annotation",preferences.getValue("assets.materialFolders")==beforePrefs&&!raw.getChildFile("otto.ini").exists());
    const auto rawPayload=manager.audioDragDescription(rawAudio);
    check("unregistered_raw_source_still_ordinary_import_payload",rawPayload.isObject()&&!bool(rawPayload.getProperty("nativeMaterial",true))&&rawPayload["file"].toString()==rawAudio.getFullPathName());
    check("clearing_project_removes_only_transient_root",manager.setProjectVoicebanks(ProjectData{})&&manager.materialRoots().isEmpty());
    check("explicit_registration_still_optional_and_retained",manager.registerMaterialRoot(bank,error)&&manager.registeredMaterialRoots()==juce::StringArray{bank.getFullPathName()});
    project.tracks.front().voicebankDirectory=bank;manager.setProjectVoicebanks(project);manager.setProjectVoicebanks(ProjectData{});
    check("clearing_project_keeps_explicit_registration",manager.materialRoots()==juce::StringArray{bank.getFullPathName()}&&manager.registeredMaterialRoots()==juce::StringArray{bank.getFullPathName()});
    manager.diagnosticToggleAudio(audio,baseId);
    const auto snapshot=manager.diagnosticTreeSnapshot();juce::StringArray names;int projected=0;bool exactIds=true,colours=true;std::vector<int> transitionPixels;
    if(const auto* rows=snapshot.getArray())for(const auto& row:*rows)
        if(int(row["depth"])==2&&row["file"].toString()==audio.getFullPathName()&&row["displayParentAudioId"].toString()==baseId)
        {
            names.add(row["label"].toString().upToFirstOccurrenceOf("  [",false,false));
            if(bool(row["projectedContext"]))
            {++projected;exactIds&=row["audioVariantId"].toString()==vcId&&(row["regionId"].toString()==arId||row["regionId"].toString()==egId);colours&=bool(row["transition"])&&row["colourRole"].toString()=="transition";transitionPixels.push_back(int(row["top"])+int(row["height"])/2);}
        }
    check("base_display_interleaves_da_ar_re_eg_ga",names==juce::StringArray{"da","a_r","re","e_g","ga"});
    check("display_projection_retains_true_variant_and_region",projected==2&&exactIds);
    check("transition_semantic_colour_is_explicit",colours&&transitionPixels.size()==2);
    const auto image=manager.createComponentSnapshot(manager.getLocalBounds(),true,1.f);bool green=true;
    for(const auto y:transitionPixels)green&=y>=0&&y<image.getHeight()&&image.getPixelAt(58,y)==nativeNotePhaseColour(false,true,false);
    check("actual_transition_tree_pixels_use_existing_green_role",green&&transitionPixels.size()==2);
    if(auto stream=root.getChildFile("tree-da-ar-re-eg-ga.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(image,*stream);
    check("other_registered_variants_remain_accessible",manager.diagnosticRegistrationIds(audio).size()==4&&manager.diagnosticSelectRegistration(audio,vcId));
    check("same_variant_selection_then_other_variant_resets_not_combines",manager.diagnosticSelectPronunciation(audio,daId,false,false,baseId)&&manager.diagnosticSelectPronunciation(audio,arId,true,false,vcId)&&manager.diagnosticSelectedVariantId()==vcId&&manager.diagnosticSelectedRegionIds()==juce::StringArray{arId});
    AssetManagerComponent::MaterialSelection received;int loaded=0;manager.onLoadMaterialSelection=[&](const auto& selection){received=selection;++loaded;};
    check("actual_load_uses_named_VC_variant_not_synthetic_chain",manager.keyPressed(juce::KeyPress(juce::KeyPress::returnKey))&&loaded==1&&received.audioVariantId==vcId&&received.regionIds==juce::StringArray{arId});
    const auto payload=manager.pronunciationDragDescription(audio,{arId},vcId);
    check("actual_drag_keeps_true_named_transition_ID",payload["audioVariantId"].toString()==vcId&&payload["regionIds"].getArray()&&payload["regionIds"].getArray()->size()==1&&(*payload["regionIds"].getArray())[0].toString()==arId);
    check("browsing_never_writes_source_rows_or_manifest",bytes(manifest)==manifestBefore&&bytes(audio)==waveBefore&&bytes(csv)==csvBefore);
    // Another physical recording/root (even the same filename and PCM bytes)
    // must follow its own metadata and phones, not the example's strings/IDs.
    const auto otherBank=root.getChildFile("other-bank"),otherAudio=otherBank.getChildFile("wavs/record.wav");
    check("other_physical_material_fixture",writeWave(otherAudio)
        &&otherBank.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\nrecord,m i s u t o,.04 .22 .07 .24 .06 .28\n")
        &&otherBank.getChildFile("dictionary.json").replaceWithText(R"({"syllables":{"mi":["m","i"],"su":["s","u"],"to":["t","o"]},"vowels":["i","u","o"],"consonants":["m","s","t"],"special":["SP","AP","EP","GS","cl"]})"));
    IO::Dataset otherData;IO::Dictionary otherDict;IO::Report otherReport;IO::Plan otherPlan;NativeContextMaterialViews::Report otherViews;
    const bool otherReady=IO::read(otherBank,otherData,otherReport)&&IO::readDictionary(otherBank.getChildFile("dictionary.json"),otherDict,otherReport)
        &&IO::planImport(otherData,otherDict,{},options,otherPlan,otherReport)&&NativeContextMaterialViews::append(otherPlan,{},otherViews,error)&&IO::publish(otherPlan,otherReport);
    check("other_signed_source_views_not_alias_guesses",otherReady&&otherViews.bridges==2);
    if(otherReady)
    {
        const auto otherBase=otherPlan.audio.front().audioId;juce::String otherVC;
        for(const auto& a:otherPlan.document.audio)if(a.sourceAnnotation.getProperty("viewKind",{}).toString()=="bridge")otherVC=a.id;
        check("other_material_explicit_registration",manager.registerMaterialRoot(otherBank,error));manager.diagnosticToggleAudio(otherAudio,otherBase);
        juce::StringArray otherNames;bool otherIDs=true;int otherProjected=0;
        const auto otherTree=manager.diagnosticTreeSnapshot();
        if(const auto* rows=otherTree.getArray())for(const auto& row:*rows)
            if(int(row["depth"])==2&&row["file"].toString()==otherAudio.getFullPathName()&&row["displayParentAudioId"].toString()==otherBase)
            {
                otherNames.add(row["label"].toString().upToFirstOccurrenceOf("  [",false,false));
                if(bool(row["projectedContext"])) {++otherProjected;otherIDs&=row["audioVariantId"].toString()==otherVC&&bool(row["transition"]);}
            }
        check("different_phonetic_names_use_same_general_projection",otherNames==juce::StringArray{"mi","i_s","su","u_t","to"}&&otherProjected==2&&otherIDs);
        check("same_filename_different_material_does_not_merge_identity",audio!=otherAudio&&manager.diagnosticRegistrationIds(audio).size()==4&&manager.diagnosticRegistrationIds(otherAudio).size()==4);
    }
    // Edited context remains independently browsable but loses signed ownership;
    // a display projection must not silently keep using its former base proof.
    auto edited=plan.document;for(auto& a:edited.audio)if(a.id==vcId)a.rows.front().name="edited-user-VC";
    check("owned_fixture_edit_publish",Otto::saveDocument(manifest,edited,error));manager.refreshMaterialFolder(bank);
    const auto after=manager.diagnosticTreeSnapshot();int stillProjected=0,baseNormals=0;
    if(const auto* rows=after.getArray())for(const auto& row:*rows)if(int(row["depth"])==2&&row["file"].toString()==audio.getFullPathName()&&row["displayParentAudioId"].toString()==baseId)
    {if(bool(row["projectedContext"]))++stillProjected;else ++baseNormals;}
    check("edited_or_unsigned_context_not_merged_by_alias_guess",stillProjected==0&&baseNormals==3&&manager.diagnosticRegistrationIds(audio).contains(vcId));
    manager.setLookAndFeel(nullptr);return finish();
}
}
