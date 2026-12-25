#pragma once
#include "../CommunityDatasetIO.h"
#include "../NativeDatasetAnnotation.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <cmath>
#include <iostream>

namespace hachi
{
// Synthetic only. Never opens an external dataset, invokes an analyser, or
// copies a recording. All fixtures and writes live in a fresh child of out.
inline bool runNativeDatasetLosslessSmoke(const juce::File& out)
{
    using IO = CommunityDatasetIO; using Otto = OttoMaterialIO;
    using namespace NativeDatasetAnnotation;
    const auto base = out.getChildFile("native-dataset-lossless-" + juce::Uuid().toString());
    if (base.createDirectory().failed()) return false;
    bool ok = true; int checks = 0; juce::String log, error;
    const auto check = [&](const char* name, bool pass) {
        ++checks; ok &= pass; log += juce::String(name) + "=" + (pass ? "PASS" : "FAIL") + "\n";
    };
    const auto finish = [&]() {
        std::cout << "native_dataset_lossless=" << ok << "|checks=" << checks << "|output=" << base.getFullPathName() << std::endl;
        if (!ok) std::cerr << log << error << std::endl;
        return base.getChildFile("verification.txt").replaceWithText(log, false, false, nullptr) && ok;
    };
    const auto writeBytes = [](const juce::File& file, const juce::String& text) {
        return file.getParentDirectory().createDirectory().wasOk()
            && file.replaceWithData(text.toRawUTF8(), text.getNumBytesAsUTF8());
    };
    const auto audioFixture = [](const juce::File& audio) {
        if (audio.getParentDirectory().createDirectory().failed()) return false;
        juce::AudioBuffer<float> pcm(1, 48000);
        for (int i = 0; i < pcm.getNumSamples(); ++i)
            pcm.setSample(0, i, (i >= 14400 && i < 21600) || i >= 26400 ? 0.f : .1f * float(std::sin(i * .03)));
        auto stream = audio.createOutputStream(); juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream ? wav.createWriterFor(stream.release(), 48000, 1, 16, {}, 0) : nullptr);
        return writer && writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples());
    };
    const auto first = base.getChildFile("wavs/one/take.wav"), second = base.getChildFile("wavs/two/take.wav");
    check("self_contained_same_stem_audio", audioFixture(first) && audioFixture(second));
    const auto csvFile = base.getChildFile("transcriptions.csv"), midiFile = base.getChildFile("transcriptions-midi.csv");
    const auto dictionaryFile = base.getChildFile("snapshot/dictionary.json");
    const juce::String header = "name,ph_seq,ph_dur,ph_num,note_seq,note_dur,note_slur,extra,word_text\r\n";
    const juce::String phoneColumns = "h a ch i cl m i SP EP GS AP a1,0.0500 5e-2 .050 0.050 0.000 0.050 0.050 0.05 0.05 0.05 0.05 0.050,1 3 2 1 1 1 1 1 1";
    const juce::String suffix = ",rest C4,0.1 0.45,0 1,\"quoted, \"\"field\"\"\nline\",ha chi mi\r\n";
    const auto originalCSV = juce::String::charToString(0xfeff) + header + "one/take," + phoneColumns + suffix + "two/take," + phoneColumns + suffix;
    const auto midiCSV = originalCSV.replace("rest C4", "rest 60");
    const juce::String dictText = R"JSON({
 "syllables":{"ha":["h","a"],"ha-alt":["h","a"],"chi":["ch","i"],"mi":["m","i"],"a1":["a1"]},
 "vowels":["a","i","a1"],"consonants":["h","ch","m"],"special":["AP","EP","GS","SP","cl"],
 "custom":{"a1":{"type":"vowel","voiced":true,"note":"not a normalization of a","registered_at":"2026-01-01T00:00:00Z"}},
 "extraDictionaryField":{"preserve":[1,true,"raw"]}
})JSON";
    check("raw_CSV_and_snapshot_fixtures", writeBytes(csvFile, originalCSV) && writeBytes(midiFile, midiCSV) && writeBytes(dictionaryFile, dictText));
    const auto originalAudioHash = juce::SHA256(first).toHexString();
    IO::Dataset dataset; IO::Dictionary dictionary; IO::Report report; IO::Options options; IO::Plan plan;
    options.confirmNucleusAsAlignmentAndConsonant = true; options.specials = IO::Specials::preserveDeclaredEvents;
    check("read_MIDI_with_verified_original_phones", IO::read(base, dataset, report) && dataset.sourceFiles.size() == 2
        && dataset.csv == midiFile && dataset.recordings.size() == 2);
    check("snapshot_shape_and_custom_preserved", IO::readDictionary(dictionaryFile, dictionary, report)
        && dictionary.rules.size() == 5 && dictionary.canonicalOrder && dictionary.json["custom"]["a1"]["voiced"].isBool());
    if (dataset.recordings.size() != 2 || dictionary.rules.size() != 5) return finish();
    check("raw_phone_duration_lexemes_and_note_slur", dataset.recordings[0].phones[1].durationText == "5e-2"
        && dataset.recordings[0].notes.size() == 2 && dataset.recordings[0].notes[1].slur == "1"
        && dataset.recordings[0].fields["note_seq"] == "rest 60"
        && dataset.recordings[0].extraFields["extra"] == "quoted, \"field\"\nline");
    std::vector<IO::Selection> automatic;
    check("pure_auto_canonical_alias_warning", IO::autoSelections(dataset, dictionary, options, automatic, report)
        && automatic.size() == 8 && automatic[0].alias == "ha" && automatic[0].additionalAliases.contains("ha-alt")
        && !report.warnings.isEmpty());
    auto alternateOptions = options; alternateOptions.primaryAliases["h a"] = "ha-alt";
    check("explicit_primary_beats_JSON_order", IO::autoSelections(dataset, dictionary, alternateOptions, automatic, report)
        && automatic.front().alias == "ha-alt");
    check("plan_uses_existing_atomic_authority", IO::planImport(dataset, dictionary, {}, options, plan, report)
        && plan.audio.size() == 2 && !plan.manifest.exists());
    if (!plan.ready || plan.document.audio.size() != 2) { log += report.errors.joinIntoString("\n"); return finish(); }
    auto& audio = plan.document.audio.front(); const auto sourceTruth = audio.sourceAnnotation.clone();
    const auto truthJSON = [&]() { juce::String text; serialize(sourceTruth, text, error); return text; }();
    const auto* rawPhones = sourceTruth["phones"].getArray();
    const auto* syllables = sourceTruth["syllables"].getArray();
    check("lossless_phones_order_duration_and_events", rawPhones && rawPhones->size() == 12
        && (*rawPhones)[1]["durationText"].toString() == "5e-2"
        && (*rawPhones)[4]["symbol"].toString() == "cl" && (*rawPhones)[4]["eventKind"].toString() == "geminate-closure"
        && (*rawPhones)[8]["symbol"].toString() == "EP" && (*rawPhones)[9]["eventKind"].toString() == "declared-special");
    check("word_notes_extras_all_string_fields", sourceTruth["fields"]["ph_num"].toString() == "1 3 2 1 1 1 1 1 1"
        && sourceTruth["fields"]["note_seq"].toString() == "rest 60" && sourceTruth["fields"]["note_slur"].toString() == "0 1"
        && sourceTruth["fields"]["word_text"].toString() == "ha chi mi" && sourceTruth["words"].getArray()->size() == 9
        && sourceTruth["notes"].getArray()->getReference(1)["slur"].toString() == "1");
    check("source_syllables_and_playback_zones_two_layers", syllables && syllables->size() == 4
        && (*syllables)[0]["rowId"].toString() == audio.rows[0].materialRegionId
        && (*syllables)[0]["nucleusOffset"] == juce::var(1)
        && audio.rows[0].segments.size() == 2 && !audio.rows[0].vowelSplitsExplicit
        && std::abs(audio.rows[0].alignmentSeconds - .05) < 1.e-12 && std::abs(audio.rows[0].fixedDurationSeconds - .05) < 1.e-12);
    check("ordinary_adjacent_link_and_zero_length_cl_barrier", audio.rows.size() == 6
        && audio.rows[0].connectedNextRegionId == audio.rows[1].materialRegionId
        && audio.rows[1].connectedNextRegionId.isEmpty() && audio.rows[2].connectedNextRegionId.isEmpty());
    check("same_alias_source_identity_not_stem", plan.audio[0].rows[0].name == plan.audio[1].rows[0].name
        && plan.audio[0].audioId != plan.audio[1].audioId && plan.audio[0].rows[0].materialRegionId != plan.audio[1].rows[0].materialRegionId
        && audio.sourceAnnotation["recording"].toString() == "wavs/one/take.wav" && audio.sourceAnnotation["audioSHA"].toString() == originalAudioHash);
    const auto provenance = plan.document.sourceProvenance;
    bool exactBytes = provenance["csvFiles"].getArray() && provenance["csvFiles"].getArray()->size() == 2;
    for (int i = 0; exactBytes && i < 2; ++i)
    {
        const auto& stored = provenance["csvFiles"].getArray()->getReference(i); juce::MemoryOutputStream restored;
        exactBytes &= juce::Base64::convertFromBase64(restored, stored["base64"].toString())
            && restored.getMemoryBlock() == dataset.sourceFiles[static_cast<size_t>(i)].bytes
            && stored["sha256"].toString() == juce::SHA256(restored.getMemoryBlock()).toHexString();
    }
    juce::MemoryOutputStream restoredDictionary;
    check("original_CSV_bytes_base64_once_and_dictionary_bytes", exactBytes
        && juce::Base64::convertFromBase64(restoredDictionary, provenance["dictionary"]["base64"].toString())
        && restoredDictionary.getMemoryBlock() == dictionary.rawBytes
        && provenance["dictionary"]["json"]["extraDictionaryField"].getDynamicObject());
    juce::String encoded; Otto::Document roundtrip;
    check("v2_encode_decode", Otto::encode(plan.document, encoded, error) && encoded.contains("version=2\n")
        && Otto::decode(encoded, roundtrip, error) && roundtrip.audio.size() == 2);
    juce::String roundtripTruth;
    check("v2_source_annotation_roundtrip_exact", !roundtrip.audio.empty()
        && serialize(roundtrip.audio.front().sourceAnnotation, roundtripTruth, error) && roundtripTruth == truthJSON);
    check("publish_without_recording_copy", IO::publish(plan, report) && juce::SHA256(first).toHexString() == originalAudioHash
        && base.findChildFiles(juce::File::findFiles, true, "*.wav").size() == 2);
    if (!plan.published) return finish();
    IO::Plan reimport; options.replacePreviouslyImportedAudio = true;
    check("reimport_stable_and_single_publish_only", !IO::publish(plan, report)
        && IO::planImport(dataset, dictionary, {}, options, reimport, report)
        && reimport.audio[0].audioId == plan.audio[0].audioId
        && reimport.audio[0].rows[0].materialRegionId == plan.audio[0].rows[0].materialRegionId);
    Otto::Document document;
    check("load_v2_document", Otto::loadDocument(plan.manifest, document, error));
    if (document.audio.empty()) return finish();
    auto rows = document.audio[0].rows; rows[0].name = "edited canonical alias";
    check("replaceAudio_preserves_source_truth", Otto::replaceAudio(document, plan.manifest, first, rows, error, audio.id)
        && serialize(document.audio[0].sourceAnnotation, roundtripTruth, error) && roundtripTruth == truthJSON
        && Otto::saveDocument(plan.manifest, document, error));
    check("stale_plan_conflict_protection", !IO::publish(reimport, report));
    juce::String fingerprint; std::vector<SampleRegionSetting> loadedRows;
    check("saveAudio_preserves_source_truth", Otto::loadAudio(plan.manifest, first, loadedRows, error, &fingerprint, audio.id)
        && Otto::saveAudio(plan.manifest, first, loadedRows, error, fingerprint, audio.id)
        && Otto::loadDocument(plan.manifest, document, error)
        && serialize(document.audio[0].sourceAnnotation, roundtripTruth, error) && roundtripTruth == truthJSON);
    auto unknown = dataset; unknown.recordings[0].phones[0].symbol = "UNKNOWN";
    automatic = {{"sentinel", "unchanged", 0, 1, 0, {}}};
    check("unknown_phone_gap_no_invention_transactional", !IO::autoSelections(unknown, dictionary, options, automatic, report)
        && automatic.size() == 1 && automatic[0].alias == "unchanged" && report.errors.joinIntoString(" ").contains("UNKNOWN"));
    auto ambiguous = dictionary; ambiguous.rules.push_back({"h", {"h"}, 0}); ambiguous.rules.push_back({"a", {"a"}, 0});
    check("not_blind_longest_segmentation", !IO::autoSelections(dataset, ambiguous, options, automatic, report));
    auto explicitOptions = options; explicitOptions.autoSelectPronunciations = false;
    check("explicit_selections_win_and_ph_num_not_groups", IO::autoSelections(dataset, dictionary, options, automatic, report)
        && IO::planImport(dataset, ambiguous, automatic, explicitOptions, reimport, report));
    auto filteredOptions = options; filteredOptions.excludedRecordingNames.add("two/take");
    auto filteredDataset = dataset; filteredDataset.recordings[1].audioFingerprint = "excluded-WAV-is-not-a-publication-input";
    check("file_exclusion_keeps_whole_CSV_truth", IO::autoSelections(filteredDataset, dictionary, filteredOptions, automatic, report)
        && automatic.size() == 4 && IO::planImport(filteredDataset, dictionary, {}, filteredOptions, reimport, report)
        && reimport.audio.size() == 1 && reimport.dataset.recordings.size() == 2
        && reimport.document.sourceProvenance["csvFiles"].getArray()->size() == 2);
    filteredOptions.excludedRecordingNames.add("one/take"); IO::Plan noSelection;
    check("all_files_excluded_is_not_ready", !IO::planImport(dataset, dictionary, {}, filteredOptions, noSelection, report)
        && !noSelection.ready && !IO::autoSelections(dataset, dictionary, filteredOptions, automatic, report));
    const auto multiFile = base.getChildFile("multi.json"); IO::Dictionary multi;
    check("explicit_multi_phone_dictionary_nucleus", writeBytes(multiFile,
        "{\"syllables\":{\"hai\":{\"phones\":[\"h\",\"a\",\"i\"],\"nucleusOffset\":1}},\"vowels\":[\"a\",\"i\"],\"consonants\":[\"h\"],\"special\":[],\"custom\":{}}")
        && IO::readDictionary(multiFile, multi, report) && multi.rules[0].phones.size() == 3 && multi.rules[0].nucleusOffset == 1);
    const auto badDictionary = base.getChildFile("bad.json"); IO::Dictionary unchanged = dictionary;
    check("duplicate_JSON_keys_rejected_transactionally", writeBytes(badDictionary, "{\"syllables\":{},\"syllables\":{}}")
        && !IO::readDictionary(badDictionary, unchanged, report) && unchanged.fingerprint == dictionary.fingerprint);
    auto badMidi = midiCSV.replace("5e-2", "0.050");
    check("MIDI_raw_phone_column_mismatch_rejected", writeBytes(midiFile, badMidi) && !IO::read(base, unknown, report)
        && unknown.recordings[0].phones[0].symbol == "UNKNOWN" && writeBytes(midiFile, midiCSV));
    Otto::Document sentinel; sentinel.audio = document.audio;
    const auto beforeId = sentinel.audio[0].id;
    const auto validHeader = juce::String("[otto]\nversion=2\nunit=ms\n");
    const auto metadataLine = "@dataset=" + base64("{\"schema\":\"hachi.ds-provenance.v1\"}") + "\n";
    check("duplicate_reserved_metadata_rejected", !Otto::decode(validHeader + metadataLine + metadataLine, sentinel, error)
        && sentinel.audio[0].id == beforeId);
    check("duplicate_escaped_JSON_key_rejected", !Otto::decode(validHeader + "@dataset="
        + base64("{\"schema\":\"hachi.ds-provenance.v1\",\"sch\\u0065ma\":\"hachi.ds-provenance.v1\"}") + "\n", sentinel, error));
    check("metadata_wrong_version_rejected", !Otto::decode(validHeader.replace("version=2", "version=1") + metadataLine, sentinel, error)
        && !Otto::decode(validHeader.replace("version=2", "version=3"), sentinel, error));
    check("metadata_wrong_schema_rejected", !Otto::decode(validHeader + "@dataset=" + base64("{\"schema\":\"hachi.ds-provenance.v99\"}") + "\n", sentinel, error));
    juce::var strict;
    check("bounded_JSON_depth_and_trailing_content", !parseObject("{\"x\":1} garbage", strict, error)
        && !parseObject(juce::String::repeatedString("{\"x\":", 40) + "0" + juce::String::repeatedString("}", 40), strict, error)
        && !parseObject("{\"x\":1}", strict, error, 4));
    auto cycle = object(); put(cycle, "schema", "hachi.ds-source.v1"); put(cycle, "self", cycle);
    check("in_memory_metadata_recursion_bounded", !serialize(cycle, roundtripTruth, error));
    cycle.getDynamicObject()->removeProperty("self"); // release deliberately cyclic test value
    const juce::String v1 = "[otto]\nversion=1\nunit=ms\n\n[a:legacy.wav]\np=ka|0,500|100,100,0|C:100,V:500\n";
    Otto::Document legacy; juce::String legacyEncoded;
    check("legacy_v1_no_metadata_unchanged", Otto::decode(v1, legacy, error) && legacy.sourceProvenance.isVoid()
        && legacy.audio[0].sourceAnnotation.isVoid() && Otto::encode(legacy, legacyEncoded, error) && legacyEncoded == v1);
    check("all_audio_bytes_unchanged", juce::SHA256(first).toHexString() == originalAudioHash);
    return finish();
}
}
