// Tuning favourites: MainComponent owns the library file; ProjectModel owns the
// two writers (captureTuningFragment / applyTuningFragment). Included at the end
// of MainComponent.cpp.
namespace hachi
{
juce::File MainComponent::tuningFragmentLibraryFile() const
{
    // Beside the preferences file, so tests and users each get their own library
    // exactly as they get their own preferences (HACHI_TEST_SETTINGS_DIR).
    return preferences ? preferences->getFile().getSiblingFile("tuning-fragments.json") : juce::File{};
}

const TrackData* MainComponent::trackOfNote(const ProjectData& data, const juce::String& noteId) const
{
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
        {
            for (const auto& note : clip.notes) if (note.id == noteId) return &track;
            for (const auto& part : clip.parts) for (const auto& note : part.notes) if (note.id == noteId) return &track;
        }
    return nullptr;
}

bool MainComponent::captureTuningFragmentNamed(const std::vector<juce::String>& noteIds,
    const juce::String& name, juce::String& error)
{
    error.clear();
    if (noteIds.empty()) { error = "Select at least one note to capture"; return false; }
    const auto data = project.snapshot();
    const auto* track = trackOfNote(data, noteIds.front());
    if (!track) { error = "The selected note no longer exists"; return false; }
    for (const auto& id : noteIds)
        if (trackOfNote(data, id) != track) { error = "A favourite is captured from one track at a time"; return false; }
    ProjectData fragment; juce::StringArray files, audios;
    if (!project.captureTuningFragment(track->id, noteIds, fragment, files, audios, error)) return false;
    // Summary and span for the list, computed from the captured content itself.
    juce::StringArray labels; double first = 0, last = 0; bool any = false;
    for (const auto& clip : fragment.tracks.front().clips)
    {
        const auto visit = [&](const NoteData& note, double origin)
        {
            labels.add(note.label);
            const auto from = origin + note.startSeconds, to = from + note.durationSeconds;
            if (!any) { first = from; last = to; any = true; }
            first = std::min(first, from); last = std::max(last, to);
        };
        for (const auto& note : clip.notes) visit(note, clip.startSeconds);
        for (const auto& part : clip.parts) for (const auto& note : part.notes) visit(note, clip.startSeconds + part.startSeconds);
    }
    ProjectModel codec; codec.resetDocument(fragment);
    const auto bytes = codec.serializeState();
    TuningFragment added;
    return TuningFragmentStore(tuningFragmentLibraryFile()).add(name, bytes, labels.size(),
        any ? last - first : 0.0, files, audios, labels.joinIntoString(" ").substring(0, 120), added, error);
}

bool MainComponent::applyTuningFragmentById(const juce::String& fragmentId,
    const juce::String& contextNoteId, double atSeconds, juce::String& error)
{
    error.clear();
    std::vector<TuningFragment> stored;
    if (!TuningFragmentStore(tuningFragmentLibraryFile()).load(stored, error)) return false;
    const auto found = std::find_if(stored.begin(), stored.end(), [&](const auto& f) { return f.id == fragmentId; });
    if (found == stored.end()) { error = "That favourite no longer exists"; return false; }
    // Never re-point a favourite at recordings that are gone: report, do not apply.
    if (const auto missing = TuningFragmentStore::missingSources(*found); !missing.isEmpty())
    { error = strings.text("fragment.missingSources") + "\n" + missing.joinIntoString("\n"); return false; }
    juce::MemoryBlock bytes;
    if (!TuningFragmentStore::payloadBytes(*found, bytes)) { error = "That favourite's payload is damaged"; return false; }
    ProjectModel reader;
    if (!reader.loadSerializedState(bytes, juce::File{}, error)) return false;
    const auto data = project.snapshot();
    const auto* track = trackOfNote(data, contextNoteId);
    if (!track) { error = "The target note no longer exists"; return false; }
    const auto placed = project.applyTuningFragment(reader.snapshot(), track->id, atSeconds, error);
    if (placed.isEmpty()) return false;
    pianoRoll.refreshFromModel();
    pianoRoll.repaint();
    return true;
}

bool MainComponent::removeTuningFragmentById(const juce::String& fragmentId, juce::String& error)
{
    return TuningFragmentStore(tuningFragmentLibraryFile()).remove(fragmentId, error);
}

void MainComponent::promptCaptureTuningFragment(const std::vector<juce::String>& noteIds)
{
    const auto data = project.snapshot();
    juce::StringArray labels;
    for (const auto& id : noteIds)
        for (const auto& track : data.tracks) for (const auto& clip : track.clips)
        {
            for (const auto& note : clip.notes) if (note.id == id) labels.add(note.label);
            for (const auto& part : clip.parts) for (const auto& note : part.notes) if (note.id == id) labels.add(note.label);
        }
    auto suggested = labels.joinIntoString(" ").trim().substring(0, 48);
    if (suggested.isEmpty()) suggested = strings.text("fragment.nameTitle");
    auto* window = new juce::AlertWindow(strings.text("fragment.nameTitle"), strings.text("fragment.namePrompt"),
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor("name", suggested);
    window->addButton(strings.text("fragment.save"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, noteIds](int result)
    {
        if (!safe || result != 1) return;
        juce::String error;
        if (!safe->captureTuningFragmentNamed(noteIds, window->getTextEditorContents("name"), error) && error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                safe->strings.text("fragment.failed"), error);
    }), true);
}
}
