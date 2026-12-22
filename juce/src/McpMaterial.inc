        // Material tools run on the same serialized worker as the GUI collection.
        if (in(name, "material_listen material_annotation_preview material_annotation_commit "
                     "material_collection_save material_collection_list material_collection_place material_collection_audition"))
        {
            const bool listing = name == "material_collection_list";
            const bool listening = name == "material_listen";
            const bool publishing = name == "material_annotation_commit";
            const bool saving = name == "material_collection_save";
            const bool placing = name == "material_collection_place";
            const auto document = mcp->document;
            const auto revision = project.revisionNumber();
            if (!listing && str(args, "document_id") != document) return fail("STALE_DOCUMENT");
            if (!preferences || closingUI || (!listing && (importInProgress || projectRegistrationOperation
                || communityDatasetImportBlocksProjectEdits() || sourceEditActive || materialInputSession
                || exportBlocksProjectEdits()))) return fail("EDITOR_BUSY");
            int pendingJobs = 0;
            for (const auto& pending : mcp->jobs)
                if (pending->state == "running")
                {
                    if (pending->kind.startsWith("material_")) return fail("Material operation pending");
                    if (++pendingJobs >= 4) return fail("Too many pending jobs");
                }
            const auto kind = str(args, "kind");
            if ((saving || publishing) && !bool(args["confirmed"])) return fail("Approval required");
            const auto& heard = mcp->listening;
            if ((name == "material_annotation_preview" || (saving && kind != "performance"))
                && (!heard.current(document, revision) || heard.id != str(args, "listen_id")))
                return fail("STALE_LISTEN");
            if (name == "material_annotation_preview")
            {
                mcp->annotation = {};
                mcpmaterial::Draft draft;
                juce::String error;
                if (!mcpmaterial::plan(heard, args["regions"], draft, error)) return fail(error);
                auto output = obj();
                put(output, "draft_id", draft.token);
                put(output, "source_sha256", heard.source.sha);
                put(output, "committed", false);
                put(output, "regions", args["regions"]);
                mcp->annotation = std::move(draft);
                return ok(output);
            }
            mcpmaterial::Selection selection;
            mcpmaterial::Draft draft;
            std::shared_ptr<const ProjectData> sourceProject;
            std::vector<juce::String> selected;
            if (publishing)
            {
                const auto& planned = mcp->annotation;
                if (planned.token.isEmpty() || planned.token != str(args, "draft_id")
                    || !planned.evidence.current(document, revision) || planned.evidence.id != heard.id)
                    return fail("STALE_DRAFT");
                draft = planned;
            }
            else if (listening)
            {
                if (args.hasProperty("note_id"))
                {
                    const auto id = str(args, "note_id");
                    if (pianoRoll.selectedNoteIds() != std::vector<juce::String>{id})
                        return fail("Select exactly this one note first");
                    juce::String error;
                    if (!mcpmaterial::noteSource(*project.readSnapshot(), id, selection, error)) return fail(error);
                }
                else if (assetManager && assetManagerVisible)
                    selection.file = assetManager->selectedMaterialAudio();
                if (selection.file == juce::File{}) return fail("Select a recording in the material manager or supply a selected note");
                selection.begin = double(args.getProperty("from_seconds", selection.begin));
                const auto end = selection.end > selection.begin ? std::min(selection.begin + 30., selection.end) : selection.begin + 30.;
                selection.end = double(args.getProperty("to_seconds", end));
                if (selection.begin < 0. || selection.end <= selection.begin || selection.end - selection.begin > 30.000001)
                    return fail("Choose up to 30 seconds of source audio");
                mcp->listening = {};
                mcp->annotation = {};
            }
            else if (saving)
            {
                if (kind == "performance")
                {
                    selected = pianoRoll.selectedNoteIds();
                    if (selected.empty()) return fail("Select a native phrase first");
                    sourceProject = project.readSnapshot();
                }
                else
                {
                    auto ranges = args["regions"];
                    if (kind == "raw")
                    {
                        auto row = obj();
                        put(row, "start", heard.begin);
                        put(row, "end", heard.end);
                        ranges = juce::Array<juce::var>{row};
                    }
                    juce::String error;
                    if (!mcpmaterial::plan(heard, ranges, draft, error)) return fail(error);
                }
            }
            else if (placing && double(args["at_seconds"]) < 0.) return fail("Invalid placement time");
            else if (listing && (double(args["offset"]) < 0. || double(args["offset"]) > 2147483647.
                || double(args.getProperty("limit", 32)) < 1. || double(args.getProperty("limit", 32)) > 100.))
                return fail("Invalid pagination. Use a nonnegative offset and a limit of 1..100");

            const auto library = tuningFragmentLibraryFile();
            const auto inbox = library.getSiblingFile("MaterialInbox");
            const auto job = mcp->add(name, revision, args);
            const juce::Component::SafePointer<MainComponent> safe(this);
            collectionWorkers.addJob([safe, state = mcp, document, job, args, library, inbox, selection,
                                      draft = std::move(draft), sourceProject, selected, track = selectedTrackId,
                                      listing, listening, publishing, saving, placing, kind, backgroundOnly]
            {
                auto result = obj();
                juce::String error;
                mcpmaterial::Excerpt excerpt;
                std::shared_ptr<juce::TemporaryFile> wav;
                ProjectData phrase;
                bool committed = false;
                const auto performMaterial = [&]() -> bool
                {
                    if (job->cancel->load()) return false;
                    if (listing)
                    {
                        std::vector<TuningFragment> rows;
                        if (!TuningFragmentStore(library).load(rows, error)) return false;
                        const auto query = str(args, "query").trim();
                        const int offset = int(args["offset"]), limit = int(args.getProperty("limit", 32));
                        int total = 0;
                        juce::Array<juce::var> items;
                        for (const auto& row : rows)
                        {
                            if (query.isNotEmpty() && !(row.name + " " + row.summary + " " + row.tags).containsIgnoreCase(query)) continue;
                            if (total++ < offset || items.size() >= limit) continue;
                            auto item = obj();
                            put(item, "collection_id", row.id);
                            put(item, "kind", row.kind);
                            put(item, "storage", row.storage);
                            put(item, "name", row.name);
                            put(item, "tags", row.tags);
                            put(item, "summary", row.summary);
                            put(item, "notes", row.noteCount);
                            put(item, "duration", row.capturedSeconds);
                            items.add(item);
                        }
                        put(result, "items", items);
                        put(result, "total", total);
                        if (total > offset + items.size()) put(result, "next_offset", offset + items.size());
                        return true;
                    }
                    if (placing) return collection::restore(library, str(args, "collection_id"), phrase, error);
                    if (publishing)
                    {
                        mcpmaterial::Source managed;
                        if (!mcpmaterial::publish(inbox, draft, managed, *job->cancel, error)) return false;
                        committed = true;
                        put(result, "audio_id", draft.variant.id);
                        put(result, "managed_file", managed.file.getFullPathName());
                        put(result, "regions", int(draft.variant.rows.size()));
                        return true;
                    }
                    if (saving)
                    {
                        if (sourceProject)
                        {
                            if (!ProjectModel::captureTuningFragment(*sourceProject, track, selected, phrase, error)) return false;
                        }
                        else if (!mcpmaterial::phraseFromDraft(draft, phrase, error)) return false;
                        TuningFragment added;
                        if (job->cancel->load() || !collection::store(library, std::move(phrase), str(args, "name"), kind,
                            bool(args.getProperty("managed", true)), str(args, "tags"), added, error)) return false;
                        committed = true;
                        put(result, "collection_id", added.id);
                        put(result, "name", added.name);
                        put(result, "storage", added.storage);
                        put(result, "notes", added.noteCount);
                        return true;
                    }
                    const auto& folder = state->materialWavs.folder;
                    if (folder.createDirectory().failed()) return mcpmaterial::reject(error, "Cannot create preview directory");
                    wav = std::make_shared<juce::TemporaryFile>(folder.getChildFile(job->id + ".wav"));
                    if (listening)
                    {
                        excerpt.document = document;
                        excerpt.revision = job->revision;
                        if (!mcpmaterial::listen(selection, wav->getFile(), excerpt, error, *job->cancel)) return false;
                        put(result, "listen_id", excerpt.id);
                        put(result, "source_sha256", excerpt.source.sha);
                        put(result, "from_seconds", excerpt.begin);
                        put(result, "to_seconds", excerpt.end);
                        put(result, "duration_seconds", excerpt.source.duration);
                        put(result, "time_basis", "absolute source seconds = WAV time + from_seconds");
                        juce::Array<juce::var> spans;
                        for (const auto& range : excerpt.activity) spans.add(juce::Array<juce::var>{range.first, range.second});
                        put(result, "activity_hints_only", spans);
                    }
                    else if (!collection::audition(library, str(args, "collection_id"), wav->getFile(), error,
                                                   [job]{ return job->cancel->load(); })) return false;
                    put(result, "wav", wav->getFile().getFullPathName());
                    return true;
                };
                bool completed = false;
                try { completed = performMaterial(); }
                catch (const std::exception& exception) { error = juce::String::fromUTF8(exception.what()); }
                catch (...) { error = "Material operation failed"; }
                juce::MessageManager::callAsync([safe, state, document, job, args, inbox, completed, committed,
                                                result, error, excerpt = std::move(excerpt), wav,
                                                listing, listening, publishing, saving, placing, backgroundOnly, phrase = std::move(phrase)]() mutable
                {
                    if (!safe || safe->closingUI || !state->alive) return;
                    if (job->cancel->load() && !committed)
                    {
                        job->state = "cancelled";
                        job->result = fail("Cancelled");
                        return;
                    }
                    const bool current = state->document == document && safe->project.revisionNumber() == job->revision;
                    if (!completed && error.isEmpty()) error = "Material operation failed";
                    if (completed && !listing && !committed && !current) error = "STALE_REVISION";
                    if (completed && publishing)
                    {
                        // Completed library writes are durable even if a window has moved on.
                        // Do not register their folder in an unrelated project.
                        state->annotation = {};
                        juce::String warning;
                        bool registered = false;
                        if (current && !safe->projectRegistrationOperation && !safe->communityDatasetImportBlocksProjectEdits())
                        {
                            if (backgroundOnly)
                            {
                                safe->ensureAssetManagerCreated();
                                if (safe->assetManager)
                                    safe->assetManager->setProjectVoicebanks(*safe->project.readSnapshot());
                            }
                            else safe->setAssetManagerVisible(true);
                            registered = safe->assetManager && safe->assetManager->registerMaterialRoot(inbox, warning);
                        }
                        else warning = "Project changed. Saved annotation was not registered in the window";
                        put(result, "registered", registered);
                        put(result, "warning", warning);
                    }
                    if (completed && saving && safe->assetManager) safe->refreshMaterialCollections();
                    if (placing && error.isEmpty())
                    {
                        if (safe->importInProgress || safe->projectRegistrationOperation || safe->communityDatasetImportBlocksProjectEdits()
                            || safe->sourceEditActive || safe->materialInputSession || safe->exportBlocksProjectEdits()
                            || juce::Component::getCurrentlyModalComponent()) error = "EDITOR_BUSY";
                        else
                        {
                            const auto clip = safe->project.applyTuningFragment(phrase, str(args, "track_id"), double(args["at_seconds"]), error);
                            if (clip.isEmpty() && error.isEmpty()) error = "Placement failed";
                            put(result, "clip_id", clip);
                            put(result, "revision", juce::int64(safe->project.revisionNumber()));
                        }
                    }
                    if (error.isEmpty() && wav)
                    {
                        state->materialWavs.keep(wav);
                        state->roots.addIfNotAlreadyThere(state->materialWavs.folder.getFullPathName());
                        if (listening) state->listening = std::move(excerpt);
                    }
                    put(result, "committed", committed || (placing && error.isEmpty()));
                    job->result = error.isEmpty() ? ok(result) : fail(error);
                    job->state = error.isEmpty() ? "completed" : "failed";
                });
            });
            return accepted(job);
        }
