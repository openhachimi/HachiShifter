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
    ProjectData phrase;if(!collection::restore(tuningFragmentLibraryFile(),fragmentId,phrase,error))return false;
    const auto data = project.snapshot();
    const auto* track = trackOfNote(data, contextNoteId);
    if (!track) { error = "The target note no longer exists"; return false; }
    const auto placed = project.applyTuningFragment(phrase, track->id, atSeconds, error);
    if (placed.isEmpty()) return false;
    pianoRoll.refreshFromModel();
    pianoRoll.repaint();
    return true;
}

bool MainComponent::removeTuningFragmentById(const juce::String& fragmentId, juce::String& error)
{
    return TuningFragmentStore(tuningFragmentLibraryFile()).remove(fragmentId, error);
}

void MainComponent::refreshMaterialCollections()
{
    const auto library=tuningFragmentLibraryFile();juce::Component::SafePointer<MainComponent> safe(this);
    ownedAnnotationExecutor()([safe,library]{
        std::vector<TuningFragment> entries;juce::String error;TuningFragmentStore(library).load(entries,error);
        std::vector<AssetManagerComponent::CollectionRow> rows;
        for(auto it=entries.rbegin();it!=entries.rend();++it)
            rows.push_back({it->id,it->name,it->kind+" · "+it->storage+" · "+juce::String(it->noteCount)+" · "+juce::String(it->capturedSeconds,2)+" s  "+it->tags+"  "+it->summary});
        juce::MessageManager::callAsync([safe,rows=std::move(rows),error]()mutable{
            if(!safe||safe->closingUI||!safe->assetManager)return;
            if(error.isNotEmpty())safe->showStatusText(error,8000);else safe->assetManager->setCollectionRows(std::move(rows));
        });
    });
}
void MainComponent::placeMaterialCollection(juce::String id,juce::String lane,double seconds)
{
    if(closingUI||importInProgress||exportBlocksProjectEdits()||sourceEditActive)return;
    const auto serial=project.documentIdentity(),revision=project.revisionNumber();const auto library=tuningFragmentLibraryFile();
    juce::Component::SafePointer<MainComponent> safe(this);
    ownedAnnotationExecutor()([safe,id,lane,seconds,serial,revision,library]{
        ProjectData data;juce::String error;
        if(!collection::restore(library,id,data,error)&&error.isEmpty())error="Cannot read favourite";
        juce::MessageManager::callAsync([safe,lane,seconds,serial,revision,data=std::move(data),error]()mutable{
            if(!safe||safe->closingUI)return;
            if(safe->project.documentIdentity()!=serial||safe->project.revisionNumber()!=revision||safe->exportBlocksProjectEdits()||safe->sourceEditActive)error="Project changed; drop the favourite again";
            if(error.isNotEmpty()){safe->showStatusText(error,8000);return;}
            const auto placed=safe->project.applyTuningFragment(data,lane,seconds,error);
            if(placed.isEmpty())safe->showStatusText(error,8000);else safe->focusClip(placed);
        });
    });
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
    window->addTextEditor("tags",{},I18n::pairText("标签","Tags",strings.getLanguage()));
    window->addComboBox("storage",{I18n::pairText("托管录音副本","Managed copy",strings.getLanguage()),I18n::pairText("引用原始录音","Reference original",strings.getLanguage())});
    window->getComboBoxComponent("storage")->setSelectedId(1);
    const auto serial=project.documentIdentity(),revision=project.revisionNumber();
    window->addButton(strings.text("fragment.save"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe(this);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, noteIds,serial,revision](int result)
    {
        if (!safe || result != 1) return;
        if(safe->project.documentIdentity()!=serial||safe->project.revisionNumber()!=revision){safe->showStatusText("Project changed; select again",6000);return;}
        const auto name=window->getTextEditorContents("name"),tags=window->getTextEditorContents("tags");
        const bool managed=window->getComboBoxComponent("storage")->getSelectedId()==1;
        ProjectData phrase;juce::StringArray files,audios;juce::String error;
        const auto snapshot=safe->project.snapshot();const auto* t=safe->trackOfNote(snapshot,noteIds.front());
        if(!t||!safe->project.captureTuningFragment(t->id,noteIds,phrase,files,audios,error)){safe->showStatusText(error,6000);return;}
        safe->ownedAnnotationExecutor()([safe,phrase=std::move(phrase),name,tags,managed,library=safe->tuningFragmentLibraryFile()]()mutable{
            TuningFragment added;juce::String issue;const bool saved=collection::store(library,std::move(phrase),name,"performance",managed,tags,added,issue);
            juce::MessageManager::callAsync([safe,saved,issue]{if(!safe||safe->closingUI)return;
                if(saved){safe->refreshMaterialCollections();safe->showStatusText(I18n::pairText("已收藏乐句","Phrase saved",safe->strings.getLanguage()),4000);}
                else safe->showStatusText(issue,8000);});
        });
    }), true);
}
}
