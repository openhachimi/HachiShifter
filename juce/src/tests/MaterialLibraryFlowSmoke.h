#pragma once
#include "../AssetManagerComponent.h"
#include "../MaterialRecordingAnalysis.h"
#include "../backend/OtoAudioAnalysis.h"
#include "../OttoMaterialIO.h"
#include <iostream>

namespace hachi
{
inline bool runMaterialLibraryFlowSmoke(const juce::File& output, const juce::File& original)
{
    const auto check = [](const char* name, bool ok) {
        std::cout << name << "=" << ok << std::endl;
        return ok;
    };
    const auto library = output.getChildFile("library");
    const auto audio = library.getChildFile("nested").getChildFile(original.getFileName());
    if (!original.existsAsFile() || audio.getParentDirectory().createDirectory().failed()) return false;
    if (!audio.existsAsFile() && !original.copyFileTo(audio)) return false;
    const auto source = MaterialSourceAnalysisCache::sourceSignature(audio);
    if (!check("same_recording", source.isNotEmpty() && source == MaterialSourceAnalysisCache::sourceSignature(original))) return false;

    const auto manifest = library.getChildFile("otto.ini");
    if (!manifest.existsAsFile())
    {
        SampleRegionSetting row;
        row.materialAudioId = "sample";
        row.materialRegionId = "manual";
        row.name = "manual-pitch-test";
        row.regionStartSeconds = 0.01;
        row.alignmentSeconds = 0.02;
        row.regionEndSeconds = 0.1;
        OttoMaterialIO::Document doc;
        doc.audio.push_back({ "sample", audio.getRelativePathFrom(library).replaceCharacter('\\','/'), { row } });
        juce::String error;
        if (!check("fixture_annotation", OttoMaterialIO::saveDocument(manifest, doc, error))) return false;
    }
    const auto annotation = manifest.loadFileAsString();
    juce::PropertiesFile::Options options;
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile settings(output.getChildFile("isolated-settings.xml"), options);
    const auto environment = backend::AnalysisService::configFromEnvironment();
    settings.setValue("algorithm.gamePath", environment.gameModelDirectory.getFullPathName());
    settings.setValue("algorithm.fcpePath", environment.fcpeModelPath.getFullPathName());
    settings.setValue("algorithm.gameModel", environment.gameModel);
    settings.setValue("algorithm.inference", 2);
    const auto config = backend::AnalysisService::configFromProperties(&settings);
    const auto signature = backend::AnalysisService::materialConfigSignature(config);
    if (!check("models_available", signature.isNotEmpty())) return false;
    const auto wait = [](auto ready) {
        const auto until = juce::Time::getMillisecondCounterHiRes() + 150000;
        while (!ready() && juce::Time::getMillisecondCounterHiRes() < until) juce::Thread::sleep(30);
        return ready();
    };
    backend::AnalysisResult before;
    const auto existed = MaterialSourceAnalysisCache::load(library, source, signature, before);
    std::cout << "present_on_process_start=" << existed << std::endl;
    I18n strings;
    {
        AssetManagerComponent manager(strings, settings);
        juce::String error;
        if (!check("register_real_library", manager.registerMaterialRoot(library, error)
            && manager.analysisRootForAudio(audio) == library)) return false;
        if (!check("registration_prepares_cache", wait([&] { return MaterialSourceAnalysisCache::load(library, source, signature, before); }))) return false;
    }
    juce::String error;
    bool hit = false;
    const auto result = MaterialRecordingAnalysis::analyse(MaterialRecordingAnalysis::libraryFor(audio), audio, config, error, {}, &hit);
    if (!check("new_project_reuses_boundaries_and_full_pitch", hit && error.isEmpty() && result.gameCompleted
        && result.notes.size() == before.notes.size() && result.sourcePitch && before.sourcePitch
        && result.sourcePitch->size() == before.sourcePitch->size() && !result.sourcePitch->empty())) return false;
    if (!check("imports_get_fresh_note_ids", result.notes.empty() || result.notes.front().id != before.notes.front().id)) return false;
    auto preview = backend::OtoAudioAnalysis::request(audio, config, library);
    if (!check("annotation_editor_ready", wait([&] { auto status = preview->snapshot(); return status && status->complete; }))) return false;
    const auto viewed = preview->snapshot();
    if (!check("preview_uses_full_fcpe", viewed->pitchBackend == "FCPE" && viewed->pitch.size() == result.sourcePitch->size())) return false;
    for (size_t i=0; i<viewed->pitch.size(); ++i)
    {
        const auto& f = viewed->pitch[i];
        const auto& ref = (*result.sourcePitch)[i];
        if (f.timeSeconds != ref.sourceSeconds || f.midi != ref.midi || f.voiced != ref.voiced) return false;
    }
    ProjectModel project;
    project.resetDocument(ProjectData{});
    const auto track = project.addTrack("Material track", true);
    std::vector<SampleRegionSetting> rows;
    if (!check("open_manual_annotations", OttoMaterialIO::loadAudio(manifest, audio, rows, error, nullptr, "sample"))) return false;
    const auto clipId = project.addMaterialPronunciations(audio, rows, { "manual" }, 1.0, track, error);
    if (!check("selected_pronunciation_imported", clipId.isNotEmpty())) return false;
    const auto imported = project.snapshot().tracks.front().clips.front();
    project.setClipAudioAnalysis(clipId, result.notes, imported, result.sourcePitch);
    project.setNativeTrimSourceAnalysis(audio, result.notes, source, result.sourcePitch);
    const auto measured = project.snapshot().tracks.front().clips.front();
    if (!check("selected_pronunciation_keeps_full_recording_and_authored_bounds",
        measured.nativeSourcePitch && measured.nativeSourcePitch->size() == result.sourcePitch->size()
        && measured.nativeSourcePitchComplete && measured.notes.size() == 1 && measured.notes[0].id == imported.notes[0].id
        && measured.notes[0].materialRegionId == "manual" && measured.notes[0].materialAudioId == "sample"
        && measured.notes[0].label == imported.notes[0].label && measured.notes[0].durationSeconds == imported.notes[0].durationSeconds)) return false;
    std::cout << "game_notes=" << result.notes.size() << " fcpe_frames=" << result.sourcePitch->size()
              << " voiced_frames=" << std::count_if(result.sourcePitch->begin(), result.sourcePitch->end(),
                    [](const auto& frame) { return frame.voiced; }) << std::endl;
    const auto equalPitch = [](NativeSourcePitchReference a, NativeSourcePitchReference b)
    {
        return a && b && a->size() == b->size() && std::equal(a->begin(), a->end(), b->begin(),
            [](const auto& x, const auto& y) { return x.sourceSeconds == y.sourceSeconds
                && x.midi == y.midi && x.withoutVibratoMidi == y.withoutVibratoMidi && x.voiced == y.voiced; });
    };
    const auto sameRegions = [](const ClipData& a, const ClipData& b)
    {
        return a.notes.size() == b.notes.size() && std::equal(a.notes.begin(), a.notes.end(), b.notes.begin(),
            [](const auto& x, const auto& y) { return std::abs(x.startSeconds - y.startSeconds) < 1.e-9
                && std::abs(x.durationSeconds - y.durationSeconds) < 1.e-9 && x.nativeUnpitched == y.nativeUnpitched
                && x.materialRegionId == y.materialRegionId && x.label == y.label; });
    };
    const auto plain = library.getChildFile("unannotated").getChildFile(audio.getFileName());
    if (plain.getParentDirectory().createDirectory().failed() || (!plain.existsAsFile() && !audio.copyFileTo(plain))) return false;
    const auto addFullRecording = [&](ProjectModel& owner, const juce::String& target, ClipData& clip)
    {
        bool usedCache = false;
        auto analysis = MaterialRecordingAnalysis::analyse(MaterialRecordingAnalysis::libraryFor(plain),
            plain, config, error, {}, &usedCache);
        if (!usedCache || error.isNotEmpty() || !equalPitch(analysis.sourcePitch, result.sourcePitch)) return false;
        const auto id = owner.addAudioFile(plain, viewed->durationSeconds, 2.0, target);
        if (id.isEmpty() || !owner.setClipAudioAnalysis(id, analysis.notes, {}, analysis.sourcePitch)) return false;
        const auto data = owner.snapshot();
        for (const auto& t : data.tracks) for (const auto& c : t.clips)
            if (c.id == id) { clip = c; return c.nativeSourcePitchComplete && equalPitch(c.nativeSourcePitch, result.sourcePitch); }
        return false;
    };
    ClipData full;
    if (!check("first_project_imports_complete_cached_recording", addFullRecording(project, track, full))) return false;
    const auto hjpx = output.getChildFile("material-roundtrip.hjpx");
    ProjectModel reopened;
    if (!check("save_and_open_hjpx", project.save(hjpx, error) && reopened.load(hjpx, error))) return false;
    const auto reopenedProject = reopened.snapshot();
    if (reopenedProject.tracks.size() != 1 || reopenedProject.tracks.front().clips.size() != 2) return false;
    const auto& clips = reopenedProject.tracks.front().clips;
    for (const auto& c : clips)
    {
        const auto& expected = c.id == full.id ? full : measured;
        if (!check("reopened_hjpx_keeps_game_bounds_and_full_fcpe",
            c.nativeSourcePitchComplete && sameRegions(c, expected) && equalPitch(c.nativeSourcePitch, result.sourcePitch))) return false;
    }
    ProjectModel second;
    second.resetDocument(ProjectData{});
    ClipData secondClip;
    if (!check("independent_project_imports_identical_game_bounds_and_fcpe",
        addFullRecording(second, second.addTrack("Second score", true), secondClip) && sameRegions(secondClip, full)
        && equalPitch(full.nativeSourcePitch, secondClip.nativeSourcePitch))) return false;
    return check("manual_annotations_preserved", manifest.loadFileAsString() == annotation);
}
}
