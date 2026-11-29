#pragma once
#include "../NativeAutoMaterialProjectBuilder.h"
#include "../MaterialSourceAnalysisCache.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>

namespace hachi
{
// Producer/registration plumbing only. Dummy model BYTES are hashed, NEVER
// executed. Payload status explicitly says NO-INFERENCE; no acoustic claim.
inline bool runNativeMaterialAnalysisRegistrationSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("registration-cache-"+juce::Uuid().toString());if(root.createDirectory().failed())return false;
    bool ok=true;juce::String error,log;const auto check=[&](const char* label,bool pass){ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+label+"\n";};
    const auto game=root.getChildFile("dummy-model-bytes-NOT-NN");game.createDirectory();
    for(const auto* name:{"encoder.onnx","segmenter.onnx","estimator.onnx","bd2dur.onnx","config.json"})check("owned_nonexecuted_model_hash_bytes",game.getChildFile(name).replaceWithText(juce::String(name)+"-not-a-model"));
    const auto fcpe=root.getChildFile("dummy-fcpe-NOT-NN.onnx");fcpe.replaceWithText("not-a-model");
    backend::AnalysisConfig config;config.gameModelDirectory=game;config.fcpeModelPath=fcpe;config.preserveFullSourcePitch=true;
    const auto signature=MaterialSourceAnalysisCache::signature(config,error);check("signature_matches_same_cache_API",signature.length()==64);
    const auto audio=root.getChildFile("fixture.wav"),manifest=root.getChildFile("otto.ini");
    {
        auto stream=audio.createOutputStream();juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        juce::AudioBuffer<float> pcm(1,4800);pcm.clear();check("owned_codec_WAV",writer&&writer->writeFromAudioSampleBuffer(pcm,0,4800));
    }
    const auto audioSHA=juce::SHA256(audio).toHexString();backend::AnalysisResult facts;NoteData raw;raw.id="codec-only";raw.durationSeconds=.1;raw.midiNote=raw.sourceMidiCenter=60;
    raw.sourcePitchMeasured=true;raw.contour={{0,0,0,true},{.1,0,0,true}};facts.notes={raw};facts.sourcePitchNotes={raw};facts.sourcePitchVoicedPoints=2;
    facts.status.activeBackend="fixture-NO-INFERENCE";facts.status.message="Codec/registration plumbing fixture, not real GAME/FCPE";
    facts.status.gameModelDirectory=game;facts.status.fcpeModelPath=fcpe;
    juce::String encoded;check("same_Model_cache_codec",MaterialSourceAnalysisCache::encode(audio,audioSHA,signature,facts,encoded,error));
    SampleRegionSetting row;row.name="authored-alias";row.materialAudioId="base";row.materialRegionId="row";row.regionEndSeconds=.1;row.alignmentSeconds=.02;row.fixedDurationSeconds=.04;
    OttoMaterialIO::Document doc;doc.audio.push_back({"base","fixture.wav",{row},{},{}});
    check("owned_registered_payload",MaterialSourceAnalysisCache::store(doc,manifest,audio,encoded,error)&&OttoMaterialIO::saveDocument(manifest,doc,error));
    const auto before=juce::SHA256(manifest).toHexString();
    for(int i=0;i<2;++i)
    {
        const auto report=root.getChildFile("registration-read-"+juce::String(i)+".json");
        check("explicit_registration_reuses_valid_payload_no_AnalysisService_call",NativeAutoMaterialProjectBuilder::registerMaterialAnalysis(root,config,report,error));
        const auto result=juce::JSON::parse(report.loadFileAsString());
        check("cache_hit_and_zero_NN_count_are_reported",bool(result.getProperty("success",false))&&int(result.getProperty("cacheHits",0))==1&&int(result.getProperty("neuralAnalysisCalls",-1))==0);
        check("same_codec_authoring_digest_proves_cache_only_scope",bool(result.getProperty("authoringUnchanged",false))
            &&result.getProperty("authoringBeforeSHA256",{}).toString().length()==64&&result.getProperty("authoringBeforeSHA256",{})==result.getProperty("authoringAfterSHA256",{}));
        const auto sources=result.getProperty("sources",{});const auto* records=sources.getArray();
        check("fixture_provenance_not_renamed_real_NN",records&&records->size()==1&&(*records)[0].getProperty("activeBackend",{}).toString()=="fixture-NO-INFERENCE");
    }
    OttoMaterialIO::Document cold;check("annotation_and_cache_bytes_unchanged_on_hit",juce::SHA256(manifest).toHexString()==before&&OttoMaterialIO::loadDocument(manifest,cold,error)
        &&cold.audio.size()==1&&cold.audio[0].rows[0].name==row.name&&cold.audio[0].rows[0].alignmentSeconds==row.alignmentSeconds&&cold.audio[0].rows[0].fixedDurationSeconds==row.fixedDurationSeconds&&cold.audio[0].analysisCache==encoded);
    const auto backup=root.getChildFile("before-analysis-otto.ini"),oldReceipt=root.getChildFile("old-library-receipt.json"),newReceipt=root.getChildFile("new-library-receipt.json");
    OttoMaterialIO::Document oldDocument;oldDocument.audio=cold.audio;oldDocument.sourceProvenance=cold.sourceProvenance;for(auto& a:oldDocument.audio)a.analysisCache.clear();
    check("owned_exact_pre_analysis_backup",OttoMaterialIO::saveDocument(backup,oldDocument,error));
    auto receipt=juce::var(new juce::DynamicObject());receipt.getDynamicObject()->setProperty("schema","hachi.native-library-receipt.v1");
    receipt.getDynamicObject()->setProperty("projectionPolicy","strict-fullC-v1");receipt.getDynamicObject()->setProperty("sourceSignature",juce::String::repeatedString("a",64));
    receipt.getDynamicObject()->setProperty("manifestSHA256",juce::SHA256(backup).toHexString());check("owned_old_strict_receipt",oldReceipt.replaceWithText(juce::JSON::toString(receipt)));
    const auto oldReceiptSHA=juce::SHA256(oldReceipt).toHexString();
    check("strict_receipt_reissue_requires_exact_backup_and_authoring_identity",NativeAutoMaterialProjectBuilder::reissuePreparedLibraryReceipt(oldReceipt,backup,root,newReceipt,error));
    const auto reissued=juce::JSON::parse(newReceipt.loadFileAsString());
    check("new_receipt_changes_only_manifest_binding_with_explicit_proof",reissued.getProperty("manifestSHA256",{}).toString()==before
        &&reissued.getProperty("sourceSignature",{})==receipt.getProperty("sourceSignature",{})&&reissued.getProperty("analysisOnlyReissue",{}).isObject()
        &&juce::SHA256(oldReceipt).toHexString()==oldReceiptSHA);
    const auto newSHA=juce::SHA256(newReceipt).toHexString();
    check("receipt_reissue_never_overwrites_existing_destination",!NativeAutoMaterialProjectBuilder::reissuePreparedLibraryReceipt(oldReceipt,backup,root,newReceipt,error)&&juce::SHA256(newReceipt).toHexString()==newSHA);
    auto edited=cold;edited.audio[0].rows[0].name="different-author-alias";check("owned_author_edit_negative_fixture",OttoMaterialIO::saveDocument(manifest,edited,error));
    const auto refused=root.getChildFile("refused-receipt.json");
    check("manual_alias_edit_cannot_be_blessed_as_analysis_only",!NativeAutoMaterialProjectBuilder::reissuePreparedLibraryReceipt(oldReceipt,backup,root,refused,error)&&!refused.exists()&&juce::SHA256(oldReceipt).toHexString()==oldReceiptSHA);
    edited.audio[0].rows[0].name=row.name;check("restore_owned_author_fixture",OttoMaterialIO::saveDocument(manifest,edited,error));
    auto wrong=receipt.clone();wrong.getDynamicObject()->setProperty("manifestSHA256",juce::String::repeatedString("0",64));const auto wrongReceipt=root.getChildFile("wrong-parent-receipt.json");wrongReceipt.replaceWithText(juce::JSON::toString(wrong));
    check("unmatched_parent_receipt_sha_cannot_be_reissued",!NativeAutoMaterialProjectBuilder::reissuePreparedLibraryReceipt(wrongReceipt,backup,root,refused,error)&&!refused.exists());
    check("source_WAV_bytes_unchanged",juce::SHA256(audio).toHexString()==audioSHA);log+="error="+error+"\nscope=synthetic codec/cache-hit plumbing; dummy model files were not executed; real first/second registration inference must be measured separately\n";
    std::cout<<log;return root.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
