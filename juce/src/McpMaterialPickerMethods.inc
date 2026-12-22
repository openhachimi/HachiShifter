// Standard JUCE callouts dismiss themselves on process focus loss. A live
// inspector needs to remain usable while the user switches to the MCP client.
// The modal manager owns this callback until Esc, a click outside the callout,
// an explicit close, or finishMaterialPronunciationInput on document teardown.
static juce::CallOutBox& launchMaterialPicker(std::unique_ptr<PronunciationCandidateBox> content,
                                              juce::Rectangle<int> anchor, bool fromLiveClient)
{
    if (!fromLiveClient)
        return juce::CallOutBox::launchAsynchronously(std::move(content), anchor, nullptr);
    struct LiveCallout final : juce::ModalComponentManager::Callback
    {
        std::unique_ptr<PronunciationCandidateBox> picker;
        juce::CallOutBox popup;

        LiveCallout(std::unique_ptr<PronunciationCandidateBox> box, juce::Rectangle<int> bounds)
            : picker(std::move(box)), popup(*picker, bounds, nullptr) {}
        void modalStateFinished(int) override {}
    };
    auto* owner = new LiveCallout(std::move(content), anchor);
    owner->popup.enterModalState(true, owner);
    return owner->popup;
}

// Included inside namespace hachi, next to the editor's own MaterialInputSession.
// A subsection reader enforces the source boundaries even when the file has
// neighbouring syllables. Never move the project's playhead to audition a row.
struct MainComponent::MaterialCandidatePreview
{
    juce::AudioDeviceManager& devices;
    MaterialPronunciationCandidate candidate;
    juce::AudioFormatReaderSource source;
    juce::AudioTransportSource transport;
    juce::AudioSourcePlayer player;

    MaterialCandidatePreview(juce::AudioDeviceManager& deviceManager,
                             const MaterialPronunciationCandidate& row,
                             std::unique_ptr<juce::AudioFormatReader> section, double rate)
        : devices(deviceManager), candidate(row), source(section.release(), true)
    {
        transport.setSource(&source, 0, nullptr, rate);
        player.setSource(&transport);
        devices.addAudioCallback(&player);
        transport.start();
    }
    ~MaterialCandidatePreview()
    {
        devices.removeAudioCallback(&player);
        player.setSource(nullptr);
        transport.setSource(nullptr);
    }
};

bool MainComponent::previewMaterialCandidate(const MaterialPronunciationCandidate& row, juce::String& state)
{
    if (materialCandidatePreview)
    {
        const auto& old = materialCandidatePreview->candidate;
        const bool toggle = materialCandidatePreview->transport.isPlaying() && row.audio == old.audio
            && row.audioId == old.audioId && row.regionId == old.regionId && row.alias == old.alias;
        materialCandidatePreview.reset();
        if (toggle) { state = "preview_stopped"; return true; }
    }
    auto* device = audio.devices().getCurrentAudioDevice();
    if (sourceEditActive || !device || !device->isOpen() || !device->isPlaying()) return false;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(row.audio));
    if (!reader || reader->lengthInSamples <= 0 || !std::isfinite(reader->sampleRate) || reader->sampleRate <= 0.
        || !std::isfinite(row.startSeconds) || !std::isfinite(row.endSeconds) || row.startSeconds < 0.
        || row.endSeconds <= row.startSeconds || row.endSeconds > reader->lengthInSamples / reader->sampleRate + .001)
        return false;
    const auto rate = reader->sampleRate;
    const auto first = static_cast<juce::int64>(std::llround(row.startSeconds * rate));
    const auto last = std::min(reader->lengthInSamples, static_cast<juce::int64>(std::llround(row.endSeconds * rate)));
    if (last <= first) return false;
    auto section = std::make_unique<juce::AudioSubsectionReader>(reader.release(), first, last - first, true);
    stopPlayback();
    stopOtoPreviews();
    materialCandidatePreview = std::make_shared<MaterialCandidatePreview>(audio.devices(), row, std::move(section), rate);
    state = "preview_started";
    return true;
}

void MainComponent::connectMaterialPreview(PronunciationCandidateBox& picker,
                                           const std::shared_ptr<MaterialInputSession>& session)
{
    const juce::Component::SafePointer<MainComponent> safe(this);
    picker.onPreview = [safe, session](const auto& row)
    {
        if (!safe || safe->closingUI || !session->active || session->resolving || safe->materialInputSession != session) return;
        juce::String state;
        if (!safe->previewMaterialCandidate(row, state))
            safe->statusLabel.setText(safe->strings.text("status.outputDisconnected"), juce::dontSendNotification);
    };
}

void MainComponent::dismissIdleBackgroundPicker()
{
    if (materialInputSession && materialInputSession->backgroundOnly && !materialInputSession->resolving)
        finishMaterialPronunciationInput(false);
}

void MainComponent::finishLiveMaterialPicker(std::uint64_t serial, bool accepted, const juce::String& error)
{
    materialCandidatePreview.reset();
    auto& picker = liveMaterialPicker;
    if (picker.token.isEmpty() || picker.serial != serial) return;
    picker.error = error;
    if (accepted) picker.state = project.revisionNumber() != picker.revision ? "committed" : "unchanged";
    else picker.state = error.isEmpty() ? "closed" : "failed";
}

