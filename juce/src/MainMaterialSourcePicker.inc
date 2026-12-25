// Existing Main-owned pronunciation picker, shared by insert and replacement.
static void materialTrace(const juce::String& line);
static void prewarmMaterialManifestFiles(const std::vector<juce::File>& manifests)
{
    const auto maxParallel=std::max<unsigned>(1,std::min<unsigned>(4,std::thread::hardware_concurrency()>1?std::thread::hardware_concurrency()/2:1));
    for(std::size_t begin=0;begin<manifests.size();begin+=maxParallel)
    {
        std::vector<std::future<void>> pending;
        const auto end=std::min(manifests.size(),begin+std::size_t(maxParallel));
        for(std::size_t i=begin;i<end;++i)
        {
            const auto manifest=manifests[i];
            pending.push_back(std::async(std::launch::async,[manifest]
            { juce::String ignored; (void)OttoMaterialIO::sharedDocument(manifest,ignored); }));
        }
        for(auto& job:pending)job.get();
    }
}
PronunciationCandidateBox* MainComponent::diagnosticMaterialPicker() const
{return materialInputSession?materialInputSession->picker.getComponent():nullptr;}
bool MainComponent::diagnosticMaterialPickerReady() const
{return materialInputSession&&materialInputSession->active&&materialInputSession->ready&&!materialInputSession->hasPendingQuery&&materialInputSession->lookupError.isEmpty();}
juce::String MainComponent::diagnosticMaterialPickerPhase() const
{
    const auto s=materialInputSession;if(!s)return "idle";
    if(s->timedOut||s->lookupError.isNotEmpty())return "error";
    if(s->ready)return s->hasPendingQuery?"ranking":"ready";return s->diagnosticPhase.load()<=3?"indexing":"ranking";
}
juce::String MainComponent::diagnosticMaterialPickerQueryStatus() const
{const auto s=materialInputSession;if(!s)return "idle";if(s->lookupError.isNotEmpty())return "noFeasiblePath";return s->ready&&!s->hasPendingQuery?s->queryView.counts.queryStatus:juce::String("pending");}
juce::String MainComponent::diagnosticMaterialPickerMode() const
{return materialInputSession?materialInputSession->queryView.mode:juce::String("idle");}
juce::String MainComponent::diagnosticMaterialPickerReason() const
{return materialInputSession?materialPickerStatusText(materialInputSession):statusLabel.getText();}
int MainComponent::diagnosticMaterialPickerCandidateCount() const
{
    const auto s=materialInputSession;if(!s||!s->ready||s->hasPendingQuery)return 0;int count=int(s->recommendations.size());
    for(const auto& c:s->sequences)if(c.members.size()>1)++count;return count;
}
double MainComponent::diagnosticMaterialPickerBusyStartedMs() const
{return materialInputSession?materialInputSession->busyStartedMs:0;}
double MainComponent::diagnosticMaterialPickerElapsedMs() const
{const auto s=materialInputSession;return s?std::max(0.,(s->lookupCompletedMs>0?s->lookupCompletedMs:juce::Time::getMillisecondCounterHiRes())-s->busyStartedMs):0;}
juce::var MainComponent::diagnosticMaterialPickerQueryEvidence() const
{
    auto* o=new juce::DynamicObject();juce::var result(o);const auto s=materialInputSession;
    o->setProperty("phase",diagnosticMaterialPickerPhase());o->setProperty("queryStatus",diagnosticMaterialPickerQueryStatus());o->setProperty("mode",diagnosticMaterialPickerMode());
    o->setProperty("candidates",diagnosticMaterialPickerCandidateCount());o->setProperty("busyStartedMs",diagnosticMaterialPickerBusyStartedMs());o->setProperty("elapsedMs",diagnosticMaterialPickerElapsedMs());
    if(materialPickerInventoryCache){o->setProperty("selectedHydrations",materialPickerInventoryCache->selectedHydrations.load());o->setProperty("registeredCacheHits",materialPickerInventoryCache->registeredHits.load());o->setProperty("selectedCacheMisses",materialPickerInventoryCache->cacheMisses.load());o->setProperty("selectedAnalysisRequests",materialPickerInventoryCache->selectedAnalysisRequests.load());}
    if(s)
    {
        o->setProperty("pitchDurationOnly",s->diagnosticPitchDurationOnly.load());o->setProperty("listingSourceHashes",s->diagnosticListingHashes.load());o->setProperty("listingPayloadLookups",s->diagnosticListingCacheLookups.load());o->setProperty("listingClockApprovals",s->diagnosticListingClockApprovals.load());o->setProperty("listingQualityWork",s->diagnosticListingQualityWork.load());
        const auto& q=s->queryView.counts;o->setProperty("query",s->query);o->setProperty("pendingQuery",s->hasPendingQuery?s->pendingQuery:juce::String{});o->setProperty("renderer",s->rendererName);
        o->setProperty("exactPronunciationMatches",juce::int64(q.exactPronunciationMatches));o->setProperty("rendererEligible",juce::int64(q.rendererEligible));
        o->setProperty("rejectedByQuality",juce::int64(q.rejectedByQuality));o->setProperty("rejectedByStretch",juce::int64(q.rejectedByStretch));o->setProperty("rejectedByCapability",juce::int64(q.rejectedByCapability));
        o->setProperty("rejectedByPrefixBudget",juce::int64(q.rejectedByPrefixBudget));o->setProperty("prefixBudgetEvaluated",q.prefixBudgetEvaluated);o->setProperty("textMatches",juce::int64(s->queryView.textMatches));
        o->setProperty("reason",materialPickerStatusText(s));o->setProperty("queuedWheelSteps",s->wheelSteps);
    }
    return result;
}
juce::String MainComponent::materialPickerStatusText(const std::shared_ptr<MaterialInputSession>& s) const
{
    if(s->lookupError.isNotEmpty())return s->lookupError;
    if(!s->ready)
    {
        const auto phase=s->diagnosticPhase.load();const auto stage=strings.text(phase<=1?"material.stageQueued":phase==2?"material.stageRoots":phase==3?"material.stageIndex":"material.stageRank");
        auto status=strings.text("material.lookupProgress").replace("{stage}",stage).replace("{roots}",juce::String(s->diagnosticRootCount.load()))
            .replace("{seconds}",juce::String((juce::Time::getMillisecondCounterHiRes()-s->busyStartedMs)/1000.,1)).replace("{query}",s->hasPendingQuery?s->pendingQuery:s->query);
        const auto seconds=(juce::Time::getMillisecondCounterHiRes()-s->busyStartedMs)/1000.;
        if(seconds>=2.0&&s->diagnosticRootCount.load()>1)
            status+="  "+I18n::pairText("（大型素材库首次读取中；候选尚未完成，不是 0 项）","(first read of a large material library; candidates are not finished yet, not zero)",strings.getLanguage());
        return status;
    }
    if(s->hasPendingQuery)return strings.text("material.searchingInput").replace("{query}",s->pendingQuery);
    if(!s->recommendations.empty()||!s->sequences.empty())return {};
    const auto& view=s->queryView;const auto& q=view.counts;
    if(s->nextNote<s->incidentPhones.size())
    {const auto& p=s->incidentPhones[s->nextNote];if(p.blocked||((p.incoming||p.outgoing)&&(q.exactPronunciationMatches>0||view.textMatches>0)))return strings.text("material.reconnectRequired");}
    if(q.exactPronunciationMatches==0)
    {
        if(view.mode=="exact")return s->query+": "+strings.text("material.noWheelCandidates");
        return strings.text("material.noAliasMatch").replace("{query}",s->query);
    }
    if(q.rendererEligible==0)return strings.text("material.rendererRejected").replace("{query}",s->query).replace("{algorithm}",fbfq::rendererLabel(s->rendererName, strings));
    return strings.text("material.filteredReason").replace("{quality}",juce::String(juce::int64(q.rejectedByQuality)))
        .replace("{stretch}",juce::String(juce::int64(q.rejectedByStretch))).replace("{capability}",juce::String(juce::int64(q.rejectedByCapability)))
        .replace("{prefix}",q.prefixBudgetEvaluated?juce::String(juce::int64(q.rejectedByPrefixBudget)):strings.text("material.notEvaluated"));
}
juce::String MainComponent::materialPickerModeText(const std::shared_ptr<MaterialInputSession>& s) const
{
    const auto& view=s->queryView;
    if(s->hasPendingQuery)return strings.text("material.searchingInput").replace("{query}",s->pendingQuery);
    if(view.mode=="browse")return strings.text("material.modeBrowse");
    if(view.mode=="prefix"&&view.textMatches>0)return strings.text("material.modePrefix").replace("{query}",s->query).replace("{prefix}",view.matched);
    if(view.mode=="substring")return strings.text("material.modeSubstring").replace("{query}",s->query);
    if(view.mode=="prefix")return strings.text("material.noSuggestions").replace("{query}",s->query);
    return strings.text(s->diagnosticPitchDurationOnly.load()?"material.modePitchDuration":"material.modeExact").replace("{algorithm}",fbfq::rendererLabel(s->rendererName, strings));
}
void MainComponent::diagnosticMaterialPickerExpireLookupForTest()
{
    if(const auto s=materialInputSession;s&&!s->ready){s->hasPendingQuery=false;s->busyStartedMs=juce::Time::getMillisecondCounterHiRes()-60001.;pollMaterialPronunciationInput(s);}
}
void MainComponent::pollMaterialPronunciationInput(const std::shared_ptr<MaterialInputSession>& s)
{
    if(closingUI||materialInputSession!=s)return;
    // Progress text for the CURRENT phase. It is computed once here and applied
    // once at the end: recomputing the generic status later used to overwrite the
    // commit's elapsed counter with an empty string, so a long replace looked
    // frozen again exactly when it needed to look alive.
    juce::String pickerStatus=materialPickerStatusText(s);
    bool commitRetired=false;
    if(s->resolving&&s->commitStartedMs>0)
    {
        const auto elapsed=juce::Time::getMillisecondCounterHiRes()-s->commitStartedMs;
        if(elapsed>=240000.)
        {
            // Retire the OPERATION, never the latch. Clearing resolving in place
            // would let the still-running worker and a brand-new click commit at
            // the same time, and would also let a second commit run while the
            // first transaction is still writing. Closing the session means the
            // late result is ignored (it checks materialInputSession) and the
            // user must reopen deliberately.
            commitRetired=true;
            s->timedOut=true;s->active=false;s->diagnosticFinishReason="commit-timeout";s->diagnosticPhase=7;
            s->lookupError="Material replacement did not finish; the operation was retired. Reopen Replace material to retry.";
            materialTrace("commit retired after timeout; session closed, late result will be ignored");
        }
        else if(elapsed>=3000.)
            pickerStatus=strings.text("material.applyingWithBridges")+"  "
                +juce::String(juce::roundToInt(elapsed/1000.))+"s";
    }
    const auto lookupElapsed=juce::Time::getMillisecondCounterHiRes()-s->busyStartedMs;
    // A real large-manifest parse enters phase 3 (indexing). If the owned
    // worker never leaves queued/projecting, do not make the user wait for the
    // ordinary 60-second timeout while the picker looks frozen at zero.
    if(!s->ready&&!s->resolving&&s->lookupError.isEmpty()&&s->diagnosticPhase.load()<=1&&lookupElapsed>=20000.&&lookupElapsed<60000.)
    {
        s->timedOut=true;s->active=false;s->lookupCompletedMs=juce::Time::getMillisecondCounterHiRes();
        s->lookupError=I18n::pairText("素材索引任务未启动，请重试。","The material index worker did not start; please retry.",strings.getLanguage());
        s->diagnosticFinishReason="worker-queue-timeout";s->diagnosticPhase=7;
        showStatusText(s->lookupError,10000);
    }
    if(!s->ready&&!s->resolving&&s->lookupError.isEmpty()&&lookupElapsed>=60000.)
    {
        s->timedOut=true;s->active=false;s->lookupCompletedMs=juce::Time::getMillisecondCounterHiRes();
        s->lookupError=strings.text("material.lookupTimeout");s->diagnosticFinishReason="timeout";s->diagnosticPhase=7;
        showStatusText(s->lookupError,10000);
        if(s->hasPendingQuery&&!s->automaticRetryUsed&&!s->wheelMode)
        {
            s->automaticRetryUsed=true;std::weak_ptr<MaterialInputSession> weak=s;juce::Component::SafePointer<MainComponent> safe(this);
            juce::Timer::callAfterDelay(1,[safe,weak]
            {
                const auto old=weak.lock();if(!safe||!old||safe->closingUI||safe->materialInputSession!=old)return;
                const auto text=old->picker?old->picker->queryEditor().getText():old->pendingQuery;old->hasPendingQuery=false;
                safe->showMaterialPronunciationInput(MaterialInputAction::replace,old->noteId,text,old->noteIds,0,true,old);
            });
        }
    }
    if(commitRetired)
    {
        // Close the session so no second commit can start and the late worker
        // result is discarded. The message tells the user what to do.
        finishMaterialPronunciationInput(false,s->lookupError);
        return;
    }
    if(auto* picker=s->picker.getComponent())
    {picker->setLookupBusy((!s->ready||s->hasPendingQuery)&&s->lookupError.isEmpty());picker->setLookupStatus(pickerStatus);picker->setLookupMode(materialPickerModeText(s));picker->setLookupActions(s->lookupError.isNotEmpty(),s->action==MaterialInputAction::replace&&!s->resolving&&s->lookupError.isEmpty());}
    if(s->wheelMode&&!s->ready&&s->active&&s->lookupError.isEmpty())
    {
        showStatusText(materialPickerStatusText(s),2000);std::weak_ptr<MaterialInputSession> weak=s;juce::Component::SafePointer<MainComponent> safe(this);
        juce::Timer::callAfterDelay(250,[safe,weak]{if(const auto current=weak.lock();safe&&current)safe->pollMaterialPronunciationInput(current);});
    }
}
void MainComponent::presentMaterialPronunciationInput(const std::shared_ptr<MaterialInputSession>& session)
{
    if(closingUI||materialInputSession!=session||!session->active||session->liveQuery)return;
    std::vector<MaterialPronunciationCandidate> candidates;
    for(const auto& chain:session->sequences)if(chain.members.size()>1)
    {
        const auto& first=chain.members.front();MaterialPronunciationCandidate c{first.audio,first.manifest,first.audioId,first.regionId,first.alias,first.row.regionStartSeconds,chain.members.back().row.regionEndSeconds,first.row.pronunciationKind};
        c.alignmentSeconds=first.row.alignmentSeconds;
        for(const auto& member:chain.members){c.regionIds.add(member.regionId);c.aliases.add(member.alias);}candidates.push_back(std::move(c));
    }
    if(session->action==MaterialInputAction::replace)
    {
        // Already canonical/typed and in rankedSingleEntries order. Never join
        // all catalog rows against the rank, or append unrelated pronunciations.
        candidates.insert(candidates.end(),session->recommendations.begin(),session->recommendations.end());
    }
    else for(const auto& entry:session->entries)
        candidates.push_back({entry.audio,entry.manifest,entry.audioId,entry.regionId,entry.alias,entry.row.regionStartSeconds,entry.row.regionEndSeconds,entry.row.pronunciationKind});
    const auto lookupStatus=materialPickerStatusText(session);
    const auto lookupMode=materialPickerModeText(session);
    if(auto* previous=session->picker.getComponent();previous&&!session->resolving&&materialPronunciationPopup)
    {
        // Keep the live editor (IME/caret, query debounce, focus) while the owned
        // worker finishes; recreating it used to lose an in-flight search.
        previous->setCandidates(std::move(candidates));previous->setLookupStatus(lookupStatus);previous->setLookupMode(lookupMode);
        previous->setLookupBusy((!session->ready||session->hasPendingQuery)&&session->lookupError.isEmpty());previous->setLookupActions(session->lookupError.isNotEmpty(),session->action==MaterialInputAction::replace&&!session->resolving&&session->lookupError.isEmpty());return;
    }
    if(auto* old=materialPronunciationPopup.getComponent())
    {
        ++session->previewSerial;if(session->picker)stopSourcePreview(session->picker.getComponent());
        old->removeComponentListener(this);materialPronunciationObserved=nullptr;materialPronunciationPopup=nullptr;old->setVisible(false);old->dismiss();
    }
    // Single authority for "is this still the live picker" is the owned session
    // plus a live popup component. The old extra comparison between the captured
    // SafePointer and the current popup could silently swallow every click while
    // the popup was in fact on screen (the widget then also latched `finishing`,
    // so the user saw a listing that never reacted). No silent drop remains: if
    // the session is live but the popup is gone, restore the picker instead.
    auto box=std::make_shared<juce::Component::SafePointer<juce::CallOutBox>>();juce::Component::SafePointer<MainComponent> safe(this);
    const auto popupAlive=[safe,box]
    {
        if(!safe||safe->closingUI)return false;
        const auto* current=safe->materialPronunciationPopup.getComponent();
        if(!current)return false;
        const auto* captured=box->getComponent();
        return captured==nullptr||captured==current;
    };
    auto picker=std::make_unique<PronunciationCandidateBox>(strings,std::move(candidates),
        [safe,session,popupAlive](const auto& candidate){if(!safe||!session||!session->active||safe->materialInputSession!=session||!popupAlive())return;safe->chooseMaterialPronunciation(session,candidate);},
        [safe,session,popupAlive]{if(!safe||!session||!session->active||safe->materialInputSession!=session||!popupAlive())return;safe->finishMaterialPronunciationInput(false);},
        session->action==MaterialInputAction::replace?session->lyrics[int(session->nextNote)]:session->query,
        session->action==MaterialInputAction::replace);
    juce::Component::SafePointer<PronunciationCandidateBox> previewOwner(picker.get());
    picker->onRequestSourcePitch=[safe,session,previewOwner](const MaterialPronunciationCandidate& candidate)
    {
        if(!safe||!previewOwner||!session->active||safe->materialInputSession!=session||!session->recommendationIndex)return;
        const auto prepared=session->recommendationIndex;
        const auto at=std::find_if(prepared->catalogue.entries.begin(),prepared->catalogue.entries.end(),[&](const auto& e)
        {return e.audio==candidate.audio&&e.manifest==candidate.manifest&&e.audioId==candidate.audioId&&e.regionId==candidate.regionId;});
        if(at==prepared->catalogue.entries.end())return;
        const auto index=std::size_t(at-prepared->catalogue.entries.begin());
        const auto worker=safe->ownedAnnotationExecutor();
        worker([safe,session,previewOwner,prepared,index,candidate]
        {
            if(!session->active)return;
            NativeAutoMaterialIndex::Options options;options.pitchDurationOnly=true;options.skipDecisionGraph=true;
            NativeAutoMaterialIndex::HydratedSource hydrated;juce::String error;
            auto points=std::make_shared<std::vector<NativeSourcePitchPoint>>();
            // Existing source/payload/epoch/SHA validation; NO detector inference
            // or model rehash, and only rows actually visible request this work.
            const bool valid=NativeAutoMaterialIndex::hydrateSelectedSource(*prepared,index,options,hydrated,error,[session]{return !session->active.load();});
            auto facts=hydrated.registeredFacts;
            // A second registered root may contain the identical WAV but have
            // no @analysis of its own. Reuse only a fully validated payload for
            // the SAME complete WAV SHA from the captured inventory documents.
            // Paths, filenames and annotation offsets are never pitch proof.
            if(valid&&!facts)for(const auto& entry:prepared->catalogue.validatedDocuments)
            {
                const auto& path=entry.first;
                const auto& document=entry.second;
                if(!session->active)return;
                const auto owner=std::find_if(document->audio.begin(),document->audio.end(),[](const auto& a){return a.analysisCache.isNotEmpty();});
                if(owner==document->audio.end())continue;
                backend::AnalysisResult found;juce::String why;
                // lookup's logical audio argument must be inside THIS manifest;
                // pass its registered owner, but demand the selected WAV's
                // freshly computed complete SHA. The codec explicitly permits
                // cross-path reuse only when that full source SHA matches.
                const juce::File manifest(path);
                auto& lookup=session->previewPitchLookups[path];
                if(!lookup)lookup=std::make_unique<MaterialSourceAnalysisCache::LookupSession>(*document);
                if(lookup->lookup(manifest,manifest.getParentDirectory().getChildFile(owner->relativePath),hydrated.sourceSHA256,{},found,why))
                {facts=std::make_shared<const backend::AnalysisResult>(std::move(found));break;}
            }
            if(valid&&facts)
            {
                const auto& notes=facts->sourcePitchNotes;
                for(const auto& n:notes)for(const auto& p:n.contour)
                {
                    const auto centre=n.sourceMidiCenter>=0?n.sourceMidiCenter:n.midiNote;
                    points->push_back({n.startSeconds+p.timeSeconds,centre+p.relativeCents/100.f,centre+p.withoutVibratoCents/100.f,p.voiced});
                }
                std::stable_sort(points->begin(),points->end(),[](const auto& a,const auto& b){return a.sourceSeconds<b.sourceSeconds;});
            }
            juce::MessageManager::callAsync([safe,session,previewOwner,candidate,points]
            {
                if(!safe||!previewOwner||!session->active||!safe->materialViewCurrent(session))return;
                previewOwner->setSourcePitch(candidate,points);
            });
        });
    };
    if(session->action==MaterialInputAction::replace&&session->noteIds.size()==1)
        picker->onContextPreview=[safe,session](const auto& candidate){if(safe&&session->active)safe->chooseMaterialPronunciation(session,candidate,true);};
    picker->onPreview=[safe,session,previewOwner](const MaterialPronunciationCandidate& candidate)
    {
        if(!safe||!previewOwner||safe->closingUI||safe->materialInputSession!=session||!session->active)return;
        if(session->resolving){safe->showStatusText(safe->strings.text("material.selectionBusy"),6000);return;}
        const auto request=++session->previewSerial;
        session->contextState.clear();session->contextWave=juce::File{};
        const auto previewKey=candidate.audio.getFullPathName()+"\n"+candidate.audioId+"\n"+(candidate.regionIds.isEmpty()?candidate.regionId:candidate.regionIds.joinIntoString("\n"));
        if(safe->sourcePreviewActive&&safe->sourcePreviewOwner==previewOwner.getComponent()&&session->previewKey==previewKey)
        {safe->stopSourcePreview(previewOwner.getComponent());session->previewKey.clear();return;}
        session->previewKey=previewKey;
        juce::String error;auto entries=session->candidateEntries(candidate,error);
        if(entries.empty()){safe->showStatusText(error.isNotEmpty()?error:safe->strings.text("material.selectionStale"),6000);return;}
        const auto worker=safe->ownedAnnotationExecutor();
        worker([safe,session,previewOwner,request,entries=std::move(entries)]
        {
            // Audition is a non-committing listen: the entries were already
            // validated when this listing was built, and the COMMIT path still
            // re-resolves with full manifest/audio SHA checks. Re-running the
            // whole resolution here only delayed the first audible sound.
            juce::String error;std::vector<MaterialPronunciationCatalog::Entry> current=entries;
            juce::MessageManager::callAsync([safe,session,previewOwner,request,current=std::move(current),error,expected=entries.size()]
            {
                if(!safe||!previewOwner||!session->active||!safe->materialViewCurrent(session)||session->previewSerial!=request)return;
                if(current.size()!=expected){safe->showStatusText(error.isNotEmpty()?error:safe->strings.text("material.selectionStale"),6000);return;}
                // Audition must never look dead: report a failed preview instead
                // of silently ignoring the host's refusal (device/file problem).
                if(!safe->startSourcePreview(previewOwner.getComponent(),current.front().audio,current.front().row.regionStartSeconds,current.back().row.regionEndSeconds))
                    safe->showStatusText(safe->strings.text("material.previewUnavailable"),6000);
            });
        });
    };
    picker->setQuery(session->query);
    picker->setLookupStatus(lookupStatus);picker->setLookupMode(lookupMode);picker->setLookupBusy((!session->ready||session->hasPendingQuery)&&session->lookupError.isEmpty());picker->setLookupActions(session->lookupError.isNotEmpty(),session->action==MaterialInputAction::replace&&session->ready&&!session->hasPendingQuery&&session->lookupError.isEmpty());
    picker->onPollLookup=[safe,session]{if(safe)safe->pollMaterialPronunciationInput(session);};
    picker->onRetry=[safe,session]
    {
        if(!safe||safe->closingUI||safe->materialInputSession!=session)return;
        const auto query=session->picker?session->picker->queryEditor().getText():session->query;
        session->automaticRetryUsed=false;
        safe->showMaterialPronunciationInput(session->action,session->noteId,query,session->noteIds,0,true,session,session->browseAll);
    };
    picker->onBrowseAll=[safe,session]
    {
        if(!safe||safe->closingUI||safe->materialInputSession!=session||!session->ready)return;
        safe->showMaterialPronunciationInput(MaterialInputAction::replace,session->noteId,session->query,session->noteIds,0,true,session,true);
    };
    if(session->action==MaterialInputAction::replace&&!session->wheelMode)
    {
        picker->onInputEdited=[safe,session](const juce::String& text)
        {
            if(!safe||safe->closingUI||safe->materialInputSession!=session||session->resolving)return;
            ++session->previewSerial;session->contextState.clear();session->previewKey.clear();
            if(session->picker)safe->stopSourcePreview(session->picker.getComponent());
            if(session->ready&&!session->hasPendingQuery){session->busyStartedMs=juce::Time::getMillisecondCounterHiRes();session->lookupCompletedMs=0;}
            session->pendingQuery=text;session->hasPendingQuery=true;safe->pollMaterialPronunciationInput(session);
        };
        picker->onQueryChanged=[safe,session](const juce::String& text)
        {
            if(!safe||safe->closingUI||safe->materialInputSession!=session||session->resolving)return;
            if(!session->ready&&session->active&&!session->timedOut&&session->lookupError.isEmpty())
            {
                session->pendingQuery=text;session->hasPendingQuery=true;
                safe->pollMaterialPronunciationInput(session);return; // keep the inventory build; replay latest text at readiness
            }
            if(session->active&&text==session->lyrics[int(session->nextNote)]&&session->queryView.counts.queryStatus=="ok"
                &&!session->recommendations.empty()&&session->lookupError.isEmpty())
            {session->hasPendingQuery=false;session->lookupCompletedMs=juce::Time::getMillisecondCounterHiRes();safe->pollMaterialPronunciationInput(session);return;}
            session->hasPendingQuery=false;session->automaticRetryUsed=false;
            // An unchanged zero-result query is an explicit retry, not a no-op.
            safe->showMaterialPronunciationInput(MaterialInputAction::replace,session->noteId,text,session->noteIds,0,true,session);
        };
        picker->setSourceFocusChoices(pianoRoll.materialSourceFocusChoices(session->noteId),[safe,session](const juce::String& id)
        {
            if(!safe||safe->closingUI||safe->materialInputSession!=session||!session->active)return;
            safe->dismissMaterialPronunciationInput();safe->pianoRoll.focusMaterialSource(id);
            safe->showMaterialPronunciationInput(MaterialInputAction::replace,id);
        });
    }
    if(session->scoreSequence){juce::StringArray remaining;for(auto i=session->nextNote;i<session->noteIds.size();++i)remaining.add(session->lyrics[int(i)]);picker->setSequenceContext(remaining);}
    picker->setName(session->action==MaterialInputAction::replace?"Replace note material source":"Insert material pronunciation");
    auto* testPopupParent=materialPopupParentForTest.getComponent();
    // Keep the real CallOutBox inside MainComponent. A top-level asynchronous
    // CallOutBox can be visible yet lose mouse activation behind the editor
    // peer; then typing, cancel and choose all appear dead. Tests continue to
    // use their explicit peerless host.
    auto* popupParent=testPopupParent!=nullptr?testPopupParent:static_cast<juce::Component*>(this);
    const auto anchor=testPopupParent?testPopupParent->getLocalBounds().removeFromTop(24)
        :pianoViewport.getBounds().removeFromTop(24);
    juce::Component::SafePointer<PronunciationCandidateBox> pickerSafe(picker.get());session->picker=pickerSafe;
    // Logical display workArea already includes OS scale. Leave room for the
    // callout border/arrow on the actual monitor rather than assuming 1080p.
    picker->setSize(std::min(640,std::max(1,popupParent->getWidth()-48)),
        std::min(430,std::max(1,popupParent->getHeight()-64)));
    auto& callout=juce::CallOutBox::launchAsynchronously(std::move(picker),anchor,popupParent);*box=&callout;materialPronunciationPopup=&callout;materialPronunciationObserved=&callout;callout.addComponentListener(this);
    juce::MessageManager::callAsync([safe,weak=std::weak_ptr(session),pickerSafe]{
        if(auto current=weak.lock();safe&&current&&current->active&&safe->materialViewCurrent(current)&&pickerSafe&&pickerSafe->isShowing())
            pickerSafe->queryEditor().grabKeyboardFocus();
    });
}
// Opt-in timing/state trace (HACHI_MATERIAL_TRACE=<file>). Read-only: it only
// appends, never changes behaviour, so a real run can be diagnosed without
// guessing which of scan / parse / match / commit / analysis / repaint is slow.
static void materialTrace(const juce::String& line)
{
    const auto path=juce::SystemStats::getEnvironmentVariable("HACHI_MATERIAL_TRACE",{});
    if(path.isNotEmpty())juce::File(path).appendText(juce::String(juce::Time::getMillisecondCounterHiRes(),3)+" "+line+"\n");
}
juce::var MainComponent::liveMaterialChoice(const juce::String& action,const juce::var& args,juce::String& error)
{
    auto result=juce::var(new juce::DynamicObject());auto* out=result.getDynamicObject();
    const auto session=materialInputSession;
    if(action=="open")
    {
        if(!session||!session->liveQuery||session->noteIds.size()!=1||!materialViewCurrent(session)){error="Picker did not open";return {};}
        livePickerDocument=session->openedDocument;
        livePickerSerial=session->serial;livePickerToken=juce::Uuid().toString();livePickerResult.clear();livePickerError.clear();
    }
    else if(livePickerDocument!=project.documentIdentity()||livePickerToken.isEmpty()||livePickerToken!=args["picker_id"].toString())
    {error="STALE_PICKER";return {};}
    out->setProperty("picker_id",livePickerToken);out->setProperty("revision",juce::int64(project.revisionNumber()));
    if(!session||session->serial!=livePickerSerial||!session->active)
    {
        if(action!="list"){error="STALE_PICKER: "+livePickerResult+" "+livePickerError;return {};}
        out->setProperty("state",livePickerResult.isEmpty()?juce::String("closed"):livePickerResult);
        out->setProperty("error",livePickerError);return result;
    }
    out->setProperty("note_id",session->noteId);out->setProperty("query",session->query);
    out->setProperty("state",session->resolving?"applying":session->lookupError.isNotEmpty()?"failed":
        session->ready&&!session->hasPendingQuery?"ready":"loading");
    if(action=="open")return result;
    if(action=="close"&&!session->resolving){finishMaterialPronunciationInput(false);out->setProperty("state","closed");return result;}
    if(!session->resolving&&(!materialViewCurrent(session)||session->expectedRevision!=project.revisionNumber())){
        error="STALE_PICKER: focus or document contents changed; close and reopen";return {};
    }
    if(session->resolving||!session->ready||session->hasPendingQuery||session->lookupError.isNotEmpty())
    {
        if(action!="list")error="PICKER_NOT_READY";
        out->setProperty("error",session->lookupError);return result;
    }
    const auto& rows=session->recommendations;
    const auto token=[&](const MaterialPronunciationCandidate& c){
        auto key=livePickerToken+"\n"+MaterialPronunciationCandidate::pitchKey(c)+"\n"+c.audioId+"\n"+c.regionId+"\n"+c.alias
            +"\n"+c.audio.getFullPathName()+"\n"+juce::String(c.startSeconds,12)+"\n"+juce::String(c.endSeconds,12);
        return juce::SHA256(key.toRawUTF8(),key.getNumBytesAsUTF8()).toHexString();
    };
    if(action=="list")
    {
        out->setProperty("context_state",session->contextState);out->setProperty("context_error",session->contextError);
        out->setProperty("context_candidate_id",session->contextCandidate);
        if(session->contextState=="ready"&&session->expectedRevision==project.revisionNumber())out->setProperty("context_wav",session->contextWave.getFullPathName());
        const int offset=std::clamp(int(args["offset"]),0,int(rows.size()));
        const int end=std::min(int(rows.size()),offset+std::clamp(int(args.getProperty("limit",16)),1,64));
        juce::Array<juce::var> items;
        for(int i=offset;i<end;++i)
        {
            const auto& c=rows[std::size_t(i)];auto item=juce::var(new juce::DynamicObject());auto* o=item.getDynamicObject();
            o->setProperty("candidate_id",token(c));o->setProperty("audio_id",c.audioId);o->setProperty("region_id",c.regionId);
            o->setProperty("alias",c.alias);o->setProperty("recording",c.audio.getFileName());
            o->setProperty("source_start",c.startSeconds);o->setProperty("source_end",c.endSeconds);
            if(c.sourceElasticSeconds)o->setProperty("source_elastic_seconds",*c.sourceElasticSeconds);
            if(c.targetElasticSeconds)o->setProperty("target_elastic_seconds",*c.targetElasticSeconds);
            if(c.annotatedPitchSemitones)o->setProperty("annotated_pitch_semitones",*c.annotatedPitchSemitones);
            items.add(item);
        }
        out->setProperty("candidates",items);out->setProperty("total",int(rows.size()));
        out->setProperty("next_offset",end<int(rows.size())?juce::var(end):juce::var());return result;
    }
    if(session->expectedRevision!=project.revisionNumber()){error="STALE_REVISION: reopen picker";return {};}
    if(pianoRoll.selectedNoteIds()!=session->noteIds){error="STALE_SELECTION: reopen picker";return {};}
    const auto matches=[&](const auto& c){return token(c)==args["candidate_id"].toString();};
    const auto found=std::find_if(rows.begin(),rows.end(),matches);
    if(found==rows.end()||std::any_of(std::next(found),rows.end(),matches)){error="STALE_CANDIDATE: missing or ambiguous recording";return {};}
    const auto candidate=*found;
    if(action=="audition"&&session->liveQuery)
    {
        const auto entries=session->candidateEntries(candidate,error);
        if(entries.size()!=1){error="STALE_CANDIDATE";return {};}
        if(!startSourcePreview(this,entries.front().audio,entries.front().row.regionStartSeconds,entries.front().row.regionEndSeconds))
        {error="Source preview unavailable";return {};}
        out->setProperty("state","preview_started");
    }
    else if(action=="context")
    {
        stopSourcePreview(this);session->contextCandidate=token(candidate);
        chooseMaterialPronunciation(session,candidate,true);
        out->setProperty("context_state",session->contextState);out->setProperty("committed",false);
    }
    else if(action=="choose")
    {
        stopSourcePreview(this);
        chooseMaterialPronunciation(session,candidate);
        if(!session->resolving){error="Material choice not accepted; refresh the picker";return {};}
        out->setProperty("state","applying");
    }
    else error="Picker unavailable or invalid action";
    return result;
}

