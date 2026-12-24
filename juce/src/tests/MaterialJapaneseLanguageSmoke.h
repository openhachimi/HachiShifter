#pragma once
#include "../MaterialJapaneseLanguage.h"
#include "../JapaneseAnnotationBatch.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
namespace hachi
{
inline bool materialJapaneseFixture(const juce::File& root)
{
    if(root.exists()||root.createDirectory().failed())return false;
    const auto audio=root.getChildFile("take.wav"),manifest=root.getChildFile("otto.ini"),models=root.getChildFile("fixture");
    juce::AudioBuffer<float> pcm(1,16000);pcm.clear();std::fill_n(pcm.getWritePointer(0)+1600,3200,.25f);
    juce::WavAudioFormat wav;auto stream=audio.createOutputStream();if(!stream)return false;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(),16000,1,16,{},0));
    if(!writer||!writer->writeFromAudioSampleBuffer(pcm,0,16000))return false;writer.reset();
    OttoMaterialIO::Document doc;juce::String error;
    SampleRegionSetting row;row.name="-";row.regionStartSeconds=.1;row.regionEndSeconds=.3;row.alignmentSeconds=.15;row.fixedDurationSeconds=.05;
    auto manual=row;manual.name="my-alias";auto extra=row;extra.additionalAliases.add("mine");
    auto silent=row;silent.regionStartSeconds=.5;silent.regionEndSeconds=.7;silent.alignmentSeconds=.55;
    if(!OttoMaterialIO::replaceAudio(doc,manifest,audio,{row,row,manual,extra,silent},error,"take")
        ||!OttoMaterialIO::replaceAudio(doc,manifest,audio,{manual},error,"sibling")||!OttoMaterialIO::saveDocument(manifest,doc,error)){
        std::cerr<<error<<std::endl;return false;}
    const auto hash=juce::SHA256(manifest).toHexString();bool ok=true;int calls=0;
    const auto check=[&](const char* name,bool value){ok&=value;std::cout<<name<<'='<<value<<std::endl;};
    using material_japanese::prepareMaterialJapanese;
    const auto fake=[&](const backend::AnnotationAudio& slice,backend::JapaneseAsrResult& result,juce::String&){
        ++calls;check("exact_slice",slice.mono.getNumSamples()==3200&&slice.mono.getSample(0,0)>.2f);result.tokens={"k","a"};return true;};
    const auto preview=[&](juce::String id){return prepareMaterialJapanese(root,audio,id,{},models,{},fake);};
    check("ambiguous_rejected",preview({}).error.isNotEmpty());check("deleted_id_rejected",preview("gone").error.isNotEmpty());
    const auto missing=preview("take");check("missing_models_no_names",missing.warning.isNotEmpty()&&missing.named==0&&calls==0);
    if(!models.getChildFile("asr").createDirectory()||!models.getChildFile("tifa").createDirectory())return false;
    for(auto name:{"model.onnx","model.meta.json","phoneme_vocab.json"})if(!models.getChildFile("asr").getChildFile(name).replaceWithText("never executed"))return false;
    if(!models.getChildFile("tifa/japanese_dict_full.txt").replaceWithText("ka k a\n"))return false;
    const auto result=preview("take");if(result.error.isNotEmpty()){std::cerr<<result.error<<std::endl;return false;}
    const auto& rows=result.doc.audio[0].rows;
    check("same_slice_once",calls==1&&result.named==2&&rows[0].name=="ka"&&rows[1].name=="ka");
    check("manual_and_secondary_alias_untouched",rows[2].name=="my-alias"&&rows[3].name=="-"&&rows[3].additionalAliases==extra.additionalAliases);
    check("silent_slice_not_named",rows[4].name=="-");
    check("sibling_isolated",result.doc.audio[1].originalLanguage.isEmpty()&&result.doc.audio[1].rows.front().name=="my-alias");
    check("native_geometry_preserved",rows[0].materialRegionId==doc.audio[0].rows[0].materialRegionId&&rows[0].alignmentSeconds==row.alignmentSeconds&&rows[0].regionEndSeconds==row.regionEndSeconds);
    const auto cancelled=prepareMaterialJapanese(root,audio,"take",{},models,[]{return true;},fake);
    check("cancel_before_decode",cancelled.error.isNotEmpty()&&!cancelled.changed&&calls==1);
    check("preview_does_not_publish",juce::SHA256(manifest).toHexString()==hash&&juce::SHA256(audio).toHexString()==result.sourceHash);
    auto candidate=result;
    check("cancel_before_publish",!material_japanese::publish(candidate,root,audio,[]{return true;},error)&&juce::SHA256(manifest).toHexString()==hash);
    auto stale=result;
    check("confirm_once",material_japanese::publish(candidate,root,audio,{},error)&&!candidate.changed);
    check("second_confirm_rejected",!material_japanese::publish(candidate,root,audio,{},error));
    check("external_annotation_wins",!material_japanese::publish(stale,root,audio,{},error));
    OttoMaterialIO::Document cold;
    check("confirmed_variant_reopens",OttoMaterialIO::loadDocument(manifest,cold,error)&&cold.audio.size()==2
        &&cold.audio[0].originalLanguage=="ja"&&cold.audio[0].rows[0].name=="ka"&&cold.audio[1].originalLanguage.isEmpty());
    using Batch=JapaneseAnnotationBatch;
    Batch::Plan plan;plan.root=root;plan.manifest=manifest;plan.ready=true;plan.candidate=cold;
    JapaneseAutoAnnotation::Result aligned;aligned.ready=true;aligned.audio=audio;aligned.audioId="aligned";aligned.sourceFingerprint=result.sourceHash;
    auto fresh=manual;fresh.name="ka";fresh.materialAudioId=aligned.audioId;fresh.materialRegionId="ja_r1";
    aligned.rows={fresh};plan.results={aligned};
    if(!OttoMaterialIO::replaceAudios(plan.candidate,manifest,{{audio,aligned.rows,aligned.audioId,std::nullopt,juce::String("ja")}},error))return false;
    plan.candidate.audio.front().analysisCache="opaque-cache";
    check("append_accepts_current_recording_cache",Batch::verifyAppend(plan,error));
    const auto unchanged=juce::SHA256(manifest).toHexString();
    const auto reject=[&](auto change){auto bad=plan;change(bad);return !Batch::publish(bad,error)&&error.isNotEmpty()&&juce::SHA256(manifest).toHexString()==unchanged;};
    check("append_protects_author_alias",reject([](auto& bad){bad.candidate.audio[1].rows.front().name="overwritten";}));
    check("append_requires_ja",reject([](auto& bad){bad.candidate.audio.back().originalLanguage.clear();}));
    check("append_rejects_wrong_geometry",reject([](auto& bad){bad.candidate.audio.back().rows.front().regionEndSeconds+=.01;}));
    check("append_rejects_foreign_id",reject([](auto& bad){bad.results.front().rows.front().materialAudioId="sibling";}));
    check("append_rejects_missing_sibling",reject([](auto& bad){bad.candidate.audio.erase(bad.candidate.audio.begin());}));
    check("append_rejects_unaligned",reject([](auto& bad){bad.results.front().ready=false;}));
    check("append_rejects_duplicate_result",reject([](auto& bad){bad.results.push_back(bad.results.front());}));
    check("append_publishes_once",Batch::publish(plan,error)&&!Batch::publish(plan,error));
    check("append_reopens_with_author",OttoMaterialIO::loadDocument(manifest,cold,error)&&cold.audio.size()==3
        &&cold.audio.back().originalLanguage=="ja"&&cold.audio[1].rows.front().name=="my-alias"&&cold.audio[0].analysisCache=="opaque-cache");
    auto sibling=preview("sibling");const auto saved=juce::SHA256(manifest).toHexString();
    check("recording_changed_blocks_language_only_write",sibling.changed&&audio.appendText("changed")
        &&!material_japanese::publish(sibling,root,audio,{},error)&&juce::SHA256(manifest).toHexString()==saved);
    return ok;
}

