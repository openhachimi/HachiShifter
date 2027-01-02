// Included inside namespace hachi by ProjectModel.cpp. Splice lanes are a view
// of native physical clips, not a second mixer or an alternate note store.
namespace splice
{
static bool reject(juce::String& error, const juce::String& reason)
{
    error = reason;
    return false;
}

static bool validLane(const std::vector<SpliceKind>& lanes, int lane)
{
    return lane >= 0 && static_cast<std::size_t>(lane) < lanes.size();
}

static TrackData* target(ProjectData& data, const juce::String& id, juce::String& error)
{
    error.clear();
    for (auto& track : data.tracks)
        if (track.id == id && trackShowsAllNativeRegions(track))
            return &track;
    error = "Select an editable native tuning track.";
    return nullptr;
}

static bool isolated(const ProjectData& data, const ClipData& clip)
{
    if (clip.sourceFile == juce::File{} || !clip.parts.empty() || clip.notes.size() != 1
        || clip.nativeAudioLinked || clip.nativePitchGroupId.isNotEmpty()
        || clip.glideConnectedToNext || clip.glideConnectedFromPrevious || clip.materialSourceAnalysisPending
        || clip.nativeSourcePitchPending || clip.followsWrenchRegions || clip.mld5OriginalAnalysis) return false;
    const auto& note = clip.notes.front();
    if (note.clipPartId.isNotEmpty() || note.connectedToNext || note.connectedToPrevious
        || note.nativeScoreMaterialAligned || note.melodyneVowelNoteId.isNotEmpty()) return false;
    for (const auto& link : data.nativeConnections)
        if (link.leftNoteId == note.id || link.rightNoteId == note.id) return false;
    for (const auto& group : data.nativeVirtualGroups)
        if (std::find(group.orderedNoteIds.begin(), group.orderedNoteIds.end(), note.id) != group.orderedNoteIds.end()) return false;
    for (const auto& logical : data.logicalTransitions)
        if (logical.evidence.frontNoteId == note.id || logical.evidence.backNoteId == note.id) return false;
    for (const auto& merge : data.consonantMerges)
        if (merge.mergedClipId == clip.id || merge.onsetClipId == clip.id) return false;
    return true;
}

static ClipData* sample(ProjectData& data, TrackData* track, const juce::String& id, juce::String& error)
{
    if (!track) return nullptr;
    for (auto& clip : track->clips)
        if (clip.id == id && isolated(data, clip) && validLane(track->spliceLanes, clip.spliceLane)) return &clip;
    error = "Select an independent single-note sample. Edit linked notes in the native editor.";
    return nullptr;
}

static bool validControls(double start, double length, double gain, double in, double out)
{
    return std::isfinite(start) && start >= 0 && std::isfinite(length) && length >= .01
        && std::isfinite(start + length) && start + length > start && gain >= 0 && gain <= 4
        && in >= 0 && in <= length && out >= 0 && out <= length;
}

static bool fullSample(const ClipData& c)
{
    return c.notes.size() == 1 && std::abs(c.notes.front().startSeconds) < 1.e-8
        && std::abs(c.notes.front().durationSeconds - c.durationSeconds) < 1.e-8
        && std::abs(c.audioStartSeconds) < 1.e-8 && std::abs(c.audioLength() - c.durationSeconds) < 1.e-8
        && c.sourceOffsetSeconds >= 0 && c.sourceDurationSeconds > 0
        && std::isfinite(c.sourceOffsetSeconds + c.sourceDurationSeconds);
}

static bool direct(const ClipData& c)
{
    return fullSample(c) && std::abs(c.durationSeconds - c.sourceDurationSeconds) < 1.e-8
        && std::all_of(c.sourceTimeMap.begin(), c.sourceTimeMap.end(), [](const auto& p)
           { return std::abs(p.targetSeconds - p.sourceSeconds) < 1.e-8; });
}

static bool validSourceMap(const ClipData& c)
{
    if (c.sourceTimeMap.empty()) return true;
    if (c.sourceTimeMap.size() < 2) return false;
    double targetTime = -1, sourceTime = -1;
    for (const auto& point : c.sourceTimeMap)
    {
        if (!(point.targetSeconds > targetTime && point.targetSeconds >= 0 && point.targetSeconds <= c.durationSeconds + 1.e-8
            && point.sourceSeconds > sourceTime && point.sourceSeconds >= 0 && point.sourceSeconds <= c.sourceDurationSeconds + 1.e-8))
            return false;
        targetTime = point.targetSeconds;
        sourceTime = point.sourceSeconds;
    }
    return true;
}

// Sweep the original and proposed occupancy together. A pre-existing triple
// remains editable, but cannot grow or be transferred into a new time range.
struct Occupancy
{
    struct Event { double time; int before, after; };
    std::vector<Event> events;

