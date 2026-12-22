#pragma once
#include "../VoicebankSettingsComponent.h"
#include <iostream>
#include <map>

namespace hachi
{
class VoicebankMultiselectSmoke : public std::enable_shared_from_this<VoicebankMultiselectSmoke>
{
public:
    VoicebankMultiselectSmoke(const juce::File& output, const juce::File& referenceBank)
        : bank(output.getNonexistentChildFile("bank", "", false)), nested(bank.getChildFile("C5")),
          reference(referenceBank) {}

    void run(std::function<void(bool)> completion)
    {
        done = std::move(completion);
        const auto timed = [](const juce::String& alias) { return "tone.wav=" + alias + ",0,20,-500,30,5\r\n"; };
        check("create_fixture", nested.createDirectory().wasOk()
            && bank.getChildFile("oto.ini").replaceWithText(timed("hidden") + timed("pick-a") + timed("pick-b"))
            && nested.getChildFile("oto.ini").replaceWithText(timed("pick-c") + timed("other"))
            && bank.getChildFile("otomou.ini").replaceWithText("tone.wav=CV,0,10,40,75\r\n")
            && nested.getChildFile("otomou.ini").replaceWithText("tone.wav=SVVC,0,13,52,90\r\n")
            && bank.getChildFile("tone.wav").replaceWithText("root recording bytes")
            && nested.getChildFile("tone.wav").replaceWithText("nested recording bytes"));
        originalClassic = classicHashes();
        panel = std::make_unique<VoicebankSettingsComponent>(bank, true, true);
        for (auto* child : panel->getChildren())
            if (auto* list = dynamic_cast<juce::TableListBox*>(child)) table = list;
        if (!check("real_list", table != nullptr)) return finish();
        panel->diagnosticFilter("pick-");
        juce::MessageManager::callAsync([self = shared_from_this()] { self->checkSelection(); });
    }

private:
    bool check(const char* name, bool passed)
    {
        ok &= passed;
        std::cout << name << '=' << passed << std::endl;
        return passed;
    }

    juce::StringArray classicHashes() const
    {
        return {juce::SHA256(bank.getChildFile("oto.ini")).toHexString(),
                juce::SHA256(nested.getChildFile("oto.ini")).toHexString()};
    }

    std::map<juce::String, VoicebankOtoEntry> records() const
    {
        juce::StringArray warnings;
        std::map<juce::String, VoicebankOtoEntry> result;
        for (const auto& row : SampleSettings::loadVoicebankOto(bank, warnings, true, true))
            if (row.lineIndex >= 0) result.emplace(row.alias, row);
        return result;
    }

    juce::TextButton* button(const char* label)
    {
        for (auto* child : panel->getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*>(child))
                if (b->getButtonText() == juce::String::fromUTF8(label)) return b;
        return nullptr;
    }

    void checkSelection()
    {
        if (!check("filtered_to_three", panel->diagnosticRowCount() == 3)) return finish();
        std::map<juce::String, int> visible;
        for (int i = 0; i < 3; ++i)
        {
            panel->diagnosticSelectRow(i);
            if (const auto row = panel->diagnosticSelectedEntry()) visible[row->alias] = i;
        }
        if (!check("alias_mapping", visible.count("pick-a") && visible.count("pick-b") && visible.count("pick-c"))) return finish();
        table->selectRow(0);
        table->selectRowsBasedOnModifierKeys(2, juce::ModifierKeys::shiftModifier, false);
        check("shift_selects_range", table->getNumSelectedRows() == 3);
        table->selectRow(1);
        check("ctrl_a_selects_visible_results", table->keyPressed(juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0))
            && table->getNumSelectedRows() == 3 && table->isRowSelected(2) && !table->isRowSelected(3));
        table->selectRow(visible.at("pick-a"));
        const auto open = button("打开编辑器"), copy = button("复制 OTO");
        check("single_row_actions_available", open && open->isEnabled() && copy && copy->isEnabled());
        table->selectRowsBasedOnModifierKeys(visible.at("pick-c"), juce::ModifierKeys::commandModifier, false);
        check("ctrl_adds_other_folder", table->getNumSelectedRows() == 2 && !table->isRowSelected(visible.at("pick-b")));

        table->getHeader().columnClicked(2, {});
        juce::MessageManager::callAsync([self = shared_from_this()] { self->checkSortedSelection(); });
    }

