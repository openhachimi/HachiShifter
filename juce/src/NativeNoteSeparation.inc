// Native note separations are score edits on the existing recording clock.
// Included inside namespace hachi with the other ProjectModel editing methods.
namespace
{
bool separationNoteEditable(const TrackData& track, const NoteData& note)
{
    return trackShowsAllNativeRegions(track) && !track.referenceOnly && !note.nativeUnpitched
        && note.pronunciationKind == PronunciationKind::normal && !note.materialTargetPitchLocked
        && note.materialAudioId.isEmpty() && note.materialRegionId.isEmpty();
}

bool protectedSeparationNote(const ProjectData& data, const TrackData& track, const juce::String& id)
{
    return std::any_of(data.nativeConnections.begin(), data.nativeConnections.end(),
            [&](const auto& edge) { return edge.leftNoteId == id || edge.rightNoteId == id; })
        || std::any_of(track.nativeVirtualGroups.begin(), track.nativeVirtualGroups.end(),
            [&](const auto& group) { return std::find(group.orderedNoteIds.begin(), group.orderedNoteIds.end(), id)
                != group.orderedNoteIds.end(); });
}

struct NativeSeam
{
    juce::String left, right;
    double time;
};

std::vector<NativeSeam> selectedSourceSeams(const ProjectData& data, const juce::String& anchor,
    const juce::String& successor, const std::vector<juce::String>& selection, juce::String& error)
{
    std::set<juce::String> wanted(selection.begin(), selection.end());
    if (!wanted.contains(anchor)) wanted = {anchor};
    std::vector<NativeSeam> seams;
    bool found = false;
    for (const auto& track : data.tracks) for (const auto& clip : track.clips)
    {
        for (const auto& left : clip.notes)
        {
            if (!wanted.contains(left.id)) continue;
            const auto time = left.startSeconds + left.durationSeconds;
            const NoteData* next = nullptr;
            for (const auto& n : clip.notes)
                if (&n != &left && std::abs(n.startSeconds - time) <= 1.e-7)
                {
                    if (next) { error = "The boundary has multiple successors"; return {}; }
                    next = &n;
                }
            if (!next) continue;
            if (!separationNoteEditable(track, left) || !separationNoteEditable(track, *next)
                || protectedSeparationNote(data, track, left.id) || protectedSeparationNote(data, track, next->id))
            { error = "This boundary belongs to a material binding or connection"; return {}; }
            if (left.id == anchor)
            {
                if (next->id != successor || found) { error = "The selected boundary has changed"; return {}; }
                found = true;
            }
            seams.push_back({left.id, next->id, clip.startSeconds + time});
        }
    }
    if (!found) { error = "The notes do not share a boundary"; return {}; }
    return seams;
}

// Find alternating peaks and troughs by their total prominence. Testing each
// adjacent sample's slope would lose normal vibrato on a 5-10 ms pitch grid.
std::vector<double> sourceTrillCuts(const NoteData& note, const ClipData& source)
{
    struct Sample { double time, cents; };
    std::vector<double> cuts;
    std::vector<Sample> run;
    const auto flush = [&] {
        if (run.size() < 3) { run.clear(); return; }
        constexpr double prominence = 20., minHalfPeriod = .027, maxHalfPeriod = .27;
        Sample hi = run.front(), lo = hi;
        int direction = 0;
        std::vector<Sample> turns;
        for (const auto p : run)
        {
            if (direction >= 0 && p.cents > hi.cents) hi = p;
            if (direction <= 0 && p.cents < lo.cents) lo = p;
            if (direction > 0 && hi.cents - p.cents >= prominence)
            { turns.push_back(hi); lo = p; direction = -1; }
            else if (direction < 0 && p.cents - lo.cents >= prominence)
            { turns.push_back(lo); hi = p; direction = 1; }
            else if (direction == 0 && hi.cents - lo.cents >= prominence)
                direction = hi.time > lo.time ? 1 : -1;
        }
        for (size_t i = 1; i < turns.size(); ++i)
        {
            const auto spacing = turns[i].time - turns[i - 1].time;
            if (spacing < minHalfPeriod || spacing > maxHalfPeriod) continue;
            for (const auto t : {turns[i - 1].time, turns[i].time})
                if (t > std::max(.01, note.consonantSeconds) && t < note.durationSeconds - .01
                    && (cuts.empty() || t - cuts.back() >= minHalfPeriod))
                    cuts.push_back(t);
        }
        run.clear();
    };
    const auto step = [&](double time, double cents, bool voiced) {
        if (!voiced || !std::isfinite(cents)) { flush(); return; }
        run.push_back({time, cents});
    };
    if (source.nativeSourcePitch && !source.nativeSourcePitch->empty())
    {
        const auto map = nativeClipClock(source);
        const auto first = source.sourceOffsetSeconds + nativeSourceTimeAt(map, note.startSeconds);
        const auto last = source.sourceOffsetSeconds + nativeSourceTimeAt(map, note.startSeconds + note.durationSeconds);
        const auto& pitch = *source.nativeSourcePitch;
        auto p = std::lower_bound(pitch.begin(), pitch.end(), first,
            [](const auto& frame, double t) { return frame.sourceSeconds < t; });
        for (; p != pitch.end() && p->sourceSeconds <= last; ++p)
            step(nativeTargetTimeAt(map, p->sourceSeconds - source.sourceOffsetSeconds) - note.startSeconds,
                 p->midi * 100., p->voiced);
    }
    else for (const auto& p : note.contour)
        step(p.timeSeconds, p.relativeCents, p.voiced);
    flush();
    return cuts;
}

// Legacy recordings can derive their warp solely from consonant timing.
// Inserting an onset would otherwise add a new anchor at the linear source
// proportion, even when that instant fell on an already warped vowel.
void keepImplicitSeparationClock(ClipData& stored, const ClipData& withNotes)
{
    if (!stored.sourceTimeMap.empty()) return;
    auto clock = nativeAudioSourceTimeMap(withNotes);
    if (clock.size() < 3 || clock.back().targetSeconds <= 0.) return;
    const auto rate = clock.back().sourceSeconds / clock.back().targetSeconds;
    if (std::none_of(clock.begin(), clock.end(), [rate](const auto& p) {
        return std::abs(p.sourceSeconds - p.targetSeconds * rate) > 1.e-8;
    })) return;
    // nativeAudioSourceTimeMap returns audio-window-relative target times.
    if (stored.audioDurationSeconds >= 0.)
        for (auto& p : clock) p.targetSeconds += stored.audioStartSeconds;
    stored.sourceTimeMap = std::move(clock);
}
}

