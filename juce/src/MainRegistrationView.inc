// Wrench = Melodyne-style registration mode in the piano roll (host side).
// Included at the end of MainComponent.cpp. The piano roll draws and edits;
// MainComponent owns the session lifetime, publication (same preflight and
// completion path as the UTAU-style editors) and the exit decision.
namespace hachi
{
void MainComponent::toggleRegistrationView()
{
    if (pianoRoll.registrationViewActive()) { requestRegistrationExit(true); return; }
    resolveSelectedMaterial({}, [this](const juce::File& source, const juce::File& manifest,
        const juce::String& pronunciationId, const juce::String& audioVariantId,juce::Range<double> range)
    { enterRegistrationView(source, manifest, pronunciationId, audioVariantId,range); });
}

void MainComponent::enterRegistrationView(const juce::File& source, const juce::File& manifest,
    const juce::String& pronunciationId, const juce::String& audioVariantId,juce::Range<double> range)
{
    if (!checkMaterialIdentity(source, manifest, pronunciationId, audioVariantId)) return;
    juce::String error;
    std::shared_ptr<MaterialAnnotationSession> session(MaterialAnnotationSession::open(source, manifest, error, audioVariantId));
    if (!session) { showError(error); return; }
    if(!pianoRoll.registrationViewActive()){closeEnvelopeLanes();setSourceEditMode(false);}
    registrationAudioScope = std::make_shared<juce::String>(session->audioVariantId());
    registrationManifest = manifest;
    registrationPlacement.clear();registrationSourceSHA.clear();registrationDocument=project.documentIdentity();
    for(const auto& t:project.snapshot().tracks)for(const auto& c:t.clips)
    {
        if(c.id!=selectedClipId||!trackShowsAllNativeRegions(t)||t.referenceOnly||t.scoreReferenceOnly||!c.parts.empty()
            ||c.nativeAudioLinked||c.mld5OriginalAnalysis||!c.sourceFile.existsAsFile())continue;
        const bool raw=std::all_of(c.notes.begin(),c.notes.end(),[](const auto& n){return n.materialAudioId.isEmpty()&&n.materialRegionId.isEmpty()&&!n.nativeScoreMaterialAligned;});
        if(!c.followsWrenchRegions&&!raw)continue;
        const auto sha=juce::SHA256(source).toHexString();
        if(c.sourceFile!=source&&juce::SHA256(c.sourceFile).toHexString()!=sha)continue;
        registrationPlacement=c.id;registrationSourceSHA=sha;
        session->placementPending=raw&&session->hasPublishedAudioVariant()&&!session->rows().empty();
    }
    // Publication preflight is the same authority the UTAU-style editors use.
    session->validatePublication = [safe = juce::Component::SafePointer<MainComponent>(this), source,
        scope = registrationAudioScope](const auto& rows, juce::String& problem)
    {
        if (safe == nullptr) { problem = "Project window was closed"; return false; }
        return safe->preflightMaterialPublication(source, rows, problem, *scope);
    };
    pianoRoll.onRegistrationSaveRequested = [this]
    {
        juce::String problem;
        if (!saveRegistration(problem) && problem.isNotEmpty()) showError(problem);
    };
    pianoRoll.onRegistrationExitRequested = [this] { requestRegistrationExit(true); };
    pianoRoll.onRegistrationOpenClassic = [this] { openRegistrationInClassicView(); };
    pianoRoll.onRegistrationChanged = [this] {stopRegistrationAudition();statusLabel.setText(strings.text("registration.unsaved"), juce::dontSendNotification); };
    pianoRoll.onRegistrationAudition=[this]{auditionRegistration();};
    auto focus=pronunciationId;
    if(focus.isEmpty()&&!range.isEmpty())focus=session->uniqueRegionForRange(range);
    if(session->rows().empty()&&audioVariantId.isEmpty())
    {
        const auto data=project.snapshot();
        for(const auto& track:data.tracks)for(const auto& clip:track.clips)
        {
            if(clip.id!=selectedClipId||clip.sourceFile!=source||!clip.parts.empty()||!trackShowsAllNativeRegions(track))continue;
            const auto audioClip=nativeAudioPreviewClip(clip);const auto clock=nativeSourceTimeMap(audioClip);
            const auto physical=[&](double t){return std::clamp(audioClip.sourceOffsetSeconds+nativeSourceTimeAt(clock,t),0.,session->durationSeconds());};
            std::vector<SampleRegionSetting> rows;size_t selected=0;
            for(const auto& n:audioClip.notes)
            {
                if(n.nativeUnpitched||n.pronunciationKind!=PronunciationKind::normal)continue;
                SampleRegionSetting row;row.regionStartSeconds=physical(n.startSeconds);row.regionEndSeconds=physical(n.startSeconds+n.durationSeconds);
                if(row.regionEndSeconds-row.regionStartSeconds<.005)continue;
                const auto onset=n.utauPreutteranceOverrideEnabled?row.regionStartSeconds+n.utauPreutteranceSeconds:physical(n.startSeconds+std::max(0.,double(n.consonantSeconds)));
                row.alignmentSeconds=std::clamp(onset,row.regionStartSeconds,row.regionEndSeconds);
                row.fixedDurationSeconds=row.alignmentSeconds-row.regionStartSeconds;row.simplifiedConsonant=true;
                row.name=n.label.trim().isEmpty()?juce::String("-"):n.label.trim();row.provenance="estimated";
                if(n.id==selectedNoteId)selected=rows.size();rows.push_back(std::move(row));
            }
            if(rows.empty())
            {
                SampleRegionSetting row;row.name="-";row.regionStartSeconds=row.alignmentSeconds=physical(0.);
                row.regionEndSeconds=physical(audioClip.durationSeconds);row.simplifiedConsonant=true;
                if(row.regionEndSeconds>row.regionStartSeconds)rows.push_back(std::move(row));
            }
            if(session->suggestBasicRegions(std::move(rows),error))focus=session->rows()[selected].materialRegionId;
            else if(error.isNotEmpty()){showError(error);return;}
            break;
        }
    }
    pianoRoll.enterRegistrationView(session, focus);
    setToolButton(wrenchButton);
    statusLabel.setText(strings.text("registration.title") + " · " + source.getFileName(), juce::dontSendNotification);
}

void MainComponent::stopRegistrationAudition()
{
    if(registrationAuditionCancel){registrationAuditionCancel->store(true);registrationAuditionCancel.reset();}
    stopSourcePreview(&pianoRoll);
}

void MainComponent::auditionRegistration()
{
    if(registrationAuditionCancel||(sourcePreviewActive&&sourcePreviewOwner==&pianoRoll)){stopRegistrationAudition();return;}
    if(!pianoRoll.finishRegistrationInput(true)||closingUI||exportBlocksProjectEdits())return;
    const auto session=pianoRoll.registrationSession();if(!session)return;
    const auto selection=pianoRoll.registrationSelection();const auto rows=session->rows();
    double begin=1.e100,end=0.;
    for(const auto& r:rows)if(selection.empty()||std::find(selection.begin(),selection.end(),r.materialRegionId)!=selection.end())
    {begin=std::min(begin,r.regionStartSeconds);end=std::max(end,r.regionEndSeconds);}
    if(end<=begin){showStatusText(strings.text("material.previewUnavailable"),4000);return;}
    const auto placement=registrationPlacement,sha=registrationSourceSHA;const auto source=session->sourceAudio();
    if(placement.isEmpty()){startSourcePreview(&pianoRoll,source,begin,end);return;}
    auto data=project.snapshot();const auto document=project.documentIdentity(),revision=project.revisionNumber();
    if(document!=registrationDocument)return;
    const auto cancel=registrationAuditionCancel=std::make_shared<std::atomic_bool>(false);
    const juce::Component::SafePointer<MainComponent> safe(this);
    showStatusText(strings.text("material.contextPreparing"),3000);
    ownedAnnotationExecutor()([safe,document,revision,placement,sha,source,rows,session,cancel,begin,end,data=std::move(data)]()mutable{
        juce::String error;juce::File wav;
        try{
            ProjectModel scratch;scratch.resetDocument(std::move(data));
            if(!cancel->load()&&scratch.applyWrenchRegions(placement,scratch.documentIdentity(),scratch.revisionNumber(),source,sha,rows,false,error))
            {
                auto phrase=scratch.snapshot();juce::String lane;double a=0.,b=0.;
                for(const auto& t:phrase.tracks)for(const auto& c:t.clips)if(c.id==placement)
                {
                    lane=t.id;const auto clock=nativeClipClock(c);
                    a=std::max(0.,c.startSeconds+nativeTargetTimeAt(clock,begin-c.sourceOffsetSeconds)-.18);
                    b=c.startSeconds+nativeTargetTimeAt(clock,end-c.sourceOffsetSeconds)+.18;
                }
                std::erase_if(phrase.tracks,[&](const auto& t){return t.id!=lane;});
                std::erase_if(phrase.nativeVirtualGroups,[&](const auto& g){return g.trackId!=lane;});
                if(lane.isEmpty()||b-a>30.)error="Select a phrase up to 30 seconds";
                else if(!collection::renderRange(phrase,lane,a,b,wav,error,[cancel]{return cancel->load();})&&error.isEmpty())error="Preview failed";
            }
        }catch(...){error="Preview failed";}
        juce::MessageManager::callAsync([safe,document,revision,session,cancel,wav,error]{
            if(!safe||safe->closingUI||safe->registrationAuditionCancel!=cancel)return;
            safe->registrationAuditionCancel.reset();
            if(cancel->load()||safe->pianoRoll.registrationSession()!=session||safe->project.documentIdentity()!=document||safe->project.revisionNumber()!=revision)return;
            if(error.isNotEmpty())safe->showStatusText(error,6000);
            else if(!safe->startSourcePreview(&safe->pianoRoll,wav,0.,-1.))safe->showStatusText(safe->strings.text("material.previewUnavailable"),5000);
        });
    });
}

bool MainComponent::saveRegistration(juce::String& error)
{
    stopRegistrationAudition();
    error.clear();
    const auto session = pianoRoll.registrationSession();
    if (!session) return false;
    if(!pianoRoll.finishRegistrationInput(true))return false;
    if(communityDatasetImportBlocksProjectEdits()||projectRegistrationOperation||exportBlocksProjectEdits())
    {error=strings.text("jaAuto.busy");return false;}
    if (!session->dirty()&&!session->provisional()&&!session->placementPending) return true;
    const auto revision=project.revisionNumber();
    const auto sync=[&](const auto& active,bool preview){
        if(registrationPlacement.isEmpty())return true;
        if(!project.applyWrenchRegions(registrationPlacement,registrationDocument,revision,active->sourceAudio(),registrationSourceSHA,active->rows(),preview,error))return false;
        if(!preview)
        {
            active->placementPending=false;
            for(const auto& t:project.snapshot().tracks)for(const auto& c:t.clips)if(c.id==registrationPlacement
                &&std::any_of(c.notes.begin(),c.notes.end(),[](const auto& n){return !n.nativeUnpitched&&!n.sourcePitchMeasured;}))
                scheduleAnalysis(c.sourceFile,c.id);
            pianoRoll.refreshFromModel();timeline.repaint();
        }
        return true;
    };
    if(!sync(session,true))return false;
    if(session->placementPending&&!session->dirty())
    {
        std::vector<SampleRegionSetting> current;juce::String fingerprint;
        if(!OttoMaterialIO::loadAudio(registrationManifest,session->sourceAudio(),current,error,&fingerprint,session->audioVariantId()))return false;
        if(fingerprint!=session->revisionToken()){error="Registration changed. Reopen it before applying.";return false;}
        if(!sync(session,false))return false;
        statusLabel.setText(strings.text("registration.saved"),juce::dontSendNotification);return true;
    }
    if(session->provisional()&&!session->hasPublishedAudioVariant()&&preferences)
    {
        // Raw recordings are project references, not permission to migrate
        // their parent folder. Publish a managed copy only on explicit Save.
        const auto root=preferences->getFile().getSiblingFile("MaterialInbox");
        inbox::Source source,managed;inbox::Draft draft;
        if(!inbox::inspect(session->sourceAudio(),source,error))return false;
        draft.evidence.source=source;draft.variant.id=session->audioVariantId();draft.variant.rows=session->rows();
        if(draft.variant.rows.empty()){error=strings.text("registration.renamePrompt");return false;}
        if(!inbox::publish(root,draft,managed,error))return false;
        ensureAssetManager();juce::String warning;
        if(assetManager)assetManager->registerMaterialRoot(root,warning);
        const auto selection=pianoRoll.registrationSelection();
        if(managed.file!=source.file)
        {
            preferences->setValue("registration.path."+juce::String::toHexString(source.file.getFullPathName().hashCode64()),source.sha+":"+draft.variant.id);
            preferences->saveIfNeeded();
        }
        registrationManifest=root.getChildFile("otto.ini");
        std::shared_ptr<MaterialAnnotationSession> fresh(MaterialAnnotationSession::open(managed.file,registrationManifest,error,draft.variant.id));
        if(!fresh)return false;
        if(!sync(fresh,false))return false;
        *registrationAudioScope=draft.variant.id;
        fresh->validatePublication=[safe=juce::Component::SafePointer<MainComponent>(this),file=managed.file,scope=registrationAudioScope](const auto& rows,juce::String& why){
            return safe&&safe->preflightMaterialPublication(file,rows,why,*scope);};
        pianoRoll.enterRegistrationView(fresh,selection.empty()?juce::String{}:selection.front());
        statusLabel.setText(strings.text("registration.saved")+" · "+source.file.getFileName()+" "+warning,juce::dontSendNotification);
        return true;
    }
    // A direct recording owns its independent region partition. Do not run
    // the unrelated all-placements retiming planner on this edit as well.
    if(registrationPlacement.isNotEmpty())
    {
        const juce::ScopedValueSetter<decltype(session->validatePublication)> scopedCheck(session->validatePublication,
            [&](const auto&,juce::String& problem){if(project.documentIdentity()==registrationDocument&&project.revisionNumber()==revision)return true;
                problem="Project changed during registration";return false;});
        if(!session->save(error)||!sync(session,false))return false;
        *registrationAudioScope=session->audioVariantId();
        backend::UtauRenderer::invalidateVoicebankCache();
        if(assetManager)assetManager->refreshMaterialAnnotations(session->sourceAudio());
        pianoRoll.repaint();
        statusLabel.setText(strings.text("registration.saved")+" · "+session->sourceAudio().getFileName(),juce::dontSendNotification);
        return true;
    }
    if (!session->save(error)) return false;
    *registrationAudioScope = session->audioVariantId(); // authoritative even after delete-all
    const auto source = session->sourceAudio();
    materialPublicationCompleted(source, session->rows(), *registrationAudioScope);
    if (assetManager) assetManager->refreshMaterialAnnotations(source);
    statusLabel.setText(strings.text("registration.saved") + " · " + source.getFileName(), juce::dontSendNotification);
    pianoRoll.repaint();
    return true;
}

void MainComponent::refreshUntouchedRegistration(const juce::File& source)
{
    const auto session=pianoRoll.registrationSession();
    if(!session||session->sourceAudio()!=source||!session->provisional()||session->dirty()||session->canUndo()||session->canRedo()||pianoRoll.registrationInputActive()
        ||registrationPlacement!=selectedClipId||registrationDocument!=project.documentIdentity()||registrationExitPrompt
        ||juce::Component::getCurrentlyModalComponent()||juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown())return;
    enterRegistrationView(source,registrationManifest,{},{});
}

void MainComponent::requestRegistrationExit(bool allowCancel,std::function<void()> afterExit)
{
    const auto session = pianoRoll.registrationSession();
    if (!session) return;
    if(!pianoRoll.finishRegistrationInput(true))return;
    if (!session->dirty()) { finishRegistrationExit();if(afterExit)afterExit();return; }
    if (registrationExitPrompt) return;
    registrationExitPrompt = true;
    const bool projectOnly=session->provisional()&&!session->hasPublishedAudioVariant()&&registrationPlacement.isNotEmpty();
    auto* window = new juce::AlertWindow(strings.text("registration.exitTitle"), strings.text(projectOnly?"registration.applyPrompt":"registration.exitPrompt"),
        juce::MessageBoxIconType::QuestionIcon, this);
    window->addButton(strings.text(projectOnly?"registration.projectOnly":"registration.saveAndBack"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    if(projectOnly)window->addButton(strings.text("registration.keepLibrary"),3);
    window->addButton(strings.text("registration.discard"), 2);
    if (allowCancel) window->addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, session,projectOnly,afterExit=std::move(afterExit)](int result)
    {
        if (!safe) return;
        safe->registrationExitPrompt = false;
        if (safe->pianoRoll.registrationSession() != session) return; // already replaced or left
        if (result == 1 && projectOnly)
        {
            juce::String error;
            if(safe->communityDatasetImportBlocksProjectEdits()||safe->projectRegistrationOperation||safe->exportBlocksProjectEdits())
            {safe->showError(safe->strings.text("jaAuto.busy"));return;}
            if(!safe->project.applyWrenchRegions(safe->registrationPlacement,safe->registrationDocument,safe->project.revisionNumber(),
                session->sourceAudio(),safe->registrationSourceSHA,session->rows(),false,error,true))
            {safe->showError(error);return;}
            const auto id=safe->registrationPlacement;safe->finishRegistrationExit();
            for(const auto& t:safe->project.snapshot().tracks)for(const auto& clip:t.clips)if(clip.id==id&&std::any_of(clip.notes.begin(),clip.notes.end(),[](const auto& n){return !n.nativeUnpitched&&!n.sourcePitchMeasured;}))
                safe->scheduleAnalysis(clip.sourceFile,id);
        }
        else if (result == 1||result==3)
        {
            juce::String error;
            if (!safe->saveRegistration(error)) { if (error.isNotEmpty()) safe->showError(error); return; }
            safe->finishRegistrationExit();
        }
        else if (result == 2) safe->finishRegistrationExit();
        if((result==1||result==2||result==3)&&afterExit)afterExit();
    }), true);
}

