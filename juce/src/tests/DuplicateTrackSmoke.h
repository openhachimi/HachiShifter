#pragma once
#include "../ClipParts.h"

namespace hachi
{
inline bool MainComponent::diagnosticDuplicateTrack(const juce::File& folder)
{
    if (folder.createDirectory().failed()) return false;
    stopTimer();
    bool ok = true;
    const auto check = [&](const char* name, bool pass)
    {
        std::cout << name << '=' << pass << std::endl;
        ok &= pass;
        return pass;
    };
    const auto wave = folder.getChildFile("take.wav");
    {
        juce::AudioBuffer<float> signal(1, 24000);
        for (int i = 0; i < signal.getNumSamples(); ++i)
            signal.setSample(0, i, .22f * static_cast<float>(std::sin(i * .058)));
        auto stream = wave.createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed()) return false;
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.release(), 48000, 1, 24, {}, 0));
        if (!check("source_wave", writer && writer->writeFromAudioSampleBuffer(signal, 0, signal.getNumSamples()))) return false;
    }
    juce::String error;
    TrackData native;
    native.id = "lead"; native.name = juce::String::fromUTF8("主唱"); native.trackType = TrackType::hachi;
    native.selectPitchAlgorithm(PitchAlgorithm::wcsK1); native.normalizeVolume = true;
    native.allowNativeAudioOverlap = true; native.smoothOverlaps = true;
    native.mergeContiguousSource = true; native.renderOrder = RenderOrder::stretchSpliceThenPitch;
    native.volume = .73f; native.pan = -.29f;
    native.muted = true; native.solo = true; native.soloOverridesMute = true;
    native.outputEngine = UtauOutputEngine::resampler;
    native.outputResampler = folder.getChildFile("my-engine.exe");
    ClipData clip;
    clip.id = "phrase"; clip.durationSeconds = .46; clip.nativeAudioLinked = true;
    clip.gainEnvelope = {{0,-4}, {.36,1}}; clip.gain = .8f;
    for (int i = 0; i < 3; ++i)
    {
        const auto index = juce::String(i);
        ClipData part; part.id = "source-" + index; part.sourceFile = wave;
        part.startSeconds = i * .15; part.sourceOffsetSeconds = i * .12;
        part.sourceDurationSeconds = part.durationSeconds = .16;
        part.sourceTimeMap = {{0,0},{.11,.08},{.16,.16}};
        part.gainEnvelope = {{0,-2},{.16,-5}};
        part.materialSourceUsageGroupId = "use-17";
        part.nativeSourcePitch = std::make_shared<const std::vector<NativeSourcePitchPoint>>(
            std::vector<NativeSourcePitchPoint>{{0,60,60,true},{.1,62,61,true}});
        part.nativeSourcePitchComplete = true;
        clip.parts.push_back(part);
        NoteData n;
        n.id = "syllable-" + index; n.clipPartId = part.id; n.label = i == 1 ? "VC" : "a";
        n.startSeconds = part.startSeconds; n.durationSeconds = .15; n.midiNote = 61.0f + i;
        n.materialAudioId = "external-recording"; n.materialRegionId = "external-region-" + index;
        n.materialAdditionalAliases.add("ka");
        n.nativeWcsKernel = PitchAlgorithm::wcsK2; n.nativeWcsFlags = "MB35";
        n.nativeWcsCurveEnabled = true; n.utauFlagCurves = {{"MB",{{0,10},{.1,42}}}};
        n.vibratoEnabled = true; n.vibratoDepthCents = 72; n.vibratoReferenceDurationSeconds = .45;
        n.vibratoTimeOffsetSeconds = part.startSeconds;
        n.contour = {{0,18,15,true},{.13,-8,-12,true}};
        n.pitchControlPoints = {{0,n.midiNote},{.13,n.midiNote + .3f,PitchCurveShape::customBezier}};
        n.amplitudeEnvelope = {{0,-17},{.03,2},{.14,-8}};
        clip.notes.push_back(n);
    }
    auto& first = clip.notes[0]; auto& middle = clip.notes[1]; auto& last = clip.notes[2];
    first.materialConnectedNextRegionId = last.materialRegionId;
    first.originallySoftNextNoteId = middle.id; middle.originallySoftPreviousNoteId = first.id;
    middle.melodyneVowelNoteId = last.id;
    middle.materialBridgeLeft = first.id; middle.materialBridgeRight = last.id;
    native.clips.push_back(clip);
    native.nativeVirtualGroups = {{"group", {first.id, middle.id, last.id}, true}};
    const auto sources = expandedClipParts(clip);
    native.nativeCrossfades = {{sources[0].id, sources[1].id, true, false, true, .68, .24}};
    NativeConnection join; join.id = "seam"; join.leftNoteId = first.id; join.rightNoteId = middle.id;
    join.boundarySeconds = .15; join.pitchCurve = {{.14,61},{.17,62.4f}}; join.amplitudeCurve = {{.14,-9},{.17,-2}};
    ProjectData data; data.name = "duplicate"; data.tracks = {native}; data.nativeConnections = {join};
    data.trackEditorViews[native.id] = {172,1.7,.28,85};
    ProjectModel model;
    model.resetDocument(data);
    const auto revision = model.revisionNumber();
    check("unknown_track_leaves_history_untouched", model.duplicateTrack("gone").isEmpty() && !model.canUndo());
    const auto duplicate = model.duplicateTrack(native.id);
    auto pair = model.snapshot();
    if (!check("one_edit_adds_adjacent_copy", model.revisionNumber() == revision + 1 && duplicate.isNotEmpty()
        && pair.tracks.size() == 2 && pair.tracks[0].id == native.id && pair.tracks[1].id == duplicate)) return false;
    const auto& copy = pair.tracks[1];
    if (!check("copied_topology", copy.clips.size() == 1 && copy.clips[0].notes.size() == 3
        && copy.clips[0].parts.size() == 3 && copy.nativeVirtualGroups.size() == 1
        && copy.nativeCrossfades.size() == 1 && pair.nativeConnections.size() == 2)) return false;
    const auto& c = copy.clips.front();
    const auto& notes = c.notes;
    const auto& group = copy.nativeVirtualGroups[0];
    std::map<juce::String,juce::String> toOriginal;
    std::set<juce::String> sourceIds {native.id,clip.id,"group","seam","use-17"};
    for (size_t i=0; i < notes.size(); ++i) { sourceIds.insert(clip.notes[i].id); sourceIds.insert(clip.parts[i].id); }
    const auto recordId = [&](const juce::String& fresh, const juce::String& old)
    { return fresh.isNotEmpty() && !sourceIds.count(fresh) && toOriginal.emplace(fresh,old).second; };
    bool distinct = recordId(copy.id,native.id) && recordId(c.id,clip.id) && recordId(group.id,"group")
        && recordId(pair.nativeConnections.back().id,join.id) && recordId(c.parts[0].materialSourceUsageGroupId,"use-17");
    const auto newSources = expandedClipParts(c);
    for (size_t i = 0; i < notes.size(); ++i)
    {
        distinct &= recordId(notes[i].id,clip.notes[i].id) && recordId(c.parts[i].id,clip.parts[i].id);
        toOriginal.emplace(newSources[i].id,sources[i].id);
        check("correct_recording_and_part", notes[i].clipPartId == c.parts[i].id
            && c.parts[i].sourceFile == wave && c.parts[i].materialSourceUsageGroupId == c.parts[0].materialSourceUsageGroupId
            && notes[i].materialAudioId == clip.notes[i].materialAudioId && notes[i].materialRegionId == clip.notes[i].materialRegionId);
    }
    check("all_editable_objects_independent", distinct);
    check("links_target_duplicated_notes", group.orderedNoteIds == std::vector<juce::String>{notes[0].id, notes[1].id, notes[2].id}
        && notes[1].materialBridgeLeft == notes[0].id && notes[1].materialBridgeRight == notes[2].id
        && notes[0].originallySoftNextNoteId == notes[1].id && notes[1].originallySoftPreviousNoteId == notes[0].id
        && notes[1].melodyneVowelNoteId == notes[2].id && notes[0].materialConnectedNextRegionId == last.materialRegionId
        && pair.nativeConnections.back().leftNoteId == notes[0].id && pair.nativeConnections.back().rightNoteId == notes[1].id);
    check("crossfade_uses_new_sources", copy.nativeCrossfades[0].left == newSources[0].id
        && copy.nativeCrossfades[0].right == newSources[1].id);
    check("clone_has_independent_editor_view", pair.trackEditorViews.count(duplicate) == 1
        && pair.trackEditorViews.at(duplicate).horizontalZoom == 172 && pair.trackEditorViews.at(duplicate).verticalZoom == 1.7
        && pair.trackEditorViews.at(duplicate).leftSeconds == .28 && pair.trackEditorViews.at(duplicate).topMidi == 85);
    const auto save = folder.getChildFile("duplicate.hjpx");
    if (!check("save_both_tracks", model.save(save,error))) return false;
    juce::FileInputStream input(save);
    const auto tree = juce::ValueTree::readFromStream(input);
    const auto normalized = [&](auto&& self, juce::ValueTree row) -> void
    {
        for (int p=0; p<row.getNumProperties(); ++p)
        {
            const auto name = row.getPropertyName(p);
            const auto value = row.getProperty(name);
            if (value.isString())
                if (const auto id = toOriginal.find(value.toString()); id != toOriginal.end()) row.setProperty(name,id->second,nullptr);
        }
        for (auto child : row) self(self,child);
    };
    for (const auto* type : {"Track","NativeConnection"})
    {
        std::vector<juce::ValueTree> stored;
        for (auto child : tree) if (child.hasType(type)) stored.push_back(child);
        if (!check("both_objects_serialized", stored.size() == 2)) return false;
        auto compared = stored[1].createCopy(); normalized(normalized, compared);
        check(type, stored[0].isEquivalentTo(compared));
    }
    check("single_undo_removes_clone_and_graph", model.undo() && model.snapshot().tracks.size() == 1
        && model.snapshot().nativeConnections.size() == 1 && !model.canUndo());
    check("redo_restores_clone_identity", model.redo() && model.snapshot().tracks.back().id == duplicate
        && model.snapshot().nativeConnections.back().leftNoteId == notes[0].id);
    ProjectModel reopened;
    if (!check("reopen_clone", reopened.load(save,error) && reopened.snapshot().tracks.size() == 2)) return false;
    reopened.setNoteGain(notes[1].id,.37f);
    const auto edited = reopened.snapshot();
    check("edit_reopened_copy_only", edited.tracks[0].clips[0].notes[1].gain == middle.gain
        && std::abs(edited.tracks[1].clips[0].notes[1].gain-.37f)<1e-5
        && edited.nativeConnections.size() == 2 && edited.trackEditorViews.count(duplicate));
    for (const auto type : {TrackType::hachi, TrackType::utau, TrackType::diffSinger})
    {
        ProjectModel typed;
        const auto id = typed.addTypedTrack(type, "empty");
        const auto copiedId = typed.duplicateTrack(id);
        const auto after = typed.snapshot();
        check("empty_track_preserves_type", copiedId.isNotEmpty() && after.tracks.size() == 2
            && effectiveTrackType(after.tracks[0]) == effectiveTrackType(after.tracks[1])
            && after.tracks[1].name == "empty" && after.tracks[1].clips.empty());
    }
    {
        ProjectModel legacy;
        ProjectData old; TrackData track;
        track.id = "legacy-track";
        for (const auto* id : {"first-parent", "second-parent"})
        {
            ClipData parent; parent.id = id;
            ClipData child; child.id = "audio-part-0"; child.sourceFile = folder.getChildFile(parent.id + ".wav");
            NoteData note; note.id = parent.id + "-note"; note.clipPartId = child.id;
            parent.parts = {child}; parent.notes = {note};
            track.clips.push_back(parent);
        }
        track.nativeCrossfades = {{"first-parent:audio-part-0","second-parent:audio-part-0"}};
        old.tracks = {track}; legacy.resetDocument(old);
        std::map<juce::String,juce::String> ids;
        if (!check("repeated_local_part_ids_supported", legacy.duplicateTrack(track.id,&ids).isNotEmpty())) return false;
        const auto legacyCopy = legacy.snapshot().tracks.back();
        if (!check("repeated_local_part_owners_copied", legacyCopy.clips.size()==2 && legacyCopy.nativeCrossfades.size()==1
                && std::all_of(legacyCopy.clips.begin(),legacyCopy.clips.end(),
                    [](const auto& parent){return parent.parts.size()==1 && parent.notes.size()==1;}))) return false;
        check("shared_legacy_part_name_gets_distinct_ids", legacyCopy.clips[0].parts[0].id != legacyCopy.clips[1].parts[0].id
            && !ids.count("audio-part-0"));
        const auto& fade = legacyCopy.nativeCrossfades.front();
        for (size_t i=0; i<2; ++i)
        {
            const auto& parent = legacyCopy.clips[i];
            const auto owner = expandedClipParts(parent);
            check("part_references_scoped_to_own_parent", owner.size()==1 && owner[0].notes.size()==1
                && parent.notes[0].clipPartId==parent.parts[0].id && owner[0].sourceFile==track.clips[i].parts[0].sourceFile
                && (i==0 ? fade.left : fade.right)==owner[0].id);
        }
    }
    // A single-file analysis may finish after duplication and supply exactly
    // the same note objects to both placements.
    ProjectModel pending;
    const auto pendingId = pending.addTypedTrack(TrackType::hachi, "analysing");
    const auto pendingClip = pending.addAudioFile(wave,.5,0,pendingId);
    if (!check("duplicate_pending_source", pending.duplicateTrack(pendingId).isNotEmpty())) return false;
    const auto beforeAnalysis = pending.snapshot();
    const auto otherClip = beforeAnalysis.tracks[1].clips.front().id;
    NoteData measured; measured.id = "detector-note"; measured.durationSeconds = .5; measured.midiNote = 69;
    measured.contour = {{0,0,0,true},{.5,0,0,true}};
    check("both_placements_accept_one_analysis", pending.setClipAudioAnalysis(pendingClip,{measured})
        && pending.setClipAudioAnalysis(otherClip,{measured}));
    const auto finished = pending.snapshot();
    const auto& originalNotes = finished.tracks[0].clips.front().notes;
    const auto& copiedNotes = finished.tracks[1].clips.front().notes;
    check("analysed_notes_have_separate_ids", !originalNotes.empty() && copiedNotes.size() == originalNotes.size()
        && originalNotes.front().id != copiedNotes.front().id && originalNotes.front().midiNote == copiedNotes.front().midiNote);
    ProjectModel imported;
    const auto ust = folder.getChildFile("source.ust");
    const juce::String ustText = "[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\nTempo=128\r\nProjectName=dupe\r\n"
        "[#0000]\r\nLength=480\r\nLyric=a\r\nNoteNum=60\r\nFlags=g10\r\nCustom=fidelity\r\n[#TRACKEND]\r\n";
    juce::StringArray warnings;
    if (!check("import_ust", ust.replaceWithText(ustText,false,false,nullptr)
            && imported.addUstFile(ust,error,warnings,ProjectModel::UstImportMode::replaceProject))) return false;
    const auto sourceId = imported.snapshot().tracks.front().id;
    const auto ustCopy = imported.duplicateTrack(sourceId);
    const auto a = folder.getChildFile("original.ust"), b = folder.getChildFile("copied.ust");
    check("ust_outputs_byte_identical", imported.exportUst(a,sourceId,error,warnings) && imported.exportUst(b,ustCopy,error,warnings)
        && juce::SHA256(a).toHexString() == juce::SHA256(b).toHexString() && juce::SHA256(a).toHexString() == juce::SHA256(ust).toHexString());

    project.resetDocument(); project.dispatchPendingMessages(); stopTimer();
    const auto noTrackMenu = diagnosticTrackAreaMenu();
    check("duplicate_disabled_without_target", std::none_of(noTrackMenu.begin(), noTrackMenu.end(),
        [](const auto& item){ return item.id == duplicateTrackMenuItem && item.enabled; }));
    const auto backing = project.addTrack("backing",false,false,true);
    if (!check("backing_audio_added", project.addAudioFile(wave,.5,0,backing).isNotEmpty())) return false;
    const auto reference = project.addTrack("reference",false,true,false);
    project.dispatchPendingMessages(); diagnosticSelectTrack(reference); stopTimer();
    const auto activeMenu = diagnosticTrackAreaMenu();
    check("context_menu_has_duplicate", std::any_of(activeMenu.begin(), activeMenu.end(),
        [](const auto& item){ return item.id == duplicateTrackMenuItem && item.enabled; }));
    trackAreaMenuItemChosen(duplicateTrackMenuItem, TimelineComponent::Anchor{backing,0.0});
    project.dispatchPendingMessages(); stopTimer();
    auto uiData = project.snapshot(); const auto backingCopy = selectedTrackId;
    if (!check("right_clicked_track_copied_before_reference", uiData.tracks.size() == 3 && uiData.tracks[0].id == backing
            && uiData.tracks[1].id == backingCopy && uiData.tracks[1].accompaniment && uiData.tracks[2].id == reference)) return false;
    audio.syncProject(uiData);
    const auto originalWave = folder.getChildFile("original.wav"), copyWave = folder.getChildFile("copy.wav");
    const bool exported = audio.exportWav(originalWave,error,backing,0,0,{48000,2,32})
        && audio.exportWav(copyWave,error,backingCopy,0,0,{48000,2,32});
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> rendered;
    if (auto stream = copyWave.createInputStream()) rendered.reset(format.createReaderFor(stream.release(),true));
    juce::AudioBuffer<float> pcm(2,24000);
    check("backing_pcm_matches_and_is_audible", exported && rendered && rendered->lengthInSamples == 24000
        && rendered->read(&pcm,0,24000,0,true,true) && pcm.getMagnitude(0,24000) > .01f
        && juce::SHA256(originalWave).toHexString() == juce::SHA256(copyWave).toHexString());
    diagnosticSelectTrack(reference);
    menuItemSelected(duplicateTrackMenuItem,2);
    project.dispatchPendingMessages(); stopTimer();
    uiData = project.snapshot();
    check("main_menu_copies_reference_track", uiData.tracks.size() == 4 && uiData.tracks.back().id == selectedTrackId
        && uiData.tracks.back().referenceOnly && uiData.tracks.back().name == "reference");
    return ok;
}
}
