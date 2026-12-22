// Adapted from HS-TimeHandles 0.27. MIT notice in docs/TimeHandles-LICENSE.txt.
// Positions are relative to the note. Clock coordinates belong to the recording,
// which may start inside a merged clip. Only the dragged interval is rescaled.
bool ProjectModel::editTimeHandle(const juce::String& noteId, double from, double to, bool release,
                                  std::uint64_t expectedRevision, juce::String& error)
{
    error.clear();
    const auto fail = [&](const char* key) { error = key; return false; };
    if (!std::isfinite(from) || !std::isfinite(to)) return fail("tool.timeHandleOutside");
    const juce::ScopedLock guard(lock);
    if (expectedRevision != revision) return fail("tool.timeHandleStale");
    constexpr double epsilon = 1.e-7;

    for (auto& track : project.tracks)
    {
        if (!trackShowsAllNativeRegions(track) || track.referenceOnly || track.accompaniment) continue;
        for (auto& clip : track.clips)
        {
            const auto found = std::find_if(clip.notes.begin(), clip.notes.end(),
                [&](const auto& n) { return n.id == noteId; });
            if (found == clip.notes.end()) continue;
            auto& note = *found;
            auto* owner = &clip;
            if (!clip.parts.empty())
            {
                const auto part = std::find_if(clip.parts.begin(), clip.parts.end(),
                    [&](const auto& item) { return item.id == note.clipPartId; });
                if (part == clip.parts.end()) return fail("tool.timeHandleSource");
                owner = &*part;
            }
            if (!clipIsRecording(*owner)) return fail("tool.timeHandleSource");
            const auto offset = owner == &clip ? 0.0 : owner->startSeconds;
            const auto onset = note.startSeconds - offset;
            const auto origin = onset + from;
            const auto atOrigin = [=](const SourceTimePoint& p)
            {
                return std::abs(p.targetSeconds - origin) < epsilon;
            };
            const auto pinned = std::find_if(owner->sourceTimeMap.begin(), owner->sourceTimeMap.end(),
                [&](const auto& p) { return p.userHandle && atOrigin(p); });
            if (release)
            {
                if (pinned == owner->sourceTimeMap.end()) return false;
                saveClipLocked(clip);
                pinned->userHandle = false;
                for (auto& p : owner->nativeTrimClock)
                    if (atOrigin(p)) p.userHandle = false;
                sendChangeMessage();
                return true;
            }
            const auto range = nativeTimeHandleRange(clip, note, from);
            if (std::min({ from - range.getStart(), range.getEnd() - from,
                           to - range.getStart(), range.getEnd() - to }) < 0.001 - epsilon)
                return fail("tool.timeHandleOutside");
            const bool moving = std::abs(to - from) >= epsilon;
            if (!moving && pinned != owner->sourceTimeMap.end()) return false;
            const auto left = onset + range.getStart(), right = onset + range.getEnd();
            const auto destination = onset + to;

            // Merged children store their notes in the parent. Materialise just
            // this part when deriving implicit attack timing and source F0.
            std::optional<ClipData> local;
            if (owner != &clip && (owner->sourceTimeMap.empty() || !owner->nativeSourcePitch))
            {
                local = *owner;
                local->notes.clear();
                for (const auto& n : clip.notes)
                    if (n.clipPartId == owner->id)
                    {
                        local->notes.push_back(n);
                        local->notes.back().startSeconds -= offset;
                    }
            }
            auto& recording = local ? *local : *owner;
            auto clock = nativeClipClock(recording);
            if (clock.size() < 2 || clock.front().targetSeconds > left + epsilon
                || clock.back().targetSeconds < right - epsilon)
                return fail("tool.timeHandleSource");

            const auto insertKnot = [&](double t, bool pin)
            {
                const auto it = std::lower_bound(clock.begin(), clock.end(), t - epsilon,
                    [](const auto& p, double target) { return p.targetSeconds < target; });
                if (it != clock.end() && std::abs(it->targetSeconds - t) <= epsilon)
                {
                    it->userHandle |= pin;
                    return;
                }
                const auto source = nativeSourceTimeAt(clock, t);
                clock.insert(it, SourceTimePoint{ t, source, pin });
            };
            insertKnot(origin, true);
            if (moving)
            {
                insertKnot(left, false);
                insertKnot(right, false);
            }
            const auto warp = [&](double t)
            {
                if (!moving || t <= left || t >= right) return t;
                return t <= origin ? left + (t - left) * (destination - left) / (origin - left)
                                    : right - (right - t) * (right - destination) / (right - origin);
            };
            for (auto& point : clock) point.targetSeconds = warp(point.targetSeconds);
            for (size_t i = 1; i < clock.size(); ++i)
                if (!(clock[i].targetSeconds - clock[i-1].targetSeconds > epsilon)
                    || !(clock[i].sourceSeconds - clock[i-1].sourceSeconds > epsilon))
                    return fail("tool.timeHandleOutside");

            saveClipLocked(clip);
            if (moving)
            {
                rememberNativeTrimSource(recording);
                const auto localTime = [&](double t) { return warp(onset + t) - onset; };
                for (auto& p : note.contour) p.timeSeconds = localTime(p.timeSeconds);
                for (auto& marker : note.sibilantMarkers) marker = localTime(marker);
                note.consonantSeconds = localTime(note.consonantSeconds);
                // Hand-drawn pitch and envelopes remain on the score clock.
            }
            recording.sourceTimeMap = std::move(clock);
            if (moving || !recording.nativeTrimClock.empty()) rememberNativeTrimSource(recording);
            if (local)
            {
                owner->sourceTimeMap = std::move(local->sourceTimeMap);
                owner->nativeTrimClock = std::move(local->nativeTrimClock);
                owner->nativeSourcePitch = std::move(local->nativeSourcePitch);
            }
            sendChangeMessage();
            return true;
        }
    }
    return fail("tool.timeHandleSource");
}