    void add(double from, double length, int before, int after)
    {
        if (!(length > 0) || !std::isfinite(from) || !std::isfinite(from + length)) return;
        events.push_back({from, before, after});
        events.push_back({from + length, -before, -after});
    }

    bool allowed(const TrackData& track, const ClipData* replacing, juce::String& error)
    {
        for (const auto& clip : track.clips)
        {
            // Parent notes already have parent-local times (including part offsets).
            const int keep = &clip == replacing ? 0 : 1;
            for (const auto& n : clip.notes) add(clip.startSeconds + n.startSeconds, n.durationSeconds, 1, keep);
            for (const auto& part : clip.parts)
                for (const auto& n : part.notes)
                    add(clip.startSeconds + part.startSeconds + n.startSeconds, n.durationSeconds, 1, keep);
        }
        return check(error);
    }

    bool check(juce::String& error)
    {
        std::sort(events.begin(), events.end(), [](auto a, auto b) { return a.time < b.time; });
        int oldCount = 0, newCount = 0;
        for (std::size_t i = 0; i < events.size();)
        {
            const double at = events[i].time;
            do { oldCount += events[i].before; newCount += events[i].after; ++i; }
            while (i < events.size() && events[i].time - at < 1.e-9);
            if (newCount > 2 && newCount > oldCount)
                return reject(error, "At most two notes may overlap across all splice lanes.");
        }
        return true;
    }
};

// The only extensible interval is a vowel body. For V-C material the
// explicit transition middle is the end of V, never an inferred midpoint.
static bool retimeOwner(ClipData& owner,NoteData& note,double localStart,double length,juce::String& error)
{
    const auto old=nativeClipClock(owner);
    if(old.size()<2)return reject(error,"Missing sample clock");
    const auto body=vowelBody(owner,note,localStart,old);
    const auto from=body.getStart(),to=body.getEnd();
    const auto delta=length-note.durationSeconds;
    if(to-from<=1.e-8||to-from+delta<.001)return reject(error,"splice.noVowel");
    const auto warp=[&](double t){return warpVowel(t,from,to,delta);};
    const auto local=[&](double t){return warp(localStart+t)-localStart;};
    const std::vector<double> cuts{from-localStart,to-localStart};
    auto points=[&](auto& curve){std::vector<PitchCurveEditPoint> out;if(!warpNativePitchCurveExact(curve,cuts,local,out))return false;curve=std::move(out);return true;};
    std::vector<PitchPoint> contour;
    if(!NativeF0Curve::warp(note.sourceF0,note.durationSeconds,cuts,local))return reject(error,"Cannot warp source F0");
    if(!warpNativeSourceContourExact(note,cuts,local,contour)||!points(note.pitchControlPoints)||!points(note.nativeAuthorPitchBaseline)
        ||!points(note.diffSingerPitchReference)||!points(note.diffSingerPitchOffset)||!warpNativeAmplitudeEnvelopeExact(note.amplitudeEnvelope,cuts,local))
        return reject(error,"Cannot preserve the sample curve");
    note.contour=std::move(contour);for(auto& p:note.sibilantMarkers)p=local(p);
    for(auto& curve:note.utauFlagCurves)for(auto& p:curve.points)p.timeSeconds=local(p.timeSeconds);
    auto map=old;
    for(auto t:{from,to})if(std::none_of(map.begin(),map.end(),[&](const auto& p){return std::abs(p.targetSeconds-t)<1.e-9;}))map.push_back({t,nativeSourceTimeAt(old,t)});
    std::sort(map.begin(),map.end(),[](const auto& a,const auto& b){return a.targetSeconds<b.targetSeconds;});
    for(auto& p:map)p.targetSeconds=warp(p.targetSeconds);
    for(size_t i=1;i<map.size();++i)if(!(map[i].targetSeconds>map[i-1].targetSeconds&&map[i].sourceSeconds>map[i-1].sourceSeconds))return reject(error,"Invalid sample clock");
    owner.sourceTimeMap=std::move(map);
    for(auto& p:owner.nativeTrimClock)p.targetSeconds=warp(p.targetSeconds);
    for(auto& p:owner.gainEnvelope)p.timeSeconds=warp(p.timeSeconds);
    for(auto& layer:owner.inheritedGainEnvelopes)for(auto& p:layer)p.timeSeconds=warp(p.timeSeconds);
    if(owner.audioDurationSeconds>=0.)owner.audioDurationSeconds=warp(owner.audioStartSeconds+owner.audioDurationSeconds)-owner.audioStartSeconds;
    owner.durationSeconds=warp(owner.durationSeconds);note.durationSeconds=length;
    return true;
}

static void sortClips(TrackData& track)
{
    std::stable_sort(track.clips.begin(), track.clips.end(), [](const auto& a, const auto& b)
        { return a.startSeconds < b.startSeconds; });
}
} // namespace splice

