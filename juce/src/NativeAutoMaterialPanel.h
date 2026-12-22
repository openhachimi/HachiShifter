#pragma once

#include "I18n.h"
#include "NativeAutomaticMaterial.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <atomic>
#include <exception>
#include <functional>
#include <memory>

namespace hachi
{
class NativeAutoMaterialPanel final : public juce::Component, private juce::Timer
{
public:
    using Root = MaterialPronunciationCatalog::Root;
    using Ticket = ProjectModel::MaterialSourceBindingTicket;
    using Entry = MaterialPronunciationCatalog::Entry;
    using Validate = std::function<bool(const std::vector<Root>&, const std::vector<juce::String>&)>;

    NativeAutoMaterialPanel(ProjectModel& model, I18n& i18n, const TrackData& track,
                            std::vector<juce::String> selection, std::vector<Root> registered,
                            Validate available, std::function<void(const std::vector<Ticket>&)> applied,
                            std::function<void(const Entry&)> inspect)
        : project(model), strings(i18n), trackId(track.id), selectedIds(std::move(selection)),
          roots(std::move(registered)), canUse(std::move(available)), onApplied(std::move(applied)), onInspect(std::move(inspect))
    {
        auto configure = [&](juce::Label& label, juce::ComboBox& combo, const char* key)
        {
            label.setText(strings.text(key), juce::dontSendNotification);
            combo.setTitle(label.getText());
            addAndMakeVisible(label);
            addAndMakeVisible(combo);
            combo.onChange = [this] { clearPreview(); };
        };
        configure(scopeLabel, scope, "autoMaterial.scope");
        configure(rootLabel, library, "autoMaterial.library");
        configure(modeLabel, mode, "autoMaterial.method");
        configure(pitchLabel, pitch, "autoMaterial.pitch");
        scope.addItem(strings.text("autoMaterial.selected") + " (" + juce::String(int(selectedIds.size())) + ")", 1);
        scope.addItem(strings.text("autoMaterial.track") + " · " + track.name, 2);
        scope.setItemEnabled(1, !selectedIds.empty());
        scope.setSelectedId(selectedIds.empty() ? 2 : 1, juce::dontSendNotification);
        if (!roots.empty())
        {
            library.addItem(strings.text("autoMaterial.allLibraries"), 1);
            for (const auto& r : roots) library.addItem(r.folder.getFullPathName(), library.getNumItems() + 1);
            library.setSelectedId(roots.size() == 1 ? 2 : 1, juce::dontSendNotification);
        }
        mode.addItem(strings.text("autoMaterial.continuous"), 1);
        mode.addItem(strings.text("autoMaterial.independent"), 2);
        mode.setSelectedId(1, juce::dontSendNotification);
        pitch.addItem(strings.text("autoMaterial.targetPitch"), 1);
        pitch.addItem(strings.text("autoMaterial.sourcePitch"), 2);
        pitch.setSelectedId(1, juce::dontSendNotification);
        details.setMultiLine(true);
        details.setReadOnly(true);
        details.setScrollbarsShown(true);
        details.setCaretVisible(false);
        details.setTitle(strings.text("autoMaterial.preview"));
        addAndMakeVisible(details);
        preview.setButtonText(strings.text("autoMaterial.preview"));
        apply.setButtonText(strings.text("autoMaterial.apply"));
        close.setButtonText(strings.text("autoMaterial.close"));
        candidate.setTitle(strings.text("autoMaterial.candidate"));
        candidate.setTextWhenNothingSelected(strings.text("autoMaterial.candidate"));
        inspectButton.setButtonText(strings.text("autoMaterial.inspect"));
        addAndMakeVisible(candidate); addAndMakeVisible(inspectButton);
        inspectButton.onClick = [this]
        {
            const auto index = candidate.getSelectedId() - 1;
            if (prepared && index >= 0 && index < static_cast<int>(prepared->choices.size()))
                onInspect(prepared->choices[static_cast<std::size_t>(index)].entry);
        };
        for (auto* button : { &preview, &apply, &close }) addAndMakeVisible(button);
        preview.onClick = [this] { prepare(); };
        apply.onClick = [this] { commit(); };
        close.onClick = [this] { if (auto* parent = findParentComponentOfClass<juce::DialogWindow>()) parent->setVisible(false); };
        setSize(700, 460);
        clearPreview();
    }

