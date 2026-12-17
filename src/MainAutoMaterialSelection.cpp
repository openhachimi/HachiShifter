#include "MainComponent.h"
#include "NativeAutoMaterialIndex.h"
#include "MaterialSourceAnalysisCache.h"
#include <algorithm>
#include <atomic>
#include <exception>
#include <set>

namespace hachi
{
namespace
{
juce::StringArray explicitMaterialFolders(const AssetManagerComponent* manager,const juce::PropertiesFile* preferences)
{
    if(manager)return manager->registeredMaterialRoots();
    juce::StringArray roots;if(preferences)for(const auto& line:juce::StringArray::fromLines(preferences->getValue("assets.materialFolders")))
    {const auto tab=line.indexOfChar('\t');const auto path=(tab>=0?line.substring(0,tab):line).trim();if(path.isNotEmpty())roots.addIfNotAlreadyThere(path);}
    return roots;
}
bool containsMaterialFolder(const juce::StringArray& roots,const juce::File& root)
{for(const auto& path:roots)if(juce::File(path)==root)return true;return false;}
// Registration stays an explicit act. A root that this project itself names is
// offered as a clearly-marked candidate so the user does not have to hunt for it
// in the asset manager; choosing it performs the normal registration below.
juce::StringArray projectMaterialFolderHints(const ProjectData& data)
{
    juce::StringArray hints;
    for(const auto& track:data.tracks)
        if(!track.accompaniment&&!trackIsDiffSinger(track)&&track.voicebankDirectory!=juce::File{}
            &&track.voicebankDirectory.isDirectory())
            hints.addIfNotAlreadyThere(track.voicebankDirectory.getFullPathName());
    return hints;
}
class AutoMaterialSelectionPanel final : public juce::Component, private juce::Timer
{
public:
    std::function<void()> onPreview, onApply, onCancel, onTick;
    std::function<void(const juce::File&)> onFolderChosen;
    std::function<void(bool)> onConnectionPolicyChanged,onContinuityChanged,onImportPromptChanged,onRecoveryChanged;
    void setRecovery(bool value){recoverPronunciations.setToggleState(value,juce::dontSendNotification);}
    std::function<void(double)> onGlideAmplitudeChanged;
    std::function<void(const juce::File&)> onUtauOtoChosen;
    void setUtauOto(const juce::File& file)
    {utauOto=file;utauOtoButton.setTooltip(file.getFullPathName());}
    juce::File utauOto;juce::TextButton utauOtoButton;
    std::shared_ptr<juce::FileChooser> otoChooser;
    void setOperationOptions(bool continuity,bool prompt,double glide)
    {automaticContinuity.setToggleState(continuity,juce::dontSendNotification);
        promptAfterImport.setToggleState(prompt,juce::dontSendNotification);
        glideAmplitude.setValue(glide*100.,juce::dontSendNotification);}
    [[nodiscard]] bool continuityEnabled()const{return automaticContinuity.getToggleState();}
    [[nodiscard]] double glideScale()const{return glideAmplitude.getValue()/100.;}
    void chooseContinuity(bool value){automaticContinuity.setToggleState(value,juce::dontSendNotification);if(onContinuityChanged)onContinuityChanged(value);}
    void chooseGlideScale(double value){glideAmplitude.setValue(value*100.,juce::sendNotificationSync);}
    [[nodiscard]] bool rebuildSelectedConnections() const {return rebuildConnections.getToggleState();}
    void setRegisteredFolders(const juce::StringArray& paths,I18n& strings,
        const juce::StringArray& projectHints = {})
    {
        registeredFolders=paths;projectOnlyFolders.clear();folder.clear(juce::dontSendNotification);
        int id=0;
        for(const auto& path:paths)
        {
            const juce::File f(path);
            folder.addItem(f.getFileName()+" — "+f.getFullPathName(),++id);
        }
        for(const auto& path:projectHints)
        {
            if(paths.contains(path))continue;
            const juce::File f(path);
            projectOnlyFolders.add(path);
            folder.addItem(f.getFileName()+" — "+f.getFullPathName()+" "
                +strings.text("autoMaterial.projectFolderNotRegistered"),++id);
        }
        folder.setTextWhenNothingSelected(strings.text("autoMaterial.chooseFolder"));
        folder.onChange=[this]{const auto index=folder.getSelectedId()-1;
            const auto count=registeredFolders.size();
            if(index<0)return;
            const auto path=index<count?registeredFolders[index]:projectOnlyFolders[index-count];
            if(onFolderChosen)onFolderChosen(juce::File(path));};
        previewButton.setEnabled(false);
    }
    void selectFolder(const juce::File& root)
    {for(int i=0;i<registeredFolders.size();++i)if(juce::File(registeredFolders[i])==root){folder.setSelectedId(i+1);break;}}
    [[nodiscard]] bool folderChosen() const {return folder.getSelectedId()>0;}
    explicit AutoMaterialSelectionPanel(I18n& strings)
    {
        title.setText(strings.text("autoMaterial.title"), juce::dontSendNotification);
        timing.setText(strings.text("autoMaterial.timing"), juce::dontSendNotification);
        rebuildConnections.setButtonText(strings.text("autoMaterial.rebuildConnections"));
        rebuildConnections.setTooltip(strings.text("autoMaterial.rebuildConnectionsHelp"));
        rebuildConnections.onClick=[this]{if(onConnectionPolicyChanged)onConnectionPolicyChanged(rebuildConnections.getToggleState());};
        utauOtoButton.setButtonText(strings.text("autoMaterial.utauReferenceOto"));
        utauOtoButton.onClick=[this]
        {
            otoChooser=std::make_shared<juce::FileChooser>("UTAU reference oto.ini",utauOto,"oto.ini");
            const auto chooser=otoChooser;juce::Component::SafePointer<AutoMaterialSelectionPanel> safe(this);
            chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,[safe,chooser](const auto& selected)
            {if(!safe)return;const auto file=selected.getResult();if(file!=juce::File{}){safe->setUtauOto(file);if(safe->onUtauOtoChosen)safe->onUtauOtoChosen(file);}});
        };
        recoverPronunciations.setButtonText(strings.text("autoMaterial.recoverPronunciations"));
        recoverPronunciations.setTooltip(strings.text("autoMaterial.recoverPronunciationsHelp"));
        recoverPronunciations.onClick=[this]{if(onRecoveryChanged)onRecoveryChanged(recoverPronunciations.getToggleState());};
        automaticContinuity.setButtonText(strings.text("autoMaterial.automaticContinuity"));
        automaticContinuity.setTooltip(strings.text("autoMaterial.automaticContinuityHelp"));
        automaticContinuity.onClick=[this]{if(onContinuityChanged)onContinuityChanged(automaticContinuity.getToggleState());};
        promptAfterImport.setButtonText(strings.text("autoMaterial.promptAfterImport"));
        promptAfterImport.setTooltip(strings.text("autoMaterial.promptAfterImportHelp"));
        promptAfterImport.onClick=[this]{if(onImportPromptChanged)onImportPromptChanged(promptAfterImport.getToggleState());};
        glideLabel.setText(strings.text("autoMaterial.glideAmplitude"),juce::dontSendNotification);
        glideAmplitude.setRange(0,100,1);glideAmplitude.setValue(100);
        glideAmplitude.setTextValueSuffix(" %");glideAmplitude.setSliderStyle(juce::Slider::LinearHorizontal);
        glideAmplitude.setTextBoxStyle(juce::Slider::TextBoxRight,false,64,24);
        glideAmplitude.setTooltip(strings.text("autoMaterial.glideAmplitudeHelp"));
        glideAmplitude.onValueChange=[this]{if(onGlideAmplitudeChanged)onGlideAmplitudeChanged(glideScale());};
        previewButton.setButtonText(strings.text("autoMaterial.preview")); applyButton.setButtonText(strings.text("autoMaterial.apply"));
        cancelButton.setButtonText(strings.text("autoMaterial.cancel"));
        for (auto* c : std::vector<juce::Component*> {&title, &timing, &folder, &rebuildConnections,&automaticContinuity,&promptAfterImport,&recoverPronunciations,&utauOtoButton,&glideLabel,&glideAmplitude, &details, &previewButton, &applyButton, &cancelButton}) addAndMakeVisible(c);
        details.setMultiLine(true); details.setReadOnly(true); details.setScrollbarsShown(true); details.setCaretVisible(false);
        details.setColour(juce::TextEditor::backgroundColourId, Palette::background);
        details.setColour(juce::TextEditor::textColourId, Palette::heading);
        details.setFont(juce::Font(14.f));
        previewButton.onClick = [this] { if (onPreview) onPreview(); };
        applyButton.onClick = [this] { if (onApply) onApply(); };
        cancelButton.onClick = [this] {
            if (onCancel) onCancel();
            if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->setVisible(false);
        };
        applyButton.setEnabled(false); setSize(1020, 680); startTimer(150);
    }
    ~AutoMaterialSelectionPanel() override { stopTimer(); if (onCancel) onCancel(); }
    void resized() override
    {
        auto area = getLocalBounds().reduced(16);
        title.setBounds(area.removeFromTop(28));folder.setBounds(area.removeFromTop(32));area.removeFromTop(6);timing.setBounds(area.removeFromTop(44));
        auto optionRow=area.removeFromTop(30);automaticContinuity.setBounds(optionRow.removeFromLeft(optionRow.getWidth()/2));promptAfterImport.setBounds(optionRow);
        recoverPronunciations.setBounds(area.removeFromTop(28));
        utauOtoButton.setBounds(area.removeFromTop(28));
        auto glideRow=area.removeFromTop(30);glideLabel.setBounds(glideRow.removeFromLeft(180));glideAmplitude.setBounds(glideRow);
        rebuildConnections.setBounds(area.removeFromTop(30)); area.removeFromTop(8);
        auto buttons = area.removeFromBottom(36); cancelButton.setBounds(buttons.removeFromRight(120)); buttons.removeFromRight(8);
        applyButton.setBounds(buttons.removeFromRight(150)); buttons.removeFromRight(8); previewButton.setBounds(buttons.removeFromRight(150));
        area.removeFromBottom(10); details.setBounds(area);
    }
    void show(const juce::String& text, bool canApply, bool busy)
    { details.setText(text, false); applyButton.setEnabled(canApply && !busy && folderChosen()); previewButton.setEnabled(!busy&&folderChosen());folder.setEnabled(!busy);rebuildConnections.setEnabled(!busy);automaticContinuity.setEnabled(!busy);recoverPronunciations.setEnabled(!busy);utauOtoButton.setEnabled(!busy);glideAmplitude.setEnabled(!busy); }
    [[nodiscard]] juce::String displayedText() const { return details.getText(); }
    [[nodiscard]] bool applyEnabled() const { return applyButton.isEnabled(); }
    void clickApply() { if (applyButton.isEnabled() && onApply) onApply(); }
    void clickPreview() { if (previewButton.isEnabled() && onPreview) onPreview(); }
    void clickCancel() { if (onCancel) onCancel(); if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->setVisible(false); }
private:
    juce::Label title, timing;
    juce::ComboBox folder;
    juce::ToggleButton rebuildConnections,automaticContinuity,promptAfterImport,recoverPronunciations;
    juce::Label glideLabel;juce::Slider glideAmplitude;
    juce::StringArray registeredFolders;
    juce::StringArray projectOnlyFolders;
    juce::TextEditor details;
    juce::TextButton previewButton, applyButton, cancelButton;
    void timerCallback() override { if (onTick) onTick(); }
};
const TrackData* scopeTrack(const ProjectData& data, const juce::String& current, const std::vector<juce::String>& ids)
{
    const TrackData* result = nullptr;
    if (ids.empty()) { for (const auto& t : data.tracks) if (t.id == current) return &t; return nullptr; }
    std::set<juce::String> found;
    for (const auto& t : data.tracks) for (const auto& c : t.clips) for (const auto& n : c.notes)
        if (std::find(ids.begin(), ids.end(), n.id) != ids.end())
        { if ((result && result != &t) || !found.insert(n.id).second) return nullptr; result = &t; }
    return found.size() == ids.size() ? result : nullptr;
}
bool nativeScoreScope(const TrackData& track, const std::vector<juce::String>& ids)
{
    if (!trackShowsAllNativeRegions(track) || track.scoreReferenceOnly || track.pitchAlgorithm == PitchAlgorithm::utau || trackIsDiffSinger(track)) return false;
    bool any = false;
    for (const auto& parent : track.clips) for (const auto& note : parent.notes)
    {
        if (!ids.empty() && std::find(ids.begin(), ids.end(), note.id) == ids.end()) continue;
        const ClipData* source = parent.parts.empty() ? &parent : nullptr; int owners = 0;
        for (const auto& part : parent.parts) if (part.id == note.clipPartId) { source = &part; ++owners; }
        if (owners > 1 || !source || !(note.nativeScoreMaterialAligned || source->sourceFile == juce::File{}
            || source->sourceFile.hasFileExtension("ust;ustx;mid;midi"))) return false;
        any = true;
    }
    return any;
}
juce::String candidateKind(const NativeAutoMaterialIndex::Prepared& p, const native_auto_material::Step& step, size_t entry)
{
    if (step.candidateIndex < p.candidates.size() && p.candidates[step.candidateIndex].kind == native_auto_material::Kind::Chain) return "CHAIN";
    if (entry < p.facts.size() && p.facts[entry].kind.isNotEmpty()) return p.facts[entry].kind;
    if (step.candidateIndex < p.candidates.size()) switch (p.candidates[step.candidateIndex].kind)
    {
        case native_auto_material::Kind::VCV: return "VCV"; case native_auto_material::Kind::VV: return "VV";
        case native_auto_material::Kind::Start: return "START"; default: break;
    }
    return "CV";
}
juce::String previewText(const NativeAutoMaterialIndex::Prepared& p, const I18n& strings)
{
    juce::StringArray lines; size_t covered = 0, sung = 0;
    for (const auto& note : p.notes) if (!native_auto_material::isBarrier(note)) ++sung;
    for (const auto& step : p.plan.steps) covered += step.count;
    lines.add(strings.text("autoMaterial.coverage") + " " + juce::String(static_cast<int>(covered)) + "/" + juce::String(static_cast<int>(sung))
        + " | cost=" + juce::String(p.plan.totalCost, 4));
    if (p.plan.approximate) lines.add(strings.text("autoMaterial.approximate"));
    lines.add(strings.text("autoMaterial.timing")); lines.add(juce::String());
    for (size_t ni = 0; ni < p.notes.size(); ++ni)
    {
        const auto& note = p.notes[ni]; juce::String line = "[" + juce::String(static_cast<int>(ni + 1)) + "] " + note.id.substring(0, 256)
            + " | lyric=" + note.label.substring(0, 512) + " | midi=" + juce::String(note.midi, 3) + " | ";
        const native_auto_material::Step* selected = nullptr;
        for (const auto& step : p.plan.steps) if (ni >= step.start && ni < step.start + step.count) { selected = &step; break; }
        if (!selected)
        {
            line += native_auto_material::isBarrier(note) ? "BARRIER (unchanged)" : strings.text("autoMaterial.none");
            for (const auto& missing : p.plan.uncovered) if (missing.noteIndex == ni) line += " | " + missing.reason.substring(0, 1024);
            lines.add(line); continue;
        }
        const auto offset = ni - selected->start;
        if (offset >= selected->entryIndices.size() || selected->entryIndices[offset] >= p.catalogue.entries.size()) { lines.add(line + "INVALID preview entry"); continue; }
        const auto ei = selected->entryIndices[offset]; const auto& entry = p.catalogue.entries[ei];
        line += candidateKind(p, *selected, ei) + " | " + entry.audio.getRelativePathFrom(entry.root).substring(0, 512)
            + " | alias=" + entry.alias.substring(0, 512) + " | variant=" + entry.audioId.substring(0, 128)
            + " | cost=" + juce::String(selected->cost, 4);
        if (ei < p.facts.size())
        {
            line += " | risk="; const auto& flags = p.facts[ei].metrics.riskFlags;
            if (flags.empty()) line += "none declared (not measured quality)";
            for (size_t i = 0; i < flags.size() && i < 8; ++i) { if (i) line += ","; line += flags[i].substring(0, 128); }
            if (flags.size() > 8) line += ",...";
        }
        if (offset == 0 && selected->incomingBridge)
        {
            const auto bi = selected->incomingBridge->entryIndex;
            if (bi < p.catalogue.entries.size())
            {
                const auto& bridge = p.catalogue.entries[bi];
                line += " | VC/e_g=" + bridge.audio.getRelativePathFrom(bridge.root).substring(0, 512) + " / " + bridge.alias.substring(0, 256);
            }
        }
        lines.add(line);
    }
    lines.add(juce::String());
    for (const auto& warning : p.warnings) lines.add("warning: " + warning.substring(0, 2048));
    for (const auto& diagnostic : p.plan.diagnostics) lines.add((diagnostic.bridge ? "bridge rejected: " : "candidate rejected: ")
        + diagnostic.id.substring(0, 256) + " | " + diagnostic.reason.substring(0, 1024));
    if (p.plan.diagnosticsTruncated) lines.add("diagnostic display truncated by planner budget");
    return lines.joinIntoString("\n");
}
}

