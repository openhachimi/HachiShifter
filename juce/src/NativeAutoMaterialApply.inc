// Included inside namespace hachi in ProjectModel.cpp. One staged transaction,
// reusing native score replacement, material construction and virtual graph APIs.
bool nativeAutomaticMaterialBridgeSupported(const TrackData& track, juce::String& error)
{
    error.clear();
    if (!trackShowsAllNativeRegions(track) || trackUsesVoicebankSynthesis(track)
        || (track.pitchAlgorithm != PitchAlgorithm::nsfHifigan && track.pitchAlgorithm != PitchAlgorithm::world
            && track.pitchAlgorithm != PitchAlgorithm::mld5 && !isWcsPitch(track.pitchAlgorithm))
        || track.stretchAlgorithm == StretchAlgorithm::wcsNonLoop
        || track.stretchAlgorithm == StretchAlgorithm::hifiShifterMel)
    { error = juce::String::fromUTF8("Automatic material bridges require native FBFQ·羽, WCSNDM, NSF or WORLD and a supported stretch mode"); return false; }
    return true;
}

// Re-running an automatic route may replace its own unedited auxiliary bridges.
// A user graph, partial ordinary-endpoint scope or author graph controls is never
// silently rewritten. automaticallyCreated is the existing persisted authority.
static bool detachAutomaticMaterialRoutes(ProjectData& data,const std::set<juce::String>& scope,
    bool replaceSelectedConnections,bool& changed,juce::StringArray& diagnostics,juce::String& error)
{
    std::set<juce::String> groups,auxiliary;
    for(const auto& g:data.nativeVirtualGroups)
    {
        if(std::none_of(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),[&](const auto& id){return scope.count(id)!=0;}))continue;
        const bool authored=!g.automaticallyCreated||!g.pitchCurve.empty()||!g.hopPitchCurves.empty()||!g.handoverWindows.empty();
        if((authored&&!replaceSelectedConnections)||g.splitTransition||!g.extraSplitTransitions.empty())
        {error="An authored virtual route intersects automatic selection; explicitly authorize rebuilding selected connections first (split-source proofs require manual dissolution)";return false;}
        for(const auto& id:g.orderedNoteIds)
        {
            const NoteData* note=nullptr;const ClipData* parent=nullptr;
            for(const auto& t:data.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==id)
            {if(note){error="Ambiguous prior automatic route identity";return false;}note=&n;parent=&p;}
            if(!note||!parent){error="A prior automatic route lost an exact endpoint";return false;}
            if(note->pronunciationKind!=PronunciationKind::transition)
            {if(!scope.count(id)){error="Select all ordinary endpoints of an existing automatic material route";return false;}continue;}
            bool exactAuxiliaryOwner=parent->parts.empty();
            if(replaceSelectedConnections&&parent->parts.size()==1)
            {
                // Explicit source rebind uses the same ordinary replacement
                // authority, which wraps this helper in one exact child. That
                // is not ambiguous ownership or an extra authored audio part.
                const auto& part=parent->parts.front();
                exactAuxiliaryOwner=part.id.isNotEmpty()&&note->clipPartId==part.id&&part.parts.empty()
                    &&part.sourceFile!=juce::File{}&&!part.sourceFile.hasFileExtension("ust;ustx;mid;midi;mpd;hjpx;hspx")
                    &&std::abs(part.startSeconds)<=1.e-8&&std::abs(part.durationSeconds-parent->durationSeconds)<=1.e-8;
            }
            if(!g.automaticallyCreated||!note->nativeTransition||!note->materialTargetPitchLocked||note->nativeScoreMaterialAligned
                ||note->materialAudioId.isEmpty()||note->materialRegionId.isEmpty()||!exactAuxiliaryOwner||parent->notes.size()!=1
                ||(!replaceSelectedConnections&&(note->nativePitchHandlesPlaced||!note->pitchControlPoints.empty()
                    ||std::any_of(note->contour.begin(),note->contour.end(),[](const auto& p){return p.hasManualTarget;}))))
            {error="An existing auxiliary bridge has authored/ambiguous ownership; automatic selection did not remove it";return false;}
            auxiliary.insert(id);
        }
        groups.insert(g.id);
        diagnostics.add("Rebuild selected virtual route: "+g.id+"; stored group controls="+juce::String(int(g.pitchCurve.size()))
            +"; hop curves="+juce::String(int(g.hopPitchCurves.size()))+"; handover windows="+juce::String(int(g.handoverWindows.size())));
    }
    std::set<juce::String> direct;
    for(const auto& c:data.nativeConnections)
    {
        if(!scope.count(c.leftNoteId)&&!scope.count(c.rightNoteId))continue;
        if(!scope.count(c.leftNoteId)||!scope.count(c.rightNoteId))
        {error="Select both endpoints of an existing source connection before automatic rebuilding";return false;}
        if(!replaceSelectedConnections&&(!c.pitchCurve.empty()||!c.amplitudeCurve.empty()))
        {error="A selected connection has authored controls; explicitly authorize rebuilding selected connections first";return false;}
        direct.insert(c.id);diagnostics.add("Rebuild selected source connection: "+c.id);
    }
    if(groups.empty()&&direct.empty())return true;
    for(const auto& g:data.nativeVirtualGroups)if(!groups.count(g.id))for(const auto& id:g.orderedNoteIds)if(auxiliary.count(id))
    {error="An auxiliary bridge is shared with an unrelated author route";return false;}
    std::erase_if(data.nativeVirtualGroups,[&](const auto& g){return groups.count(g.id)!=0;});
    std::erase_if(data.nativeConnections,[&](const auto& c){return direct.count(c.id)||auxiliary.count(c.leftNoteId)||auxiliary.count(c.rightNoteId);});
    if(!auxiliary.empty())diagnostics.add("Remove prior automatic non-score typed bridge helpers: "+juce::String(int(auxiliary.size())));
    for(auto& t:data.tracks)std::erase_if(t.clips,[&](const auto& p)
        {return p.notes.size()==1&&auxiliary.count(p.notes.front().id)!=0;});
    changed=true;return true;
}