    ~NativeAutoMaterialPanel() override
    {
        stopTimer();
        cancelled->store(true);
        worker.removeAllJobs(false, -1);
    }
    bool covers(const juce::String& target, const std::vector<juce::String>& ids) const
    { return trackId == target && selectedIds == ids; }
    void sourcePublished(const juce::File& source)
    {
        if (std::none_of(roots.begin(), roots.end(), [&](const Root& r) { return source.isAChildOf(r.folder); })) return;
        if (busy) materialChangedDuringJob->store(true);
        else if (prepared) fail(strings.text("autoMaterial.changedSource"));
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        auto row = [&](juce::Label& label, juce::ComboBox& combo)
        {
            auto bounds = area.removeFromTop(29);
            label.setBounds(bounds.removeFromLeft(150));
            combo.setBounds(bounds.reduced(0, 2));
        };
        row(scopeLabel, scope); row(rootLabel, library);
        row(modeLabel, mode); row(pitchLabel, pitch);
        area.removeFromTop(8);
        auto actions = area.removeFromBottom(30);
        close.setBounds(actions.removeFromRight(96));
        actions.removeFromRight(6);
        apply.setBounds(actions.removeFromRight(125));
        preview.setBounds(actions.removeFromLeft(136));
        area.removeFromBottom(8);
        auto candidateRow = area.removeFromBottom(29);
        inspectButton.setBounds(candidateRow.removeFromRight(164));
        candidateRow.removeFromRight(6);
        candidate.setBounds(candidateRow);
        area.removeFromBottom(6);
        details.setBounds(area);
    }

private:
    using Plan = NativeAutomaticMaterial::Plan;
    std::vector<Root> chosenRoots() const
    {
        const auto id = library.getSelectedId();
        if (id < 2) return roots;
        return { roots.at(static_cast<std::size_t>(id - 2)) };
    }

    void updateButtons()
    {
        scope.setEnabled(!busy); library.setEnabled(!busy && !roots.empty());
        mode.setEnabled(!busy); pitch.setEnabled(!busy);
        preview.setEnabled(!busy && !roots.empty());
        apply.setEnabled(!busy && prepared && !prepared->choices.empty());
        candidate.setEnabled(apply.isEnabled()); inspectButton.setEnabled(apply.isEnabled());
        if (!prepared) candidate.clear(juce::dontSendNotification);
    }
    void clearPreview()
    {
        stopTimer();
        prepared.reset(); updateButtons();
        details.setText(strings.text(roots.empty() ? "autoMaterial.noLibraries" : "autoMaterial.previewHint"), false);
    }
    void fail(const juce::String& message)
    {
        busy = false; prepared.reset(); stopTimer(); updateButtons();
        details.setText(I18n::message(message), false);
    }
    void timerCallback() override
    {
        if (prepared && !busy && project.revisionNumber() != prepared->revision)
            fail(strings.text("autoMaterial.stale"));
    }
    void prepare()
    {
        if (busy || roots.empty()) return;
        const auto sources = chosenRoots();
        const auto ids = scope.getSelectedId() == 1 ? selectedIds : std::vector<juce::String>{};
        if (!canUse(sources, ids)) { fail(strings.text("autoMaterial.unavailable")); return; }
        const auto revision = project.revisionNumber();
        auto snapshot = project.snapshot();
        if (revision != project.revisionNumber()) { fail(strings.text("autoMaterial.stale")); return; }
        NativeAutomaticMaterial::Options options;
        options.continuous = mode.getSelectedId() == 1;
        options.followSourcePitch = pitch.getSelectedId() == 2;
        busy = true; materialChangedDuringJob->store(false); prepared.reset(); stopTimer(); updateButtons();
        details.setText(strings.text("autoMaterial.searching"), false);
        juce::Component::SafePointer<NativeAutoMaterialPanel> safe(this);
        worker.addJob([safe, token = cancelled, changed = materialChangedDuringJob, snapshot = std::move(snapshot), revision, target = trackId,
                       ids, sources, options]() mutable
        {
            auto result = std::make_shared<Plan>();
            juce::String error;
            bool ok = false;
            try { ok = NativeAutomaticMaterial::preview(snapshot, revision, target, ids, sources, options,
                         *result, error, [token, changed] { return token->load() || changed->load(); }); }
            catch (const std::exception& e) { error = e.what(); }
            if (token->load()) return;
            juce::MessageManager::callAsync([safe, ok, result, error, revision]
            {
                if (!safe) return;
                if (safe->materialChangedDuringJob->load()) { safe->fail(safe->strings.text("autoMaterial.changedSource")); return; }
                if (safe->project.revisionNumber() != revision) { safe->fail(safe->strings.text("autoMaterial.stale")); return; }
                if (!ok) { safe->fail(error.isEmpty() ? safe->strings.text("autoMaterial.noMatches") : error); return; }
                safe->display(result);
            });
        });
    }