std::vector<juce::String> ProjectModel::splitNativeNotesAt(const std::vector<juce::String>& ids, double position)
{
    if (!std::isfinite(position)) return {};
    return splitNativeSelection(ids, position);
}

std::vector<juce::String> ProjectModel::separateNotesAsTrills(const std::vector<juce::String>& ids)
{
    return splitNativeSelection(ids, {});
}

std::vector<juce::String> ProjectModel::splitNativeSelection(const std::vector<juce::String>& ids,
    std::optional<double> position)
{
    if (ids.empty()) return {};
    const std::set<juce::String> wanted(ids.begin(), ids.end());
    std::vector<juce::String> created;
    {
        const juce::ScopedLock guard(lock);
        std::map<juce::String, std::vector<double>> plan;
        for (const auto& track : project.tracks) for (const auto& clip : track.clips)
        {
            for (const auto& note : clip.notes)
            {
                if (!wanted.contains(note.id)) continue;
                if (!separationNoteEditable(track, note) || protectedSeparationNote(project, track, note.id))
                { if (position) return {}; else continue; }
                if (position)
                {
                    const auto local = *position - clip.startSeconds - note.startSeconds;
                    if (local <= std::max(.01, note.consonantSeconds) || local >= note.durationSeconds - .01) return {};
                    plan[note.id] = {local};
                }
                else if (clip.parts.empty()) plan[note.id] = sourceTrillCuts(note, clip);
                else
                {
                    for (const auto& part : expandedClipParts(clip, true))
                        if (std::any_of(part.notes.begin(), part.notes.end(), [&](const auto& n) { return n.id == note.id; }))
                        { plan[note.id] = sourceTrillCuts(note, part); break; }
                }
            }
        }
        if (position && plan.size() != wanted.size()) return {};
        std::erase_if(plan, [](const auto& item) { return item.second.empty(); });
        if (plan.empty()) return {};
        ProjectModel draft;
        draft.project = project;
        draft.suppressNestedUndo = true;
        const auto willSplit = [&](const auto& n) { return plan.contains(n.id); };
        for (auto& track : draft.project.tracks) for (auto& clip : track.clips)
        {
            if (std::none_of(clip.notes.begin(), clip.notes.end(), willSplit)) continue;
            if (clip.parts.empty()) keepImplicitSeparationClock(clip, clip);
            else
            {
                // A stored child's note array is empty; the view supplies its
                // actual notes and accounts for the child's offset and padding.
                const auto views = expandedClipParts(clip, true);
                for (size_t i = 0; i < views.size(); ++i)
                    if (std::any_of(views[i].notes.begin(), views[i].notes.end(), willSplit))
                        keepImplicitSeparationClock(clip.parts[i], views[i]);
            }
        }
        for (const auto& [id, cuts] : plan)
        {
            // Split near the middle of each remaining range. A long recorded trill
            // then copies each contour frame O(log cuts) times instead of once per cut.
            struct Range { juce::String id; size_t begin, end; double offset; };
            std::vector<Range> ranges{{id, 0, cuts.size(), 0.}};
            while (!ranges.empty())
            {
                auto range = std::move(ranges.back());
                ranges.pop_back();
                const auto mid = range.begin + (range.end - range.begin) / 2;
                const auto next = draft.splitNoteInternal(range.id, cuts[mid] - range.offset, true);
                if (next.isEmpty()) return {};
                created.push_back(next);
                if (mid + 1 < range.end) ranges.push_back({next, mid + 1, range.end, cuts[mid]});
                if (range.begin < mid) ranges.push_back({range.id, range.begin, mid, range.offset});
            }
        }
        pushUndoLocked();
        project = std::move(draft.project);
    }
    sendChangeMessage();
    return created;
}