inline bool materialJapaneseLanguageSmoke(const juce::File& output, const juce::File& recording, const juce::File& models)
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
    const auto raw = material_japanese::prepareMaterialJapanese(root, loose, {}, imported, models, {});
    if (raw.error.isNotEmpty() || raw.named != 1 || raw.doc.audio.size() != 3
        || raw.doc.audio.back().rows.size() != 1 || raw.doc.audio.back().originalLanguage != "ja")
    { std::cerr << "Imported material: " << raw.error << ", named=" << raw.named << std::endl; return false; }
    auto missing = material_japanese::prepareMaterialJapanese(root, audio, "variant", {}, root.getChildFile("missing"), {});
    auto cancelled = material_japanese::prepareMaterialJapanese(root, audio, "variant", {}, models, []{ return true; });
    auto ambiguous = material_japanese::prepareMaterialJapanese(root, audio, {}, {}, models, {});
    auto result = material_japanese::prepareMaterialJapanese(root, audio, "variant", {}, models, {});
    if (!missing.warning.isNotEmpty() || missing.doc.audio.front().originalLanguage != "ja" || missing.named
        || cancelled.error.isEmpty() || ambiguous.error.isEmpty() || result.error.isNotEmpty() || result.named != 2
        || !OttoMaterialIO::saveDocument(manifest, result.doc, error)
        || !OttoMaterialIO::loadDocument(manifest, doc, error)) { std::cerr << result.error << " / " << error << " named=" << result.named << std::endl; return false; }
    const auto& entry = doc.audio.front();
    const auto repeat = material_japanese::prepareMaterialJapanese(root, audio, "variant", {}, models, {});
    std::cout << "aliases: " << entry.rows[0].name << ", " << entry.rows[1].name << std::endl;
    return !repeat.changed && repeat.error.isEmpty() && doc.audio.size() == 2 && entry.originalLanguage == "ja"
        && doc.audio[1].originalLanguage.isEmpty() && doc.audio[1].rows[0].name == "my-alias"
        && entry.rows[2].name == "my-alias" && entry.rows[0].connectedNextRegionId == "second"
        && std::abs(entry.rows[0].alignmentSeconds - .35) < 1.e-8 && std::abs(entry.rows[0].regionEndSeconds - .8) < 1.e-8
        && juce::SHA256(audio).toHexString() == sourceHash;
}
}
