#include "MaterialCollection.h"

namespace hachi
{
juce::File MainComponent::tuningFragmentLibraryFile() const
{
    return preferences ? preferences->getFile().getSiblingFile("tuning-fragments.json") : juce::File{};
}

void MainComponent::collectionStatus(const juce::String& message)
{
    auto text = message;
    if (message.startsWith("Missing or modified collection recording: "))
        text = strings.text("asset.collection.missing") + " " + message.fromFirstOccurrenceOf(": ", false, false);
    if (message.startsWith("Preview requires a recording")) text = strings.text("asset.collection.tooLong");
    if (message == "Select an editable native tuning track") text = strings.text("asset.collection.target");
    statusLabel.setText(text, juce::dontSendNotification);
    sourcePitchStatusUntil = juce::Time::getMillisecondCounterHiRes() + 6500.;
}

// Queue reads with writes so that a refresh following a capture sees that capture.
// All worker inputs are detached from the editor. Only completions touch live UI.
void MainComponent::enqueueCollection(CollectionTask task, std::shared_ptr<std::atomic_bool> cancel)
{
    if (closingUI || !preferences) return;
    const juce::Component::SafePointer<MainComponent> safe(this);
    collectionWorkers.addJob([safe, file = tuningFragmentLibraryFile(), task = std::move(task), cancel]
    {
        if (cancel && cancel->load()) return;
        juce::String error;
        CollectionCompletion done;
        try { done = task(file, error); }
        catch (...) { done = {}; }
        juce::MessageManager::callAsync([safe, cancel, error, done = std::move(done)]
        {
            if (!safe || safe->closingUI || (cancel && cancel->load())) return;
            if (cancel && cancel == safe->collectionPreviewCancel) safe->collectionPreviewCancel.reset();
            if (!done || error.isNotEmpty())
                safe->collectionStatus(error.isNotEmpty() ? error : safe->strings.text("asset.collection.failed"));
            else done(*safe);
        });
    });
}

void MainComponent::setupMaterialCollections()
{
    assetManager->onCollectionRefresh = [this] { refreshMaterialCollections(); };
    assetManager->onCollectSelection = [this] { collectSelectedPhrase(); };
    assetManager->onPlaceCollection = [this](juce::String id)
    {
        stopCollectionPreview();
        placeCollection(id, audio.position(), selectedTrackId);
    };
    assetManager->onPreviewCollection = [this](juce::String id) { previewCollection(id); };
    assetManager->onCollectRecording = [this](auto selection, bool managed)
    {
        enqueueCollection([selection, managed](const auto& library, auto& error) -> CollectionCompletion
        {
            ProjectData phrase;
            TuningFragment item;
            if (!collection::fromRecording(selection.audio, selection.root, selection.audioVariantId,
                                            selection.regionIds, phrase, error)) return {};
            const auto raw = selection.regionIds.isEmpty();
            if (!collection::store(library, std::move(phrase), {}, raw ? "raw" : "segmented",
                                   managed, {}, item, error)) return {};
            return [name = item.name](MainComponent& host)
            {
                host.refreshMaterialCollections();
                host.collectionStatus(host.strings.text("asset.collection.saved") + "  " + name);
            };
        });
    };
    assetManager->onRemoveCollection = [this](juce::String id)
    {
        confirmDestructive(strings.text("asset.collection.remove"), [this, id]
        {
            stopCollectionPreview();
            enqueueCollection([id](const auto& library, auto& error) -> CollectionCompletion
            {
                if (!TuningFragmentStore(library).remove(id, error)) return {};
                return [](MainComponent& host) { host.refreshMaterialCollections(); };
            });
        }, strings.text("asset.collection.confirmRemove"), strings.text("asset.collection.remove"));
    };
}

void MainComponent::refreshMaterialCollections()
{
    enqueueCollection([](const auto& library, auto& error) -> CollectionCompletion
    {
        std::vector<TuningFragment> entries;
        if (!TuningFragmentStore(library).load(entries, error)) return {};
        for (auto& entry : entries) entry.payloadBase64.clear();
        return [entries = std::move(entries)](MainComponent& host)
        {
            if (!host.assetManager) return;
            std::vector<AssetManagerComponent::CollectionRow> rows;
            for (auto i = entries.rbegin(); i != entries.rend(); ++i)
            {
                const auto kind = i->kind == "raw" ? "asset.collection.raw"
                    : i->kind == "segmented" ? "asset.collection.segmented" : "asset.collection.performance";
                auto detail = host.strings.text(kind) + " · "
                    + host.strings.text(i->storage == "managed" ? "asset.collection.managed" : "asset.collection.reference")
                    + " · " + juce::String(i->capturedSeconds, 2) + " s  " + i->tags + "  " + i->summary;
                rows.push_back({i->id, i->name, detail});
            }
            host.assetManager->setCollectionRows(std::move(rows));
        };
    });
}

void MainComponent::collectSelectedPhrase()
{
    const auto ids = pianoRoll.selectedNoteIds();
    const auto state = project.readSnapshot();
    if (ids.empty() || sourceEditActive || std::none_of(state->tracks.begin(), state->tracks.end(), [&](const auto& t)
        { return t.id == selectedTrackId && trackShowsAllNativeRegions(t) && !t.referenceOnly; }))
        return collectionStatus(strings.text("asset.collection.select"));

    auto* dialog = new juce::AlertWindow(strings.text("asset.collection.save"), {}, juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor("name", {}, strings.text("asset.collection.name"));
    dialog->addTextEditor("tags", {}, strings.text("asset.collection.tags"));
    dialog->addComboBox("storage", {strings.text("asset.collection.managed"), strings.text("asset.collection.reference")},
                        strings.text("asset.collection.storage"));
    dialog->getComboBoxComponent("storage")->setSelectedId(1, juce::dontSendNotification);
    dialog->addButton(strings.text("asset.collection.save"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    const juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe, dialog, state, track = selectedTrackId, ids](int result)
        {
            std::unique_ptr<juce::AlertWindow> cleanup(dialog);
            if (!safe || !result) return;
            const auto name = dialog->getTextEditorContents("name");
            const auto tags = dialog->getTextEditorContents("tags");
            const bool managed = dialog->getComboBoxComponent("storage")->getSelectedId() == 1;
            safe->enqueueCollection([state, track, ids, name, tags, managed](const auto& library, auto& error) -> CollectionCompletion
            {
                ProjectData data;
                TuningFragment item;
                if (!ProjectModel::captureTuningFragment(*state, track, ids, data, error)
                    || !collection::store(library, std::move(data), name, "performance", managed, tags, item, error)) return {};
                return [title = item.name](MainComponent& host)
                {
                    host.refreshMaterialCollections();
                    host.collectionStatus(host.strings.text("asset.collection.saved") + "  " + title);
                };
            });
        }), false);
}

void MainComponent::placeCollection(const juce::String& id, double seconds, const juce::String& trackId)
{
    if (communityDatasetImportBlocksProjectEdits() || id.isEmpty()) return;
    if (sourceEditActive) return collectionStatus(strings.text("asset.collection.sourceEdit"));
    const auto data = project.readSnapshot();
    if (std::none_of(data->tracks.begin(), data->tracks.end(), [&](const auto& t)
        { return t.id == trackId && trackShowsAllNativeRegions(t) && !t.referenceOnly; }))
        return collectionStatus(strings.text("asset.collection.target"));
    stopCollectionPreview();
    enqueueCollection([id, trackId, seconds, revision = project.revisionNumber()](const auto& library, auto& error) -> CollectionCompletion
    {
        auto phrase = std::make_shared<ProjectData>();
        if (!collection::restore(library, id, *phrase, error)) return {};
        return [trackId, seconds, revision, phrase](MainComponent& host)
        {
            if (host.communityDatasetImportBlocksProjectEdits() || host.sourceEditActive || host.project.revisionNumber() != revision)
                return host.collectionStatus(host.strings.text("asset.collection.changed"));
            juce::String message;
            const auto clip = host.project.applyTuningFragment(*phrase, trackId, std::max(0., seconds), message);
            if (clip.isEmpty()) return host.collectionStatus(message);
            host.focusClip(clip, true);
            host.collectionStatus(host.strings.text("asset.collection.placed"));
        };
    });
}

void MainComponent::stopCollectionPreview()
{
    if (collectionPreviewCancel) collectionPreviewCancel->store(true);
    collectionPreviewCancel.reset();
    if (playingAiAudition || collectionPlaybackFile)
    {
        playingAiAudition = false;
        audio.clearAuditionFile();
        collectionPlaybackFile.reset();
    }
}

void MainComponent::previewCollection(const juce::String& id)
{
    const bool stopping = collectionPlaybackFile || collectionPreviewCancel;
    stopCollectionPreview();
    if (id.isEmpty() || stopping) return;
    if (sourceEditActive) return collectionStatus(strings.text("asset.collection.sourceEdit"));
    stopPlayback();
    stopOtoPreviews();
    collectionStatus(strings.text("asset.collection.preparing"));
    collectionPreviewCancel = std::make_shared<std::atomic_bool>(false);
    enqueueCollection([id, cancel = collectionPreviewCancel](const auto& library, auto& error) -> CollectionCompletion
    {
        auto wav = std::make_shared<juce::TemporaryFile>(".wav");
        if (!collection::audition(library, id, wav->getFile(), error, [cancel]{ return cancel->load(); })) return {};
        return [wav](MainComponent& host)
        {
            if (host.sourceEditActive || host.audio.isPlaying() || host.playWhenRenderReady) return;
            if (!host.audio.setAuditionFile(wav->getFile())) return host.collectionStatus(host.strings.text("asset.collection.failed"));
            host.collectionPlaybackFile = wav;
            host.audio.play();
            host.collectionStatus(host.strings.text("asset.collection.preview"));
        };
    }, collectionPreviewCancel);
}
}