bool ProjectModel::setSpliceLanes(const juce::String& trackId, const std::vector<SpliceKind>& lanes, juce::String& error)
{
    const juce::ScopedLock guard(lock);
    auto* track = splice::target(project, trackId, error);
    if (!track) return false;
    if (lanes.empty() || lanes.size() > 3 || std::any_of(lanes.begin(), lanes.end(), [](auto kind)
        { return kind != SpliceKind::normal && kind != SpliceKind::transition && kind != SpliceKind::raw; }))
        return splice::reject(error, "Choose one to three valid splice lanes.");
    if (lanes == track->spliceLanes) return true;
    for (const auto& clip : track->clips)
    {
        if (!splice::validLane(lanes, clip.spliceLane)) return splice::reject(error, "Empty the lane before removing it.");
        const bool raw = lanes[static_cast<std::size_t>(clip.spliceLane)] == SpliceKind::raw;
        if (raw != isRawSpliceClip(*track, clip) && (!splice::isolated(project, clip) || !splice::direct(clip)
            || !clip.sourceFile.existsAsFile()))
            return splice::reject(error, "Raw conversion requires independent samples at original speed.");
    }
    pushUndoLocked();
    for (auto& clip : track->clips)
    {
        const bool raw = lanes[static_cast<std::size_t>(clip.spliceLane)] == SpliceKind::raw;
        if (raw != isRawSpliceClip(*track, clip)) clip.notes.front().nativeUnpitched = raw;
    }
    track->spliceLanes = lanes;
    track->spliceLayoutExplicit=true;
    sendChangeMessage();
    return true;
}

bool ProjectModel::insertSpliceClips(const juce::String& trackId, std::vector<ClipData> clips, juce::String& error)
{
    if (clips.empty()) return splice::reject(error, "No samples to insert.");
    // Read headers before taking the project lock, once per recording.
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::map<juce::String, double> lengths;
    for (auto& c : clips)
    {
        if (!splice::validControls(c.startSeconds, c.durationSeconds, c.gain, c.fadeInSeconds, c.fadeOutSeconds)
            || !splice::fullSample(c) || !splice::validSourceMap(c) || !c.sourceFile.existsAsFile())
            return splice::reject(error, "Each sample needs a readable recording and one full-length note (at least 10 ms).");
        auto& length = lengths[c.sourceFile.getFullPathName()];
        if (length == 0)
        {
            std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(c.sourceFile));
            if (!reader || !(reader->sampleRate > 0) || reader->lengthInSamples <= 0 || !reader->numChannels)
                return splice::reject(error, "Cannot read the sample recording: " + c.sourceFile.getFileName());
            length = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
        }
        if (c.sourceOffsetSeconds + c.sourceDurationSeconds > length + 1.e-8)
            return splice::reject(error, "Sample extends past the end of the recording.");
        if (c.id.isEmpty()) c.id = makeId("clip");
        if (c.notes.front().id.isEmpty()) c.notes.front().id = makeId("note");
        c.spliceImported = true;
    }
    const juce::ScopedLock guard(lock);
    auto* track = splice::target(project, trackId, error);
    if (!track) return false;
    std::set<juce::String> ids;
    for (const auto& t : project.tracks) for (const auto& c : t.clips)
    {
        ids.insert(c.id);
        for (const auto& n : c.notes) ids.insert(n.id);
        for (const auto& part : c.parts)
        {
            ids.insert(part.id);
            for (const auto& n : part.notes) ids.insert(n.id);
        }
    }
    splice::Occupancy occupancy;
    for (auto& c : clips)
    {
        if (!splice::validLane(track->spliceLanes, c.spliceLane) || !splice::isolated(project, c)
            || !ids.insert(c.id).second || !ids.insert(c.notes.front().id).second)
            return splice::reject(error, "Invalid lane, linked sample or duplicate sample identity.");
        if (isRawSpliceClip(*track, c))
        {
            if (!splice::direct(c)) return splice::reject(error, "Raw samples must play at original speed.");
            c.notes.front().nativeUnpitched = true;
        }
        occupancy.add(c.startSeconds, c.durationSeconds, 0, 1);
    }
    if (!occupancy.allowed(*track, nullptr, error)) return false;
    pushUndoLocked();
    for (auto& c : clips) track->clips.push_back(std::move(c));
    splice::sortClips(*track);
    sendChangeMessage();
    return true;
}