// Explicit auto-selection only. Empty uses the existing no-source score owner;
// no mute marker, old SourceFile, renderer or file-IO side channel is introduced.
template<class MakeId>
static bool clearAutomaticMaterialSources(ProjectData& data,const std::set<juce::String>& missing,
    bool& changed,juce::String& error,MakeId makeId)
{
    constexpr double epsilon=1.e-8;
    for(auto& track:data.tracks)for(auto& parent:track.clips)
    {
        std::vector<std::pair<double,double>> holes;
        for(const auto& n:parent.notes)if(missing.count(n.id))holes.push_back({n.startSeconds,n.startSeconds+n.durationSeconds});
        if(holes.empty())continue;
        std::sort(holes.begin(),holes.end());
        std::vector<std::pair<double,double>> merged;
        for(const auto& h:holes)
        {if(!merged.empty()&&h.first<=merged.back().second+epsilon)merged.back().second=std::max(merged.back().second,h.second);else merged.push_back(h);}
        for(const auto& n:parent.notes)if(!missing.count(n.id))for(const auto& h:merged)
            if(n.startSeconds<h.second-epsilon&&n.startSeconds+n.durationSeconds>h.first+epsilon)
            {error="An unselected score note overlaps the explicit empty-source interval";return false;}
        const auto original=parent;
        std::vector<ClipData> owners=original.parts.empty()?std::vector<ClipData>{original}:original.parts;
        std::vector<ClipData> parts;std::map<juce::String,juce::String> noteOwners;
        bool parentChanged=original.nativeAudioLinked&&std::any_of(owners.begin(),owners.end(),[](const auto& o)
            {return o.sourceFile!=juce::File{}&&!o.sourceFile.hasFileExtension("ust;ustx;mid;midi");});
        juce::String emptyId;
        // Reuse a pristine placeholder, so an already-empty repeat is a no-op.
        for(const auto& o:owners)if(o.sourceFile==juce::File{}&&!o.materialSourceAnalysisPending&&!o.nativeSourcePitchPending)
        {emptyId=o.id;break;}
        for(auto owner:owners)
        {
            owner.notes.clear();owner.parts.clear();
            // Promoting an unpartitioned score clip to a child must not reuse
            // the still-live parent's identity. Retained notes are rebound below.
            if(original.parts.empty())owner.id=makeId("source-retained");
            const auto owns=[&](const NoteData& n){return original.parts.empty()||n.clipPartId==owner.id;};
            const auto offset=original.parts.empty()?0.:owner.startSeconds;
            const bool physical=owner.sourceFile!=juce::File{}&&!owner.sourceFile.hasFileExtension("ust;ustx;mid;midi");
            bool selectedOwner=false,retainedOwner=false;
            for(const auto& n:original.notes)if(owns(n)){selectedOwner|=missing.count(n.id)!=0;retainedOwner|=missing.count(n.id)==0;}
            std::vector<std::pair<double,double>> cuts;
            // Empty is the absence of THIS selected source use, not a global
            // beat-wide silencer. Independent neighbouring CV owners keep their
            // complete C/P and original approved source clock.
            if(physical&&selectedOwner)for(const auto& h:merged)
            {
                const auto a=std::max(0.,h.first-offset),b=std::min(owner.durationSeconds,h.second-offset);
                if(b<=a+epsilon)continue;
                std::vector<std::pair<double,double>> keepC;
                const auto clock=nativeClipClock(owner);
                for(const auto& n:original.notes)if(owns(n)&&!missing.count(n.id)&&n.nativeScoreMaterialAligned
                    &&n.pronunciationKind==PronunciationKind::normal&&n.startSeconds>=h.second-epsilon)
                {
                    auto local=n;local.startSeconds-=offset;
                    NativeScoreMaterialSupport support;juce::String why;
                    if(!nativeScoreMaterialAudioSupport(local,owner,clock,support,why))continue;
                    for(const auto& s:n.nativeSegments)if(s.role==NativeSegmentRole::consonant
                        &&std::isfinite(s.sourceStartSeconds)&&std::isfinite(s.sourceEndSeconds))
                    {
                        const auto from=std::max(support.sourceBegin,n.nativeSourceStartSeconds+s.sourceStartSeconds);
                        const auto to=std::min(support.alignmentSource,n.nativeSourceStartSeconds+s.sourceEndSeconds);
                        if(to<=from+epsilon)continue;
                        const auto cFrom=std::max(a,nativeTargetTimeAt(clock,from-owner.sourceOffsetSeconds));
                        const auto cTo=std::min(b,nativeTargetTimeAt(clock,to-owner.sourceOffsetSeconds));
                        if(cTo>cFrom+epsilon)keepC.push_back({cFrom,cTo});
                    }
                }
                std::sort(keepC.begin(),keepC.end());double cursor=a;
                for(const auto& c:keepC)
                {if(c.first>cursor+epsilon)cuts.push_back({cursor,c.first});cursor=std::max(cursor,c.second);}
                if(b>cursor+epsilon)cuts.push_back({cursor,b});
            }
            if(!selectedOwner&&cuts.empty())
            {parts.push_back(owner);for(const auto& n:original.notes)if(owns(n))noteOwners[n.id]=owner.id;continue;}
            if(!physical)
            {
                // A score provenance file is not a physical sample. Retained
                // notes may keep it, but cleared notes never point back to it.
                if(retainedOwner){parts.push_back(owner);for(const auto& n:original.notes)if(owns(n)&&!missing.count(n.id))noteOwners[n.id]=owner.id;}
                if(selectedOwner&&owner.sourceFile!=juce::File{})parentChanged=true;
                continue;
            }
            parentChanged=true;
            if(!retainedOwner)continue; // discard this selected physical use, including its margins
            auto base=owner;base.startSeconds=0;base.notes.clear();base.parts.clear();base.sourceTimeMap=nativeClipClock(owner);
            if(original.parts.empty())
            {
                base.gain=1;base.gainEnvelope.clear();base.inheritedGainEnvelopes.clear();
                base.fadeInSeconds=base.fadeOutSeconds=base.crossfadeInSeconds=base.crossfadeOutSeconds=0;
                base.muted=owner.materialSourceAnalysisPending;base.materialSourceResumeMuted=false;
            }
            double from=0;
            const auto emit=[&](double a,double b)->bool
            {
                if(b<=a+epsilon)return true;
                std::vector<juce::String> members;
                for(const auto& n:original.notes)if(owns(n)&&!missing.count(n.id)
                    &&n.startSeconds+n.durationSeconds>offset+a+epsilon&&n.startSeconds<offset+b-epsilon)members.push_back(n.id);
                if(members.empty())return true;
                auto pieces=slicedClipParts({base},a,b,false,true);
                if(pieces.size()!=1){error="Cannot preserve the retained physical source clock around an empty interval";return false;}
                auto p=std::move(pieces.front());p.id=makeId("source-retained");p.startSeconds=offset+a;p.notes.clear();
                p.nativeAudioLinked=false;p.nativePitchGroupId.clear();
                for(const auto& id:members)if(!noteOwners.emplace(id,p.id).second)
                {error="A retained note crosses the explicit empty-source cut";return false;}
                parts.push_back(std::move(p));return true;
            };
            for(const auto& cut:cuts){if(!emit(from,cut.first))return false;from=std::max(from,cut.second);}
            if(!emit(from,owner.durationSeconds))return false;
        }
        bool noteChanged=false;
        for(const auto& n:original.notes)if(missing.count(n.id))
            noteChanged|=n.materialAudioId.isNotEmpty()||n.materialRegionId.isNotEmpty()||n.materialBoundAlias.isNotEmpty()
                ||n.nativeScoreMaterialAligned||n.materialConnectedNextRegionId.isNotEmpty()||n.materialLocalOverride;
        if(!parentChanged&&!noteChanged)continue;
        if(emptyId.isEmpty()||original.parts.empty())emptyId=makeId("score-empty");
        if(std::none_of(parts.begin(),parts.end(),[&](const auto& p){return p.id==emptyId;}))
        {ClipData empty;empty.id=emptyId;empty.durationSeconds=parent.durationSeconds;parts.push_back(std::move(empty));}
        for(auto& n:parent.notes)
        {
            if(!missing.count(n.id))
            {
                const auto owner=noteOwners.find(n.id);if(owner==noteOwners.end()){error="A retained note lost its exact source owner while clearing";return false;}
                const bool ownerReplaced=original.parts.empty()||n.clipPartId!=owner->second;
                n.clipPartId=owner->second;
                const auto p=std::find_if(parts.begin(),parts.end(),[&](const auto& v){return v.id==n.clipPartId;});
                if(ownerReplaced&&p!=parts.end()&&n.nativeScoreMaterialAligned&&n.nativeSourceStartSeconds>=0)
                {
                    const auto clock=nativeClipClock(*p);
                    if(clock.size()<2){error="A retained score source lost its actual clock";return false;}
                    const auto oldStart=n.nativeSourceStartSeconds;
                    const auto a=std::max(oldStart,p->sourceOffsetSeconds+clock.front().sourceSeconds);
                    const auto b=std::min(n.nativeSourceEndSeconds,p->sourceOffsetSeconds+clock.back().sourceSeconds);
                    if(b<=a+epsilon){error="An empty-source cut would remove a retained pronunciation";return false;}
                    std::vector<NativeSegment> segments;
                    for(auto s:n.nativeSegments)
                    {
                        const auto from=std::max(a,oldStart+s.sourceStartSeconds),to=std::min(b,oldStart+s.sourceEndSeconds);
                        if(to<=from+epsilon)continue;
                        s.sourceStartSeconds=from-a;s.sourceEndSeconds=to-a;
                        s.alignmentSeconds=juce::jlimit(a,b,oldStart+s.alignmentSeconds)-a;segments.push_back(std::move(s));
                    }
                    n.nativeSourceStartSeconds=a;n.nativeSourceEndSeconds=b;n.nativeSegments=std::move(segments);
                }
                for(const auto& old:original.notes)if(missing.count(old.id)&&old.materialAudioId==n.materialAudioId
                    &&old.materialRegionId==n.materialConnectedNextRegionId)n.materialConnectedNextRegionId.clear();
                continue;
            }
            n.clipPartId=emptyId;
            n.materialAudioId.clear();n.materialRegionId.clear();n.materialBoundAlias.clear();n.materialAdditionalAliases.clear();n.materialConnectedNextRegionId.clear();
            n.materialSourceStartSeconds=n.materialSourceEndSeconds=n.nativeSourceStartSeconds=n.nativeSourceEndSeconds=-1;
            n.nativeScoreMaterialAligned=false;n.nativeSourceTrendTranspose=false;n.materialLocalOverride=false;n.materialReferenceUnresolved=false;
            n.nativeSegments.clear();n.nativePronunciationEdges.reset();n.nativeTransition.reset();
            n.nativeRole=NativeSegmentRole::unknown;n.nativeProvenance="estimated";n.nativeConfidence=0;
            n.pronunciationKind=PronunciationKind::normal;n.nativeUnpitched=false;
            // Keep the complete author Note (including contour/controls, centre,
            // lyrics, MIDI, duration and gain). No old analysis is replayed here.
        }
        parent.parts=std::move(parts);parent.sourceFile=juce::File{};parent.nativeAudioLinked=false;
        parent.nativePitchGroupId.clear();
        if(original.parts.empty()&&parent.materialSourceAnalysisPending)parent.muted=parent.materialSourceResumeMuted;
        parent.materialSourceFingerprint.clear();parent.materialSourceUsageGroupId.clear();parent.materialSourceAnalysisPending=false;
        parent.nativeSourcePitch.reset();parent.nativeSourcePitchComplete=parent.nativeSourcePitchPending=false;parent.nativeTrimClock.clear();
        changed=true;
    }
    // Remove only relations whose physical endpoint was explicitly cleared.
    // Unrelated author graphs/curves remain byte-for-byte in the project.
    std::set<juce::String> disconnected=missing;
    std::erase_if(data.nativeConnections,[&](const auto& link)
    {if(!missing.count(link.leftNoteId)&&!missing.count(link.rightNoteId))return false;disconnected.insert(link.leftNoteId);disconnected.insert(link.rightNoteId);changed=true;return true;});
    std::erase_if(data.nativeVirtualGroups,[&](const auto& group)
    {if(std::none_of(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),[&](const auto& id){return missing.count(id)!=0;}))return false;
     disconnected.insert(group.orderedNoteIds.begin(),group.orderedNoteIds.end());changed=true;return true;});
    for(auto& t:data.tracks)for(auto& p:t.clips)for(auto& n:p.notes)if(disconnected.count(n.id))
    {if(n.connectedToPrevious||n.connectedToNext)changed=true;n.connectedToPrevious=n.connectedToNext=false;}
    return true;
}