    void display(const std::shared_ptr<Plan>& result)
    {
        busy = false; prepared = result; updateButtons(); startTimer(350);
        juce::StringArray lines;
        lines.add(strings.text("autoMaterial.matched") + " " + juce::String(int(result->choices.size()))
                + "   ·   " + strings.text("autoMaterial.unmatched") + " " + juce::String(result->unmatched.size()));
        for (const auto& choice : result->choices)
        {
            const int id = candidate.getNumItems() + 1;
            candidate.addItem(juce::String(id) + ". " + choice.lyric + "  ·  " + choice.entry.alias + "  ·  " + choice.entry.audio.getFileName(), id);
            auto row = choice.lyric + juce::String::fromUTF8(" → ") + choice.entry.alias
                     + "    " + choice.entry.audio.getRelativePathFrom(choice.entry.root);
            if (roots.size() > 1 && library.getSelectedId() == 1) row += "    " + choice.entry.root.getFullPathName();
            if (choice.continuesPrevious) row += "    " + strings.text("autoMaterial.joined");
            if (choice.bridgeAlias.isNotEmpty()) row += "    VC " + choice.bridgeAlias;
            lines.add(row);
        }
        if (candidate.getNumItems() > 0) candidate.setSelectedId(1, juce::dontSendNotification);
        if (!result->unmatched.isEmpty())
        {
            lines.add({});
            lines.add(strings.text("autoMaterial.unmatched") + "    " + result->unmatched.joinIntoString(", "));
        }
        details.setText(lines.joinIntoString("\n"), false);
        details.setCaretPosition(0);
    }

    void commit()
    {
        if (busy || !prepared || prepared->choices.empty()) return;
        if (project.revisionNumber() != prepared->revision) { fail(strings.text("autoMaterial.stale")); return; }
        if (!canUse(chosenRoots(), scope.getSelectedId() == 1 ? selectedIds : std::vector<juce::String>{}))
        { fail(strings.text("autoMaterial.unavailable")); return; }
        busy = true; materialChangedDuringJob->store(false); stopTimer(); updateButtons();
        details.setText(strings.text("autoMaterial.applying"), false);
        juce::Component::SafePointer<NativeAutoMaterialPanel> safe(this);
        worker.addJob([safe, token = cancelled, changed = materialChangedDuringJob, model = &project, plan = prepared]
        {
            std::vector<Ticket> tickets;
            juce::String error;
            bool ok = false;
            try { ok = NativeAutomaticMaterial::apply(*model, *plan, tickets, error, [token, changed] { return token->load() || changed->load(); }); }
            catch (const std::exception& e) { error = e.what(); }
            if (token->load()) return;
            juce::MessageManager::callAsync([safe, ok, tickets = std::move(tickets), count = plan->choices.size(), error]
            {
                if (!safe) return;
                if (!ok && safe->materialChangedDuringJob->load()) { safe->fail(safe->strings.text("autoMaterial.changedSource")); return; }
                if (!ok) { safe->fail(error.isEmpty() ? safe->strings.text("autoMaterial.stale") : error); return; }
                safe->busy = false; safe->prepared.reset(); safe->updateButtons();
                safe->details.setText(safe->strings.text("autoMaterial.applied") + " " + juce::String(int(count)), false);
                safe->onApplied(tickets);
            });
        });
    }
    ProjectModel& project;
    I18n& strings;
    juce::String trackId;
    std::vector<juce::String> selectedIds;
    std::vector<Root> roots;
    Validate canUse;
    std::function<void(const std::vector<Ticket>&)> onApplied;
    std::function<void(const Entry&)> onInspect;
    std::shared_ptr<std::atomic_bool> cancelled = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> materialChangedDuringJob = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<Plan> prepared;
    juce::ThreadPool worker { 1 };
    juce::Label scopeLabel, rootLabel, modeLabel, pitchLabel;
    juce::ComboBox scope, library, mode, pitch;
    juce::ComboBox candidate;
    juce::TextEditor details;
    juce::TextButton preview, apply, close, inspectButton;
    bool busy = false;
};
}