bool ProjectModel::editSpliceClip(const juce::String& trackId, const juce::String& clipId, int lane,
    double start, double duration, double gain, double fadeIn, double fadeOut,
    std::uint64_t expectedRevision, juce::String& error)
{
    const juce::ScopedLock guard(lock);
    if (revision != expectedRevision) return splice::reject(error, "Project changed during the gesture. Please retry.");
    auto* track = splice::target(project, trackId, error);
    auto* clip = splice::sample(project, track, clipId, error);
    if (!clip) return false;
    if (!splice::validLane(track->spliceLanes, lane) || !splice::validControls(start, duration, gain, fadeIn, fadeOut)
        || !splice::fullSample(*clip)) return splice::reject(error, "Invalid sample timing, level, fades or lane.");
    const bool raw = track->spliceLanes[static_cast<std::size_t>(lane)] == SpliceKind::raw;
    const bool wasRaw = isRawSpliceClip(*track, *clip);
    const bool stretch = std::abs(duration - clip->durationSeconds) > 1.e-9;
    if ((raw || wasRaw) && (stretch || !splice::direct(*clip) || (raw != wasRaw && !clip->sourceFile.existsAsFile())))
        return splice::reject(error, "Raw samples must play at original speed.");
    if (!stretch && start == clip->startSeconds && lane == clip->spliceLane && static_cast<float>(gain) == clip->gain
        && fadeIn == clip->fadeInSeconds && fadeOut == clip->fadeOutSeconds) return true;
    if (stretch || start != clip->startSeconds)
    {
        splice::Occupancy occupancy;
        occupancy.add(start, duration, 0, 1);
        if (!occupancy.allowed(*track, clip, error)) return false;
    }
    auto proposed = *clip;
    if (stretch)
    {
        if(!splice::retimeOwner(proposed,proposed.notes.front(),0.,duration,error))return false;
        if (std::abs(proposed.durationSeconds - duration) > 1.e-9 || !splice::fullSample(proposed))
            return splice::reject(error, "Cannot retime this sample safely.");
    }
    proposed.startSeconds = start;
    proposed.spliceLane = lane;
    proposed.spliceLaneAssigned=clip->spliceLaneAssigned||lane!=clip->spliceLane;
    if (raw != wasRaw) proposed.notes.front().nativeUnpitched = raw;
    proposed.gain = static_cast<float>(gain);
    proposed.fadeInSeconds = fadeIn;
    proposed.fadeOutSeconds = fadeOut;
    pushUndoLocked();
    *clip = std::move(proposed);
    splice::sortClips(*track);
    sendChangeMessage();
    return true;
}

