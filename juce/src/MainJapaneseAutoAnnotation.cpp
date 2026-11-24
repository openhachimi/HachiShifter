#include "MainComponent.h"
#include "JapaneseAutoAnnotationDialog.h"
#include "OtoWaveformEditorComponent.h"
#include "backend/UtauRenderer.h"
#include <set>
#include <map>
#include "backend/JapaneseNoteAsr.h"
#include <juce_cryptography/juce_cryptography.h>
#include "ProjectMaterialRegistrationFacts.h"

namespace hachi
{
namespace
{
struct LanguageResult
{
    OttoMaterialIO::Document doc;
    juce::String error, warning;
    int named = 0, skipped = 0;
    bool changed = false;
};

LanguageResult prepareMaterialJapanese(const juce::File& root, const juce::File& recording,
    const juce::String& variant, const ProjectData& snapshot, const juce::File& models,
    const backend::AnnotationCancel& cancelled)
{
    LanguageResult result;
    const auto manifest = root.getChildFile("otto.ini");
    if (!recording.existsAsFile() || !recording.isAChildOf(root))
    { result.error = "Recording is missing or outside its material folder"; return result; }
    if (!manifest.existsAsFile() && root.getChildFile("oto.ini").existsAsFile())
    { result.error = "Migrate this classic OTO folder to native OTTO first"; return result; }
    if (manifest.existsAsFile() && !OttoMaterialIO::loadDocument(manifest, result.doc, result.error)) return result;
    OttoMaterialIO::Audio* entry = nullptr;
    int recordingVariants = 0;
    for (auto& candidate : result.doc.audio)
    {
        if (root.getChildFile(candidate.relativePath) != recording) continue;
        ++recordingVariants;
        if (variant.isNotEmpty() && candidate.id != variant) continue;
        if (entry) { result.error = "Select one material registration"; return result; }
        entry = &candidate;
    }
    if (!entry && variant.isNotEmpty()) { result.error = "Selected material registration no longer exists"; return result; }
    if (!entry || (entry->rows.empty() && recordingVariants == 1))
    {
        std::vector<ProjectMaterialRegistration::Locator> owners;
        for (const auto& track : snapshot.tracks)
            if (trackShowsAllNativeRegions(track) && !track.accompaniment)
                for (const auto& clip : track.clips)
                {
                    if (clip.parts.empty() && clip.sourceFile == recording)
                        owners.push_back({track.id, clip.id, {}, {}});
                    for (const auto& part : clip.parts) if (part.sourceFile == recording)
                        owners.push_back({track.id, clip.id, part.id, {}});
                }
        std::vector<SampleRegionSetting> rows;
        if (!owners.empty())
        {
            const auto facts = ProjectMaterialRegistrationFacts::derive(snapshot,
                ProjectMaterialRegistrationFacts::Policy::ConfirmedCarriedPlacements, owners);
            if (!facts.ready) { result.error = facts.diagnostics.joinIntoString("\n"); return result; }
            std::set<std::pair<double,double>> ranges;
            for (const auto& group : facts.variants)
                for (const auto& fact : group.rows)
                    if (!fact.members.empty() && ranges.emplace(fact.annotation.regionStartSeconds, fact.annotation.regionEndSeconds).second)
                    {
                        SampleRegionSetting row;
                        row.name = "-";
                        row.regionStartSeconds = fact.annotation.regionStartSeconds;
                        row.regionEndSeconds = fact.annotation.regionEndSeconds;
                        row.alignmentSeconds = fact.annotation.alignmentSeconds;
                        row.fixedDurationSeconds = fact.annotation.fixedDurationSeconds;
                        row.pronunciationKind = fact.annotation.pronunciationKind;
                        row.role = fact.annotation.role;
                        rows.push_back(std::move(row));
                    }
        }
        if (!entry || !rows.empty())
        {
            const auto id = entry ? entry->id : juce::String{};
            if (!OttoMaterialIO::replaceAudio(result.doc, manifest, recording, rows, result.error, id)) return result;
            if (id.isEmpty()) entry = &result.doc.audio.back();
            else for (auto& item : result.doc.audio) if (item.id == id) entry = &item;
            result.changed = true;
        }
    }
    result.changed |= entry->originalLanguage != "ja";
    entry->originalLanguage = "ja";
    const auto isUnnamed = [](const SampleRegionSetting& row) {
        return row.name == "-" && row.additionalAliases.isEmpty() && row.pronunciationKind == PronunciationKind::normal
            && row.role != NativeSegmentRole::silence && row.role != NativeSegmentRole::breath
            && row.role != NativeSegmentRole::noise && row.role != NativeSegmentRole::transition;
    };
    if (std::none_of(entry->rows.begin(), entry->rows.end(), isUnnamed)) return result;
    const auto dictionary = models.getChildFile("tifa/japanese_dict_full.txt");
    if (!dictionary.existsAsFile() || !models.getChildFile("asr/model.onnx").existsAsFile()
        || !models.getChildFile("asr/phoneme_vocab.json").existsAsFile() || !models.getChildFile("asr/model.meta.json").existsAsFile())
    { result.warning = "materialLanguage.missing"; return result; }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(recording));
    if (!reader || reader->sampleRate <= 0) { result.error = "Cannot read source recording"; return result; }
    const auto sourceHash = juce::SHA256(recording).toHexString();
    backend::OrtExecutionConfig execution;
    execution.intraOpThreads = 4;
    std::map<std::pair<juce::int64,juce::int64>, juce::String> aliases;
    backend::JapaneseNoteAsr recognizer(models.getChildFile("asr"), execution);
    auto rows = entry->rows;
    for (auto& row : rows)
    {
        if (cancelled && cancelled()) { result.error = "Cancelled"; return result; }
        if (!isUnnamed(row)) continue;
        const auto first = std::llround(row.regionStartSeconds * reader->sampleRate);
        const auto last = std::llround(row.regionEndSeconds * reader->sampleRate);
        if (first < 0 || last > reader->lengthInSamples || last <= first || (last-first)/reader->sampleRate > 60.)
        { ++result.skipped; continue; }
        auto [it, inserted] = aliases.try_emplace({first, last});
        if (inserted)
        {
            backend::AnnotationAudio slice;
            if (!backend::AnnotationAudio::loadSlice(recording, first, last, slice, result.error, cancelled)) return result;
            if (slice.mono.getMagnitude(0, slice.mono.getNumSamples()) == 0.0f) { ++result.skipped; continue; }
            backend::JapaneseAsrResult raw;
            juce::String detail;
            if (recognizer.transcribe(slice, raw, detail, cancelled))
            {
                JapaneseAutoAnnotation::PhoneSequence seq;
                if (JapaneseAutoAnnotation::phonemesToSyllables(raw.tokens, dictionary, seq, detail))
                {
                    juce::StringArray names;
                    for (const auto& syllable : seq.syllables) names.add(syllable.alias);
                    it->second = names.joinIntoString(" ");
                }
                else if (detail.containsIgnoreCase("dictionary is") || detail.containsIgnoreCase("dictionary row")
                    || detail.containsIgnoreCase("duplicate Japanese dictionary"))
                { result.error = detail; return result; }
            }
            else if (!detail.contains("No Japanese phonemes") && !detail.contains("unknown phone"))
            { result.error = detail; return result; }
        }
        if (it->second.isEmpty()) ++result.skipped;
        else { row.name = it->second; ++result.named; }
    }
    if (!recognizer.verify(result.error)) return result;
    if (sourceHash != juce::SHA256(recording).toHexString())
    { result.error = "Recording changed during recognition"; return result; }
    if (result.named > 0) { entry->rows = std::move(rows); result.changed = true; }
    return result;
}
}