juce::var MainComponent::liveMaterialChoice(const juce::String& action, const juce::var& args, juce::String& error)
{
    const auto session = materialInputSession;
    auto& picker = liveMaterialPicker;
    const auto reject = [&](const juce::String& reason) -> juce::var { error = reason; return {}; };
    if (action == "open")
    {
        if (!session || session->action != MaterialInputAction::replace) return reject("Picker did not open");
        picker = {};
        picker.serial = session->serial;
        picker.revision = project.revisionNumber();
        picker.document = args["document_id"].toString();
        picker.token = juce::Uuid().toString();
        picker.noteId = session->noteId;
    }
    else if (picker.token.isEmpty() || picker.token != args["picker_id"].toString()
             || picker.document != args["document_id"].toString())
        return reject("STALE_PICKER");

    auto result = juce::var(new juce::DynamicObject());
    auto* out = result.getDynamicObject();
    out->setProperty("picker_id", picker.token);
    out->setProperty("note_id", picker.noteId);
    out->setProperty("revision", juce::int64(project.revisionNumber()));
    if (!session || session->serial != picker.serial || !session->active)
    {
        if (action != "list") return reject("STALE_PICKER");
        out->setProperty("state", picker.state.isEmpty() ? juce::String("closed") : picker.state);
        out->setProperty("committed", picker.state == "committed");
        out->setProperty("error", picker.error);
        return result;
    }
    auto* box = session->picker.getComponent();
    const bool ready = session->ready && (session->backgroundOnly || box) && !session->resolving;
    out->setProperty("background", session->backgroundOnly);
    const auto query = box ? box->queryEditor().getText().trim() : session->query;
    out->setProperty("query", query);
    out->setProperty("state", session->resolving ? "applying" : ready ? "ready" : "loading");
    out->setProperty("committed", false);
    if (action == "open") return result;
    if (action == "close" && !session->resolving)
    {
        finishMaterialPronunciationInput(false);
        out->setProperty("state", "closed");
        return result;
    }
    if (!ready)
    {
        if (action != "list") return reject("PICKER_NOT_READY");
        return result;
    }
    const auto count = session->backgroundOnly ? int(session->ranked.size()) : box->visibleCandidateCount();
    const auto total = query.isEmpty() ? std::min(200, count) : count;
    const auto rowAt = [&](int row) -> const MaterialPronunciationCandidate&
    {
        if (session->backgroundOnly)
            return session->candidates.at(session->ranked.at(static_cast<std::size_t>(row)));
        return box->visibleCandidate(row);
    };
    // Tokens bind both the actual recording and the current visible row. If the
    // user changes the filter or reopens the popup an old click cannot retarget.
    const auto token = [&](int row)
    {
        const auto& candidate = rowAt(row);
        const auto key = picker.token + "\n" + query + "\n" + candidate.audio.getFullPathName() + "\n"
            + candidate.audioId + "\n" + candidate.regionId + "\n" + candidate.alias;
        return juce::String(row) + "-" + juce::SHA256(key.toRawUTF8(), key.getNumBytesAsUTF8()).toHexString();
    };
    if (action == "list")
    {
        const double start = double(args.getProperty("offset", 0));
        const double size = double(args.getProperty("limit", 16));
        if (start < 0 || size < 1 || size > 64) return reject("Expected offset >= 0 and limit 1..64");
        const int offset = int(std::min(double(total), start));
        const int end = offset + std::min(total - offset, int(size));
        juce::Array<juce::var> rows;
        for (int i = offset; i < end; ++i)
        {
            const auto& row = rowAt(i);
            auto item = juce::var(new juce::DynamicObject());
            auto* data = item.getDynamicObject();
            data->setProperty("candidate_id", token(i));
            data->setProperty("audio_id", row.audioId);
            data->setProperty("region_id", row.regionId);
            data->setProperty("alias", row.alias);
            data->setProperty("recording", row.audio.getFileName());
            data->setProperty("source_start", row.startSeconds);
            data->setProperty("source_end", row.endSeconds);
            data->setProperty("transition", row.pronunciationKind == PronunciationKind::transition);
            rows.add(item);
        }
        out->setProperty("total", total);
        out->setProperty("next_offset", end < total ? juce::var(end) : juce::var());
        out->setProperty("candidates", rows);
        return result;
    }
    if (picker.revision != project.revisionNumber()) return reject("STALE_REVISION: reopen the picker");
    if (pianoRoll.selectedNoteIds() != std::vector<juce::String>{session->noteId})
        return reject("STALE_SELECTION: reopen the picker");
    const auto id = args["candidate_id"].toString();
    const auto index = id.getIntValue();
    if (id.isEmpty() || !juce::isPositiveAndBelow(index, total) || token(index) != id) return reject("STALE_CANDIDATE");
    const auto candidate = rowAt(index);
    if (box) box->highlightCandidate(index);
    if (action == "audition")
    {
        juce::String state;
        if (!previewMaterialCandidate(candidate, state)) return reject("Source preview unavailable");
        out->setProperty("state", state);
    }
    else if (action == "choose")
    {
        materialCandidatePreview.reset();
        chooseMaterialPronunciation(session, candidate);
        if (!session->active || !session->resolving)
            return reject(picker.error.isEmpty() ? juce::String("Picker could not accept this candidate") : picker.error);
        out->setProperty("state", "applying");
    }
    else return reject("Invalid material picker action");
    return result;
}