void MainComponent::chooseMaterialPronunciation(const std::shared_ptr<MaterialInputSession>& session,const MaterialPronunciationCandidate& candidate,bool contextOnly)
{
    materialTrace("click noteCount="+juce::String(int(candidate.regionIds.size()))+" source="+candidate.audio.getFileName()+" alias="+candidate.alias);
    // Every rejection is stated to the user. A silent return here is exactly the
    // "the listing is visible but clicking does nothing" defect.
    if(!session||materialInputSession!=session||!session->active)
    {
        materialTrace("click ignored: stale or inactive session (current="+juce::String(materialInputSession==session?1:0)
            +" active="+juce::String(session&&session->active?1:0)+")");
        showStatusText(strings.text("material.selectionStale"),8000);
        return;
    }
    // The listing the user is looking at was already resolved and shown. A later
    // background re-query must not make a visible row unclickable: only a
    // genuinely unavailable listing (error or still resolving) refuses, and the
    // commit path re-resolves with full SHA checks anyway.
    if(!materialViewCurrent(session)){finishMaterialPronunciationInput(false,strings.text("material.selectionStale"));return;}
    if(session->resolving){materialTrace("click refused: previous choice still resolving");showStatusText(strings.text("material.selectionBusy"),6000);return;}
    // Do not refuse on a coarse revision difference: an unrelated background write
    // (analysis result, cache bookkeeping) bumps the revision while leaving this
    // note's source binding untouched. Only a real binding change may refuse, and
    // that is checked below against materialBindingKey.
    juce::String identityError;auto picked=session->candidateEntries(candidate,identityError);
    if(identityError.isNotEmpty()){materialTrace("click identity error="+identityError);finishMaterialPronunciationInput(false,identityError);return;}
    if(picked.empty())
    {
        materialTrace("click resolved zero entries for the shown row");
        // The exact row this listing showed is gone from the current resolution
        // (e.g. the manifest changed). Say so and keep the picker usable.
        showStatusText(strings.text("material.selectionStale"),6000);
        if(session->picker)session->picker->setLookupStatus(strings.text("material.selectionStale"));
        return;
    }
    const auto request=++session->previewSerial;
    const auto key="context:"+candidate.audio.getFullPathName()+"|"+candidate.audioId+"|"+candidate.regionId+"|"+candidate.alias;
    const bool stopping=contextOnly&&session->previewKey==key&&(session->contextState=="rendering"||
        (sourcePreviewActive&&session->picker&&sourcePreviewOwner==session->picker.getComponent()));
    if(session->picker)stopSourcePreview(session->picker.getComponent());
    session->contextState.clear();session->contextError.clear();session->contextWave=juce::File{};session->previewKey.clear();
    if(stopping){session->contextState="cancelled";if(session->picker)session->picker->setLookupStatus(materialPickerStatusText(session));return;}
    if(contextOnly)
    {
        if(session->noteIds.size()!=1||picked.size()!=1||!session->recommendationIndex||!session->recommendationIndex->pitchDurationOnly)
        {session->contextState="failed";session->contextError=strings.text("material.previewUnavailable");showStatusText(session->contextError,4000);return;}
        session->previewKey=key;session->contextState="rendering";
        if(session->picker)session->picker->setLookupStatus(strings.text("material.contextPreparing"));
    }
    if(picked.empty()||(session->action==MaterialInputAction::replace&&session->chosenEntries.size()+picked.size()>session->noteIds.size()))
    {materialTrace("click row/selection mismatch: picked="+juce::String(int(picked.size()))+" chosen="+juce::String(int(session->chosenEntries.size()))+" notes="+juce::String(int(session->noteIds.size())));finishMaterialPronunciationInput(false,"The requested source rows no longer match the remaining selected notes");return;}
    auto all=session->chosenEntries;all.insert(all.end(),picked.begin(),picked.end());session->resolving=!contextOnly;
    session->commitStartedMs=juce::Time::getMillisecondCounterHiRes();
    if(!contextOnly&&session->picker)session->picker->setLookupStatus(strings.text("material.applyingWithBridges"));
    if(!contextOnly)showStatusText(strings.text("material.applyingWithBridges"),60000);
    const bool final=session->action==MaterialInputAction::insert||all.size()==session->noteIds.size();const auto executor=ownedAnnotationExecutor();juce::Component::SafePointer<MainComponent> safe(this);
    auto* model=&project;const auto inventoryCache=materialPickerInventoryCache;const auto expectedRevision=session->expectedRevision;
    const auto revision=project.revisionNumber(),document=project.documentIdentity();
    auto preview=contextOnly?std::make_shared<ProjectModel>():nullptr;
    if(preview){preview->resetDocument(project.snapshot());model=preview.get();}
    executor([safe,session,model,inventoryCache,expectedRevision,all=std::move(all),final,request,preview,revision,document,
              indexSnapshot=session->recommendationIndex,noteIds=session->noteIds,bindings=session->bindingKeys,config=session->registeredBatch->config]()mutable
    {
        if(preview&&(!session->active||session->previewSerial.load()!=request))return;
        std::vector<MaterialPronunciationCatalog::Entry> current,nextEntries;std::vector<ProjectModel::MaterialSourceChoice> choices;std::vector<MaterialPronunciationCatalog::Sequence> nextSequences;
        std::vector<MaterialPronunciationCandidate> nextRecommendations;MaterialInputSession::QueryView nextQueryView;juce::String error;bool valid=true;
        const bool manual=session->action==MaterialInputAction::replace&&indexSnapshot&&indexSnapshot->pitchDurationOnly;
        auto selectedBatch=std::make_shared<RegisteredAnalysisBatch>();selectedBatch->config=config;
        ProjectModel::MaterialSourceReplacementReport appliedReport;juce::StringArray cacheWarnings;
        if(manual&&!final)current=all;
        else if(manual)
        {
            materialTrace("manual hydrate begin");
            // Selecting a recording consumes stored acoustic facts; it is not a
            // request to analyse it with the currently installed detector weights.
            // An empty signature is the Index/cache codec's existing explicit
            // stored-facts mode: source SHA, payload SHA and schema/epoch still
            // validate, without claiming current-model-byte equivalence. Hashing
            // all GAME/FCPE weights here cost ~8 seconds on EVERY click, before any
            // useful source work. If genuine analysis is needed, scheduleAnalysis
            // computes the current signature on its own batch after the swap.
            NativeAutoMaterialIndex::Options options;options.pitchDurationOnly=true;options.skipDecisionGraph=true;
            options.registeredGameModel=selectedBatch->config.gameModel;
            options.registeredAnalysisSignature.clear();
            materialTrace("manual using stored source facts; detector model hashing deferred to analysis");
            const auto& prepared=*indexSnapshot;std::map<std::size_t,NativeAutoMaterialIndex::HydratedSource> hydrated;
            for(std::size_t i=0;valid&&i<all.size();++i)
            {
                if(!session->active){valid=false;error="Manual replacement cancelled";break;}
                const auto& wanted=all[i];const auto at=std::find_if(prepared.catalogue.entries.begin(),prepared.catalogue.entries.end(),[&](const auto& e){return e.audio==wanted.audio&&e.manifest==wanted.manifest&&e.audioId==wanted.audioId&&e.regionId==wanted.regionId&&e.alias==wanted.alias;});
                if(at==prepared.catalogue.entries.end()){valid=false;error="Selected source tuple is absent from the retained inventory";break;}
                const auto index=std::size_t(at-prepared.catalogue.entries.begin());auto hit=hydrated.find(index);
                if(hit==hydrated.end())
                {
                    NativeAutoMaterialIndex::HydratedSource value;
                    if(!NativeAutoMaterialIndex::hydrateSelectedSource(prepared,index,options,value,error,[session]{return !session->active.load();})){valid=false;break;}
                    if(inventoryCache){++inventoryCache->selectedHydrations;if(value.registeredFacts)++inventoryCache->registeredHits;else ++inventoryCache->cacheMisses;}
                    hit=hydrated.emplace(index,std::move(value)).first;
                }
                const auto& h=hit->second;ProjectModel::MaterialSourceChoice c;c.noteId=noteIds[i];c.audio=h.entry.audio;c.completeRows=h.completeRows;
                c.audioId=h.entry.audioId;c.regionId=h.entry.regionId;c.alias=h.entry.alias;c.useSourceTiming=true;c.manifest=h.entry.manifest;c.observedManifestSHA256=h.observedManifestSHA256;
                c.manualIndependentReplacement=true;c.registeredFacts=h.registeredFacts;c.registeredFactsSourceSHA256=h.sourceSHA256;
                // The artist picked a different recording: score keeps the macro
                // trend, the new recording supplies the detail.
                c.followNewSourcePitch=true;
                c.manualCancelled=[weak=std::weak_ptr<MaterialInputSession>(session)]{const auto s=weak.lock();return !s||!s->active.load();};
                if(!h.registeredFacts)cacheWarnings.addIfNotAlreadyThere("Selected source registered cache "+h.cacheStatus+": "+h.cacheWarning);
                choices.push_back(std::move(c));current.push_back(h.entry);
            }
        if(valid&&session->active)
        {
            // Use the revision that is current at commit time. The picker's stored
            // expectedRevision is stale the moment any background analysis result
            // posts a change, and the manual transaction refuses on any difference
            // — which made replacement fail whenever the score had been touched
            // since the panel opened. The notes' own source bindings are what must
            // still match, and the model applies the swap atomically.
            materialTrace("hydrate done choices="+juce::String(int(choices.size())));
            for(const auto& choice:choices)materialTrace("commit requested note="+choice.noteId
                +" audio="+choice.audioId+" region="+choice.regionId+" file="+choice.audio.getFullPathName());
            const auto checkedRevision=model->revisionNumber();const auto live=model->snapshot();
            // A context preview is a detached model with its own document identity.
            if(!preview&&model->documentIdentity()!=session->openedDocument){valid=false;error="Document changed; reopen the picker";}
            if(!preview&&session->liveQuery&&checkedRevision!=expectedRevision){valid=false;error="STALE_REVISION: reopen the picker";}
            for(auto& choice:choices)
            {
                if(!bindings.contains(choice.noteId)||materialBindingKey(live,choice.noteId)!=bindings.at(choice.noteId))
                {valid=false;error="Source changed; reopen the picker";break;}
                for(const auto& t:live.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==choice.noteId&&n.pitchUserAuthored)
                    choice.followNewSourcePitch=false;
            }
            if(valid&&session->active&&(!preview||session->previewSerial.load()==request))appliedReport=model->replaceNotesMaterialSources(choices,checkedRevision,error);
            else appliedReport.rejected=true;
            materialTrace("model commit returned rejected="+juce::String(appliedReport.rejected?1:0)
                +" changed="+juce::String(appliedReport.changed?1:0)+" error="+error);
            valid=!appliedReport.rejected;
            // Report a refused commit to the user instead of finishing quietly:
            // the picker used to close with no visible result, which reads as
            // "selecting did nothing".
            if(!valid&&error.isEmpty())error="The selected source could not be committed";
            // A commit that neither rejected nor changed is NOT a success. With a
            // single middle note of a continuous same-owner phrase the writer can
            // legitimately decline to restructure the phrase; closing the picker
            // as if it worked is exactly the "click does nothing" report.
            if(valid&&!appliedReport.changed)
            {
                valid=false;
                error=appliedReport.diagnostics.isEmpty()
                    ? juce::String("No source was changed: the selected recording could not replace this note inside its continuous source owner.")
                    : juce::String("No source was changed: "+appliedReport.diagnostics.getReference(0));
                materialTrace("manual commit changed=false diagnostics="+appliedReport.diagnostics.joinIntoString(" | "));
            }
        }
        }
        else
        {
        MaterialPronunciationCatalog::ResolutionSession resolution([session]{return !session->active.load();});
        for(std::size_t i=0;i<all.size();++i)
        {
            if(!session->active){valid=false;break;}MaterialPronunciationCatalog::Entry entry;MaterialPronunciationCatalog::SharedRows rows;
            // A single trusted resolution session parses each manifest/variant
            // once and final-SHA checks it; no per-row 50MB parse/encode/clone.
            if(!resolution.resolve(all[i],entry,error,&rows)){valid=false;break;}
            if(session->action==MaterialInputAction::replace)
            {
                const auto proof=session->sustainEvidence.find(std::make_tuple(entry.audio.getFullPathName(),entry.audioId,entry.regionId));
                // New source timing and preservation of the complete authored
                // host target are separate explicit policies. Automatic producers
                // leave preserveAuthoredTarget false for their own pitch modes.
                choices.push_back({session->noteIds[i],entry.audio,rows,entry.audioId,entry.regionId,entry.alias,true,
                    proof==session->sustainEvidence.end()?std::optional<NativeSustainEvidence>{}:std::optional<NativeSustainEvidence>{proof->second}});
                auto& choice=choices.back();
                // The artist picked a different recording for this note: the score
                // keeps the macro trend, the new recording supplies the detail.
                choice.followNewSourcePitch=true;choice.manifest=entry.manifest;
                for(const auto& [path,sha]:session->observedManifestSHAs)if(juce::File(path)==entry.manifest){choice.observedManifestSHA256=sha;break;}
            }
            else choices.push_back({{},entry.audio,rows,entry.audioId,entry.regionId,entry.alias});
            current.push_back(std::move(entry));
        }
        if(valid)valid=resolution.finish(error);
        }
        if(preview)
        {
            const auto cancelled=[session,request]{return !session->active.load()||session->previewSerial.load()!=request;};
            juce::File wav;
            try
            {
                if(valid&&!cancelled())for(const auto& ticket:preview->pendingMaterialSourceAnalyses())
                {
                    if(ticket.noteId!=noteIds.front())continue;
                    auto facts=backend::AnalysisService::analyse(ticket.sourceFile,selectedBatch->config,error,{});
                    if(error.isNotEmpty()||!preview->completeMaterialSourceAnalysis(ticket,facts.sourcePitchNotes.empty()?facts.notes:facts.sourcePitchNotes,error))
                    {valid=false;break;}
                }
                if(valid&&!cancelled())
                {
                    auto phrase=preview->snapshot();juce::String lane;double start=0.,end=0.;
                    for(const auto& t:phrase.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==noteIds.front())
                    {lane=t.id;start=std::max(0.,c.startSeconds+n.startSeconds-.65);end=c.startSeconds+n.startSeconds+n.durationSeconds+.65;}
                    std::erase_if(phrase.tracks,[&](const auto& t){return t.id!=lane;});
                    std::erase_if(phrase.nativeVirtualGroups,[&](const auto& g){return g.trackId!=lane;});
                    valid=phrase.tracks.size()==1&&end-start<=30.&&collection::renderRange(phrase,lane,start,end,wav,error,cancelled);
                }
            }catch(...){valid=false;error="Phrase preview failed";}
            juce::MessageManager::callAsync([safe,session,document,revision,request,wav,valid,error]{
                if(!safe||safe->closingUI||!session->active||safe->materialInputSession!=session||session->previewSerial.load()!=request)return;
                const bool current=safe->materialViewCurrent(session)&&safe->project.documentIdentity()==document&&safe->project.revisionNumber()==revision;
                const bool ready=current&&valid&&wav.existsAsFile();session->contextState=ready?"ready":"failed";
                session->contextError=ready?juce::String{}:!current?safe->strings.text("material.selectionStale"):error.isNotEmpty()?error:safe->strings.text("material.previewUnavailable");
                if(ready)session->contextWave=wav;
                if(session->picker)session->picker->setLookupStatus(ready?safe->materialPickerStatusText(session):session->contextError);
                if(ready&&!session->liveQuery&&session->picker)safe->startSourcePreview(session->picker.getComponent(),wav,0.,-1.);
            });return;
        }
        if(valid&&!final&&session->scoreSequence)
            session->choicesForPosition(current.size(),nextEntries,nextSequences,nextRecommendations,&nextQueryView);
        juce::MessageManager::callAsync([safe,session,current=std::move(current),choices=std::move(choices),nextSequences=std::move(nextSequences),
            nextEntries=std::move(nextEntries),nextRecommendations=std::move(nextRecommendations),nextQueryView=std::move(nextQueryView),selectedBatch,inventoryCache,cacheWarnings=std::move(cacheWarnings),appliedReport=std::move(appliedReport),manual,error,valid,final]()mutable
        {
            if(!safe||safe->closingUI||!session->active||safe->materialInputSession!=session)
            {
                // The picker went away mid-commit. Clear the latch so a still-live
                // session can never stay stuck on "processing" with no result.
                if(session)session->resolving=false;
                return;
            }
            if(safe->project.documentIdentity()!=session->openedDocument){session->resolving=false;safe->finishMaterialPronunciationInput(false,safe->strings.text("material.selectionStale"));return;}
            // A confirmed final replacement can already be committed on the worker.
            // Keep its analysis tickets, but don't redirect the user's new view.
            if(!safe->materialViewCurrent(session)&&(!final||session->action==MaterialInputAction::insert)){
                session->resolving=false;safe->finishMaterialPronunciationInput(false);return;
            }
            if(!valid){session->resolving=false;safe->finishMaterialPronunciationInput(false,error);safe->scheduleNativeTrimSourceAnalysis(safe->project.snapshot());return;}
            juce::String failure;
            if(session->action==MaterialInputAction::insert)
            {
                const auto& c=choices.front();const auto clip=safe->project.addMaterialPronunciations(c.audio,*c.completeRows,{c.regionId},session->atSeconds,session->trackId,failure,c.alias);
                if(clip.isEmpty()){safe->finishMaterialPronunciationInput(false,failure);return;}safe->scheduleAnalysis(c.audio,clip);safe->focusClip(clip);safe->finishMaterialPronunciationInput(true);return;
            }
            const auto data=safe->project.snapshot();
            if(manual&&final)for(const auto& choice:choices)
            {
                bool bound=false;
                for(const auto& track:data.tracks)for(const auto& parent:track.clips)for(const auto& note:parent.notes)
                    if(note.id==choice.noteId&&note.materialAudioId==choice.audioId&&note.materialRegionId==choice.regionId)
                    {
                        const auto* owner=exactMaterialOwner(parent,&note);
                        bound=owner&&owner->sourceFile==choice.audio;
                    }
                if(!bound)
                {
                    session->resolving=false;
                    safe->finishMaterialPronunciationInput(false,safe->strings.text("material.selectionStale")+"\n"+choice.audio.getFileName());
                    return;
                }
            }
            // Only the ACTUAL binding of the notes being replaced can invalidate a
            // choice. A coarse revision comparison also fired for unrelated writes
            // (a background analysis result posting a change message), which made
            // every click in an open picker refuse with "binding changed" — the
            // reason source replacement appeared to never work at all.
            if(!(manual&&final)&&std::any_of(session->bindingKeys.begin(),session->bindingKeys.end(),[&](const auto& binding){return materialBindingKey(data,binding.first)!=binding.second;}))
            {session->resolving=false;safe->finishMaterialPronunciationInput(false,"The score/source binding changed while choosing. No source was changed; reopen the picker.");return;}
            if(!final)
            {
                session->chosenEntries=std::move(current);session->nextNote=session->chosenEntries.size();session->noteId=session->noteIds[session->nextNote];session->bindingKey=session->bindingKeys.at(session->noteId);session->query=session->lyrics[int(session->nextNote)];
                session->entries=std::move(nextEntries);session->sequences=std::move(nextSequences);session->recommendations=std::move(nextRecommendations);session->queryView=std::move(nextQueryView);
                // Preserve the new remaining-note query instead of the completed
                // picker's previous text when recreating this SAME picker type.
                safe->presentMaterialPronunciationInput(session);session->resolving=false;return;
            }
            ProjectModel::MaterialSourceReplacementReport report;
            if(manual)report=std::move(appliedReport);
            else if(session->scoreSequence)report=safe->project.replaceNotesMaterialSources(choices,safe->project.revisionNumber(),failure);
            else
            {
                const auto& c=choices.front();report=safe->project.replaceNoteMaterialSource(c.noteId,c.audio,*c.completeRows,c.audioId,c.regionId,c.alias,failure,true,true,c.followNewSourcePitch);
            }
            materialTrace("commit done rejected="+juce::String(report.rejected?1:0)+" changed="+juce::String(report.changed?1:0)
                +" pending="+juce::String(report.pendingAnalysis?1:0)+" tickets="+juce::String(int(report.tickets.size())));
            {   // State of the replaced note AFTER the write: this is what the pitch
                // line is drawn from, so a stale contour here explains a stale line.
                const auto after=safe->project.snapshot();
                for(const auto& t:after.tracks)for(const auto& clip:t.clips)for(const auto& n:clip.notes)
                    if(std::find(session->noteIds.begin(),session->noteIds.end(),n.id)!=session->noteIds.end())
                        materialTrace("note "+n.label+" id="+n.id+" contourPts="+juce::String(int(n.contour.size()))
                            +" ctrlPts="+juce::String(int(n.pitchControlPoints.size()))+" handles="+juce::String(n.nativePitchHandlesPlaced?1:0)
                            +" srcTrend="+juce::String(n.nativeSourceTrendTranspose?1:0)+" srcCentre="+juce::String(n.sourceMidiCenter,4)
                            +" measured="+juce::String(n.sourcePitchMeasured?1:0)+" audio="+n.materialAudioId);
            }
            if(report.rejected){session->resolving=false;safe->finishMaterialPronunciationInput(false,failure);return;}
            const auto registeredBatch=manual?selectedBatch:safe->makeRegisteredAnalysisBatch();
            if(!cacheWarnings.isEmpty())safe->showStatusText(safe->strings.text(report.pendingAnalysis?"material.selectedCacheAnalysis":"material.selectedCacheReuse").replace("{details}",cacheWarnings.joinIntoString("; ")),10000);
            materialTrace("scheduling tickets="+juce::String(int(report.tickets.size()))+" pendingAnalysis="+juce::String(report.pendingAnalysis?1:0));
            if(!report.tickets.empty())for(const auto& ticket:report.tickets){if(inventoryCache)++inventoryCache->selectedAnalysisRequests;safe->scheduleAnalysis(ticket.sourceFile,{},ticket,true,registeredBatch);}
            else if(report.pendingAnalysis){if(inventoryCache)++inventoryCache->selectedAnalysisRequests;safe->scheduleAnalysis(report.ticket.sourceFile,{},report.ticket,true,registeredBatch);}
            if(!session->wheelMode&&!session->liveQuery&&safe->materialViewCurrent(session)){
                safe->focusNote(session->aliasNoteId.isNotEmpty()?session->aliasNoteId:session->noteIds.front());
                safe->pianoRoll.setSelectedNoteIds(session->noteIds);
            }
            // The Model transaction broadcasts the change to both the audio engine
            // and piano roll. Do not force a second whole-project sync here.
            safe->finishMaterialPronunciationInput(true,{},report.changed?MaterialInputCompletion::sourceCommitted:MaterialInputCompletion::uiDismissal);
            safe->scheduleNativeTrimSourceAnalysis(safe->project.snapshot());
        });
    });
}

