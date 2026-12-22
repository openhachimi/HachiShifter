// Native phrase capture and insertion, adapted from openhachimi/HachiShifter dev 1f89c43.
namespace hachi
{
// Preserve the exact same curves and source clocks used by normal project files.
juce::MemoryBlock ProjectModel::encodeFavourite(const ProjectData& phrase)
{
    juce::MemoryOutputStream output;
    snapshotTree(phrase, {}).writeToStream(output);
    return output.getMemoryBlock();
}

bool ProjectModel::decodeFavourite(const juce::MemoryBlock& bytes, ProjectData& phrase, juce::String& error)
{
    auto tree = projectio::validatedTree(bytes);
    if (!tree.hasType("HachiShifterProject"))
    {
        error = "Invalid collection project data";
        return false;
    }
    phrase = fromValueTree(tree, {});
    return true;
}

bool ProjectModel::captureTuningFragment(const ProjectData& project, const juce::String& trackId,
    const std::vector<juce::String>& noteIds, ProjectData& fragment, juce::String& error)
{
    error.clear();
    fragment = {};
    if (noteIds.empty()) { error = "Select at least one note to capture"; return false; }
    const TrackData* track = nullptr;
    for (const auto& candidate : project.tracks) if (candidate.id == trackId) track = &candidate;
    if (!track) { error = "The capture track no longer exists"; return false; }
    if (!trackShowsAllNativeRegions(*track) || track->referenceOnly) { error = "Select an editable native tuning track"; return false; }
    const std::set<juce::String> wanted(noteIds.begin(), noteIds.end());
    // Use the editor's native clipboard to slice the physical recording and its
    // time map as well as the notes. A gap in the selection must stay silent.
    auto audio = copyNativeAudioNotes(project, noteIds, trackId);
    std::set<juce::String> seen;
    for (const auto& clip : audio.clips)
        for (const auto& note : clip.notes) seen.insert(note.id);
    if (seen != wanted) { error = "Some selected notes have no available source recording"; return false; }
    TrackData captured;
    captured.id = "fragment-track";
    captured.name = track->name;
    configureNewTrackType(captured, TrackType::hachi);
    captured.pitchAlgorithm = track->pitchAlgorithm;
    captured.renderOrder=track->renderOrder;captured.mergeContiguousSource=track->mergeContiguousSource;
    captured.mld5RenderPolicyInitialized=track->mld5RenderPolicyInitialized;
    captured.mld5UseNativeGrid=track->mld5UseNativeGrid;captured.stretchAlgorithm=track->stretchAlgorithm;
    captured.referencePitchHz=track->referencePitchHz;captured.normalizeVolume=track->normalizeVolume;
    captured.smoothOverlaps=track->smoothOverlaps;
    captured.nativeNsfAudio = track->nativeNsfAudio;
    captured.utauGlobalFlags = track->utauGlobalFlags;
    captured.clips = std::move(audio.clips);
    fragment.nativeConnections = std::move(audio.connections);
    // The clipboard offsets the boundary. Absolute envelope and pitch points
    // also live on the project clock, while relative curves stay untouched.
    for (auto& edge : fragment.nativeConnections)
    {
        if (!edge.pitchCurveEndpointRelative)
            for (auto& point : edge.pitchCurve) point.timeSeconds -= audio.originSeconds;
        for (auto& point : edge.amplitudeCurve) point.timeSeconds -= audio.originSeconds;
    }
    for (const auto& group : track->nativeVirtualGroups)
        if (!group.orderedNoteIds.empty() && std::all_of(group.orderedNoteIds.begin(), group.orderedNoteIds.end(),
            [&](const auto& id){ return wanted.contains(id); }))
            captured.nativeVirtualGroups.push_back(group);
    fragment.referencePitchHz = project.referencePitchHz;
    fragment.tracks.push_back(std::move(captured));
    fragment.bpm = project.bpm;
    fragment.numerator = project.numerator;
    fragment.denominator = project.denominator;
    return true;
}
juce::String ProjectModel::applyTuningFragment(const ProjectData& fragment,
    const juce::String& trackId, double atSeconds, juce::String& error)
{
    error.clear();
    if (!std::isfinite(atSeconds) || atSeconds < 0) { error = "Invalid placement position"; return {}; }
    if (fragment.tracks.empty() || fragment.tracks.front().clips.empty())
    { error = "That favourite has no content"; return {}; }
    juce::String firstClipId;
    const juce::ScopedLock guard(lock);
    std::size_t targetIndex = 0; bool haveTarget = false;
    for (std::size_t i = 0; i < project.tracks.size(); ++i) if (project.tracks[i].id == trackId) { targetIndex = i; haveTarget = true; }
    if (!haveTarget) { error = "The target track no longer exists"; return {}; }
    if (!trackShowsAllNativeRegions(project.tracks[targetIndex])||project.tracks[targetIndex].referenceOnly)
    { error = "Select an editable native tuning track"; return {}; }
    // Place the earliest selected NOTE at atSeconds (clips keep their offsets).
    double earliest = 0; bool haveEarliest = false;
    for (const auto& clip : fragment.tracks.front().clips)
    {
        const auto consider = [&](double start) { if (!haveEarliest || start < earliest) { earliest = start; haveEarliest = true; } };
        for (const auto& note : clip.notes) consider(clip.startSeconds + note.startSeconds);
        for (const auto& part : clip.parts) for (const auto& note : part.notes) consider(clip.startSeconds + part.startSeconds + note.startSeconds);
    }
    if (!haveEarliest) { error = "That favourite has no notes"; return {}; }
    // Preserve the onset before the first note, even when pasting at time zero.
    // Honour the same overlap setting as ordinary native paste.
    const auto shift = nativePasteStart(project.tracks[targetIndex], fragment.tracks.front().clips,
                                        std::max(0., atSeconds - earliest));
    std::map<juce::String,juce::String> noteIds,usageIds,pitchIds;
    const auto fresh=[&](auto& ids,const auto& old,const char* kind)->juce::String{
        if(old.isEmpty())return {};auto& value=ids[old];if(value.isEmpty())value=makeId(kind);return value;};
    const auto registerNotes=[&](const auto& notes){for(const auto& n:notes)
        if(n.id.isEmpty()||!noteIds.emplace(n.id,makeId("note")).second)return false;return true;};
    for(const auto& c:fragment.tracks.front().clips)
    {
        if(!registerNotes(c.notes)){error="Duplicate favourite note identity";return {};}
        for(const auto& part:c.parts)if(!registerNotes(part.notes)){error="Duplicate favourite part note identity";return {};}
    }
    auto edges=fragment.nativeConnections;auto groups=fragment.tracks.front().nativeVirtualGroups;
    const auto mapId=[&](juce::String& id){const auto it=noteIds.find(id);if(it==noteIds.end())return false;id=it->second;return true;};
    const auto remapEdge=[&](auto& edge){return mapId(edge.leftNoteId)&&mapId(edge.rightNoteId);};
    const auto invalid=[&](){error="Favourite contains a disconnected note reference";return juce::String{};};
    for(auto& edge:edges)
    {
        if(!remapEdge(edge))return invalid();edge.id=makeId("connection");edge.boundarySeconds+=shift;
        if(!edge.pitchCurveEndpointRelative)for(auto& p:edge.pitchCurve)p.timeSeconds+=shift;
        for(auto& p:edge.amplitudeCurve)p.timeSeconds+=shift;
    }
    for(auto& g:groups)
    {
        g.id = makeId("virtual");
        for (auto& id : g.orderedNoteIds) if (!mapId(id)) return invalid();
    }
    const auto remapNote=[&](NoteData& n){
        n.id=noteIds.at(n.id);
        for(auto* id:{&n.melodyneVowelNoteId,&n.originallySoftPreviousNoteId,&n.originallySoftNextNoteId})if(!mapId(*id))id->clear();
    };
    const auto remapOwner=[&](ClipData& owner){owner.materialSourceUsageGroupId=fresh(usageIds,owner.materialSourceUsageGroupId,"usage");
        owner.nativePitchGroupId=fresh(pitchIds,owner.nativePitchGroupId,"pitch");};
    std::vector<ClipData> placed;
    // Fresh identities so the same favourite can be placed many times; every
    // clipPartId bind is remapped to its part's fresh id.
    for (const auto& source : fragment.tracks.front().clips)
    {
        ClipData clip = source;
        clip.id = makeId("clip");
        remapOwner(clip);
        clip.startSeconds = std::max(0.0, source.startSeconds + shift);
        if (firstClipId.isEmpty()) firstClipId = clip.id;
        std::map<juce::String, juce::String> partIds;
        for (auto& part : clip.parts)
        {
            const auto fresh = makeId("part");
            partIds[part.id] = fresh;
            part.id = fresh;
            remapOwner(part);
            for (auto& note : part.notes){remapNote(note);if(note.clipPartId.isNotEmpty())note.clipPartId=fresh;}
        }
        for (auto& note : clip.notes)
        {
            remapNote(note);
            if (note.clipPartId.isNotEmpty())
            {
                const auto mapped = partIds.find(note.clipPartId);
                if(mapped==partIds.end())return invalid();note.clipPartId=mapped->second;
            }
        }
        placed.push_back(std::move(clip));
    }
    pushUndoLocked();
    for(auto& c:placed)project.tracks[targetIndex].clips.push_back(std::move(c));
    for(auto& e:edges)project.nativeConnections.push_back(std::move(e));
    for (auto& g : groups) project.tracks[targetIndex].nativeVirtualGroups.push_back(std::move(g));
    sendChangeMessage();
    return firstClipId;
}

}