void MainComponent::registerJapaneseMaterialLanguage(const juce::File& root,
    const juce::File& recording, const juce::String& variant)
{
    if (closingUI || importInProgress || projectRegistrationOperation || materialLanguageCancel
        || japaneseAnnotationPublishing || communityDatasetImportBlocksProjectEdits())
    { showError(strings.text("jaAuto.busy")); return; }
    auto token = materialLanguageCancel = std::make_shared<std::atomic_bool>(false);
    materialLanguageProgress = std::make_unique<juce::AlertWindow>(strings.text("materialLanguage.menu"),
        strings.text("materialLanguage.running") + "\n" + recording.getFileName(), juce::MessageBoxIconType::NoIcon);
    materialLanguageProgress->addButton(strings.text("Cancel"), 1, juce::KeyPress(juce::KeyPress::escapeKey));
    materialLanguageProgress->enterModalState(true, juce::ModalCallbackFunction::create(
        [token](int answer) { if (answer == 1) token->store(true); }), false);
    auto snapshot = project.snapshot();
    const auto session = snapshot.materialBrowserSessionId;
    const auto models = JapaneseAutoAnnotation::defaultModelRoot();
    juce::Component::SafePointer<MainComponent> safe(this);
    japaneseAnnotationWorkers.addJob([safe, root, recording, variant, token, session, models, snapshot = std::move(snapshot)] {
        LanguageResult result;
        try { result = prepareMaterialJapanese(root, recording, variant, snapshot, models, [token]{ return token->load(); }); }
        catch (const std::exception& e) { result.error = e.what(); }
        juce::MessageManager::callAsync([safe, token, session, root, recording, result = std::move(result)]() mutable {
            if (!safe || safe->closingUI || safe->materialLanguageCancel != token) return;
            if (safe->materialLanguageProgress) safe->materialLanguageProgress->exitModalState(0);
            safe->materialLanguageProgress.reset();
            safe->materialLanguageCancel.reset();
            if (token->load() || safe->project.snapshot().materialBrowserSessionId != session) return;
            if (result.error.isNotEmpty()) { safe->showError(result.error); return; }
            if (result.changed)
            {
                if (!OttoMaterialIO::saveDocument(root.getChildFile("otto.ini"), result.doc, result.error))
                { safe->showError(result.error); return; }
                backend::UtauRenderer::invalidateVoicebankCache();
                if (safe->assetManager) safe->assetManager->refreshMaterialAnnotations(recording);
            }
            const auto message = safe->strings.text("materialLanguage.done").replace("{n}", juce::String(result.named))
                .replace("{s}", juce::String(result.skipped));
            safe->statusLabel.setText(message, juce::dontSendNotification);
            if (result.warning.isNotEmpty()) safe->showError(message + "\n" + safe->strings.text(result.warning));
        });
    });
}

