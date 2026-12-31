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
    registrationLive=false;registrationBinding={};registrationLibraryRows.clear();
    std::optional<ClipData> shown;bool shownRaw=false;registrationClipIds.clear();
    // The splice view selects notes without changing the focused clip, so the
    // selected note decides which placement is meant.
    juce::String targetClip=selectedClipId;
    for(const auto view=project.readSnapshot();const auto& t:view->tracks)for(const auto& c:t.clips)
        if(selectedNoteId.isNotEmpty()&&std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==selectedNoteId;}))targetClip=c.id;
    for(const auto& t:project.snapshot().tracks)for(const auto& c:t.clips)
    {
        if(c.id!=targetClip||!trackShowsAllNativeRegions(t)||t.referenceOnly||t.scoreReferenceOnly||!c.parts.empty()
            ||c.nativeAudioLinked||c.mld5OriginalAnalysis||!c.sourceFile.existsAsFile())continue;
        const bool raw=std::all_of(c.notes.begin(),c.notes.end(),[](const auto& n){return n.materialAudioId.isEmpty()&&n.materialRegionId.isEmpty()&&!n.nativeScoreMaterialAligned;});
        if(!c.followsWrenchRegions&&!raw)continue;
        const auto sha=juce::SHA256(source).toHexString();
        if(c.sourceFile!=source&&juce::SHA256(c.sourceFile).toHexString()!=sha)continue;
        registrationPlacement=c.id;registrationSourceSHA=sha;
        session->placementPending=raw&&session->hasPublishedAudioVariant()&&!session->rows().empty();
        shown=c;shownRaw=raw;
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
    pianoRoll.onRegistrationChanged = [this] {stopRegistrationAudition();if(registrationLive){commitRegistrationEdit();return;}statusLabel.setText(strings.text("registration.unsaved"), juce::dontSendNotification); };
    pianoRoll.onRegistrationAudition=[this]{auditionRegistration();};
    pianoRoll.onRegistrationSelectionChanged=[this]{syncRegistrationSelectionToNotes();};
    pianoRoll.onRegistrationUndo=[this](bool redo){
        if(communityDatasetImportBlocksProjectEdits()||exportBlocksProjectEdits())return;
        if(redo?project.redo():project.undo())refreshRegistrationFromProject();
    };
    auto focus=pronunciationId;
    if(shown)
    {
        registrationLibraryRows=session->hasPublishedAudioVariant()?session->rows():std::vector<SampleRegionSetting>{};
        // Published rows are the better starting point only while they describe
        // the same notes. After a cut, or when one material covers several
        // notes, the project notes are what the user sees and edits.
        std::map<size_t,int> covered;bool authored=false,orphan=false;size_t notes=0;
        const auto pieces=shownRaw?registrationPieces(project.snapshot(),shown->id):std::vector<ClipData>{*shown};
        for(const auto& piece:pieces)registrationClipIds.push_back(piece.id);
        authored=pieces.size()>1;
        for(const auto& piece:pieces)for(const auto& n:piece.notes)
        {
            const auto clock=nativeClipClock(piece);
            if(n.nativeUnpitched||n.pronunciationKind!=PronunciationKind::normal)continue;
            ++notes;authored|=n.originallySoftNextNoteId.isNotEmpty()||n.originallySoftPreviousNoteId.isNotEmpty()||n.nativeProvenance=="project-wrench";
            const auto a=piece.sourceOffsetSeconds+nativeSourceTimeAt(clock,n.startSeconds),b=piece.sourceOffsetSeconds+nativeSourceTimeAt(clock,n.startSeconds+n.durationSeconds);
            int hits=0;
            for(size_t i=0;i<session->rows().size();++i)
            {
                const auto& row=session->rows()[i];const auto common=std::min(b,row.regionEndSeconds)-std::max(a,row.regionStartSeconds);
                if(common>.5*std::min(b-a,row.regionEndSeconds-row.regionStartSeconds)){++covered[i];++hits;}
            }
            orphan|=hits==0;
        }
        const bool shared=std::any_of(covered.begin(),covered.end(),[](const auto& hit){return hit.second>1;});
        if(shownRaw)
        {
            registrationLive=notes>0;
            registrationBinding.baseline=session->rows();
            if(notes>0&&(session->rows().empty()||authored||orphan||shared))
            {
                pianoRoll.enterRegistrationView(session,{}); // the roll must own the session first
                if(!showPlacementInRegistration(pieces,error)){finishRegistrationExit();showError(error);return;}
                auto ids=pianoRoll.selectedNoteIds();
                if(ids.empty()&&selectedNoteId.isNotEmpty())ids={selectedNoteId};
                juce::String first;
                for(const auto& [row,note]:registrationBinding.notes)
                    if(std::find(ids.begin(),ids.end(),note)!=ids.end()&&(first.isEmpty()||note==selectedNoteId))first=row;
                std::map<juce::String,float> midi;
                for(const auto& piece:pieces)for(const auto& n:piece.notes)for(const auto& [row,note]:registrationBinding.notes)if(note==n.id)midi[row]=n.midiNote;
                pianoRoll.enterRegistrationView(session,first,std::move(midi));
                selectRegistrationNotes(ids);updateRegistrationParents(pieces);
                setToolButton(wrenchButton);
                statusLabel.setText(strings.text("registration.title")+" · "+source.getFileName(),juce::dontSendNotification);
                return;
            }
        }
        else if(std::any_of(shown->notes.begin(),shown->notes.end(),[](const auto& n){return n.materialRegionId.isNotEmpty();}))
        {
            // Registered placement: keep the whole material which its pieces
            // were cut from out of the editable line.
            const auto bound=[&](const SampleRegionSetting& row){return std::any_of(shown->notes.begin(),shown->notes.end(),[&](const auto& n){return n.materialRegionId==row.materialRegionId;});};
            std::vector<SampleRegionSetting> whole;
            for(const auto& row:session->rows())if(!bound(row)&&std::any_of(session->rows().begin(),session->rows().end(),[&](const auto& piece){
                return bound(piece)&&std::min(piece.regionEndSeconds,row.regionEndSeconds)-std::max(piece.regionStartSeconds,row.regionStartSeconds)>.001;}))whole.push_back(row);
            if(!whole.empty())session->setContextRows(std::move(whole));
        }
    }
    if(focus.isEmpty()&&!range.isEmpty())focus=session->uniqueRegionForRange(range);
    if(session->rows().empty()&&audioVariantId.isEmpty())
    {
        const auto data=project.snapshot();
        for(const auto& track:data.tracks)for(const auto& clip:track.clips)
        {
            if(clip.id!=targetClip||clip.sourceFile!=source||!clip.parts.empty()||!trackShowsAllNativeRegions(track))continue;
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
    updateRegistrationParents(shown?std::vector<ClipData>{*shown}:std::vector<ClipData>{});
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
    const auto placement=registrationPlacement,sha=registrationSourceSHA;const auto clips=registrationClipIds.empty()?std::vector<juce::String>{placement}:registrationClipIds;const auto source=session->sourceAudio();
    if(placement.isEmpty()){startSourcePreview(&pianoRoll,source,begin,end);return;}
    auto data=project.snapshot();const auto document=project.documentIdentity(),revision=project.revisionNumber();
    if(document!=registrationDocument)return;
    const auto cancel=registrationAuditionCancel=std::make_shared<std::atomic_bool>(false);
    const juce::Component::SafePointer<MainComponent> safe(this);
    showStatusText(strings.text("material.contextPreparing"),3000);
    ownedAnnotationExecutor()([safe,document,revision,placement,clips,sha,source,rows,session,cancel,begin,end,data=std::move(data)]()mutable{
        juce::String error;juce::File wav;
        try{
            ProjectModel scratch;scratch.resetDocument(std::move(data));
            if(!cancel->load()&&scratch.applyWrenchRegions(clips,scratch.documentIdentity(),scratch.revisionNumber(),source,sha,rows,false,error))
            {
                auto phrase=scratch.snapshot();juce::String lane;double a=0.,b=0.;
                for(const auto& t:phrase.tracks)for(const auto& c:t.clips)if(std::find(clips.begin(),clips.end(),c.id)!=clips.end())
                {
                    // Pieces may stand apart: hear every selected one in place.
                    const auto clock=nativeClipClock(c);if(clock.size()<2)continue;
                    const auto from=c.sourceOffsetSeconds+clock.front().sourceSeconds,to=c.sourceOffsetSeconds+clock.back().sourceSeconds;
                    if(std::min(end,to)-std::max(begin,from)<.001)continue;
                    const auto x=std::max(0.,c.startSeconds+nativeTargetTimeAt(clock,std::max(begin,from)-c.sourceOffsetSeconds)-.18);
                    const auto y=c.startSeconds+nativeTargetTimeAt(clock,std::min(end,to)-c.sourceOffsetSeconds)+.18;
                    a=lane.isEmpty()?x:std::min(a,x);b=lane.isEmpty()?y:std::max(b,y);lane=t.id;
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
    if(communityDatasetImportBlocksProjectEdits()||projectRegistrationBusy()||exportBlocksProjectEdits())
    {error=strings.text("jaAuto.busy");return false;}
    if (!session->dirty()&&!session->provisional()&&!session->placementPending) return true;
    if(registrationLive)
    {
        // Unpitched pieces are shown so they can be joined; they are not
        // pronunciations and never enter the library.
        std::vector<ClipData> clips;const auto data=project.snapshot();bool unpitched=false;
        for(const auto& t:data.tracks)for(const auto& c:t.clips)if(std::find(registrationClipIds.begin(),registrationClipIds.end(),c.id)!=registrationClipIds.end())
        {clips.push_back(c);for(const auto& n:c.notes)unpitched|=n.nativeUnpitched;}
        if(unpitched&&!registrationBinding.notes.empty()&&!session->dirty()&&!showPlacementInRegistration(clips,error,false))return false;
    }
    const auto revision=project.revisionNumber();
    const auto sync=[&](const auto& active,bool preview){
        if(registrationPlacement.isEmpty())return true;
        if(!project.applyWrenchRegions(registrationClipIds.empty()?std::vector<juce::String>{registrationPlacement}:registrationClipIds,registrationDocument,revision,active->sourceAudio(),registrationSourceSHA,active->rows(),preview,error))return false;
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
        registrationLive=false;registrationSeenRevision=project.revisionNumber();updateRegistrationParents({});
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
        *registrationAudioScope=draft.variant.id;registrationLive=false;
        fresh->validatePublication=[safe=juce::Component::SafePointer<MainComponent>(this),file=managed.file,scope=registrationAudioScope](const auto& rows,juce::String& why){
            return safe&&safe->preflightMaterialPublication(file,rows,why,*scope);};
        pianoRoll.enterRegistrationView(fresh,selection.empty()?juce::String{}:selection.front());
        registrationSeenRevision=project.revisionNumber();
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
        registrationLive=false;registrationSeenRevision=project.revisionNumber();
        updateRegistrationParents({});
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
        ||registrationPlacement.isEmpty()||registrationDocument!=project.documentIdentity()||registrationExitPrompt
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
            if(safe->communityDatasetImportBlocksProjectEdits()||safe->projectRegistrationBusy()||safe->exportBlocksProjectEdits())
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
    registrationLive=false;registrationBinding={};registrationLibraryRows.clear();registrationClipIds.clear();
    pianoRoll.onRegistrationSelectionChanged=nullptr;pianoRoll.onRegistrationUndo=nullptr;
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
    if (registrationLive)
    {
        enterRegistrationView(audio, registrationManifest, {}, registrationAudioScope ? *registrationAudioScope : juce::String());
        return;
    }
    fresh->validatePublication = session->validatePublication;
    const auto selection = pianoRoll.registrationSelection();
    pianoRoll.enterRegistrationView(fresh, selection.empty() ? juce::String() : selection.front());
}

// ---- live placement -----------------------------------------------------------
// For a recording which is not registered yet the project notes are the only
// authority: tuning, splicing and the wrench show and edit the same notes, with
// one undo history. Library rows are kept beside them until an explicit save.

bool MainComponent::rawRegistrationClip(const TrackData& track,const ClipData& c)
{
    return trackShowsAllNativeRegions(track)&&!track.referenceOnly&&!track.scoreReferenceOnly&&c.parts.empty()&&!c.nativeAudioLinked&&!c.mld5OriginalAnalysis&&!c.notes.empty()
        &&std::all_of(c.notes.begin(),c.notes.end(),[](const auto& n){return n.materialAudioId.isEmpty()&&n.materialRegionId.isEmpty()&&!n.nativeScoreMaterialAligned;});
}

std::vector<ClipData> MainComponent::registrationPieces(const ProjectData& data,const juce::String& clipId) const
{
    // A cut in the splice view, or moving one half away, puts the pieces into
    // separate clips. The cut itself is recorded on the notes.
    for(const auto& t:data.tracks)for(const auto& start:t.clips)if(start.id==clipId)
    {
        std::vector<const ClipData*> found{&start};
        const auto span=[](const ClipData& c){const auto clock=nativeClipClock(c);return clock.size()<2?juce::Range<double>{}:
            juce::Range<double>{c.sourceOffsetSeconds+clock.front().sourceSeconds,c.sourceOffsetSeconds+clock.back().sourceSeconds};};
        const auto linked=[](const ClipData& a,const ClipData& b){
            for(const auto& x:a.notes)for(const auto& y:b.notes)if(x.id.isNotEmpty()&&y.id.isNotEmpty()
                &&(x.originallySoftNextNoteId==y.id||x.originallySoftPreviousNoteId==y.id||y.originallySoftNextNoteId==x.id||y.originallySoftPreviousNoteId==x.id))return true;
            return false;};
        for(size_t i=0;i<found.size();++i)for(const auto& c:t.clips)
        {
            if(std::find(found.begin(),found.end(),&c)!=found.end()||c.sourceFile!=start.sourceFile||!rawRegistrationClip(t,c)||!linked(*found[i],c))continue;
            // A copied piece repeats source time already on the line.
            const auto s=span(c);
            if(s.isEmpty()||std::any_of(found.begin(),found.end(),[&](const auto* o){return s.getIntersectionWith(span(*o)).getLength()>.002;}))continue;
            found.push_back(&c);
        }
        std::vector<ClipData> pieces;for(const auto* c:found)pieces.push_back(*c);return pieces;
    }
    return {};
}

bool MainComponent::showPlacementInRegistration(const std::vector<ClipData>& clips,juce::String& error,bool withUnpitched)
{
    const auto session=pianoRoll.registrationSession();if(!session)return false;
    struct Placed { const NoteData* note; const ClipData* clip; std::vector<SourceTimePoint> clock; double from; };
    std::vector<Placed> notes;registrationClipIds.clear();
    for(const auto& clip:clips)
    {
        const auto clock=nativeClipClock(clip);registrationClipIds.push_back(clip.id);
        for(const auto& n:clip.notes)if((withUnpitched||!n.nativeUnpitched)&&n.pronunciationKind==PronunciationKind::normal)
            notes.push_back({&n,&clip,clock,clip.sourceOffsetSeconds+nativeSourceTimeAt(clock,n.startSeconds)});
    }
    std::stable_sort(notes.begin(),notes.end(),[](const auto& a,const auto& b){return a.from<b.from;});
    std::vector<SampleRegionSetting> rows;auto library=registrationLibraryRows;ProjectModel::WrenchPlacement next;
    for(const auto& placed:notes)
    {
        const auto* n=placed.note;
        const auto physical=[&](double t){return std::clamp(placed.clip->sourceOffsetSeconds+nativeSourceTimeAt(placed.clock,t),0.,session->durationSeconds());};
        const auto a=physical(n->startSeconds),b=physical(n->startSeconds+n->durationSeconds);
        if(b-a<.005)continue;
        const auto same=std::find_if(library.begin(),library.end(),[&](const auto& row){return std::abs(row.regionStartSeconds-a)<1.e-4&&std::abs(row.regionEndSeconds-b)<1.e-4;});
        const auto name=n->label.trim();const bool named=name.isNotEmpty()&&name!="-";
        SampleRegionSetting row;
        if(same!=library.end()&&!n->nativeUnpitched){row=*same;library.erase(same);if(named)row.name=name;row.connectedNextRegionId.clear();}
        else
        {
            row.materialRegionId=n->id;row.simplifiedConsonant=true;row.provenance="estimated";row.name=named?name:juce::String("-");row.nativeUnpitched=n->nativeUnpitched;
        }
        row.regionStartSeconds=a;row.regionEndSeconds=b;
        if(row.materialRegionId==n->id||n->utauPreutteranceOverrideEnabled)
        {
            const auto onset=n->utauPreutteranceOverrideEnabled?a+n->utauPreutteranceSeconds:physical(n->startSeconds+std::max(0.,double(n->consonantSeconds)));
            row.alignmentSeconds=std::clamp(onset,a,b);row.fixedDurationSeconds=row.alignmentSeconds-a;
        }
        else row.alignmentSeconds=std::clamp(row.alignmentSeconds,a,b);
        if(!rows.empty()&&std::abs(rows.back().regionEndSeconds-a)<1.e-6)
        {rows.back().regionEndSeconds=a;rows.back().connectedNextRegionId=row.materialRegionId;}
        next.notes[row.materialRegionId]=n->id;rows.push_back(std::move(row));
    }
    if(!session->setPlacementRows(std::move(rows),std::move(library),error))return false;
    session->placementPending=false;
    next.baseline=session->rows();registrationBinding=std::move(next);
    registrationSeenRevision=project.revisionNumber();
    std::map<juce::String,float> midi;
    for(const auto& placed:notes)for(const auto& [row,note]:registrationBinding.notes)if(note==placed.note->id)midi[row]=placed.note->midiNote;
    pianoRoll.setRegistrationNotePitches(std::move(midi));
    pianoRoll.registrationRowsReplaced();updateRegistrationParents(clips);
    return true;
}

void MainComponent::updateRegistrationParents(const std::vector<ClipData>& clips)
{
    const auto session=pianoRoll.registrationSession();if(!session)return;
    std::vector<PianoRollRegistrationParent> parents;
    const auto alike=[](double a0,double a1,double b0,double b1){return (std::min(a1,b1)-std::max(a0,b0))/std::max(1.e-9,std::max(a1,b1)-std::min(a0,b0));};
    for(const auto& row:session->contextRows())
        // A library row which is practically one of the pieces is not a whole.
        if(std::none_of(session->rows().begin(),session->rows().end(),[&](const auto& piece){return alike(piece.regionStartSeconds,piece.regionEndSeconds,row.regionStartSeconds,row.regionEndSeconds)>.9;}))
            parents.push_back({row.name,row.regionStartSeconds,row.regionEndSeconds});
    if(registrationLive)
    {
        // Pieces of one cut keep their original neighbours, so the uncut note
        // can still be shown even when no library row describes it.
        std::vector<const NoteData*> notes;for(const auto& c:clips)for(const auto& n:c.notes)notes.push_back(&n);
        const auto rowOf=[&](const juce::String& note)->const SampleRegionSetting*{
            for(const auto& [row,id]:registrationBinding.notes)if(id==note)for(const auto& r:session->rows())if(r.materialRegionId==row)return &r;
            return nullptr;
        };
        std::set<juce::String> used;
        for(const auto* first:notes)
        {
            if(used.count(first->id))continue;
            std::vector<const NoteData*> chain{first};used.insert(first->id);
            for(size_t i=0;i<chain.size();++i)for(const auto* n:notes)
                if(!used.count(n->id)&&(n->originallySoftNextNoteId==chain[i]->id||n->originallySoftPreviousNoteId==chain[i]->id
                    ||chain[i]->originallySoftNextNoteId==n->id||chain[i]->originallySoftPreviousNoteId==n->id)){used.insert(n->id);chain.push_back(n);}
            std::vector<const SampleRegionSetting*> rows;
            for(const auto* n:chain)if(const auto* row=rowOf(n->id))rows.push_back(row);
            if(rows.size()<2)continue;
            std::sort(rows.begin(),rows.end(),[](auto a,auto b){return a->regionStartSeconds<b->regionStartSeconds;});
            juce::StringArray names;double to=0.;for(const auto* row:rows){names.add(row->name);to=std::max(to,row->regionEndSeconds);}
            const auto from=rows.front()->regionStartSeconds;
            if(std::any_of(parents.begin(),parents.end(),[&](const auto& p){return alike(p.startSeconds,p.endSeconds,from,to)>.8;}))continue;
            auto distinct=names;distinct.removeDuplicates(false);
            parents.push_back({distinct.size()==1?distinct[0]:names.joinIntoString("+"),from,to});
        }
    }
    // Short bars sit close to their pieces, longer ones above them.
    std::stable_sort(parents.begin(),parents.end(),[](const auto& a,const auto& b){return a.endSeconds-a.startSeconds<b.endSeconds-b.startSeconds;});
    for(size_t i=0;i<parents.size();++i)for(size_t k=0;k<i;++k)
        if(std::min(parents[i].endSeconds,parents[k].endSeconds)-std::max(parents[i].startSeconds,parents[k].startSeconds)>1.e-6)parents[i].level=std::max(parents[i].level,parents[k].level+1);
    pianoRoll.setRegistrationParents(std::move(parents),registrationLive);
}

void MainComponent::selectRegistrationNotes(const std::vector<juce::String>& noteIds)
{
    const auto session=pianoRoll.registrationSession();if(!session)return;
    std::vector<juce::String> rows;
    if(registrationLive&&!registrationBinding.notes.empty())
    {for(const auto& [row,note]:registrationBinding.notes)if(std::find(noteIds.begin(),noteIds.end(),note)!=noteIds.end())rows.push_back(row);}
    else for(const auto& t:project.readSnapshot()->tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)
        if(n.materialRegionId.isNotEmpty()&&n.materialAudioId==session->audioVariantId()&&std::find(noteIds.begin(),noteIds.end(),n.id)!=noteIds.end())rows.push_back(n.materialRegionId);
    if(!rows.empty())pianoRoll.setRegistrationSelection(rows);
}

void MainComponent::syncRegistrationSelectionToNotes()
{
    const auto session=pianoRoll.registrationSession();if(!session||registrationPlacement.isEmpty())return;
    const auto rows=pianoRoll.registrationSelection();std::vector<juce::String> ids;
    const auto wanted=[&](const juce::String& row){return std::find(rows.begin(),rows.end(),row)!=rows.end();};
    if(registrationLive)
    {
        if(registrationBinding.notes.empty())return;
        for(const auto& row:session->rows())if(wanted(row.materialRegionId))
            if(const auto note=registrationBinding.notes.find(row.materialRegionId);note!=registrationBinding.notes.end())ids.push_back(note->second);
    }
    else for(const auto& t:project.readSnapshot()->tracks)for(const auto& c:t.clips)
        if(c.id==registrationPlacement||std::find(registrationClipIds.begin(),registrationClipIds.end(),c.id)!=registrationClipIds.end())
            for(const auto& n:c.notes)if(n.materialRegionId.isNotEmpty()&&wanted(n.materialRegionId))ids.push_back(n.id);
    pianoRoll.setSelectedNoteIds(ids,false);
    selectedNoteId=ids.empty()?juce::String{}:ids.front();
    timeline.setNativeFocusedNote(selectedNoteId);
}

void MainComponent::refreshRegistrationFromProject()
{
    const auto session=pianoRoll.registrationSession();
    if(!session||registrationPlacement.isEmpty())return;
    if(registrationDocument!=project.documentIdentity()){finishRegistrationExit();return;}
    if(project.revisionNumber()==registrationSeenRevision)return;
    const auto data=project.snapshot();
    // The first piece may be gone while others remain.
    const auto alive=[&](const juce::String& id){for(const auto& t:data.tracks)for(const auto& c:t.clips)if(c.id==id&&!c.notes.empty())return true;return false;};
    if(!alive(registrationPlacement))for(const auto& id:registrationClipIds)if(alive(id)){registrationPlacement=id;break;}
    for(const auto& t:data.tracks)for(const auto& c:t.clips)if(c.id==registrationPlacement)
    {
        const bool raw=std::all_of(c.notes.begin(),c.notes.end(),[](const auto& n){return n.materialAudioId.isEmpty()&&n.materialRegionId.isEmpty()&&!n.nativeScoreMaterialAligned;});
        if(!registrationLive&&!raw){registrationSeenRevision=project.revisionNumber();return;}
        if(registrationBinding.notes.empty()&&registrationLive&&session->dirty())return; // unsaved library draft
        if(!c.parts.empty()||!raw||c.notes.empty()||!registrationLive)
        {
            // Undo crossed a library save, or the clip changed kind: reopen it.
            const auto note=selectedNoteId;finishRegistrationExit();selectedNoteId=note;selectedClipId=c.id;
            if(c.parts.empty()&&!c.notes.empty())toggleRegistrationView();
            return;
        }
        if(registrationBinding.notes.empty()){registrationSeenRevision=project.revisionNumber();if(session->rows().size()==c.notes.size())return;}
        juce::String error;const auto ids=pianoRoll.selectedNoteIds();
        if(!showPlacementInRegistration(registrationPieces(data,c.id),error)){finishRegistrationExit();showError(error);return;}
        selectRegistrationNotes(ids);
        return;
    }
    finishRegistrationExit(); // the placement is gone
}

void MainComponent::commitRegistrationEdit()
{
    const auto session=pianoRoll.registrationSession();if(!session||!registrationLive)return;
    if(communityDatasetImportBlocksProjectEdits()||projectRegistrationBusy()||exportBlocksProjectEdits())
    {showStatusText(strings.text("jaAuto.busy"),4000);registrationSeenRevision=0;refreshRegistrationFromProject();return;}
    const auto& before=registrationBinding.baseline;const auto after=session->rows();
    const auto in=[](const auto& rows,const juce::String& id)->const SampleRegionSetting*{for(const auto& r:rows)if(r.materialRegionId==id)return &r;return nullptr;};
    const auto noteOf=[&](const juce::String& row){const auto found=registrationBinding.notes.find(row);return found==registrationBinding.notes.end()?juce::String{}:found->second;};
    const auto timed=[](const auto& a,const auto& b){return a.regionStartSeconds!=b.regionStartSeconds||a.regionEndSeconds!=b.regionEndSeconds;};
    const auto marked=[](const auto& a,const auto& b){return a.alignmentSeconds!=b.alignmentSeconds||a.fixedDurationSeconds!=b.fixedDurationSeconds||a.overlapSeconds!=b.overlapSeconds;};
    std::vector<const SampleRegionSetting*> added,removed,moved;std::vector<std::pair<juce::String,juce::String>> names;bool points=false;
    for(const auto& row:after){
        const auto* old=in(before,row.materialRegionId);
        if(!old||noteOf(row.materialRegionId).isEmpty()){added.push_back(&row);continue;}
        if(timed(*old,row))moved.push_back(&row);else points|=marked(*old,row);
        if(old->name!=row.name)names.emplace_back(noteOf(row.materialRegionId),row.name);
    }
    for(const auto& row:before)if(!in(after,row.materialRegionId))removed.push_back(&row);
    const auto revision=project.revisionNumber();
    std::vector<juce::String> selection;bool done=added.empty()&&removed.empty()&&moved.empty()&&names.empty()&&!points;juce::String error;
    const bool bound=!registrationBinding.notes.empty();
    std::vector<ClipData> clips;for(const auto& t:project.snapshot().tracks)for(const auto& c:t.clips)
        if(c.id==registrationPlacement||std::find(registrationClipIds.begin(),registrationClipIds.end(),c.id)!=registrationClipIds.end())clips.push_back(c);
    const auto clipOf=[&](const juce::String& note)->const ClipData*{for(const auto& c:clips)for(const auto& n:c.notes)if(n.id==note)return &c;return nullptr;};
    // An edge of a one-note clip is the edge of its audio: crop or reveal it.
    const bool cropped=bound&&std::any_of(moved.begin(),moved.end(),[&](const auto* row){const auto* c=clipOf(noteOf(row->materialRegionId));return c&&c->notes.size()==1;});
    // Use the tuning view's own commands wherever the edit is one of them, so
    // cuts and joins behave the same (and stay reversible) in every view.
    if(!done&&bound&&added.empty()&&removed.empty()&&moved.empty()&&!points){project.setNoteLabels(names);done=true;}
    else if(!done&&bound&&added.size()==1&&removed.empty()&&moved.size()==1&&names.empty()
        &&std::abs(moved.front()->regionEndSeconds-added.front()->regionStartSeconds)<1.e-6)
    {
        const auto* clip=clipOf(noteOf(moved.front()->materialRegionId));
        const auto at=clip?clip->startSeconds+nativeTargetTimeAt(nativeClipClock(*clip),added.front()->regionStartSeconds-clip->sourceOffsetSeconds):-1.;
        if(clip)selection=project.splitNativeNotesAt({noteOf(moved.front()->materialRegionId)},at);done=!selection.empty();
    }
    else if(!done&&bound&&added.empty()&&names.empty()&&!removed.empty()&&moved.size()==1&&removed.front()->regionStartSeconds>=in(before,moved.front()->materialRegionId)->regionEndSeconds-1.e-6)
    {
        std::vector<juce::String> chain{noteOf(moved.front()->materialRegionId)};
        auto order=removed;std::stable_sort(order.begin(),order.end(),[](auto a,auto b){return a->regionStartSeconds<b->regionStartSeconds;});
        for(const auto* row:order)chain.push_back(noteOf(row->materialRegionId));
        auto inner=chain;inner.pop_back(); // the last seam is the one before the final piece
        selection=project.removeNativeSeparations(chain[0],chain[1],inner);
        if(selection.empty()&&chain.size()==2&&project.nativeFragmentJoinable(chain[0],chain[1]))
            if(const auto kept=project.joinNativeNotes(chain[0],chain[1]);kept.isNotEmpty())selection={kept};
        done=!selection.empty();
    }
    else if(!done&&bound&&added.empty()&&moved.empty()&&names.empty()&&!points&&!removed.empty())
    {
        std::vector<juce::String> ids;for(const auto* row:removed)ids.push_back(noteOf(row->materialRegionId));
        project.removeNotes(ids);done=project.revisionNumber()!=revision;
    }
    const auto clipIds=registrationClipIds.empty()?std::vector<juce::String>{registrationPlacement}:registrationClipIds;
    if(!done&&bound&&((cropped&&added.empty())||(clipIds.size()>1&&!removed.empty())))
        done=project.editWrenchPieces(clipIds,registrationDocument,project.revisionNumber(),session->sourceAudio(),registrationSourceSHA,after,registrationBinding,error);
    else if(!done)
    {
        done=project.applyWrenchRegions(clipIds,registrationDocument,project.revisionNumber(),session->sourceAudio(),registrationSourceSHA,after,false,error,true,&registrationBinding);
        if(done&&!added.empty())for(const auto& t:project.snapshot().tracks)for(const auto& c:t.clips)if(std::find(clipIds.begin(),clipIds.end(),c.id)!=clipIds.end()
            &&std::any_of(c.notes.begin(),c.notes.end(),[](const auto& n){return !n.nativeUnpitched&&!n.sourcePitchMeasured;}))scheduleAnalysis(c.sourceFile,c.id);
    }
    // Rebuild from the project either way: a refused edit must not linger here.
    if(!selection.empty())pianoRoll.setSelectedNoteIds(selection,false);
    session->placementPending=session->placementPending&&!done;
    if(registrationBinding.notes.empty()&&done)registrationBinding.notes.emplace(juce::String{},juce::String{});
    registrationSeenRevision=0;refreshRegistrationFromProject();
    pianoRoll.refreshFromModel();timeline.repaint();
    if(!done)showStatusText(error.isEmpty()?strings.text("registration.liveRejected"):error.startsWith("registration.")?strings.text(error):error,6000);
    else statusLabel.setText(strings.text("registration.liveApplied"),juce::dontSendNotification);
}
}
