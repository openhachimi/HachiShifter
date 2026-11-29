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
        const juce::String& pronunciationId, const juce::String& audioVariantId)
    { enterRegistrationView(source, manifest, pronunciationId, audioVariantId); });
}

void MainComponent::enterRegistrationView(const juce::File& source, const juce::File& manifest,
    const juce::String& pronunciationId, const juce::String& audioVariantId)
{
    if (!checkMaterialIdentity(source, manifest, pronunciationId, audioVariantId)) return;
    juce::String error;
    std::shared_ptr<MaterialAnnotationSession> session(MaterialAnnotationSession::open(source, manifest, error, audioVariantId));
    if (!session) { showError(error); return; }
    closeEnvelopeLanes();
    setSourceEditMode(false);
    registrationAudioScope = std::make_shared<juce::String>(session->audioVariantId());
    registrationManifest = manifest;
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
    pianoRoll.onRegistrationChanged = [this] { statusLabel.setText(strings.text("registration.unsaved"), juce::dontSendNotification); };
    pianoRoll.enterRegistrationView(session, pronunciationId);
    setToolButton(wrenchButton);
    statusLabel.setText(strings.text("registration.title") + " · " + source.getFileName(), juce::dontSendNotification);
}

bool MainComponent::saveRegistration(juce::String& error)
{
    error.clear();
    const auto session = pianoRoll.registrationSession();
    if (!session) return false;
    if (!session->dirty()) return true;
    if (!session->save(error)) return false;
    *registrationAudioScope = session->audioVariantId(); // authoritative even after delete-all
    const auto source = session->sourceAudio();
    materialPublicationCompleted(source, session->rows(), *registrationAudioScope);
    if (assetManager) assetManager->refreshMaterialAnnotations(source);
    statusLabel.setText(strings.text("registration.saved") + " · " + source.getFileName(), juce::dontSendNotification);
    pianoRoll.repaint();
    return true;
}

void MainComponent::requestRegistrationExit(bool allowCancel)
{
    const auto session = pianoRoll.registrationSession();
    if (!session) return;
    if (!session->dirty()) { finishRegistrationExit(); return; }
    if (registrationExitPrompt) return;
    registrationExitPrompt = true;
    auto* window = new juce::AlertWindow(strings.text("registration.exitTitle"), strings.text("registration.exitPrompt"),
        juce::MessageBoxIconType::QuestionIcon, this);
    window->addButton(strings.text("registration.saveAndBack"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton(strings.text("registration.discard"), 2);
    if (allowCancel) window->addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, session](int result)
    {
        if (!safe) return;
        safe->registrationExitPrompt = false;
        if (safe->pianoRoll.registrationSession() != session) return; // already replaced or left
        if (result == 1)
        {
            juce::String error;
            if (!safe->saveRegistration(error)) { if (error.isNotEmpty()) safe->showError(error); return; }
            safe->finishRegistrationExit();
        }
        else if (result == 2) safe->finishRegistrationExit();
    }), true);
}

void MainComponent::finishRegistrationExit()
{
    pianoRoll.exitRegistrationView();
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
    openMaterialEditor(session->sourceAudio(), registrationManifest, true,
        selection.empty() ? juce::String() : selection.front(),
        session->hasPublishedAudioVariant() ? session->audioVariantId() : juce::String());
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