void MainComponent::cancelJapaneseAutoAnnotation()
{
    // Destruction cancels the ORT RunOptions; drain owned jobs before Main dies.
    if(materialLanguageCancel)materialLanguageCancel->store(true);
    materialLanguageProgress.reset();
    japaneseAnnotationWindows.clear();
    japaneseAnnotationWorkers.removeAllJobs(false, -1);
    japaneseAnnotationPublishing = false;
}

void MainComponent::showJapaneseAutoAnnotation(const juce::File& root, const juce::File& recording)
{
    if (closingUI || importInProgress || exportWaitingForRender || projectRegistrationOperation || communityDatasetImportBlocksProjectEdits())
    { showError(strings.text("jaAuto.busy")); return; }
    const juce::String key = "japanese-auto-annotation";
    japaneseAnnotationWindows.removeClosed();
    if (japaneseAnnotationWindows.showExisting(key)) return;
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto projectSession = project.snapshot().materialBrowserSessionId;
    JapaneseAutoAnnotationDialog::Host host;
    host.runOnWorker = [safe](std::function<void()> work)
    {
        if (!safe || safe->closingUI) throw std::runtime_error("Project window closed");
        safe->japaneseAnnotationWorkers.addJob(std::move(work));
    };
    host.publishing = [safe](bool active) { if (safe) safe->japaneseAnnotationPublishing = active; };
    host.preflight = [safe, projectSession](const JapaneseAnnotationBatch::Plan& plan, juce::String& error)
    {
        if (!safe || safe->closingUI || !safe->japaneseAnnotationPublishing || safe->importInProgress
            || safe->exportWaitingForRender || safe->projectRegistrationOperation || safe->communityDatasetImportBlocksProjectEdits() || !plan.ready)
        { error = "Annotation publication is currently unavailable"; return false; }
        if (safe->project.snapshot().materialBrowserSessionId != projectSession)
        { error = "Project changed; close and reopen Japanese annotation for the current project"; return false; }
        // Prove append-only publication. Never change the variants used by an
        // existing project/editor, even if their physical WAV path is identical.
        OttoMaterialIO::Document baseline;
        if (plan.manifest.existsAsFile() && !OttoMaterialIO::loadDocument(plan.manifest, baseline, error)) return false;
        if (baseline.existed != plan.candidate.existed || baseline.fingerprint != plan.candidate.fingerprint)
        { error = "Annotations changed since preview; run inference again"; return false; }
        auto retained = plan.candidate;
        std::set<juce::String> added;
        for (const auto& result : plan.results)
        {
            if (!result.ready || result.audioId.isEmpty() || !added.insert(result.audioId).second
                || !result.audio.isAChildOf(plan.root))
            { error = "Invalid annotation preview"; return false; }
            for (const auto& old : baseline.audio) if (old.id == result.audioId)
            { error = "Existing annotations cannot be replaced by this operation"; return false; }
        }
        std::erase_if(retained.audio, [&](const auto& entry) { return added.count(entry.id) != 0; });
        juce::String before, after;
        if (!OttoMaterialIO::encode(baseline, before, error) || !OttoMaterialIO::encode(retained, after, error)) return false;
        if (before != after) { error = "Existing annotation content changed in preview"; return false; }
        return true;
    };
    host.published = [safe, projectSession](const JapaneseAnnotationBatch::Plan& plan)
    {
        if (!safe || safe->closingUI) return;
        if (safe->project.snapshot().materialBrowserSessionId != projectSession)
        {
            safe->showError(safe->strings.text("jaAuto.retained") + "\n" + plan.manifest.getFullPathName());
            return; // Saved independently; never register project A's root into B.
        }
        juce::String error;
        if (!safe->registerRetainedMaterialRoot(plan.root, error))
        { safe->showError(safe->strings.text("jaAuto.retained") + "\n" + error); return; }
        backend::UtauRenderer::invalidateVoicebankCache();
        for (const auto& result : plan.results)
            if (safe->assetManager) safe->assetManager->refreshMaterialAnnotations(result.audio);
        safe->statusLabel.setText(safe->strings.text("jaAuto.success"), juce::dontSendNotification);
        // Open exactly the newly created variant; never retarget dirty editors.
        if (plan.focusAudio != juce::File{})
            for (const auto& result : plan.results) if (result.audio == plan.focusAudio)
                safe->openMaterialEditor(result.audio, plan.manifest, false, {}, result.audioId);
    };
    JapaneseAutoAnnotationDialog::Input input;
    input.selectedFolderRoot = root;
    input.currentAudio = recording;
    input.execution.intraOpThreads = 4;
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = strings.text("jaAuto.menu");
    options.dialogBackgroundColour = Palette::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.content.setOwned(new JapaneseAutoAnnotationDialog(strings, std::move(host), input));
    if (auto* window = japaneseAnnotationWindows.show(options, key)) window->setResizeLimits(920, 740, 1800, 1400);
}
}

#include "tests/LocalJapaneseHostSmoke.h"
