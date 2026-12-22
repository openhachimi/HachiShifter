        if (name == "native_workflow_status")
        {
            const auto snapshot = project.readSnapshot();
            auto state = liveMcpStatus();
            juce::Array<juce::var> lanes;
            for (const auto& track : snapshot->tracks)
            {
                auto lane = obj();
                put(lane, "track_id", track.id);
                put(lane, "name", track.name);
                put(lane, "engine", pitchAlgorithmName(track.pitchAlgorithm));
                put(lane, "type", trackTypeName(effectiveTrackType(track)));
                if (trackUsesVoicebankSynthesis(track)) put(lane, "utau_mode", utauModeKey(track.utauMode));
                put(lane, "reference_track_id", track.referenceTrackId);
                put(lane, "compose", track.compose);
                put(lane, "muted", track.muted);
                put(lane, "solo", track.solo);
                put(lane, "clips", int(track.clips.size()));
                juce::Array<juce::var> paired;
                for (const auto& target : snapshot->tracks)
                    if (target.referenceTrackId == track.id && trackShowsAllNativeRegions(target)) paired.add(target.id);
                put(lane, "paired_tuning_tracks", paired);
                int total = 0, bound = 0, transitions = 0, pending = 0, unresolved = 0, measured = 0, recorded = 0;
                const auto count = [&](const ClipData& owner)
                {
                    pending += owner.materialSourceAnalysisPending || owner.nativeSourcePitchPending;
                    recorded += owner.sourceFile != juce::File{} && owner.sourceFile.hasFileExtension("wav;aif;aiff;flac;ogg;mp3");
                };
                for (const auto& clip : track.clips)
                {
                    if (clip.parts.empty()) count(clip);
                    else for (const auto& part : clip.parts) count(part);
                    for (const auto& note : clip.notes)
                    {
                        ++total;
                        bound += note.materialAudioId.isNotEmpty() && note.materialRegionId.isNotEmpty();
                        transitions += note.pronunciationKind == PronunciationKind::transition;
                        unresolved += note.materialReferenceUnresolved;
                        measured += note.sourcePitchMeasured;
                    }
                }
                put(lane, "role", track.accompaniment ? "accompaniment" : track.referenceOnly
                    ? (recorded ? "audio_reference" : "score_reference") : trackShowsAllNativeRegions(track)
                    ? "native_tuning" : trackIsDiffSinger(track) ? "diffsinger" : trackUsesVoicebankSynthesis(track) ? "utau" : "other");
                put(lane, "notes", total);
                put(lane, "bound_notes", bound);
                put(lane, "recording_owners", recorded);
                put(lane, "measured_notes", measured);
                put(lane, "transition_notes", transitions);
                put(lane, "pending_owners", pending);
                put(lane, "unresolved_notes", unresolved);
                lanes.add(lane);
            }
            put(state, "tracks", lanes);
            return ok(state);
        }
        if (name == "native_materialize_reference")
        {
            if (closingUI || sourceEditActive || exportBlocksProjectEdits() || importInProgress || materialInputSession
                || projectRegistrationOperation || communityDatasetImportBlocksProjectEdits() || diffSingerBusy)
                return fail("EDITOR_BUSY");
            const auto requested = ids(args["note_ids"]);
            const std::set<juce::String> wanted(requested.begin(), requested.end());
            if (requested.empty() || requested.size() > 128 || wanted.size() != requested.size())
                return fail("Expected 1..128 unique score notes");
            auto data = project.snapshot();
            const auto trackId = str(args, "track_id");
            const auto target = std::find_if(data.tracks.begin(), data.tracks.end(),
                [&](const auto& t){ return t.id == trackId; });
            if (target == data.tracks.end() || target->referenceOnly || !trackShowsAllNativeRegions(*target))
                return fail("Select an editable native destination track");
            const TrackData* source = nullptr;
            std::map<juce::String, juce::String> mapped;
            std::vector<NoteData> pending;
            for (const auto& clip : target->clips)
                for (const auto& n : clip.notes)
                    if (wanted.contains(n.scoreReferenceNoteId) && !mapped.emplace(n.scoreReferenceNoteId, n.id).second)
                        return fail("Ambiguous mapping after duplicating a tuning note. Select the destination note directly.");
            for (const auto& lane : data.tracks)
                for (const auto& clip : lane.clips)
                    for (const auto& n : clip.notes)
                    {
                        if (!wanted.contains(n.id)) continue;
                        if (lane.accompaniment || lane.id == trackId || (source && source != &lane))
                            return fail("Choose notes from one different score track");
                        source = &lane;
                        if (mapped.contains(n.id)) continue;
                        // Only the score crosses the track boundary. Recordings, source clocks,
                        // flags and note-local automation belong to their original track.
                        NoteData note;
                        note.id = "note-" + juce::Uuid().toString();
                        note.scoreReferenceNoteId = n.id;
                        note.label = n.label;
                        note.startSeconds = clip.startSeconds + n.startSeconds;
                        note.durationSeconds = n.durationSeconds;
                        note.midiNote = n.midiNote;
                        if (note.startSeconds < 0 || note.durationSeconds <= 0) return fail("Invalid score timing");
                        mapped.emplace(n.id, note.id);
                        pending.push_back(std::move(note));
                    }
            if (!source || mapped.size() != requested.size()) return fail("Missing score notes");
            if (target->referenceTrackId.isNotEmpty() && target->referenceTrackId != source->id)
                return fail("This tuning track is already paired with another score");
            const auto count = int(pending.size());
            if (count)
            {
                target->referenceTrackId = source->id;
                std::stable_sort(pending.begin(), pending.end(), [](const auto& a, const auto& b)
                    { return a.startSeconds < b.startSeconds; });
                ClipData clip;
                clip.id = "clip-" + juce::Uuid().toString();
                clip.startSeconds = pending.front().startSeconds;
                clip.durationSeconds = 0.;
                for (auto& n : pending)
                {
                    n.startSeconds -= clip.startSeconds;
                    clip.durationSeconds = std::max(clip.durationSeconds, n.startSeconds + n.durationSeconds);
                }
                clip.notes = std::move(pending);
                target->clips.push_back(std::move(clip));
                project.replace(std::move(data));
            }
            juce::Array<juce::var> targets;
            for (const auto& id : requested) targets.add(mapped.at(id));
            auto result = obj();
            put(result, "note_ids", targets);
            put(result, "track_id", trackId);
            put(result, "created", count);
            put(result, "revision", juce::int64(project.revisionNumber()));
            return ok(result);
        }