void MainComponent::showMaterialPronunciationInput(MaterialInputAction action,const juce::String& noteId,const juce::String& initialQuery,const std::vector<juce::String>& sequenceNoteIds,int cycleSteps,bool explicitQuery,std::shared_ptr<MaterialInputSession> previousQuery,bool browseAll,bool liveQuery)
{
    if(closingUI)return;
    if(previousQuery&&!materialViewCurrent(previousQuery))return;
    if(sourceEditActive)
    {
        // Source-edit mode takes over the piano roll; silently ignoring the
        // request made "replace material" look broken.
        showStatusText(strings.text("material.leaveSourceEdit"),8000);
        return;
    }
    dismissMaterialPronunciationInput();
    auto session=std::make_shared<MaterialInputSession>();session->action=action;session->noteId=noteId;session->query=initialQuery;session->wheelMode=cycleSteps!=0;session->wheelSteps=cycleSteps;
    session->liveQuery=liveQuery;session->browseAll=browseAll;session->automaticRetryUsed=previousQuery&&previousQuery->automaticRetryUsed;
    if(previousQuery&&!previousQuery->ready&&!previousQuery->timedOut&&previousQuery->lookupError.isEmpty())session->busyStartedMs=previousQuery->busyStartedMs;
    session->registeredBatch=makeRegisteredAnalysisBatch(); // current UI config snapshot; worker reuses a verified signature batch
    session->openedDocument=project.documentIdentity();
    session->openedTrack=selectedTrackId;session->openedClip=selectedClipId;session->openedNote=selectedNoteId;
    session->openedSelection=pianoRoll.selectedNoteIds();
    session->serial=++materialInputSerial;session->atSeconds=audio.position();session->trackId=selectedTrackId;
    session->aliasNoteId=action==MaterialInputAction::replace?noteId:selectedNoteId;
    session->aliasSuspended=pianoRoll.suspendInlineAliasInput(session->aliasNoteId);materialInputSession=session;
    const auto snapshotRevision=project.revisionNumber();auto data=project.snapshot();
    if(project.revisionNumber()!=snapshotRevision){finishMaterialPronunciationInput(false,"The score changed while opening the material picker");return;}
    if(action==MaterialInputAction::replace)
    {
        session->bindingKey=materialBindingKey(data,noteId);
        const TrackData* owner=nullptr;
        for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==noteId)owner=&t;
        if(!owner||session->bindingKey.isEmpty()){finishMaterialPronunciationInput(false,"The requested note/source identity is missing or ambiguous.");return;}
        if(!trackShowsAllNativeRegions(*owner)||owner->pitchAlgorithm==PitchAlgorithm::utau)
        {finishMaterialPronunciationInput(false,"This renderer has no explicit physical-recording adapter. Its engine and voicebank were left unchanged.");return;}
        session->trackId=owner->id;
        session->rendererName = pitchAlgorithmName(owner->pitchAlgorithm);
        session->noteIds=sequenceNoteIds.empty()?std::vector<juce::String>{noteId}:sequenceNoteIds;
        std::map<juce::String,std::pair<double,const NoteData*>> selected;
        for(const auto& parent:owner->clips)for(const auto& note:parent.notes)
            if(std::find(session->noteIds.begin(),session->noteIds.end(),note.id)!=session->noteIds.end())
            {if(selected.count(note.id)){finishMaterialPronunciationInput(false,"Ambiguous selected score-note identity");return;}selected.emplace(note.id,std::pair{parent.startSeconds+note.startSeconds,&note});}
        if(selected.size()!=session->noteIds.size()){finishMaterialPronunciationInput(false,"The selected source replacements do not belong to the same native track");return;}
        std::stable_sort(session->noteIds.begin(),session->noteIds.end(),[&](const auto& a,const auto& b){return selected.at(a).first!=selected.at(b).first?selected.at(a).first<selected.at(b).first:a<b;});
        session->scoreSequence=true;
        for(const auto& id:session->noteIds)
        {
            const auto* note=selected.at(id).second;const ClipData* parent=nullptr;for(const auto& c:owner->clips)if(std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==id;}))parent=&c;
            const auto* source=parent?exactMaterialOwner(*parent,note):nullptr;
            if(!source){finishMaterialPronunciationInput(false,"Selected score note has no exact source owner");return;}
            const bool score=note->nativeScoreMaterialAligned||source->sourceFile==juce::File{}||source->sourceFile.hasFileExtension("ust;ustx;mid;midi");session->scoreSequence&=score;
            // Display lyrics are author data, not a pronunciation identity. A
            // bound row's exact alias drives same-sound cycling even for a custom
            // lyric/phrase; manual requery changes only the query projection.
            auto pronunciation=note->materialAudioId.isNotEmpty()&&note->materialRegionId.isNotEmpty()&&note->materialBoundAlias.isNotEmpty()?note->materialBoundAlias:note->label;
            // A borrowed A body is only one component of an original UST BA.
            // Prefer the score word ONLY with its immutable imported baseline
            // and an explicit incoming typed route; never arbitrary display text.
            const auto word=note->label.trim();const auto original=juce::JSON::parse(note->ustBaseline).getProperty("Lyric",{}).toString();bool incoming=false;
            if(note->nativeScoreMaterialAligned&&original==word&&word.isNotEmpty()&&word!=pronunciation)
                for(const auto& g:data.nativeVirtualGroups)if(g.enabled&&g.trackId==owner->id)
                    for(std::size_t p=1;p<g.orderedNoteIds.size();++p)if(g.orderedNoteIds[p]==id)
                        for(const auto& parent:owner->clips)for(const auto& prior:parent.notes)if(prior.id==g.orderedNoteIds[p-1]&&prior.pronunciationKind==PronunciationKind::transition)incoming=true;
            if(incoming)pronunciation=word;
            session->lyrics.add(pronunciation);
            session->bindingKeys.emplace(id,materialBindingKey(data,id));
        }
        if(session->noteIds.size()>1&&!session->scoreSequence){finishMaterialPronunciationInput(false,"Multi-note material replacement requires score-backed or score-aligned native notes");return;}
        session->expectedRevision=project.revisionNumber();session->noteId=session->noteIds.front();session->bindingKey=session->bindingKeys.at(session->noteId);
        // Replacement recommendations are permanently scoped to the effective
        // note pronunciation, not a stale free-text query supplied by the UI.
        if(previousQuery)
        {
            if(previousQuery->expectedRevision!=session->expectedRevision||previousQuery->noteIds!=session->noteIds)
            {finishMaterialPronunciationInput(false,"The score changed while choosing material sources. Reopen the picker; no source was changed.");return;}
            session->lyrics=previousQuery->lyrics;session->chosenEntries=previousQuery->chosenEntries;
            session->nextNote=previousQuery->nextNote;session->noteId=session->noteIds[session->nextNote];
            session->bindingKey=session->bindingKeys.at(session->noteId);
        }
        if(explicitQuery&&!session->wheelMode)session->lyrics.set(int(session->nextNote),initialQuery.trim());
        session->query=session->lyrics[int(session->nextNote)];
    }
    auto roots = collectMaterialCatalogRoots(data); // shared with explicit automatic selection; worker checks filesystem
    session->cycleContextKey=materialCycleContextKey(data,noteId);
    session->diagnosticRootCount=int(roots.size());
    if(!session->wheelMode)presentMaterialPronunciationInput(session);
    else pollMaterialPronunciationInput(session);
    ++materialRecommendationBuildCount;session->diagnosticPhase=1;
    juce::Component::SafePointer<MainComponent> safe(this);
    const bool discoverProjectRoots=!materialCatalogRootsForTest.has_value();
    if(!materialPickerInventoryCache)materialPickerInventoryCache=std::make_shared<MaterialPickerInventoryCache>();
    const auto cache=materialPickerInventoryCache;
    const auto executor=ownedAnnotationExecutor();executor([safe,session,cache,data=std::move(data),roots=std::move(roots),discoverProjectRoots]()mutable
    {
        if(!session->active)return;session->diagnosticPhase=2;
        // Pronunciation drag/import has a physical owner, not necessarily a
        // voicebankDirectory or a registered library. Discover only the selected
        // bound owners' nearest authoritative manifest, on this owned worker.
        // This is operation-local Catalog scope, NEVER folder registration.
        std::map<juce::String,juce::File> projectManifestByDirectory;
        if(discoverProjectRoots)
            for(const auto& t:data.tracks)if(trackShowsAllNativeRegions(t))for(const auto& c:t.clips)
            {
                // Empty score owners also need the actual project's physical
                // material roots, not just the currently selected bound row.
                const auto add=[&](const ClipData& owner)
                {
                    if(owner.sourceFile==juce::File{}||owner.sourceFile.hasFileExtension("ust;ustx;mid;midi"))return;
                    const auto directory=owner.sourceFile.getParentDirectory().getFullPathName();auto observed=projectManifestByDirectory.find(directory);
                    if(observed==projectManifestByDirectory.end())observed=projectManifestByDirectory.emplace(directory,OttoMaterialIO::findManifest(owner.sourceFile)).first;
                    const auto manifest=observed->second;if(manifest==juce::File{})return;
                    const auto folder=manifest.getParentDirectory();
                    if(std::none_of(roots.begin(),roots.end(),[&](const auto& r){return r.folder==folder;}))
                        roots.push_back({folder,UtauMode::classic});
                };
                if(c.parts.empty())add(c);else for(const auto& p:c.parts)add(p);
            }
        session->diagnosticRootCount=int(roots.size());
        // The first replacement used to decode every large OTTO manifest
        // serially inside Catalog::index. With a 52 MB + 33 MB registered bank
        // that left the picker visibly at zero for ~13 seconds. Pre-decode the
        // immutable documents with a small bounded fan-out; Catalog::index then
        // reuses the exact same validated shared documents and does no second
        // parse. This is read-only and does not touch audio/model inference.
        {
            const auto preloadStart=juce::Time::getMillisecondCounterHiRes();
            std::vector<juce::File> manifests;
            for(const auto& root:roots)
            {
                const auto manifest=root.folder.getChildFile("otto.ini");
                if(manifest.existsAsFile())manifests.push_back(manifest);
            }
            prewarmMaterialManifestFiles(manifests);
            if(!session->active)return;
            materialTrace("catalog-prewarm roots="+juce::String(static_cast<int>(manifests.size()))
                +" ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-preloadStart,2));
        }
        std::map<juce::String,std::pair<juce::int64,juce::int64>> rootStamps;
        for(const auto& root:roots)for(const auto* name:{"otto.ini","oto.ini"})
        {const auto file=root.folder.getChildFile(name);rootStamps[file.getFullPathName()]={file.getSize(),file.getLastModificationTime().toMilliseconds()};}
        MaterialPronunciationCatalog::Result result;std::vector<MaterialPronunciationCandidate> recommendations;
        std::map<std::tuple<juce::String,juce::String,juce::String>,NativeSustainEvidence> sustainEvidence;
        std::vector<MaterialPronunciationCatalog::Sequence> sequences;
        std::shared_ptr<const NativeAutoMaterialIndex::Prepared> recommendationIndex;
        auto registeredBatch=session->registeredBatch;
        MaterialInputSession::QueryView queryView;
        std::vector<bool> bodyTargets;std::vector<MaterialInputSession::IncidentPhones> incidentPhones;
        std::map<juce::String,juce::String> observedManifestSHAs;native_auto_material::Options recommendationPolicy;
        if(session->action==MaterialInputAction::replace)
        {
            // A small score-only projection, not a deep copy of the track/media.
            // The SAME grammar/aliases, physical chains and typed eligibility as
            // automatic selection own this scope. Unknown targets remain empty.
            ProjectData query;TrackData track;
            for(const auto& t:data.tracks)if(t.id==session->trackId)
            {
                track.id=t.id;track.trackType=t.trackType;track.pitchAlgorithm=t.pitchAlgorithm;track.nativeNsfAudio=t.nativeNsfAudio;
                track.stretchAlgorithm=t.stretchAlgorithm;track.utauConsonantVelocity=t.utauConsonantVelocity;
                for(const auto& c:t.clips)
                {
                    ClipData clip;clip.id=c.id;clip.startSeconds=c.startSeconds;clip.durationSeconds=c.durationSeconds;
                    for(const auto& n:c.notes)if(std::find(session->noteIds.begin(),session->noteIds.end(),n.id)!=session->noteIds.end())
                    {auto target=n;target.clipPartId.clear();target.nativeScoreMaterialAligned=true;target.materialLocalOverride=false;
                     const auto position=std::find(session->noteIds.begin(),session->noteIds.end(),n.id)-session->noteIds.begin();
                     target.label=session->lyrics[int(position)];clip.notes.push_back(std::move(target));}
                    if(!clip.notes.empty())track.clips.push_back(std::move(clip));
                }
            }
            query.tracks.push_back(std::move(track));
            auto prepared=std::make_shared<NativeAutoMaterialIndex::Prepared>();NativeAutoMaterialIndex::Options options;
            options.policy.allOrNone=false;options.policy.topKPerPositionAndKind=0;options.useSourcePitchCompatibility=false;options.skipDecisionGraph=true;options.pitchDurationOnly=true;
            std::set<std::tuple<juce::String,juce::String,const void*>> knownReferences;
            for(const auto& t:data.tracks)for(const auto& c:t.clips)
            {
                const auto add=[&](const ClipData& source){if(source.nativeSourcePitchComplete&&!source.nativeSourcePitchPending&&!source.materialSourceAnalysisPending&&source.nativeSourcePitch&&source.materialSourceFingerprint.length()==64
                    &&knownReferences.emplace(source.sourceFile.getFullPathName(),source.materialSourceFingerprint,source.nativeSourcePitch.get()).second)
                    options.verifiedSourcePitch.push_back({source.sourceFile,source.materialSourceFingerprint,source.nativeSourcePitch});};
                if(c.parts.empty())add(c);else for(const auto& p:c.parts)add(p);
            }
            juce::String why;session->diagnosticIndexStartMs=juce::Time::getMillisecondCounterHiRes();session->diagnosticPhase=3;
            // Manual listing needs no detector-model IO or complete model SHA.
            // A fresh selected-only batch computes that signature in the choose worker.
            juce::MemoryOutputStream modelKey;
            modelKey.writeString(registeredBatch->config.gameModelDirectory.getFullPathName());modelKey.writeString(registeredBatch->config.fcpeModelPath.getFullPathName());
            modelKey.writeString(registeredBatch->config.gameModel);modelKey.writeInt(int(registeredBatch->config.inference));modelKey.writeInt(registeredBatch->config.deviceIndex);
            const auto configurationKey=juce::SHA256(modelKey.getMemoryBlock()).toHexString();
            options.registeredAnalysisSignature.clear();options.registeredGameModel=registeredBatch->config.gameModel;
            juce::MemoryOutputStream inventoryKey;
            inventoryKey.writeBool(options.pitchDurationOnly); // immutable source inventory is independent of target labels, track and note set
            inventoryKey.writeString(configurationKey);inventoryKey.writeString(options.registeredAnalysisSignature);inventoryKey.writeString(options.registeredGameModel);
            std::vector<juce::String> rootScope;for(const auto& root:roots)rootScope.push_back(root.folder.getFullPathName()+"|"+juce::String(int(root.otoMode))+"|"+juce::String(root.optionalIfMissing?1:0));
            std::sort(rootScope.begin(),rootScope.end());for(const auto& root:rootScope)inventoryKey.writeString(root);
            for(const auto& [path,stamp]:rootStamps){inventoryKey.writeString(path);inventoryKey.writeInt64(stamp.first);inventoryKey.writeInt64(stamp.second);}
            // Preserve source-proof invalidation on late analysis without using
            // author/query labels or geometry as an expensive inventory key.
            // Immutable shared-reference identity is cache invalidation ONLY,
            // never proof of current file bytes. Selected hydration hashes bytes.
            for(const auto& source:options.verifiedSourcePitch)
            {inventoryKey.writeString(source.sourceFile.getFullPathName());inventoryKey.writeString(source.expectedSHA256);inventoryKey.writeInt64(juce::int64(reinterpret_cast<std::uintptr_t>(source.reference.get())));}
            const auto key=juce::SHA256(inventoryKey.getMemoryBlock()).toHexString();bool indexed=false;
            if(why.isEmpty()&&cache->inventory&&cache->inventoryKey==key)
            {
                session->diagnosticPhase=4;const auto retargetStarted=juce::Time::getMillisecondCounterHiRes();
                indexed=NativeAutoMaterialIndex::retarget(*cache->inventory,query,session->trackId,{},options,*prepared,why,[session,cache]{return !session->active.load()||cache->stopping.load();});
                session->diagnosticRetargetMs=juce::Time::getMillisecondCounterHiRes()-retargetStarted;
                session->diagnosticRetargeted=indexed;if(indexed)++cache->reuses;
                if(!indexed&&!session->active)return;
                if(!indexed){session->diagnosticFinishReason="retarget rejected; fresh inventory required: "+why;why.clear();}
            }
            if(why.isEmpty()&&!indexed)
            {
                ++cache->builds;
                // A new text query must not throw away a still-running source
                // inventory. Main shutdown still cancels and joins this worker.
                session->diagnosticPhase=3;const auto inventoryStarted=juce::Time::getMillisecondCounterHiRes();
                indexed=NativeAutoMaterialIndex::prepare(query,session->trackId,{},roots,options,*prepared,why,[cache]{return cache->stopping.load();});
                session->diagnosticInventoryPrepareMs=juce::Time::getMillisecondCounterHiRes()-inventoryStarted;
                if(indexed){cache->inventory=prepared;cache->inventoryKey=key;++cache->token;}
            }
            session->diagnosticInventoryToken=cache->token;
            if(indexed)for(const auto& [path,bytes]:prepared->observedManifests)if(bytes==nullptr)
            {indexed=false;why="Missing immutable observed manifest bytes: "+path;cache->inventory.reset();cache->inventoryKey.clear();break;}
            if(indexed&&cache->manifestToken!=cache->token)
            {
                cache->observedManifestSHAs.clear();
                for(const auto& [path,bytes]:prepared->observedManifests)
                {
                    if(bytes==nullptr){indexed=false;why="Missing immutable observed manifest bytes: "+path;cache->inventory.reset();cache->inventoryKey.clear();break;}
                    const auto digest=prepared->observedManifestSHA256.find(path);
                    cache->observedManifestSHAs.emplace(path,digest!=prepared->observedManifestSHA256.end()?digest->second:juce::SHA256(*bytes).toHexString());
                }
                if(indexed)cache->manifestToken=cache->token;
            }
            session->diagnosticPitchDurationOnly=prepared->pitchDurationOnly;session->diagnosticListingHashes=int(prepared->registeredAnalysis.sourceFileHashes);session->diagnosticListingCacheLookups=int(prepared->registeredAnalysis.files);
            session->diagnosticListingClockApprovals=int(std::count_if(prepared->candidates.begin(),prepared->candidates.end(),[](const auto& c){return c.geometryVerified;}));
            session->diagnosticListingQualityWork=int(prepared->quality.measured+prepared->quality.unknown+prepared->quality.fullUV+prepared->quality.insufficient+prepared->quality.stretchRejected+prepared->quality.prefixRejected);
            session->diagnosticIndexEndMs=juce::Time::getMillisecondCounterHiRes();session->diagnosticCatalogEntries=int(prepared->catalogue.entries.size());session->diagnosticCandidates=int(prepared->candidates.size());session->diagnosticPhase=4;
            if(indexed)
            {
                if(prepared->pitchDurationOnly){bodyTargets.assign(session->noteIds.size(),false);incidentPhones.resize(session->noteIds.size());}
                else
                {
                using SourceKey=std::tuple<juce::String,juce::String,juce::String>;
                const auto audioKey=[](const juce::File& file)
                {
                    auto path=file.getFullPathName().replaceCharacter('\\','/');
#if JUCE_WINDOWS
                    path=path.toLowerCase();
#endif
                    return path;
                };
                std::map<SourceKey,std::size_t> exactFacts;std::map<juce::String,const NoteData*> actualNotes;
                std::map<juce::String,SourceKey> actualSources;
                for(std::size_t i=0;i<prepared->catalogue.entries.size();++i)
                {const auto& e=prepared->catalogue.entries[i];exactFacts.emplace(SourceKey{audioKey(e.audio),e.audioId,e.regionId},i);}
                for(const auto& t:data.tracks)if(t.id==session->trackId)for(const auto& c:t.clips)for(const auto& n:c.notes)
                {
                    const auto* source=exactMaterialOwner(c,&n);if(!source)continue;
                    actualNotes.emplace(n.id,&n);actualSources.emplace(n.id,SourceKey{audioKey(source->sourceFile),n.materialAudioId,n.materialRegionId});
                }
                const auto factFor=[&](const juce::String& id)->const NativeAutoMaterialIndex::EntryFacts*
                {const auto n=actualSources.find(id);if(n==actualSources.end())return nullptr;const auto f=exactFacts.find(n->second);return f==exactFacts.end()?nullptr:&prepared->facts[f->second];};
                const auto typedVC=[&](const juce::String& id)
                {const auto n=actualNotes.find(id);return n!=actualNotes.end()&&n->second->pronunciationKind==PronunciationKind::transition;};
                for(const auto& id:session->noteIds)
                {
                    const auto* current=factFor(id);bool body=current&&current->kind=="vowelBody";MaterialInputSession::IncidentPhones required;
                    for(const auto& group:data.nativeVirtualGroups)if(group.enabled&&group.trackId==session->trackId)
                    {
                        const auto at=std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),id);if(at==group.orderedNoteIds.end())continue;
                        const auto position=std::size_t(at-group.orderedNoteIds.begin());
                        if(position>0&&typedVC(group.orderedNoteIds[position-1]))
                        {
                            body=true;required.incoming=true; // role wins even if current exact binding is missing
                            const auto* bridge=factFor(group.orderedNoteIds[position-1]);const auto* left=position>1?factFor(group.orderedNoteIds[position-2]):nullptr;
                            if(!bridge||!bridge->sourceTruthKnown||!bridge->fullConsonantBridgeVerified||bridge->kind!="VC"||!left||!left->sourceTruthKnown
                                ||left->vowel!=bridge->previousVowel||bridge->consonant.isEmpty()||bridge->vowel.isEmpty())required.blocked=true;
                            else
                            {
                                if(required.incomingC.isNotEmpty()&&(required.incomingC!=bridge->consonant||required.incomingV!=bridge->vowel))required.blocked=true;
                                required.incomingC=bridge->consonant;required.incomingV=bridge->vowel;
                            }
                        }
                        if(position+1<group.orderedNoteIds.size()&&typedVC(group.orderedNoteIds[position+1]))
                        {
                            required.outgoing=true;const auto* bridge=factFor(group.orderedNoteIds[position+1]);
                            const auto* right=position+2<group.orderedNoteIds.size()?factFor(group.orderedNoteIds[position+2]):nullptr;
                            if(!bridge||!bridge->sourceTruthKnown||!bridge->fullConsonantBridgeVerified||bridge->kind!="VC"||!right||!right->sourceTruthKnown
                                ||right->kind!="vowelBody"||right->consonant!=bridge->consonant||right->vowel!=bridge->vowel||bridge->previousVowel.isEmpty())required.blocked=true;
                            else
                            {
                                if(required.outgoingV.isNotEmpty()&&required.outgoingV!=bridge->previousVowel)required.blocked=true;
                                required.outgoingV=bridge->previousVowel;
                            }
                        }
                    }
                    bodyTargets.push_back(body);incidentPhones.push_back(std::move(required));
                }
                }
                observedManifestSHAs=cache->observedManifestSHAs; // exact immutable bytes SHA once per inventory token
                // Build scoped metadata on the worker. The message thread never
                // walks the full catalogue or joins it against all ranks.
                MaterialInputSession choices;choices.recommendationIndex=prepared;choices.bodyTargets=bodyTargets;choices.incidentPhones=incidentPhones;choices.recommendationPolicy=options.policy;
                choices.lyrics=session->lyrics;choices.wheelMode=session->wheelMode;choices.browseAll=session->browseAll;
                choices.choicesForPosition(session->nextNote,result.entries,sequences,recommendations,&queryView);
                if(queryView.mode=="error")result.errors.add(queryView.matched);
                if(!prepared->pitchDurationOnly)for(std::size_t i=0;i<prepared->facts.size();++i)if(prepared->facts[i].sustainEvidence)
                {const auto& e=prepared->catalogue.entries[i];sustainEvidence.emplace(std::make_tuple(e.audio.getFullPathName(),e.audioId,e.regionId),*prepared->facts[i].sustainEvidence);}
                recommendationIndex=std::move(prepared); // single-note manual hydration retains the same immutable inventory/view
                recommendationPolicy=options.policy;
            }
            else if(session->active)result.errors.add(why);
        }
        else result=MaterialPronunciationCatalog::index(roots,[session]{return !session->active.load();});
        session->diagnosticPhase=5;
        juce::MessageManager::callAsync([safe,session,result=std::move(result),sequences=std::move(sequences),recommendations=std::move(recommendations),sustainEvidence=std::move(sustainEvidence),
            recommendationIndex=std::move(recommendationIndex),registeredBatch,queryView=std::move(queryView),bodyTargets=std::move(bodyTargets),incidentPhones=std::move(incidentPhones),observedManifestSHAs=std::move(observedManifestSHAs),recommendationPolicy,rootStamps=std::move(rootStamps)]()mutable
        {
            if(!safe||safe->closingUI||!session->active||safe->materialInputSession!=session)return;
            if(result.cancelled)return;
            if(!safe->materialViewCurrent(session)){
                session->diagnosticFinishReason="selection-changed";safe->finishMaterialPronunciationInput(false);return;
            }
            if(session->action==MaterialInputAction::replace&&safe->project.revisionNumber()!=session->expectedRevision)
            {safe->finishMaterialPronunciationInput(false,"The score changed while opening the material picker. No source was changed.");return;}
            session->rootStamps=std::move(rootStamps);session->registeredBatch=registeredBatch;session->queryView=std::move(queryView);
            session->lookupCompletedMs=juce::Time::getMillisecondCounterHiRes();
            if(!result.errors.isEmpty())
            {
                const auto problem=result.errors.joinIntoString("\n");
                if(session->action==MaterialInputAction::replace&&!session->wheelMode)
                {
                    // An empty/broken lookup is not acceptance or a reason to
                    // destroy source-focus/query controls. Keep one usable UI
                    // with an explicit error; no source ticket/undo is created.
                    session->ready=false;session->diagnosticPhase=7;session->diagnosticFinishReason="lookup-error: "+problem;
                    session->lookupError=safe->strings.text("material.lookupFailed").replace("{error}",I18n::message(problem));session->queryView.counts.queryStatus="noFeasiblePath";
                    safe->presentMaterialPronunciationInput(session);
                    if(session->picker){session->picker->setLookupStatus(session->lookupError);session->picker->setLookupActions(true,false);}
                    safe->showStatusText(I18n::message(problem),8000);return;
                }
                safe->finishMaterialPronunciationInput(false,problem);return;
            }
            if(result.entries.empty()&&session->action==MaterialInputAction::insert){safe->finishMaterialPronunciationInput(false,"No usable pronunciation was found. Register a material folder or a supported voicebank first.");return;}
            session->entries=std::move(result.entries);session->sequences=std::move(sequences);session->recommendations=std::move(recommendations);session->sustainEvidence=std::move(sustainEvidence);
            session->recommendationIndex=std::move(recommendationIndex);session->bodyTargets=std::move(bodyTargets);session->incidentPhones=std::move(incidentPhones);session->observedManifestSHAs=std::move(observedManifestSHAs);session->recommendationPolicy=recommendationPolicy;session->ready=true;session->diagnosticPhase=6;
            if(session->hasPendingQuery&&!session->wheelMode&&(!session->picker||!session->picker->hasPendingTextChange()))
            {
                const auto pending=session->pendingQuery;session->hasPendingQuery=false;
                if(pending!=session->query||session->queryView.counts.queryStatus!="ok"||session->recommendations.empty())
                {safe->showMaterialPronunciationInput(MaterialInputAction::replace,session->noteId,pending,session->noteIds,0,true,session);return;}
            }
            if(session->wheelMode)safe->cycleMaterialSource(session->noteId,0);else safe->presentMaterialPronunciationInput(session);
        });
    });
}
