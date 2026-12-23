#pragma once
#include "../MainComponent.h"
#include "../TuningFragmentStore.h"
#include <iostream>
namespace hachi
{
// Real MainComponent + real PianoRollComponent note menu. Capture goes through
// captureTuningFragmentNamed (the only action of the name dialog); apply and
// remove are dispatched as menu choices so they travel the actual wiring
// MainComponent installed, not a test-only callback.
bool MainComponent::diagnosticTuningFragmentUi(const juce::File& output)
{
    const auto root = output.getChildFile("main-tuning-fragment-ui");
    if (root.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass)
    { ok &= pass; log += juce::String(name) + "=" + (pass ? "PASS" : "FAIL") + " | " + error + "\n"; error.clear(); };
    const auto finish = [&]
    {
        std::cout << "main_tuning_fragment_ui=" << ok << "|output=" << root.getFullPathName() << std::endl;
        if (!ok) std::cerr << log << std::endl;
        return root.getChildFile("verification.txt").replaceWithText(log, false, false, nullptr) && ok;
    };
    const auto isolated = juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", {});
    check("isolated_settings_required", isolated.isNotEmpty() && preferences != nullptr
        && preferences->getFile().getFullPathName().contains(isolated));
    if (!ok) return finish();
    const auto library = tuningFragmentLibraryFile();
    check("library_beside_isolated_preferences", library.getParentDirectory() == preferences->getFile().getParentDirectory()&&!library.exists());
    if(!ok)return finish();

    const auto score = root.getChildFile("fragment-ui.ust");
    score.replaceWithText("Tempo=120.00\nTrack=1\n[#0000]\nLength=480\nLyric=a\nNoteNum=60\n[#0480]\nLength=480\nLyric=i\nNoteNum=64\n");
    juce::StringArray warnings; juce::String trackId;
    check("ust_imported", project.addUstFile(score, error, warnings, ProjectModel::UstImportMode::replaceProject,
        &trackId, 0, TrackType::hachi) && trackId.isNotEmpty());
    if (!ok) return finish();
    std::vector<juce::String> ids;
    const auto imported = project.snapshot();
    for (const auto& t : imported.tracks) if (t.id == trackId)
            for (const auto& clip : t.clips)
            {
                for (const auto& n : clip.notes) ids.push_back(n.id);
                for (const auto& part : clip.parts) for (const auto& n : part.notes) ids.push_back(n.id);
            }
    check("imported_notes_found", ids.size() == 2);
    if (!ok) return finish();
    // Distinctive authored tuning so "audio kept, tuning lost" is detectable.
    const std::vector<PitchCurveEditPoint> tuned {{0.0, 61.5f, PitchCurveShape::linear},
        {0.2, 62.75f, PitchCurveShape::linear}, {0.4, 60.25f, PitchCurveShape::linear}};
    check("tuning_authored", project.setNotePitchCurve(ids.front(), tuned, true, true));
    pianoRoll.setFocusedTrack(trackId);
    pianoRoll.refreshFromModel();

    const auto menuOf = [&](const juce::String& note) { return pianoRoll.diagnosticEnabledNoteMenuIds(note); };
    const auto has = [](const std::vector<int>& m, int id) { return std::find(m.begin(), m.end(), id) != m.end(); };
    auto menu = menuOf(ids.front());
    check("capture_item_enabled_on_native_note", has(menu, PianoRollComponent::captureTuningFragmentMenuItem));
    check("no_apply_submenu_while_library_empty", !has(menu, PianoRollComponent::applyTuningFragmentMenuItemBase));

    check("capture_through_main", captureTuningFragmentNamed(ids, "Phrase a-i", error));
    std::vector<TuningFragment> stored;
    check("library_has_one_favourite", TuningFragmentStore(library).load(stored, error) && stored.size() == 1
        && stored.front().name == "Phrase a-i" && stored.front().noteCount == 2);
    check("summary_from_captured_lyrics", !stored.empty() && stored.front().summary == "a i");
    check("duplicate_name_refused", !captureTuningFragmentNamed(ids, "phrase A-I", error) && error.isNotEmpty());

    menu = menuOf(ids.front());
    check("apply_and_remove_rows_listed", has(menu, PianoRollComponent::applyTuningFragmentMenuItemBase)
        && has(menu, PianoRollComponent::removeTuningFragmentMenuItemBase));

    const auto countNotes = [&]
    {
        std::size_t n = 0;
        for (const auto& t : project.snapshot().tracks) if (t.id == trackId)
            for (const auto& clip : t.clips) { n += clip.notes.size(); for (const auto& part : clip.parts) n += part.notes.size(); }
        return n;
    };
    const auto before = project.contentFingerprint();
    const auto notesBefore = countNotes();
    const auto revisionBefore = project.revisionNumber();
    pianoRoll.applyNoteMenuChoice(ids.front(), PianoRollComponent::applyTuningFragmentMenuItemBase, 0, {}, 6.0);
    check("menu_apply_adds_the_favourite", countNotes() == notesBefore + 2);
    check("menu_apply_is_one_revision", project.revisionNumber() == revisionBefore + 1);
    bool tuningPlaced = false, placedLater = false;
    for (const auto& t : project.snapshot().tracks) if (t.id == trackId)
        for (const auto& clip : t.clips)
        {
            const auto visit = [&](const NoteData& n, double origin)
            {
                if (n.pitchControlPoints.size() == 3 && std::abs(n.pitchControlPoints[1].targetMidi - 62.75f) < 1e-4f
                    && std::find(ids.begin(), ids.end(), n.id) == ids.end())
                { tuningPlaced = true; placedLater |= origin + n.startSeconds >= 6.0 - 1e-6; }
            };
            for (const auto& n : clip.notes) visit(n, clip.startSeconds);
            for (const auto& part : clip.parts) for (const auto& n : part.notes) visit(n, clip.startSeconds + part.startSeconds);
        }
    check("placed_copy_carries_tuning", tuningPlaced);
    check("placed_at_right_click_time", placedLater);
    check("menu_apply_single_undo", project.undo() && project.contentFingerprint() == before);
#if JUCE_WINDOWS
    {
        const auto drain=[&]{
            auto done=std::make_shared<std::atomic_bool>(false);
            ownedAnnotationExecutor()([done]{juce::MessageManager::callAsync([done]{done->store(true);});});
            const auto deadline=juce::Time::getMillisecondCounterHiRes()+15000.;
            while(!done->load()&&juce::Time::getMillisecondCounterHiRes()<deadline){MSG msg{};
                for(int i=0;i<100&&PeekMessageW(&msg,nullptr,0,0,PM_REMOVE);++i){if(msg.message==WM_QUIT){PostQuitMessage(int(msg.wParam));return false;}TranslateMessage(&msg);DispatchMessageW(&msg);}
                juce::Thread::sleep(3);}
            return done->load();
        };
        setSize(1320,850);setAssetManagerVisible(true);diagnosticSelectTrack(trackId);resized();
        assetManager->showCollections(true);auto& list=assetManager->diagnosticCollectionList();
        check("collection_list_loaded_from_store",drain()&&list.getModel()->getNumRows()==1);
        juce::SparseSet<int> selection;selection.addRange({0,1});const auto payload=list.getModel()->getDragSourceDescription(selection);
        const auto point=pianoViewport.getBounds().getCentre();const auto target=audioDropTarget(point.x,point.y);
        juce::DragAndDropTarget::SourceDetails drag(payload,&list,point);
        check("collection_drag_resolves_real_target",isInterestedInDragSource(drag)&&target.second==trackId&&payload["id"].toString()==stored.front().id);
        const auto start=project.contentFingerprint();itemDropped(drag);
        check("collection_drop_on_roll_completes",drain()&&countNotes()==notesBefore+2);
        bool aligned=false;for(const auto& t:project.snapshot().tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)
            if(n.id!=ids.front()&&n.label=="a"&&std::abs(c.startSeconds+n.startSeconds-target.first)<1.e-6)aligned=true;
        check("collection_drop_uses_cursor",aligned);
        check("collection_drop_one_undo",project.undo()&&project.contentFingerprint()==start);
        assetManager->showCollections(false);
    }
#endif

    // Missing recording: refused with the list, project untouched.
    {
        std::vector<TuningFragment> rows; TuningFragmentStore store(library); store.load(rows, error);
        juce::MemoryBlock bytes;
        if (!rows.empty() && TuningFragmentStore::payloadBytes(rows.front(), bytes))
        {
            TuningFragment stale;
            store.add("Stale", bytes, 2, 1.0, juce::StringArray { root.getChildFile("gone.wav").getFullPathName() },
                {}, "a i", stale, error);
            const auto untouched = project.contentFingerprint();
            check("missing_recording_refused", !applyTuningFragmentById(stale.id, ids.front(), 2.0, error)
                && error.contains("gone.wav") && project.contentFingerprint() == untouched);
            store.remove(stale.id, error);
        }
        else check("missing_recording_refused", false);
    }

    // Remove through the menu: library empties, project is not touched.
    const auto beforeRemove = project.contentFingerprint();
    menu = menuOf(ids.front());
    pianoRoll.applyNoteMenuChoice(ids.front(), PianoRollComponent::removeTuningFragmentMenuItemBase, 0, {}, 0.0);
    stored.clear();
    check("menu_remove_empties_library", TuningFragmentStore(library).load(stored, error) && stored.empty());
    check("remove_does_not_edit_project", project.contentFingerprint() == beforeRemove);
    menu = menuOf(ids.front());
    check("apply_rows_gone_after_remove", !has(menu, PianoRollComponent::applyTuningFragmentMenuItemBase));

    // Favourites survive a fresh process-level reader (persisted, not in memory).
    check("capture_again_for_persistence", captureTuningFragmentNamed(ids, "Persisted", error));
    stored.clear();
    check("fresh_store_reads_persisted_favourite", TuningFragmentStore(juce::File(library.getFullPathName())).load(stored, error)
        && stored.size() == 1 && stored.front().name == "Persisted");
    return finish();
}
}