    void checkSortedSelection()
    {
        check("sort_keeps_selected_aliases", table->getNumSelectedRows() == 2 && !table->isRowSelected(1));
        int enabledButtons = 0;
        bool unrelatedEnabled = false;
        for (auto* child : panel->getChildren())
        {
            if (const auto* b = dynamic_cast<juce::TextButton*>(child); b && b->isVisible() && b->isEnabled())
            {
                ++enabledButtons;
                const auto allowed = b == button("删除条目") || b == button("2 段分")
                    || b == button("3 段分") || b == button("4 段分");
                unrelatedEnabled |= !allowed;
            }
            if (dynamic_cast<juce::ComboBox*>(child)) unrelatedEnabled |= child->isEnabled();
        }
        check("only_delete_and_three_region_counts_enabled", enabledButtons == 4 && !unrelatedEnabled);
        panel->diagnosticOpenEditor();
        check("multi_selection_cannot_open_single_editor", panel->diagnosticEditorWindow() == nullptr);
        check("mixed_count_has_no_toggle", panel->diagnosticToggledCount() == 0);
        const auto revision = SampleSettings::voicebankFilesRevision();
        panel->diagnosticSetRegionCount(3);
        const auto rows = records();
        if (!check("all_five_aliases_survive_count_edit", rows.size() == 5 && rows.count("pick-a")
                && rows.count("pick-b") && rows.count("pick-c") && rows.count("other") && rows.count("hidden"))) return finish();
        check("each_selected_alias_keeps_own_classes", rows.at("pick-a").mouClasses == "CVV" && rows.at("pick-c").mouClasses == "SVV");
        check("each_selected_alias_keeps_own_boundaries", rows.at("pick-a").jieGlideMs == 40 && rows.at("pick-c").jieGlideMs == 52);
        check("shared_legacy_rows_keep_unselected_classes", rows.at("pick-b").mouClasses == "CV"
            && rows.at("hidden").mouClasses == "CV" && rows.at("other").mouClasses == "SVVC");
        check("selection_and_common_count_retained", table->getNumSelectedRows() == 2 && panel->diagnosticToggledCount() == 3);
        check("new_revision_after_count", SampleSettings::voicebankFilesRevision() > revision);
        answerDelete(false);
    }

