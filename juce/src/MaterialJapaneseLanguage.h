#pragma once
#include "JapaneseAutoAnnotation.h"
#include <set>
#include <map>
#include "backend/JapaneseNoteAsr.h"
#include <juce_cryptography/juce_cryptography.h>
#include "ProjectMaterialRegistrationFacts.h"

namespace hachi
{
namespace material_japanese {
struct LanguageResult
{
    OttoMaterialIO::Document doc;
    juce::File root,recording;
    juce::String sourceHash;
    juce::String error, warning;
    int named = 0, skipped = 0;
    bool changed = false;
};

inline LanguageResult prepareMaterialJapanese(const juce::File& root, const juce::File& recording,
    const juce::String& variant, const ProjectData& snapshot, const juce::File& models,
    const backend::AnnotationCancel& cancelled,
    const std::function<bool(const backend::AnnotationAudio&,backend::JapaneseAsrResult&,juce::String&)>& decode={})
{
    LanguageResult result;
    if(cancelled&&cancelled()){result.error="Cancelled";return result;}
    const auto manifest = root.getChildFile("otto.ini");
    if (!recording.existsAsFile() || !recording.isAChildOf(root))
    { result.error = "Recording is missing or outside its material folder"; return result; }
    if (!manifest.existsAsFile() && root.getChildFile("oto.ini").existsAsFile())
    { result.error = "Migrate this classic OTO folder to native OTTO first"; return result; }
    result.root=root;result.recording=recording;
    result.sourceHash=juce::SHA256(recording).toHexString();
    if (manifest.existsAsFile() && !OttoMaterialIO::loadDocument(manifest, result.doc, result.error)) return result;
    OttoMaterialIO::Audio* entry = nullptr;
    int recordingVariants = 0;
    for (auto& candidate : result.doc.audio)
    {
        if (root.getChildFile(candidate.relativePath) != recording) continue;
        ++recordingVariants;
        if (variant.isNotEmpty() && candidate.id != variant) continue;
        if (entry) { result.error = "Select one material registration"; return result; }
        entry = &candidate;
    }
    if (!entry && variant.isNotEmpty()) { result.error = "Selected material registration no longer exists"; return result; }
    if (!entry || (entry->rows.empty() && recordingVariants == 1))
    {
        std::vector<ProjectMaterialRegistration::Locator> owners;
        for (const auto& track : snapshot.tracks)
            if (trackShowsAllNativeRegions(track) && !track.accompaniment)
                for (const auto& clip : track.clips)
                {
                    if (clip.parts.empty() && clip.sourceFile == recording)
                        owners.push_back({track.id, clip.id, {}, {}});
                    for (const auto& part : clip.parts) if (part.sourceFile == recording)
                        owners.push_back({track.id, clip.id, part.id, {}});
                }
        std::vector<SampleRegionSetting> rows;
        if (!owners.empty())
        {
            const auto facts = ProjectMaterialRegistrationFacts::derive(snapshot,
                ProjectMaterialRegistrationFacts::Policy::ConfirmedCarriedPlacements, owners);
            if (!facts.ready) { result.error = facts.diagnostics.joinIntoString("\n"); return result; }
            std::set<std::pair<double,double>> ranges;
            for (const auto& group : facts.variants)
                for (const auto& fact : group.rows)
                    if (!fact.members.empty() && ranges.emplace(fact.annotation.regionStartSeconds, fact.annotation.regionEndSeconds).second)
                    {
                        SampleRegionSetting row;
                        row.name = "-";
                        row.regionStartSeconds = fact.annotation.regionStartSeconds;
                        row.regionEndSeconds = fact.annotation.regionEndSeconds;
                        row.alignmentSeconds = fact.annotation.alignmentSeconds;
                        row.fixedDurationSeconds = fact.annotation.fixedDurationSeconds;
                        row.pronunciationKind = fact.annotation.pronunciationKind;
                        row.role = fact.annotation.role;
                        rows.push_back(std::move(row));
                    }
        }
        if (!entry || !rows.empty())
        {
            const auto id = entry ? entry->id : juce::String{};
            if (!OttoMaterialIO::replaceAudio(result.doc, manifest, recording, rows, result.error, id)) return result;
            if (id.isEmpty()) entry = &result.doc.audio.back();
            else for (auto& item : result.doc.audio) if (item.id == id) entry = &item;
            result.changed = true;
        }
    }
    result.changed |= entry->originalLanguage != "ja";
    entry->originalLanguage = "ja";
    const auto isUnnamed = [](const SampleRegionSetting& row) {
        return row.name == "-" && row.additionalAliases.isEmpty() && row.pronunciationKind == PronunciationKind::normal
            && row.role != NativeSegmentRole::silence && row.role != NativeSegmentRole::breath
            && row.role != NativeSegmentRole::noise && row.role != NativeSegmentRole::transition;
    };
    if (std::none_of(entry->rows.begin(), entry->rows.end(), isUnnamed)) return result;
    const auto dictionary = models.getChildFile("tifa/japanese_dict_full.txt");
    if (!dictionary.existsAsFile() || !models.getChildFile("asr/model.onnx").existsAsFile()
        || !models.getChildFile("asr/phoneme_vocab.json").existsAsFile() || !models.getChildFile("asr/model.meta.json").existsAsFile())
    { result.warning = "materialLanguage.missing"; return result; }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(recording));
    if (!reader || reader->sampleRate <= 0) { result.error = "Cannot read source recording"; return result; }
    const auto dictionaryHash=juce::SHA256(dictionary).toHexString();
    backend::OrtExecutionConfig execution;
    execution.intraOpThreads = 4;
    std::map<std::pair<juce::int64,juce::int64>, juce::String> aliases;
    backend::JapaneseNoteAsr recognizer(models.getChildFile("asr"), execution);
    auto rows = entry->rows;
    for (auto& row : rows)
    {
        if (cancelled && cancelled()) { result.error = "Cancelled"; return result; }
        if (!isUnnamed(row)) continue;
        const auto first = std::llround(row.regionStartSeconds * reader->sampleRate);
        const auto last = std::llround(row.regionEndSeconds * reader->sampleRate);
        if (first < 0 || last > reader->lengthInSamples || last <= first || (last-first)/reader->sampleRate > 60.)
        { ++result.skipped; continue; }
        auto [it, inserted] = aliases.try_emplace({first, last});
        if (inserted)
        {
            backend::AnnotationAudio slice;
            if (!backend::AnnotationAudio::loadSlice(recording, first, last, slice, result.error, cancelled)) return result;
            if (slice.mono.getMagnitude(0, slice.mono.getNumSamples()) == 0.0f) { ++result.skipped; continue; }
            backend::JapaneseAsrResult raw;
            juce::String detail;
            if (decode?decode(slice,raw,detail):recognizer.transcribe(slice, raw, detail, cancelled))
            {
                JapaneseAutoAnnotation::PhoneSequence seq;
                if (JapaneseAutoAnnotation::phonemesToSyllables(raw.tokens, dictionary, seq, detail))
                {
                    juce::StringArray names;
                    for (const auto& syllable : seq.syllables) names.add(syllable.alias);
                    it->second = names.joinIntoString(" ");
                }
                else if (detail.containsIgnoreCase("dictionary is") || detail.containsIgnoreCase("dictionary row")
                    || detail.containsIgnoreCase("duplicate Japanese dictionary"))
                { result.error = detail; return result; }
            }
            else if (!detail.contains("No Japanese phonemes") && !detail.contains("unknown phone"))
            { result.error = detail; return result; }
        }
        if (it->second.isEmpty()) ++result.skipped;
        else { row.name = it->second; ++result.named; }
    }
    if (!recognizer.verify(result.error)) return result;
    if(cancelled&&cancelled()){result.error="Cancelled";return result;}
    if(dictionaryHash!=juce::SHA256(dictionary).toHexString()){result.error="Japanese dictionary changed during recognition";return result;}
    if (result.sourceHash != juce::SHA256(recording).toHexString())
    { result.error = "Recording changed during recognition"; return result; }
    if (result.named > 0) { entry->rows = std::move(rows); result.changed = true; }
    return result;
}

inline bool publish(LanguageResult& result,const juce::File& root,const juce::File& recording,
                    const backend::AnnotationCancel& cancelled,juce::String& error)
{
    error.clear();
    if(result.error.isNotEmpty()||!result.changed||result.sourceHash.isEmpty()||!recording.isAChildOf(root)
        ||result.root!=root||result.recording!=recording){
        error="No valid Japanese annotation preview";return false;
    }
    const auto manifest=root.getChildFile("otto.ini");
    if(!recording.existsAsFile()||juce::SHA256(recording).toHexString()!=result.sourceHash
       ||(!result.doc.existed&&root.getChildFile("oto.ini").existsAsFile())){
        error="Recording or material folder changed; preview again";return false;
    }
    if(cancelled&&cancelled()){error="Cancelled";return false;}
    if(!OttoMaterialIO::saveDocument(manifest,result.doc,error))return false;
    result.changed=false;return true;
}
}
}
