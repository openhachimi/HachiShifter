#include "MainComponent.h"
#include "JapanesePronunciation.h"
#include <algorithm>
#include <set>

namespace hachi
{
namespace
{
class JapanesePronunciationPreview final : public juce::Component
{
public:
    JapanesePronunciationPreview(const I18n& strings, const juce::String& preview, const juce::var& outputs)
    {
        help.setText(strings.text("jp.pronunciation.previewHelp"), juce::dontSendNotification);
        help.setJustificationType(juce::Justification::topLeft);
        help.setFont(juce::FontOptions(13.0f));
        source.setMultiLine(true); source.setReadOnly(true); source.setScrollbarsShown(true);
        source.setText(preview, false); source.setComponentID("jp.pronunciation.preview");
        target.setMultiLine(true); target.setReturnKeyStartsNewLine(true); target.setScrollbarsShown(true);
        target.setText(juce::JSON::toString(outputs), false); target.setComponentID("jp.pronunciation.outputs");
        addAndMakeVisible(help); addAndMakeVisible(source); addAndMakeVisible(target);
        setSize(720, 430);
    }
    void resized() override
    {
        auto area = getLocalBounds(); help.setBounds(area.removeFromTop(88));
        source.setBounds(area.removeFromTop(180)); area.removeFromTop(8); target.setBounds(area);
    }
    juce::TextEditor target;
private:
    juce::Label help;
    juce::TextEditor source;
};
}

bool MainComponent::japanesePronunciationAvailable() const
{
    const auto data = project.readSnapshot();
    for (const auto& track : data->tracks)
        if (track.id == selectedTrackId && !trackIsDiffSinger(track) && !track.accompaniment
            && !track.referenceOnly && !track.scoreReferenceOnly)
            for (const auto& clip : track.clips) if (!clip.notes.empty()) return true;
    return false;
}

void MainComponent::showJapanesePronunciation(bool useSystemReading)
{
    if (!japanesePronunciationAvailable()) return;
    const auto document = project.documentIdentity();
    const auto revision = project.revisionNumber();
    const auto data = project.readSnapshot();
    const auto track = std::find_if(data->tracks.begin(), data->tracks.end(),
        [&](const auto& t) { return t.id == selectedTrackId; });
    if (track == data->tracks.end() || revision != project.revisionNumber() || document != project.documentIdentity()) return;
    const auto ids = pianoRoll.selectedNoteIds();
    const std::set<juce::String> wanted(ids.begin(), ids.end());
    std::vector<std::pair<juce::String, juce::String>> originals;
    juce::Array<juce::var> outputs;
    juce::String preview;
    for (const auto& clip : track->clips) for (const auto& note : clip.notes)
    {
        if (!wanted.empty() && !wanted.count(note.id)) continue;
        // Explicit bounded text preview, never an unbounded voicebank scan.
        if (originals.size() >= 128) { showError(strings.text("jp.pronunciation.tooMany")); return; }
        const auto result = convertJapanesePronunciation(note.label, useSystemReading
            ? JapanesePronunciationMode::systemReading : JapanesePronunciationMode::kanaOnly);
        originals.emplace_back(note.id, note.label); outputs.add(result.output);
        preview += juce::String(int(originals.size())) + ": " + juce::JSON::toString(juce::var(note.label), true)
            + " -> " + juce::JSON::toString(juce::var(result.output), true)
            + " [" + result.provider + "]";
        if (result.diagnostic.isNotEmpty()) preview += "\n" + strings.text(result.diagnostic);
        if (result.moraCount > 1) preview += "\n" + strings.text("jp.pronunciation.multiMora");
        preview += "\n";
    }
    if (originals.empty() || (!wanted.empty() && originals.size() != wanted.size()))
    { showError(strings.text("jp.pronunciation.stale")); return; }
    std::set<juce::String> unique;
    for (const auto& item : originals) if (!unique.insert(item.first).second)
    { showError(strings.text("jp.pronunciation.stale")); return; }
    auto* content = new JapanesePronunciationPreview(strings, preview, juce::var(outputs));
    auto* dialog = new juce::AlertWindow(strings.text(useSystemReading
        ? "jp.pronunciation.readingCommand" : "jp.pronunciation.kanaCommand"), {},
        juce::MessageBoxIconType::NoIcon, this);
    dialog->addCustomComponent(content);
    dialog->addButton(strings.text("jp.pronunciation.apply"), 1);
    dialog->addButton(strings.text("dialog.cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->centreAroundComponent(getTopLevelComponent(), dialog->getWidth(), dialog->getHeight());
    const juce::Component::SafePointer<MainComponent> safe(this);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe, dialog, content, originals, revision, document, wanted, clipId=selectedClipId, trackId = track->id](int chosen)
        {
            const auto text = content->target.getText();
            dialog->removeCustomComponent(0); delete content; delete dialog;
            if (!safe || chosen != 1) return;
            const auto current=safe->pianoRoll.selectedNoteIds();
            if (safe->project.documentIdentity()!=document || safe->project.revisionNumber()!=revision
                || safe->selectedTrackId!=trackId || safe->selectedClipId!=clipId
                || std::set<juce::String>(current.begin(),current.end())!=wanted)
            { safe->holdStatusText(safe->strings.text("jp.pronunciation.stale"),5000); return; }
            const auto parsed = juce::JSON::parse(text);
            const auto* values = parsed.getArray();
            if (!values || values->size() != int(originals.size()))
            { safe->showError(safe->strings.text("jp.pronunciation.invalidOutputs")); return; }
            std::vector<std::pair<juce::String, juce::String>> labels;
            for (int i = 0; i < values->size(); ++i)
            {
                const auto& value = values->getReference(i);
                if (!value.isString() || value.toString().length() > 1024)
                { safe->showError(safe->strings.text("jp.pronunciation.invalidOutputs")); return; }
                // Unchanged/unsupported rows are excluded. Empty labels remain
                // unchanged unless the user explicitly enters the '-' rest label.
                const auto output = value.toString();
                if (output.trim().isNotEmpty() && output != originals[std::size_t(i)].second)
                    labels.emplace_back(originals[std::size_t(i)].first, output);
            }
            // The existing label writer owns material identity, note timing,
            // musical curves and one undo. This never switches renderer/type.
            safe->project.setNoteLabels(labels);
            safe->refreshSelectedNoteParameter();
        }), false);
}
}