struct MainComponent::AutoMaterialSelectionState
{
    juce::Component::SafePointer<AutoMaterialSelectionPanel> panel;
    std::atomic<bool> cancelled {false};
    std::shared_ptr<std::atomic<bool>> jobCancel;
    std::shared_ptr<const NativeAutoMaterialIndex::Prepared> prepared; // immutable after worker completion
    juce::String trackId, gateOwner = "automatic-material-" + juce::Uuid().toString();
    std::vector<juce::String> noteIds;
    std::uint64_t expectedRevision = 0, expectedDocument = 0;
    bool running = false, committing = false, ready = false, committed = false;
    bool replaceSelectedConnections=false,automaticContinuity=true,recoverAvailablePronunciations=true;
    double glideAmplitude=1.0;
    int scheduledTickets = 0;
    juce::String preview, lastError;
    juce::File chosenFolder,utauReferenceOto;
    juce::StringArray registeredFolders;
    juce::StringArray projectFolderHints;
};

std::vector<MaterialPronunciationCatalog::Root> MainComponent::collectMaterialCatalogRoots(const ProjectData& data) const
{
    if (materialCatalogRootsForTest) return *materialCatalogRootsForTest;
    std::vector<MaterialPronunciationCatalog::Root> roots;
    // No filesystem probe on the message thread. Catalog verifies each root on
    // the same owned worker for manual and automatic entry points.
    for (const auto& t : data.tracks) if (t.voicebankDirectory != juce::File{}) roots.push_back({t.voicebankDirectory, t.utauMode, true});
    const auto registered=explicitMaterialFolders(assetManager.get(),preferences.get());
    for (const auto& path : registered)
    {
        const juce::File root(path);
        const auto existing=std::find_if(roots.begin(),roots.end(),[&](const auto& r){return r.folder==root;});
        if(existing==roots.end())roots.push_back({root,UtauMode::classic});
        else existing->optionalIfMissing=false; // explicitly registered roots are required
    }
    return roots;
}
bool MainComponent::automaticMaterialSelectionAvailable() const
{
    if (closingUI || importInProgress || exportBlocksProjectEdits() || projectRegistrationOperation || communityDatasetImportBlocksProjectEdits()) return false;
    auto data = project.snapshot(); auto ids = pianoRoll.selectedNoteIds();
    const auto* source=scopeTrack(data,selectedTrackId,ids);
    if(!source)return false;auto trackId=source->id;juce::String error;
    if(!ProjectModel::projectScoreReferenceTargets(data,trackId,ids,error))return false;
    const auto* track=scopeTrack(data,trackId,ids);
    return track && nativeScoreScope(*track, ids);
}
void MainComponent::cancelAutomaticMaterialSelection()
{
    const auto state = autoMaterialSelectionState;
    if (state) { state->cancelled = true; if (state->jobCancel) *state->jobCancel = true; }
    autoMaterialSelectionWindows.clear();
    drainAnnotationWorker(); // accepted worker closures finish before ProjectModel/Main teardown
    if (state) setAnnotationPublicationGate(state->gateOwner, false);
    autoMaterialSelectionState.reset();
}
void MainComponent::showAutomaticMaterialSelection(const std::vector<juce::String>& requested, bool explicitScope)
{
    if (closingUI) return;
    if (communityDatasetImportBlocksProjectEdits() || importInProgress || exportBlocksProjectEdits() || projectRegistrationOperation)
    { showError(strings.text("autoMaterial.busy")); return; }
    autoMaterialSelectionWindows.removeClosed();
    if (autoMaterialSelectionWindows.showExisting("automatic-material-selection")) return;
    auto state = std::make_shared<AutoMaterialSelectionState>();
    state->noteIds = explicitScope ? requested : pianoRoll.selectedNoteIds(); state->trackId = selectedTrackId;
    const auto wholeTrack=state->noteIds.empty();
    auto data = project.snapshot(); const auto* source=scopeTrack(data,state->trackId,state->noteIds);
    juce::String projectionError;
    if(source)state->trackId=source->id;
    const auto projected=source&&ProjectModel::projectScoreReferenceTargets(data,state->trackId,state->noteIds,projectionError);
    const auto* track=projected?scopeTrack(data,state->trackId,state->noteIds):nullptr;
    if (!track || !nativeScoreScope(*track, state->noteIds))
    { showError(strings.text("autoMaterial.none") + "\nNative score-backed/score-aligned notes on one non-UTAU track are required; physical tuning is unchanged."); return; }
    state->trackId = track->id;
    if(wholeTrack)state->noteIds.clear();
    state->registeredFolders=explicitMaterialFolders(assetManager.get(),preferences.get());
    state->projectFolderHints=projectMaterialFolderHints(data);
    autoMaterialSelectionState = state;
    juce::Component::SafePointer<MainComponent> safe(this);
    auto* panel = new AutoMaterialSelectionPanel(strings); state->panel = panel;
    panel->setRegisteredFolders(state->registeredFolders,strings,state->projectFolderHints);
    state->automaticContinuity=preferences?preferences->getBoolValue("native.autoMaterial.automaticContinuity",true):true;
    state->glideAmplitude=preferences?juce::jlimit(0.,1.,preferences->getDoubleValue("native.autoMaterial.glideAmplitude",1.)):1.;
    const auto promptAfterImport=preferences?preferences->getBoolValue("import.autoMaterialPrompt",false):false;
    panel->setOperationOptions(state->automaticContinuity,promptAfterImport,state->glideAmplitude);
    state->recoverAvailablePronunciations=preferences?preferences->getBoolValue("native.autoMaterial.recoverAvailablePronunciations",true):true;
    panel->setRecovery(state->recoverAvailablePronunciations);
    panel->onRecoveryChanged=[safe,state](bool value)
    {if(!safe||state->running||state->cancelled)return;state->recoverAvailablePronunciations=value;state->ready=false;state->prepared.reset();
        if(safe->preferences)safe->preferences->setValue("native.autoMaterial.recoverAvailablePronunciations",value);
        if(state->chosenFolder!=juce::File{})safe->previewAutomaticMaterialSelection(state);};
    pianoRoll.setAutomaticGlideAmplitude(state->glideAmplitude);
    if(preferences&&preferences->getValue("native.autoMaterial.utauReferenceOto").isNotEmpty())
        state->utauReferenceOto=juce::File(preferences->getValue("native.autoMaterial.utauReferenceOto"));
    panel->setUtauOto(state->utauReferenceOto);
    panel->onUtauOtoChosen=[safe,state](const juce::File& file)
    {if(!safe||state->running||state->cancelled)return;state->utauReferenceOto=file;state->ready=false;
        if(safe->preferences)safe->preferences->setValue("native.autoMaterial.utauReferenceOto",file.getFullPathName());
        if(state->chosenFolder!=juce::File{})safe->previewAutomaticMaterialSelection(state);};
    panel->onContinuityChanged=[safe,state](bool enabled)
    {if(safe&&!state->running&&!state->cancelled){state->automaticContinuity=enabled;state->ready=false;state->prepared.reset();
        if(safe->preferences)safe->preferences->setValue("native.autoMaterial.automaticContinuity",enabled);
        if(state->chosenFolder!=juce::File{})safe->previewAutomaticMaterialSelection(state);}};
    panel->onImportPromptChanged=[safe](bool enabled)
    {if(safe&&safe->preferences)safe->preferences->setValue("import.autoMaterialPrompt",enabled);};
    panel->onGlideAmplitudeChanged=[safe,state](double value)
    {if(safe&&!state->running&&!state->cancelled){state->glideAmplitude=value;state->ready=false;
        safe->pianoRoll.setAutomaticGlideAmplitude(value);
        if(safe->preferences)safe->preferences->setValue("native.autoMaterial.glideAmplitude",value);
        if(state->chosenFolder!=juce::File{})safe->previewAutomaticMaterialSelection(state);}};
    panel->onFolderChosen=[safe,state](const juce::File& folder)
    {
        if(!safe||safe->closingUI||state->cancelled||safe->autoMaterialSelectionState!=state||state->running)return;
        if(!containsMaterialFolder(explicitMaterialFolders(safe->assetManager.get(),safe->preferences.get()),folder))
        {
            // Only a root this project itself names may be registered here, and
            // only after the user picked it; no folder is registered implicitly.
            if(!state->projectFolderHints.contains(folder.getFullPathName()))
            {state->ready=false;state->panel->show(safe->strings.text("autoMaterial.folderNotRegistered"),false,false);return;}
            // The asset manager is the single registration writer.
            safe->ensureAssetManager();
            juce::String registrationError;
            if(!safe->assetManager||!safe->assetManager->registerMaterialRoot(folder,registrationError))
            {state->ready=false;state->panel->show(registrationError.isNotEmpty()?registrationError:safe->strings.text("autoMaterial.folderNotRegistered"),false,false);return;}
            state->registeredFolders=safe->assetManager->registeredMaterialRoots();
            state->projectFolderHints.removeString(folder.getFullPathName());
        }
        state->chosenFolder=folder;state->ready=false;state->prepared.reset();
        safe->previewAutomaticMaterialSelection(state);
    };
    panel->onConnectionPolicyChanged=[safe,state](bool allowed){if(safe&&!state->running&&!state->cancelled){state->replaceSelectedConnections=allowed;state->ready=false;if(state->chosenFolder!=juce::File{})safe->previewAutomaticMaterialSelection(state);}};
    panel->onPreview = [safe, state] { if (safe) safe->previewAutomaticMaterialSelection(state); };
    panel->onApply = [safe, state] { if (safe) safe->applyAutomaticMaterialSelection(state); };
    panel->onCancel = [state] { state->cancelled = true; if (state->jobCancel) *state->jobCancel = true; state->ready = false; };
    panel->onTick = [safe, state] {
        if (!safe || state->cancelled || !state->panel || state->running || !state->ready) return;
        if (safe->project.revisionNumber() != state->expectedRevision)
        { state->ready = false; state->panel->show(safe->strings.text("autoMaterial.stale") + "\n\n" + state->preview, false, false); }
    };
    juce::DialogWindow::LaunchOptions options; options.dialogTitle = strings.text("autoMaterial.title"); options.dialogBackgroundColour = Palette::panel;
    options.escapeKeyTriggersCloseButton = true; options.useNativeTitleBar = true; options.resizable = true; options.content.setOwned(panel);
    if (auto* window = autoMaterialSelectionWindows.show(options, "automatic-material-selection")) window->setResizeLimits(760, 440, 1800, 1400);
    panel->show(strings.text(state->registeredFolders.isEmpty()?"autoMaterial.noRegisteredFolder":"autoMaterial.chooseFolderHelp"),false,false);
}
void MainComponent::previewAutomaticMaterialSelection(const std::shared_ptr<AutoMaterialSelectionState>& state)
{
    if (closingUI || autoMaterialSelectionState != state || state->cancelled || state->running || !state->panel) return;
    if (communityDatasetImportBlocksProjectEdits() || importInProgress || exportBlocksProjectEdits() || projectRegistrationOperation)
    { state->panel->show(strings.text("autoMaterial.busy"), false, false); return; }
    const auto revision = project.revisionNumber(); auto snapshot = project.snapshot();
    if (project.revisionNumber() != revision) { state->panel->show(strings.text("autoMaterial.stale"), false, false); return; }
    auto projectedTrack=state->trackId;auto projectedIds=state->noteIds;juce::String projectionError;
    if(!ProjectModel::projectScoreReferenceTargets(snapshot,projectedTrack,projectedIds,projectionError))
    {state->panel->show(projectionError,false,false);return;}
    const auto* track = scopeTrack(snapshot, projectedTrack, projectedIds);
    if (!track || !nativeScoreScope(*track, projectedIds)) { state->panel->show(strings.text("autoMaterial.none"), false, false); return; }
    if(state->chosenFolder==juce::File{}||!containsMaterialFolder(explicitMaterialFolders(assetManager.get(),preferences.get()),state->chosenFolder))
    {state->ready=false;state->panel->show(strings.text("autoMaterial.chooseFolderHelp"),false,false);return;}
    std::vector<MaterialPronunciationCatalog::Root> roots{{state->chosenFolder,UtauMode::classic}};
    state->expectedRevision = revision;state->expectedDocument=project.documentIdentity(); state->ready = false; state->running = true; state->prepared.reset();
    state->jobCancel = std::make_shared<std::atomic<bool>>(false); const auto token = state->jobCancel;
    state->panel->show(strings.text("autoMaterial.busy"), false, true);
    const auto executor = ownedAnnotationExecutor(); auto* model = &project; juce::Component::SafePointer<MainComponent> safe(this);
    auto analysisConfig=backend::AnalysisService::configFromProperties(preferences.get());analysisConfig.preserveFullSourcePitch=true;
    executor([safe, state, token, model, revision, analysisConfig, snapshot = std::move(snapshot), projectedIds=std::move(projectedIds), roots = std::move(roots)]() mutable {
        auto prepared = std::make_shared<NativeAutoMaterialIndex::Prepared>(); juce::String error;
        const auto cancel = [state, token] { return state->cancelled.load() || token->load(); };
        NativeAutoMaterialIndex::Options options; options.policy.allOrNone = false;options.useSourcePitchCompatibility=true;
        options.useAudibleMaterialQualification=true;
        options.utauReferenceOto=state->utauReferenceOto;
        options.recoverAvailablePronunciations=state->recoverAvailablePronunciations;
        // Keep the role's complete within-syllable movement. Source-body
        // calibration in the export policy is separate; never flatten slow
        // expression merely because this is automatic material selection.
        options.modulationOnlySourcePitch=false;
        options.automaticContinuity=state->automaticContinuity;
        options.policy.automaticContinuity=state->automaticContinuity;
        options.maximumChainNotes=state->automaticContinuity?4:1;
        options.completeSyllableCvvc=true;
        options.registeredGameModel=analysisConfig.gameModel;
        const auto analysisStatus=backend::AnalysisService::status(analysisConfig);juce::String signatureError;
        if(analysisStatus.gameModelReady&&analysisStatus.fcpeModelReady&&analysisStatus.onnxRuntimeReady)
            options.registeredAnalysisSignature=MaterialSourceAnalysisCache::signature(analysisConfig,signatureError);
        // These are guarded explicit-material completion facts, not a bare
        // source-pitch pointer. Index rechecks the full physical SHA and rejects
        // conflicting/stale observations; unknown files remain explicit unknown.
        for(const auto& t:snapshot.tracks)for(const auto& parent:t.clips)
        {
            const auto append=[&](const ClipData& owner)
            {
                if(owner.nativeSourcePitchComplete&&!owner.nativeSourcePitchPending&&!owner.materialSourceAnalysisPending
                    &&owner.nativeSourcePitch&&owner.materialSourceFingerprint.length()==64)
                    options.verifiedSourcePitch.push_back({owner.sourceFile,owner.materialSourceFingerprint,owner.nativeSourcePitch});
            };
            if(parent.parts.empty())append(parent);else for(const auto& part:parent.parts)append(part);
        }
        bool success = false;
        try
        {
            if(signatureError.isNotEmpty())error=signatureError;
            else success = NativeAutoMaterialIndex::prepare(snapshot, state->trackId, projectedIds, roots, options, *prepared, error, cancel);
            if (success && !cancel() && prepared->plan.ready) success = NativeAutoMaterialIndex::resolve(*prepared, error, cancel);
            if(success&&prepared->catalogue.entries.empty()){success=false;error="autoMaterial.folderHasNoAnnotations";}
            if (success && !cancel() && (!prepared->choices.empty()||!prepared->missingNoteIds.empty()))
            {
                const auto preflight = model->applyAutomaticMaterialSources(prepared->choices, prepared->bridgeChoices, revision, error, false,prepared->missingNoteIds,state->replaceSelectedConnections,state->trackId);
                success = !preflight.rejected && error.isEmpty(); // preflight tickets NEVER scheduled
                if (!success && error.isEmpty()) error = preflight.diagnostics.joinIntoString("\n");
            }
        }
        catch (const std::exception& e) { success = false; error = "Automatic material preparation failed: " + juce::String(e.what()); }
        catch (...) { success = false; error = "Automatic material preparation failed"; }
        if (cancel()) success = false;
        juce::MessageManager::callAsync([safe, state, prepared, success, error]() {
            state->running = false;
            if (!safe || safe->closingUI || state->cancelled || safe->autoMaterialSelectionState != state || !state->panel) return;
            state->lastError = error;
            if (!success) { state->panel->show(error.isEmpty() ? safe->strings.text("autoMaterial.none") : I18n::message(error), false, false); return; }
            state->prepared = prepared; state->preview = previewText(*prepared, safe->strings);
            state->ready = safe->project.revisionNumber() == state->expectedRevision && (!prepared->choices.empty()||!prepared->missingNoteIds.empty())
                &&containsMaterialFolder(explicitMaterialFolders(safe->assetManager.get(),safe->preferences.get()),state->chosenFolder);
            state->panel->show((safe->project.revisionNumber() != state->expectedRevision ? safe->strings.text("autoMaterial.stale") + "\n\n" : juce::String()) + state->preview, state->ready, false);
        });
    });
}
void MainComponent::applyAutomaticMaterialSelection(const std::shared_ptr<AutoMaterialSelectionState>& state)
{
    if (closingUI || autoMaterialSelectionState != state || state->cancelled || state->running || !state->ready || !state->prepared || !state->panel) return;
    if (project.revisionNumber() != state->expectedRevision||project.documentIdentity()!=state->expectedDocument
        ||!containsMaterialFolder(explicitMaterialFolders(assetManager.get(),preferences.get()),state->chosenFolder))
    { state->ready = false; state->panel->show(strings.text("autoMaterial.stale") + "\n\n" + state->preview, false, false); return; }
    if (importInProgress || exportBlocksProjectEdits() || projectRegistrationOperation || !setAnnotationPublicationGate(state->gateOwner, true))
    { state->panel->show(strings.text("autoMaterial.busy") + "\n\n" + state->preview, false, false); return; }
    state->running = true; state->committing = true; state->ready = false;
    state->panel->show(strings.text("autoMaterial.busy") + "\n\n" + state->preview, false, true);
    const auto revision = state->expectedRevision; const auto original = state->prepared; const auto token = state->jobCancel;
    const auto executor = ownedAnnotationExecutor(); auto* model = &project; juce::Component::SafePointer<MainComponent> safe(this);
    executor([safe, state, original, token, model, revision] {
        juce::String error; ProjectModel::MaterialSourceReplacementReport report; bool resolved = false;
        const auto cancel = [state, token] { return state->cancelled.load() || token->load(); };
        try
        {
            auto prepared = *original;
            resolved = !cancel() && NativeAutoMaterialIndex::resolve(prepared, error, cancel);
            if (resolved && !cancel()) report = model->applyAutomaticMaterialSources(prepared.choices, prepared.bridgeChoices, revision, error, true,prepared.missingNoteIds,state->replaceSelectedConnections,state->trackId);
            else report.rejected = true;
        }
        catch (const std::exception& e) { report.rejected = true; error = "Automatic material apply failed: " + juce::String(e.what()); }
        catch (...) { report.rejected = true; error = "Automatic material apply failed"; }
        // Shared host completion MUST release its unique gate even if the
        // modeless widget closed or another session replaced it while queued.
        juce::MessageManager::callAsync([safe, state, resolved, report = std::move(report), error]() mutable {
            state->running = false; state->committing = false; state->lastError = error;
            if (!safe) return;
            safe->setAnnotationPublicationGate(state->gateOwner, false);
            if (safe->closingUI) return;
            state->committed = resolved && !report.rejected && error.isEmpty();
            if (state->committed)
            {
                const auto registeredBatch=safe->makeRegisteredAnalysisBatch();
                for (const auto& ticket : report.tickets)
                { safe->scheduleAnalysis(ticket.sourceFile, ticket.parentClipId, ticket,false,registeredBatch); ++state->scheduledTickets; }
                // The committed Model transaction already broadcasts one
                // refresh/sync. Do not rebuild the piano-roll snapshot again
                // here before that same notification is dispatched.
            }
            if (state->panel && !state->cancelled && safe->autoMaterialSelectionState == state)
            {
                juce::String summary = state->committed ? safe->strings.text("autoMaterial.apply") + "\ncommitted notes="
                    + juce::String(static_cast<int>(state->prepared->choices.size())) + " bridges=" + juce::String(static_cast<int>(state->prepared->bridgeChoices.size()))
                    + " analysis tickets=" + juce::String(state->scheduledTickets) : (error.isEmpty() ? safe->strings.text("autoMaterial.stale") : I18n::message(error));
                for (const auto& diagnostic : report.diagnostics) summary += "\n" + diagnostic;
                state->panel->show(summary + "\n\n" + state->preview, false, false);
            }
        });
    });
}
}

#include "tests/MainAutoMaterialSelectionSmoke.h"
#include "tests/MainMaterialOperationsProfile.h"