bool ProjectModel::editSpliceNote(const juce::String& trackId,const juce::String& id,double start,double duration,
    double gain,double fadeIn,double fadeOut,std::uint64_t expected,juce::String& error)
{
    const juce::ScopedLock guard(lock);
    if(expected!=revision)return splice::reject(error,"splice.stale");
    auto* track=splice::target(project,trackId,error);if(!track)return false;
    for(auto& parent:track->clips)for(auto& n:parent.notes)if(n.id==id)
    {
        const auto shift=start-(parent.startSeconds+n.startSeconds);
        const bool stretch=std::abs(duration-n.durationSeconds)>1.e-9;
        if(!std::isfinite(start)||!std::isfinite(duration)||!std::isfinite(gain)||!std::isfinite(fadeIn)||!std::isfinite(fadeOut)
            ||start<0||duration<=0.||gain<0||gain>4||fadeIn<0||fadeOut<0)return splice::reject(error,"splice.blocked");
        if(!stretch&&std::abs(shift)<1.e-9)
        {
            if(n.gain==float(gain)&&n.spliceFadeIn==fadeIn&&n.spliceFadeOut==fadeOut)return true;
            pushUndoLocked();n.gain=float(gain);n.spliceFadeIn=fadeIn;n.spliceFadeOut=fadeOut;sendChangeMessage();return true;
        }
        if(duration<.01||isRawSpliceClip(*track,parent))return splice::reject(error,"splice.blocked");
        const auto edge=stretch?std::optional<bool>(std::abs(shift)>1.e-9):std::nullopt;
        const auto requested=stretch&&!edge.value_or(false)?duration-n.durationSeconds:shift;
        if(auto detached=editAcrossHardSeamsLocked({id},requested,0.f,edge,&error))
            return *detached;
        if((n.connectedToPrevious&&parent.glideConnectedFromPrevious)||(n.connectedToNext&&parent.glideConnectedToNext)){
            const auto mode=!stretch?NativeNoteTimeEdit::move:*edge?NativeNoteTimeEdit::leftEdge:NativeNoteTimeEdit::rightEdge;
            auto coupled=planNativeCoupledSelectionMove(*track,project.nativeVirtualGroups,{id},requested,0.f,error,mode);
            if(error.isNotEmpty())return false;
            if(coupled.applicable){
                if(coupled.replacements.empty())return splice::reject(error,"splice.blocked");
                pushUndoLocked();
                for(auto& [index,clip]:coupled.replacements)installTimingClip(track->clips[index],std::move(clip));
                sendChangeMessage();return true;
            }
        }
        const bool nested=!parent.parts.empty();
        const auto siblings=std::count_if(parent.notes.begin(),parent.notes.end(),[&](const auto& other){return !nested||other.clipPartId==n.clipPartId;});
        auto* owner=&parent;
        if(nested){const auto it=std::find_if(parent.parts.begin(),parent.parts.end(),[&](const auto& p){return p.id==n.clipPartId;});if(it==parent.parts.end())return splice::reject(error,"splice.blocked");owner=&*it;}
        if(siblings>1)
        {
            // A partial cut is not a new recording. Solve its own child clock
            // only, never all other WAVs sharing the arrangement container.
            auto physical=*owner;
            if(nested)
            {
                physical.notes.clear();physical.startSeconds+=parent.startSeconds;
                for(const auto& member:parent.notes)if(member.clipPartId==n.clipPartId)
                {auto& copy=physical.notes.emplace_back(member);copy.startSeconds-=owner->startSeconds;}
            }
            const auto mode=!stretch?NativeNoteTimeEdit::move:std::abs(shift)>1.e-9?NativeNoteTimeEdit::leftEdge:NativeNoteTimeEdit::rightEdge;
            const auto delta=mode==NativeNoteTimeEdit::rightEdge?duration-n.durationSeconds:shift;
            NativeSharedNaturalMemo memo;memo.spliceVowelsOnly=true;
            const auto lines=sharedPitchLines(*track);
            auto plan=planNativeNoteMove(physical,{id},delta,0.f,mode,true,&lines,&memo);
            if(!plan||std::abs(plan->delta)<1.e-9)return splice::reject(error,"splice.noVowel");
            auto proposed=std::move(plan->clip);
            if(nested)
            {
                proposed.startSeconds-=parent.startSeconds;
                if(proposed.startSeconds< -1.e-9)return splice::reject(error,"splice.blocked");
            }
            splice::Occupancy check;
            for(const auto& member:parent.notes)if(nested&&member.clipPartId!=n.clipPartId)
                check.add(parent.startSeconds+member.startSeconds,member.durationSeconds,0,1);
            for(auto& member:proposed.notes)
            {
                if(nested)member.startSeconds+=proposed.startSeconds;
                check.add((nested?parent.startSeconds:proposed.startSeconds)+member.startSeconds,member.durationSeconds,0,1);
            }
            if(!check.allowed(*track,&parent,error))return false;
            pushUndoLocked();
            if(nested)
            {
                for(auto& member:proposed.notes)for(auto& dest:parent.notes)if(dest.id==member.id){dest=std::move(member);break;}
                proposed.notes.clear();parent.durationSeconds=std::max(parent.durationSeconds,proposed.startSeconds+proposed.durationSeconds);
            }
            *owner=std::move(proposed);sendChangeMessage();return true;
        }
        if(owner->startSeconds+shift< -1.e-9)return splice::reject(error,"splice.blocked");
        splice::Occupancy sweep;
        for(const auto& other:parent.notes)sweep.add(parent.startSeconds+other.startSeconds+(other.id==id?shift:0.),other.id==id?duration:other.durationSeconds,0,1);
        if(!sweep.allowed(*track,&parent,error))return false;
        auto sample=*owner;auto edited=n;
        const auto local=n.startSeconds-(nested?owner->startSeconds:0.);
        if(stretch&&!splice::retimeOwner(sample,edited,local,duration,error))return false;
        sample.startSeconds=std::max(0.,sample.startSeconds+shift);
        if(nested)edited.startSeconds+=shift;
        if(edited.nativeScoreMaterialAligned){NativeScoreMaterialSupport support;if(!nativeScoreMaterialAudioSupportAt(edited,local,sample,nativeClipClock(sample),support,error))return false;}
        if(!nested)sample.notes.front()=edited;
        // Validate against the final physical owner, retaining the original
        // directed links. Never merge the entire parent into a virtual proxy.
        std::swap(*owner,sample);if(nested)std::swap(n,edited);
        bool valid=true;
        for(const auto& group:project.nativeVirtualGroups)if(group.trackId==trackId&&std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),id)!=group.orderedNoteIds.end())
        {
            NativeVirtualConnectionPlan plan;
            if(!resolveNativeVirtualGroup(*track,group,plan,error,NativeVirtualResolveMode::retainedConnection)||!nativeVirtualOwnersIndependentlyRenderable(*track,plan,error)){valid=false;break;}
        }
        if(nested)std::swap(n,edited);std::swap(*owner,sample);
        if(!valid)return false;
        pushUndoLocked();*owner=std::move(sample);
        if(nested){n=std::move(edited);parent.durationSeconds=std::max(parent.durationSeconds,owner->startSeconds+owner->durationSeconds);}
        sendChangeMessage();return true;
    }
    return splice::reject(error,"splice.stale");
}

