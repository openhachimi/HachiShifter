#pragma once
#include "../MaterialSourceAnalysisCache.h"
#include "../NativeDatasetAnnotation.h"
#include "../ProjectFileIO.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>
#include <algorithm>

namespace hachi
{
// Isolated CODEC/TRANSACTION fixtures only: no real models, no NN invocation and
// no claim that synthetic notes prove actual GAME/FCPE inference quality/hits.
inline bool runMaterialSourceAnalysisCacheSmoke(const juce::File& output)
{
    using IO=OttoMaterialIO;using Cache=MaterialSourceAnalysisCache;using juce::String;using juce::var;
    const auto root=output.getChildFile("material-source-cache-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;
    String error,log;bool ok=true;int checks=0;
    const auto check=[&](const char* name,bool pass){++checks;ok&=pass;log+=String(pass?"PASS ":"FAIL ")+name+(pass||error.isEmpty()?String{}:" | "+error)+"\n";};
    const auto file=root.getChildFile("fixture.wav"),manifest=root.getChildFile("otto.ini");
    const auto wave=[&](float level)
    {
        juce::AudioBuffer<float> pcm(1,4800);pcm.clear();for(int i=0;i<4800;++i)pcm.setSample(0,i,level);
        auto stream=file.createOutputStream();if(stream){stream->setPosition(0);stream->truncate();}
        juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
        return writer&&writer->writeFromAudioSampleBuffer(pcm,0,4800);
    };
    check("owned_WAV_fixture_only",wave(0));const auto sourceSHA=juce::SHA256(file).toHexString();
    const auto game=root.getChildFile("fake-model-bytes-NOT-REAL-NN");check("owned_dummy_model_folder",game.createDirectory().wasOk());
    bool modelFixtures=true;
    for(const auto* name:{"encoder.onnx","segmenter.onnx","estimator.onnx","bd2dur.onnx","config.json"})
        modelFixtures&=game.getChildFile(name).replaceWithText(String(name)+"-fixture-not-loadable-model");
    const auto fcpe=root.getChildFile("fake-fcpe-NOT-REAL-NN.onnx");modelFixtures&=fcpe.replaceWithText("fixture-not-loadable-FCPE-model");
    check("dummy_content_hash_fixtures_never_executed",modelFixtures);
    backend::AnalysisConfig config;config.gameModelDirectory=game;config.fcpeModelPath=fcpe;config.preserveFullSourcePitch=true;
    const auto sig=Cache::signature(config,error);check("complete_configuration_signature",sig.length()==64);
    auto defaultConfig=config;defaultConfig.preserveFullSourcePitch=false;
    check("ordinary_import_cannot_publish_partial_pitch_signature",Cache::signature(defaultConfig,error).isEmpty()&&error.isNotEmpty());
    backend::AnalysisResult facts;
    NoteData detected;detected.id="fixture-detected";detected.label="not-actual-GAME";detected.durationSeconds=.1;
    detected.sourcePitchMeasured=true;detected.sourceMidiCenter=detected.midiNote=60;
    for(int i=0;i<3;++i){PitchPoint p;p.timeSeconds=i*.05;p.relativeCents=float(i*7);p.withoutVibratoCents=float(i*3);p.voiced=i!=1;detected.contour.push_back(p);}
    facts.notes={detected};auto raw=detected;raw.id="fixture-full-source";raw.label="not-actual-FCPE";facts.sourcePitchNotes={raw};facts.sourcePitchVoicedPoints=2;
    facts.status.activeBackend="fixture-NO-INFERENCE";facts.status.message="synthetic codec fixture, never actual NN evidence";
    facts.status.gameModelDirectory=game;facts.status.fcpeModelPath=fcpe;facts.warning="fixture warning retained";
    String encoded;check("encode_through_Model_memory_codec_gzip_base64",Cache::encode(file,sourceSHA,sig,facts,encoded,error));
    if(encoded.isEmpty()){root.getChildFile("verification.txt").replaceWithText(log);std::cout<<log;return false;}
    SampleRegionSetting row;row.name="manual-alias";row.materialAudioId="base";row.materialRegionId="p1";
    row.regionEndSeconds=.1;row.alignmentSeconds=.02;row.fixedDurationSeconds=.03;row.provenance="authored";
    IO::Document doc;doc.audio.push_back({"base","fixture.wav",{row},{},{}});
    for(int i=0;i<2;++i){auto r=row;r.materialAudioId="view"+String(i);r.materialRegionId="v"+String(i);doc.audio.push_back({r.materialAudioId,"fixture.wav",{r},{},{}});}
    check("store_only_first_physical_owner",Cache::store(doc,manifest,file,encoded,error)&&doc.audio[0].analysisCache==encoded
        &&doc.audio[1].analysisCache.isEmpty()&&doc.audio[2].analysisCache.isEmpty());
    String text;check("analysis_record_selects_OTTO_v3",IO::encode(doc,text,error)&&text.contains("version=3\n")&&text.contains("@analysis="));
    IO::Document cold;check("cold_decode_keeps_authored_rows_and_single_payload",IO::decode(text,cold,error)&&cold.audio.size()==3&&cold.audio[0].rows[0].name=="manual-alias"
        &&cold.audio[0].analysisCache==encoded&&cold.audio[1].analysisCache.isEmpty());
    backend::AnalysisResult found;
    const auto hit=[&](const IO::Document& d,const String& source,const String& signature)
    {return Cache::lookup(d,manifest,file,source,signature,found,error);};
    check("cold_hit_without_calling_analysis_service_fixture_only",hit(cold,sourceSHA,sig));
    check("second_read_has_exact_raw_UV_and_status_no_NN_function_called",hit(cold,sourceSHA,sig)&&found.sourcePitchVoicedPoints==2
        &&found.sourcePitchNotes.size()==1&&found.sourcePitchNotes[0].contour.size()==3&&!found.sourcePitchNotes[0].contour[1].voiced
        &&found.status.activeBackend==facts.status.activeBackend&&found.warning==facts.warning);
    check("models_unavailable_explicit_stored_mode_retains_provenance",hit(cold,sourceSHA,{})&&found.status.activeBackend=="fixture-NO-INFERENCE");
    auto edited=cold;auto changed=row;changed.name="renamed-manual";changed.alignmentSeconds=.01;changed.fixedDurationSeconds=.04;
    check("alias_P_C_edits_preserve_cache_hit",IO::replaceAudio(edited,manifest,file,{changed},error,"base")&&edited.audio[0].analysisCache==encoded&&hit(edited,sourceSHA,sig));
    check("variant_owner_removal_migrates_one_physical_cache",IO::replaceAudios(edited,manifest,{},error,{"base"})&&edited.audio.size()==2
        &&edited.audio[0].analysisCache==encoded&&edited.audio[1].analysisCache.isEmpty()&&hit(edited,sourceSHA,sig));
    auto replacement=cold;auto fresh=row;fresh.materialAudioId="newbase";
    check("new_base_identity_same_path_preserves_cache",IO::replaceAudios(replacement,manifest,{{file,{fresh},"newbase",std::nullopt}},error,{"base"})&&hit(replacement,sourceSHA,sig));
    const auto alternate=root.getChildFile("same-bytes-renamed.wav");check("owned_same_SHA_path_fixture",file.copyFileTo(alternate));
    auto shared=cold;auto sameRow=row;sameRow.materialAudioId="otherpath";shared.audio.push_back({"otherpath","same-bytes-renamed.wav",{sameRow},{},{}});
    check("same_SHA_other_path_reuses_first_owner",Cache::lookup(shared,manifest,alternate,sourceSHA,sig,found,error)
        &&Cache::store(shared,manifest,alternate,encoded,error)&&shared.audio[0].analysisCache==encoded&&shared.audio.back().analysisCache.isEmpty());
    auto failedResult=found;failedResult.warning="failure-output-sentinel";
    const auto changedSig=Cache::signature(config,error,"backend_GAME_FCPE_fullsource_NEXT_EPOCH");
    check("algorithm_epoch_change_misses",changedSig.isNotEmpty()&&changedSig!=sig&&!hit(cold,sourceSHA,changedSig)&&error.isEmpty());
    check("model_content_change_fixture",game.getChildFile("encoder.onnx").replaceWithText("changed bytes, same path"));
    const auto modelSig=Cache::signature(config,error);
    check("complete_model_SHA_change_misses",modelSig.isNotEmpty()&&modelSig!=sig&&!hit(cold,sourceSHA,modelSig)&&error.isEmpty());
    check("owned_source_content_change_fixture",wave(.01f));const auto changedSHA=juce::SHA256(file).toHexString();
    check("source_content_change_misses",changedSHA!=sourceSHA&&!hit(cold,changedSHA,sig)&&error.isEmpty());
    String unchanged="encode-output-sentinel";
    check("stale_expected_source_SHA_rejected_transactionally",!Cache::encode(file,sourceSHA,sig,facts,unchanged,error)&&unchanged=="encode-output-sentinel");
    check("restore_own_source_fixture",wave(0)&&juce::SHA256(file).toHexString()==sourceSHA);
    // Human rows stay readable even if cache is unknown, corrupt or unsupported.
    auto bad=cold;bad.audio[0].analysisCache="broken_opaque_cache_not_base64";String badText;
    IO::Document badCold;
    check("bad_cache_roundtrips_without_swallowing_human_rows",IO::encode(bad,badText,error)&&IO::decode(badText,badCold,error)
        &&badCold.audio[0].analysisCache==bad.audio[0].analysisCache&&badCold.audio[0].rows[0].alignmentSeconds==row.alignmentSeconds);
    check("bad_cache_is_explicit_invalid_and_leaves_output_unchanged",!Cache::lookup(badCold,manifest,file,sourceSHA,sig,failedResult,error)
        &&error.isNotEmpty()&&failedResult.warning=="failure-output-sentinel");
    var envelope;check("fixture_envelope_parse",NativeDatasetAnnotation::decodeBase64(encoded,envelope,error));
    const auto mutated=[&](const var& v){String json;if(!NativeDatasetAnnotation::serialize(v,json,error))return String{};return NativeDatasetAnnotation::base64(json);};
    auto unknown=envelope.clone();unknown.getDynamicObject()->setProperty("schema","future-cache-v999");bad=cold;bad.audio[0].analysisCache=mutated(unknown);
    check("unknown_schema_keeps_rows_and_is_invalid",IO::encode(bad,badText,error)&&IO::decode(badText,badCold,error)&&badCold.audio[0].rows.size()==1&&!hit(badCold,sourceSHA,sig)&&error.isNotEmpty());
    auto payloadTamper=envelope.clone();payloadTamper.getDynamicObject()->setProperty("payloadSHA",String::repeatedString("0",64));
    bad=cold;bad.audio[0].analysisCache=mutated(payloadTamper);
    check("payload_SHA_tamper_is_invalid",!hit(bad,sourceSHA,sig)&&error.isNotEmpty());
    auto epochTamper=envelope.clone();epochTamper.getDynamicObject()->setProperty("epoch","unrecognized-algorithm");bad=cold;bad.audio[0].analysisCache=mutated(epochTamper);
    check("unknown_payload_epoch_is_invalid",!hit(bad,sourceSHA,sig)&&error.isNotEmpty());
    var keyFixture;const auto sentinel=NativeDatasetAnnotation::object();keyFixture=sentinel;
    check("plain_JSON_key_fast_path_keeps_full_parser",NativeDatasetAnnotation::parseObject(R"({"phones":[],"plain":"value"})",keyFixture,error));
    keyFixture=sentinel;
    check("escaped_duplicate_JSON_key_still_rejected_transactionally",!NativeDatasetAnnotation::parseObject(R"({"phones":[],"ph\u006fnes":[]})",keyFixture,error)&&keyFixture.getDynamicObject()==sentinel.getDynamicObject());
    check("escaped_nested_duplicate_JSON_key_still_rejected",!NativeDatasetAnnotation::parseObject(R"({"nested":{"a":1,"\u0061":2}})",keyFixture,error));
    check("escaped_nonduplicate_JSON_key_still_decodes_exactly",NativeDatasetAnnotation::parseObject(R"({"ph\u006fnes":[],"a\\b":1})",keyFixture,error)&&keyFixture.hasProperty("phones"));
    // Repack a structurally legal Model with a hostile clock and fresh hash:
    // cache shape validation must reject it independently of integrity checks.
    juce::MemoryOutputStream compressed;juce::Base64::convertFromBase64(compressed,envelope["payload"].toString());
    juce::MemoryInputStream compressedIn(compressed.getData(),compressed.getDataSize(),false);
    juce::GZIPDecompressorInputStream gzipIn(&compressedIn,false,juce::GZIPDecompressorInputStream::gzipFormat);
    juce::MemoryOutputStream inflated;inflated.writeFromInputStream(gzipIn,juce::int64(Cache::maxPayloadBytes));
    const auto rawEnvelope=[&](const juce::MemoryBlock& raw)
    {
        juce::MemoryOutputStream packed;{juce::GZIPCompressorOutputStream gzip(&packed,6,false,31);gzip.write(raw.getData(),raw.getSize());}
        auto header=envelope.clone();header.getDynamicObject()->setProperty("payload",juce::Base64::toBase64(packed.getData(),packed.getDataSize()));
        header.getDynamicObject()->setProperty("payloadSHA",juce::SHA256(raw).toHexString());header.getDynamicObject()->setProperty("payloadBytes",juce::int64(raw.getSize()));return mutated(header);
    };
    auto truncated=inflated.getMemoryBlock();truncated.setSize(truncated.getSize()-1,false);bad=cold;bad.audio[0].analysisCache=rawEnvelope(truncated);
    check("truncated_Model_rehashed_envelope_still_fails_final_full_codec",!hit(bad,sourceSHA,sig)&&error.isNotEmpty());
    auto appended=inflated.getMemoryBlock();const char extraByte=0;appended.append(&extraByte,1);bad=cold;bad.audio[0].analysisCache=rawEnvelope(appended);
    check("trailing_Model_bytes_rehashed_envelope_still_fails_final_full_codec",!hit(bad,sourceSHA,sig)&&error.isNotEmpty());
    auto tree=projectio::validatedTree(inflated.getMemoryBlock());
    juce::ValueTree clock("SourceTimePoint");clock.setProperty("targetSeconds",.05,nullptr);clock.setProperty("sourceSeconds",.07,nullptr);
    if(tree.isValid())tree.getChild(0).getChild(0).addChild(clock,-1,nullptr);
    juce::MemoryOutputStream rawTamper;tree.writeToStream(rawTamper);juce::MemoryOutputStream compressedTamper;
    {juce::GZIPCompressorOutputStream gzip(&compressedTamper,6,false,31);gzip.write(rawTamper.getData(),rawTamper.getDataSize());}
    auto clockTamper=envelope.clone();auto* clockEnvelope=clockTamper.getDynamicObject();
    clockEnvelope->setProperty("payload",juce::Base64::toBase64(compressedTamper.getData(),compressedTamper.getDataSize()));
    clockEnvelope->setProperty("payloadSHA",juce::SHA256(rawTamper.getMemoryBlock()).toHexString());clockEnvelope->setProperty("payloadBytes",juce::int64(rawTamper.getDataSize()));
    bad=cold;bad.audio[0].analysisCache=mutated(clockTamper);
    check("source_clock_tamper_rejected_even_with_recomputed_payload_SHA",!hit(bad,sourceSHA,sig)&&error.isNotEmpty());
    auto uv=facts;uv.notes.clear();uv.sourcePitchVoicedPoints=0;uv.sourcePitchNotes[0].sourceMidiCenter=-1;uv.sourcePitchNotes[0].midiNote=0;
    for(auto& p:uv.sourcePitchNotes[0].contour){p.voiced=false;p.relativeCents=p.withoutVibratoCents=0;}
    String uvEncoded;auto uvDoc=cold;
    check("no_GAME_semantic_notes_full_UV_is_valid_without_invented_voicing",Cache::encode(file,sourceSHA,sig,uv,uvEncoded,error)
        &&Cache::store(uvDoc,manifest,file,uvEncoded,error)&&hit(uvDoc,sourceSHA,sig)&&found.notes.empty()&&found.sourcePitchVoicedPoints==0
        &&found.sourcePitchNotes.size()==1&&found.sourcePitchNotes[0].sourceMidiCenter<0&&!found.sourcePitchNotes[0].contour[0].voiced);
    String duplicate=text.replaceFirstOccurrenceOf("@analysis="+encoded,"@analysis="+encoded+"\n@analysis="+encoded);IO::Document untouched=cold;
    check("duplicate_analysis_record_rejected_transactionally",!IO::decode(duplicate,untouched,error)&&untouched.audio[0].analysisCache==encoded);
    auto replicated=cold;replicated.audio[1].analysisCache=encoded;
    check("duplicate_physical_payload_owner_rejected",!IO::validate(replicated,error));
    // Batch authority: one clone/whole-document validation pair, independent
    // strict input validation, physical/hash dedup, immutable lookup metadata.
    const auto second=root.getChildFile("batch-second.wav");
    check("owned_second_WAV_full_content_SHA_fixture",file.copyFileTo(second)&&second.appendData("batch-tail",10));
    const auto secondSHA=juce::SHA256(second).toHexString();String secondEncoded;
    check("independent_second_source_payload",Cache::encode(second,secondSHA,sig,facts,secondEncoded,error));
    auto batchSeed=shared;auto secondRow=row;secondRow.materialAudioId="batchsecond";
    batchSeed.audio.push_back({"batchsecond","batch-second.wav",{secondRow},{},{}});
    batchSeed.existed=true;batchSeed.fingerprint.append("batch-observed",14);
    const std::vector<Cache::StoreRequest> batchRequests{{file,encoded,sourceSHA,sig},{alternate,encoded,sourceSHA,sig},{second,secondEncoded,secondSHA,sig}};
    auto batch=batchSeed,sequential=batchSeed;
    bool singles=true;for(const auto& request:batchRequests)singles&=Cache::store(sequential,manifest,request.audio,request.encoded,error);
    String batchText,singleText;
    check("batch_equals_single_store_authority_and_one_owner_per_hash",singles&&Cache::storeBatch(batch,manifest,batchRequests,error)
        &&IO::encode(batch,batchText,error)&&IO::encode(sequential,singleText,error)&&batchText==singleText
        &&std::count_if(batch.audio.begin(),batch.audio.end(),[](const auto& a){return a.analysisCache.isNotEmpty();})==2);
    check("batch_preserves_human_rows_and_original_manifest_token",batch.fingerprint==batchSeed.fingerprint&&batch.existed==batchSeed.existed
        &&batch.audio[0].rows[0].name==row.name&&batch.audio[0].rows[0].alignmentSeconds==row.alignmentSeconds);
    auto withUnknown=batchSeed;auto unknownRow=row;unknownRow.materialAudioId="unknownowner";
    withUnknown.audio.push_back({"unknownowner","unrelated.wav",{unknownRow},{},"opaque_future_cache"});
    check("batch_does_not_discard_unrelated_unknown_cache_or_human_rows",Cache::storeBatch(withUnknown,manifest,batchRequests,error)
        &&withUnknown.audio.back().analysisCache=="opaque_future_cache"&&withUnknown.audio.back().rows[0].name==row.name);
    const auto rejectedBatch=[&](const char* name,const std::vector<Cache::StoreRequest>& requests)
    {
        auto target=batch;String beforeText,afterText;
        const bool beforeOK=IO::encode(target,beforeText,error);const auto fingerprint=target.fingerprint;const auto existed=target.existed;
        const bool rejected=!Cache::storeBatch(target,manifest,requests,error);const auto reason=error;
        check(name,beforeOK&&rejected&&reason.isNotEmpty()&&IO::encode(target,afterText,error)&&beforeText==afterText
            &&target.fingerprint==fingerprint&&target.existed==existed);
    };
    rejectedBatch("batch_bad_suffix_does_not_apply_good_prefix",{{file,encoded,sourceSHA,sig},{alternate,mutated(payloadTamper),sourceSHA,sig}});
    rejectedBatch("batch_duplicate_physical_path_rejected",{{file,encoded,sourceSHA,sig},{file,encoded,sourceSHA,sig}});
    rejectedBatch("batch_wrong_expected_source_SHA_rejected",{{file,encoded,secondSHA,sig}});
    rejectedBatch("batch_wrong_expected_config_SHA_rejected",{{file,encoded,sourceSHA,changedSig}});
    rejectedBatch("batch_contradictory_same_source_payloads_rejected",{{file,encoded,sourceSHA,sig},{alternate,uvEncoded,sourceSHA,sig}});
    rejectedBatch("batch_missing_registration_target_rejected",{{root.getChildFile("not-registered.wav"),encoded,sourceSHA,sig}});
    Cache::LookupSession lookupBatch(batch);Cache::LookupReceipt receipt;
    check("lookup_metadata_index_hit_exposes_exact_validated_opaque",lookupBatch.lookup(manifest,second,secondSHA,sig,found,error,&receipt)
        &&receipt.encoded==secondEncoded&&receipt.sourceSHA==secondSHA&&receipt.configSig==sig&&receipt.payloadSHA.length()==64);
    receipt.encoded="receipt-failure-sentinel";failedResult.warning="lookup-failure-sentinel";
    check("lookup_index_miss_keeps_result_and_receipt_unchanged",!lookupBatch.lookup(manifest,file,String::repeatedString("0",64),sig,failedResult,error,&receipt)
        &&error.isEmpty()&&receipt.encoded=="receipt-failure-sentinel"&&failedResult.warning=="lookup-failure-sentinel");
    batch.audio[0].analysisCache="changed-after-session-capture";
    check("lookup_session_captures_immutable_metadata_not_mutable_document_path_trust",lookupBatch.lookup(manifest,file,sourceSHA,sig,found,error,&receipt)&&receipt.encoded==encoded);
    Cache::LookupSession invalidLookup(badCold);
    receipt.encoded="invalid-receipt-sentinel";
    check("lookup_index_invalid_owned_cache_preserves_receipt",!invalidLookup.lookup(manifest,file,sourceSHA,sig,failedResult,error,&receipt)
        &&error.isNotEmpty()&&receipt.encoded=="invalid-receipt-sentinel");
    IO::Document legacy;legacy.audio.push_back({"base","fixture.wav",{row},{},{}});String v1,v2,again;IO::Document old;
    check("legacy_v1_canonical_roundtrip_unchanged",IO::encode(legacy,v1,error)&&v1.contains("version=1\n")&&IO::decode(v1,old,error)&&IO::encode(old,again,error)&&again==v1);
    legacy.sourceProvenance=NativeDatasetAnnotation::object();NativeDatasetAnnotation::put(legacy.sourceProvenance,"schema","hachi.ds-provenance.v1");
    check("legacy_v2_canonical_roundtrip_unchanged",IO::encode(legacy,v2,error)&&v2.contains("version=2\n")&&IO::decode(v2,old,error)&&IO::encode(old,again,error)&&again==v2);
    check("old_schema_cannot_silently_accept_analysis",!IO::decode(text.replaceFirstOccurrenceOf("version=3","version=2"),old,error));
    // Only the one OTTO writer publishes. A cancelled local candidate is inert;
    // stale manifests cannot be overwritten, including otherwise valid caches.
    auto published=cold;check("single_OTTO_atomic_publication",IO::saveDocument(manifest,published,error));
    juce::MemoryBlock before;manifest.loadFileAsData(before);auto cancelled=published;
    check("cancel_before_writer_leaves_original_bytes_unchanged",Cache::store(cancelled,manifest,file,uvEncoded,error)
        &&juce::SHA256(manifest).toHexString()==juce::SHA256(before).toHexString());
    auto external=published;external.audio[0].rows[0].name="external-author-edit";
    check("owned_external_edit_fixture",IO::saveDocument(manifest,external,error));const auto externalSHA=juce::SHA256(manifest).toHexString();
    check("stale_expected_fingerprint_cannot_publish_cache",!IO::saveDocument(manifest,cancelled,error)&&juce::SHA256(manifest).toHexString()==externalSHA);
    check("original_WAV_bytes_unchanged_after_cache_transactions",juce::SHA256(file).toHexString()==sourceSHA);
    auto report=NativeDatasetAnnotation::object();NativeDatasetAnnotation::put(report,"ok",ok);NativeDatasetAnnotation::put(report,"checks",checks);
    NativeDatasetAnnotation::put(report,"syntheticCodecFixturesOnly",true);NativeDatasetAnnotation::put(report,"actualNNInvoked",false);
    NativeDatasetAnnotation::put(report,"scope","Codec/transaction tests only; actual registered GAME/FCPE second-read NN-count verification is separate");
    root.getChildFile("verification.json").replaceWithText(juce::JSON::toString(report,true));root.getChildFile("verification.txt").replaceWithText(log);
    std::cout<<log;return ok;
}
}
