#pragma once
#include "NativeAutoMaterialIndex.h"
#include "NativeVirtualGroupIO.h"
#include "backend/AnalysisService.h"
#include "tests/NativeAutomaticMaterialEdgeAudit.h"
#include <ostream>
#include <sstream>

namespace hachi
{
// Work on a caller-owned draft. The caller discards it if the proof fails.
inline bool repairNativeVcEdge(ProjectModel& model, const ProjectData& data, const juce::File& library,
    const juce::String& trackName, const juce::String& leftId, const juce::String& rightId,
    bool includeOutgoing, bool reselectLeft, bool writeRepair, std::ostream& log,
    bool listReceivers = false, const ProjectModel::MaterialSourceChoice* pinnedReceiver = nullptr,
    const ProjectModel::MaterialSourceChoice* pinnedLeft = nullptr, bool replaceExisting = false,
    bool keepExistingRoute = false, const ProjectModel::MaterialSourceChoice* trioTail = nullptr,
    const ClipData* incomingClock = nullptr)
{
    juce::String error;
    const auto track = std::find_if(data.tracks.begin(), data.tracks.end(), [&](const auto& lane)
        { return !lane.scoreReferenceOnly && (lane.id == trackName || lane.name == trackName); });
    if (track == data.tracks.end()) { log << "Unknown tuning track\n"; return false; }
    const auto scoredNeighbour = [](const NoteData& note)
    {
        if (note.pronunciationKind != PronunciationKind::normal) return false;
        native_auto_material::ScoreNote score;
        score.label = note.label;
        return !native_auto_material::isBarrier(score);
    };
    std::vector<juce::String> scope{leftId, rightId};
    juce::String outgoingId, precedingId;
    if (reselectLeft)
    {
        if (!includeOutgoing) return false;
        std::optional<double> leftStart;
        for (const auto& clip : track->clips)
            for (const auto& note : clip.notes)
                if (note.id == leftId) leftStart = clip.startSeconds + note.startSeconds;
        if (!leftStart) return false;
        for (const auto& clip : track->clips)
            for (const auto& note : clip.notes)
            {
                if (!scoredNeighbour(note)
                    || std::abs(clip.startSeconds + note.startSeconds + note.durationSeconds - *leftStart) > 1.e-8) continue;
                if (precedingId.isNotEmpty()) return false;
                precedingId = note.id;
            }
        if (precedingId.isNotEmpty()) scope.insert(scope.begin(), precedingId);
    }
    if (includeOutgoing)
    {
        std::optional<double> receiverEnd;
        for (const auto& clip : track->clips)
            for (const auto& note : clip.notes)
                if (note.id == rightId)
                    receiverEnd = clip.startSeconds + note.startSeconds + note.durationSeconds;
        if (!receiverEnd) { log << "Missing receiver in selected track\n"; return false; }
        for (const auto& clip : track->clips)
            for (const auto& note : clip.notes)
            {
                if (!scoredNeighbour(note)
                    || std::abs(clip.startSeconds + note.startSeconds - *receiverEnd) > 1.e-8) continue;
                if (outgoingId.isNotEmpty()) { log << "Ambiguous outgoing score neighbor\n"; return false; }
                outgoingId = note.id;
            }
        if (outgoingId.isNotEmpty()) scope.push_back(outgoingId);
    }
    NativeAutoMaterialIndex::Options options;
    options.maximumChainNotes = 1;
    options.preparationWorkers = 1;
    options.policy.allOrNone = false;
    options.policy.topKPerPositionAndKind = 0;
    options.policy.automaticContinuity = true;
    options.completeSyllableCvvc = true;
    options.honourAuthoredPreutterance = true;
    options.useAudibleMaterialQualification = true;
    for (const auto& clip : track->clips)
        for (const auto& note : clip.notes)
        {
            if (note.id != (reselectLeft ? precedingId : leftId) && note.id != outgoingId) continue;
            const ClipData* owner = clip.parts.empty() ? &clip : nullptr;
            for (const auto& part : clip.parts) if (part.id == note.clipPartId) owner = &part;
            if (!owner || !owner->sourceFile.existsAsFile()) continue;
            ProjectModel::MaterialSourceChoice pinned;
            pinned.noteId = note.id;
            pinned.audio = owner->sourceFile;
            pinned.audioId = note.materialAudioId;
            pinned.regionId = note.materialRegionId;
            pinned.alias = note.materialBoundAlias;
            options.fixedSources.push_back(std::move(pinned));
        }
    if (options.fixedSources.size() != scope.size() - (reselectLeft ? 2 : 1)) { log << "Missing or ambiguous pinned endpoint\n"; return false; }
    if (trioTail != nullptr)
    {
        // Diagnostic isolated trio only. Never reselect a live suffix endpoint.
        size_t ordinary=0; for(const auto& c:track->clips)for(const auto& n:c.notes)if(scoredNeighbour(n))++ordinary;
        if(ordinary!=3 || scope.size()!=3 || !precedingId.isEmpty() || outgoingId.isEmpty() || !pinnedReceiver || !pinnedLeft || !replaceExisting || keepExistingRoute || options.fixedSources.size()!=1 || options.fixedSources.front().noteId!=outgoingId)
        {log<<"Tail override requires a complete isolated three-note diagnostic route\n";return false;}
        options.fixedSources.front()=*trioTail; options.fixedSources.front().noteId=outgoingId;
    }
    if (pinnedLeft != nullptr)
    {
        if (!reselectLeft || (writeRepair && !replaceExisting) || pinnedLeft->noteId != leftId) return false;
        options.fixedSources.push_back(*pinnedLeft);
    }
    if (pinnedReceiver != nullptr)
    {
        if (pinnedReceiver->noteId != rightId) return false;
        // A controlled candidate trial cannot trade another locally scoped
        // scored note for the pinned source. Do not relax a clock to fit.
        options.policy.allOrNone = true;
        options.fixedSources.push_back(*pinnedReceiver);
    }
    NativeAutoMaterialIndex::Prepared plan;
    if (!NativeAutoMaterialIndex::prepare(data, track->id, scope,
        {{library}}, options, plan, error))
    { log << error; return false; }
    if (!NativeAutoMaterialIndex::resolve(plan, error))
    {
        log << error << '\n';
        if (listReceivers)
            for (const auto& missing : plan.plan.uncovered)
                log << "uncovered-context|" << missing.noteId << "|" << missing.reason << '\n';
        return false;
    }
    log << "track=" << track->name << "|candidates=" << plan.candidates.size()
        << "|reachable_bridges=" << plan.bridges.size() << "|chosen_bridges=" << plan.bridgeChoices.size() << '\n';
    for (const auto& choice : plan.choices)
        log << choice.noteId << "|" << choice.audio.getFullPathName() << "|" << choice.regionId << "|" << choice.alias << '\n';
    if (listReceivers)
    {
        for (const auto& missing : plan.plan.uncovered)
            log << "uncovered-context|" << missing.noteId << "|" << missing.reason << '\n';
        // Audit the phonetic context of the fixed endpoints separately from
        // pair counts: a viable incoming pair can still be unreachable.
        for (std::size_t i = 0; i < plan.notes.size(); ++i)
        {
            const auto& n = plan.notes[i];
            if (n.id == rightId) continue;
            log << "score-context|" << n.id << "|" << n.label << "|extend=" << n.extend
                << "|C=" << n.currentConsonant << "|V=" << n.currentVowel << '\n';
            for (const auto& c : plan.candidates)
                if (c.firstNote == i)
                    log << "candidate-context|" << c.id << "|known=" << c.sourceContextKnown
                        << "|C=" << c.leadingConsonant << "|V=" << c.nucleusVowel
                        << "|tail=" << c.trailingVowel << "|requiresVC=" << c.requiresIncomingBridge << '\n';
        }
        std::map<juce::String, std::size_t> incomingCount, outgoingCount, localIncomingCount;
        for (const auto& edge : plan.bridges)
        {
            ++incomingCount[edge.currentCandidateId];
            ++outgoingCount[edge.previousCandidateId];
        }
        // When left may be reselected, a raw incoming edge via a left source
        // that cannot connect to its own predecessor is not a local solution.
        std::set<juce::String> precedingCandidates, leftWithPrefix;
        for (const auto& candidate : plan.candidates)
            if (!precedingId.isEmpty() && candidate.firstNote < plan.notes.size()
                && plan.notes[candidate.firstNote].id == precedingId)
                precedingCandidates.insert(candidate.id);
        for (const auto& edge : plan.bridges)
            if (precedingCandidates.count(edge.previousCandidateId) != 0)
                leftWithPrefix.insert(edge.currentCandidateId);
        for (const auto& left : plan.candidates)
            if (left.firstNote < plan.notes.size() && plan.notes[left.firstNote].id == leftId
                && (precedingId.isEmpty() || std::any_of(left.continuousPredecessorIds.begin(),
                       left.continuousPredecessorIds.end(), [&](const auto& id) { return precedingCandidates.count(id) != 0; })))
                leftWithPrefix.insert(left.id);
        for (const auto& edge : plan.bridges)
            if (leftWithPrefix.count(edge.previousCandidateId) != 0)
                ++localIncomingCount[edge.currentCandidateId];
        // Replay the real decision layer over a bounded copy of the graph, not
        // the pair counts. No source lookup, candidate clock rebuild or writer
        // runs here. A positive still needs an exact pinned publication trial.
        const bool replay = plan.notes.size() <= 6 && plan.candidates.size() <= 512 && plan.bridges.size() <= 12000;
        auto strict = plan.decisionPolicy;
        strict.allOrNone = true;
        strict.maxDiagnostics = std::min<std::size_t>(strict.maxDiagnostics, 512);
        std::size_t replayed = 0, passed = 0;
        for (const auto& candidate : plan.candidates)
        {
            if (candidate.noteCount != 1 || candidate.entryIndices.size() != 1
                || candidate.firstNote >= plan.notes.size() || plan.notes[candidate.firstNote].id != rightId) continue;
            const auto& row = plan.catalogue.entries.at(candidate.entryIndices.front());
            log << "receiver|" << row.audio.getFullPathName() << '|' << row.audioId << '|' << row.regionId << '|' << row.alias
                << '|' << juce::String(row.row.regionStartSeconds, 9) << '|' << juce::String(row.row.alignmentSeconds, 9)
                << '|' << juce::String(row.row.regionEndSeconds, 9) << '|' << incomingCount[candidate.id]
                << '|' << outgoingCount[candidate.id] << '|' << localIncomingCount[candidate.id] << '\n';
            if (!replay) continue;
            namespace A = native_auto_material;
            std::vector<A::Candidate> scoped;
            std::set<juce::String> ids;
            for (const auto& c : plan.candidates)
                if (c.firstNote != candidate.firstNote || c.id == candidate.id)
                { scoped.push_back(c); ids.insert(c.id); }
            std::vector<A::BridgeCandidate> edges;
            for (const auto& edge : plan.bridges)
                if (ids.count(edge.previousCandidateId) != 0 && ids.count(edge.currentCandidateId) != 0)
                    edges.push_back(edge);
            const auto trial = A::plan(plan.notes, scoped, edges, plan.catalogue.entries.size(), strict);
            const bool selected = trial.ready && std::any_of(trial.steps.begin(), trial.steps.end(), [&](const auto& step)
                { return step.candidateId == candidate.id && step.incomingBridge.has_value(); });
            ++replayed;
            if (selected) ++passed;
            log << "receiver-plan|" << row.audio.getFullPathName() << '|' << row.regionId << '|'
                << row.alias << '|' << (selected ? "ready-with-vc" : "not-ready-with-vc") << '\n';
        }
        log << "receiver-plan-summary|replayed=" << replayed << "|ready_with_vc=" << passed
            << "|bounded_skip=" << (replay ? 0 : 1) << '\n';
    }
    for (const auto& warning : plan.warnings) log << warning << '\n';
    if (!writeRepair) return true;
    if (keepExistingRoute)
    {
        // A/B experiment: rebind only the requested left recording through
        // the existing Model operation; reject any changed virtual route.
        if (!replaceExisting || !pinnedLeft) return false;
        const auto source=std::find_if(plan.choices.begin(),plan.choices.end(),[&](const auto& c){return c.noteId==leftId;});
        if(source==plan.choices.end())return false;
        auto choice=*source;
        const auto entry=std::find_if(plan.catalogue.entries.begin(),plan.catalogue.entries.end(),[&](const auto& e)
        {return e.audio==choice.audio&&e.audioId==choice.audioId&&e.regionId==choice.regionId&&e.alias==choice.alias;});
        NativeAutoMaterialIndex::HydratedSource facts;
        if(entry==plan.catalogue.entries.end()||!NativeAutoMaterialIndex::hydrateSelectedSource(plan,
            std::size_t(entry-plan.catalogue.entries.begin()),options,facts,error)||!facts.registeredFacts)
        {log<<"No verified left source facts: "<<error<<'\n';return false;}
        choice.registeredFacts=facts.registeredFacts;choice.registeredFactsSourceSHA256=facts.sourceSHA256;
        choice.manualIndependentReplacement=true;choice.useSourceTiming=true;
        ProjectModel staging;staging.resetDocument(data);
        const auto result=staging.replaceNotesMaterialSources({choice},staging.revisionNumber(),error);
        for(const auto& line:result.diagnostics)log<<line<<'\n';
        if(result.rejected||!result.changed||!staging.pendingMaterialSourceAnalyses().empty())
        {log<<"Route-preserving left swap rejected: "<<error<<'\n';return false;}
        auto after=staging.snapshot();
        if(incomingClock){
            juce::String id;
            for(const auto& g:data.nativeVirtualGroups)if(g.enabled&&g.trackId==track->id)for(size_t i=2;i<g.orderedNoteIds.size();++i)if(g.orderedNoteIds[i]==leftId){if(id.isNotEmpty())return false;id=g.orderedNoteIds[i-1];}
            int count=0;
            for(auto& t:after.tracks)if(t.id==track->id)for(auto& c:t.clips)if(c.parts.empty()&&c.notes.size()==1&&c.notes.front().id==id){
                ++count; const auto& donor=*incomingClock; auto& n=c.notes.front(); const auto& dn=donor.notes.front();
                const auto plain=[](const NoteData& note){return note.pronunciationKind==PronunciationKind::transition&&!note.pitchUserAuthored&&!note.nativePitchHandlesPlaced&&note.pitchControlPoints.empty()&&!note.contour.empty()&&std::all_of(note.contour.begin(),note.contour.end(),[](const auto& pt){return pt.hasManualTarget&&pt.manualTargetCents==0.f;});};
                if(!plain(n)||!plain(dn)||donor.durationSeconds<=0||std::abs(n.durationSeconds-c.durationSeconds)>1.e-8||std::abs(dn.durationSeconds-donor.durationSeconds)>1.e-8)return false;
                auto expected=donor; expected.id=c.id;expected.notes.front().id=n.id; expected.startSeconds=c.startSeconds;expected.durationSeconds=c.durationSeconds;expected.sourceTimeMap=c.sourceTimeMap;expected.notes.front().durationSeconds=n.durationSeconds;expected.notes.front().contour=n.contour;
                const auto fingerprint=[](const ClipData& owner){ProjectData scope;TrackData lane;lane.clips.push_back(owner);scope.tracks.push_back(std::move(lane));return ProjectModel::canonicalStateFingerprint(scope);};
                if(fingerprint(expected)!=fingerprint(c)){log<<"Incoming VC donor differs outside clock/contour/identity\n";return false;}
                c.startSeconds+=c.durationSeconds-donor.durationSeconds;c.durationSeconds=donor.durationSeconds;c.sourceTimeMap=donor.sourceTimeMap;n.durationSeconds=dn.durationSeconds;n.contour=dn.contour;
            }if(count!=1)return false;
        }
        if(after.nativeVirtualGroups.size()!=data.nativeVirtualGroups.size())return false;
        for(const auto& old:data.nativeVirtualGroups)
        {
            const auto next=std::find_if(after.nativeVirtualGroups.begin(),after.nativeVirtualGroups.end(),[&](const auto& g){return g.id==old.id;});
            // An independent swap normally removes the edited endpoint's hop controls.
            // This diagnostic explicitly requests the original route: restore its pitch
            // controls only on the identical ordered route, then validate the new geometry.
            if(next!=after.nativeVirtualGroups.end() && old.orderedNoteIds==next->orderedNoteIds
                && std::find(old.orderedNoteIds.begin(),old.orderedNoteIds.end(),leftId)!=old.orderedNoteIds.end()
                && !nativeVirtualGroupTree(old).isEquivalentTo(nativeVirtualGroupTree(*next)))
            {
                auto restored=*next; restored.hopPitchCurves=old.hopPitchCurves; restored.automaticPitch=old.automaticPitch;
                NativeVirtualConnectionPlan geometry;
                const auto lane=std::find_if(after.tracks.begin(),after.tracks.end(),[&](const auto& t){return t.id==old.trackId;});
                if(lane==after.tracks.end()||!nativeVirtualGroupTree(old).isEquivalentTo(nativeVirtualGroupTree(restored))
                    ||!resolveNativeVirtualGroup(*lane,restored,geometry,error)||!nativeVirtualOwnersIndependentlyRenderable(*lane,geometry,error))
                {log<<"Cannot retain original pitch controls on replaced geometry: "<<error<<'\n';return false;}
                *next=std::move(restored);
            }
            if(next==after.nativeVirtualGroups.end()||!nativeVirtualGroupTree(old).isEquivalentTo(nativeVirtualGroupTree(*next)))
            {
                log<<"Route-preserving left swap changed group "<<old.id<<'\n';
                if(next!=after.nativeVirtualGroups.end())
                {
                    const auto oldTree=nativeVirtualGroupTree(old),newTree=nativeVirtualGroupTree(*next);
                    log<<"old route payload: "<<oldTree.toXmlString()<<'\n';
                    log<<"new route payload: "<<newTree.toXmlString()<<'\n';
                }
                return false;
            }
        }
        const auto pre=auditNativeAutomaticMaterialEdges(data),post=auditNativeAutomaticMaterialEdges(after);
        if(pre.verifiedBridges!=post.verifiedBridges||pre.diagnostics!=post.diagnostics||pre.notes!=post.notes
            ||pre.missing!=post.missing||pre.continuous!=post.continuous||pre.containedBridges!=post.containedBridges)
        {
            log<<"Route-preserving left swap changed coverage: bridges="<<pre.verifiedBridges.size()<<"->"<<post.verifiedBridges.size()
               <<" contained="<<pre.containedBridges<<"->"<<post.containedBridges<<" continuous="<<pre.continuous<<"->"<<post.continuous
               <<" notes="<<pre.notes<<"->"<<post.notes<<" missing="<<pre.missing<<"->"<<post.missing<<'\n';
            for(const auto& message:post.diagnostics)if(!pre.diagnostics.contains(message))log<<"New route diagnostic: "<<message<<'\n';
            for(const auto& message:pre.diagnostics)if(!post.diagnostics.contains(message))log<<"Removed route diagnostic: "<<message<<'\n';
            return false;
        }
        model.resetDocument(std::move(after));
        return true;
    }
    if (replaceExisting)
    {
        // Existing bridges must be replaced as a complete automatic route,
        // not through the manual writer that deliberately preserves old VC.
        const auto before = auditNativeAutomaticMaterialEdges(data);
        const NativeAutomaticMaterialEdgeAudit::MissingBridge identity{track->id,leftId,rightId};
        if (std::find(before.verifiedBridges.begin(),before.verifiedBridges.end(),identity)==before.verifiedBridges.end())
        { log << "Expected an already verified VC edge\n"; return false; }
        if (!plan.missingNoteIds.empty() || plan.choices.size()!=scope.size())
        { log << "Automatic route replacement requires complete scoped coverage\n"; return false; }
        auto draft=data;
        std::optional<NativeVirtualGroup> tail;
        std::size_t spliceStart=0,spliceLength=0;
        for(auto& g:draft.nativeVirtualGroups)
        {
            auto& ids=g.orderedNoteIds;
            if(scope.size()!=3&&scope.size()!=4)continue;
            const auto length=scope.size()*2-1;
            if(ids.size()<length)continue;
            const auto start=scope.size()==3?0:ids.size()-length;
            bool ordered=true;
            for(std::size_t j=0;j<scope.size();++j)ordered&=ids[start+2*j]==scope[j];
            if(!ordered)continue;
            if(tail||g.trackId!=track->id||!g.enabled||!g.automaticallyCreated||!g.pitchCurve.empty()
                ||g.splitTransition||!g.extraSplitTransitions.empty())return false;
            const auto inSuffix=[&](const auto& id){return std::find(ids.begin()+4,ids.end(),id)!=ids.end();};
            const auto replacedAux=[&](const auto& id)
            {for(auto j=start+1;j<start+length;j+=2)if(ids[j]==id)return true;return false;};
            for(const auto& c:g.hopPitchCurves)
                if(replacedAux(c.leftNoteId)||replacedAux(c.rightNoteId)
                    ||(scope.size()==3&&(!inSuffix(c.leftNoteId)||!inSuffix(c.rightNoteId))))return false;
            for(const auto& w:g.handoverWindows)
                if(replacedAux(w.leftNoteId)||replacedAux(w.rightNoteId)
                    ||(scope.size()==3&&(!inSuffix(w.leftNoteId)||!inSuffix(w.rightNoteId))))return false;
            for(auto j=start+1;j<start+length;j+=2)
            {
                const auto& id=ids[j];
                NoteData* exact=nullptr;
                for(auto& lane:draft.tracks)for(auto& clip:lane.clips)for(auto& n:clip.notes)if(n.id==id)
                {
                    if(exact||lane.id!=g.trackId||clip.notes.size()!=1||!clip.parts.empty()
                        ||n.pronunciationKind!=PronunciationKind::transition||!n.nativeTransition
                        ||n.nativeProvenance!="native-auto-cvvc-full-syllable-v2"||n.pitchUserAuthored
                        ||n.nativePitchHandlesPlaced||!n.pitchControlPoints.empty())return false;
                    exact=&n;
                }
                if(!exact||exact->contour.empty()||std::any_of(exact->contour.begin(),exact->contour.end(),
                    [](const auto& p){return !p.hasManualTarget||p.manualTargetCents!=0.f;}))
                {log<<"Old bridge is not a proved zero-target carrier: "<<id<<'\n';return false;}
                // The old auxiliary is deleted by the existing guarded writer.
                // Never change musical target data on a surviving note.
                for(auto& p:exact->contour)p.hasManualTarget=false;
            }
            tail=g;spliceStart=start;spliceLength=length;
            const std::vector<juce::String> stagedIds(ids.begin()+start,ids.begin()+start+length);
            ids=stagedIds;g.hopPitchCurves.clear();g.handoverWindows.clear();
        }
        ProjectModel staged;
        staged.resetDocument(std::move(draft));
        auto scopedChoices=plan.choices;
        for (auto& choice:scopedChoices)
        {
            choice.preserveUntouchedSourceClocks=true;
            // The last note of a tail splice can still share its source clock
            // with notes outside the virtual route. Keep the pinned binding.
            if(tail&&scope.size()==4&&choice.noteId==outgoingId)choice.retainExactAutomaticEndpoint=true;
        }
        const auto written=staged.applyAutomaticMaterialSources(scopedChoices,plan.bridgeChoices,staged.revisionNumber(),error,
            true,{},false,{},false,false);
        for (const auto& message:written.diagnostics) log << message << '\n';
        if (written.rejected || !written.changed)
        { log << "Automatic route replacement: " << error << '\n'; return false; }
        for(const auto& ticket:staged.pendingMaterialSourceAnalyses())
        {
            const auto entry=std::find_if(plan.catalogue.entries.begin(),plan.catalogue.entries.end(),
                [&](const auto& row){return row.audio==ticket.sourceFile;});
            NativeAutoMaterialIndex::HydratedSource facts;
            if(entry==plan.catalogue.entries.end()||!NativeAutoMaterialIndex::hydrateSelectedSource(plan,
                std::size_t(entry-plan.catalogue.entries.begin()),options,facts,error)||!facts.registeredFacts
                ||facts.sourceSHA256!=ticket.sourceFingerprint
                ||!staged.completeMaterialSourceAnalysis(ticket,facts.registeredFacts->sourcePitchNotes,error))
            {log<<"Automatic route replacement lacks verified acoustic facts for "<<ticket.sourceFile.getFullPathName()<<": "<<error<<'\n';return false;}
        }
        if(!staged.pendingMaterialSourceAnalyses().empty())return false;
        auto result=staged.snapshot();
        if(tail)
        {
            const auto prefix=std::find_if(result.nativeVirtualGroups.begin(),result.nativeVirtualGroups.end(),[&](const auto& g)
            {
                const auto& ids=g.orderedNoteIds;
                if(g.trackId!=track->id||ids.size()!=spliceLength)return false;
                for(std::size_t j=0;j<scope.size();++j)if(ids[2*j]!=scope[j])return false;
                return true;
            });
            if(prefix==result.nativeVirtualGroups.end()||prefix->splitTransition||!prefix->extraSplitTransitions.empty())
            {log<<"Rebuilt splice lacks the exact ordinary endpoints\n";return false;}
            auto entire=*tail;
            std::copy(prefix->orderedNoteIds.begin(),prefix->orderedNoteIds.end(),entire.orderedNoteIds.begin()+spliceStart);
            const auto lane=std::find_if(result.tracks.begin(),result.tracks.end(),[&](const auto& t){return t.id==entire.trackId;});
            NativeVirtualConnectionPlan geometry;
            if(lane==result.tracks.end()||!resolveNativeVirtualGroup(*lane,entire,geometry,error)
                ||!nativeVirtualOwnersIndependentlyRenderable(*lane,geometry,error))
            {log<<"Preserved suffix cannot be reattached: "<<error<<'\n';return false;}
            *prefix=std::move(entire);
        }
        const auto after=auditNativeAutomaticMaterialEdges(result);
        auto expected=before.diagnostics,actual=after.diagnostics;
        expected.sort(true);actual.sort(true);
        if (expected!=actual || before.verifiedBridges!=after.verifiedBridges || before.notes!=after.notes
            || before.missing!=after.missing || before.continuous!=after.continuous || after.containedBridges<before.containedBridges)
        {
            log << "Automatic route replacement changed audited coverage or topology: real=" << before.verifiedBridges.size() << "->" << after.verifiedBridges.size()
                << " contained=" << before.containedBridges << "->" << after.containedBridges
                << " continuous=" << before.continuous << "->" << after.continuous
                << " notes=" << before.notes << "->" << after.notes << " missing=" << before.missing << "->" << after.missing << '\n';
            for(const auto& item:actual)if(!expected.contains(item))log<<"New route diagnostic: "<<item<<'\n';
            for(const auto& item:expected)if(!actual.contains(item))log<<"Removed route diagnostic: "<<item<<'\n';
            return false;
        }
        model.resetDocument(std::move(result));
        return true;
    }
    const auto incoming = std::find_if(plan.bridgeChoices.begin(), plan.bridgeChoices.end(), [&](const auto& bridge)
        { return bridge.leftNoteId == leftId && bridge.rightNoteId == rightId; });
    if (incoming == plan.bridgeChoices.end()) { log << "No selected incoming VC\n"; return false; }
    std::vector<ProjectModel::MaterialSourceChoice> replacements;
    for (const auto& id : {leftId, rightId})
    {
        if (id == leftId && !reselectLeft) continue;
        const auto choice = std::find_if(plan.choices.begin(), plan.choices.end(), [&](const auto& source)
            { return source.noteId == id; });
        if (choice == plan.choices.end()) return false;
        auto replacement = *choice;
        const auto entry = std::find_if(plan.catalogue.entries.begin(), plan.catalogue.entries.end(), [&](const auto& row)
            { return row.audio == replacement.audio && row.audioId == replacement.audioId
                && row.regionId == replacement.regionId && row.alias == replacement.alias; });
        if (entry == plan.catalogue.entries.end()) return false;
        NativeAutoMaterialIndex::HydratedSource hydrated;
        if (!NativeAutoMaterialIndex::hydrateSelectedSource(plan, std::size_t(entry - plan.catalogue.entries.begin()),
            options, hydrated, error) || !hydrated.registeredFacts)
        { log << "Replacement lacks verified acoustic facts for " << id << ": " << error << std::endl; return false; }
        replacement.useSourceTiming = true;
        replacement.manualIndependentReplacement = true;
        replacement.followNewSourcePitch = true;
        replacement.registeredFacts = hydrated.registeredFacts;
        replacement.registeredFactsSourceSHA256 = hydrated.sourceSHA256;
        replacements.push_back(std::move(replacement));
    }
    const auto swapped = model.replaceNotesMaterialSources(replacements, model.revisionNumber(), error);
    for (const auto& message : swapped.diagnostics) log << message << '\n';
    if (swapped.rejected || !swapped.changed)
    { log << "Receiver source swap: " << error << std::endl; return false; }
    const auto finishAnalysis = [&](const ProjectModel::MaterialSourceReplacementReport& report)
    {
        for (const auto& ticket : report.tickets)
        {
            const auto pending = model.pendingMaterialSourceAnalyses();
            if (std::none_of(pending.begin(), pending.end(), [&](const auto& current)
                { return current.parentClipId == ticket.parentClipId && current.sourcePartId == ticket.sourcePartId; })) continue;
            const auto material = std::find_if(plan.catalogue.entries.begin(), plan.catalogue.entries.end(),
                [&](const auto& row) { return row.audio == ticket.sourceFile; });
            NativeAutoMaterialIndex::HydratedSource facts;
            if (material == plan.catalogue.entries.end()
                || !NativeAutoMaterialIndex::hydrateSelectedSource(plan, std::size_t(material - plan.catalogue.entries.begin()),
                    options, facts, error) || !facts.registeredFacts || facts.sourceSHA256 != ticket.sourceFingerprint
                || !model.completeMaterialSourceAnalysis(ticket, facts.registeredFacts->sourcePitchNotes, error))
            { log << "Cannot complete verified analysis for " << ticket.sourceFile.getFullPathName() << ": " << error << std::endl; return false; }
        }
        return true;
    };
    if (!finishAnalysis(swapped)) return false;
    const auto before = auditNativeAutomaticMaterialEdges(data);
    const auto edge = "Missing exact real-VC virtual group [" + track->id + "] " + leftId + " -> " + rightId;
    const NativeAutomaticMaterialEdgeAudit::MissingBridge identity{track->id,leftId,rightId};
    const auto hasRoute = [&](const auto& audit)
    { return std::find(audit.verifiedBridges.begin(),audit.verifiedBridges.end(),identity)!=audit.verifiedBridges.end(); };
    if (replaceExisting && !hasRoute(before)) { log << "Expected an already verified VC edge\n"; return false; }
    if (!hasRoute(auditNativeAutomaticMaterialEdges(model.snapshot())))
    {
        std::vector<ProjectModel::MaterialSourceChoice> endpoints;
        for (const auto& choice : plan.choices)
            if (choice.noteId == leftId || choice.noteId == rightId) endpoints.push_back(choice);
        const auto written = model.applyAutomaticMaterialSources(endpoints, {*incoming}, model.revisionNumber(), error,
            true, {}, false, {}, false, true);
        if (written.rejected || !written.changed)
        { log << "Incoming VC write: " << error << std::endl; return false; }
        if (!finishAnalysis(written)) return false;
    }
    const auto staged = model.snapshot();
    const auto after = auditNativeAutomaticMaterialEdges(staged);
    auto expected = before.diagnostics;
    const auto missing = expected.indexOf(edge);
    if (replaceExisting)
    {
        if (missing >= 0 || after.verifiedBridges != before.verifiedBridges) return false;
    }
    else
    {
        if (missing < 0) return false;
        expected.remove(missing);
    }
    auto actual = after.diagnostics;
    expected.sort(true); actual.sort(true);
    if (expected != actual || after.bridged != before.bridged + (replaceExisting ? 0 : 1) || after.containedBridges < before.containedBridges
        || after.continuous != before.continuous || after.notes != before.notes || after.missing != before.missing)
    { log << "Repair changes routes beyond the requested edge\n"; return false; }
    return true;
}
}
