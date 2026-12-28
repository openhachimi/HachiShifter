// Included inside namespace hachi in PianoRollComponent.cpp.
// The asynchronous solver remains the authority for the release. Bound
// the immediate translation at the same fixed neighbours while it runs.
// Compute once per gesture, never copy a project or solve timing in paint.
void PianoRollComponent::prepareRecordingPreview(TimingSession& session) const
{
    for(const auto& track:snapshot.tracks)
    {
        if(!trackShowsAllNativeRegions(track))continue;
        std::set<juce::String> moving;
        bool whole=true;
        for(const auto& clip:track.clips)
        {
            if(!session.pendingOwners.contains(clip.id))continue;
            const auto selected=[&](const NoteData& n){return session.pendingNotes.contains(n.id);};
            if(clip.notes.empty()||!std::all_of(clip.notes.begin(),clip.notes.end(),selected))whole=false;
            if(!std::any_of(clip.notes.begin(),clip.notes.end(),selected))continue;
            moving.insert(clip.id);
        }
        if(dragMode!=DragMode::moveNativeNote||!whole||moving.empty())continue;
        const auto windows=nativeAudioWindows(track);
        double reach=1.;
        bool fixed=false;
        for(const auto& w:windows)
        {
            reach=std::max(reach,w.end+1.);
            if(moving.contains(w.owner))session.moveMin=std::max(session.moveMin,std::min(0.,-w.start));
            else fixed=true;
        }
        if(!fixed||track.allowNativeAudioOverlap)continue;
        const auto exempt=nativeVirtualOverlapExemptions(track,&snapshot.nativeVirtualGroups);
        const auto limit=[&](double delta){
            auto target=windows;
            for(auto& w:target)if(moving.contains(w.owner)){w.start+=delta;w.end+=delta;}
            return delta*nativeCollisionScale(windows,target,&exempt);
        };
        session.moveMin=std::max(session.moveMin,limit(-reach));
        session.moveMax=std::min(session.moveMax,limit(reach));
    }
}

void PianoRollComponent::drawNativeNoteWaveforms(juce::Graphics& g)
{
    if(sourceEditMode)return;
    const auto dirty=g.getClipBounds().expanded(3);
    for(const auto& track:snapshot.tracks)
    {
        if(!trackShowsAllNativeRegions(track)||trackUsesVoicebankSynthesis(track))continue;
        if(focusedTrack.isNotEmpty()&&track.id!=focusedTrack)continue;
        for(const auto* source:nativeAudioFocusOrder(track,selectedNote,focusedClip))
        {
            const auto& clip=*source;
            if(!clipIsVisible(track,clip))continue;
            const auto window=nativeRecordingWindow(clip,clip.startSeconds);
            if(window.isEmpty())continue;
            const bool moving=timingSession&&timingSession->busy&&timingSession->pendingOwners.contains(clip.id)
                &&std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& n){return timingSession->pendingNotes.contains(n.id);});
            if(!moving&&(timeToX(window.getStart())>dirty.getRight()||timeToX(window.getEnd())<dirty.getX()))continue;
            const auto* rendered=nativeRenderedPeaksFor(clip);
            const bool sourceInk=showNativeWaveforms||showWaveforms
                ||(showNativeRenderedWaveforms&&(moving||previewReplacedClipIds.contains(clip.id)));
            const auto found=thumbnails.find(clip.sourceFile.getFullPathName().toStdString());
            if(clip.notes.empty()||(!rendered&&(!sourceInk||found==thumbnails.end())))continue;
            const auto clock=nativeClipClock(clip);
            // Map the original clock with its target offset. The peak reader
            // needs only duration and source offset, never a copy of all notes.
            ClipData audio;
            audio.startSeconds=window.getStart();
            audio.durationSeconds=clip.audioLength();
            audio.sourceOffsetSeconds=clip.sourceOffsetSeconds;
            const auto map=!rendered?nativeSourceTimeMap(clip,audio.durationSeconds,clip.audioStartSeconds)
                                         :std::vector<SourceTimePoint>{};
            const auto height=rowHeight*(cleanNotes?1.65f:noteStyle==NoteStyle::rep?.78f:showWaveforms?4.f:2.4f);
            const auto opacity=track.muted||clip.muted?.30f:cleanNotes?.83f:.86f;
            // Draw only actual note ownership. No inferred lead, tail, or gap
            // can become a selectable recording in the piano roll.
            for(const auto& note:clip.notes)
            {
                if(note.durationSeconds<=1.e-9)continue;
                auto band=nativeNoteVisualSpan(note,clip,&clock);
                if(transitionInView(note)){band.transition=true;band.p=band.from;}
                band.from=std::max(band.from,window.getStart());
                band.to=std::min(band.to,window.getEnd());
                if(!materialOwnedStarts.empty()||!materialOwnedEnds.empty())
                {
                    const auto key=note.id.toStdString();
                    if(const auto at=materialOwnedStarts.find(key);at!=materialOwnedStarts.end())band.from=std::max(band.from,at->second);
                    if(const auto at=materialOwnedEnds.find(key);at!=materialOwnedEnds.end())band.to=std::min(band.to,at->second);
                }
                if(band.to<=band.from)continue;
                band.p=std::clamp(band.p,band.from,band.to);
                const auto intent=timeIntentTransform(clip,note);
                if(intent.isIdentity()&&(timeToX(band.to)<dirty.getX()||timeToX(band.from)>dirty.getRight()))continue;
                std::optional<juce::Graphics::ScopedSaveState> movingInk;
                if(!intent.isIdentity()){movingInk.emplace(g);g.addTransform(intent);}
                const bool selected=selectedNotes.contains(note.id.toStdString());
                const auto centre=midiToY(note.midiNote)+rowHeight*.5f;
                const auto h=height;
                const juce::Rectangle<float> bounds(timeToX(audio.startSeconds),centre-h*.5f,
                    static_cast<float>(audio.durationSeconds)*pixelsPerSecond,h);
                const auto drawPhase=[&](double first,double last,bool pre){
                    if(last<=first)return;
                    const juce::Graphics::ScopedSaveState save(g);
                    const auto thickness=cleanNotes?rowHeight*.78f:h;
                    if(!g.reduceClipRegion(juce::Rectangle<float>(timeToX(first),centre-thickness*.5f,
                        timeToX(last)-timeToX(first),thickness).getSmallestIntegerContainer()))return;
                    const auto phase=nativeNotePhaseColour(pre,band.transition,false);
                    if(rendered)drawNativeRenderedWaveform(g,*rendered,audio.durationSeconds,bounds,opacity,selected,phase);
                    else drawNativeSourceWaveform(g,*found->second,audio,map,bounds,opacity,selected,phase);
                };
                drawPhase(band.from,band.p,true);
                drawPhase(band.p,band.to,false);
            }
        }
    }
}