bool ProjectModel::setNativeSeparationHard(const juce::String& leftId, const juce::String& rightId,
    bool hard, juce::String& error)
{
    error.clear();
    const juce::ScopedLock guard(lock);
    const auto seams = selectedSourceSeams(project, leftId, rightId, {}, error);
    if (seams.empty()) return false;
    for (auto& track : project.tracks) for (auto& clip : track.clips)
    {
        auto left = std::find_if(clip.notes.begin(), clip.notes.end(), [&](const auto& n){ return n.id == leftId; });
        auto right = std::find_if(clip.notes.begin(), clip.notes.end(), [&](const auto& n){ return n.id == rightId; });
        if (left == clip.notes.end() || right == clip.notes.end()) continue;
        if (left->clipPartId != right->clipPartId)
        { error = "The notes do not belong to the same source segment"; return false; }
        if (hard ? !(left->connectedToNext && right->connectedToPrevious)
                 : (left->connectedToNext || right->connectedToPrevious
                    || left->originallySoftNextNoteId != rightId || right->originallySoftPreviousNoteId != leftId))
        { error = "Only a continuous source seam can be switched between soft and hard"; return false; }
        pushUndoLocked();
        left->originallySoftNextNoteId = rightId;
        right->originallySoftPreviousNoteId = leftId;
        left->connectedToNext = right->connectedToPrevious = !hard;
        sendChangeMessage();
        return true;
    }
    return false;
}

bool ProjectModel::moveNativeSeparations(const juce::String& leftId, const juce::String& rightId,
    double delta, const std::vector<juce::String>& selected, juce::String& error)
{
    error.clear();
    if (!std::isfinite(delta) || std::abs(delta) < 1.e-7) return false;
    {
        const juce::ScopedLock guard(lock);
        auto seams = selectedSourceSeams(project, leftId, rightId, selected, error);
        if (seams.empty()) return false;
        // For a selected chain move its leading edge first, so the intermediate
        // state cannot shrink a note whose two edges both move by the same amount.
        std::stable_sort(seams.begin(), seams.end(), [delta](const auto& a, const auto& b) {
            return delta > 0 ? a.time > b.time : a.time < b.time;
        });
        ProjectData draft = project;
        for (const auto& seam : seams)
        {
            bool applied = false;
            for (auto& track : draft.tracks) for (auto& clip : track.clips)
            {
                auto left = std::find_if(clip.notes.begin(), clip.notes.end(), [&](const auto& n){return n.id == seam.left;});
                if (left == clip.notes.end()) continue;
                auto right = std::find_if(clip.notes.begin(), clip.notes.end(), [&](const auto& n){return n.id == seam.right;});
                if (right == clip.notes.end() || left->clipPartId != right->clipPartId
                    || left->durationSeconds + delta <= std::max(.01,left->consonantSeconds)
                    || right->durationSeconds - delta <= std::max(.01,right->consonantSeconds))
                { error = "Boundary is outside note support"; return false; }
                auto plan = planNativeNoteTrim(clip, seam.left, delta, false);
                if (!plan || std::abs(plan->delta - delta) > 1.e-7)
                { error = "Moving the boundary requires a continuous recording"; return false; }
                const auto shiftedRight = std::find_if(plan->clip.notes.begin(), plan->clip.notes.end(),
                    [&](const auto& n) { return n.id == seam.right; });
                if (shiftedRight == plan->clip.notes.end()
                    || std::abs(plan->clip.startSeconds + shiftedRight->startSeconds - seam.time - delta) > 1.e-7)
                { error = "The notes do not share one movable recording boundary"; return false; }
                clip = std::move(plan->clip);
                applied = true;
                break;
            }
            if (!applied) return false;
        }
        pushUndoLocked();
        project = std::move(draft);
    }
    sendChangeMessage();
    return true;
}

std::vector<juce::String> ProjectModel::removeNativeSeparations(const juce::String& leftId,
    const juce::String& rightId, const std::vector<juce::String>& selected)
{
    std::vector<juce::String> kept;
    {
        const juce::ScopedLock guard(lock);
        juce::String error;
        auto seams = selectedSourceSeams(project, leftId, rightId, selected, error);
        if (seams.empty()) return {};
        std::stable_sort(seams.begin(), seams.end(), [](const auto& a, const auto& b) { return a.time > b.time; });
        ProjectModel draft;
        draft.project = project;
        draft.suppressNestedUndo = true;
        for (const auto& seam : seams)
        {
            if (draft.joinNativeNotes(seam.left, seam.right) != seam.left) return {};
            std::erase(kept, seam.right);
            kept.push_back(seam.left);
        }
        pushUndoLocked();
        project = std::move(draft.project);
    }
    sendChangeMessage();
    return kept;
}
