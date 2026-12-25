// Included inside namespace hachi in ProjectModel.cpp. This is the score-native
static void mpdiag(const juce::String& line)
{
    const auto mpPath=juce::SystemStats::getEnvironmentVariable("HACHI_MATERIAL_TRACE",{});
    if(mpPath.isNotEmpty())juce::File(mpPath).appendText(juce::String(juce::Time::getMillisecondCounterHiRes(),3)+" [mp] "+line+"\n");
}// adapter of the existing replacement authority, not a second project/writer.
static bool manualPStartVowelBody(SampleRegionSetting& row,juce::String& error)
{
    if(!std::isfinite(row.alignmentSeconds)||row.alignmentSeconds<row.regionStartSeconds||row.alignmentSeconds>=row.regionEndSeconds)
    {error="Chosen pronunciation has no representable P-start vowel body";return false;}
    row.regionStartSeconds=row.alignmentSeconds;row.fixedDurationSeconds=0;row.overlapSeconds=0;row.role=NativeSegmentRole::vowel;
    row.segments.clear();row.nativePronunciationEdges.reset();row.nativeTransition.reset();row.pronunciationKind=PronunciationKind::normal;row.simplifiedConsonant=false;row.connectedNextRegionId.clear();return true;
}
ProjectModel::MaterialSourceReplacementReport ProjectModel::replaceNotesMaterialSources(
    const std::vector<MaterialSourceChoice>& choices,std::uint64_t expectedRevision,juce::String& error,bool apply)
{
    const bool manual=std::any_of(choices.begin(),choices.end(),[](const auto& c){return c.manualIndependentReplacement;});
    if(!manual)return replaceNotesMaterialSourcesPrepared(choices,expectedRevision,error,apply,false,{});
    MaterialSourceReplacementReport result;error.clear();
    const auto reject=[&](const juce::String& why){result.rejected=true;result.changed=false;result.pendingAnalysis=false;result.tickets.clear();result.ticket={};error=why;result.diagnostics.add(why);return result;};
    if(choices.empty()||std::any_of(choices.begin(),choices.end(),[](const auto& c){return !c.manualIndependentReplacement;}))return reject("Mixed automatic/manual source intents are not one independent manual transaction");
    const auto cancelled=[&]{return std::any_of(choices.begin(),choices.end(),[](const auto& c){return c.manualCancelled&&c.manualCancelled();});};
    if(cancelled())return reject("Independent manual replacement cancelled");
    mpdiag("manual begin");
    ProjectData before;std::uint64_t document=0;
    ProjectModel stage;
    {const juce::ScopedLock guard(lock);if(revision!=expectedRevision)return reject("The score changed before independent manual replacement");before=project;document=documentSerial;stage.materialSourceAnalysisCache=materialSourceAnalysisCache;}
    // These drafts belong to one document. Keep verified exact-ticket facts
    // across intermediate projections, unlike a real new/open operation.
    const auto restage=[&](ProjectData&& next){
        auto facts=std::move(stage.materialSourceAnalysisCache);
        stage.resetDocument(std::move(next));stage.materialSourceAnalysisCache=std::move(facts);
    };
    mpdiag("manual copied");
    const auto beforeSHA=canonicalStateFingerprint(before);
    mpdiag("manual before fingerprint ready");
    std::set<juce::String> selected,affected,affectedTracks,vowelOnly,preservedAux;
    // Notes whose artist source swap must follow the CHOSEN recording movement.
    std::set<juce::String> followSourcePitch;
    for(const auto& c:choices)if(c.followNewSourcePitch)followSourcePitch.insert(c.noteId);
    const auto noteAt=[](const ProjectData& d,const juce::String& id)->const NoteData*
    {const NoteData* found=nullptr;for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==id){if(found)return nullptr;found=&n;}return found;};
    for(const auto& c:choices)
    {
        if(!selected.insert(c.noteId).second)return reject("Duplicate independent manual note");bool found=false;
        for(const auto& t:before.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==c.noteId)
        {if(found||!trackShowsAllNativeRegions(t)||t.pitchAlgorithm==PitchAlgorithm::utau)return reject("Missing exact native manual target");found=true;affectedTracks.insert(t.id);
            if(n.materialLocalOverride&&!n.nativeTransition&&!n.nativeSegments.empty()&&std::all_of(n.nativeSegments.begin(),n.nativeSegments.end(),[](const auto& s){return s.role==NativeSegmentRole::vowel;}))vowelOnly.insert(n.id);}
        if(!found)return reject("Missing independent manual target");
    }
    const auto bridgeBoundaries=collectNativeManualMaterialBridgeBoundaries(before,selected);
    affected=selected;std::vector<NativeVirtualGroup> incident;
    for(const auto& g:before.nativeVirtualGroups)if(std::any_of(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),[&](const auto& id){return selected.count(id)!=0;}))
    {
        incident.push_back(g);affected.insert(g.orderedNoteIds.begin(),g.orderedNoteIds.end());
        // Every existing transition is retained in BOTH directions. Route order
        // is recorded here before placement; no nearest-time endpoint guessing.
        for(const auto& id:g.orderedNoteIds)if(const auto* n=noteAt(before,id);n&&n->pronunciationKind==PronunciationKind::transition)
        {preservedAux.insert(id);}
    }
    // Direct/native shared-line neighbours are part of the heard target too.
    bool grew=true;while(grew){grew=false;for(const auto& c:before.nativeConnections)if(affected.count(c.leftNoteId)||affected.count(c.rightNoteId))
    {grew|=affected.insert(c.leftNoteId).second;grew|=affected.insert(c.rightNoteId).second;}}
    // Only notes whose HEARD pitch can change need a frozen target: members of a
    // virtual group being removed and endpoints of a removed native connection.
    // A plainly selected note keeps its authored handles byte-for-byte, so a
    // source swap can never resample (and thus perturb) its own F0.
    std::set<juce::String> frozenOwn;
    std::set<juce::String> needsFreeze;
    for(const auto& g:incident)needsFreeze.insert(g.orderedNoteIds.begin(),g.orderedNoteIds.end());
    for(const auto& c:before.nativeConnections)if(affected.count(c.leftNoteId)||affected.count(c.rightNoteId))
    {needsFreeze.insert(c.leftNoteId);needsFreeze.insert(c.rightNoteId);}
    // No VC owns musical pitch, and an untouched neighbour's editable controls
    // must not be baked/replaced merely because its shared glide is regenerated.
    std::erase_if(needsFreeze,[&](const auto& id){return !selected.count(id)||preservedAux.count(id);});
    // An artist source swap must NOT be handed back the previous recording frozen
    // curve: the freeze/restore below wrote the old points straight back over the
    // cleared curve, which is why the displayed line never changed.
    for(const auto& id:followSourcePitch)needsFreeze.erase(id);
    for(const auto& id:affected)if(!needsFreeze.count(id)&&!followSourcePitch.count(id))frozenOwn.insert(id);
    struct Frozen{juce::String id,label,projection;double origin=0,duration=0,from=0,to=0;float midi=60;bool exact=false,bakedVibrato=false,preserveOwn=false;std::vector<PitchCurveEditPoint> points;std::function<float(double)> at;};
    std::vector<Frozen> frozen;std::size_t used=0;constexpr std::size_t budget=4000000;
    try
    {
        for(const auto& track:before.tracks)if(affectedTracks.count(track.id))
        {
            const auto lines=overlayNativeVirtualSingleLine(track,sharedPitchLines(track,before.nativeConnections),before.nativeVirtualGroups);
            std::set<const SharedPitchLine*> shared;for(const auto& [id,m]:lines.byNote)if(affected.count(id)&&m.line)shared.insert(m.line.get());
            for(const auto& [id,m]:lines.byNote)if(m.line&&shared.count(m.line.get()))affected.insert(id);
            // An isolated follow-new-source swap has no old pitch to freeze.
            // Preserve the shared-membership closure above, but do not project
            // every note of the track for an empty freeze set.
            if(needsFreeze.empty())continue;
            const auto host=AudioEngine::projectTrackNotePitch(track,before.nativeConnections);
            for(const auto& parent:track.clips)for(const auto& note:parent.notes)if(affected.count(note.id)&&!followSourcePitch.count(note.id))
            {
                if(cancelled())return reject("Independent manual replacement cancelled");
                // A selected note outside any affected connection keeps its own
                // authored curve untouched; freezing it would only resample it.
                if(!needsFreeze.count(note.id))continue;
                Frozen f;f.id=note.id;f.label=note.label;f.origin=parent.startSeconds+note.startSeconds;f.duration=note.durationSeconds;f.midi=note.midiNote;
                const auto h=std::find_if(host.begin(),host.end(),[&](const auto& p){return p.noteId==note.id;});
                const auto* member=lines.memberFor(note.id);const auto m=member?*member:SharedPitchLineMember{};
                auto base=h!=host.end()?h->continuousLocalCents:std::function<float(double)>{};const auto own=ownPitchPoints(note);
                f.projection=m.line&&(m.virtualSinglePitch||m.renderSharedCurve)&&!m.connectionPitchOnly?(m.virtualSinglePitch?"virtualSingle":"renderShared"):(base?"hostRendered":"ownFallback");
                f.at=[m,base,own,&note,origin=f.origin](double local)
                {
                    if(m.line&&(m.virtualSinglePitch||m.renderSharedCurve)&&!m.connectionPitchOnly)return m.line->midiAt(origin+local)+(m.virtualSinglePitch?0.f:float(vibratoCentsAt(note,std::clamp(local,0.,note.durationSeconds))/100.));
                    if(base)return note.midiNote+base(local)/100.f;
                    return (own.empty()?note.midiNote:evaluatePitchCurve(own,local))+float(vibratoCentsAt(note,std::clamp(local,0.,note.durationSeconds))/100.);
                };
                f.from=h!=host.end()?h->supportStartSeconds-f.origin:0.;f.to=h!=host.end()?h->supportEndSeconds-f.origin:note.durationSeconds;
                if(member&&member->virtualSinglePitch){f.from=std::min(f.from,member->drawFrom-f.origin);f.to=std::max(f.to,member->drawTo-f.origin);}
                if(!std::isfinite(f.from)||!std::isfinite(f.to)||f.to<=f.from||f.to-f.from>3600)return reject("Cannot represent the original complete manual pitch support");
                if(note.nativePitchHandlesPlaced&&note.pitchControlPoints.size()>1&&!m.virtualSinglePitch&&!m.renderSharedCurve&&!m.nativeSharedCurve&&m.connectionPitchWindows.empty())
                {f.points=note.pitchControlPoints;f.exact=true;f.preserveOwn=true;}
                else if(!m.line&&!base&&note.pitchControlPoints.size()>1&&!m.virtualSinglePitch&&!m.renderSharedCurve&&!m.nativeSharedCurve&&m.connectionPitchWindows.empty())
                {
                    // No connected/shared target and no host packet: this note's own
                    // authored handles ARE the heard pitch, so keep the exact stored
                    // points (Bezier shapes included) instead of re-sampling them.
                    f.points=note.pitchControlPoints;f.exact=true;f.preserveOwn=true;
                }
                else if(m.line&&(m.virtualSinglePitch||m.renderSharedCurve)&&!m.connectionPitchOnly&&!m.line->pieces.empty())
                {
                    bool exact=true;const auto from=f.origin+f.from,to=f.origin+f.to;
                    for(std::size_t j=0;j<m.line->pieces.size();++j)
                    {
                        const auto& piece=m.line->pieces[j];const auto a=std::max(from,j?piece.from:from),b=std::min(to,j+1<m.line->pieces.size()?m.line->pieces[j+1].from:to);
                        if(b<=a)continue;std::vector<PitchCurveEditPoint> sliced;
                        if(!sliceNativePitchCurve(piece.points,a,b,sliced)){exact=false;break;}
                        for(auto point:sliced){point.timeSeconds+=a-f.origin;f.points.push_back(point);}
                    }
                    f.exact=exact&&f.points.size()>1;f.bakedVibrato=m.virtualSinglePitch;
                    if(!f.exact)f.points.clear();
                }
                if(f.exact)
                {if(f.points.size()>budget-used)return reject("Exact connected pitch preservation exceeds point budget");used+=f.points.size();frozen.push_back(std::move(f));continue;}
                f.bakedVibrato=true; // procedural host packet fallback, explicitly not editable-control identity
                std::vector<double> times{f.from,f.to,0.,f.duration};const auto steps=std::size_t(std::ceil((f.to-f.from)/.005));
                if(steps>budget-used)return reject("Independent manual pitch freeze exceeds point budget");
                for(std::size_t i=0;i<=steps;++i)times.push_back(f.from+(f.to-f.from)*i/std::max(std::size_t(1),steps));
                if(m.line)for(const auto t:m.line->cornersBetween(f.origin+f.from,f.origin+f.to))times.push_back(t-f.origin);
                if(h!=host.end())for(const auto& p:h->sampledLocalCents)times.push_back(p.timeSeconds);
                std::sort(times.begin(),times.end());times.erase(std::unique(times.begin(),times.end()),times.end());
                const auto append=[&](double t)->bool{const auto midi=f.at(t);if(!std::isfinite(midi)||midi<0||midi>127||used>=budget)return false;f.points.push_back({t,midi,PitchCurveShape::linear});++used;return true;};
                if(!append(times.front()))return reject("Nonfinite/out-of-range manual pitch target");
                std::function<bool(double,double,int)> refine;
                refine=[&](double a,double b,int depth)
                {
                    const auto va=f.at(a),vb=f.at(b);bool exact=true;
                    for(const auto u:{.25,.5,.75})if(std::abs(f.at(a+(b-a)*u)-(va+(vb-va)*float(u)))>.0001f){exact=false;break;}
                    if(!exact&&depth<24&&b-a>1.e-7){const auto mid=(a+b)*.5;return refine(a,mid,depth+1)&&refine(mid,b,depth+1);}
                    return exact&&append(b);
                };
                for(std::size_t i=1;i<times.size();++i)if(!refine(times[i-1],times[i],0))return reject("Original connected pitch cannot be frozen within 0.02 cent/budget");
                frozen.push_back(std::move(f));
            }
        }
    }
    catch(const std::exception& e){return reject("Independent manual original-pitch projection failed: "+juce::String(e.what()));}
    mpdiag("manual original pitch ready");
    auto candidate=before;
    for(auto& t:candidate.tracks)for(auto& p:t.clips)for(auto& n:p.notes)if(const auto f=std::find_if(frozen.begin(),frozen.end(),[&](const auto& x){return x.id==n.id;});f!=frozen.end())
    {if(!f->preserveOwn){n.pitchControlPoints=f->points;n.nativePitchHandlesPlaced=true;n.pitchSupportAuthored=true;n.nativeIndependentPitch=false;n.materialTargetPitchLocked=true;}n.nativeSourceTrendTranspose=false;if(f->bakedVibrato)n.vibratoEnabled=false;n.utauAutoPitchTransition=false;}
    restage(std::move(candidate));
    for(const auto& id:selected)stage.setNoteMaterialLocalOverride(id,false);
    for(const auto& g:incident)if(!stage.removeNativeVirtualConnection(g.id,error))return reject(error);
    // The prepared adapter separates selected physical ownership using actual
    // source supports below. Generic disconnect cuts at score rectangles and
    // would discard the unchanged next CV's preuttered consonant.
    auto staged=stage.snapshot();
    std::erase_if(staged.nativeConnections,[&](const auto& c){return selected.count(c.leftNoteId)||selected.count(c.rightNoteId);});
    for(auto& t:staged.tracks)for(auto& p:t.clips)for(auto& n:p.notes)
    {
        if(selected.count(n.id)){n.connectedToPrevious=n.connectedToNext=false;n.utauAutoPitchTransition=false;n.materialConnectedNextRegionId.clear();}
        // The old left row must no longer claim ownership of a replaced right row.
        for(const auto& edge:bridgeBoundaries)
        {
            if(n.id==edge.leftNoteId){n.connectedToNext=false;n.materialConnectedNextRegionId.clear();}
            if(n.id==edge.rightNoteId)n.connectedToPrevious=false;
        }
    }
    restage(std::move(staged));
    mpdiag("manual routes detached");
        auto inner=choices;for(auto& c:inner){c.preserveAuthoredTarget=false;c.automaticQuality={};}
    result=stage.replaceNotesMaterialSourcesPrepared(inner,stage.revisionNumber(),error,true,true,std::vector<juce::String>(vowelOnly.begin(),vowelOnly.end()));
    mpdiag("manual source placement returned");
    if(result.rejected)return result;
    std::vector<MaterialSourceBindingTicket> pending;
    if(result.tickets.empty()&&result.pendingAnalysis&&!result.ticket.noteId.isEmpty())result.tickets.push_back(result.ticket);
    for(const auto& ticket:result.tickets)
    {
        const auto stillPending=stage.pendingMaterialSourceAnalyses();
        if(std::none_of(stillPending.begin(),stillPending.end(),[&](const auto& t){return t.sourcePartId==ticket.sourcePartId&&t.parentClipId==ticket.parentClipId&&t.sourceFingerprint==ticket.sourceFingerprint;}))continue; // a preceding same-file mapping already completed this owner
        const auto found=std::find_if(choices.begin(),choices.end(),[&](const auto& c){return c.audio==ticket.sourceFile;});juce::String issue;bool complete=false;
        if(found!=choices.end()&&found->registeredFacts)
        {
            if(found->registeredFactsSourceSHA256!=ticket.sourceFingerprint)return reject("Selected cached analysis belongs to different source bytes");
            const auto& facts=*found->registeredFacts;const auto& notes=facts.sourcePitchNotes.empty()?facts.notes:facts.sourcePitchNotes;
            if(notes.empty()&&facts.sourcePitchVoicedPoints==0)
            {
                juce::AudioFormatManager formats;formats.registerBasicFormats();std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(ticket.sourceFile));
                if(!reader||reader->sampleRate<=0)return reject("Selected cached all-UV source cannot be decoded");
                NoteData uv;uv.midiNote=uv.sourceMidiCenter=60;uv.durationSeconds=reader->lengthInSamples/reader->sampleRate;uv.nativeUnpitched=true;uv.contour={{0,0,0,false},{uv.durationSeconds,0,0,false}};
                complete=stage.completeMaterialSourceAnalysis(ticket,{uv},issue);result.diagnostics.add("Validated cache contains no voiced F0; retained unvoiced source without a fabricated voiced pitch");
            }
            else complete=stage.completeMaterialSourceAnalysis(ticket,notes,issue);
            if(!complete)return reject(issue);
        }
        else
        {
            complete=stage.completeMaterialSourceAnalysis(ticket,{},issue); // existing guarded Model file cache, never NN
            if(!complete)
            {
                std::shared_ptr<const std::vector<NativeSourcePitchPoint>> reference;
                const auto take=[&](const ClipData& owner){if(owner.sourceFile==ticket.sourceFile&&owner.materialSourceFingerprint==ticket.sourceFingerprint&&owner.nativeSourcePitchComplete&&!owner.nativeSourcePitchPending&&owner.nativeSourcePitch&&owner.nativeSourcePitch->size()>1)reference=owner.nativeSourcePitch;};
                for(const auto& t:before.tracks)for(const auto& p:t.clips){if(p.parts.empty())take(p);else for(const auto& child:p.parts)take(child);}
                if(reference&&reference->back().sourceSeconds>0)
                {
                    // Lossless projection of an already verified full-file F0
                    // vector, NOT invented GAME segmentation or a new detector.
                    NoteData source;source.midiNote=source.sourceMidiCenter=60;source.durationSeconds=reference->back().sourceSeconds;
                    for(const auto& p:*reference)source.contour.push_back({p.sourceSeconds,p.voiced?(p.midi-60)*100:0.f,p.voiced?(p.withoutVibratoMidi-60)*100:0.f,p.voiced});
                    complete=stage.completeMaterialSourceAnalysis(ticket,{source},issue);
                    if(complete)result.diagnostics.add("Reused existing verified full-file source pitch; zero new source inference");
                }
            }
        }
        if(!complete)pending.push_back(ticket);
    }
    mpdiag("manual source facts ready");
    // Rebuild retained routes AFTER placement, by their original ordered IDs.
    // Existing VCs (including outgoing ones and split author bridges) keep their
    // exact physical owners. Never infer a neighbour from preuttered start time.
    staged=stage.snapshot();
    for(const auto& original:incident)
    {
        std::vector<std::vector<juce::String>> segments(1);
        for(const auto& id:original.orderedNoteIds)
        {
            if(!segments.back().empty())
            {
                const auto& previous=segments.back().back();
                const auto cut=std::any_of(bridgeBoundaries.begin(),bridgeBoundaries.end(),[&](const auto& edge)
                    {return edge.leftNoteId==previous&&edge.rightNoteId==id;});
                if(cut)segments.emplace_back();
            }
            segments.back().push_back(id);
        }
        for(const auto& ids:segments)
        {
            if(ids.size()<2)continue;
            auto kept=original;kept.orderedNoteIds=ids;
            if(ids!=original.orderedNoteIds)kept.id=makeId("manual-route");
            const auto has=[&](const auto& id){return std::find(ids.begin(),ids.end(),id)!=ids.end();};
            std::erase_if(kept.handoverWindows,[&](const auto& window){return !has(window.leftNoteId)||!has(window.rightNoteId);});
            // Regenerate only the changed normal-CV hop(s). Outside hop edits
            // retain their exact representation; a VC is never a pitch endpoint.
            std::erase_if(kept.hopPitchCurves,[&](const auto& hop)
                {return !has(hop.leftNoteId)||!has(hop.rightNoteId)||selected.count(hop.leftNoteId)||selected.count(hop.rightNoteId);});
            // A retained VC needs automatic pitch only when there is no
            // explicit whole-route curve. Keep the authored route's mode
            // together with its points and offsets on an unchanged path.
            if(kept.pitchCurve.empty()&&std::any_of(ids.begin(),ids.end(),[&](const auto& id){return preservedAux.count(id);}))kept.automaticPitch=true;
            const auto track=std::find_if(staged.tracks.begin(),staged.tracks.end(),[&](const auto& t){return t.id==kept.trackId;});
            NativeVirtualConnectionPlan geometry;juce::String issue;
            if(track==staged.tracks.end()||!resolveNativeVirtualGroup(*track,kept,geometry,issue))
            {
                result.diagnostics.add("Retained bridge source/ID unchanged; new source cannot realize its prior route ["+original.id+"]: "+issue);
                continue;
            }
            staged.nativeVirtualGroups.push_back(std::move(kept));
        }
    }
    restage(std::move(staged));
    NativeManualMaterialBridgePlan bridgePlan;
    if(!prepareNativeManualMaterialBridges(stage.snapshot(),bridgeBoundaries,choices,cancelled,bridgePlan,error))return reject(error);
    result.diagnostics.addArray(bridgePlan.diagnostics);
    bool bridgesCommitted=false;
    if(!bridgePlan.bridges.empty())
    {
        // The only bridge/source writer: its new mode validates exact live
        // witnesses, but never replaces or re-clocks either ordinary endpoint.
        auto bridges=stage.applyAutomaticMaterialSources(bridgePlan.endpoints,bridgePlan.bridges,stage.revisionNumber(),error,true,{},false,{},false,true);
        if(bridges.rejected)
        {
            result.diagnostics.add("Manual material bridge unavailable after real clock/graph validation: "+error);
            error.clear(); // a missing/over-budget articulation is not a failed artist swap
        }
        else
        {
            bridgesCommitted=true;
            result.diagnostics.addArray(bridges.diagnostics);
            for(const auto& ticket:bridges.tickets)pending.push_back(ticket);
            if(bridges.tickets.empty()&&bridges.pendingAnalysis&&!bridges.ticket.noteId.isEmpty())pending.push_back(bridges.ticket);
        }
    }
    candidate=stage.snapshot();
    mpdiag("manual final snapshot ready");
    // A shared virtual line moves for EVERY member when one member source changes.
    // The postflight pitch comparison must therefore also allow the group mates of
    // an artist swap to move; their lyric/onset/duration/midi stay verified.
    std::set<juce::String> pitchMayMove=followSourcePitch;
    // Recomputed automatic glides are intentional at these original boundaries,
    // even when the artist retained the ordinary note's own target handles.
    for(const auto& edge:bridgeBoundaries){pitchMayMove.insert(edge.leftNoteId);pitchMayMove.insert(edge.rightNoteId);}
    for(const auto& group:incident)if(std::any_of(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),[&](const auto& id){return preservedAux.count(id);}))
        pitchMayMove.insert(group.orderedNoteIds.begin(),group.orderedNoteIds.end());
    for(const auto& group:candidate.nativeVirtualGroups)
        if(std::any_of(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),
            [&](const auto& id){return followSourcePitch.count(id)!=0;}))
            pitchMayMove.insert(group.orderedNoteIds.begin(),group.orderedNoteIds.end());
    try
    {
        // No retained old targets means there is nothing to compare; rebuilding
        // the whole track's final-pitch projection here would be discarded.
        for(const auto& track:candidate.tracks)if(!frozen.empty()&&affectedTracks.count(track.id))
        {
            const auto lines=overlayNativeVirtualSingleLine(track,sharedPitchLines(track,candidate.nativeConnections),candidate.nativeVirtualGroups);const auto host=AudioEngine::projectTrackNotePitch(track,candidate.nativeConnections);
            for(const auto& parent:track.clips)for(const auto& n:parent.notes)if(const auto f=std::find_if(frozen.begin(),frozen.end(),[&](const auto& x){return x.id==n.id;});f!=frozen.end())
            {
                if(n.label!=f->label||std::abs(parent.startSeconds+n.startSeconds-f->origin)>1.e-8||std::abs(n.durationSeconds-f->duration)>1.e-8||n.midiNote!=f->midi)return reject("Independent replacement changed authored lyric/onset/duration/pitch");
                const auto h=std::find_if(host.begin(),host.end(),[&](const auto& p){return p.noteId==n.id;});const auto* m=lines.memberFor(n.id);
                const bool shared=m&&m->line&&(m->virtualSinglePitch||m->renderSharedCurve)&&!m->connectionPitchOnly;
                const auto afterProjection=shared?(m->virtualSinglePitch?"virtualSingle":"renderShared"):(h!=host.end()&&h->continuousLocalCents?"hostRendered":"ownFallback");
                const auto at=[&](double time){if(shared)return m->line->midiAt(f->origin+time)+(m->virtualSinglePitch?0.f:float(vibratoCentsAt(n,std::clamp(time,0.,n.durationSeconds))/100.));return h!=host.end()&&h->continuousLocalCents?n.midiNote+h->continuousLocalCents(time)/100.f:evaluatePitchCurve(n.pitchControlPoints,time)+float(vibratoCentsAt(n,std::clamp(time,0.,n.durationSeconds))/100.);};
                const ClipData* owner=&parent;for(const auto& child:parent.parts)if(child.id==n.clipPartId)owner=&child;
                // An artist source swap intentionally changes this note pitch
                // detail; lyric/onset/duration/midi are still verified above.
                if(pitchMayMove.count(n.id))continue;
                for(double t=f->from;;t=std::min(f->to,t+.001))
                {
                    const auto was=f->at(t),now=at(t);
                    if(!std::isfinite(now)||std::abs(now-was)>.0002f)return reject("Independent manual final F0 mismatch note="+n.id+" local="+juce::String(t,17)+" absolute="+juce::String(f->origin+t,17)
                        +" beforeMidi="+juce::String(was,9)+" afterMidi="+juce::String(now,9)+" beforeProjection="+f->projection+" afterProjection="+afterProjection
                        +" pending="+juce::String(owner->materialSourceAnalysisPending?1:0)+" sourcePending="+juce::String(owner->nativeSourcePitchPending?1:0)+" locked="+juce::String(n.materialTargetPitchLocked?1:0)
                        +" sourceCentre="+juce::String(n.sourceMidiCenter,9)+" exactOwn="+juce::String(f->preserveOwn?1:0)+" bakedVBR="+juce::String(f->bakedVibrato?1:0));
                    if(t>=f->to)break;
                }
            }
        }
    }
    catch(const std::exception& e){return reject("Independent manual final-pitch verification failed: "+juce::String(e.what()));}
    mpdiag("manual pitch postflight ready");
    std::map<juce::String,juce::String> finalAudioHashes,finalManifestHashes;
    const auto finalHash=[](auto& hashes,const juce::File& file)->juce::String
    {const auto key=file.getFullPathName();const auto at=hashes.find(key);if(at!=hashes.end())return at->second;return hashes.emplace(key,juce::SHA256(file).toHexString()).first->second;};
    for(const auto& c:choices)
    {
        const auto* n=noteAt(candidate,c.noteId);if(!n)return reject("Manual selected note disappeared");
        juce::String expectedSHA=c.registeredFactsSourceSHA256;
        if(expectedSHA.isEmpty())for(const auto& t:candidate.tracks)for(const auto& p:t.clips)for(const auto& note:p.notes)if(note.id==c.noteId)
        {if(p.parts.empty())expectedSHA=p.materialSourceFingerprint;else for(const auto& child:p.parts)if(child.id==note.clipPartId)expectedSHA=child.materialSourceFingerprint;}
        if(expectedSHA.isEmpty())return reject("Selected recording has no recorded source fingerprint");
        if(finalHash(finalAudioHashes,c.audio)!=expectedSHA)
            return reject(juce::String("Selected recording changed before the manual commit: recorded=")+expectedSHA.substring(0,16)
                +" actual="+finalHash(finalAudioHashes,c.audio).substring(0,16)+" file="+c.audio.getFileName()
                +" registeredSHA="+c.registeredFactsSourceSHA256.substring(0,16));
        if(c.manifest!=juce::File{}&&c.observedManifestSHA256.isNotEmpty()&&finalHash(finalManifestHashes,c.manifest)!=c.observedManifestSHA256)return reject("Selected source annotations changed during manual replacement");
    }
    // The outer transaction, not the nested staged writer, is the publication
    // point. Recheck bridge/endpoint bytes here too so a late media edit cannot
    // sneak in while the artist-source postflight is running.
    if(bridgesCommitted)
    {
        const auto verify=[&](const auto& witness)->bool
        {
            if(witness.manifest==juce::File{}||finalHash(finalManifestHashes,witness.manifest)!=witness.observedManifestSHA256)return false;
            juce::String expected;
            for(const auto& t:candidate.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)
                if(n.materialAudioId==witness.audioId&&n.materialRegionId==witness.regionId)
                {
                    const ClipData* owner=p.parts.empty()?&p:nullptr;
                    for(const auto& child:p.parts)if(child.id==n.clipPartId)owner=&child;
                    if(owner&&owner->sourceFile==witness.audio)expected=owner->materialSourceFingerprint;
                }
            return expected.isNotEmpty()&&finalHash(finalAudioHashes,witness.audio)==expected;
        };
        for(const auto& c:bridgePlan.endpoints)if(!verify(c))return reject("A manual bridge endpoint source changed before the atomic commit");
        for(const auto& b:bridgePlan.bridges)if(!verify(b))return reject("A real manual bridge source changed before the atomic commit");
    }
    mpdiag("manual media postflight ready");
    if(cancelled())return reject("Independent manual replacement cancelled");
    {const juce::ScopedLock guard(lock);if(cancelled()||revision!=expectedRevision||documentSerial!=document||canonicalStateFingerprint(project)!=beforeSHA)return reject("Project/source analysis changed or manual operation cancelled during preflight; retry");
     if(apply){pushUndoLocked();project=std::move(candidate);materialSourceAnalysisCache=stage.materialSourceAnalysisCache;}}
    mpdiag("manual publish ready");
    result.changed=true;result.rejected=false;result.tickets=std::move(pending);result.pendingAnalysis=!result.tickets.empty();result.ticket=result.pendingAnalysis?result.tickets.front():MaterialSourceBindingTicket{};
    const auto exact=std::count_if(frozen.begin(),frozen.end(),[](const auto& f){return f.exact;});
    result.diagnostics.add("Independent manual target representation: exact/sliced="+juce::String(int(exact))+"; bounded procedural bakes="+juce::String(int(frozen.size()-exact))+"; original VBR parameters retained where not already included in final virtual line");
    result.diagnostics.add("Independent manual replacement: selected source changed; original incoming/outgoing VC sources and IDs retained; exact Catalog/Index bridges completed through the automatic writer; one transaction");
    if(apply)sendChangeMessage();return result;
}
ProjectModel::MaterialSourceReplacementReport ProjectModel::replaceNotesMaterialSourcesPrepared(
    const std::vector<MaterialSourceChoice>& choices,std::uint64_t expectedRevision,juce::String& error,bool apply,
    bool independentManual,const std::vector<juce::String>& vowelOnly)
{ std::size_t nonlinearAttempts=0,nonlinearApplied=0;juce::StringArray nonlinearReasons;
    MaterialSourceReplacementReport report;error.clear();
    const auto reject=[&](const juce::String& why){report.rejected=true;report.changed=false;report.pendingAnalysis=false;report.tickets.clear();report.ticket={};report.sourcePartId.clear();error=why;report.diagnostics.add(why);return report;};
    if(choices.empty())return reject("No score notes were selected for source replacement");
    const auto scoreFile=[](const juce::File& file){return file==juce::File{}||file.hasFileExtension("ust;ustx;mid;midi");};
    struct Snapshot{juce::String trackId;ClipData original;int velocity=100;bool mld5=false;};std::vector<Snapshot> snapshots;bool legacySingle=false;
    // Only existing incident routes need a graph snapshot. One owned TrackData
    // per affected track, never a full ProjectData copy per note/bridge.
    std::vector<NativeVirtualGroup> incidentGroups;std::map<juce::String,TrackData> graphTracks;
    std::uint64_t expectedDocument=0;std::set<juce::String> preserveTrackIds;
    std::vector<NativeConnection> pitchConnections;
    std::map<juce::String,std::vector<AudioEngine::ProjectedNotePitch>> originalHostPitch;
    std::map<juce::String,std::vector<PitchCurveEditPoint>> frozenTargets;
    {
        const juce::ScopedLock guard(lock);if(revision!=expectedRevision)return reject("The project changed while choosing material sources");
        expectedDocument=documentSerial;
        std::set<juce::String> ids;
        for(const auto& choice:choices)
        {
            if(choice.noteId.isEmpty()||!ids.insert(choice.noteId).second)return reject("Duplicate or missing score-note identity");
            const TrackData* track=nullptr;const ClipData* parent=nullptr;const NoteData* note=nullptr;int count=0;
            for(const auto& t:project.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==choice.noteId){track=&t;parent=&c;note=&n;++count;}
            if(count!=1||!track||!trackShowsAllNativeRegions(*track)||track->pitchAlgorithm==PitchAlgorithm::utau)return reject("Source replacement requires one exact native score-note adapter");
            const ClipData* owner=parent;if(!parent->parts.empty()){owner=nullptr;for(const auto& part:parent->parts)if(part.id==note->clipPartId){if(owner)return reject("Ambiguous source owner");owner=&part;}}
            if(!owner)return reject("The score note has no explicit source owner");
            if(!scoreFile(owner->sourceFile)&&!note->nativeScoreMaterialAligned)
            {if(choices.size()==1){legacySingle=true;break;}return reject("A multi-note score assignment cannot silently repartition legacy physical-source tuning");}
            if(note->materialLocalOverride&&!independentManual)return reject("Clear the note-local material override explicitly before source replacement");
            if(choice.preserveAuthoredTarget){preserveTrackIds.insert(track->id);if(!graphTracks.count(track->id))graphTracks.emplace(track->id,*track);}
            if(std::none_of(snapshots.begin(),snapshots.end(),[&](const auto& item){return item.trackId==track->id&&item.original.id==parent->id;}))snapshots.push_back({track->id,*parent,track->utauConsonantVelocity,track->pitchAlgorithm==PitchAlgorithm::mld5});
        }
        if(!preserveTrackIds.empty())pitchConnections=project.nativeConnections;
        if(!legacySingle)for(const auto& group:project.nativeVirtualGroups)
        {
            const bool affected=std::any_of(snapshots.begin(),snapshots.end(),[&](const auto& s)
            {return s.trackId==group.trackId&&std::any_of(s.original.notes.begin(),s.original.notes.end(),[&](const auto& n)
                {return std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),n.id)!=group.orderedNoteIds.end();});});
            if(!affected)continue;incidentGroups.push_back(group);
            if(!graphTracks.count(group.trackId))for(const auto& track:project.tracks)if(track.id==group.trackId)graphTracks.emplace(track.id,track);
        }
    }
    mpdiag("enter prepared independentManual="+juce::String(independentManual?1:0)+" choices="+juce::String(int(choices.size()))+" vowelOnly="+juce::String(int(vowelOnly.size())));
    if(legacySingle)
    {
        mpdiag("legacySingle branch");
        const auto& c=choices.front();if(!c.completeRows)return reject("Complete source annotations are required");
        const bool body=independentManual&&std::find(vowelOnly.begin(),vowelOnly.end(),c.noteId)!=vowelOnly.end();
        if(!body)return replaceNoteMaterialSource(c.noteId,c.audio,*c.completeRows,c.audioId,c.regionId,c.alias,error,apply,independentManual);
        auto rows=*c.completeRows;const auto row=std::find_if(rows.begin(),rows.end(),[&](const auto& r){return r.materialAudioId==c.audioId&&r.materialRegionId==c.regionId;});
        if(row==rows.end()||!manualPStartVowelBody(*row,error))return reject(error);
        auto out=replaceNoteMaterialSource(c.noteId,c.audio,rows,c.audioId,c.regionId,c.alias,error,apply,true);
        if(apply&&!out.rejected)setNoteMaterialLocalOverride(c.noteId,true);return out;
    }
    struct Media{double duration=0;juce::String fingerprint;};std::map<juce::String,Media> media;
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    const auto loadMedia=[&](const juce::File& file)->bool
    {
        const auto key=file.getFullPathName();if(media.count(key))return true;
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));if(!reader||reader->sampleRate<=0||reader->lengthInSamples<=0){error="A chosen physical recording cannot be read: "+key;return false;}
        const auto size=file.getSize();const auto modified=file.getLastModificationTime();Media facts{reader->lengthInSamples/reader->sampleRate,juce::SHA256(file).toHexString()};
        if(file.getSize()!=size||file.getLastModificationTime()!=modified){error="Recording changed during source preflight";return false;}media.emplace(key,std::move(facts));return true;
    };
    std::map<juce::String,SampleRegionSetting> requestedRows;
    for(const auto& c:choices)
    {
        if(!c.completeRows||c.audioId.isEmpty()||c.regionId.isEmpty()||!loadMedia(c.audio))return reject(error.isEmpty()?juce::String("Complete stable pronunciation identities are required"):error);
        if(independentManual&&c.registeredFactsSourceSHA256.isNotEmpty()&&c.registeredFactsSourceSHA256!=media.at(c.audio.getFullPathName()).fingerprint)return reject("Selected source changed after deferred hydration");
        OttoMaterialIO::Document doc;doc.audio={{c.audioId,c.audio.getFileName(),*c.completeRows}};if(!OttoMaterialIO::validate(doc,error))return reject(error);
        const auto row=std::find_if(c.completeRows->begin(),c.completeRows->end(),[&](const auto& r){return r.materialAudioId==c.audioId&&r.materialRegionId==c.regionId;});
        if(row==c.completeRows->end()||(!c.alias.isEmpty()&&c.alias!=row->name&&!row->additionalAliases.contains(c.alias)))return reject("Chosen alias/source row no longer belongs to the exact annotation variant");
        for(const auto& r:*c.completeRows)if(r.materialAudioId!=c.audioId||r.regionEndSeconds>media.at(c.audio.getFullPathName()).duration+1.e-8)return reject("Source annotations disagree with physical recording coverage");
        auto planned=*row;
        if(independentManual&&std::find(vowelOnly.begin(),vowelOnly.end(),c.noteId)!=vowelOnly.end())
        {
            if(!manualPStartVowelBody(planned,error))return reject(error);
            report.diagnostics.add("Selected source uses its own P-start vowel body; existing authored consonant recording retained: "+c.noteId);
        }
        requestedRows.emplace(c.noteId,std::move(planned));
    }
    // Explicit manual preservation uses the SAME complete host projector as
    // native rendering/producer pitch preparation. PB/VBR protocol text alone is
    // not a target oracle, and an unflagged USTX curve is still authored pitch.
    try
    {
        for(const auto& id:preserveTrackIds)originalHostPitch.emplace(id,AudioEngine::projectTrackNotePitch(graphTracks.at(id),pitchConnections));
        std::size_t used=0;constexpr std::size_t budget=4000000;
        for(const auto& c:choices)if(c.preserveAuthoredTarget)
        {
            const Snapshot* snapshot=nullptr;const NoteData* note=nullptr;
            for(const auto& s:snapshots)for(const auto& n:s.original.notes)if(n.id==c.noteId){snapshot=&s;note=&n;}
            if(!snapshot||!note)return reject("Manual target preservation lost the exact score note");
            const auto& projections=originalHostPitch.at(snapshot->trackId);
            const auto host=std::find_if(projections.begin(),projections.end(),[&](const auto& p){return p.noteId==c.noteId;});
            if(host==projections.end()||!host->continuousLocalCents)return reject("Missing complete original host target; source was not replaced");
            const auto from=host->supportStartSeconds-host->absoluteStartSeconds,to=host->supportEndSeconds-host->absoluteStartSeconds;
            if(!std::isfinite(from)||!std::isfinite(to)||to<=from||to-from>3600)return reject("Manual target support exceeds preservation limits");
            const auto steps=static_cast<std::size_t>(std::ceil((to-from)/.005));if(steps>budget-used)return reject("Manual target preservation exceeds point budget");
            std::vector<double> times{from,to,0,note->durationSeconds};
            for(std::size_t i=0;i<=steps;++i)times.push_back(from+(to-from)*i/std::max(std::size_t(1),steps));
            for(const auto& p:host->sampledLocalCents)times.push_back(p.timeSeconds);
            for(const auto& p:note->pitchControlPoints)if(p.timeSeconds>=from&&p.timeSeconds<=to)times.push_back(p.timeSeconds);
            std::sort(times.begin(),times.end());times.erase(std::unique(times.begin(),times.end()),times.end());
            if(times.size()>budget-used)return reject("Manual target preservation exceeds point budget");
            auto& frozen=frozenTargets[c.noteId];frozen.reserve(times.size());
            for(const auto time:times)
            {
                const auto midi=note->midiNote+host->continuousLocalCents(time)/100.f;
                if(!std::isfinite(midi)||midi<0||midi>127)return reject("Manual target cannot be preserved within finite MIDI range");
                frozen.push_back({time,midi,PitchCurveShape::linear});
            }
            for(std::size_t i=1;i<frozen.size();++i)
            {
                const auto t=(frozen[i-1].timeSeconds+frozen[i].timeSeconds)*.5;
                if(t>frozen[i-1].timeSeconds&&t<frozen[i].timeSeconds
                    &&std::abs((evaluatePitchCurve(frozen,t)-note->midiNote)*100-host->continuousLocalCents(t))>.02f)
                    return reject("Manual target freeze exceeds 0.02 cent error; source was not replaced");
            }
            used+=frozen.size();
        }
    }
    catch(const std::exception& exception){return reject("Manual host target projection failed: "+juce::String(exception.what()));}
    const bool keepUntouchedClocks=independentManual||std::all_of(choices.begin(),choices.end(),
        [](const auto& c){return c.preserveUntouchedSourceClocks;});
    std::vector<ClipData> candidates;snapshots.shrink_to_fit();
    for(const auto& snapshot:snapshots)
    {
        const auto& original=snapshot.original;auto candidate=original;
        const auto ownerFor=[&](const NoteData& note)->const ClipData*{if(original.parts.empty())return &original;const ClipData* found=nullptr;for(const auto& part:original.parts)if(part.id==note.clipPartId){if(found)return nullptr;found=&part;}return found;};
        std::vector<NativeScoreMaterialSource> nodes;std::vector<juce::String> nodeIds;
        for(const auto& note:original.notes)
        {
            const auto choice=std::find_if(choices.begin(),choices.end(),[&](const auto& item){return item.noteId==note.id;});const bool selected=choice!=choices.end();
            if(keepUntouchedClocks&&!selected)continue; // scoped rebinds never re-plan a neighbour's material
            if(!selected&&!note.nativeScoreMaterialAligned)continue;const auto* oldOwner=ownerFor(note);if(!oldOwner)return reject("An existing score-aligned note lost its exact source owner");
            if(note.importedConsonantVelocityAmbiguous)return reject("Per-phoneme source consonant velocities require an explicit native phone mapping; the score was not changed");
            NativeScoreMaterialSource node;node.noteId=note.id;node.scoreStart=note.startSeconds;node.scoreDuration=note.durationSeconds;node.preutteranceKnown=note.utauPreutteranceOverrideEnabled;node.targetPreutterance=note.utauPreutteranceSeconds;
            node.consonantVelocity=note.importedConsonantVelocity.value_or(note.utauConsonantVelocity==inheritedUtauConsonantVelocity?snapshot.velocity:note.utauConsonantVelocity);
            node.consonantVelocityKnown=note.importedConsonantVelocity.has_value()||note.utauConsonantVelocity!=inheritedUtauConsonantVelocity||snapshot.velocity!=100;
            if(selected)
            {
                node.audio=choice->audio;node.audioId=choice->audioId;node.regionId=choice->regionId;node.row=requestedRows.at(note.id);node.completeRows=choice->completeRows;if(choice->useSourceTiming)node.preutteranceKnown=false;
                node.automaticQuality=independentManual?NativeAutomaticMaterialQualityPolicy{}:choice->automaticQuality;
                if(choice->sustainEvidence)
                {
                    juce::String evidenceError;
                    if(validateNativeSustainEvidence(*choice->sustainEvidence,node.row,media.at(node.audio.getFullPathName()).fingerprint,evidenceError))node.sustainEvidence=choice->sustainEvidence;
                    else report.diagnostics.add("Ignored source sustain evidence ["+note.id+"]: "+evidenceError);
                }
            }
            else
            {
                if(!loadMedia(oldOwner->sourceFile))return reject(error);
                if(oldOwner->materialSourceFingerprint.isNotEmpty()&&oldOwner->materialSourceFingerprint!=media.at(oldOwner->sourceFile.getFullPathName()).fingerprint)return reject("An existing material recording changed; refresh its binding first");
                auto local=note;if(!original.parts.empty())local.startSeconds-=oldOwner->startSeconds;
                node.row=nativeNoteSourceTiming(local,*oldOwner,nativeClipClock(*oldOwner));node.row.name=note.materialBoundAlias.isEmpty()?note.label:note.materialBoundAlias;node.row.materialAudioId=note.materialAudioId;node.row.materialRegionId=note.materialRegionId;node.row.additionalAliases=note.materialAdditionalAliases;node.row.nativePronunciationEdges=note.nativePronunciationEdges;node.row.nativeTransition=note.nativeTransition;node.row.role=note.nativeRole;node.row.provenance=note.nativeProvenance;node.row.confidence=note.nativeConfidence;node.row.nativeUnpitched=note.nativeUnpitched;
                node.audio=oldOwner->sourceFile;node.audioId=note.materialAudioId;node.regionId=note.materialRegionId;node.retainedNextRegion=note.materialConnectedNextRegionId;
                if(oldOwner->nativeSourcePitchComplete&&!oldOwner->nativeSourcePitchPending&&oldOwner->nativeSourcePitch
                    &&oldOwner->materialSourceFingerprint==media.at(oldOwner->sourceFile.getFullPathName()).fingerprint)
                {
                    auto evidence=deriveNativeSustainEvidence(node.row,*oldOwner->nativeSourcePitch,oldOwner->materialSourceFingerprint,"verified-native-source-pitch-v1");
                    if(evidence&&nativeSustainClockIsCanonical(node.row,*evidence,nativeClipClock(*oldOwner),oldOwner->sourceOffsetSeconds))node.sustainEvidence=std::move(evidence);
                }
                for(const auto& c:choices)if(c.audio==node.audio&&c.audioId==node.audioId){node.completeRows=c.completeRows;break;}
            }
            nodes.push_back(std::move(node));nodeIds.push_back(note.id);
        }
        std::vector<NativeScoreMaterialGroup> groups;if(!planNativeScoreMaterialClocks(nodes,groups,error,&report.diagnostics))return reject(error);
        if(candidate.parts.empty())
        {
            auto score=original;score.id=makeId("score-owner");score.startSeconds=0;score.notes.clear();score.parts.clear();score.sourceFile=juce::File{};score.gain=1;score.gainEnvelope.clear();score.inheritedGainEnvelopes.clear();score.fadeInSeconds=score.fadeOutSeconds=score.crossfadeInSeconds=score.crossfadeOutSeconds=0;
            candidate.parts={score};for(auto& note:candidate.notes)note.clipPartId=score.id;
        }
        else
        {
            for(const auto& part:original.parts)if(!scoreFile(part.sourceFile))
            {
                bool rebuilding=false,retaining=false;for(const auto& note:original.notes)if(note.clipPartId==part.id){const bool planned=std::find(nodeIds.begin(),nodeIds.end(),note.id)!=nodeIds.end();rebuilding|=planned;retaining|=!planned;}
                if(rebuilding&&retaining)
                {
                    if(!keepUntouchedClocks)return reject("Mixed legacy and score-aligned notes share a source owner; separate that ownership explicitly first");
                    // Preserve every untouched run's COMPLETE bound source span,
                    // including C before score P. A score-time split would trim
                    // re/shi's onset when replacing its left neighbour. This is
                    // the existing exact clock slicer, not a new sample clock.
                    std::vector<const NoteData*> ordered;
                    for(const auto& note:original.notes)if(note.clipPartId==part.id)ordered.push_back(&note);
                    std::stable_sort(ordered.begin(),ordered.end(),[](const auto* a,const auto* b){return a->nativeSourceStartSeconds<b->nativeSourceStartSeconds;});
                    const auto oldClock=nativeClipClock(part);std::vector<const NoteData*> run;bool firstRetained=true;
                    std::vector<ClipData> retained;
                    // Precise refusal reason. Replacing ONE middle note of a
                    // continuous same-owner phrase keeps its untouched neighbours
                    // on the original source clock; when that is impossible the
                    // caller must say WHICH note and by how much, otherwise the
                    // click looks like it did nothing at all.
                    juce::String emitRefusal;
                    const auto emit=[&]()->bool
                    {
                        if(run.empty())return true;
                        double sourceFrom=std::numeric_limits<double>::infinity(),sourceTo=-std::numeric_limits<double>::infinity();
                        for(const auto* note:run)
                        {
                            if(!note->nativeScoreMaterialAligned||!std::isfinite(note->nativeSourceStartSeconds)||!std::isfinite(note->nativeSourceEndSeconds)
                                ||note->nativeSourceEndSeconds<=note->nativeSourceStartSeconds)
                            {emitRefusal="retained note "+note->id+" has no finite bound source span";return false;}
                            sourceFrom=std::min(sourceFrom,note->nativeSourceStartSeconds);sourceTo=std::max(sourceTo,note->nativeSourceEndSeconds);
                        }
                        if(oldClock.size()<2){emitRefusal="the physical owner clock is missing";return false;}
                        const auto clockBegin=part.sourceOffsetSeconds+oldClock.front().sourceSeconds;
                        const auto clockEnd=part.sourceOffsetSeconds+oldClock.back().sourceSeconds;
                        if(sourceFrom<clockBegin-1.e-8||sourceTo>clockEnd+1.e-8)
                        {emitRefusal="retained span "+juce::String(sourceFrom,6)+".."+juce::String(sourceTo,6)
                            +"s exceeds the owner clock "+juce::String(clockBegin,6)+".."+juce::String(clockEnd,6)
                            +"s by "+juce::String(std::max(0.,clockBegin-sourceFrom),6)+"/"+juce::String(std::max(0.,sourceTo-clockEnd),6)+"s";return false;}
                        const auto from=nativeTargetTimeAt(oldClock,sourceFrom-part.sourceOffsetSeconds),to=nativeTargetTimeAt(oldClock,sourceTo-part.sourceOffsetSeconds);
                        auto base=part;base.startSeconds=0;base.notes.clear();base.parts.clear();base.sourceTimeMap=oldClock;
                        auto slices=slicedClipParts({base},from,to,false,true);
                        if(slices.size()!=1){emitRefusal="the untouched span "+juce::String(from,6)+".."+juce::String(to,6)+"s cannot be sliced as one source clock";return false;}
                        auto kept=std::move(slices.front());kept.id=firstRetained?part.id:makeId("source-retained");firstRetained=false;
                        kept.startSeconds=part.startSeconds+from;kept.notes.clear();kept.parts.clear();
                        for(const auto* note:run)for(auto& target:candidate.notes)if(target.id==note->id)target.clipPartId=kept.id;
                        retained.push_back(std::move(kept));run.clear();return true;
                    };
                    for(const auto* note:ordered)
                    {
                        if(std::find(nodeIds.begin(),nodeIds.end(),note->id)!=nodeIds.end())
                        {if(!emit())return reject("Cannot preserve the untouched complete-CV source clock before the changed sample: "+emitRefusal);}
                        else run.push_back(note);
                    }
                    if(!emit())return reject("Cannot preserve the untouched complete-CV source clock after the changed sample: "+emitRefusal);
                    std::erase_if(candidate.parts,[&](const auto& p){return p.id==part.id;});
                    candidate.parts.insert(candidate.parts.end(),std::make_move_iterator(retained.begin()),std::make_move_iterator(retained.end()));
                }
            }
            std::erase_if(candidate.parts,[&](const auto& part){return std::any_of(original.notes.begin(),original.notes.end(),[&](const auto& note){return note.clipPartId==part.id&&std::find(nodeIds.begin(),nodeIds.end(),note.id)!=nodeIds.end();})&&std::none_of(original.notes.begin(),original.notes.end(),[&](const auto& note){return note.clipPartId==part.id&&std::find(nodeIds.begin(),nodeIds.end(),note.id)==nodeIds.end();});});
        }
        for(const auto& group:groups)
        {
            const auto& first=nodes[group.members.front()];const auto& facts=media.at(first.audio.getFullPathName());
            ClipData owner;owner.id=makeId("score-material");owner.sourceFile=first.audio;owner.startSeconds=group.targetBegin;owner.durationSeconds=group.targetEnd-group.targetBegin;owner.sourceOffsetSeconds=group.sourceBegin;owner.sourceDurationSeconds=group.sourceEnd-group.sourceBegin;owner.materialSourceFingerprint=facts.fingerprint;
            for(const auto& p:group.clock)owner.sourceTimeMap.push_back({p.targetSeconds-group.targetBegin,p.sourceSeconds-group.sourceBegin});
            // Explicit nonlinear stretching: a single-note owner with real sustain
            // evidence keeps its protected attack/release at natural duration and
            // lets only the stretchable vowel body absorb the score's change.
            // Chains and owners with authored interior knots are left untouched.
            if(group.members.size()==1)
            {
                const auto chosen=std::find_if(choices.begin(),choices.end(),[&](const auto& c){return c.noteId==nodes[group.members.front()].noteId;});
                if(chosen!=choices.end()&&chosen->nonlinearSegmentStretch)
                {
                    std::vector<SourceTimePoint> absolute;absolute.reserve(owner.sourceTimeMap.size());
                    for(const auto& p:owner.sourceTimeMap)absolute.push_back({p.targetSeconds+group.targetBegin,p.sourceSeconds+group.sourceBegin});
                    // Sustain evidence is bound to the EXACT audio/region identity,
                    // not to a bare catalogue row: without these two ids its own
                    // validator reports a stale row and the policy can never apply.
                    auto exactRow=first.row;
                    exactRow.materialAudioId=first.audioId;
                    exactRow.materialRegionId=first.regionId;
                    juce::String nonlinearWhy;
                    ++nonlinearAttempts;
                    if(refineNativeSustainClockAbsolute(exactRow,first.sustainEvidence,absolute,nonlinearWhy))
                    {
                        owner.sourceTimeMap.clear();
                        for(const auto& p:absolute)owner.sourceTimeMap.push_back({p.targetSeconds-group.targetBegin,p.sourceSeconds-group.sourceBegin});
                        owner.materialNonlinearStretch=true;
                        ++nonlinearApplied;
                    }
                    else
                    {
                        nonlinearReasons.addIfNotAlreadyThere("attempt="+juce::String(juce::int64(nonlinearAttempts))+" refused: "+(nonlinearWhy.isEmpty()?juce::String("no verified sustain evidence / interior knots"):nonlinearWhy));
                        if(juce::SystemStats::getEnvironmentVariable("HACHI_NONLINEAR_TRACE",{}).isNotEmpty()&&nonlinearAttempts<=8)
                            std::cerr<<"nonlinear refuse "<<nodes[group.members.front()].noteId<<" row="<<first.regionId
                                <<" evidence="<<(first.sustainEvidence?1:0)<<" knots="<<absolute.size()
                                <<" why="<<(nonlinearWhy.isEmpty()?juce::String("empty"):nonlinearWhy)<<std::endl;
                    }
                }
            }
            bool allUnpitched=true;for(const auto index:group.members)allUnpitched&=nodes[index].row.nativeUnpitched;
            for(const auto& old:original.parts)if(old.sourceFile==owner.sourceFile&&old.materialSourceFingerprint==facts.fingerprint&&old.nativeSourcePitchComplete&&old.nativeSourcePitch){owner.nativeSourcePitch=old.nativeSourcePitch;owner.nativeSourcePitchComplete=true;break;}
            const bool chosenInGroup=std::any_of(group.members.begin(),group.members.end(),[&](const auto index){return std::any_of(choices.begin(),choices.end(),[&](const auto& choice){return choice.noteId==nodes[index].noteId;});});
            // Rebinding a note resets its source contour even when its owner can
            // reuse measured file facts. A ticket reapplies those facts from the
            // existing cache; never leave a new note unmeasured in a ready owner.
            owner.materialSourceAnalysisPending=!allUnpitched&&(!owner.nativeSourcePitchComplete||chosenInGroup);owner.nativeSourcePitchPending=owner.materialSourceAnalysisPending;owner.materialSourceResumeMuted=false;owner.muted=owner.materialSourceAnalysisPending;
            for(std::size_t member=0;member<group.members.size();++member)
            {
                const auto& node=nodes[group.members[member]];auto target=std::find_if(candidate.notes.begin(),candidate.notes.end(),[&](const auto& note){return note.id==node.noteId;});const auto before=std::find_if(original.notes.begin(),original.notes.end(),[&](const auto& note){return note.id==node.noteId;});if(target==candidate.notes.end()||before==original.notes.end())return reject("Score-note identity changed during pure source planning");
                target->clipPartId=owner.id;target->nativeScoreMaterialAligned=true;
                const auto choice=std::find_if(choices.begin(),choices.end(),[&](const auto& c){return c.noteId==node.noteId;});
                if(choice!=choices.end())
                {
                    const auto& row=node.row;const auto alias=choice->alias.isEmpty()?row.name:choice->alias;
                    const bool keepAuthored=(before->nativeScoreMaterialAligned&&(before->nativePitchHandlesPlaced
                        ||(before->nativeSourceTrendTranspose&&hasAuthoredNativeSourceTarget(*before))))
                        ||(choice->useSourceTiming&&(before->nativePitchHandlesPlaced||before->pitchSupportAuthored
                            ||std::any_of(before->contour.begin(),before->contour.end(),[](const auto& point){return point.hasManualTarget;})));
                    if(choice->useSourceTiming)
                    {
                        target->utauPreutteranceOverrideEnabled=false;target->utauPreutteranceSeconds=0;
                        const auto cEnd=nativeTargetTimeAt(group.clock,row.regionStartSeconds+row.fixedDurationSeconds);
                        target->consonantSeconds=juce::jlimit(0.0,target->durationSeconds,cEnd-node.scoreStart);
                    }
                    if(const auto frozen=frozenTargets.find(node.noteId);frozen!=frozenTargets.end())
                    {
                        target->pitchControlPoints=frozen->second;target->nativePitchHandlesPlaced=true;target->pitchSupportAuthored=true;
                        target->nativeIndependentPitch=false;target->vibratoEnabled=false;target->utauAutoPitchTransition=false;
                        target->drift=target->modulation=1.0f;
                    }
                    else if(keepAuthored)
                    {
                        const auto prior=before->nativeMaterialPitchVersion==1 ? renderedContourCents(*before) : std::vector<float>{};
                        for(std::size_t i=0;i<target->contour.size();++i)
                        {
                            auto& p=target->contour[i];
                            p.manualTargetCents=i<prior.size() && p.timeSeconds==before->contour[i].timeSeconds
                                ? prior[i] : renderedPitchCents(*before,p);
                            p.hasManualTarget=true;
                        }
                    }
                    else
                    {
                        // A protocol PB/PBW/PBY/VBR curve is not this source's
                        // singing. Source analysis supplies the measured detail;
                        // only its centre moves to the unchanged score pitch.
                        target->contour.clear();target->pitchControlPoints.clear();target->nativePitchHandlesPlaced=false;
                        if(before->nativeSourceTrendTranspose&&before->materialTargetPitchLocked&&!independentManual)
                        {target->drift=before->drift;target->modulation=before->modulation;}
                        else target->drift=target->modulation=1.0f;
                        target->vibratoEnabled=false;target->utauAutoPitchTransition=false;
                    }
                    // The audible macro trend stays with the authored score/MIDI note and
                    // the fine movement comes from the chosen recording: the picker
                    // therefore clears preserveAuthoredTarget. Automatic producers keep
                    // their own pitch-mode policy here.
                    target->nativeSourceTrendTranspose=independentManual?false:!choice->preserveAuthoredTarget;
                    if(choice->followNewSourcePitch)
                    {
                        // The old absolute curve was measured against the OLD recording.
                        // Keeping it froze the previous pitch shape so the new source
                        // detail never arrived.
                        target->pitchControlPoints.clear();target->nativePitchHandlesPlaced=false;
                        target->pitchSupportAuthored=false;target->nativeIndependentPitch=false;
                        // keepAuthored above may have baked OLD-source targets
                        // into contour.hasManualTarget. Following the NEW source
                        // must retire that entire old coordinate system, not just
                        // its visible handles; otherwise source analysis preserves
                        // the stale dips/offsets although the chosen WAV is normal.
                        target->contour.clear();
                        target->nativeSourceTrendTranspose=true;
                    }
                    // Explicit modulation-only policy: keep the chosen recording's
                    // fast movement at 100% but do not import its own slow pitch
                    // trajectory as the score's melody. Source facts are untouched.
                    if(choice->modulationOnlySourcePitch)
                    {target->drift=0.f;target->modulation=1.f;target->nativeSourceTrendTranspose=true;}

                    // Never infer a new target law for an existing binding, frozen/hand-drawn
                    // target, transition, or continuous-source group. A new, individually
                    // bound material following its own measured pitch opts in explicitly.
                    const bool cleanSource = snapshot.mld5 && target->nativeSourceTrendTranspose
                        && group.members.size()==1 && !row.nativeUnpitched && row.pronunciationKind==PronunciationKind::normal
                        && !choice->preserveAuthoredTarget && !keepAuthored && !frozenTargets.count(node.noteId)
                        && !before->pitchUserAuthored && !before->pitchSupportAuthored && !hasAuthoredNativeSourceTarget(*before);
                    target->nativeMaterialPitchVersion = cleanSource && (before->nativeMaterialPitchVersion==1 ||
                        (!before->nativeScoreMaterialAligned && before->materialAudioId.isEmpty() && before->materialRegionId.isEmpty())) ? 1 : 0;
                    if(independentManual)target->materialLocalOverride=std::find(vowelOnly.begin(),vowelOnly.end(),node.noteId)!=vowelOnly.end();
                    target->materialTargetPitchLocked=independentManual?before->materialTargetPitchLocked:true;target->sourceMidiCenter=-1;target->sourcePitchMeasured=false;
                    target->materialAudioId=node.audioId;target->materialRegionId=node.regionId;target->materialBoundAlias=alias;target->materialAliasFollowsPrimary=alias==row.name;target->materialLabelFollowsAlias=before->materialLabelFollowsAlias&&before->label==alias;
                    // Per-note C receipt, not the first member's speed copied to
                    // every syllable of a continuous phrase. Derive from THIS C's
                    // actual start/end map; explicit artist values always win.
                    target->automaticConsonantVelocity.reset();
                    if(!node.consonantVelocityKnown)
                    {
                        const auto receipt=std::find_if(group.memberConsonants.begin(),group.memberConsonants.end(),
                            [&](const auto& r){return r.memberIndex==group.members[member];});
                        if(receipt!=group.memberConsonants.end()&&std::isfinite(receipt->effectiveVelocity))
                            target->automaticConsonantVelocity=receipt->effectiveVelocity;
                    }
                    target->materialSourceStartSeconds=target->nativeSourceStartSeconds=row.regionStartSeconds;target->materialSourceEndSeconds=target->nativeSourceEndSeconds=row.regionEndSeconds;target->nativeSegments=SampleSettings::nativeSegmentsFor(row);target->nativeRole=row.role;target->nativeProvenance=row.provenance;target->nativeConfidence=row.confidence;target->nativeUnpitched=row.nativeUnpitched;target->nativePronunciationEdges=row.nativePronunciationEdges;target->nativeTransition=row.nativeTransition;target->materialAdditionalAliases=row.additionalAliases;target->pronunciationKind=row.pronunciationKind;target->simplifiedConsonant=row.simplifiedConsonant;target->vowelSplitsExplicit=row.vowelSplitsExplicit;target->materialReferenceUnresolved=false;
                }
                target->materialConnectedNextRegionId=member+1<group.members.size()?nodes[group.members[member+1]].regionId:juce::String{};
            }
            if(owner.materialSourceAnalysisPending){const auto note=nodes[group.members.front()].noteId;report.tickets.push_back({note,original.id,owner.id,owner.sourceFile,facts.fingerprint});}
            candidate.parts.push_back(std::move(owner));
        }
        std::erase_if(candidate.parts,[&](const auto& owner){return scoreFile(owner.sourceFile)&&std::none_of(candidate.notes.begin(),candidate.notes.end(),[&](const auto& note){return note.clipPartId==owner.id;});});
        candidate.nativeAudioLinked=true;candidates.push_back(std::move(candidate));
    }
    if(!incidentGroups.empty()&&!independentManual)
    {
        struct Use {const NoteData* note=nullptr;const ClipData* owner=nullptr;double origin=0.;};
        const auto useFor=[](const TrackData& track,const juce::String& id)
        {
            Use use;for(const auto& p:track.clips)for(const auto& n:p.notes)if(n.id==id)
            {
                use.note=&n;use.owner=p.parts.empty()?&p:nullptr;use.origin=p.startSeconds;
                for(const auto& child:p.parts)if(child.id==n.clipPartId){use.owner=&child;use.origin=p.startSeconds+child.startSeconds;}
            }
            return use;
        };
        const auto absoluteClock=[](const Use& use)
        {
            if(!use.owner)return std::vector<SourceTimePoint>{};
            auto clock=nativeClipClock(*use.owner);
            for(auto& p:clock){p.targetSeconds+=use.origin;p.sourceSeconds+=use.owner->sourceOffsetSeconds;}
            return clock;
        };
        struct Facts {juce::String consonant,vowel;const OttoMaterialIO::Audio* source=nullptr;const OttoMaterialIO::Document* document=nullptr;const SampleRegionSetting* row=nullptr;};
        std::map<juce::String,std::shared_ptr<const OttoMaterialIO::Document>> documents;std::map<juce::String,juce::String> documentHashes;
        std::map<juce::String,Facts> facts;MaterialPronunciationCatalog::ResolutionSession resolution;
        const auto readFacts=[&](const Use& use,const MaterialSourceChoice* choice,Facts& output)->bool
        {
            if(!use.note||!use.owner||scoreFile(use.owner->sourceFile)){error="An incident virtual route lost its physical source owner";return false;}
            const auto& note=*use.note;const auto& file=use.owner->sourceFile;
            const auto manifest=choice&&choice->manifest!=juce::File{}?choice->manifest:OttoMaterialIO::findManifest(file);
            if(manifest==juce::File{}){error="Typed-VC route replacement requires the exact registered source-phone facts";return false;}
            const auto key=manifest.getFullPathName();auto document=documents.find(key);
            if(document==documents.end())
            {
                const auto shared=OttoMaterialIO::sharedDocument(manifest,error);if(!shared)return false;
                const auto hash=juce::SHA256(shared->fingerprint).toHexString();
                if(!resolution.expectManifest(manifest,shared->fingerprint,error))return false;
                documentHashes.emplace(key,hash);document=documents.emplace(key,shared).first;
            }
            if(choice&&choice->observedManifestSHA256.isNotEmpty()&&choice->observedManifestSHA256!=documentHashes.at(key))
            {error="Grouped replacement source manifest changed since candidate lookup";return false;}
            const auto identity=key+"\n"+note.materialAudioId+"\n"+note.materialRegionId+"\n"+note.materialBoundAlias;
            if(const auto cached=facts.find(identity);cached!=facts.end()&&!choice){output=cached->second;return true;}
            const auto source=std::find_if(document->second->audio.begin(),document->second->audio.end(),[&](const auto& a){return a.id==note.materialAudioId;});
            if(source==document->second->audio.end()||manifest.getParentDirectory().getChildFile(source->relativePath)!=file)
            {error="Incident VC endpoint identity belongs to another source recording";return false;}
            const auto row=std::find_if(source->rows.begin(),source->rows.end(),[&](const auto& r){return r.materialRegionId==note.materialRegionId;});
            if(row==source->rows.end()){error="Incident VC endpoint row no longer exists";return false;}
            MaterialPronunciationCatalog::Entry requested,current;MaterialPronunciationCatalog::SharedRows authoritative;
            requested.audio=file;requested.root=manifest.getParentDirectory();requested.manifest=manifest;
            requested.audioId=note.materialAudioId;requested.regionId=note.materialRegionId;requested.alias=note.materialBoundAlias.isEmpty()?row->name:note.materialBoundAlias;
            const auto sourceSHA=source->sourceAnnotation.getProperty("audioSHA",{}).toString();
            if(use.owner->materialSourceFingerprint.isNotEmpty()&&use.owner->materialSourceFingerprint!=sourceSHA)
            {error="An incident VC source binding no longer matches its exact recording bytes";return false;}
            if(!resolution.resolve(requested,current,error,&authoritative)||!resolution.expectAudioSHA(file,sourceSHA,error))return false;
            if(choice)
            {
                OttoMaterialIO::Document supplied,actual;supplied.audio.push_back({choice->audioId,file.getFileName(),*choice->completeRows});actual.audio.push_back({choice->audioId,file.getFileName(),*authoritative});
                juce::String a,b;if(!OttoMaterialIO::encode(supplied,a,error)||!OttoMaterialIO::encode(actual,b,error))return false;
                if(a!=b){error="Grouped replacement rows differ from the actual Catalog source witness";return false;}
            }
            Facts f;f.source=&*source;f.document=document->second.get();f.row=&*row;
            const auto& truth=source->sourceAnnotation;
            if(row->pronunciationKind==PronunciationKind::transition)
            {
                if(!NativeContextMaterialViews::validateFullConsonantBridge(*source,row->materialRegionId,document->second->sourceProvenance,error))return false;
                if(!note.nativeTransition||!row->nativeTransition||std::abs(note.nativeTransition->boundarySourceSeconds-row->nativeTransition->boundarySourceSeconds)>1.e-8
                    ||std::abs(note.nativeSourceStartSeconds-row->regionStartSeconds)>1.e-8||std::abs(note.nativeSourceEndSeconds-row->regionEndSeconds)>1.e-8)
                {error="Existing typed VC no longer retains its complete registered consonant support";return false;}
            }
            else
            {
                const bool derived=truth.getProperty("derivedFrom",{}).toString().isNotEmpty();
                if(derived?!NativeContextMaterialViews::validateGeneratedView(*source,error)
                    :!NativeContextMaterialViews::validateBaseRowEvidence(*row,truth,document->second->sourceProvenance,error))return false;
                juce::var description;const auto descriptions=truth.getProperty(derived?"viewRows":"syllables",{});
                if(const auto* values=descriptions.getArray())for(const auto& d:*values)if(d.getProperty("rowId",{}).toString()==note.materialRegionId)description=d;
                const auto values=truth.getProperty("phones",{});const auto* phones=values.getArray();
                const int first=int(description.getProperty("firstPhone",-1)),count=int(description.getProperty("phoneCount",0)),nucleus=int(description.getProperty("nucleusOffset",-1));
                if(!phones||first<0||count<1||nucleus<0||nucleus!=count-1||first>=phones->size()||count>phones->size()-first)
                {error="Grouped replacement lacks an exact original C/V phone span";return false;}
                for(int j=0;j<nucleus;++j){if(j)f.consonant+=" ";f.consonant+=(*phones)[first+j].getProperty("symbol",{}).toString();}
                f.vowel=(*phones)[first+nucleus].getProperty("symbol",{}).toString();
            }
            facts[identity]=f;output=f;return true;
        };
        std::map<juce::String,juce::String> originalRightVowels;
        for(const auto& group:incidentGroups)
        {
            const auto& track=graphTracks.at(group.trackId);
            for(std::size_t i=1;i+1<group.orderedNoteIds.size();++i)
            {
                const auto bridge=useFor(track,group.orderedNoteIds[i]);if(!bridge.note||bridge.note->pronunciationKind!=PronunciationKind::transition)continue;
                const auto right=useFor(track,group.orderedNoteIds[i+1]);Facts old;
                if(!readFacts(right,nullptr,old))return reject(error);
                originalRightVowels[group.orderedNoteIds[i+1]]=old.vowel;
            }
        }
        // Preserve exact pre-replacement route geometry for failure attribution.
        const auto traceRoute=juce::SystemStats::getEnvironmentVariable("HACHI_TRACE_REPLACEMENT_ROUTE",{}).isNotEmpty();
        std::map<juce::String,NativeVirtualConnectionPlan> beforeRoutes;
        std::map<juce::String,std::vector<SourceTimePoint>> beforeClocks;
        if(traceRoute||keepUntouchedClocks)for(const auto& group:incidentGroups)
        {
            NativeVirtualConnectionPlan beforeRoute;juce::String issue;
            const auto& track=graphTracks.at(group.trackId);
            if(resolveNativeVirtualGroup(track,group,beforeRoute,issue))
            {
                beforeRoutes.emplace(group.id,std::move(beforeRoute));
                for(const auto& id:group.orderedNoteIds)
                    if(!beforeClocks.count(id))beforeClocks.emplace(id,absoluteClock(useFor(track,id)));
            }
        }
        // Replace only prepared parents in this owned graph view. Group IDs,
        // curves, windows and all unrelated owners remain unchanged.
        for(std::size_t i=0;i<snapshots.size();++i)if(const auto track=graphTracks.find(snapshots[i].trackId);track!=graphTracks.end())
            for(auto& parent:track->second.clips)if(parent.id==snapshots[i].original.id){parent=candidates[i];break;}
        for(const auto& group:incidentGroups)
        {
            const auto& track=graphTracks.at(group.trackId);NativeVirtualConnectionPlan geometry;
            // This structural resolver intentionally admits pending NN owners;
            // pitch analysis readiness is not invented as a source-geometry fact.
            if(!resolveNativeVirtualGroup(track,group,geometry,error)||!nativeVirtualOwnersIndependentlyRenderable(track,geometry,error))return reject(error);
            for(std::size_t i=1;i+1<group.orderedNoteIds.size();++i)
            {
                const auto bridge=useFor(track,group.orderedNoteIds[i]);if(!bridge.note||bridge.note->pronunciationKind!=PronunciationKind::transition)continue;
                const auto left=useFor(track,group.orderedNoteIds[i-1]),right=useFor(track,group.orderedNoteIds[i+1]);
                // A retained full-syllable route is not a new V-only receiver
                // assignment. Prove all three unchanged bindings and their
                // absolute clocks and handovers before keeping its contract.
                const auto retainedFullCv=[&]()
                {
                    if(!keepUntouchedClocks || (bridge.note->nativeProvenance!="native-auto-cvvc-full-syllable-v1"
                        && bridge.note->nativeProvenance!="native-auto-cvvc-full-syllable-v2"))return false;
                    const auto found=beforeRoutes.find(group.id);if(found==beforeRoutes.end())return false;
                    const auto& old=found->second;
                    const auto close=[](double a,double b){return std::abs(a-b)<=1.e-8;};
                    for(std::size_t j=i-1;j<=i+1;++j)
                    {
                        const auto& id=group.orderedNoteIds[j];
                        if(std::any_of(choices.begin(),choices.end(),[&](const auto& c){return c.noteId==id;}))return false;
                        const auto member=[&](const auto& route){return std::find_if(route.members.begin(),route.members.end(),[&](const auto& m){return m.noteId==id;});};
                        const auto a=member(old),b=member(geometry);
                        if(a==old.members.end()||b==geometry.members.end()||a->source!=b->source||a->audioId!=b->audioId||a->regionId!=b->regionId
                            ||!close(a->from,b->from)||!close(a->to,b->to)||!close(a->middle,b->middle)
                            ||!close(a->sourceFromSeconds,b->sourceFromSeconds)||!close(a->sourceToSeconds,b->sourceToSeconds))return false;
                        const auto& oldClock=beforeClocks.at(id);
                        const auto newClock=absoluteClock(useFor(track,id));
                        if(oldClock.size()<2||oldClock.size()!=newClock.size()
                            ||!std::equal(oldClock.begin(),oldClock.end(),newClock.begin(),[&](const auto& x,const auto& y)
                                {return close(x.targetSeconds,y.targetSeconds)&&close(x.sourceSeconds,y.sourceSeconds);}))return false;
                        if(j==i+1)break;
                        const auto handover=[&](const auto& route){return std::find_if(route.handovers.begin(),route.handovers.end(),[&](const auto& h)
                        {return h.leftNoteId==id&&h.rightNoteId==group.orderedNoteIds[j+1];});};
                        const auto x=handover(old),y=handover(geometry);
                        if(x==old.handovers.end()||y==geometry.handovers.end()||x->reverseTime!=y->reverseTime
                            ||!close(x->from,y->from)||!close(x->to,y->to))return false;
                    }
                    return true;
                };
                if(retainedFullCv())continue;
                if(!right.note||right.note->pronunciationKind!=PronunciationKind::normal||right.note->nativeTransition||right.note->nativeUnpitched
                    ||right.note->nativeSegments.empty()||std::any_of(right.note->nativeSegments.begin(),right.note->nativeSegments.end(),[](const auto& s){return s.role!=NativeSegmentRole::vowel;}))
                {
                    if(const auto found=beforeRoutes.find(group.id);found!=beforeRoutes.end())
                        for(std::size_t j=i-1;j<=i+1;++j)
                        {
                            const auto& id=group.orderedNoteIds[j];
                            const auto member=[&](const auto& route){return std::find_if(route.members.begin(),route.members.end(),[&](const auto& m){return m.noteId==id;});};
                            const auto a=member(found->second),b=member(geometry);
                            if(a!=found->second.members.end()&&b!=geometry.members.end())
                            {
                                const auto& oldClock=beforeClocks.at(id);
                                const auto newClock=absoluteClock(useFor(track,id));
                                double maximumClockDelta=0.;
                                if(!oldClock.empty()&&!newClock.empty())
                                {
                                    const auto lo=std::max(a->from,b->from),hi=std::min(a->to,b->to);
                                    const auto sample=[&](double t)
                                    {maximumClockDelta=std::max(maximumClockDelta,std::abs(nativeSourceTimeAt(oldClock,t)-nativeSourceTimeAt(newClock,t)));};
                                    if(hi>=lo){sample(lo);sample(hi);for(const auto* clock:{&oldClock,&newClock})for(const auto& p:*clock)if(p.targetSeconds>lo&&p.targetSeconds<hi)sample(p.targetSeconds);}
                                }
                                report.diagnostics.add("Retained VC clock "+id+" oldKnots="+juce::String(int(oldClock.size()))+" newKnots="+juce::String(int(newClock.size()))
                                    +" maxDeltaS="+juce::String(maximumClockDelta,17));
                                report.diagnostics.add("Retained VC witness "+id+" sourceEqual="+juce::String(int(a->source==b->source&&a->audioId==b->audioId&&a->regionId==b->regionId))
                                    +" ownerEqual="+juce::String(int(a->ownerId==b->ownerId))+" targetBefore="+juce::String(a->from,15)+","+juce::String(a->to,15)
                                    +" targetAfter="+juce::String(b->from,15)+","+juce::String(b->to,15)+" sourceBefore="+juce::String(a->sourceFromSeconds,15)+","+juce::String(a->sourceToSeconds,15)
                                    +" sourceAfter="+juce::String(b->sourceFromSeconds,15)+","+juce::String(b->sourceToSeconds,15));
                            }
                        }
                    return reject("An incoming typed VC owns the complete C; replacement must remain a P-start vowel-only body, not full CV"
                        " [group="+group.id+" bridge="+group.orderedNoteIds[i]+" receiver="+group.orderedNoteIds[i+1]+"]");
                }
                const auto choiceFor=[&](const juce::String& id)->const MaterialSourceChoice*
                {const auto at=std::find_if(choices.begin(),choices.end(),[&](const auto& c){return c.noteId==id;});return at==choices.end()?nullptr:&*at;};
                Facts l,b,r;if(!readFacts(left,choiceFor(left.note?left.note->id:juce::String{}),l)
                    ||!readFacts(bridge,choiceFor(bridge.note->id),b)||!readFacts(right,choiceFor(right.note->id),r))return reject(error);
                if(std::abs(r.row->regionStartSeconds-r.row->alignmentSeconds)>1.e-8||std::abs(r.row->fixedDurationSeconds)>1.e-8)
                    return reject("Incoming VC right-body replacement cannot repeat or hide a consonant prefix");
                juce::var descriptor;const auto descriptors=b.source->sourceAnnotation.getProperty("viewRows",{});
                if(const auto* values=descriptors.getArray())for(const auto& d:*values)if(d.getProperty("rowId",{}).toString()==bridge.note->materialRegionId)descriptor=d;
                if(descriptor.getProperty("previousVowel",{}).toString()!=l.vowel||descriptor.getProperty("consonant",{}).toString()!=r.consonant
                    ||r.vowel!=originalRightVowels.at(right.note->id))
                    return reject("Replacement would change the existing VC route's exact vowel/consonant pronunciation; choose a compatible same-sound body");
            }
        }
        if(!resolution.finish(error))return reject(error);
    }
    if(!preserveTrackIds.empty())
    {
        if(incidentGroups.empty())for(std::size_t i=0;i<snapshots.size();++i)if(const auto track=graphTracks.find(snapshots[i].trackId);track!=graphTracks.end())
            for(auto& parent:track->second.clips)if(parent.id==snapshots[i].original.id){parent=candidates[i];break;}
        try
        {
            std::size_t work=0;constexpr std::size_t budget=4000000;
            for(const auto& id:preserveTrackIds)
            {
                const auto after=AudioEngine::projectTrackNotePitch(graphTracks.at(id),pitchConnections);
                for(const auto& before:originalHostPitch.at(id))
                {
                    const auto current=std::find_if(after.begin(),after.end(),[&](const auto& p){return p.noteId==before.noteId;});
                    if(current==after.end()||!before.continuousLocalCents||!current->continuousLocalCents
                        ||std::abs(before.supportStartSeconds-current->supportStartSeconds)>1.e-8||std::abs(before.supportEndSeconds-current->supportEndSeconds)>1.e-8)
                        return reject("Manual replacement cannot retain the original complete host pitch support");
                    const auto from=before.supportStartSeconds-before.absoluteStartSeconds,to=before.supportEndSeconds-before.absoluteStartSeconds;
                    const auto steps=static_cast<std::size_t>(std::ceil((to-from)/.001));if(steps>budget-work)return reject("Manual host pitch verification exceeds point budget");
                    std::vector<double> times;times.reserve(steps+before.sampledLocalCents.size()+current->sampledLocalCents.size()+1);
                    for(std::size_t i=0;i<=steps;++i)times.push_back(from+(to-from)*i/std::max(std::size_t(1),steps));
                    for(const auto& p:before.sampledLocalCents)times.push_back(p.timeSeconds);for(const auto& p:current->sampledLocalCents)times.push_back(p.timeSeconds);
                    if(times.size()>budget-work)return reject("Manual host pitch verification exceeds point budget");work+=times.size();
                    for(const auto time:times)
                        if(!std::isfinite(before.continuousLocalCents(time))||!std::isfinite(current->continuousLocalCents(time))
                            ||std::abs(before.continuousLocalCents(time)-current->continuousLocalCents(time))>.02f)
                            return reject("Manual replacement would change the complete heard PB/VBR/host target; no source was changed");
                }
            }
        }
        catch(const std::exception& exception){return reject("Manual host target verification failed: "+juce::String(exception.what()));}
        report.diagnostics.add("Preserved complete original host PB/VBR target and all projected track notes (0.02 cent verification)");
    }
    {
        const juce::ScopedLock guard(lock);if(revision!=expectedRevision||documentSerial!=expectedDocument)return reject("The score changed while material source files were being validated");
        std::vector<ClipData*> destinations;for(const auto& snapshot:snapshots){ClipData* found=nullptr;for(auto& track:project.tracks)if(track.id==snapshot.trackId)for(auto& parent:track.clips)if(parent.id==snapshot.original.id){if(found)return reject("Ambiguous destination source parent");found=&parent;}if(!found)return reject("The destination score parent disappeared");destinations.push_back(found);}
        if(!graphTracks.empty())for(std::size_t i=0;i<snapshots.size();++i)
        {
            const auto& before=snapshots[i].original;const auto& now=*destinations[i];
            const auto same=[](const ClipData& a,const ClipData& b)
            {return a.id==b.id&&a.nativeSourcePitch==b.nativeSourcePitch&&a.nativeSourcePitchComplete==b.nativeSourcePitchComplete
                &&a.nativeSourcePitchPending==b.nativeSourcePitchPending&&a.materialSourceAnalysisPending==b.materialSourceAnalysisPending;};
            if(before.parts.size()!=now.parts.size())return reject("Source analysis ownership changed during grouped replacement; retry");
            if(before.parts.empty()){if(!same(before,now))return reject("Source analysis completed during grouped replacement; retry");}
            else for(std::size_t j=0;j<before.parts.size();++j)if(!same(before.parts[j],now.parts[j]))return reject("Source analysis completed during grouped replacement; retry");
        }
        mpdiag("prepared result candidates="+juce::String(int(candidates.size()))+" tickets="+juce::String(int(report.tickets.size()))+" err="+error);
    report.changed=!candidates.empty();report.pendingAnalysis=!report.tickets.empty();if(!candidates.empty())report.clipId=candidates.front().id;if(!report.tickets.empty()){report.ticket=report.tickets.front();report.sourcePartId=report.ticket.sourcePartId;}
    // A silent non-change is indistinguishable from a broken click. Say why the
    // transaction produced no candidate at all.
    if(!report.changed&&!report.rejected)
        report.diagnostics.add("No source owner could be restructured for the selected note; the live score was not changed");
        if(apply&&report.changed){pushUndoLocked();for(std::size_t i=0;i<candidates.size();++i)*destinations[i]=std::move(candidates[i]);}
    }
    if(nonlinearAttempts)report.diagnostics.add("Nonlinear protected-body stretch: attempts="+juce::String(juce::int64(nonlinearAttempts))+" applied="+juce::String(juce::int64(nonlinearApplied))+(nonlinearReasons.isEmpty()?juce::String():(" first refusal: "+nonlinearReasons[0])));
    if(apply&&report.changed)sendChangeMessage();return report;
}
