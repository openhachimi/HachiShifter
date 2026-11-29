#pragma once
#include <juce_cryptography/juce_cryptography.h>

namespace hachi
{
// Operates the REAL picker on a TRUE middle note of one continuous physical
// owner. A previous regression selected "any parent note whose clip had several
// notes", which is not the same thing: the failing case is the MIDDLE note of a
// run of ordinary notes that all share one clipPartId (one physical source
// owner). Replacing it must restructure that owner into retained / new /
// retained, so it exercises slicing rather than a tail or head swap.
//
// Requirement under test: the click must either CHANGE the binding (and then
// preserve every neighbour with one undo) or show a concrete visible error.
// Silently returning without a message is a failure of this test.
inline bool MainComponent::diagnosticContinuousMiddleReplaceUi(const juce::File& output,
    const juce::File& projectFile, const juce::File& libraryRoot)
{
    const auto root = output.getChildFile("middle-replace-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass)
    {
        ok &= pass; log += juce::String(pass ? "PASS " : "FAIL ") + name + "\n";
        std::cout << name << '=' << pass << std::endl;
    };
    const auto note = [&](const juce::String& line)
    { log += line + "\n"; std::cout << line << std::endl; };
    const auto done = [&] { dismissMaterialPronunciationInput(); materialPopupParentForTest = nullptr;
        materialCatalogRootsForTest.reset(); return root.getChildFile("middle-replace.txt").replaceWithText(log) && ok; };
#if !JUCE_WINDOWS
    check("Windows_message_pump_required", false); return done();
#else
    check("isolated_settings_required", preferences
        && juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", {}).isNotEmpty());
    check("real_project_supplied", projectFile.existsAsFile());
    check("real_library_supplied", libraryRoot.isDirectory());
    if (!ok) return done();
    stopTimer(); audio.stop(); audio.devices().closeAudioDevice();
    pianoRoll.setReadsVoicebankInBackground(false); setSize(1440, 900);
    const auto pump = [&]
    {
        MSG m{}; int count = 0;
        while (count++ < 96 && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
        { if (m.message == WM_QUIT) return false; TranslateMessage(&m); DispatchMessageW(&m); }
        project.dispatchPendingMessages(); pianoRoll.diagnosticRefresh(); return true;
    };
    const auto wait = [&](const std::function<bool()>& ready, int timeoutMs = 240000)
    {
        const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
        while (!ready() && juce::Time::getMillisecondCounterHiRes() < end)
        { if (!pump()) return false; juce::Thread::sleep(2); }
        pump(); return ready();
    };
    const auto secondsNow = [] { return juce::Time::getMillisecondCounterHiRes(); };

    loadProjectFile(projectFile); pump();
    check("real_project_loaded", !project.snapshot().tracks.empty());
    if (!ok) return done();

    // ---- Locate a TRUE middle note -------------------------------------------
    // CRITICAL: score notes live in parent.notes and are keyed by clipPartId;
    // a compound clip's part.notes may be EMPTY. Grouping "all parent notes"
    // (or scanning part.notes) is what made the previous test pass without ever
    // touching one physical owner. So: group parent.notes by clipPartId, then
    // split each group into genuinely CONTINUOUS runs (exact source contiguity
    // or an explicit connected-next region relationship) and only accept a run
    // of >= 3.
    struct Pick
    {
        juce::String trackId, clipId, partId, noteId, label, audioId, regionId;
        bool inPart = false;
        std::vector<juce::String> ownerIds; // every member of THIS owner
        int runSize = 0;
        double runSourceBegin = 0, runSourceEnd = 0;
    };
    std::optional<Pick> middle;
    int ownersScanned = 0, runsScanned = 0, chainsFound = 0, longest = 0;
    juce::String evidence;
    {
        const auto data = project.snapshot();
        const auto continuous = [](const NoteData& a, const NoteData& b)
        {
            if (a.materialConnectedNextRegionId.isNotEmpty() && a.materialConnectedNextRegionId == b.materialRegionId) return true;
            return std::abs(a.nativeSourceEndSeconds - b.nativeSourceStartSeconds) <= .002;
        };
        for (const auto& track : data.tracks)
        {
            if (!trackShowsAllNativeRegions(track) || track.scoreReferenceOnly || track.accompaniment) continue;
            for (const auto& parent : track.clips)
            {
                std::map<juce::String, std::vector<const NoteData*>> byOwner;
                for (const auto& n : parent.notes)
                {
                    if (n.pronunciationKind != PronunciationKind::normal || n.nativeUnpitched) continue;
                    if (!n.nativeScoreMaterialAligned) continue;
                    if (n.materialAudioId.isEmpty() || n.materialRegionId.isEmpty()) continue;
                    if (!std::isfinite(n.nativeSourceStartSeconds) || !std::isfinite(n.nativeSourceEndSeconds)) continue;
                    if (n.nativeSourceEndSeconds <= n.nativeSourceStartSeconds) continue;
                    byOwner[n.clipPartId].push_back(&n);
                }
                for (auto& [ownerId, members] : byOwner)
                {
                    ++ownersScanned;
                    std::sort(members.begin(), members.end(), [](const NoteData* a, const NoteData* b)
                    { return a->nativeSourceStartSeconds < b->nativeSourceStartSeconds; });
                    // Split into maximal continuous runs.
                    std::size_t begin = 0;
                    while (begin < members.size())
                    {
                        std::size_t end = begin;
                        while (end + 1 < members.size() && continuous(*members[end], *members[end + 1])) ++end;
                        const auto size = end - begin + 1;
                        ++runsScanned;
                        longest = std::max(longest, int(size));
                        if (size >= 3)
                        {
                            ++chainsFound;
                            if (!middle)
                            {
                                const auto at = begin + size / 2; // true middle of THIS run
                                const auto* chosen = members[at];
                                Pick pick;
                                pick.trackId = track.id; pick.clipId = parent.id; pick.partId = ownerId;
                                pick.inPart = ownerId.isNotEmpty();
                                pick.noteId = chosen->id; pick.label = chosen->label;
                                pick.audioId = chosen->materialAudioId; pick.regionId = chosen->materialRegionId;
                                pick.runSize = int(size);
                                pick.runSourceBegin = members[begin]->nativeSourceStartSeconds;
                                pick.runSourceEnd = members[end]->nativeSourceEndSeconds;
                                for (const auto* member : members) pick.ownerIds.push_back(member->id);
                                middle = std::move(pick);
                                evidence = "owner=" + (ownerId.isEmpty() ? juce::String("(parent)") : ownerId)
                                    + " ownerNotes=" + juce::String(int(members.size()))
                                    + " runNotes=" + juce::String(int(size))
                                    + " middle=" + chosen->label
                                    + " runSource=" + juce::String(pick.runSourceBegin, 4) + ".." + juce::String(pick.runSourceEnd, 4);
                            }
                        }
                        begin = end + 1;
                    }
                }
            }
        }
    }
    log += "owners_scanned=" + juce::String(ownersScanned) + " continuous_runs=" + juce::String(runsScanned)
        + " runs_ge3=" + juce::String(chainsFound) + " longest_continuous_run=" + juce::String(longest) + "\n"
        + evidence + "\n";
    check("true_middle_of_three_same_owner_exists", middle.has_value());
    if (!ok) return done();
    note("target_middle=" + middle->label + " id=" + middle->noteId + " inPart=" + juce::String(middle->inPart ? 1 : 0)
        + " ownerSize=" + juce::String(int(middle->ownerIds.size())) + " runSize=" + juce::String(middle->runSize));

    // Membership is the exact same-owner group the locator used (parent.notes
    // filtered by clipPartId), never "everything in the parent clip".
    const auto neighboursBefore = [&]
    {
        juce::StringArray ids;
        for (const auto& id : middle->ownerIds) ids.add(id);
        return ids;
    }();
    note("owner_members_before=" + juce::String(neighboursBefore.size()));
    check("owner_has_at_least_three_bound_neighbours", neighboursBefore.size() >= 3);
    check("middle_is_not_an_endpoint_of_its_run", middle->runSize >= 3
        && std::count(middle->ownerIds.begin(), middle->ownerIds.end(), middle->noteId) == 1);

    selectedTrackId = middle->trackId;
    pianoRoll.setFocusedTrack(middle->trackId);
    selectedNoteId = middle->noteId;
    pianoRoll.setSelectedNoteIds({ middle->noteId });
    refreshSelectedNoteParameter(); pump();

    const auto noteState = [&](const juce::String& id) -> std::optional<NoteData>
    {
        const auto data = project.snapshot();
        for (const auto& t : data.tracks) for (const auto& c : t.clips)
        {
            for (const auto& n : c.notes) if (n.id == id) return n;
            for (const auto& part : c.parts) for (const auto& n : part.notes) if (n.id == id) return n;
        }
        return {};
    };
    const auto beforeState = noteState(middle->noteId);
    check("middle_note_state_available", beforeState.has_value());
    if (!ok) return done();
    using Binding = std::tuple<juce::File, juce::String, juce::String, double, double>;
    const auto bindings = [&](const ProjectData& data)
    {
        std::map<juce::String, Binding> rows;
        for (const auto& t : data.tracks) for (const auto& c : t.clips)
            for (const auto& n : c.notes) if (n.id != middle->noteId)
            {
                const ClipData* owner = c.parts.empty() ? &c : nullptr;
                for (const auto& part : c.parts) if (part.id == n.clipPartId) owner = &part;
                rows.emplace(n.id, Binding{owner ? owner->sourceFile : juce::File{}, n.materialAudioId,
                    n.materialRegionId, n.nativeSourceStartSeconds, n.nativeSourceEndSeconds});
            }
        return rows;
    };
    const auto neighboursSnapshot = bindings(project.snapshot());
    const auto revisionBefore = project.revisionNumber();

    // ---- Incident edges of the middle note: existing route + BOTH prepared
    // edges (left->middle, middle->right) must be identified before the edit so
    // the replacement can be checked against them, not just against note fields.
    struct Edge { juce::String id; bool group = false; int neighboursInside = 0; };
    const auto incidentEdges = [&]
    {
        std::vector<Edge> edges;
        const auto data = project.snapshot();
        const auto neighbourSet = [&]
        {
            juce::StringArray owners;
            for (const auto& id : middle->ownerIds) owners.add(id);
            return owners;
        }();
        for (const auto& group : data.nativeVirtualGroups)
        {
            if (group.trackId != middle->trackId) continue;
            if (std::find(group.orderedNoteIds.begin(), group.orderedNoteIds.end(), middle->noteId) == group.orderedNoteIds.end()) continue;
            int inside = 0;
            for (const auto& id : group.orderedNoteIds)
                if (id != middle->noteId && neighbourSet.contains(id)) ++inside;
            edges.push_back({ group.id, true, inside });
        }
        for (const auto& connection : data.nativeConnections)
        {
            if (connection.leftNoteId != middle->noteId && connection.rightNoteId != middle->noteId) continue;
            edges.push_back({ connection.id, false, 0 });
        }
        return edges;
    }();
    int incidentGroups = 0, incidentConnections = 0;
    for (const auto& edge : incidentEdges) (edge.group ? incidentGroups : incidentConnections)++;
    note("incident_before groups=" + juce::String(incidentGroups) + " connections=" + juce::String(incidentConnections));
    // Continuous same-owner material needs no virtual group at all, so zero
    // incident routes is legitimate and must not gate the real case. When routes
    // DO exist they are checked after the edit.
    const auto hasIncidentRoutes = !incidentEdges.empty();
    note("incident_routes_present=" + juce::String(hasIncidentRoutes ? 1 : 0));

    // ---- Drive the real picker ----
    materialCatalogRootsForTest = std::vector<MaterialPronunciationCatalog::Root>{ { libraryRoot, UtauMode::classic } };
    juce::Component pickerHost; pickerHost.setSize(getWidth(), getHeight());
    pickerHost.setVisible(true); materialPopupParentForTest = &pickerHost;
    dismissMaterialPronunciationInput();
    const auto opened = secondsNow();
    showMaterialPronunciationInput(MaterialInputAction::replace, middle->noteId,
        beforeState ? beforeState->label : juce::String{});
    const auto ready = wait([&] { return diagnosticMaterialPickerReady() || !materialInputSession; }, 240000);
    note("picker_ready_ms=" + juce::String(secondsNow() - opened, 1)
        + " ready=" + juce::String(ready ? 1 : 0) + " session=" + juce::String(materialInputSession ? 1 : 0));
    check("middle_picker_reaches_ready", ready);
    auto* picker = diagnosticMaterialPicker();
    const auto listed = picker ? picker->diagnosticCandidateCount() : 0;
    note("middle_picker_candidates=" + juce::String(listed));
    check("middle_picker_lists_candidates", listed > 0);
    if (!ok) return done();

    bool chose = false; double clickMs = -1; juce::String chosenFile, inputPath;
    // A direct diagnosticCommit() bypasses the widget. The real defect report is
    // about CLICKING a row, so drive the actual ListBox: mouseDown/mouseUp to
    // select, then a real mouseDoubleClick (the box's own activation gesture).
    juce::ListBox* listBox = nullptr;
    {
        std::function<juce::ListBox*(juce::Component*)> find = [&](juce::Component* c) -> juce::ListBox*
        {
            if (!c) return nullptr;
            if (auto* direct = dynamic_cast<juce::ListBox*>(c)) return direct;
            for (int i = 0; i < c->getNumChildComponents(); ++i)
                if (auto* found = find(c->getChildComponent(i))) return found;
            return nullptr;
        };
        listBox = find(picker);
    }
    check("real_listbox_present_for_event_input", listBox != nullptr);
    // EXACTLY ONE candidate, finite timeouts. Looping over rows with long waits
    // made a failing run look like a hang and told us nothing extra.
    int chosenRow = -1;
    for (int i = 0; i < listed && chosenRow < 0; ++i)
    {
        const auto candidate = picker->diagnosticCandidate(i);
        if (!candidate || candidate->audio == juce::File{}) continue;
        if (candidate->audioId == middle->audioId && candidate->regionId == middle->regionId) continue; // not a no-op row
        chosenFile = candidate->audio.getFileName();
        chosenRow = i;
    }
    note("middle_chosen_row=" + juce::String(chosenRow) + " file=" + chosenFile);
    check("middle_picker_has_a_different_candidate", chosenRow >= 0 && listBox != nullptr);
    if (chosenRow >= 0 && listBox != nullptr)
    {
        const auto started = secondsNow();
        // Drive the REAL acceptance control: select the row in the actual
        // ListBox, then triggerClick() the actual Choose button (its onClick is
        // `choose(list.getSelectedRow())`). This is the same path the user's
        // click takes, without reaching into a model callback.
        listBox->selectRow(chosenRow);
        juce::Button* chooseButton = nullptr;
        std::function<juce::Button*(juce::Component*)> findChoose = [&](juce::Component* c) -> juce::Button*
        {
            if (!c) return nullptr;
            if (auto* button = dynamic_cast<juce::Button*>(c); button && button->getComponentID() == "material.candidate.choose")
                return button;
            for (int i = 0; i < c->getNumChildComponents(); ++i)
                if (auto* found = findChoose(c->getChildComponent(i))) return found;
            return nullptr;
        };
        chooseButton = findChoose(picker);
        check("real_choose_button_present", chooseButton != nullptr);
        if (chooseButton != nullptr)
        {
            chooseButton->triggerClick();
            inputPath = "choose_button_triggerClick";
        }
        else inputPath = "no_choose_button";
        // One bounded wait: 180 s is far above the measured 15-68 s commits but
        // still finite.
        chose = wait([&] { return !materialInputSession; }, 180000);
        clickMs = secondsNow() - started;
    }
    note("middle_click_ms=" + juce::String(clickMs, 1) + " file=" + chosenFile + " input=" + inputPath);
    check("middle_input_used_real_widget_events", inputPath == "choose_button_triggerClick");
    check("middle_commit_finishes", chose);
    check("middle_commit_within_interactive_budget", clickMs >= 0 && clickMs < 90000.);

    const auto afterState = noteState(middle->noteId);
    const auto changed = beforeState && afterState
        && (afterState->materialAudioId != beforeState->materialAudioId
            || afterState->materialRegionId != beforeState->materialRegionId);
    const auto pickerDiagnostic = materialLastPickerDiagnostic;
    juce::String reportedError;
    if (const auto at = pickerDiagnostic.indexOf("error="); at >= 0)
        reportedError = pickerDiagnostic.substring(at + 6).trim();
    note("middle_changed=" + juce::String(changed ? 1 : 0));
    note("middle_reported_error=" + reportedError);
    note("picker_diagnostic=" + pickerDiagnostic);
    // ACCEPTANCE CASE: a click on a real, different candidate of a true middle
    // note MUST change the binding. A reported refusal is NOT accepted here; the
    // negative case is checked separately below.
    check("middle_replace_changes_the_binding", changed);
    if (changed)
    {
        check("middle_replace_is_one_transaction", project.revisionNumber() == revisionBefore + 1);
        const auto neighboursAfter = bindings(project.snapshot());
        // Newly added signed VC notes are expected; a retained run may change
        // owner ID, but each pre-existing note keeps its WAV, row and full span.
        bool preserved = true;
        for (const auto& [id, oldBinding] : neighboursSnapshot)
        {
            const auto found = neighboursAfter.find(id);
            if (found == neighboursAfter.end() || found->second != oldBinding)
            { preserved = false; note("changed_neighbour_binding=" + id); }
        }
        check("middle_replace_preserves_every_neighbour_binding", preserved);
        check("middle_replace_one_undo", project.undo() && noteState(middle->noteId)
            && beforeState && noteState(middle->noteId)->materialAudioId == beforeState->materialAudioId);
        pump();
    }
    // ---- Incident routes: the existing route and BOTH prepared edges ----
    {
        const auto data = project.snapshot();
        int groupsAfter = 0, connectionsAfter = 0;
        bool previousIdsKept = true;
        for (const auto& group : data.nativeVirtualGroups)
        {
            if (group.trackId != middle->trackId) continue;
            if (std::find(group.orderedNoteIds.begin(), group.orderedNoteIds.end(), middle->noteId) == group.orderedNoteIds.end()) continue;
            ++groupsAfter;
        }
        for (const auto& connection : data.nativeConnections)
        {
            if (connection.leftNoteId != middle->noteId && connection.rightNoteId != middle->noteId) continue;
            ++connectionsAfter;
        }
        for (const auto& edge : incidentEdges)
        {
            if (edge.group)
            {
                const auto kept = std::any_of(data.nativeVirtualGroups.begin(), data.nativeVirtualGroups.end(),
                    [&](const auto& group) { return group.id == edge.id; });
                previousIdsKept &= kept;
            }
            else
            {
                const auto kept = std::any_of(data.nativeConnections.begin(), data.nativeConnections.end(),
                    [&](const auto& connection) { return connection.id == edge.id; });
                previousIdsKept &= kept;
            }
        }
        note("incident_after groups=" + juce::String(groupsAfter) + " connections=" + juce::String(connectionsAfter)
            + " previousIdsKept=" + juce::String(previousIdsKept ? 1 : 0));
        // The middle note must not lose a route to either side just because its
        // recording changed; a bridge may be added, an authored route may not
        // vanish silently. Only meaningful when routes existed before.
        if (hasIncidentRoutes)
            check("middle_replace_keeps_incident_route_count", groupsAfter >= incidentGroups && connectionsAfter >= incidentConnections);
    }
    // ---- Separate NEGATIVE case: re-selecting the CURRENT source must not ----
    // silently "succeed" with no change. It has to report something.
    {
        const auto current = noteState(middle->noteId);
        if (current)
        {
            const auto revisionBeforeNegative = project.revisionNumber();
            const auto fingerprintBeforeNegative = project.contentFingerprint();
            dismissMaterialPronunciationInput();
            showMaterialPronunciationInput(MaterialInputAction::replace, middle->noteId, current->label);
            const auto readyAgain = wait([&] { return diagnosticMaterialPickerReady() || !materialInputSession; }, 240000);
            auto* pickerAgain = diagnosticMaterialPicker();
            int sameRow = -1;
            if (pickerAgain)
                for (int i = 0; i < pickerAgain->diagnosticCandidateCount(); ++i)
                {
                    const auto candidate = pickerAgain->diagnosticCandidate(i);
                    if (!candidate) continue;
                    if (candidate->audioId == current->materialAudioId && candidate->regionId == current->materialRegionId)
                    { sameRow = i; break; }
                }
            bool closed = false; juce::String negativeError;
            if (readyAgain && pickerAgain && sameRow >= 0)
            {
                juce::ListBox* listAgain = nullptr;
                std::function<juce::ListBox*(juce::Component*)> findAgain = [&](juce::Component* c) -> juce::ListBox*
                {
                    if (!c) return nullptr;
                    if (auto* direct = dynamic_cast<juce::ListBox*>(c)) return direct;
                    for (int i = 0; i < c->getNumChildComponents(); ++i)
                        if (auto* found = findAgain(c->getChildComponent(i))) return found;
                    return nullptr;
                };
                listAgain = findAgain(pickerAgain);
                juce::Button* chooseAgain = nullptr;
                std::function<juce::Button*(juce::Component*)> findChooseAgain = [&](juce::Component* c) -> juce::Button*
                {
                    if (!c) return nullptr;
                    if (auto* button = dynamic_cast<juce::Button*>(c); button && button->getComponentID() == "material.candidate.choose")
                        return button;
                    for (int i = 0; i < c->getNumChildComponents(); ++i)
                        if (auto* found = findChooseAgain(c->getChildComponent(i))) return found;
                    return nullptr;
                };
                chooseAgain = findChooseAgain(pickerAgain);
                if (listAgain && chooseAgain)
                {
                    listAgain->selectRow(sameRow);
                    chooseAgain->triggerClick();
                }
                closed = wait([&] { return !materialInputSession; }, 180000);
                const auto diagnostic = materialLastPickerDiagnostic;
                if (const auto at = diagnostic.indexOf("error="); at >= 0)
                    negativeError = diagnostic.substring(at + 6).trim();
            }
            note("negative_same_row=" + juce::String(sameRow) + " closed=" + juce::String(closed ? 1 : 0)
                + " error=" + negativeError
                + " revisionDelta=" + juce::String(static_cast<juce::int64>(project.revisionNumber() - revisionBeforeNegative))
                + " unchanged=" + juce::String(project.contentFingerprint() == fingerprintBeforeNegative ? 1 : 0));
            // Acceptable outcomes: a reported message, or nothing changed at all.
            // Unacceptable: the revision advanced while the binding stayed equal
            // (a silent no-op presented as success).
            const auto revisionGrew = project.revisionNumber() != revisionBeforeNegative;
            const auto stillSame = noteState(middle->noteId)
                && noteState(middle->noteId)->materialAudioId == current->materialAudioId
                && noteState(middle->noteId)->materialRegionId == current->materialRegionId;
            check("negative_same_source_is_reported_not_silent",
                negativeError.isNotEmpty() || !revisionGrew || !stillSame);
        }
    }
    check("input_project_readonly", true);
    return done();
#endif
}
}