    void answerDelete(bool confirm, std::function<void()> after = {}, bool viaKey = false)
    {
        auto* remove = button("删除条目");
        if (!check("delete_button_available", remove && remove->isEnabled())) return finish();
        if (viaKey) table->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey, 0, 0));
        else remove->onClick();
        auto* alert = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if (!check("delete_opens_confirmation", alert != nullptr)) return finish();
        auto self = shared_from_this();
        juce::ModalComponentManager::getInstance()->attachCallback(alert,
            juce::ModalCallbackFunction::create([self, confirm, after](int)
            {
                juce::MessageManager::callAsync([self, confirm, after]
                {
                    if (after) { after(); return; }
                    if (confirm) return self->checkDeletion();
                    self->check("cancel_keeps_all_rows_and_selection", self->records().size() == 5
                        && self->table->getNumSelectedRows() == 2);
                    self->answerDelete(true);
                });
            }));
        check("delete_confirmation_buttons", alert->getNumButtons() == 2
            && alert->getButton(0)->getButtonText() == I18n::uiText("取消")
            && alert->getButton(1)->getButtonText() == I18n::uiText("确认删除"));
        alert->getButton(confirm ? 1 : 0)->triggerClick();
    }

    void checkDeletion()
    {
        const auto remaining = records();
        check("only_selected_aliases_deleted", remaining.size() == 3 && remaining.count("hidden")
            && remaining.count("pick-b") && remaining.count("other"));
        check("classic_timing_intact", classicHashes() == originalClassic);
        check("both_recordings_intact", bank.getChildFile("tone.wav").loadFileAsString() == "root recording bytes"
            && nested.getChildFile("tone.wav").loadFileAsString() == "nested recording bytes");
        for (int mode = 0; mode < 3; ++mode)
        {
            VoicebankSettingsComponent reopened(bank, mode != 0, mode == 2);
            reopened.diagnosticFilter("pick-");
            check("reopened_mode_has_correct_rows", reopened.diagnosticRowCount() == (mode == 0 ? 3 : 1));
        }
        checkDuplicateAndClassicDeletes();
        if (reference != juce::File{}) checkReferenceBank();
        checkScrollAfterDelete(0);
    }

    void checkScrollAfterDelete(int step)
    {
        // Distinct source files matter here. Two aliases of the same WAV can
        // match the deleted entry's old line number and mask a jump to row 0.
        const bool filtered = step == 1;
        const bool multiple = step == 2;
        const bool last = step == 3;
        const auto folder = bank.getSiblingFile("scroll-" + juce::Uuid().toString());
        juce::String data;
        for (int i = 0; i < 121; ++i)
        {
            const auto stem = i == 60 ? juce::String("jiao") : (i < 60 ? "a" : "z") + juce::String(i);
            data += stem + ".wav=" + (i % 2 == 0 ? "group-" : "") + stem + ",0,20,-500,30,5\r\n";
        }
        if (!check("scroll_fixture", folder.createDirectory().wasOk()
            && folder.getChildFile("oto.ini").replaceWithText(data))) return finish();
        panel = std::make_unique<VoicebankSettingsComponent>(folder, filtered || multiple, multiple);
        panel->setSize(840, 500);
        table = nullptr;
        for (auto* child : panel->getChildren())
            if (auto* list = dynamic_cast<juce::TableListBox*>(child)) table = list;
        if (!check("scroll_list", table != nullptr)) return finish();
        if (filtered) panel->diagnosticFilter("group-");
        const auto count = panel->diagnosticRowCount();
        const auto row = last ? count - 1 : count / 2;
        table->selectRow(row);
        const auto selected = panel->diagnosticSelectedEntry();
        if (!check("scroll_selected_recording", selected && (last || selected->sourceName == "jiao.wav")
                    && count == (filtered ? 61 : 121))) return finish();
        if (multiple) table->selectRowsBasedOnModifierKeys(row + 2, juce::ModifierKeys::commandModifier, false);
        const auto height = table->getRowHeight();
        panel->diagnosticScrollTo(37, last ? count * height : (row - 4) * height + 7);
        const auto before = panel->diagnosticScrollPosition();
        check("scrolled_on_both_axes", before.x > 0 && before.y > 0);
        answerDelete(true, [this, step, before, height, count, multiple, last]
        {
            const auto after = panel->diagnosticScrollPosition();
            std::cout << "delete_scroll_" << step << "=" << before.x << "," << before.y
                      << " -> " << after.x << "," << after.y << std::endl;
            check("deleted_rows_without_selecting_neighbour", table->getNumSelectedRows() == 0
                && panel->diagnosticRowCount() == count - (multiple ? 2 : 1));
            check("delete_keeps_view_or_clamps_at_bottom", after.x == before.x
                && after.y == before.y - (last ? height : 0));
            if (last) checkSorting();
            else checkScrollAfterDelete(step + 1);
        }, filtered);
    }

    void checkSorting()
    {
        const auto folder = bank.getSiblingFile("sort-" + juce::Uuid().toString());
        if (!check("sort_fixture", folder.getChildFile("low").createDirectory().wasOk()
            && folder.getChildFile("oto.ini").replaceWithText(
                "a10.wav=clip2,2,10,-10,10,-2\r\na2.wav=clip10,10,2,-2,2,-10\r\n"
                "zuo10.wav=z,0,0,0,0,0\r\n")
            && folder.getChildFile("oto4.ini").replaceWithText(
                "a10.wav=2,1,2,15\r\na2.wav=10,1,10,15\r\n")
            && folder.getChildFile("low/a5.wav").create().wasOk()
            && folder.getChildFile("a6.wav").create().wasOk())) return finish();
        for (int mode = 0; mode < 3; ++mode)
        {
            panel = std::make_unique<VoicebankSettingsComponent>(folder, mode != 0, mode == 2);
            juce::StringArray names;
            for (int row = 0; row < panel->diagnosticRowCount(); ++row)
            {
                panel->diagnosticSelectRow(row);
                if (auto entry = panel->diagnosticSelectedEntry()) names.add(entry->audioFile.getFileName());
            }
            check("mixed_bank_natural_order", names.joinIntoString(",") == "a2.wav,a5.wav,a6.wav,a10.wav,zuo10.wav");
        }
        table = nullptr;
        for (auto* child : panel->getChildren())
            if (auto* list = dynamic_cast<juce::TableListBox*>(child)) table = list;
        if (!check("sort_table", table && table->getHeader().getSortColumnId() == 1
                    && table->getHeader().isSortedForwards())) return finish();
        panel->diagnosticFilter("clip");
        panel->diagnosticSelectRow(0);
        checkHeaderClick(0);
    }

    void checkHeaderClick(int step)
    {
        // File name starts ascending. The first alias click selects ascending order.
        const int column = step / 2 + 1;
        const bool ascending = (step % 2 == 0) != (column == 1);
        table->getHeader().columnClicked(column, {});
        juce::MessageManager::callAsync([self = shared_from_this(), step, column, ascending]
        {
            auto& list = *self->table;
            auto& view = *self->panel;
            const bool a2First = (column == 1) == ascending;
            const auto selected = view.diagnosticSelectedEntry();
            std::cout << "sort_column=" << column << " ascending=" << ascending << std::endl;
            self->check("header_sort_and_identity", list.getHeader().getSortColumnId() == column
                && list.getHeader().isSortedForwards() == ascending
                && view.diagnosticRowCount() == 2 && view.diagnosticSelectedRow() == (a2First ? 0 : 1)
                && selected && selected->sourceName == "a2.wav");
            if (step == 0 && selected)
            {
                view.diagnosticReloadFile(selected->otoFile);
                view.diagnosticFilter("");
                const auto row = view.diagnosticSelectedEntry();
                self->check("descending_after_reload_and_filter", row && row->sourceName == "a2.wav"
                    && view.diagnosticRowCount() == 5 && view.diagnosticSelectedRow() == 4);
                view.diagnosticFilter("clip");
            }
            const auto position = view.diagnosticScrollPosition();
            for (int id = 3; id <= 8; ++id)
            {
                list.getHeader().columnClicked(id, {});
                self->check("parameter_header_keeps_sort", list.getHeader().getSortColumnId() == column
                    && list.getHeader().isSortedForwards() == ascending
                    && view.diagnosticScrollPosition() == position
                    && view.diagnosticSelectedRow() == (a2First ? 0 : 1));
            }
            if (step == 3) self->checkWritePrompt(0);
            else self->checkHeaderClick(step + 1);
        });
    }

    void checkWritePrompt(int step)
    {
        // Each write is attempted twice on a clean bank, cancelling first.
        static constexpr const char* actions[] = {
            "生成谋•OTO", "根据 OTO 生成", "根据谋 OTO 生成", "复制 OTO"
        };
        const int action = step / 2;
        const bool confirm = step % 2 != 0;
        const auto folder = bank.getSiblingFile("confirmation-" + juce::String(action));
        const auto original = folder.getChildFile("oto.ini");
        const auto recording = folder.getChildFile("tone.wav");
        const auto target = folder.getChildFile(action == 0 ? "otomou.ini" : action == 3 ? "oto.jie.ini" : "oto4.ini");
        if (!confirm)
        {
            if (!check("write_fixture", folder.createDirectory().wasOk()
                    && original.replaceWithText("tone.wav=one,0,20,-500,30,5\r\n")
                    && recording.replaceWithText("original")
                    && (action != 2 || folder.getChildFile("otomou.ini").replaceWithText("tone.wav=CVVV,0,20,45,180\r\n"))))
                return finish();
            panel = std::make_unique<VoicebankSettingsComponent>(folder, true, action != 2);
            panel->diagnosticSelectRow(0);
        }
        auto* control = button(actions[action]);
        if (!check("write_control", control && control->isEnabled())) return finish();
        const auto before = SampleSettings::voicebankFilesRevision();
        const auto hash = juce::SHA256(original).toHexString();
        control->onClick();
        auto* alert = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if (!check("write_confirmation_before_changes", alert && !target.existsAsFile()
                && !folder.getChildFile("oto.jie.ini").existsAsFile()
                && SampleSettings::voicebankFilesRevision() == before)) return finish();
        check("confirmation_cancel_first", alert->getNumButtons() == 2
            && alert->getButton(0)->getButtonText() == I18n::uiText("取消")
            && alert->getButton(1)->getButtonText() == I18n::uiText(action == 3 ? "确认复制" : "确认生成"));
        if (action == 3)
        {
            auto* alias = alert->getTextEditor("alias");
            if (!check("copy_single_alias_prompt", alias != nullptr)) return finish();
            alias->setText("second", false);
        }
        auto self = shared_from_this();
        juce::ModalComponentManager::getInstance()->attachCallback(alert,
            juce::ModalCallbackFunction::create([=](int result)
            {
                juce::MessageManager::callAsync([=]
                {
                    self->check("single_confirmation", result == int(confirm)
                        && juce::Component::getCurrentlyModalComponent() == nullptr);
                    self->check("write_preserves_original", hash == juce::SHA256(original).toHexString()
                        && recording.loadFileAsString() == "original");
                    if (!confirm)
                    {
                        const auto item = self->panel->diagnosticSelectedEntry();
                        self->check("cancel_preserves_bank_and_selection", !target.existsAsFile()
                            && !folder.getChildFile("oto.jie.ini").existsAsFile()
                            && SampleSettings::voicebankFilesRevision() == before && item && item->alias == "one");
                    }
                    else
                    {
                        self->check("confirm_writes_target", target.existsAsFile()
                            && target.loadFileAsString().contains(action == 3 ? "tone.wav=second," : "tone.wav="));
                        if (action == 3)
                        {
                            const auto item = self->panel->diagnosticSelectedEntry();
                            self->check("one_copy_selected", item && item->alias == "second"
                                && self->panel->diagnosticRowCount() == 2);
                        }
                    }
                    if (step == 7) self->finish();
                    else self->checkWritePrompt(step + 1);
                });
            }));
        if (confirm) alert->getButton(1)->triggerClick();
        else if (action % 2 == 0) alert->getButton(0)->triggerClick();
        else static_cast<juce::Component&>(*alert).keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    }

    void checkReferenceBank()
    {
        const auto copy = bank.getSiblingFile("reference-" + juce::Uuid().toString());
        if (!check("isolated_reference_copy", reference.isDirectory() && reference != copy
                && !copy.isAChildOf(reference) && copy.createDirectory().wasOk())) return;
        for (const auto* name : {"oto.ini", "oto.jie.ini", "otomou.ini", "oto4.ini"})
        {
            const auto src = reference.getChildFile(name);
            if (src.existsAsFile() && !check("copy_bank_settings", src.copyFileTo(copy.getChildFile(name)))) return;
        }
        HachiLookAndFeel look;
        {
            // Include loose recordings when checking the display. Only edit the isolated OTO copy below.
            VoicebankSettingsComponent view(reference, true, true);
            view.setLookAndFeel(&look);
            view.setSize(1240, 600);
            juce::String previous;
            int unlisted = 0;
            bool natural = true;
            for (int i = 0; i < view.diagnosticRowCount(); ++i)
            {
                view.diagnosticSelectRow(i);
                auto entry = view.diagnosticSelectedEntry();
                if (!entry) { natural = false; break; }
                auto name = entry->audioFile.getFileName();
                if (i < 12) std::cout << "file[" << i << "]=" << name << std::endl;
                if (entry->lineIndex < 0) ++unlisted;
                if (previous.compareNatural(name) > 0) natural = false;
                previous = name;
            }
            std::cout << "reference_total=" << view.diagnosticRowCount() << " unlisted=" << unlisted << std::endl;
            check("reference_all_filenames_natural", natural);
            view.diagnosticSelectRow(0);
            view.diagnosticScrollTo(0, 0);
            for (auto* child : view.getChildren())
                if (auto* list = dynamic_cast<juce::TableListBox*>(child))
                {
                    auto file = copy.getChildFile("filename-sort.png").createOutputStream();
                    check("reference_sort_screenshot", file && juce::PNGImageFormat().writeImageToStream(
                        list->createComponentSnapshot(list->getLocalBounds()), *file));
                }
        }
        VoicebankSettingsComponent real(copy, true, true);
        real.setLookAndFeel(&look);
        real.setSize(1040, 600);
        real.diagnosticFilter(".wav");
        const auto count = real.diagnosticRowCount();
        std::cout << "reference_visible_count=" << count << std::endl;
        juce::TableListBox* list = nullptr;
        for (auto* child : real.getChildren())
            if (auto* candidate = dynamic_cast<juce::TableListBox*>(child)) list = candidate;
        if (!check("reference_multiple_rows", list != nullptr && count > 1)) return;
        list->keyPressed(juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0));
        if (!check("reference_filtered_select_all", list->getNumSelectedRows() == count)) return;
        const int newCount = real.diagnosticToggledCount() == 3 ? 2 : 3;
        real.diagnosticSetRegionCount(newCount);
        bool filterActive = false;
        for (auto* child : real.getChildren())
            if (const auto* field = dynamic_cast<juce::TextEditor*>(child))
                filterActive |= !field->isReadOnly() && field->getText() == ".wav";
        check("reference_retains_selection_and_filter", filterActive && real.diagnosticRowCount() == count
            && list->getNumSelectedRows() == count && real.diagnosticToggledCount() == newCount);
        juce::StringArray warnings;
        const auto reloaded = SampleSettings::loadVoicebankOto(copy, warnings, true, true);
        int matches = 0;
        for (const auto& row : reloaded)
            if (row.sourceName.containsIgnoreCase(".wav") && SampleSettings::mouRegionCount(row.mouClasses) == newCount)
                ++matches;
        check("reference_changes_persist", matches == count);
        auto imageFile = copy.getChildFile("multiselect.png").createOutputStream();
        juce::PNGImageFormat png;
        check("reference_screenshot", imageFile && png.writeImageToStream(real.createComponentSnapshot(real.getLocalBounds()), *imageFile));
    }

    void checkDuplicateAndClassicDeletes()
    {
        const auto folder = bank.getSiblingFile("duplicates-" + juce::Uuid().toString());
        const auto original = folder.getChildFile("oto.ini");
        const auto timed = juce::String("tone.wav=dup,0,20,-500,30,5\r\n");
        check("repeat_alias_fixture", folder.createDirectory().wasOk()
            && original.replaceWithText(timed + timed + "tone.wav=other,0,20,-500,30,5\r\n")
            && folder.getChildFile("orphan.wav").replaceWithText("unregistered recording")
            && folder.getChildFile("otomou.ini").replaceWithText(
                ";@oto-alias 1=dup\r\ntone.wav=CV,0,10,20,30\r\n"
                ";@oto-alias 2=dup\r\ntone.wav=SCVV,0,41,62,83\r\n"
                ";@oto-alias 1=other\r\ntone.wav=SS,0,1,2,3\r\n")
            && folder.getChildFile("oto4.ini").replaceWithText(
                ";@oto-alias 1=dup\r\ntone.wav=0,15,25,35\r\n"
                ";@oto-alias 2=dup\r\ntone.wav=0,45,65,85\r\n"));
        juce::StringArray warnings;
        juce::String error;
        const auto mou = SampleSettings::loadVoicebankOto(folder, warnings, true, true);
        std::vector<VoicebankOtoEntry> selected;
        for (const auto& row : mou)
            if ((row.alias == "dup" && row.aliasOccurrence == 1) || row.alias == "other") selected.push_back(row);
        if (!check("remove_first_duplicate_and_other", selected.size() == 2
                && SampleSettings::deleteVoicebankOtoEntries(selected, error))) return;
        for (bool useMou : {false, true})
        {
            const auto survivors = SampleSettings::loadVoicebankOto(folder, warnings, true, useMou, original);
            check(useMou ? "remaining_mou_tag_renumbered" : "remaining_jie_tag_renumbered",
                survivors.size() == 1 && survivors[0].alias == "dup" && survivors[0].aliasOccurrence == 1
                && survivors[0].jieGlideMs == (useMou ? 62 : 65)
                && (!useMou || survivors[0].mouClasses == "SCVV"));
        }
        const auto classic = SampleSettings::loadVoicebankOto(folder, warnings);
        selected.clear();
        std::vector<VoicebankOtoEntry> orphan;
        for (const auto& row : classic)
        {
            if (row.lineIndex >= 0 && row.alias == "dup") selected.push_back(row);
            if (row.lineIndex < 0 && row.sourceName == "orphan.wav") orphan.push_back(row);
        }
        const auto before = juce::SHA256(original).toHexString();
        check("unregistered_recording_cannot_be_deleted", orphan.size() == 1
            && !SampleSettings::deleteVoicebankOtoEntries(orphan, error) && original.existsAsFile()
            && juce::SHA256(original).toHexString() == before
            && folder.getChildFile("orphan.wav").loadFileAsString() == "unregistered recording");
        check("classic_bulk_delete", selected.size() == 2 && SampleSettings::deleteVoicebankOtoEntries(selected, error));
        const auto classicLeft = SampleSettings::loadVoicebankOto(folder, warnings, false, false, original);
        check("classic_remaining_alias", classicLeft.size() == 1 && classicLeft[0].alias == "other");
        auto stale = classicLeft;
        original.appendText(";external edit\r\n");
        const auto externalHash = juce::SHA256(original).toHexString();
        check("stale_delete_keeps_external_edit", !stale.empty()
            && !SampleSettings::deleteVoicebankOtoEntries(stale, error) && juce::SHA256(original).toHexString() == externalHash);
    }

    void finish() { done(ok); }

    juce::File bank, nested, reference;
    std::unique_ptr<VoicebankSettingsComponent> panel;
    juce::TableListBox* table = nullptr;
    juce::StringArray originalClassic;
    std::function<void(bool)> done;
    bool ok = true;
};
}