void MainComponent::finishRegistrationExit()
{
    stopRegistrationAudition();pianoRoll.onRegistrationAudition=nullptr;
    pianoRoll.exitRegistrationView();
    registrationPlacement.clear();registrationSourceSHA.clear();registrationDocument=0;
    pianoRoll.refreshFromModel();timeline.repaint();
    pianoRoll.onRegistrationSaveRequested = nullptr;
    pianoRoll.onRegistrationExitRequested = nullptr;
    pianoRoll.onRegistrationOpenClassic = nullptr;
    pianoRoll.onRegistrationChanged = nullptr;
    registrationAudioScope.reset();
    pianoRoll.setTool(PianoRollComponent::Tool::note);
    setToolButton(noteEditButton);
    statusLabel.setText(strings.text("status.ready"), juce::dontSendNotification);
}

void MainComponent::openRegistrationInClassicView()
{
    // Both views share the published OTTO data. A dirty piano-roll draft is
    // saved first, so the UTAU-style editor never opens on stale annotations.
    const auto session = pianoRoll.registrationSession();
    if (!session) return;
    juce::String error;
    // "dirty" alone also means "never published"; only real user edits
    // (an undoable draft change) need publishing first.
    if (session->dirty() && session->canUndo() && !saveRegistration(error)) { if (error.isNotEmpty()) showError(error); return; }
    const auto selection = pianoRoll.registrationSelection();
    const auto active=pianoRoll.registrationSession();if(!active)return;
    openMaterialEditor(active->sourceAudio(), registrationManifest, true,
        selection.empty() ? juce::String() : selection.front(),
        active->hasPublishedAudioVariant() ? active->audioVariantId() : juce::String());
}

void MainComponent::reloadRegistrationAfterPublication(const juce::File& changed)
{
    // Another writer (the UTAU-style editor, the manager, auto annotation)
    // published this recording: a clean piano-roll draft follows it; a dirty
    // one keeps the user's edits (the save preflight then decides).
    const auto session = pianoRoll.registrationSession();
    if (!session || session->dirty()) return;
    const auto audio = session->sourceAudio();
    if (!(audio == changed || (changed.isDirectory() && audio.isAChildOf(changed)))) return;
    juce::String error;
    std::shared_ptr<MaterialAnnotationSession> fresh(MaterialAnnotationSession::open(audio, registrationManifest, error,
        registrationAudioScope ? *registrationAudioScope : juce::String()));
    if (!fresh || fresh->revisionToken() == session->revisionToken()) return;
    fresh->validatePublication = session->validatePublication;
    const auto selection = pianoRoll.registrationSelection();
    pianoRoll.enterRegistrationView(fresh, selection.empty() ? juce::String() : selection.front());
}
}