bool ProjectModel::moveSpliceNotes(const juce::String& trackId,const std::vector<juce::String>& ids,double delta,
    std::optional<int> lane,std::uint64_t expected,juce::String& error)
{
    const juce::ScopedLock guard(lock);
    if(expected!=revision)return splice::reject(error,"splice.stale");
    auto* track=splice::target(project,trackId,error);if(!track)return false;
    if(!std::isfinite(delta)||ids.empty())return splice::reject(error,"splice.blocked");
    const std::set<juce::String> wanted(ids.begin(),ids.end());
    const auto picked=[&](const NoteData& n){return wanted.contains(n.id);};
    std::set<juce::String> touched;std::size_t count=0;bool whole=true;double earliest=std::numeric_limits<double>::infinity();
    for(const auto& c:track->clips)
    {
        const auto hits=std::count_if(c.notes.begin(),c.notes.end(),picked);if(!hits)continue;
        touched.insert(c.id);count+=std::size_t(hits);whole&=std::size_t(hits)==c.notes.size();earliest=std::min(earliest,c.startSeconds);
    }
    if(count!=wanted.size())return splice::reject(error,"splice.stale");
    const auto toRaw=[&](int i){return track->spliceLanes[std::size_t(i)]==SpliceKind::raw;};
    bool laneChanges=false;
    if(lane)
    {
        if(!splice::validLane(track->spliceLanes,*lane))return splice::reject(error,"splice.blocked");
        for(const auto& c:track->clips)if(touched.contains(c.id))
        {
            // Notes without an assigned lane are shown by their kind, so an
            // explicit choice is stored even when the number is the same.
            laneChanges|=c.spliceLane!=*lane||!c.spliceLaneAssigned;
            if(toRaw(*lane)!=isRawSpliceClip(*track,c)&&(!splice::isolated(project,c)||!splice::direct(c)||!c.sourceFile.existsAsFile()))
                return splice::reject(error,"splice.rawLinked");
        }
    }
    const bool shifts=std::abs(delta)>1.e-9;
    if(!laneChanges&&!shifts)return true;
    ProjectModel draft;draft.project=project;draft.suppressNestedUndo=true;
    if(shifts)
    {
        // Complete clips with no tie to an unselected note keep their timing
        // and simply move. Anything else uses the tuning view's note move.
        const auto split=[&](const juce::String& a,const juce::String& b){return a.isNotEmpty()&&b.isNotEmpty()&&wanted.contains(a)!=wanted.contains(b);};
        for(const auto& edge:project.nativeConnections)whole&=!split(edge.leftNoteId,edge.rightNoteId);
        for(const auto& link:project.logicalTransitions)whole&=!split(link.evidence.frontNoteId,link.evidence.backNoteId);
        for(const auto& group:project.nativeVirtualGroups)for(const auto& id:group.orderedNoteIds)whole&=!split(id,group.orderedNoteIds.front());
        for(const auto& c:track->clips)for(const auto& n:c.notes)if(picked(n))
            whole&=!(n.connectedToNext&&split(n.id,n.originallySoftNextNoteId))&&!(n.connectedToPrevious&&split(n.id,n.originallySoftPreviousNoteId));
        if(whole)
        {
            delta=std::max(delta,-earliest);
            if(std::abs(delta)<1.e-9&&!laneChanges)return splice::reject(error,"splice.blocked");
            for(auto& t:draft.project.tracks)if(t.id==trackId)for(auto& c:t.clips)if(touched.contains(c.id))c.startSeconds=std::max(0.,c.startSeconds+delta);
        }
        else if(!draft.moveNativeNotes(ids,delta,0.f,&error))
            return error.isNotEmpty()?false:splice::reject(error,"splice.blocked");
    }
    for(auto& t:draft.project.tracks)if(t.id==trackId)
    {
        if(shifts)
        {
            // Check the actual outcome for both whole-clip and coupled moves.
            splice::Occupancy occupancy;
            const auto addTrack=[&](const TrackData& state,int oldCount,int newCount){
                for(const auto& c:state.clips)
                {
                    for(const auto& n:c.notes)
                        occupancy.add(c.startSeconds+n.startSeconds,n.durationSeconds,oldCount,newCount);
                    for(const auto& part:c.parts)for(const auto& n:part.notes)
                        occupancy.add(c.startSeconds+part.startSeconds+n.startSeconds,n.durationSeconds,oldCount,newCount);
                }
            };
            addTrack(*track,1,0);
            addTrack(t,0,1);
            if(!occupancy.check(error))return false;
        }
        if(laneChanges)for(auto& c:t.clips)if(std::any_of(c.notes.begin(),c.notes.end(),picked))
        {
            const bool raw=toRaw(*lane);
            if(raw!=isRawSpliceClip(t,c))for(auto& n:c.notes)n.nativeUnpitched=raw;
            c.spliceLane=*lane;c.spliceLaneAssigned=true;
        }
        splice::sortClips(t);
    }
    pushUndoLocked();project=std::move(draft.project);sendChangeMessage();return true;
}

bool ProjectModel::removeSpliceClip(const juce::String& trackId, const juce::String& clipId, juce::String& error)
{
    const juce::ScopedLock guard(lock);
    auto* track = splice::target(project, trackId, error);
    auto* clip = splice::sample(project, track, clipId, error);
    if (!clip) return false;
    pushUndoLocked();
    track->clips.erase(track->clips.begin() + (clip - track->clips.data()));
    sendChangeMessage();
    return true;
}

bool ProjectModel::splitSpliceClip(const juce::String& trackId, const juce::String& clipId, double absoluteSeconds, juce::String& error)
{
    const juce::ScopedLock guard(lock);
    auto* track = splice::target(project, trackId, error);
    auto* clip = splice::sample(project, track, clipId, error);
    if (!clip) return false;
    if (!splice::fullSample(*clip) || !canSplitClipAt(clipId, absoluteSeconds))
        return splice::reject(error, "Keep at least 10 ms on each side of the cut.");
    // splitClipAt copies both lane fields and groups the underlying note and
    // source splits into one undo. The half-open note union does not change.
    return splitClipAt(clipId, absoluteSeconds).isNotEmpty() || splice::reject(error, "Cannot split this sample.");
}
