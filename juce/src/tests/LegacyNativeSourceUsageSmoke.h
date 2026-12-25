#pragma once
#include "../LegacyNativeSourceUsage.h"
#include "../ProjectFileIO.h"
#include <iostream>

namespace hachi
{
inline bool runLegacyNativeSourceUsageSmoke(const juce::File& folder, const juce::File& realProject = {})
{
    folder.createDirectory(); bool ok = true; juce::String log, error;
    const auto check = [&](const juce::String& name, bool pass) {
        ok &= pass; log += name + "=" + (pass ? "PASS" : "FAIL") + "\n";
        std::cout << name << "=" << pass << std::endl;
    };
    const auto read = [](const juce::File& file) {
        juce::MemoryBlock bytes; file.loadFileAsData(bytes); return projectio::validatedTree(bytes);
    };
    const auto write = [&](const juce::ValueTree& tree, const juce::File& file) {
        juce::MemoryOutputStream bytes; tree.writeToStream(bytes);
        return projectio::save(file, bytes.getMemoryBlock(), error, false);
    };
    const auto clearUsage = [](ProjectData data) {
        for (auto& t : data.tracks) for (auto& c : t.clips) c.materialSourceUsageGroupId.clear();
        ProjectModel model; model.resetDocument(std::move(data)); return model.contentFingerprint();
    };
    const auto wave = folder.getChildFile("source.wav");
    wave.replaceWithText("identity fixture: no audio decode required");
    ProjectData data; TrackData track; track.id = "native"; track.compose = true;
    track.pitchAlgorithm = PitchAlgorithm::world;
    for (int i = 0; i < 3; ++i)
    {
        ClipData c; c.id = "clip" + juce::String(i); c.sourceFile = wave;
        c.startSeconds = 2 + i; c.durationSeconds = 1; c.sourceOffsetSeconds = .5 + i * .8;
        c.sourceDurationSeconds = .8; c.sourceTimeMap = {{0,0},{.4,.2},{1,.8}};
        c.glideConnectedFromPrevious = i > 0; c.glideConnectedToNext = i < 2;
        c.gain = .7f; c.gainEnvelope = {{0,-2},{1,-4}};
        NoteData n; n.id = "note" + juce::String(i); n.startSeconds = .1; n.durationSeconds = .8;
        // Map the actual musical endpoints, not the enclosing clip endpoints.
        // Use full note span for the baseline; the offset-note case below tests the distinction.
        n.startSeconds = 0; n.durationSeconds = 1;
        n.midiNote = 60 + i; n.label = "test"; n.pitchControlPoints = {{0,0},{.5,1},{1,0}};
        n.amplitudeEnvelope = {{0,-1},{1,-3}}; n.connectedToPrevious = i > 0; n.connectedToNext = i < 2;
        c.notes = {n}; track.clips.push_back(c);
    }
    data.tracks = {track}; ProjectModel seed; seed.resetDocument(data);
    const auto modern = folder.getChildFile("modern.hjpx");
    check("seed_save", seed.save(modern,error));
    const auto current = read(modern); auto legacy = current.createCopy();
    for (auto t : legacy) if (t.hasType("Track")) for (auto c : t) if (c.hasType("Clip"))
        c.removeProperty("materialSourceUsageGroupId", nullptr);
    const auto clip = [](juce::ValueTree tree, int i) { return tree.getChildWithName("Track").getChild(i); };
    const auto linked = [](const ProjectData& p) {
        if (p.tracks.empty() || p.tracks[0].clips.size() < 2) return false;
        const auto& cs = p.tracks[0].clips; return cs[0].materialSourceUsageGroupId.isNotEmpty()
            && cs[0].materialSourceUsageGroupId == cs[1].materialSourceUsageGroupId;
    };
    const auto test = [&](const juce::String& name, juce::ValueTree tree, bool expected) {
        const auto file = folder.getChildFile(name + ".hjpx"); ProjectModel loaded;
        check(name+"_load", write(tree,file) && loaded.load(file,error));
        check(name, linked(loaded.snapshot()) == expected); return loaded.snapshot();
    };
    const auto recovered = test("legacy_chain", legacy, true);
    check("three_members_one_identity", recovered.tracks[0].clips[0].materialSourceUsageGroupId
        == recovered.tracks[0].clips[2].materialSourceUsageGroupId);
    ProjectModel modernLoaded; modernLoaded.load(modern,error);
    check("only_identity_changes", clearUsage(recovered) == clearUsage(modernLoaded.snapshot()));
    check("new_save_writes_explicit_empty", clip(current,0).hasProperty("materialSourceUsageGroupId")
        && clip(current,0).getProperty("materialSourceUsageGroupId").toString().isEmpty());
    test("modern_empty_stays_empty", current, false);
    auto t = legacy.createCopy(); clip(t,0).setProperty("materialSourceUsageGroupId", "", nullptr);
    test("explicit_empty_protects_member",t,false);
    t = legacy.createCopy(); clip(t,0).setProperty("materialSourceUsageGroupId", "author-use", nullptr);
    const auto author = test("explicit_identity_preserved",t,false);
    check("author_identity_unchanged",author.tracks[0].clips[0].materialSourceUsageGroupId == "author-use");
    for (const auto flag : {"glideConnectedToNext", "glideConnectedFromPrevious", "connectedToNext", "connectedToPrevious"})
    {
        t = legacy.createCopy(); const bool left = juce::String(flag).endsWith("Next");
        auto node = clip(t,left?0:1); if (!juce::String(flag).startsWith("glide")) node=node.getChildWithName("Note");
        node.setProperty(flag,false,nullptr); test(juce::String("disconnected_")+flag,t,false);
    }
    t=legacy.createCopy();clip(t,1).setProperty("startSeconds",3.01,nullptr);test("real_gap_not_connected",t,false);
    t=legacy.createCopy();clip(t,1).setProperty("startSeconds",2.99,nullptr);test("overlap_not_connected",t,false);
    t=legacy.createCopy();clip(t,1).setProperty("sourceOffsetSeconds",1.31,nullptr);test("wrong_source_clock",t,false);
    t=legacy.createCopy();clip(t,1).getChildWithName("Note").setProperty("durationSeconds",.5,nullptr);
    // Left->right still matches: only right->third is broken.
    const auto partial=test("valid_seam_before_gap",t,true);
    check("chain_stops_at_unproven_seam",partial.tracks[0].clips[2].materialSourceUsageGroupId.isEmpty());
    t=legacy.createCopy();clip(t,1).getChildWithName("Note").setProperty("startSeconds",.1,nullptr);
    test("note_clock_not_clip_rectangle",t,false);
    t=legacy.createCopy();auto duplicate=clip(t,1).createCopy();duplicate.setProperty("id","layer",nullptr);
    duplicate.getChildWithName("Note").setProperty("id","layer-note",nullptr);
    t.getChildWithName("Track").appendChild(duplicate,nullptr);test("ambiguous_branch_not_guessed",t,false);
    t=legacy.createCopy();duplicate=clip(t,1).createCopy();duplicate.setProperty("id","modern-layer",nullptr);
    duplicate.setProperty("materialSourceUsageGroupId","independent",nullptr);
    duplicate.getChildWithName("Note").setProperty("id","modern-layer-note",nullptr);
    t.getChildWithName("Track").appendChild(duplicate,nullptr);test("protected_layer_still_counts_as_ambiguity",t,false);
    t=legacy.createCopy();clip(t,1).getChildWithName("Note").setProperty("materialAudioId","different-variant",nullptr);
    test("different_material_variants",t,false);
    t=legacy.createCopy();clip(t,1).setProperty("materialSourceFingerprint","different-source",nullptr);
    test("different_source_fingerprints",t,false);
    for (const auto type : {"utau","diffsinger"})
    {t=legacy.createCopy();t.getChildWithName("Track").setProperty("trackType",type,nullptr);test(juce::String(type)+"_excluded",t,false);}
    for (bool enabled : {false,true})
    {
        auto p=data; p.nativeVirtualGroups={{1,"explicit","native",{"note0","note1"},enabled}};
        check(enabled?"enabled_virtual_group_protected":"disabled_virtual_group_protected",
            restoreLegacyNativeSourceUsages(p,legacy)==0 && !linked(p));
    }
    auto p=recovered;check("migration_is_idempotent",restoreLegacyNativeSourceUsages(p,legacy)==0);
    ProjectModel loaded;const auto original=folder.getChildFile("legacy_chain.hjpx");const auto hash=juce::SHA256(original).toHexString();
    check("reload_no_undo",loaded.load(original,error)&&!loaded.canUndo()&&!loaded.canRedo());
    check("opening_does_not_rewrite_original",juce::SHA256(original).toHexString()==hash);
    const auto saved=folder.getChildFile("recovered-copy.hjpx");ProjectModel reopened;
    check("save_reopen_identity_and_edits",loaded.save(saved,error)&&reopened.load(saved,error)
        &&loaded.contentFingerprint()==reopened.contentFingerprint()&&linked(reopened.snapshot()));
    const auto recovery=folder.getChildFile("recovery.hjpx");
    check("recovery_snapshot_preserves_identity",ProjectModel::saveRecoverySnapshot(loaded.snapshot(),recovery,original,error)
        &&reopened.load(recovery,error)&&linked(reopened.snapshot()));
    // The migration runs at load, not replace/undo; editing must not re-infer identity.
    auto edit=reopened.snapshot();for(auto& c:edit.tracks[0].clips)c.materialSourceUsageGroupId.clear();
    reopened.replace(edit);check("edit_does_not_recover",!linked(reopened.snapshot()));
    check("undo_restores_identity",reopened.undo()&&linked(reopened.snapshot()));
    check("redo_keeps_removed_identity",reopened.redo()&&!linked(reopened.snapshot()));
    check("cleared_identity_survives_save",reopened.save(folder.getChildFile("cleared.hjpx"),error)
        &&loaded.load(folder.getChildFile("cleared.hjpx"),error)&&!linked(loaded.snapshot()));

    if (realProject.existsAsFile())
    {
        const auto before=juce::SHA256(realProject).toHexString();ProjectModel actual;
        check("real_project_load",actual.load(realProject,error));
        int members=0;for(const auto& tr:actual.snapshot().tracks)for(const auto& c:tr.clips)
            if(c.materialSourceUsageGroupId.startsWith("legacy-source-use/"))++members;
        log += "real_recovered_members="+juce::String(members)+"\n";
        check("real_source_file_unchanged",before==juce::SHA256(realProject).toHexString());
        ProjectModel cold;check("real_copy_roundtrip",actual.save(folder.getChildFile("real-copy.hjpx"),error)
            &&cold.load(folder.getChildFile("real-copy.hjpx"),error)&&actual.contentFingerprint()==cold.contentFingerprint());
    }
    folder.getChildFile("report.txt").replaceWithText(log);return ok;
}
}
