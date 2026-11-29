#pragma once
#include "../NativeContextMaterialViews.h"
#include "../NativeDatasetAnnotation.h"
#include "../MaterialPronunciationCatalog.h"
#include "../PronunciationTiming.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <cmath>
#include <iostream>

namespace hachi
{
// Structural/source-ownership verification only, not an acoustic quality claim.
// Uses the real read/plan/append/publish APIs and only fresh synthetic fixtures.
inline bool runNativeContextMaterialViewsSmoke(const juce::File& out)
{
    using IO = CommunityDatasetIO; using Views = NativeContextMaterialViews; using Otto = OttoMaterialIO;
    const auto root = out.getChildFile("native-context-views-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    bool ok = true; int count = 0; juce::String log, error;
    const auto check = [&](const char* name, bool pass) { ++count; ok &= pass; log += juce::String(name) + "=" + (pass ? "PASS" : "FAIL") + "\n"; };
    const auto finish = [&]() {
        std::cout << "native_context_views=" << ok << "|checks=" << count << "|output=" << root.getFullPathName() << std::endl;
        if (!ok) std::cerr << log << error << std::endl;
        return root.getChildFile("verification.txt").replaceWithText(log, false, false, nullptr) && ok;
    };
    const auto text = [](const juce::File& file, const juce::String& data) {
        return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithData(data.toRawUTF8(), data.getNumBytesAsUTF8());
    };
    const auto wav = [](const juce::File& file) {
        if (file.getParentDirectory().createDirectory().failed()) return false;
        juce::AudioBuffer<float> pcm(1, 96000); pcm.clear();
        for (int i = 0; i < 60000; ++i) pcm.setSample(0, i, .07f * float(std::sin(i * .031)));
        auto stream = file.createOutputStream(); juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream ? format.createWriterFor(stream.release(), 48000, 1, 16, {}, 0) : nullptr);
        return writer && writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples());
    };
    const auto prepare = [&](const juce::File& folder, const juce::String& sequence, const juce::String& durations,
                             const juce::String& dictionary, IO::Plan& result) {
        if (!wav(folder.getChildFile("wavs/sub/record.wav"))
            || !text(folder.getChildFile("transcriptions.csv"), "name,ph_seq,ph_dur,extra\r\nsub/record," + sequence + "," + durations + ",source truth\r\n")
            || !text(folder.getChildFile("snapshot/dictionary.json"), dictionary)) return false;
        IO::Dataset data; IO::Dictionary dict; IO::Report r; IO::Options options;
        options.confirmNucleusAsAlignmentAndConsonant = true; options.specials = IO::Specials::preserveDeclaredEvents;
        const bool resultOk = IO::read(folder, data, r) && IO::readDictionary(folder.getChildFile("snapshot/dictionary.json"), dict, r)
            && IO::planImport(data, dict, {}, options, result, r);
        if (!resultOk) error = r.errors.joinIntoString("\n");
        return resultOk;
    };
    const juce::String dictionary = R"({"syllables":{"a":["a"],"ga":["g","a"]},"vowels":["a"],"consonants":["g"],"special":["SP","AP","EP","GS","cl"],"custom":{}})";
    IO::Plan base;
    check("real_reader_planner_synthetic_source", prepare(root.getChildFile("main"),
        "a g a SP g a cl g a AP g a EP g a GS g a a",
        ".12 .04 .12 0 .04 .12 0 .04 .12 .02 .04 .12 0 .04 .12 0 .04 .12 .12", dictionary, base));
    if (!base.ready || base.document.audio.size() != 1 || base.audio.size() != 1) return finish();
    const auto baseId = base.audio[0].audioId; const auto audioFile = base.audio[0].audio;
    const auto hash = juce::SHA256(audioFile).toHexString();
    const auto encodedAudio = [&](const Otto::Audio& audio) { Otto::Document d; d.audio.push_back(audio); juce::String value; Otto::encode(d, value, error); return value; };
    const auto snapshot = [&](const IO::Plan& plan) {
        juce::String value; Otto::encode(plan.document, value, error);
        for (const auto& a : plan.audio) { Otto::Audio audio; audio.id = a.audioId; audio.relativePath = a.audio.getRelativePathFrom(plan.dataset.root).replaceCharacter('\\', '/'); audio.rows = a.rows; value += encodedAudio(audio); }
        return value;
    };
    const auto find = [](const IO::Plan& plan, const juce::String& id) -> const Otto::Audio* {
        for (const auto& a : plan.document.audio) if (a.id == id) return &a;
        return nullptr;
    };
    const auto mutableAudio = [](IO::Plan& plan, const juce::String& id) -> Otto::Audio* {
        for (auto& a : plan.document.audio) if (a.id == id) return &a;
        return nullptr;
    };
    const auto descriptor = [](const Otto::Audio& audio, const char* kind) -> juce::var {
        const auto handle = audio.sourceAnnotation.getProperty("viewRows", {});
        if (const auto* rows = handle.getArray()) for (const auto& row : *rows) if (row["kind"].toString() == kind) return row;
        return {};
    };
    const auto baseBytes = encodedAudio(base.document.audio[0]);
    IO::Plan projected = base; Views::Options options; Views::Report report;
    check("append_three_separate_variants", Views::append(projected, options, report, error)
        && projected.document.audio.size() == 4 && projected.audio.size() == 4
        && report.contextual == 2 && report.bridges == 1 && report.vowelBodies == 6);
    const auto* context = find(projected, baseId + "_ctx_vcv"); const auto* bridge = find(projected, baseId + "_ctx_vc");
    const auto* body = find(projected, baseId + "_ctx_v"); const auto* original = find(projected, baseId);
    if (!context || !bridge || !body || !original || context->rows.size() != 2 || bridge->rows.size() != 1 || body->rows.size() != 6) return finish();
    check("base_variant_and_continuous_owner_unchanged", encodedAudio(*original) == baseBytes
        && MaterialPronunciationCatalog::continuousRows(original->rows, original->rows[0].materialRegionId, original->rows[1].materialRegionId, error));
    const auto& vcv = context->rows[0]; const auto& vc = bridge->rows[0]; const auto& v = body->rows[0];
    const auto close = [](double a, double b) { return std::abs(a - b) < 1.e-9; };
    check("VCV_true_prefix_complete_C_and_V", close(vcv.regionStartSeconds, .06) && close(vcv.regionEndSeconds, .28)
        && close(vcv.alignmentSeconds, .16) && close(vcv.regionStartSeconds + vcv.fixedDurationSeconds, .16)
        && vcv.segments.size() == 3 && vcv.segments[0].role == NativeSegmentRole::vowel
        && close(vcv.segments[0].sourceEndSeconds, .12) && vcv.segments[1].role == NativeSegmentRole::consonant
        && close(vcv.segments[1].sourceStartSeconds, .12) && close(vcv.segments[1].sourceEndSeconds, .16)
        && close(vcv.segments[2].sourceEndSeconds, .28) && !vcv.vowelSplitsExplicit && vcv.connectedNextRegionId.isEmpty());
    check("VC_owns_entire_g_exact_physical_middle", vc.pronunciationKind == PronunciationKind::transition && vc.nativeTransition
        && close(vc.regionStartSeconds, .06) && close(vc.regionEndSeconds, .16)
        && close(vc.nativeTransition->boundarySourceSeconds, .12) && close(vc.alignmentSeconds, .06) && close(vc.fixedDurationSeconds, 0));
    check("receiving_vowel_body_has_no_duplicate_burst", close(v.regionStartSeconds, .16) && close(v.regionEndSeconds, .28)
        && close(v.alignmentSeconds, .16) && close(v.fixedDurationSeconds, 0) && !v.nativeTransition
        && v.segments.size() == 1 && v.segments[0].role == NativeSegmentRole::vowel && v.connectedNextRegionId.isEmpty());
    // Session proofs must be byte-for-byte equivalent to the static authority,
    // including failed rows and outputs restored from the operation-local memo.
    const auto proofDocument = std::make_shared<const Otto::Document>(projected.document);
    Views::ValidationSession bodyProofs(proofDocument);bool sameBodyProofs=true;
    for(const auto& audio:proofDocument->audio)
    {
        juce::StringArray ids;for(const auto& row:audio.rows)ids.add(row.materialRegionId);ids.add("missing-row");
        for(const auto& id:ids)for(int repeat=0;repeat<2;++repeat)
        {
            juce::String sv="stale",so="stale",se="stale",cv="stale",co="stale",ce="stale";
            const bool expected=Views::validateBridgeVowelBodySource(audio,id,proofDocument->sourceProvenance,sv,so,se);
            const bool actual=bodyProofs.validateBridgeVowelBodySource(audio.id,id,cv,co,ce);
            sameBodyProofs&=expected==actual&&sv==cv&&so==co&&se==ce;
        }
    }
    check("session_bridge_body_matches_static_success_failure_and_memo_outputs",sameBodyProofs);
    const auto bodyStats=bodyProofs.statistics();
    check("session_bridge_body_signature_and_inventory_proved_once",bodyStats.generatedSignatureChecks==1&&bodyStats.inventoryParses==1);
    auto editedBodyDocument=std::make_shared<Otto::Document>(projected.document);
    for(auto& audio:editedBodyDocument->audio)if(audio.id==body->id)audio.rows[0].name="edited signed body";
    Views::ValidationSession editedBodyProofs(editedBodyDocument);
    juce::String rejectedV,rejectedC,rejectedWhy;
    check("session_bridge_body_rejects_changed_full_variant_signature",!editedBodyProofs.validateBridgeVowelBodySource(body->id,v.materialRegionId,rejectedV,rejectedC,rejectedWhy)
        &&!rejectedWhy.isEmpty());
    auto missingInventoryDocument=std::make_shared<Otto::Document>(projected.document);
    missingInventoryDocument->sourceProvenance=missingInventoryDocument->sourceProvenance.clone();
    missingInventoryDocument->sourceProvenance.getDynamicObject()->removeProperty("inventories");
    Views::ValidationSession missingInventoryProofs(missingInventoryDocument);
    check("session_bridge_body_rejects_missing_original_inventory",!missingInventoryProofs.validateBridgeVowelBodySource(body->id,v.materialRegionId,rejectedV,rejectedC,rejectedWhy)
        &&!rejectedWhy.isEmpty());
    auto d = descriptor(*context, "VCV"), vv = descriptor(*context, "VV");
    check("descriptor_contract_uses_source_phones_not_alias_guess", d["baseAlias"].toString() == "ga"
        && d["previousVowel"].toString() == "a" && d["consonant"].toString() == "g" && d["vowel"].toString() == "a"
        && int(d["firstPhone"]) == 1 && int(d["phoneCount"]) == 2 && int(d["nucleusOffset"]) == 1
        && close(double(d["consonantStart"]), .12) && close(double(d["vowelStart"]), .16) && bool(d["physicalContext"])
        && d["rowId"].toString() == vcv.materialRegionId && d["baseRowId"].toString() == original->rows[1].materialRegionId);
    check("VV_does_not_invent_consonant_or_bridge", vv.getDynamicObject() && vv["consonant"].toString().isEmpty()
        && int(vv["firstPhone"]) == 18 && int(vv["nucleusOffset"]) == 0 && bridge->rows.size() == 1);
    check("zero_SP_cl_EP_GS_and_AP_barriers", report.bridges == 1 && report.contextual == 2
        && context->rows[1].regionStartSeconds > 1 && body->rows.size() == 6);
    juce::String truthBefore, truthAfter;
    NativeDatasetAnnotation::serialize(original->sourceAnnotation, truthBefore, error);
    auto clonedTruth = context->sourceAnnotation.clone();
    clonedTruth.getDynamicObject()->removeProperty("derivedFrom"); clonedTruth.getDynamicObject()->removeProperty("viewKind");
    clonedTruth.getDynamicObject()->removeProperty("viewRows"); clonedTruth.getDynamicObject()->removeProperty("generatedViewSHA");
    check("derived_metadata_retains_deep_cloned_raw_truth", NativeDatasetAnnotation::serialize(clonedTruth, truthAfter, error) && truthBefore == truthAfter);
    auto clonedPhoneHandle = clonedTruth.getProperty("phones", {});
    clonedPhoneHandle.getArray()->getReference(0).getDynamicObject()->setProperty("symbol", "changed only in clone");
    check("metadata_clone_cannot_mutate_original", original->sourceAnnotation["phones"][0]["symbol"].toString() == "a"
        && context->sourceAnnotation["phones"][0]["symbol"].toString() == "a");
    const auto projectedBytes = snapshot(projected); const auto beforeCount = projected.audio.size();
    check("repeated_append_requires_explicit_replacement", !Views::append(projected, options, report, error)
        && snapshot(projected) == projectedBytes && projected.audio.size() == beforeCount);
    options.replaceOwnedViews = true;
    check("explicit_unchanged_replacement_is_idempotent", Views::append(projected, options, report, error)
        && snapshot(projected) == projectedBytes && projected.audio.size() == 4);
    juce::String encoded; Otto::Document decoded;
    IO::Plan reopened = projected;
    check("OTTO_v2_context_roundtrip", Otto::encode(projected.document, encoded, error) && Otto::decode(encoded, decoded, error));
    reopened.document = std::move(decoded);
    check("generated_signature_survives_codec_roundtrip", Views::append(reopened, options, report, error) && snapshot(reopened) == projectedBytes);
    auto edited = projected; auto* editedBridge = mutableAudio(edited, baseId + "_ctx_vc");
    editedBridge->rows[0].name = "user edited bridge"; const auto editedBytes = snapshot(edited);
    check("explicit_replace_still_protects_edited_rows", !Views::append(edited, options, report, error) && snapshot(edited) == editedBytes);
    auto editedDescriptor = projected; auto* metadata = mutableAudio(editedDescriptor, baseId + "_ctx_vcv");
    metadata->sourceAnnotation = metadata->sourceAnnotation.clone();
    auto descriptors = metadata->sourceAnnotation.getProperty("viewRows", {});
    descriptors.getArray()->getReference(0).getDynamicObject()->setProperty("consonantStart", .13);
    const auto editedMetadataBytes = snapshot(editedDescriptor);
    check("edited_source_or_descriptor_metadata_is_protected", !Views::append(editedDescriptor, options, report, error)
        && snapshot(editedDescriptor) == editedMetadataBytes);
    auto tinyPrefix = options; tinyPrefix.prefixFraction = .01; auto cleaned = projected;
    check("replace_cleans_unedited_obsolete_views_and_audio_list", Views::append(cleaned, tinyPrefix, report, error)
        && cleaned.document.audio.size() == 2 && cleaned.audio.size() == 2
        && !find(cleaned, baseId + "_ctx_vcv") && !find(cleaned, baseId + "_ctx_vc") && find(cleaned, baseId + "_ctx_v"));
    check("obsolete_but_edited_view_is_not_silently_deleted", !Views::append(edited, tinyPrefix, report, error) && snapshot(edited) == editedBytes);
    auto cancelled = base; const auto cancelledBytes = snapshot(cancelled); int calls = 0;
    check("mid_projection_cancel_is_transactional", !Views::append(cancelled, options, report, error, [&] { return ++calls > 3; })
        && snapshot(cancelled) == cancelledBytes && report.contextual == 0 && report.bridges == 0);
    auto malformed = base; auto* badBase = mutableAudio(malformed, baseId);
    badBase->sourceAnnotation = badBase->sourceAnnotation.clone(); auto phoneHandle = badBase->sourceAnnotation.getProperty("phones", {});
    phoneHandle.getArray()->getReference(1).getDynamicObject()->setProperty("start", .121);
    const auto malformedBytes = snapshot(malformed);
    check("raw_truth_is_cross_checked_against_read_snapshot", !Views::append(malformed, options, report, error) && snapshot(malformed) == malformedBytes);
    auto editedBase = base; auto* b = mutableAudio(editedBase, baseId);
    b->rows[1].alignmentSeconds += .005; editedBase.audio[0].rows = b->rows;
    const auto editedBaseBytes = snapshot(editedBase);
    check("changed_P_is_not_affine_or_guessed_back_to_raw", !Views::append(editedBase, options, report, error) && snapshot(editedBase) == editedBaseBytes);
    auto unlinked = base; mutableAudio(unlinked, baseId)->rows[0].connectedNextRegionId.clear();
    unlinked.audio[0].rows = mutableAudio(unlinked, baseId)->rows;
    check("explicitly_unlinked_owner_not_bridged", Views::append(unlinked, options, report, error) && report.bridges == 0 && report.contextual == 1);
    auto renamed = base; mutableAudio(renamed, baseId)->rows[1].name = "opaque label without CV syntax";
    renamed.audio[0].rows = mutableAudio(renamed, baseId)->rows;
    check("opaque_alias_never_supplies_context_semantics", Views::append(renamed, options, report, error)
        && report.bridges == 1 && descriptor(*find(renamed, baseId + "_ctx_vcv"), "VCV")["consonant"].toString() == "g"
        && descriptor(*find(renamed, baseId + "_ctx_vcv"), "VCV")["baseAlias"].toString() == "opaque label without CV syntax");
    auto unsignedView = projected; auto* unsignedAudio = mutableAudio(unsignedView, baseId + "_ctx_v");
    unsignedAudio->sourceAnnotation = unsignedAudio->sourceAnnotation.clone(); unsignedAudio->sourceAnnotation.getDynamicObject()->removeProperty("generatedViewSHA");
    const auto unsignedBytes = snapshot(unsignedView);
    check("unsigned_old_projection_is_not_overwritten", !Views::append(unsignedView, options, report, error) && snapshot(unsignedView) == unsignedBytes);
    auto excessive = options; excessive.maximumPrefixSeconds = .071; auto bounded = base;
    check("prefix_hard_limit_70ms", !Views::append(bounded, excessive, report, error) && snapshot(bounded) == snapshot(base));
    IO::Plan multi;
    check("multi_nucleus_real_reader_fixture", prepare(root.getChildFile("multi"), "a g a i", ".12 .04 .12 .12",
        R"({"syllables":{"a":["a"],"gai":{"phones":["g","a","i"],"nucleusOffset":1}},"vowels":["a","i"],"consonants":["g"],"special":[],"custom":{}})", multi));
    check("multiple_nuclei_not_invented_as_one_vowel", multi.ready && Views::append(multi, options, report, error)
        && report.bridges == 0 && report.contextual == 0 && report.vowelBodies == 0 && !report.warnings.isEmpty() && multi.audio.size() == 1);
    IO::Plan zero;
    check("zero_consonant_real_reader_fixture", prepare(root.getChildFile("zero-C"), "a g a", ".12 0 .12", dictionary, zero));
    check("zero_C_does_not_fabricate_burst_context", zero.ready && Views::append(zero, options, report, error)
        && report.bridges == 0 && report.contextual == 0 && report.vowelBodies == 0 && !report.warnings.isEmpty());
    IO::Plan clusters;
    check("multi_phone_consonant_cluster_fixture", prepare(root.getChildFile("cluster"), "a d r a", ".12 .03 .02 .12",
        R"({"syllables":{"a":["a"],"dra":["d","r","a"]},"vowels":["a"],"consonants":["d","r"],"special":[],"custom":{}})", clusters)
        && Views::append(clusters, options, report, error) && report.bridges == 1 && report.vowelBodies == 1);
    if (clusters.audio.size() == 4)
    {
        const auto* clusterVC = find(clusters, clusters.audio[0].audioId + "_ctx_vc");
        const auto* clusterV = find(clusters, clusters.audio[0].audioId + "_ctx_v");
        check("cluster_VC_owns_both_C_phones_no_half_g_split", clusterVC && clusterV
            && close(clusterVC->rows[0].nativeTransition->boundarySourceSeconds, .12)
            && close(clusterVC->rows[0].regionEndSeconds, .17) && close(clusterV->rows[0].regionStartSeconds, .17));
    }
    else check("cluster_views_present", false);
    IO::Report publication;
    check("single_existing_atomic_publication_no_recording_copy", IO::publish(projected, publication)
        && juce::SHA256(audioFile).toHexString() == hash
        && projected.dataset.root.findChildFiles(juce::File::findFiles, true, "*.wav").size() == 1
        && projected.dataset.root.findChildFiles(juce::File::findFiles, true, "otto.ini").size() == 1);
    Otto::Document loaded;
    check("published_variants_reopen", Otto::loadDocument(projected.manifest, loaded, error) && loaded.audio.size() == 4);
    const Otto::Audio* loadedBridge = nullptr; const Otto::Audio* loadedBase = nullptr;
    for (const auto& a : loaded.audio) { if (a.id == baseId + "_ctx_vc") loadedBridge = &a; if (a.id == baseId) loadedBase = &a; }
    check("published_middle_and_source_truth_survive", loadedBridge && loadedBase && !loadedBridge->rows.empty()
        && loadedBridge->rows[0].nativeTransition && close(loadedBridge->rows[0].nativeTransition->boundarySourceSeconds, .12)
        && loadedBase->sourceAnnotation["audioSHA"].toString() == hash && encodedAudio(*loadedBase) == baseBytes);
    const auto freeze=[&](const Otto::Document& value)->std::shared_ptr<const Otto::Document>
    {
        juce::String bytes;Otto::Document snapshot;
        if(!Otto::encode(value,bytes,error)||!Otto::decode(bytes,snapshot,error))return {};
        snapshot.fingerprint.append(bytes.toRawUTF8(),bytes.getNumBytesAsUTF8());snapshot.existed=true;
        return std::make_shared<const Otto::Document>(std::move(snapshot));
    };
    std::vector<Otto::Audio> witnesses;std::vector<juce::String> oldSHA;
    for(const auto& a:loaded.audio)if(a.sourceAnnotation.getProperty("derivedFrom",{}).toString().isNotEmpty())
    {
        oldSHA.push_back(a.sourceAnnotation.getProperty("generatedViewSHA",{}).toString());auto witness=a;witness.analysisCache.clear();
        witness.sourceAnnotation=a.sourceAnnotation.clone();witness.sourceAnnotation.getDynamicObject()->removeProperty("generatedViewSHA");witnesses.push_back(std::move(witness));
    }
    std::vector<juce::String> serialTexts,parallelTexts;
    bool exact=Otto::encodeWitnesses(witnesses,serialTexts,error,1)&&Otto::encodeWitnesses(witnesses,parallelTexts,error,4)&&serialTexts==parallelTexts&&serialTexts.size()==oldSHA.size();
    for(std::size_t i=0;exact&&i<witnesses.size();++i)
    {
        Otto::Document single;single.audio.push_back(witnesses[i]);juce::String legacy;
        exact=Otto::encode(single,legacy,error)&&legacy==serialTexts[i]
            &&juce::SHA256(serialTexts[i].toRawUTF8(),serialTexts[i].getNumBytesAsUTF8()).toHexString()==oldSHA[i];
    }
    check("ALL_variant_texts_and_legacy_SHAs_exact_1_vs_4_workers",exact);
    if(exact&&!witnesses.empty())
    {
        const juce::String header="[otto]\nversion=2\nunit=ms\n";juce::String json;NativeDatasetAnnotation::serialize(witnesses[0].sourceAnnotation,json,error);
        const auto originalLine="@dataset="+NativeDatasetAnnotation::base64(json)+"\n";
        const auto rejectPart=[&](const char* name,const juce::String& badPart)
        {
            juce::String combined=header;for(std::size_t i=0;i<serialTexts.size();++i)combined+=(i?serialTexts[i]:badPart).substring(header.length());
            Otto::Document one=loaded,four=loaded;
            check(name,!Otto::decode(combined,one,error,1)&&!Otto::decode(combined,four,error,4)
                &&one.fingerprint==loaded.fingerprint&&four.fingerprint==loaded.fingerprint&&one.audio.size()==loaded.audio.size()&&four.audio.size()==loaded.audio.size());
        };
        rejectPart("aggregate_never_masks_single_variant_truncated_JSON",serialTexts[0].replaceFirstOccurrenceOf(originalLine,"@dataset="+NativeDatasetAnnotation::base64(json.dropLastCharacters(1))+"\n"));
        rejectPart("aggregate_never_masks_single_variant_extra_invalid_row",serialTexts[0]+"unexpected=broken\n");
        rejectPart("aggregate_never_masks_single_variant_illegal_JSON",serialTexts[0].replaceFirstOccurrenceOf(originalLine,"@dataset="+NativeDatasetAnnotation::base64("not JSON")+"\n"));
        auto badRows=witnesses;badRows[0].rows[0].regionEndSeconds=std::numeric_limits<double>::quiet_NaN();
        std::vector<juce::String> unchangedTexts{"unchanged"};
        check("public_writer_and_aggregate_keep_bad_rows_gate",!Otto::encodeWitnesses(badRows,unchangedTexts,error,4)&&unchangedTexts==std::vector<juce::String>{"unchanged"});
        const auto size=json.getNumBytesAsUTF8();size_t oldTotal=NativeDatasetAnnotation::maxTotalBytes-size+1,newTotal=oldTotal;
        juce::var untouched=NativeDatasetAnnotation::object();const auto* sentinel=untouched.getDynamicObject();
        const bool oldReject=!NativeDatasetAnnotation::validate(witnesses[0].sourceAnnotation,"hachi.ds-source.v1",oldTotal,error);
        const bool receiptReject=!NativeDatasetAnnotation::decodeValidatedBase64(NativeDatasetAnnotation::base64(json),"hachi.ds-source.v1",untouched,newTotal,error);
        check("parsed_receipt_preserves_exact_total_metadata_budget_rejection",oldReject&&receiptReject&&oldTotal==newTotal&&untouched.getDynamicObject()==sentinel);
    }
    const auto frozen=freeze(loaded);
    if(frozen&&loadedBridge&&!loadedBridge->rows.empty())
    {
        const auto bridgeId=loadedBridge->id,rowId=loadedBridge->rows[0].materialRegionId;
        Views::ValidationSession validation(frozen);bool repeated=true;
        for(int i=0;i<8;++i)repeated&=validation.validateFullConsonantBridge(bridgeId,rowId,error);
        const auto stats=validation.statistics();
        check("session_keeps_every_fullC_check_but_signs_and_parses_variant_only_once",repeated&&stats.fullConsonantChecks==8
            &&stats.generatedSignatureChecks==1&&stats.variantParses==1&&stats.inventoryParses==1
            &&validation.manifestSHA256()==juce::SHA256(frozen->fingerprint).toHexString());
        check("single_wrapper_and_session_share_identical_fullC_authority",Views::validateFullConsonantBridge(*loadedBridge,rowId,loaded.sourceProvenance,error));
        auto editedSnapshot=loaded;
        for(auto& a:editedSnapshot.audio)if(a.id==bridgeId)a.rows[0].name="edited after previous operation";
        const auto editedFrozen=freeze(editedSnapshot);bool editedRejected=false;
        if(editedFrozen){Views::ValidationSession next(editedFrozen);editedRejected=!next.validateFullConsonantBridge(bridgeId,rowId,error);}
        check("new_operation_never_trusts_previous_session_for_edited_same_variant_ID",editedRejected);
        auto unsignedSnapshot=loaded;
        for(auto& a:unsignedSnapshot.audio)if(a.id==bridgeId){a.sourceAnnotation=a.sourceAnnotation.clone();a.sourceAnnotation.getDynamicObject()->removeProperty("generatedViewSHA");}
        const auto unsignedFrozen=freeze(unsignedSnapshot);bool unsignedRejected=false;
        if(unsignedFrozen){Views::ValidationSession next(unsignedFrozen);unsignedRejected=!next.validateFullConsonantBridge(bridgeId,rowId,error);}
        check("session_still_rejects_unsigned_variant",unsignedRejected);
        auto wrongGeometry=loaded;bool resigned=false;
        for(auto& a:wrongGeometry.audio)if(a.id==bridgeId)
        {
            a.sourceAnnotation=a.sourceAnnotation.clone();auto rows=a.sourceAnnotation.getProperty("viewRows",{});
            rows.getArray()->getReference(0).getDynamicObject()->setProperty("consonantStart",.13);
            Otto::Audio witness=a;witness.analysisCache.clear();witness.sourceAnnotation=witness.sourceAnnotation.clone();
            witness.sourceAnnotation.getDynamicObject()->removeProperty("generatedViewSHA");Otto::Document one;one.audio.push_back(std::move(witness));juce::String signedBytes;
            resigned=Otto::encode(one,signedBytes,error);
            if(resigned)a.sourceAnnotation.getDynamicObject()->setProperty("generatedViewSHA",juce::SHA256(signedBytes.toRawUTF8(),signedBytes.getNumBytesAsUTF8()).toHexString());
        }
        const auto wrongFrozen=freeze(wrongGeometry);bool geometryRejected=false;
        if(wrongFrozen&&resigned){Views::ValidationSession next(wrongFrozen);geometryRejected=next.validateGeneratedView(bridgeId,error)
            &&!next.validateFullConsonantBridge(bridgeId,rowId,error)&&error.contains("every original C sample");}
        check("valid_signature_never_relaxes_exact_raw_phone_fullC_geometry",geometryRejected);
        const auto clusterFrozen=freeze(clusters.document);bool clusterChecked=false;
        if(clusterFrozen)
        {
            Views::ValidationSession next(clusterFrozen);
            for(const auto& a:clusterFrozen->audio)if(a.sourceAnnotation.getProperty("viewKind",{}).toString()=="bridge"&&!a.rows.empty())
                clusterChecked=next.validateFullConsonantBridge(a.id,a.rows[0].materialRegionId,error);
        }
        check("session_preserves_complete_multi_phone_C_cluster_check",clusterChecked);
    }
    else check("session_requires_actual_frozen_fixture",false);
    check("published_plan_cannot_add_views",  !Views::append(projected, options, report, error));
    return finish();
}
}
