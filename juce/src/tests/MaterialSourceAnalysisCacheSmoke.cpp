#include "MaterialSourceAnalysisCacheSmoke.h"
#include "../MaterialSourceAnalysisCache.h"
#include <juce_cryptography/juce_cryptography.h>
#include <future>
#include <iostream>

namespace hachi
{
bool runMaterialSourceAnalysisCacheSmoke(const juce::File& output)
{
    namespace cache = MaterialSourceAnalysisCache;
    const auto root = output.getChildFile("cache-" + juce::Uuid().toString());
    if (!root.createDirectory()) return false;
    const auto audio = root.getChildFile("source.wav");
    const auto alias = root.getChildFile("aliased.wav");
    const auto annotations = root.getChildFile("otto.ini");
    if (!audio.replaceWithData("recording-1", 11) || !audio.copyFileTo(alias)
        || !annotations.replaceWithText("[otto]\nversion=1\nunit=ms\n")) return false;
    const auto originalAnnotations = juce::SHA256(annotations);
    const auto source = cache::sourceSignature(audio);
    const auto config = juce::SHA256("model-and-config-a", 18).toHexString();
    const auto newerConfig = juce::SHA256("model-and-config-b", 18).toHexString();
    const auto directory = root.getChildFile(".hachi-analysis");
    const auto recordName = [](const juce::String& pcm, const juce::String& model) {
        return juce::SHA256((pcm + model).toUTF8()).toHexString() + ".game-fcpe";
    };
    const auto file = directory.getChildFile(recordName(source, config));
    backend::AnalysisResult original;
    original.status.activeBackend = "GAME+FCPE";
    original.status.gameModel = "small";
    original.status.activeInference = "cpu";
    original.status.requestedInference = "auto";
    original.warning = "producer warning";
    original.sourcePitch = std::make_shared<const std::vector<NativeSourcePitchPoint>>(
        std::vector<NativeSourcePitchPoint>{{.005,0,0,false},{.015,60.125f,60.5f,true},
            {.025,0,0,false},{.035,63.25f,62.5f,true},{.045,0,0,false}});
    auto& n = original.notes.emplace_back();
    n.id = "original-project-id"; n.startSeconds = .01; n.durationSeconds = .02;
    n.consonantSeconds = .005; n.midiNote = 61.25f; n.sourceMidiCenter = 60.125f;
    n.sourcePitchMeasured = true; n.breath = .6f;
    n.sibilantMarkers = {.005};
    n.contour = {{0,0,0,false},{.005,12,18,true},{.02,0,0,false}};
    juce::String error;
    backend::AnalysisResult read;
    bool ok = true;
    const auto check = [&](const char* name, bool value) {
        std::cout << "material_cache_" << name << "=" << value << std::endl;
        ok &= value;
    };
    check("legacy_library_miss", !cache::load(root, source, config, read) && !directory.exists());
    if (!cache::store(root, source, config, original, error) || !cache::load(root, source, config, read))
    { std::cout << error << std::endl; return false; }
    const auto firstId = read.notes.front().id;
    check("fresh_note_identity", firstId.isNotEmpty() && firstId != n.id);
    const auto& hit = read.notes.front();
    check("detected_note", hit.consonantSeconds == n.consonantSeconds && hit.durationSeconds == n.durationSeconds
        && hit.startSeconds == n.startSeconds && hit.sourceMidiCenter == n.sourceMidiCenter
        && hit.midiNote == n.midiNote && hit.breath == n.breath && hit.sibilantMarkers == n.sibilantMarkers
        && hit.sourcePitchMeasured && hit.contour.size() == n.contour.size()
        && hit.contour[1].timeSeconds == n.contour[1].timeSeconds
        && hit.contour[1].relativeCents == 12 && hit.contour[1].withoutVibratoCents == 18);
    check("full_reference_including_gaps_and_tail", read.sourcePitch && read.sourcePitch->size() == 5
        && !read.sourcePitch->at(0).voiced && read.sourcePitch->at(1).midi == 60.125f
        && !read.sourcePitch->at(2).voiced && read.sourcePitch->at(3).withoutVibratoMidi == 62.5f
        && read.sourcePitch->back().sourceSeconds == .045 && !read.sourcePitch->back().voiced);
    check("producer_status", read.gameCompleted && read.status.activeBackend == original.status.activeBackend
        && read.status.gameModel == original.status.gameModel && read.warning == original.warning);
    // Two imports may receive the very same result from a single worker.
    ProjectData song;
    auto& track = song.tracks.emplace_back();
    track.id = "track";
    ClipData first;
    first.id = "first";
    first.sourceFile = audio;
    first.durationSeconds = first.sourceDurationSeconds = .045;
    auto second = first;
    second.id = "second";
    second.startSeconds = .1;
    track.clips = { first, second };
    ProjectModel project;
    project.replace(std::move(song));
    const auto placement = [&](const ClipData& clip) {
        return project.setClipAudioAnalysis(clip.id, read.notes, clip, read.sourcePitch);
    };
    const auto pitched = [](const ClipData& clip) -> const NoteData* {
        for (const auto& note : clip.notes) if (!note.nativeUnpitched) return &note;
        return nullptr;
    };
    if (!placement(first) || !placement(second)) return false;
    const auto placements = project.snapshot();
    const auto* aNote = pitched(placements.tracks.front().clips.front());
    const auto* bNote = pitched(placements.tracks.front().clips.back());
    if (!aNote || !bNote) return false;
    project.setNoteLabel(bNote->id, "changed");
    const auto edited = project.snapshot();
    const auto* beforeEdit = pitched(edited.tracks.front().clips.front());
    const auto* afterEdit = pitched(edited.tracks.front().clips.back());
    check("shared_analysis_has_independently_editable_placements", aNote->id != bNote->id
        && beforeEdit && afterEdit && beforeEdit->label == aNote->label && afterEdit->label == "changed");
    check("alias_reuses_one_record", cache::load(root, cache::sourceSignature(alias), config, read)
        && read.notes.front().id != firstId && directory.getNumberOfChildFiles(juce::File::findFiles, "*.game-fcpe") == 1);
    const auto timestamp = audio.getLastModificationTime();
    if (!audio.replaceWithData("recording-2", 11) || !audio.setLastModificationTime(timestamp)) return false;
    const auto changed = cache::sourceSignature(audio);
    check("source_and_configuration_invalidation", changed != source && !cache::load(root, changed, config, read)
        && !cache::load(root, source, newerConfig, read) && cache::sourceSignature(alias) == source);
    auto silent = original;
    silent.gameCompleted = true; silent.notes.clear(); silent.status.activeBackend = "native-hq+FCPE";
    silent.sourcePitch = std::make_shared<const std::vector<NativeSourcePitchPoint>>(
        std::vector<NativeSourcePitchPoint>{{.005,0,0,false},{.015,0,0,false}});
    check("valid_unvoiced_completion", cache::store(root, changed, config, silent, error)
        && cache::load(root, changed, config, read) && read.notes.empty() && read.sourcePitch->size() == 2
        && !read.sourcePitch->front().voiced && read.gameCompleted && read.status.activeBackend == "native-hq+FCPE");
    silent.gameCompleted = false;
    check("failed_game_fallback_not_cached", !cache::store(root, changed, newerConfig, silent, error)
        && !cache::load(root, changed, newerConfig, read));
    juce::MemoryBlock bytes;
    if (!file.loadFileAsData(bytes) || bytes.getSize() <= 196) return false;
    auto altered = bytes;
    static_cast<char*>(altered.getData())[altered.getSize()-1] ^= 1;
    const auto before = read.sourcePitch;
    check("corruption_is_transactional_miss", file.replaceWithData(altered.getData(), altered.getSize())
        && !cache::load(root, source, config, read) && read.sourcePitch == before);
    auto write = [&](juce::String key) {
        juce::String issue;
        return cache::store(root, source, key, original, issue);
    };
    auto a = std::async(std::launch::async, write, config);
    auto b = std::async(std::launch::async, write, newerConfig);
    auto c = std::async(std::launch::async, write, config);
    const bool publishedA = a.get(), publishedB = b.get(), publishedC = c.get();
    check("concurrent_publication_and_repair", publishedA && publishedB && publishedC
        && cache::load(root, source, config, read) && cache::load(root, source, newerConfig, read)
        && directory.getNumberOfChildFiles(juce::File::findFiles, "*.game-fcpe") == 3);
    check("cached_result_cannot_be_relabelled", file.copyFileTo(directory.getChildFile(recordName(changed, newerConfig)))
        && !cache::load(root, changed, newerConfig, read));
    check("human_annotations_untouched", originalAnnotations == juce::SHA256(annotations));
    const auto factory = root.getChildFile("factory");
    check("unwritable_library_uses_user_cache", factory.createDirectory().wasOk()
        && factory.getChildFile(".hachi-analysis").replaceWithText("occupied")
        && cache::store(factory, source, config, original, error)
        && cache::load(factory, source, config, read) && read.sourcePitch->size() == 5
        && factory.getChildFile(".hachi-analysis").loadFileAsString() == "occupied");
    return ok;
}
}

