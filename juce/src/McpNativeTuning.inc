        // Live native tuning. Readback is note-local and never pretends to be acoustic F0.
        if (name == "native_tuning_inspect")
        {
            const double samples = args.getProperty("samples", 9), limit = args.getProperty("limit", 64);
            const double offset = args.getProperty("offset", 0);
            if (samples < 2 || samples > 65 || limit < 1 || limit > 64 || offset < 0 || offset > 2147483583.)
                return fail("Expected 2..65 samples, 1..64 notes and a non-negative offset");
            auto result = liveMcpNotes(args, true);
            const auto snapshot = project.readSnapshot();
            auto selection = pianoRoll.selectedNoteIds();
            std::sort(selection.begin(), selection.end());
            const auto targets = mcpnative::selectedTargets(*snapshot, selection);
            if (targets.size() != selection.size()) return fail("Missing or ambiguous selection");
            juce::Array<juce::var> groups;
            std::map<juce::String, juce::Array<juce::var>> membership;
            for (const auto& track : snapshot->tracks)
                for (const auto& group : track.nativeVirtualGroups)
                {
                    if (!group.enabled) continue;
                    double begin = 1.e100, end = 0.;
                    bool controls = false;
                    juce::Array<juce::var> selected;
                    for (const auto& id : group.orderedNoteIds)
                        if (const auto it = targets.find(id); it != targets.end())
                        {
                            selected.add(id);
                            membership[id].add(group.id);
                            begin = std::min(begin, it->second.start());
                            end = std::max(end, it->second.start() + it->second.note->durationSeconds);
                            controls |= it->second.hasManualPitch();
                        }
                    if (selected.isEmpty()) continue;
                    const bool complete = selected.size() == int(group.orderedNoteIds.size());
                    auto g = obj();
                    put(g, "group_id", group.id);
                    put(g, "members", int(group.orderedNoteIds.size()));
                    put(g, "selected_member_ids", selected);
                    put(g, "fully_selected", complete);
                    put(g, "stored_controls", controls);
                    if (complete) put(g, "duration_seconds", end - begin);
                    groups.add(g);
                }
            auto page = result["notes"];
            if (auto* rows = page.getArray())
                for (auto& row : *rows)
                {
                    const auto& target = targets.at(str(row, "id"));
                    put(row, "native_tuning_note", target.ordinary());
                    if (!target.editable()) continue;
                    const auto& note = *target.note;
                    juce::Array<juce::var> flags, points;
                    if (target.hasManualPitch()) flags.add("manual_pitch");
                    if (note.materialReferenceUnresolved) flags.add("unresolved_binding");
                    if (note.materialLocalOverride) flags.add("local_annotation");
                    if (note.nativeUnpitched) flags.add("unpitched");
                    if (!note.sourcePitchMeasured) flags.add("no_measured_pitch");
                    else if (note.sourceMidiCenter >= 0 && std::abs(note.midiNote - note.sourceMidiCenter) > 6.f)
                        flags.add("large_score_source_interval");
                    const auto* owner = target.owner();
                    if (!owner || owner->sourceFile == juce::File{} || owner->sourceFile.hasFileExtension("mid;midi;ust;ustx"))
                        flags.add("needs_material");
                    else if (owner->nativeSourcePitchPending || owner->materialSourceAnalysisPending)
                        flags.add("analysis_pending");
                    int voiced = 0;
                    for (const auto& p : note.contour) voiced += p.voiced;
                    if (note.sourcePitchMeasured && !note.contour.empty() && !voiced) flags.add("no_voiced_knots");
                    const auto pitch = ownPitchPoints(note);
                    for (int i = 0; i < int(samples) && !pitch.empty() && !note.nativeUnpitched; ++i)
                    {
                        const auto time = note.durationSeconds * i / (samples - 1.);
                        points.add(juce::Array<juce::var>{ time, evaluatePitchCurve(pitch, time) });
                    }
                    for (const auto& field : mcpnative::fields) put(row, field.name, note.*field.member);
                    put(row, "source_midi_center", note.sourceMidiCenter);
                    put(row, "source_pitch_measured", note.sourcePitchMeasured);
                    put(row, "review", flags);
                    put(row, "own_pitch_midi", points);
                    put(row, "virtual_groups", membership[note.id]);
                    put(row, "voiced_knots", voiced);
                    put(row, "contour_knots", int(note.contour.size()));
                }
            put(result, "groups", groups);
            put(result, "pitch_basis", "Note-local MIDI before shared glides and render limiting, not measured output F0");
            return ok(result);
        }
        if (in(name, "native_tuning_preview native_curve_preview native_glide_preview native_engine_preview native_tuning_commit native_tuning_audition"))
        {
            if (str(args, "document_id") != mcp->document) return fail("STALE_DOCUMENT");
            if (closingUI || sourceEditActive || exportBlocksProjectEdits() || importInProgress || materialInputSession
                || projectRegistrationOperation || communityDatasetImportBlocksProjectEdits() || diffSingerBusy || pendingNativeAnalyses > 0)
                return fail("EDITOR_BUSY");
            auto selection = pianoRoll.selectedNoteIds();
            std::sort(selection.begin(), selection.end());
            auto& pending = mcp->tuning;
            const bool applying = name == "native_tuning_commit" || name == "native_tuning_audition";
            if (selection.empty() && name != "native_engine_preview" && !(applying && pending.engine))
                return fail("EMPTY_SELECTION: select native notes first");
            const auto snapshot = project.readSnapshot();
            const auto targets = mcpnative::selectedTargets(*snapshot, selection);
            if (targets.size() != selection.size()) return fail("Missing or ambiguous selection");
            juce::String error;
            auto response = obj();
            put(response, "document_id", mcp->document);
            if (applying)
            {
                if (pending.token.isEmpty() || pending.token != str(args, "preview_id") || pending.document != mcp->document
                    || pending.revision != project.revisionNumber() || selection != pending.selection
                    || (pending.engine && selection.empty() && pending.engineTrack != selectedTrackId))
                    return fail("STALE_PREVIEW: preview again for the current selection");
                if (pending.engine)
                {
                    put(response, "track_id", pending.engineTrack);
                    put(response, "pitch_algorithm", pitchAlgorithmName(*pending.engine));
                }
                if (name == "native_tuning_commit")
                {
                    if (!pending.apply(project, pending.revision, error))
                        return fail(error.isEmpty() ? juce::String("No effective tuning change") : error);
                    if (pending.group.isNotEmpty()) put(response, "group_id", pending.group);
                    put(response, "edited_notes", int(pending.touched.size()));
                    put(response, "committed", true);
                    put(response, "revision", juce::int64(project.revisionNumber()));
                    pending = {};
                    return ok(response);
                }

                for (const auto& other : mcp->jobs)
                    if (other->state == "running") return fail("EDITOR_BUSY: wait for the current job");
                auto audition = std::make_shared<mcpnative::Audition>();
                if (!audition->range(pending, targets, double(args.getProperty("context_seconds", .3)), error))
                    return fail(error);
                const std::shared_ptr<AudioEngine> settings = audio.createExportSession();
                const auto state = mcp;
                auto job = state->add(name, pending.revision, args);
                const juce::Component::SafePointer<MainComponent> safe(this);
                collectionWorkers.addJob([state, job, safe, settings, snapshot, audition, plan = pending]
                {
                    juce::String problem;
                    try
                    {
                        if (!audition->render(*snapshot, plan, job->id, *settings, *job->cancel, problem) && problem.isEmpty())
                            problem = "Cannot stage the proposed tuning";
                    }
                    catch (const std::exception& ex) { problem = juce::String::fromUTF8(ex.what()); }
                    catch (...) { problem = "Audition failed"; }
                    juce::MessageManager::callAsync([state, job, safe, audition, problem, token = plan.token]
                    {
                        if (!safe || !state->alive) return;
                        if (job->cancel->load()) { job->state = "cancelled"; return; }
                        auto current = safe->pianoRoll.selectedNoteIds();
                        std::sort(current.begin(), current.end());
                        if (state->document != state->tuning.document || state->tuning.token != token
                            || safe->project.revisionNumber() != job->revision || current != state->tuning.selection)
                            job->result = fail("STALE_PREVIEW: discard audition");
                        else if (problem.isNotEmpty()) job->result = fail(problem);
                        else
                        {
                            auto result = obj();
                            put(result, "preview_id", token);
                            put(result, "from_seconds", audition->from);
                            put(result, "to_seconds", audition->to);
                            put(result, "track_id", audition->trackId);
                            put(result, "before", audition->before.getFullPathName());
                            put(result, "proposed", audition->proposed.getFullPathName());
                            put(result, "audio_changed", audition->different);
                            put(result, "committed", false);
                            state->server->allowFile(audition->before);
                            state->server->allowFile(audition->proposed);
                            audition->published = true;
                            job->result = ok(result);
                        }
                        job->state = bool(job->result["isError"]) ? "failed" : "completed";
                    });
                });
                put(response, "job_id", job->id);
                put(response, "state", "running");
                put(response, "poll_tool", "editor_job_status");
                return ok(response);
            }

            pending = {};
            mcpnative::Plan next;
            next.document = mcp->document;
            next.selection = selection;
            next.revision = project.revisionNumber();
            juce::Array<juce::var> changes;
            if (name == "native_engine_preview")
            {
                next.engineTrack = str(args, "track_id");
                const auto it = std::find_if(snapshot->tracks.begin(), snapshot->tracks.end(),
                    [&](const auto& lane) { return lane.id == next.engineTrack; });
                if (it == snapshot->tracks.end() || it->referenceOnly || !trackShowsAllNativeRegions(*it))
                    return fail("Choose one editable native tuning track");
                if ((selection.empty() && next.engineTrack != selectedTrackId)
                    || std::any_of(targets.begin(), targets.end(), [&](const auto& p) { return p.second.track != &*it; }))
                    return fail("Choose the selected native track and select notes only on that track");
                const auto key = str(args, "pitch_algorithm");
                next.engine = parsePitchAlgorithm(key);
                if (pitchAlgorithmName(*next.engine) != key) return fail("Unknown native pitch algorithm");
                if (it->pitchAlgorithm == *next.engine) return fail("This track already uses " + key);
                auto row = obj();
                put(row, "scope", "whole_track");
                put(row, "track_id", it->id);
                put(row, "track_name", it->name);
                put(row, "before", pitchAlgorithmName(it->pitchAlgorithm));
                put(row, "after", key);
                changes.add(row);
            }
            else if (name == "native_glide_preview")
            {
                if (selection.size() > 128) return fail("Select one virtual group with at most 128 members");
                next.group = str(args, "group_id");
                if (!mcpnative::addGlide(next, targets, double(args.getProperty("amplitude", 1.)),
                                         bool(args.getProperty("replace_controls", false)), error))
                    return fail(error);
                put(response, "group_id", next.group);
                put(response, "hop_curves", int(next.touched.size()) - 1);
                put(response, "diagnostic", "Joined member pitch strokes; existing timing and source bindings retained");
            }
            else
            {
                const auto edits = args["edits"];
                const bool curve = name == "native_curve_preview";
                if (!edits.isArray() || edits.size() < 1 || edits.size() > (curve ? 64 : 128))
                    return fail(curve ? "Expected 1..64 curve edits" : "Expected 1..128 note edits");
                int totalPoints = 0;
                std::set<juce::String> seen;
                for (const auto& edit : *edits.getArray())
                {
                    const auto id = str(edit, "note_id");
                    const auto it = targets.find(id);
                    if (it == targets.end()) return fail("OUTSIDE_SELECTION: " + id);
                    if (!seen.insert(id).second) return fail("Duplicate selected note: " + id);
                    if (!it->second.ordinary()) return fail("Expected an ordinary pitched native note: " + id);
                    const auto& note = *it->second.note;
                    if (curve)
                    {
                        if (!mcpnative::addStroke(next, note, edit, totalPoints, error)) return fail(error);
                        next.touched.insert(id);
                        continue;
                    }
                    auto row = obj(), before = obj(), after = obj();
                    bool supplied = false;
                    for (const auto& field : mcpnative::fields)
                    {
                        if (!edit.hasProperty(field.name)) continue;
                        supplied = true;
                        const auto value = edit[field.name];
                        if (!mcpnative::numeric(value) || double(value) < field.low || double(value) > field.high)
                            return fail("Invalid tuning value for " + juce::String(field.name));
                        const auto original = note.*field.member;
                        const auto proposed = float(double(value));
                        put(before, field.name, original);
                        put(after, field.name, proposed);
                        if (original != proposed)
                        {
                            next.parameters[id].emplace_back(field.member, proposed);
                            next.touched.insert(id);
                        }
                    }
                    if (!supplied) return fail("Empty tuning edit: " + id);
                    put(row, "note_id", id);
                    put(row, "before", before);
                    put(row, "after", after);
                    changes.add(row);
                }
            }

            if (!next.curves.empty())
            {
                ProjectModel::PointCurvePlanPreview staged;
                if (!project.previewPointCurves(next.curves, next.revision, staged, error) || !staged.changed)
                    return fail(error.isNotEmpty() ? error : juce::String("No effective curve change"));
                for (const auto& track : staged.tracks)
                    for (const auto& clip : track.clips)
                        for (const auto& note : clip.notes)
                            if (next.touched.contains(note.id))
                            {
                                auto row = obj();
                                put(row, "note_id", note.id);
                                put(row, "manual_pitch", note.pitchSupportAuthored);
                                const auto pitch = ownPitchPoints(note);
                                juce::Array<juce::var> points, levels;
                                for (int i = 0; i <= 8 && !pitch.empty(); ++i)
                                {
                                    const auto time = note.durationSeconds * i / 8.;
                                    points.add(juce::Array<juce::var>{ time, evaluatePitchCurve(pitch, time) });
                                }
                                for (const auto& p : note.amplitudeEnvelope)
                                    if (levels.size() < 256) levels.add(juce::Array<juce::var>{p.timeSeconds, p.gainDb});
                                put(row, "own_pitch_after", points);
                                put(row, "amplitude_after_db", levels);
                                changes.add(row);
                            }
            }
            else if (next.parameters.empty() && !next.engine) return fail("No effective tuning change");
            next.token = juce::Uuid().toString();
            pending = std::move(next);
            put(response, "preview_id", pending.token);
            put(response, "revision", juce::int64(pending.revision));
            put(response, "changes", changes);
            put(response, "committed", false);
            return ok(response);
        }