ProjectModel::MaterialSourceReplacementReport ProjectModel::applyAutomaticMaterialSources(
    const std::vector<MaterialSourceChoice>& choices, const std::vector<MaterialBridgeChoice>& bridges,
    std::uint64_t expectedRevision, juce::String& error, bool apply,
    const std::vector<juce::String>& missingNoteIds, bool replaceSelectedConnections,
    const juce::String& referenceTargetTrackId, bool coverEveryScoredNote, bool preserveExistingSources)
{
    MaterialSourceReplacementReport report; error.clear();
    const auto applyTracePath=juce::SystemStats::getEnvironmentVariable("HACHI_PLAN_TRACE",{});
    const auto applyTraceStart=juce::Time::getMillisecondCounterHiRes();
    const auto applyTrace=[&](const char* phase)
    {if(applyTracePath.isNotEmpty())juce::File(applyTracePath).appendText(juce::String("apply ")+phase+" elapsed_ms="
        +juce::String(juce::Time::getMillisecondCounterHiRes()-applyTraceStart,1)+"\n");};
    const auto reject = [&](const juce::String& why)
    {
        const auto message = why;
        report = {}; report.rejected = true; report.diagnostics.add(message); error = message; return report;
    };
    if ((choices.empty() && missingNoteIds.empty()) || choices.size() > 4096 || bridges.size() > 4096
        || missingNoteIds.size() > 4096 || choices.size()+missingNoteIds.size()>4096)
        return reject("Automatic assignment requires a bounded, nonempty score selection");
    if(preserveExistingSources&&(bridges.empty()||!missingNoteIds.empty()||replaceSelectedConnections||referenceTargetTrackId.isNotEmpty()))
        return reject("Bridge-only insertion requires real bridges, exact live endpoints and no source-clearing/reference scope");
    std::set<juce::String> missing(missingNoteIds.begin(),missingNoteIds.end());
    if(missing.size()!=missingNoteIds.size()||missing.count(juce::String{}))return reject("Duplicate or empty missing score-note identity");
    for(const auto& choice:choices)if(missing.count(choice.noteId))return reject("A score note cannot be both assigned and explicitly empty");
    std::map<juce::String,juce::String> referenceManifests;
    for(const auto& choice:choices)if(choice.referenceSelectionManifest!=juce::File{})
    {
        const auto key=choice.referenceSelectionManifest.getFullPathName();
        const auto [at,inserted]=referenceManifests.emplace(key,choice.referenceSelectionSHA256);
        if(choice.referenceSelectionSHA256.length()!=64||(!inserted&&at->second!=choice.referenceSelectionSHA256))
            return reject("Independent UTAU selection witnesses disagree");
    }
    for(const auto& [path,sha]:referenceManifests)if(juce::SHA256(juce::File(path)).toHexString()!=sha)
        return reject("Original UTAU OTO changed after independent selection");
    ProjectModel staged;
    struct DerivedOwnerState
    {
        std::shared_ptr<const void> pitch;
        bool complete = false, pending = false, materialPending = false;
    };
    using OwnerKey = std::tuple<juce::String, juce::String, juce::String>;
    const auto derivedOwners = [](const ProjectData& data)
    {
        std::map<OwnerKey, DerivedOwnerState> result;
        for (const auto& t : data.tracks) for (const auto& p : t.clips)
        {
            const auto add = [&](const ClipData& owner)
            { result[{t.id, p.id, owner.id}] = {owner.nativeSourcePitch, owner.nativeSourcePitchComplete, owner.nativeSourcePitchPending, owner.materialSourceAnalysisPending}; };
            if (p.parts.empty()) add(p); else for (const auto& owner : p.parts) add(owner);
        }
        return result;
    };
    std::map<OwnerKey, DerivedOwnerState> originalDerived;
    std::uint64_t originalDocument = 0;
    {
        const juce::ScopedLock guard(lock);
        if (revision != expectedRevision) return reject("The project changed while automatic material selection was pending");
        originalDocument = documentSerial;
        staged.project = project; // one complete snapshot, not one per candidate/bridge
    }
    originalDerived = derivedOwners(staged.project); // no allocation/walk under live Model lock
    bool projectedTargets=false;
    if(referenceTargetTrackId.isNotEmpty())
    {
        std::size_t beforeCount=0;for(const auto& t:staged.project.tracks)for(const auto& c:t.clips)beforeCount+=c.notes.size();
        auto trackId=referenceTargetTrackId;
        std::vector<juce::String> ids=missingNoteIds;
        for(const auto& choice:choices)ids.push_back(choice.noteId);
        if(!projectScoreReferenceTargets(staged.project,trackId,ids,error))return reject(error);
        if(trackId!=referenceTargetTrackId)return reject("Automatic reference output must target its paired tuning layer");
        std::size_t afterCount=0;for(const auto& t:staged.project.tracks)for(const auto& c:t.clips)afterCount+=c.notes.size();
        projectedTargets=afterCount!=beforeCount;
    }
    staged.revision = expectedRevision;
    staged.suppressNestedUndo = true; // staged APIs must not copy the whole project into staged history
    std::set<juce::String> affectedParents;
    for(const auto& id:missing)
    {
        const NoteData* found=nullptr;const TrackData* track=nullptr;const ClipData* parent=nullptr;
        for(const auto& t:staged.project.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==id)
        {if(found)return reject("Ambiguous missing score-note identity");found=&n;track=&t;parent=&p;}
        if(!found||!track||!parent||!trackShowsAllNativeRegions(*track)||found->pronunciationKind==PronunciationKind::transition
            ||!std::isfinite(found->startSeconds)||!std::isfinite(found->durationSeconds)||found->durationSeconds<.001)
            return reject("Explicit empty-source scope requires exact native non-transition score notes");
        const ClipData* owner=parent->parts.empty()?parent:nullptr;
        for(const auto& p:parent->parts)if(p.id==found->clipPartId){if(owner)return reject("Ambiguous missing-source owner");owner=&p;}
        if(!owner)return reject("Missing score note has no exact source owner");
        affectedParents.insert(parent->id);
    }
    bool cleared=false;
    auto scope=missing;for(const auto& c:choices)scope.insert(c.noteId);
    juce::StringArray connectionDiagnostics;
    if(!preserveExistingSources)
    {
        if(!detachAutomaticMaterialRoutes(staged.project,scope,replaceSelectedConnections,cleared,connectionDiagnostics,error))return reject(error);
        if(!clearAutomaticMaterialSources(staged.project,missing,cleared,error,[](const char* prefix){return ProjectModel::makeId(prefix);}))return reject(error);
    }
    struct Endpoint
    {
        juce::String trackId, parentId, label;
        double start = 0, duration = 0;
        float pitch = 60;
        NativeScoreMaterialSource source;
    };
    std::map<juce::String, Endpoint> endpoints;
    std::map<juce::String, const MaterialSourceChoice*> selected;
    auto sourceChoices = choices;
    NativeAutomaticMaterialQualityPolicy operationQuality;
    const auto observeQuality=[&](const NativeAutomaticMaterialQualityPolicy& policy)
    {
        if(!nativeAutomaticQualityActive(policy))return true;
        if(!validateNativeAutomaticQualityPolicy(policy,error))return false;
        if(!nativeAutomaticQualityActive(operationQuality))operationQuality=policy;
        return operationQuality==policy;
    };
    for(const auto& c:choices)if(!observeQuality(c.automaticQuality))return reject(error.isEmpty()?juce::String("Automatic quality policies disagree within one batch"):error);
    for(const auto& b:bridges)if(!observeQuality(b.automaticQuality))return reject(error.isEmpty()?juce::String("Automatic quality policies disagree within one batch"):error);
    if(nativeAutomaticQualityActive(operationQuality))
    {
        for(const auto& c:choices)if(c.automaticQuality!=operationQuality)return reject("Automatic quality policies disagree within one batch (including empty epoch)");
        for(const auto& b:bridges)if(b.automaticQuality!=operationQuality)return reject("Automatic quality policies disagree within one batch (including empty epoch)");
    }
    std::set<const std::vector<SampleRegionSetting>*> rowSets;
    std::size_t rowBudget = 0;
    const auto boundedRows = [&](const std::shared_ptr<const std::vector<SampleRegionSetting>>& rows)
    {
        if (!rows || rows->empty() || rows->size() > 65536) return false;
        if (rowSets.insert(rows.get()).second)
        { if (rows->size() > 262144 - rowBudget) return false; rowBudget += rows->size(); }
        return true;
    };
    for (const auto& b : bridges) if (!boundedRows(b.completeRows)) return reject("Automatic bridge source annotation size cap exceeded or complete rows missing");
    for (auto& c : sourceChoices)
    {
        c.useSourceTiming = true; // explicit automatic policy; no old bank P override
        if (!boundedRows(c.completeRows)) return reject("Automatic source annotation size cap exceeded or complete rows missing");
        if (c.noteId.isEmpty() || !selected.emplace(c.noteId, &c).second)
            return reject("Duplicate or missing automatic score-note identity");
        const TrackData* track = nullptr; const ClipData* parent = nullptr; const NoteData* note = nullptr;
        for (const auto& t : staged.project.tracks) for (const auto& p : t.clips) for (const auto& n : p.notes)
            if (n.id == c.noteId)
            { if (note) return reject("Ambiguous automatic score-note identity"); track = &t; parent = &p; note = &n; }
        if (!track || !parent || !note || !trackShowsAllNativeRegions(*track))
            return reject("Automatic assignment requires exact native score notes");
        if(c.honourAuthoredPreutterance&&note->utauPreutteranceOverrideEnabled)c.useSourceTiming=false; // explicit opt-in; legacy source-timing requests stay exact
        if(note->importedConsonantVelocityAmbiguous)
            return reject("Unsupported non-uniform imported phoneme velocities require an explicit phone-to-source mapping: "+note->id);
        const ClipData* owner = parent->parts.empty() ? parent : nullptr;
        for (const auto& part : parent->parts) if (part.id == note->clipPartId)
        { if (owner) return reject("Ambiguous automatic source ownership"); owner = &part; }
        if (!owner || (!preserveExistingSources&&!note->nativeScoreMaterialAligned && owner->sourceFile != juce::File{}
            && !owner->sourceFile.hasFileExtension("ust;ustx;mid;midi")))
            return reject("Automatic assignment does not reinterpret legacy physical-source tuning");
        if((preserveExistingSources||c.retainExactAutomaticEndpoint)&&(owner->sourceFile!=c.audio||note->materialAudioId!=c.audioId
            ||note->materialRegionId!=c.regionId||owner->materialSourceFingerprint.length()!=64
            ||(!c.alias.isEmpty()&&note->materialBoundAlias!=c.alias)))
            return reject("Bridge-only endpoint witness no longer matches its exact live material binding");
        const auto start = parent->startSeconds + note->startSeconds;
        if (!std::isfinite(start) || start < 0 || !std::isfinite(note->durationSeconds) || note->durationSeconds < .001
            || !std::isfinite(start + note->durationSeconds) || !std::isfinite(note->midiNote))
            return reject("Invalid automatic score geometry or pitch");
        affectedParents.insert(parent->id);
        const SampleRegionSetting* row=nullptr;
        for(const auto& r:*c.completeRows)if(r.materialAudioId==c.audioId&&r.materialRegionId==c.regionId)
        {if(row)return reject("Ambiguous automatic pronunciation identity");row=&r;}
        if(!row||row->pronunciationKind!=PronunciationKind::normal||row->nativeTransition)
            return reject("An automatic score body must be one exact normal pronunciation, not a transition");
        Endpoint endpoint;endpoint.trackId=track->id;endpoint.parentId=parent->id;endpoint.label=note->label.trim();
        endpoint.start=start;endpoint.duration=note->durationSeconds;endpoint.pitch=note->midiNote;
        endpoint.source={c.noteId,c.audioId,c.regionId,c.audio,*row,c.completeRows,start,note->durationSeconds,false,0,
            note->importedConsonantVelocity.value_or(double(note->utauConsonantVelocity==inheritedUtauConsonantVelocity?track->utauConsonantVelocity:note->utauConsonantVelocity)),{},c.sustainEvidence};
        endpoint.source.consonantVelocityKnown=note->importedConsonantVelocity.has_value()||note->utauConsonantVelocity!=inheritedUtauConsonantVelocity||track->utauConsonantVelocity!=100;
        endpoint.source.preutteranceKnown=c.honourAuthoredPreutterance&&note->utauPreutteranceOverrideEnabled;
        endpoint.source.targetPreutterance=note->utauPreutteranceSeconds;
        endpoint.source.automaticQuality=operationQuality;
        endpoints.emplace(c.noteId,std::move(endpoint));
    }
    std::map<juce::String,NativeElasticClockBudget> actualQualityBudgets;
    if(nativeAutomaticQualityActive(operationQuality)&&!preserveExistingSources)
    {
        // Rebuild from exact live score endpoints and immutable selected rows.
        // Caller metrics/booleans are deliberately NOT consulted by this gate.
        std::map<std::pair<juce::String,juce::String>,std::vector<NativeScoreMaterialSource>> byParent;
        for(const auto& [id,endpoint]:endpoints){juce::ignoreUnused(id);byParent[{endpoint.trackId,endpoint.parentId}].push_back(endpoint.source);}
        for(const auto& [parent,nodes]:byParent)
        {
            juce::ignoreUnused(parent);std::vector<NativeScoreMaterialGroup> clocks;
            if(!planNativeScoreMaterialClocks(nodes,clocks,error))return reject(error);
            for(const auto& group:clocks)for(const auto index:group.members)
            {
                const auto budget=nativeScoreElasticBudget(nodes[index],group);
                if(!validateNativeElasticBudget(budget,operationQuality,error))return reject(error+": "+nodes[index].noteId);
                actualQualityBudgets.emplace(nodes[index].noteId,budget);
            }
        }
    }
    // Existing author groups are never silently dissolved, extended, or rebuilt
    // by source selection. New bridges within THIS transaction may share ends.
    if(!preserveExistingSources)for (const auto& group : staged.project.nativeVirtualGroups)
        for (const auto& id : group.orderedNoteIds) if (selected.count(id))
            return reject("An automatic score endpoint already belongs to a virtual group; edit or dissolve it explicitly first");
    std::set<juce::String> incoming, outgoing;
    for (const auto& b : bridges)
    {
        if (b.leftNoteId == b.rightNoteId || !selected.count(b.leftNoteId) || !selected.count(b.rightNoteId)
            || !incoming.insert(b.rightNoteId).second || !outgoing.insert(b.leftNoteId).second)
            return reject("A bridge needs distinct selected endpoints and one incoming/outgoing route per score note");
        const auto& left = endpoints.at(b.leftNoteId); const auto& right = endpoints.at(b.rightNoteId);
        if (left.trackId != right.trackId || std::abs(left.start + left.duration - right.start) > 1.e-8)
            return reject("Automatic bridges cannot cross tracks, rests, holes or score gaps");
        const auto track = std::find_if(staged.project.tracks.begin(), staged.project.tracks.end(), [&](const auto& t) { return t.id == left.trackId; });
        if (track == staged.project.tracks.end() || !nativeAutomaticMaterialBridgeSupported(*track, error)) return reject(error);
    }
    MaterialPronunciationCatalog::ResolutionSession bridgeSources;
    std::map<juce::String,std::shared_ptr<const OttoMaterialIO::Document>> bridgeDocuments;
    std::map<juce::String,std::vector<juce::String>> bridgeIdsByManifest;
    for(const auto& b:bridges)if(b.manifest!=juce::File{})bridgeIdsByManifest[b.manifest.getFullPathName()].push_back(b.audioId);
    // Exact physical identity of every bridge recording, read ONCE on the bounded
    // worker pool. The per-bridge serial full-file hash was the single largest
    // commit cost on a real lane (~12 s of 238 files). The same bytes are still
    // proven: each file must hash to the exact signed audioSHA below, and the
    // final mediaFingerprints pass re-reads every one of them again.
    std::map<juce::String,juce::String> bridgeAudioSHA;
    {
        std::vector<juce::String> files;std::set<juce::String> seen;
        const auto collect=[&](const juce::File& file)
        {if(file!=juce::File{}&&seen.insert(file.getFullPathName()).second)files.push_back(file.getFullPathName());};
        for(const auto& b:bridges)collect(b.audio);
        for(const auto& c:sourceChoices)collect(c.audio);
        std::vector<juce::String> hashes(files.size());
        const auto hashOne=[&](std::size_t i){hashes[i]=juce::SHA256(juce::File(files[i])).toHexString();};
        if(!material_preparation::run(files.size(),std::clamp(juce::SystemStats::getNumCpus()-1,1,32),hashOne,error))
            return reject(error.isEmpty()?juce::String("Bridge recording identity could not be read"):error);
        for(std::size_t i=0;i<files.size();++i)
        {
            if(hashes[i].isEmpty())return reject("Bridge recording is missing or unreadable: "+files[i]);
            bridgeAudioSHA.emplace(files[i],hashes[i]);
        }
    }
    std::map<juce::String,std::unique_ptr<NativeContextMaterialViews::ValidationSession>> bridgeProofs;
    const auto proofFor=[&](const juce::String& key)->NativeContextMaterialViews::ValidationSession&
    {auto& proof=bridgeProofs[key];if(!proof)proof=std::make_unique<NativeContextMaterialViews::ValidationSession>(bridgeDocuments.at(key));return *proof;};
    std::map<juce::String,juce::String> bridgeManifestHashes;
    std::set<juce::String> witnessedVariantRows;
    std::map<const void*,std::map<juce::String,juce::var>> descriptionsByVariant;
    std::map<const void*,std::map<juce::String,const SampleRegionSetting*>> completeRowIndex;
    // Inventory parsing and dictionary lookup are pure functions of one captured
    // document plus one label. Re-parsing them per bridge dominated the commit.
    std::map<std::pair<juce::String,juce::String>,std::pair<juce::String,juce::String>> scorePhoneCache;
    const auto scorePhonesFor=[&](const juce::String& manifestKey,const juce::String& label,
                                   const juce::var& provenance,juce::String& consonant,juce::String& vowel)->bool
    {
        const auto [at,fresh]=scorePhoneCache.try_emplace(std::make_pair(manifestKey,label));
        if(fresh){juce::String why;at->second.first.clear();at->second.second.clear();
            NativeContextMaterialViews::declaredScorePhones(provenance,label,at->second.first,at->second.second,why);}
        consonant=at->second.first;vowel=at->second.second;return consonant.isNotEmpty()||vowel.isNotEmpty();
    };
    // Raw consonant correspondence is a property of the two exact ROWS; parsing
    // both annotation ledgers for every bridge re-did identical work.
    std::map<std::tuple<juce::String,juce::String,juce::String,juce::String>,
             std::pair<bool,NativeCvvcConsonantMap>> consonantMaps;
    const auto consonantMapFor=[&](const OttoMaterialIO::Audio& donor,const juce::String& donorRow,
                                    const OttoMaterialIO::Audio& receiver,const juce::String& receiverRow,
                                    NativeCvvcConsonantMap& output)->bool
    {
        const auto key=std::make_tuple(donor.id,donorRow,receiver.id,receiverRow);
        const auto [at,fresh]=consonantMaps.try_emplace(key);
        if(fresh)
        {
            juce::String why;
            at->second.first=nativeCvvcConsonantMap(donor,donorRow,receiver,receiverRow,at->second.second,why);
            if(!at->second.first)error=why;
        }
        if(!at->second.first){if(error.isEmpty())error="Full-syllable CVVC consonant correspondence failed";return false;}
        output=at->second.second;return true;
    };
    std::map<juce::String,std::pair<juce::String,juce::String>> endpointPhones,bridgeTargetPhones;
    std::map<juce::String,juce::String> bridgeBodyOrigins;
    std::set<juce::String> conventionalOnlyPhones;
    std::set<juce::String> witnessedEndpointRows;
    const auto endpointPhoneFacts=[&](const MaterialSourceChoice& c,bool allowConventional=false)->bool
    {
        if(endpointPhones.count(c.noteId))
        {if(allowConventional||!conventionalOnlyPhones.count(c.noteId))return true;error="Bridge context needs exact source phones, not a conventional alias";return false;}
        const auto conventional=[&]()
        {
            const auto alias=c.alias.isEmpty()?endpoints.at(c.noteId).source.row.name:c.alias;
            const OttoMaterialIO::Audio legacy{c.audioId,c.audio.getFileName(),*c.completeRows};juce::String vowel;
            if(!allowConventional||!NativeContextMaterialViews::validatePureVowelSource(legacy,c.regionId,alias,{},vowel,error))return false;
            conventionalOnlyPhones.insert(c.noteId);endpointPhones.emplace(c.noteId,std::make_pair(juce::String{},vowel));return true;
        };
        if(c.manifest==juce::File{}||c.observedManifestSHA256.length()!=64)
        {if(allowConventional)return conventional();error="Automatic cross-source endpoints require exact Catalog phone witnesses: "+c.noteId;return false;}
        const auto key=c.manifest.getFullPathName();auto document=bridgeDocuments.find(key);
        if(document==bridgeDocuments.end())
        {
            const auto shared=OttoMaterialIO::sharedDocument(c.manifest,error);if(!shared)return false;
            const auto hash=juce::SHA256(shared->fingerprint).toHexString();
            if(hash!=c.observedManifestSHA256){error="Automatic endpoint manifest changed";return false;}
            if(!bridgeSources.expectManifest(c.manifest,shared->fingerprint,error))return false;
            bridgeManifestHashes.emplace(key,hash);document=bridgeDocuments.emplace(key,shared).first;
        }
        if(bridgeManifestHashes.at(key)!=c.observedManifestSHA256){error="Automatic endpoint witnesses disagree";return false;}
        const auto source=std::find_if(document->second->audio.begin(),document->second->audio.end(),[&](const auto& a){return a.id==c.audioId;});
        if(source==document->second->audio.end()||c.manifest.getParentDirectory().getChildFile(source->relativePath)!=c.audio)
        {error="Automatic endpoint has no exact physical source variant";return false;}
        MaterialPronunciationCatalog::Entry requested,current;MaterialPronunciationCatalog::SharedRows rows;
        requested.audio=c.audio;requested.root=c.manifest.getParentDirectory();requested.manifest=c.manifest;
        requested.audioId=c.audioId;requested.regionId=c.regionId;requested.alias=c.alias.isEmpty()?endpoints.at(c.noteId).source.row.name:c.alias;
        if(!bridgeSources.resolve(requested,current,error,&rows))return false;
        // Row-set equality is a property of the annotation VARIANT, not of one
        // endpoint note. Encoding it per note cost ~17 s on a real lane.
        const auto endpointVariant=key+"\n"+c.audioId;
        if(witnessedEndpointRows.insert(endpointVariant).second)
        {
            OttoMaterialIO::Document supplied,actual;
            supplied.audio.push_back({c.audioId,c.audio.getFileName(),*c.completeRows});
            actual.audio.push_back({c.audioId,c.audio.getFileName(),*rows});
            juce::String a,b;
            if(!OttoMaterialIO::encode(supplied,a,error)||!OttoMaterialIO::encode(actual,b,error))return false;
            if(a!=b){error="Automatic endpoint rows differ from Catalog source facts";return false;}
        }
        const auto& truth=source->sourceAnnotation;
        if(truth.isVoid())return conventional();
        if(!bridgeSources.expectAudioSHA(c.audio,truth.getProperty("audioSHA",{}).toString(),error))return false;
        const bool derived=truth.getProperty("derivedFrom",{}).toString().isNotEmpty();
        if(derived?!proofFor(key).validateGeneratedView(source->id,error)
            :!NativeContextMaterialViews::validateBaseRowEvidence(current.row,truth,document->second->sourceProvenance,error))return false;
        juce::var description;const auto descriptions=truth.getProperty(derived?"viewRows":"syllables",{});
        if(const auto* values=descriptions.getArray())for(const auto& d:*values)if(d.getProperty("rowId",{}).toString()==c.regionId)description=d;
        const auto values=truth.getProperty("phones",{});const auto* phones=values.getArray();
        const int first=int(description.getProperty("firstPhone",-1)),count=int(description.getProperty("phoneCount",0)),nucleus=int(description.getProperty("nucleusOffset",-1));
        if(!phones||first<0||count<1||nucleus<0||nucleus!=count-1||first>=phones->size()||count>phones->size()-first)
        {error="Automatic endpoint lacks an exact supported C/V phone span";return false;}
        juce::String consonant;for(int i=0;i<nucleus;++i){if(i)consonant+=" ";consonant+=(*phones)[first+i].getProperty("symbol",{}).toString();}
        const auto vowel=(*phones)[first+nucleus].getProperty("symbol",{}).toString();
        if(vowel.isEmpty()){error="Automatic endpoint vowel identity is missing";return false;}
        if(consonant.isEmpty())
        {
            juce::String canonical;
            if(!NativeContextMaterialViews::validatePureVowelSource(*source,c.regionId,requested.alias,document->second->sourceProvenance,canonical,error))return false;
            if(canonical!=vowel){error="Pure-V source canonical phone disagrees with its exact raw span";return false;}
        }
        const auto bodySegments=SampleSettings::nativeSegmentsFor(current.row);
        const bool bodyGeometry=std::abs(current.row.regionStartSeconds-current.row.alignmentSeconds)<=1.e-8&&std::abs(current.row.fixedDurationSeconds)<=1.e-8
            &&!bodySegments.empty()&&std::all_of(bodySegments.begin(),bodySegments.end(),[](const auto& s){return s.role==NativeSegmentRole::vowel;});
        if(bodyGeometry)
        {
            juce::String targetC,targetV,bodyV,origin,why;
            if(NativeContextMaterialViews::declaredScorePhones(document->second->sourceProvenance,endpoints.at(c.noteId).label,targetC,targetV,why))
            {
                if(!proofFor(key).validateBridgeVowelBodySource(source->id,c.regionId,bodyV,origin,error))return false;
                if(bodyV!=targetV)return NativeDatasetAnnotation::fail(error,"Registered bridge-body raw vowel does not match target dictionary nucleus");
                bridgeTargetPhones.emplace(c.noteId,std::make_pair(targetC,targetV));bridgeBodyOrigins.emplace(c.noteId,origin);
            }
        }
        endpointPhones.emplace(c.noteId,std::make_pair(consonant,vowel));return true;
    };
    struct AutomaticEdge {juce::String left,right;bool continuous=false,pureVowel=false;};
    std::vector<AutomaticEdge> automaticEdges;
    std::vector<juce::String> ordered;for(const auto& [id,e]:endpoints){juce::ignoreUnused(e);ordered.push_back(id);}
    std::stable_sort(ordered.begin(),ordered.end(),[&](const auto& a,const auto& b)
    {const auto& x=endpoints.at(a);const auto& y=endpoints.at(b);return std::tie(x.trackId,x.start,a)<std::tie(y.trackId,y.start,b);});
    const auto barrier=[](const juce::String& label)
    {for(const auto* word:{"rest","SP","AP","EP","GS","cl","sil","br"})if(label.equalsIgnoreCase(word))return true;return false;};
    for(std::size_t i=1;i<ordered.size();++i)
    {
        const auto& left=endpoints.at(ordered[i-1]);const auto& right=endpoints.at(ordered[i]);
        if(left.trackId!=right.trackId||std::abs(left.start+left.duration-right.start)>1.e-8
            ||barrier(left.label)||barrier(right.label)||left.label.endsWith(" R"))continue;
        if(preserveExistingSources&&std::none_of(bridges.begin(),bridges.end(),[&](const auto& b)
            {return b.leftNoteId==ordered[i-1]&&b.rightNoteId==ordered[i];}))continue;
        bool continuous=!preserveExistingSources&&left.parentId==right.parentId&&nativeScoreMaterialContinuous(left.source,right.source);
        const auto segments=SampleSettings::nativeSegmentsFor(right.source.row);
        const bool vowelGeometry=!right.source.row.nativeUnpitched&&!segments.empty()
            &&std::all_of(segments.begin(),segments.end(),[](const auto& s){return s.role==NativeSegmentRole::vowel;})
            &&std::abs(right.source.row.regionStartSeconds-right.source.row.alignmentSeconds)<=1.e-8&&std::abs(right.source.row.fixedDurationSeconds)<=1.e-8;
        bool pureVowel=false;
        if(vowelGeometry)
        {
            // Score spelling is not a phone declaration: real n=[N], wo=[o],
            // custom vowels and their kana aliases must use the exact same raw
            // source/inventory facts as Index, never a larger literal whitelist.
            if(!endpointPhoneFacts(*selected.at(ordered[i]),true))return reject(error);
            const auto& phones=endpointPhones.at(ordered[i]);
            const bool explicitVIntent=isNativeVowelExtension(right.label)||right.label.endsWith(" R");
            const auto target=bridgeTargetPhones.find(ordered[i]);const bool targetNeedsC=target!=bridgeTargetPhones.end()&&target->second.first.isNotEmpty();
            if(targetNeedsC&&target->second.first!=phones.first)continuous=false; // source-origin C is absent from this V-only playback
            pureVowel=!targetNeedsC&&phones.second.isNotEmpty()&&(explicitVIntent||phones.first.isEmpty());
        }
        const auto bridge=std::find_if(bridges.begin(),bridges.end(),[&](const auto& b){return b.leftNoteId==ordered[i-1]&&b.rightNoteId==ordered[i];});
        if(continuous&&bridge!=bridges.end())return reject("A proved continuous source edge must retain partial-cut ownership, not a virtual bridge");
        if(!continuous&&!pureVowel&&bridge==bridges.end())
        {
            // Coverage policy: the complete right CV already carries this
            // consonant, so sing it instead of going silent. Scoped to the
            // missing-bridge case ONLY: phoneme, row, manifest and WAV-SHA
            // proofs below stay hard, they are not coverage taste.
            // Coverage policy must be explicit here: without it a wrong-phoneme or
            // wrong-SHA route could commit silently. Phoneme/row/manifest/WAV-SHA
            // proofs below are source authenticity, never coverage taste.
            if(!coverEveryScoredNote)
                return reject("Missing/unreachable real VC bridge for non-continuous automatic score boundary: "+ordered[i-1]+" -> "+ordered[i]);
            connectionDiagnostics.add("Covered without real VC bridge (complete right CV carries the consonant): "+ordered[i-1]+" -> "+ordered[i]);
        }
        if(pureVowel&&!continuous&&bridge==bridges.end())connectionDiagnostics.add("Explicit pure-V/extension/release exception (no new C, no guessed VC): "+ordered[i-1]+" -> "+ordered[i]);
        automaticEdges.push_back({ordered[i-1],ordered[i],continuous,pureVowel});
    }
    applyTrace("endpoints-and-routing-preflight");
    // The existing batch authority validates all complete source rows, aliases,
    // physical audio bounds and hashes, and builds the da_re shared source clock.
    if(!sourceChoices.empty()&&!preserveExistingSources)
    {
        auto reassign=sourceChoices;
        std::erase_if(reassign,[](const auto& c){return c.retainExactAutomaticEndpoint;});
        if(!reassign.empty())report = staged.replaceNotesMaterialSources(reassign, staged.revision, error, true);
        if (!reassign.empty() && (report.rejected || !report.changed))
        {
            const auto details=report.diagnostics;
            auto failed=reject(error.isEmpty() ? juce::String("Automatic source replacement made no valid assignment") : error);
            for(const auto& detail:details)failed.diagnostics.addIfNotAlreadyThere(detail);
            return failed;
        }
    }
    applyTrace("complete-syllable-placement");
    report.changed=report.changed||cleared||projectedTargets;
    report.diagnostics.addArray(connectionDiagnostics);
    std::map<juce::String, juce::String> mediaFingerprints;
    for (const auto& c : sourceChoices)
    {
        const ClipData* owner = nullptr;double ownerStart=0;
        for (const auto& t : staged.project.tracks) for (const auto& p : t.clips) for (const auto& n : p.notes) if (n.id == c.noteId)
        {
            if (p.parts.empty()){owner=&p;ownerStart=p.startSeconds;}
            else for (const auto& part : p.parts) if (part.id == n.clipPartId){owner=&part;ownerStart=p.startSeconds+part.startSeconds;}
        }
        if (!owner || owner->materialSourceFingerprint.isEmpty()) return reject("Automatic source validation lost its physical fingerprint");
        if(nativeAutomaticQualityActive(operationQuality))
        {
            NativeScoreMaterialGroup actual;actual.clock=nativeClipClock(*owner);
            for(auto& point:actual.clock){point.targetSeconds+=ownerStart;point.sourceSeconds+=owner->sourceOffsetSeconds;}
            const auto budget=nativeScoreElasticBudget(endpoints.at(c.noteId).source,actual);
            if(!validateNativeElasticBudget(budget,operationQuality,error))return reject(error+": "+c.noteId);
            actualQualityBudgets[c.noteId]=budget; // actual staged clock also owns prefix-tail admission
        }
        const auto key = c.audio.getFullPathName();
        const auto old = mediaFingerprints.find(key);
        if (old != mediaFingerprints.end() && old->second != owner->materialSourceFingerprint)
            return reject("A recording changed between automatic source validations");
        mediaFingerprints[key] = owner->materialSourceFingerprint;
    }
    std::map<std::pair<juce::String,juce::String>,juce::String> routedBridges;
    double bridgeProofMs=0,bridgeGroupMs=0,bridgeFullCMs=0,bridgeResolveMs=0,bridgeConsonantMs=0,bridgeClockMs=0,bridgeEncodeMs=0,bridgePhoneMs=0;
    double bridgeMarkMs=0;
    for (const auto& b : bridges)
    {
        if (!b.completeRows || b.completeRows->empty() || b.completeRows->size() > 65536 || b.audioId.isEmpty() || b.regionId.isEmpty())
            return reject("A bridge requires complete immutable source rows and exact annotation identities");
        const auto bridgeWorkStart=juce::Time::getMillisecondCounterHiRes();
        const SampleRegionSetting* row = nullptr;
        for (const auto& r : *b.completeRows)
        {
            if (r.materialAudioId != b.audioId) return reject("Bridge rows mix annotation variants");
            if (r.materialRegionId == b.regionId) { if (row) return reject("Duplicate bridge source identity"); row = &r; }
        }
        if (!row || row->pronunciationKind != PronunciationKind::transition || row->nativeUnpitched || !row->nativeTransition
            || !validateNativeTransitionShape(*row->nativeTransition, row->regionStartSeconds, row->regionEndSeconds, error))
            return reject(error.isEmpty() ? juce::String("Bridge source needs an explicit typed transition and interior source boundary") : error);
        const auto alias = b.alias.isEmpty() ? row->name : b.alias;
        if (alias.isEmpty() || (alias != row->name && !row->additionalAliases.contains(alias)))
            return reject("Bridge alias is not part of the exact typed source row");
        if (row->connectedNextRegionId.isNotEmpty()) return reject("A bridge transition must be an independent fully cut source row");
        if(b.manifest==juce::File{}||b.observedManifestSHA256.length()!=64||!b.observedManifestSHA256.containsOnly("0123456789abcdef"))
            return reject("A real automatic bridge requires its exact signed Catalog manifest witness");
        const auto manifestKey=b.manifest.getFullPathName();auto document=bridgeDocuments.find(manifestKey);
        if(document==bridgeDocuments.end())
        {
            const auto shared=OttoMaterialIO::sharedDocument(b.manifest,error);if(!shared)return reject(error);
            const auto hash=juce::SHA256(shared->fingerprint).toHexString();
            if(hash!=b.observedManifestSHA256)return reject("Bridge manifest changed after automatic preparation");
            if(!bridgeSources.expectManifest(b.manifest,shared->fingerprint,error))return reject(error);
            bridgeManifestHashes.emplace(manifestKey,hash);document=bridgeDocuments.emplace(manifestKey,shared).first;
            // Prove this manifest's bridge variants once, on the bounded worker
            // pool, instead of parsing each row on the caller thread per bridge.
            if(!proofFor(manifestKey).prime(bridgeIdsByManifest[manifestKey],error,
                std::clamp(juce::SystemStats::getNumCpus()-1,1,32)))return reject(error);
        }
        if(bridgeManifestHashes.at(manifestKey)!=b.observedManifestSHA256)return reject("Bridge witnesses disagree on exact manifest bytes");
        const auto source=std::find_if(document->second->audio.begin(),document->second->audio.end(),[&](const auto& a){return a.id==b.audioId;});
        if(source==document->second->audio.end()||b.manifest.getParentDirectory().getChildFile(source->relativePath)!=b.audio
            ||!proofFor(manifestKey).validateFullConsonantBridge(source->id,b.regionId,error))
            return reject(error.isEmpty()?juce::String("Automatic bridge lost its exact complete-C signed source evidence"):error);
        {const auto mark=juce::Time::getMillisecondCounterHiRes();bridgeFullCMs+=mark-bridgeWorkStart;bridgeMarkMs=mark;}
        MaterialPronunciationCatalog::Entry requested,current;MaterialPronunciationCatalog::SharedRows authoritative;
        requested.audio=b.audio;requested.root=b.manifest.getParentDirectory();requested.manifest=b.manifest;
        requested.audioId=b.audioId;requested.regionId=b.regionId;requested.alias=alias;requested.row=*row;
        const auto signedSHA=source->sourceAnnotation.getProperty("audioSHA",{}).toString();
        const auto precomputed=bridgeAudioSHA.find(b.audio.getFullPathName());
        if(!bridgeSources.resolve(requested,current,error,&authoritative)
            ||precomputed==bridgeAudioSHA.end()||signedSHA.isEmpty()||precomputed->second!=signedSHA)
            return reject(error.isEmpty()?juce::String("Recorded bridge audio no longer matches its imported phoneme evidence"):error);
        {const auto mark=juce::Time::getMillisecondCounterHiRes();bridgeResolveMs+=mark-bridgeMarkMs;bridgeMarkMs=mark;}
        // The supplied/authoritative row-set equality is a property of the whole
        // annotation VARIANT, not of one bridge row. Encoding it per bridge cost
        // seconds on a real lane; prove each variant once, exactly.
        const auto variantKey=manifestKey+"\n"+b.audioId;
        if(witnessedVariantRows.insert(variantKey).second)
        {
            OttoMaterialIO::Document suppliedRows,resolvedRows;
            suppliedRows.audio.push_back({b.audioId,b.audio.getFileName(),*b.completeRows});resolvedRows.audio.push_back({b.audioId,b.audio.getFileName(),*authoritative});
            juce::String suppliedText,resolvedText;
            if(!OttoMaterialIO::encode(suppliedRows,suppliedText,error)||!OttoMaterialIO::encode(resolvedRows,resolvedText,error))return reject(error);
            if(suppliedText!=resolvedText)return reject("Automatic bridge rows differ from the freshly resolved Catalog witness");
        }
        {const auto mark=juce::Time::getMillisecondCounterHiRes();bridgeEncodeMs+=mark-bridgeMarkMs;bridgeMarkMs=mark;}
        if(!endpointPhoneFacts(*selected.at(b.leftNoteId))||!endpointPhoneFacts(*selected.at(b.rightNoteId)))return reject(error);
        juce::var bridgeDescription;
        // Scanned once per annotation variant, never once per bridge: these
        // arrays hold every row of the recording, so a per-bridge linear scan
        // was the single largest remaining commit cost (measured 18 s/lane).
        {
            const auto* variantRows=&source->sourceAnnotation;
            auto& index=descriptionsByVariant[static_cast<const void*>(variantRows)];
            if(index.empty())
            {
                const auto values=variantRows->getProperty("viewRows",{});
                if(const auto* list=values.getArray())for(const auto& d:*list)
                    index.emplace(d.getProperty("rowId",{}).toString(),d);
            }
            if(const auto found=index.find(b.regionId);found!=index.end())bridgeDescription=found->second;
        }
        const auto target=bridgeTargetPhones.find(b.rightNoteId);const auto& targetC=target==bridgeTargetPhones.end()?endpointPhones.at(b.rightNoteId).first:target->second.first;
        if(bridgeDescription.getProperty("previousVowel",{}).toString()!=endpointPhones.at(b.leftNoteId).second
            ||bridgeDescription.getProperty("consonant",{}).toString()!=targetC)
            return reject("The real VC phones do not match this exact left-vowel/right-consonant boundary");
        const auto& rightChoice = *selected.at(b.rightNoteId);
        const SampleRegionSetting* rightRow = nullptr;
        if (rightChoice.completeRows)
        {
            // Same per-variant index: the row set is the whole recording, so a
            // per-bridge scan repeated thousands of comparisons per bridge.
            auto& rows=completeRowIndex[static_cast<const void*>(rightChoice.completeRows.get())];
            if(rows.empty())for(const auto& r:*rightChoice.completeRows)
                rows.emplace(r.materialAudioId+"\n"+r.materialRegionId,&r);
            if(const auto found=rows.find(rightChoice.audioId+"\n"+rightChoice.regionId);found!=rows.end())
                rightRow=found->second;
        }
        if (!rightRow || rightRow->pronunciationKind != PronunciationKind::normal || rightRow->nativeUnpitched || rightRow->nativeTransition)
            return reject("The bridge right source must be an exact normal pronunciation");
        NativeCvvcConsonantMap cvvcConsonants;
        {const auto mark=juce::Time::getMillisecondCounterHiRes();bridgePhoneMs+=mark-bridgeMarkMs;bridgeMarkMs=mark;}
        if(b.completeSyllableCvvc)
        {
            const auto rightDoc=bridgeDocuments.find(rightChoice.manifest.getFullPathName());
            if(rightDoc==bridgeDocuments.end())return reject("Complete CVVC lost the exact right-CV document");
            const auto rightAudio=std::find_if(rightDoc->second->audio.begin(),rightDoc->second->audio.end(),[&](const auto& a){return a.id==rightChoice.audioId;});
            juce::String requestedC,requestedV,why;
            if(scorePhonesFor(rightDoc->first,endpoints.at(b.rightNoteId).label,rightDoc->second->sourceProvenance,requestedC,requestedV)
                &&endpointPhones.at(b.rightNoteId)!=std::make_pair(requestedC,requestedV))
                return reject("Complete CVVC receiver phones do not match the captured score pronunciation");
            if(rightAudio==rightDoc->second->audio.end()
                // Full VC signature/raw-C proof and endpoint base-CV evidence
                // have both been checked above in this exact captured document.
                ||!consonantMapFor(*source,b.regionId,*rightAudio,rightChoice.regionId,cvvcConsonants))return reject(error);
        }
        else
        {
            if(std::abs(rightRow->alignmentSeconds-rightRow->regionStartSeconds)>1.e-8||std::abs(rightRow->fixedDurationSeconds)>1.e-8)
                return reject("The legacy bridge right source must be a registered vowel-only body");
            const auto rightSegments=SampleSettings::nativeSegmentsFor(*rightRow);
            if(rightSegments.empty()||std::any_of(rightSegments.begin(),rightSegments.end(),[](const auto& s){return s.role!=NativeSegmentRole::vowel;}))
                return reject("Bridge right-body source has non-vowel or unknown pronunciation support");
        }
        const auto& left = endpoints.at(b.leftNoteId); const auto& right = endpoints.at(b.rightNoteId);
        {const auto mark=juce::Time::getMillisecondCounterHiRes();bridgeConsonantMs+=mark-bridgeMarkMs;bridgeMarkMs=mark;}
        if(target!=bridgeTargetPhones.end())report.diagnostics.add("Typed-C/same-V body route: targetC="+targetC+" targetV="+target->second.second
            +" sourceOriginC="+bridgeBodyOrigins.at(b.rightNoteId)+" sourceAlias="+rightChoice.alias+" actualSourceV=["+juce::String(rightRow->regionStartSeconds,9)+","+juce::String(rightRow->regionEndSeconds,9)+"]; full C supplied only by the independent signed bridge");
        NativeScoreMaterialGroup bridgeClock;std::optional<double> leftElasticTail;bool tailEstimated=false;
        if(nativeAutomaticQualityActive(operationQuality))
        {
            const auto actual=actualQualityBudgets.find(b.leftNoteId);
            if(actual==actualQualityBudgets.end())return reject("prefixBudget: missing actual left elastic-tail clock");
            leftElasticTail=actual->second.targetTailSeconds;tailEstimated=actual->second.tailEstimated;
        }
        NativeScoreMaterialGroup actualRightClock;
        if(b.completeSyllableCvvc)
        {
            const ClipData* owner=nullptr;double origin=0;
            for(const auto& t:staged.project.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==b.rightNoteId)
            {
                if(p.parts.empty()){owner=&p;origin=p.startSeconds;}
                else for(const auto& part:p.parts)if(part.id==n.clipPartId){owner=&part;origin=p.startSeconds+part.startSeconds;}
            }
            if(!owner)return reject("Full-CV source owner disappeared before overlap planning");
            actualRightClock.clock=nativeClipClock(*owner);
            for(auto& point:actualRightClock.clock){point.targetSeconds+=origin;point.sourceSeconds+=owner->sourceOffsetSeconds;}
            if(!planNativeIndependentCvvcOverlap(*row,right.source,actualRightClock,cvvcConsonants,left.duration,bridgeClock,error,
                leftElasticTail.value_or(left.duration*.5),operationQuality,tailEstimated))return reject(error);
            report.diagnostics.add("Complete-CV/VC overlap: CV kept intact, ordered raw C phones share the actual CV progression; alias="+rightChoice.alias);
        }
        else if(!planNativeAutomaticBridgeClock(*row,right.start,right.duration,left.duration,right.source.consonantVelocity,
            right.source.consonantVelocityKnown,bridgeClock,error,leftElasticTail,operationQuality,tailEstimated))return reject(error);
        const auto targetBegin=bridgeClock.targetBegin;
        {const auto mark=juce::Time::getMillisecondCounterHiRes();bridgeClockMs+=mark-bridgeMarkMs;bridgeMarkMs=mark;}
        ClipData bridge; std::vector<NativeConnection> connections;
        if (!buildMaterialPronunciationsClip(b.audio, *b.completeRows, {b.regionId}, targetBegin, bridge, connections, error, alias)) return reject(error);
        if (bridge.notes.size() != 1 || !bridge.parts.empty() || !connections.empty()
            || bridge.notes.front().pronunciationKind != PronunciationKind::transition)
            return reject("A bridge must construct exactly one independent real transition source");
        const auto size = b.audio.getSize(); const auto modified = b.audio.getLastModificationTime();
        // Already read and compared to the signed audioSHA earlier in this same
        // transaction; only the cheap physical stability is re-checked here.
        const auto hash = precomputed->second;
        if (!b.audio.existsAsFile() || b.audio.getSize() != size || b.audio.getLastModificationTime() != modified || hash.isEmpty())
            return reject("Bridge recording changed while its source was being validated");
        const auto key = b.audio.getFullPathName(); const auto old = mediaFingerprints.find(key);
        if (old != mediaFingerprints.end() && old->second != hash) return reject("Bridge and main source validations disagree on physical recording bytes");
        mediaFingerprints[key] = hash;
        // Retain the exact typed source/shape; only the approved native clock
        // projects its V-prefix and right-note C velocity to the score axis.
        bridge.startSeconds=bridgeClock.targetBegin;bridge.durationSeconds=bridgeClock.targetEnd-bridgeClock.targetBegin;
        bridge.sourceOffsetSeconds=bridgeClock.sourceBegin;bridge.sourceDurationSeconds=bridgeClock.sourceEnd-bridgeClock.sourceBegin;
        bridge.sourceTimeMap.clear();
        for(const auto& p:bridgeClock.clock)bridge.sourceTimeMap.push_back({p.targetSeconds-bridgeClock.targetBegin,p.sourceSeconds-bridgeClock.sourceBegin});
        auto& projectedNote=bridge.notes.front();
        for(auto& p:projectedNote.amplitudeEnvelope)p.timeSeconds=nativeTargetTimeAt(bridgeClock.clock,row->regionStartSeconds+p.timeSeconds)-bridgeClock.targetBegin;
        for(auto& p:projectedNote.contour)p.timeSeconds=nativeTargetTimeAt(bridgeClock.clock,row->regionStartSeconds+p.timeSeconds)-bridgeClock.targetBegin;
        if(bridgeClock.zeroPrefix)
        {
            const auto shift=bridgeClock.sourceBegin-row->regionStartSeconds;std::vector<NativeSegment> cropped;
            for(auto segment:projectedNote.nativeSegments)
            {
                segment.sourceStartSeconds=std::max(0.,segment.sourceStartSeconds-shift);segment.sourceEndSeconds=std::min(bridge.sourceDurationSeconds,segment.sourceEndSeconds-shift);
                segment.alignmentSeconds=juce::jlimit(0.,bridge.sourceDurationSeconds,segment.alignmentSeconds-shift);
                if(segment.sourceEndSeconds>segment.sourceStartSeconds+1.e-9)cropped.push_back(std::move(segment));
            }
            projectedNote.nativeSegments=std::move(cropped);projectedNote.nativeSourceStartSeconds=bridgeClock.sourceBegin;projectedNote.nativeSourceEndSeconds=bridgeClock.sourceEnd;
            projectedNote.nativeProvenance=nativeAutomaticCOnlyProvenance;
            projectedNote.materialSourceStartSeconds=row->regionStartSeconds;projectedNote.materialSourceEndSeconds=row->regionEndSeconds;
            if(projectedNote.nativePronunciationEdges)
            {
                std::optional<NativePronunciationEdges> clipped;
                if(!clipNativePronunciationEdges(projectedNote.nativePronunciationEdges,row->regionStartSeconds,row->regionEndSeconds,
                    bridgeClock.sourceBegin,bridgeClock.sourceEnd,clipped,error))return reject(error);
                projectedNote.nativePronunciationEdges=std::move(clipped);
            }
        }
        if(b.completeSyllableCvvc)projectedNote.nativeProvenance="native-auto-cvvc-full-syllable-v2";
        projectedNote.startSeconds=0;projectedNote.durationSeconds=bridge.durationSeconds;
        if(nativeAutomaticQualityActive(operationQuality))report.diagnostics.add("Automatic prefix budget: estimated="+juce::String(bridgeClock.prefixBudgetEstimated?1:0)+" zeroPrefix="+juce::String(bridgeClock.zeroPrefix?1:0)
            +" compressedC="+juce::String(bridgeClock.compressedC?1:0)+" targetC="+juce::String(bridgeClock.targetConsonantSeconds,6)+" naturalC="+juce::String(bridgeClock.naturalConsonantTargetSeconds,6)
            +" cap="+juce::String(bridgeClock.prefixMaximumLead,6)+" prefixBudgetOverrunSeconds="+juce::String(bridgeClock.prefixBudgetOverrunSeconds,9));
        bridge.materialSourceFingerprint = hash;
        bridge.materialSourceAnalysisPending = bridge.nativeSourcePitchPending = true;
        bridge.materialSourceResumeMuted = bridge.muted; bridge.muted = true;
        auto& bridgeNote = bridge.notes.front();
        bridgeNote.materialTargetPitchLocked = true;
        bridgeNote.midiNote = left.pitch; // display stub only; typed bridges are not a third musical target
        const auto bridgeId = bridgeNote.id;
        report.tickets.push_back({bridgeId, bridge.id, bridge.id, bridge.sourceFile, hash});
        auto track = std::find_if(staged.project.tracks.begin(), staged.project.tracks.end(), [&](const auto& t) { return t.id == left.trackId; });
        if (track == staged.project.tracks.end()) return reject("Automatic bridge track disappeared");
        track->clips.push_back(std::move(bridge)); // exact authorized placement, NOT generic paste avoidance
        report.changed=true;
        if (!staged.setNativeVirtualConnectionForNotes({b.leftNoteId, bridgeId, b.rightNoteId}, true, preserveExistingSources, error, .1, true, nullptr, true))
            return reject(error.isEmpty() ? juce::String("Bridge route could not be committed by the native graph authority") : error);
        const auto afterGroupCommit=juce::Time::getMillisecondCounterHiRes();
        bridgeProofMs+=afterGroupCommit-bridgeWorkStart;
        // Reuse the same group resolver and per-owner support guard as playback.
        bool routed = false;
        const auto groupVerifyStart=juce::Time::getMillisecondCounterHiRes();
        for (const auto& group : staged.project.nativeVirtualGroups)
            if (std::find(group.orderedNoteIds.begin(), group.orderedNoteIds.end(), bridgeId) != group.orderedNoteIds.end())
            {
                NativeVirtualConnectionPlan geometry;
                if (!resolveNativeVirtualGroup(*track, group, geometry, error)
                    || !nativeVirtualOwnersIndependentlyRenderable(*track, geometry, error)) return reject(error);
                // These controls are explicitly unsupported by the current
                // assembly renderer. Refuse; never erase authored expression.
                for (const auto& member : geometry.members) for (const auto& p : track->clips) if (p.id == member.parentId)
                    for (const auto& n : p.notes)
                    {
                        const bool ownerNote = p.parts.empty() || n.clipPartId == member.ownerId;
                        if ((ownerNote && n.robustPitchCurve) || (n.id == member.noteId
                            && (!std::isfinite(n.tension) || !std::isfinite(n.breath) || (!isWcsPitch(track->pitchAlgorithm)
                                && (std::abs(n.tension) > 1.e-6f || std::abs(n.breath) > 1.e-6f)))))
                            return reject("Automatic virtual assembly does not support these robust pitch/tension/breath controls; author controls were not changed");
                    }
                const auto middle = std::find_if(geometry.members.begin(), geometry.members.end(), [&](const auto& m) { return m.noteId == bridgeId; });
                const auto expectedMiddle = nativeTargetTimeAt(bridgeClock.clock,row->nativeTransition->boundarySourceSeconds);
                if (middle == geometry.members.end() || !middle->transition || std::abs(middle->to - right.start) > 1.e-7
                    || std::abs(middle->from - targetBegin) > 1.e-7 || std::abs(middle->middle - expectedMiddle) > 1.e-7)
                    return reject("Native bridge source clock does not preserve the approved full consonant geometry");
                if(b.completeSyllableCvvc)
                {
                    const auto handover=std::find_if(geometry.handovers.begin(),geometry.handovers.end(),[&](const auto& h)
                        {return h.leftNoteId==bridgeId&&h.rightNoteId==b.rightNoteId;});
                    const auto prefix=std::find_if(geometry.handovers.begin(),geometry.handovers.end(),[&](const auto& h)
                        {return h.leftNoteId==b.leftNoteId&&h.rightNoteId==bridgeId;});
                    if(handover==geometry.handovers.end()||handover->to-handover->from<.001
                        ||prefix==geometry.handovers.end()||prefix->to-prefix->from<.004-1.e-8
                        ||handover->from<expectedMiddle-1.e-7||handover->to>right.start+1.e-7
                        ||!nativeCvvcClockCorresponds(bridgeClock,actualRightClock,cvvcConsonants,error))
                        return reject(error.isEmpty()?juce::String("Complete-CV/VC needs positive real, source-aligned consonant overlap"):error);
                }
                routed = true;
            }
        if (!routed) return reject("Native graph authority did not retain the real bridge source");
        bridgeGroupMs+=juce::Time::getMillisecondCounterHiRes()-groupVerifyStart;
        routedBridges.emplace(std::make_pair(b.leftNoteId,b.rightNoteId),bridgeId);
    }
    if(applyTracePath.isNotEmpty())juce::File(applyTracePath).appendText("apply bridge-ms proof="+juce::String(bridgeProofMs,1)
        +" group="+juce::String(bridgeGroupMs,1)+" fullC="+juce::String(bridgeFullCMs,1)+" resolve="+juce::String(bridgeResolveMs,1)
        +" consonant="+juce::String(bridgeConsonantMs,1)+" encode="+juce::String(bridgeEncodeMs,1)
        +" phones="+juce::String(bridgePhoneMs,1)+" clock="+juce::String(bridgeClockMs,1)+"\n");
    // Audit EVERY selected adjacent edge after all group extensions, not merely
    // whether some bridge/group exists somewhere in the transaction.
    for(const auto& edge:automaticEdges)
    {
        const NoteData* left=nullptr;const NoteData* right=nullptr;const ClipData* lp=nullptr;const ClipData* rp=nullptr;
        for(const auto& t:staged.project.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)
        {if(n.id==edge.left){left=&n;lp=&p;}if(n.id==edge.right){right=&n;rp=&p;}}
        if(!left||!right||!lp||!rp)return reject("Automatic edge lost an exact committed endpoint");
        if(edge.continuous)
        {
            if(lp!=rp||left->clipPartId.isEmpty()||left->clipPartId!=right->clipPartId
                ||left->materialAudioId!=right->materialAudioId||left->materialConnectedNextRegionId!=right->materialRegionId)
                return reject("A continuous automatic source edge lost its shared-clock partial-cut identity: "+edge.left+" -> "+edge.right);
            continue;
        }
        const auto bridge=routedBridges.find({edge.left,edge.right});
        if(bridge==routedBridges.end())
        {
            if(edge.pureVowel)continue;
            if(!coverEveryScoredNote)return reject("A non-continuous automatic edge has no real committed bridge");
            report.diagnostics.add("Covered without a committed VC bridge (complete right CV carries the consonant): "+edge.left+" -> "+edge.right);
            continue;
        }
        bool exact=false;
        for(const auto& group:staged.project.nativeVirtualGroups)if(group.enabled&&group.automaticallyCreated)
            for(std::size_t i=0;i+2<group.orderedNoteIds.size();++i)
                exact|=group.orderedNoteIds[i]==edge.left&&group.orderedNoteIds[i+1]==bridge->second&&group.orderedNoteIds[i+2]==edge.right;
        if(!exact)return reject("A non-continuous automatic edge has no exact endpoint/VC/endpoint virtual group: "+edge.left+" -> "+edge.right);
    }
    // The new CV clock is already authoritative, including its complete C/P
    // preutterance. Never re-crop it against an empty predecessor's rectangle.
    // Only suppress the parent-wide shared grouping across the no-source owner;
    // each retained source run keeps its original clock and note controls.
    if(!missing.empty())for(auto& t:staged.project.tracks)for(auto& p:t.clips)if(affectedParents.count(p.id))
    {p.nativeAudioLinked=false;p.nativePitchGroupId.clear();}
    report.changed=report.changed||cleared||projectedTargets;
    if(!missing.empty())
    {
        // A cropped/replaced owner has a fresh identity. Publish only current
        // pending tickets, never the pre-cut owner that no longer exists.
        const auto priorTickets=report.tickets;
        report.tickets=staged.pendingMaterialSourceAnalyses();
        std::erase_if(report.tickets,[&](const auto& ticket)
        {return !affectedParents.count(ticket.parentClipId)
            &&std::none_of(priorTickets.begin(),priorTickets.end(),[&](const auto& t){return t.parentClipId==ticket.parentClipId;});});
    }
    applyTrace("bridge-proof-and-groups");
    if(!bridgeSources.finish(error))return reject(error);
    applyTrace("final-file-witness-checks");
    // Read-only last check is shared per chosen physical recording. No source or
    // manifest is written; a stale file can never be adopted as the checked one.
    for (const auto& [path, fingerprint] : mediaFingerprints)
    {
        const juce::File file(path); const auto size = file.getSize(); const auto modified = file.getLastModificationTime();
        if (!file.existsAsFile() || juce::SHA256(file).toHexString() != fingerprint
            || file.getSize() != size || file.getLastModificationTime() != modified)
            return reject("A selected recording changed before the automatic material transaction could commit");
    }
    for(const auto& [path,sha]:referenceManifests)if(juce::SHA256(juce::File(path)).toHexString()!=sha)
        return reject("Original UTAU OTO changed before automatic selection commit");
    report.pendingAnalysis = !report.tickets.empty();
    if (report.pendingAnalysis) { report.ticket = report.tickets.front(); report.sourcePartId = report.ticket.sourcePartId; }
    // Retire large discarded states after releasing the live lock.
    std::vector<HistoryState> retiredRedo; ProjectData retiredUndo;
    {
        const juce::ScopedLock guard(lock);
        if (revision != expectedRevision || documentSerial != originalDocument)
            return reject("The project changed during automatic material source validation");
        // Exact source-analysis completion intentionally has no musical undo or
        // revision bump. Do not overwrite a concurrent completion with our old
        // full snapshot; ask the caller to re-plan instead. Immutable pointers
        // make this guard linear and avoid serialising another whole project.
        std::size_t currentCount=0;bool same=true;
        for(const auto& t:project.tracks)for(const auto& p:t.clips)
        {
            const auto check=[&](const ClipData& owner)
            {
                ++currentCount;const auto found=originalDerived.find({t.id,p.id,owner.id});
                if(found==originalDerived.end()){same=false;return;}
                const auto& before=found->second;
                same&=owner.nativeSourcePitch==before.pitch&&owner.nativeSourcePitchComplete==before.complete
                    &&owner.nativeSourcePitchPending==before.pending&&owner.materialSourceAnalysisPending==before.materialPending;
            };
            if(p.parts.empty())check(p);else for(const auto& owner:p.parts)check(owner);
        }
        if(!same||currentCount!=originalDerived.size())
            return reject("Source analysis completed during automatic material validation; retry with the current project");
        if (apply && report.changed)
        {
            // The snapshot has already been staged. Transfer the old live state
            // into the SAME undo history instead of deep-copying it under lock.
            if(!suppressNestedUndo)
            {
                undoHistory.push_back({std::move(project),editIdentity,derivedIdentity});
                if(undoHistory.size()>maxHistory){retiredUndo=std::move(undoHistory.front().data);undoHistory.erase(undoHistory.begin());}
                retiredRedo.swap(redoHistory);editIdentity=++revision;
            }
            project = std::move(staged.project);
        }
    }
    if (apply && report.changed) sendChangeMessage();
    return report;
}
