#include "VoicebankSettingsComponent.h"
#include <map>
#include <set>
#include <tuple>
#include "backend/LegacyTextCodec.h"
#include "OtoWaveformEditorComponent.h"
#include "backend/UtauRenderer.h"
#include <algorithm>
#include <numeric>

namespace hachi
{
namespace
{
juce::String utf8(const char* text) { return juce::String::fromUTF8(text); }

// Keep cancellation first and never bind Enter to a write operation.
template <typename Action>
void confirmOtoChange(VoicebankSettingsComponent& owner, juce::AlertWindow* dialog,
                      const char* confirmLabel, Action apply)
{
    dialog->addButton(I18n::uiText("取消"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->addButton(I18n::uiText(confirmLabel), 1);
    juce::Component::SafePointer<VoicebankSettingsComponent> safe(&owner);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe, dialog, apply = std::move(apply)](int result)
        {
            if (result == 1 && safe != nullptr) apply(*safe, *dialog);
        }), true);
}

constexpr std::array<const char*, 9> detailNames {
    "文件名", "别名", "偏移", "辅音", "截止", "先行声音", "重叠", "oto.ini",
    "界•OTO"
};
}

VoicebankSettingsComponent::VoicebankSettingsComponent(juce::File voicebankRoot,
                                                       bool jieMode,
                                                       bool mouMode,
                                                       juce::String initialAlias)
    : jie(jieMode), mou(mouMode), pendingAlias(std::move(initialAlias)),
      root(std::move(voicebankRoot)), table("oto table", this)
{
    setOpaque(true);
    rootLabel.setText(root.getFullPathName(), juce::dontSendNotification);
    rootLabel.setTooltip(root.getFullPathName());
    rootLabel.setColour(juce::Label::textColourId, Palette::textMuted);
    addAndMakeVisible(rootLabel);

    searchLabel.setText(utf8("搜索"), juce::dontSendNotification);
    searchLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(searchLabel);
    searchEditor.setTextToShowWhenEmpty(utf8("文件名、别名或子目录"), Palette::textMuted);
    searchEditor.onTextChange = [this] { applyFilter(); };
    addAndMakeVisible(searchEditor);

    table.setModel(this);
    table.setMultipleSelectionEnabled(true);
    table.setTooltip(I18n::uiText("Ctrl 点击逐个选择，Shift 点击连续选择，Ctrl+A 选择当前列表。"));
    table.setColour(juce::ListBox::backgroundColourId, Palette::graphBackground);
    table.setColour(juce::ListBox::outlineColourId, Palette::border);
    table.setOutlineThickness(1);
    auto& header = table.getHeader();
    header.addColumn(utf8("文件名"), 1, 145, 80, 260,
                     juce::TableHeaderComponent::defaultFlags | juce::TableHeaderComponent::sortedForwards);
    header.addColumn(utf8("别名"), 2, 120, 70, 240);
    constexpr int parameterFlags = juce::TableHeaderComponent::defaultFlags & ~juce::TableHeaderComponent::sortable;
    header.addColumn(utf8("偏移"), 3, 76, 55, 120, parameterFlags);
    header.addColumn(utf8("辅音"), 4, 76, 55, 120, parameterFlags);
    header.addColumn(utf8("截止"), 5, 76, 55, 120, parameterFlags);
    header.addColumn(utf8("先行声音"), 6, 92, 70, 130, parameterFlags);
    header.addColumn(utf8("重叠"), 7, 76, 55, 120, parameterFlags);
    if (jie) header.addColumn(utf8("界•OTO"), 8, 150, 100, 240, parameterFlags);
    addAndMakeVisible(table);

    detailsTitle.setText(utf8("所选条目"), juce::dontSendNotification);
    detailsTitle.setFont(detailsTitle.getFont().boldened());
    addAndMakeVisible(detailsTitle);
    for (std::size_t index = 0; index < visibleDetailCount(); ++index)
    {
        detailLabels[index].setText(utf8(detailNames[index]), juce::dontSendNotification);
        detailLabels[index].setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(detailLabels[index]);
        detailEditors[index].setReadOnly(true);
        detailEditors[index].setCaretVisible(false);
        detailEditors[index].setSelectAllWhenFocused(true);
        addAndMakeVisible(detailEditors[index]);
    }

    const auto setupGeneration = [this](juce::TextButton& button, const juce::String& message,
                                        void (VoicebankSettingsComponent::*generate)())
    {
        button.onClick = [this, &button, message, generate]
        {
            if (table.getNumSelectedRows() > 1) return;
            auto* dialog = new juce::AlertWindow(button.getButtonText() + utf8(" · ") + root.getFileName(),
                message, juce::MessageBoxIconType::WarningIcon, this);
            confirmOtoChange(*this, dialog, "确认生成",
                [generate](VoicebankSettingsComponent& panel, juce::AlertWindow&) { (panel.*generate)(); });
        };
        addAndMakeVisible(button);
    };
    const auto fromOto = I18n::uiText("将按整个音源库的 oto.ini 更新 {target}，包括筛选隐藏的条目。独立时序可能同步更改。移除旧分区前会先备份。");
    if (jie && !mou)
    {
        createJieFromMouButton.setButtonText(utf8("根据谋 OTO 生成"));
        createJieFromMouButton.setTooltip(utf8("读取同一采样及起点对应的四段谋 OTO，更新完整界分区；"
            "跳过两段、三段及未匹配条目。更新前备份原有界分区。"));
        setupGeneration(createJieFromMouButton,
            I18n::uiText("将根据整个音源库中匹配的四段谋•OTO 更新界•OTO。跳过两段、三段和未匹配的条目，更新前备份已有界分区。"),
            &VoicebankSettingsComponent::createJieFromMou);
    }
    if (mou)
    {
        countLabel.setText(utf8("分区"), juce::dontSendNotification);
        countLabel.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(countLabel);
        for (int index = 0; index < 3; ++index)
        {
            const auto count = index + 2;
            auto& button = countButtons[static_cast<std::size_t>(index)];
            button.setButtonText(juce::String(count) + utf8(" 段分"));
            button.setTooltip(utf8("把所选条目改成 ") + juce::String(count)
                + utf8(" 个区，立即写入谋•OTO；保留仍在的音素字母，"
                       "新增的先当元音。"));
            button.setColour(juce::TextButton::buttonOnColourId, Palette::accent);
            button.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
            button.setClickingTogglesState(true);
            button.setRadioGroupId(0x6d6f76);
            button.setConnectedEdges(
                (index > 0 ? juce::Button::ConnectedOnLeft : 0)
                | (index < 2 ? juce::Button::ConnectedOnRight : 0));
            button.onClick = [this, count] { setSelectedRegionCount(count); };
            button.setEnabled(false);
            addAndMakeVisible(button);
        }
    }

    statusLabel.setColour(juce::Label::textColourId, Palette::textMuted);
    addAndMakeVisible(statusLabel);
    openEditorButton.setButtonText(utf8("打开编辑器"));
    openEditorButton.setTooltip(utf8("用波形和可拖动时序标记编辑所选 oto.ini 条目"));
    openEditorButton.onClick = [this]
    {
        juce::Component::SafePointer<VoicebankSettingsComponent> safe(this);
        juce::MessageManager::callAsync([safe]
        {
            if (safe != nullptr) safe->openSelectedEditor();
        });
    };
    openEditorButton.setEnabled(false);
    addAndMakeVisible(openEditorButton);
    duplicateButton.setButtonText(utf8("复制 OTO"));
    duplicateButton.setTooltip(utf8("复制所选 OTO 参数并填写新别名；不会复制音频文件"));
    duplicateButton.onClick = [this] { duplicateSelectedEntry(); };
    duplicateButton.setEnabled(false);
    addAndMakeVisible(duplicateButton);
    deleteButton.setButtonText(I18n::uiText("删除条目"));
    deleteButton.onClick = [this] { requestDeleteEntries(); };
    addAndMakeVisible(deleteButton);
    if (jie)
    {
        createJieButton.setButtonText(utf8("根据 OTO 生成"));
        createJieButton.setTooltip(utf8("按原 oto.ini 的条目顺序生成界•OTO，每个别名单独保留分区。"));
        setupGeneration(createJieButton,
            fromOto.replace("{target}", utf8("界•OTO (oto4.ini)")),
            &VoicebankSettingsComponent::createJieOto);
    }
    if (mou)
    {
        createMouButton.setButtonText(utf8("生成谋•OTO"));
        createMouButton.setTooltip(utf8("按原 oto.ini 的条目顺序生成谋•OTO，每个别名单独保留分区与类别。"));
        setupGeneration(createMouButton,
            fromOto.replace("{target}", utf8("谋•OTO (otomou.ini)")),
            &VoicebankSettingsComponent::createMouOto);
    }
    reloadButton.setButtonText(utf8("刷新列表"));
    reloadButton.setTooltip(utf8("重新扫描音源库文件夹："
        "重读全部 oto.ini，并让渲染丢弃已缓存的解析结果"));
    reloadButton.onClick = [this] { if (table.getNumSelectedRows() <= 1) refreshFromDisk(); };
    addAndMakeVisible(reloadButton);

    encodingLabel.setText(utf8("目录读取编码"),juce::dontSendNotification);addAndMakeVisible(encodingLabel);
    addAndMakeVisible(encodingFolder);addAndMakeVisible(encodingChoice);
    encodingFolders.push_back(root);juce::Array<juce::File> otoFiles;root.findChildFiles(otoFiles,juce::File::findFiles,true,"oto.ini");
    for(const auto& f:otoFiles)if(std::find(encodingFolders.begin(),encodingFolders.end(),f.getParentDirectory())==encodingFolders.end())encodingFolders.push_back(f.getParentDirectory());
    for(size_t i=0;i<encodingFolders.size();++i)encodingFolder.addItem(i==0?utf8("音源根目录"):encodingFolders[i].getRelativePathFrom(root),(int)i+1);
    encodingFolder.setSelectedId(1,juce::dontSendNotification);
    encodingChoice.addItem(utf8("自动识别"),1);for(const auto cp:{65001,932,936,950,54936})encodingChoice.addItem(backend::LegacyTextCodec::name(cp),cp);
    encodingChoice.setTooltip(utf8("仅改变该目录文本的读取方式并记住设置，不转换原文件；保存时保持读取编码。UTF-8 BOM / 声明优先。"));
    encodingFolder.onChange=[this]{refreshEncodingChoice();};
    encodingChoice.onChange=[this]
    {
        if (table.getNumSelectedRows() > 1) return;
        const auto i=encodingFolder.getSelectedId()-1;if(i<0||i>=(int)encodingFolders.size())return;
        const auto dir=encodingFolders[(size_t)i];const auto cp=encodingChoice.getSelectedId();juce::String error;
        if(!backend::LegacyTextCodec::setDirectoryCodePage(dir,cp==1?0:cp,error))
        {juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,utf8("无法保存编码设置"),error);refreshEncodingChoice();return;}
        refreshFromDisk();encodingFolder.setSelectedId(i+1,juce::dontSendNotification);refreshEncodingChoice();
    };
    refreshEncodingChoice();
    setSize(1040, 600);
    reload();
}

VoicebankSettingsComponent::~VoicebankSettingsComponent()
{
    editorWindows.clear();
    table.setModel(nullptr);
}

void VoicebankSettingsComponent::paint(juce::Graphics& g)
{
    g.fillAll(Palette::panel);
}

void VoicebankSettingsComponent::resized()
{
    auto area = getLocalBounds().reduced(12);
    auto top = area.removeFromTop(30);
    rootLabel.setBounds(top.removeFromLeft(std::max(260, top.getWidth() - 360)));
    searchLabel.setBounds(top.removeFromLeft(52));
    searchEditor.setBounds(top.reduced(0, 2));
    area.removeFromTop(8);
    auto encodingRow=area.removeFromTop(30);encodingLabel.setBounds(encodingRow.removeFromLeft(116));encodingChoice.setBounds(encodingRow.removeFromRight(170));encodingRow.removeFromRight(8);encodingFolder.setBounds(encodingRow);area.removeFromTop(8);
    auto bottom = area.removeFromBottom(32);
    reloadButton.setBounds(bottom.removeFromRight(96).reduced(0, 2));
    bottom.removeFromRight(8);
    openEditorButton.setBounds(bottom.removeFromRight(112).reduced(0, 2));
    bottom.removeFromRight(8);
    duplicateButton.setBounds(bottom.removeFromRight(104).reduced(0, 2));
    bottom.removeFromRight(8);
    deleteButton.setBounds(bottom.removeFromRight(88).reduced(0, 2));
    if (jie)
    {
        bottom.removeFromRight(8);
        createJieButton.setBounds(bottom.removeFromRight(126).reduced(0, 2));
    }
    if (mou)
    {
        bottom.removeFromRight(8);
        createMouButton.setBounds(bottom.removeFromRight(118).reduced(0, 2));
    }
    statusLabel.setBounds(bottom);
    if (jie && !mou)
    {
        bottom.removeFromRight(8);
        createJieFromMouButton.setBounds(bottom.removeFromRight(146).reduced(0, 2));
        statusLabel.setBounds(bottom);
    }
    area.removeFromBottom(8);

    auto details = area.removeFromRight(310);
    area.removeFromRight(10);
    table.setBounds(area);
    detailsTitle.setBounds(details.removeFromTop(28));
    details.removeFromTop(4);
    if (mou)
    {
        // Keep the batch controls visible even at the minimum window height.
        auto row = details.removeFromTop(35);
        countLabel.setBounds(row.removeFromLeft(74));
        row = row.reduced(0, 3);
        const auto cell = row.getWidth() / 3;
        for (int index = 0; index < 3; ++index)
            countButtons[static_cast<std::size_t>(index)].setBounds(
                index < 2 ? row.removeFromLeft(cell) : row);
    }
    const auto rowHeight = std::min(35, details.getHeight() / static_cast<int>(visibleDetailCount()));
    const auto pathHeight = std::min(56, details.getHeight() - (static_cast<int>(visibleDetailCount()) - 1) * rowHeight);
    for (std::size_t index = 0; index < visibleDetailCount(); ++index)
    {
        auto row = details.removeFromTop(index == 7 ? pathHeight : rowHeight);
        detailLabels[index].setBounds(row.removeFromLeft(74));
        detailEditors[index].setBounds(row.reduced(0, 3));
    }
}

int VoicebankSettingsComponent::getNumRows()
{
    return static_cast<int>(filteredRows.size());
}

void VoicebankSettingsComponent::paintRowBackground(juce::Graphics& g, int rowNumber,
                                                     int width, int height,
                                                     bool rowIsSelected)
{
    if (rowIsSelected) g.fillAll(Palette::accent.withAlpha(0.72f));
    else if ((rowNumber & 1) != 0) g.fillAll(Palette::panelRaised.withAlpha(0.45f));
    g.setColour(Palette::border.withAlpha(0.45f));
    g.drawHorizontalLine(height - 1, 0.0f, static_cast<float>(width));
}

void VoicebankSettingsComponent::paintCell(juce::Graphics& g, int rowNumber, int columnId,
                                            int width, int height, bool rowIsSelected)
{
    if (!juce::isPositiveAndBelow(rowNumber, static_cast<int>(filteredRows.size()))) return;
    const auto& entry = entries[static_cast<std::size_t>(filteredRows[static_cast<std::size_t>(rowNumber)])];
    juce::String text;
    switch (columnId)
    {
        case 1: text = entry.sourceName; break;
        case 2: text = entry.alias; break;
        case 3: text = formatMilliseconds(entry.offsetMs); break;
        case 4: text = formatMilliseconds(entry.consonantMs); break;
        case 5: text = formatMilliseconds(entry.cutoffMs); break;
        case 6: text = formatMilliseconds(entry.preutteranceMs); break;
        case 7: text = formatMilliseconds(entry.overlapMs); break;
        case 8: text = jieSummary(entry); break;
        default: break;
    }
    g.setColour(rowIsSelected ? juce::Colours::white : Palette::text);
    g.setFont(13.0f);
    const bool unlisted = columnId == 1 && entry.lineIndex < 0;
    g.drawText(text, 6, 0, width - (unlisted ? 23 : 10), height, columnId <= 2
        ? juce::Justification::centredLeft : juce::Justification::centredRight, true);
    if (unlisted)
    {
        g.setColour(rowIsSelected ? juce::Colours::white : juce::Colour(0xffffbc62));
        g.drawEllipse(static_cast<float>(width - 14), (height - 7) * 0.5f, 7.0f, 7.0f, 1.4f);
    }
    g.setColour(Palette::border.withAlpha(0.45f));
    g.drawVerticalLine(width - 1, 0.0f, static_cast<float>(height));
}

juce::String VoicebankSettingsComponent::getCellTooltip(int rowNumber, int columnId)
{
    if (columnId == 1 && juce::isPositiveAndBelow(rowNumber, getNumRows()))
    {
        const auto& entry = entries[static_cast<std::size_t>(filteredRows[static_cast<std::size_t>(rowNumber)])];
        if (entry.lineIndex < 0)
            return utf8("尚未写入 oto 的音频：") + entry.sourceName + "\n" + table.getTooltip();
    }
    return table.getTooltip();
}

void VoicebankSettingsComponent::selectedRowsChanged(int)
{
    refreshDetails();
}

void VoicebankSettingsComponent::cellDoubleClicked(int rowNumber, int,
                                                    const juce::MouseEvent& event)
{
    if (table.getNumSelectedRows() == 1 && table.isRowSelected(rowNumber)
        && !event.mods.isShiftDown() && !event.mods.isCommandDown())
    {
        juce::Component::SafePointer<VoicebankSettingsComponent> safe(this);
        juce::MessageManager::callAsync([safe]
        {
            if (safe != nullptr) safe->openSelectedEditor();
        });
    }
}

void VoicebankSettingsComponent::refreshEncodingChoice()
{
    const auto i=encodingFolder.getSelectedId()-1;if(i<0||i>=(int)encodingFolders.size())return;
    const auto cp=backend::LegacyTextCodec::directoryCodePage(encodingFolders[(size_t)i]);encodingChoice.setSelectedId(cp==0?1:cp,juce::dontSendNotification);
}

void VoicebankSettingsComponent::refreshFromDisk()
{
    // Reloading the table alone is not enough: the renderer keeps its own
    // parse of the voicebank, so without this the list would show a sample
    // that playback still knows nothing about.
    backend::UtauRenderer::invalidateVoicebankCache();
    reload();
}

void VoicebankSettingsComponent::reload(const juce::File& onlyOtoFile)
{
    const auto preferred = selectedEntries();
    const auto scrollPosition = entries.empty() ? std::nullopt
                                                : std::optional(table.getViewport()->getViewPosition());
    if (onlyOtoFile != juce::File{})
    {
        juce::StringArray fileWarnings;
        auto refreshed = SampleSettings::loadVoicebankOto(root, fileWarnings, jie, mou, onlyOtoFile);
        if (refreshed.empty() && !fileWarnings.isEmpty())
        {
            statusLabel.setText(fileWarnings.joinIntoString("; "),juce::dontSendNotification);
            return;
        }
        // Retain unregistered audio rows without scanning any audio directories.
        for (const auto& old : entries)
            if (old.otoFile == onlyOtoFile && old.lineIndex < 0
                && std::none_of(refreshed.begin(),refreshed.end(),[&](const auto& e){return e.audioFile==old.audioFile;}))
                refreshed.push_back(old);
        auto insertAt = std::find_if(entries.begin(),entries.end(),[&](const auto& e){return e.otoFile==onlyOtoFile;});
        const auto position = static_cast<size_t>(insertAt-entries.begin());
        entries.erase(std::remove_if(entries.begin(),entries.end(),[&](const auto& e){return e.otoFile==onlyOtoFile;}),entries.end());
        entries.insert(entries.begin()+static_cast<std::ptrdiff_t>(std::min(position,entries.size())),refreshed.begin(),refreshed.end());
    }
    else
    {
        entries = SampleSettings::loadVoicebankOto(root, warnings, jie, mou);
    }

    rebuildRowOrder();
    unregisteredAudio.clear();
    for (const auto& entry : entries)
        if (entry.lineIndex < 0)
            unregisteredAudio.add(entry.audioFile.getRelativePathFrom(root));
    unregisteredAudio.sortNatural();
    applyFilter(preferred, scrollPosition);
}

void VoicebankSettingsComponent::sortOrderChanged(int, bool)
{
    // filteredRows still identifies the old selection until applyFilter remaps it.
    rebuildRowOrder();
    applyFilter(selectedEntries(), table.getViewport()->getViewPosition());
}

void VoicebankSettingsComponent::rebuildRowOrder()
{
    // Keep the loader's alias priority and OTO identities intact. Search only
    // filters this permutation, so typing does not repeatedly sort the bank.
    const auto& header = table.getHeader();
    const int column = header.getSortColumnId();
    const bool ascending = header.isSortedForwards();
    orderedRows.resize(entries.size());
    std::iota(orderedRows.begin(), orderedRows.end(), 0);
    std::vector<juce::String> names;
    names.reserve(entries.size());
    for (const auto& entry : entries)
        names.push_back(entry.audioFile.getFileName());

    std::stable_sort(orderedRows.begin(), orderedRows.end(), [&](int left, int right)
    {
        const auto i = static_cast<std::size_t>(left), j = static_cast<std::size_t>(right);
        const auto& a = entries[i];
        const auto& b = entries[j];
        int order = column == 2 ? a.alias.compareNatural(b.alias) : 0;
        if (order == 0) order = names[i].compareNatural(names[j]);
        if (order == 0) order = a.audioFile.getFullPathName().compareNatural(b.audioFile.getFullPathName());
        if (order == 0 && column == 1) order = a.alias.compareNatural(b.alias);
        return ascending ? order < 0 : order > 0;
    });
}

void VoicebankSettingsComponent::applyFilter(const std::vector<VoicebankOtoEntry>& preferred,
                                            std::optional<juce::Point<int>> scrollPosition)
{
    const auto filter = searchEditor.getText().trim();
    filteredRows.clear();
    std::map<juce::String,juce::String> relativePaths;
    for (const int index : orderedRows)
    {
        if (filter.isEmpty()) { filteredRows.push_back(index); continue; }
        const auto& entry = entries[static_cast<std::size_t>(index)];
        auto [path,inserted]=relativePaths.try_emplace(entry.otoFile.getFullPathName());
        if(inserted)path->second=entry.otoFile.getRelativePathFrom(root);
        const auto searchable = entry.sourceName + "\n" + entry.alias + "\n" + path->second;
        if (searchable.containsIgnoreCase(filter)) filteredRows.push_back(index);
    }
    table.updateContent();
    table.repaint();
    const auto warningText = warnings.isEmpty()
        ? juce::String{} : utf8("；警告 ") + juce::String(warnings.size());
    const auto strayText = unregisteredAudio.isEmpty() ? juce::String{}
        : utf8("；") + juce::String(unregisteredAudio.size()) + utf8(" 个音频尚未写入 oto");
    statusLabel.setText(utf8("共 ") + juce::String(entries.size()) + utf8(" 条，当前显示 ")
        + juce::String(filteredRows.size()) + warningText + strayText,
        juce::dontSendNotification);
    auto tooltip = warnings;
    if (!unregisteredAudio.isEmpty())
    {
        tooltip.add(utf8("尚未写入 oto 的音频："));
        tooltip.addArray(unregisteredAudio);
    }
    statusLabel.setTooltip(tooltip.joinIntoString("\n"));
    if (filteredRows.empty())
    {
        table.setSelectedRows({}, juce::dontSendNotification);
        refreshDetails();
        pendingAlias.clear();
        return;
    }
    auto row = 0;
    bool restored = false;
    if (preferred.size() > 1 && pendingAlias.isEmpty())
    {
        const auto key = [](const VoicebankOtoEntry& e)
        {
            return std::make_tuple(e.otoFile.getFullPathName(), e.sourceName, e.alias, e.aliasOccurrence);
        };
        std::set<decltype(key(preferred.front()))> keys;
        for (const auto& e : preferred) keys.insert(key(e));
        juce::SparseSet<int> visibleSelection;
        for (int i = 0; i < getNumRows(); ++i)
        {
            const auto index = filteredRows[static_cast<std::size_t>(i)];
            if (keys.count(key(entries[static_cast<std::size_t>(index)])))
                visibleSelection.addRange({ i, i + 1 });
        }
        table.setSelectedRows(visibleSelection, juce::dontSendNotification);
        refreshDetails();
        if (scrollPosition) table.getViewport()->setViewPosition(*scrollPosition);
        return;
    }
    if (preferred.size() == 1)
    {
        const auto& previous = preferred.front();
        for (size_t i=0;i<filteredRows.size();++i)
        {
            const auto& e=entries[(size_t)filteredRows[i]];
            if (e.otoFile!=previous.otoFile || e.sourceName!=previous.sourceName) continue;
            if (e.alias==previous.alias && e.aliasOccurrence==previous.aliasOccurrence) {row=(int)i;restored=true;}
            if (e.lineIndex>=0 && e.lineIndex==previous.lineIndex) {row=(int)i;restored=true;break;}
        }
    }
    // A disk refresh can remove the selected row. Preserve the viewport
    // independently of that row, without selecting the first remaining entry.
    const bool keepPosition = scrollPosition && pendingAlias.isEmpty();
    if (pendingAlias.isNotEmpty())
    {
        const auto target = SampleSettings::findEntryForAlias(entries, pendingAlias);
        for (std::size_t index = 0; index < filteredRows.size(); ++index)
            if (filteredRows[index] == target) { row = static_cast<int>(index); break; }
        pendingAlias.clear();
    }
    if (keepPosition && !restored) table.setSelectedRows({}, juce::dontSendNotification);
    else table.selectRow(row, true, true);
    refreshDetails();
    if (keepPosition) table.getViewport()->setViewPosition(*scrollPosition);
    else table.scrollToEnsureRowIsOnscreen(row);
}

void VoicebankSettingsComponent::refreshDetails()
{
    std::array<juce::String, 9> values;
    const auto rows = table.getSelectedRows();
    const auto multiple = rows.size() > 1;
    detailsTitle.setText(multiple ? I18n::uiText("已选 {n} 个条目").replace("{n}", juce::String(rows.size()))
                                  : utf8("所选条目"), juce::dontSendNotification);
    const auto* single = selectedEntry();
    openEditorButton.setEnabled(single != nullptr);
    duplicateButton.setEnabled(single != nullptr);
    for (juce::Component* control : std::array<juce::Component*, 6>{
             &reloadButton, &createJieButton, &createMouButton, &createJieFromMouButton,
             &encodingFolder, &encodingChoice })
        control->setEnabled(!multiple);
    if (single != nullptr)
    {
        const auto& entry = *single;
        for(size_t i=0;i<encodingFolders.size();++i)if(encodingFolders[i]==entry.otoFile.getParentDirectory())
        {encodingFolder.setSelectedId((int)i+1,juce::dontSendNotification);refreshEncodingChoice();break;}
        encodingFolder.setTooltip(utf8("此条目实际读取编码：")+entry.sourceEncoding);
        values = { entry.sourceName, entry.alias,
            formatMilliseconds(entry.offsetMs) + " ms",
            formatMilliseconds(entry.consonantMs) + " ms",
            formatMilliseconds(entry.cutoffMs) + " ms",
            formatMilliseconds(entry.preutteranceMs) + " ms",
            formatMilliseconds(entry.overlapMs) + " ms",
            entry.otoFile.getRelativePathFrom(root),
            jieSummary(entry) };
    }
    for (std::size_t index = 0; index < visibleDetailCount(); ++index)
    {
        detailEditors[index].setText(values[index], false);
        detailEditors[index].setTooltip(values[index]);
        detailEditors[index].setEnabled(!multiple);
    }
    bool canDelete = false;
    int commonCount = 0;
    for (const auto range : rows.getRanges())
    {
        for (auto row = range.getStart(); row < range.getEnd(); ++row)
        {
            if (!juce::isPositiveAndBelow(row, getNumRows())) continue;
            const auto& e = entries[static_cast<std::size_t>(filteredRows[static_cast<std::size_t>(row)])];
            canDelete = canDelete || e.lineIndex >= 0;
            const int count = SampleSettings::mouRegionCount(e.mouClasses);
            if (commonCount == 0) commonCount = count;
            else if (commonCount != count) commonCount = -1;
        }
    }
    deleteButton.setEnabled(canDelete);
    if (mou) for (int i = 0; i < 3; ++i)
    {
        auto& button = countButtons[static_cast<std::size_t>(i)];
        button.setEnabled(!rows.isEmpty());
        button.setToggleState(commonCount == i + 2, juce::dontSendNotification);
    }
}

juce::String VoicebankSettingsComponent::diagnosticClasses() const
{
    const auto* entry = selectedEntry();
    return entry != nullptr ? entry->mouClasses : juce::String();
}

int VoicebankSettingsComponent::diagnosticToggledCount() const
{
    for (int index = 0; index < 3; ++index)
        if (countButtons[static_cast<std::size_t>(index)].getToggleState())
            return index + 2;
    return 0;
}

std::vector<VoicebankOtoEntry> VoicebankSettingsComponent::selectedEntries() const
{
    std::vector<VoicebankOtoEntry> selected;
    const auto rows = table.getSelectedRows();
    selected.reserve(static_cast<std::size_t>(rows.size()));
    for (const auto range : rows.getRanges())
    {
        for (auto row = range.getStart(); row < range.getEnd(); ++row)
            if (juce::isPositiveAndBelow(row, static_cast<int>(filteredRows.size())))
                selected.push_back(entries[static_cast<std::size_t>(filteredRows[static_cast<std::size_t>(row)])]);
    }
    return selected;
}

const VoicebankOtoEntry* VoicebankSettingsComponent::selectedEntry() const
{
    if (table.getNumSelectedRows() != 1) return nullptr;
    const auto selectedRow = table.getSelectedRow();
    if (!juce::isPositiveAndBelow(selectedRow, static_cast<int>(filteredRows.size())))
        return nullptr;
    const auto entryIndex = filteredRows[static_cast<std::size_t>(selectedRow)];
    if (!juce::isPositiveAndBelow(entryIndex, static_cast<int>(entries.size())))
        return nullptr;
    return &entries[static_cast<std::size_t>(entryIndex)];
}

void VoicebankSettingsComponent::setSelectedRegionCount(int count)
{
    if (!mou || count < 2 || count > 4) return;
    auto selected = selectedEntries();
    if (selected.empty()) return;
    const auto revision = SampleSettings::voicebankFilesRevision();
    juce::String error;
    if (!SampleSettings::setMouRegionCount(selected, count, error))
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            utf8("无法保存谋•OTO（otomou.ini）"), error);
        refreshDetails();
        return;
    }
    if (revision != SampleSettings::voicebankFilesRevision()) backend::UtauRenderer::invalidateVoicebankCache();
    SampleSettings::mergeMouOto(selected);
    const auto rows = table.getSelectedRows();
    auto updated = selected.begin();
    for (const auto range : rows.getRanges())
        for (int row = range.getStart(); row < range.getEnd(); ++row)
            entries[static_cast<std::size_t>(filteredRows[static_cast<std::size_t>(row)])] = std::move(*updated++);
    table.repaint();
    refreshDetails();
    statusLabel.setText(I18n::uiText("已将 {n} 个条目设为 {count} 段")
        .replace("{n}", juce::String(rows.size())).replace("{count}", juce::String(count)),
        juce::dontSendNotification);
}

void VoicebankSettingsComponent::requestDeleteEntries()
{
    auto selected = selectedEntries();
    selected.erase(std::remove_if(selected.begin(), selected.end(),
                                  [](const auto& entry) { return entry.lineIndex < 0; }), selected.end());
    if (selected.empty()) return;
    const auto count = juce::String(static_cast<int>(selected.size()));
    auto* dialog = new juce::AlertWindow(I18n::uiText("删除所选 OTO 条目？"),
        I18n::uiText("将删除 {n} 个 OTO 条目，保留原始音频文件。").replace("{n}", count),
        juce::MessageBoxIconType::WarningIcon, this);
    confirmOtoChange(*this, dialog, "确认删除",
        [selected = std::move(selected), count](VoicebankSettingsComponent& panel, juce::AlertWindow&)
        {
            juce::String error;
            if (!SampleSettings::deleteVoicebankOtoEntries(selected, error))
            {
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                    I18n::uiText("无法删除 OTO 条目"), error);
                return;
            }
            panel.refreshFromDisk();
            panel.table.deselectAllRows();
            panel.statusLabel.setText(I18n::uiText("已删除 {n} 个 OTO 条目").replace("{n}", count),
                                      juce::dontSendNotification);
        });
}

juce::DialogWindow* VoicebankSettingsComponent::diagnosticEditorWindow() const
{
    return editorWindows.findVisible<OtoWaveformEditorComponent>();
}

void VoicebankSettingsComponent::openSelectedEditor()
{
    const auto* selected = selectedEntry();
    if (selected == nullptr) return;
    const auto entry = *selected;
    const auto windowKey=entry.otoFile.getFullPathName()+"|"+juce::String(entry.lineIndex)+"|"+entry.sourceName+"|"+entry.alias;
    if(editorWindows.showExisting(windowKey))return;

    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = (mou ? utf8("谋•OTO 分区编辑器 — ")
                          : jie ? utf8("界•OTO 四区编辑器 — ")
                                : utf8("oto 时序编辑器 — "))
        + entry.sourceName;
    options.dialogBackgroundColour = Palette::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    juce::Component::SafePointer<VoicebankSettingsComponent> safe(this);
    auto* editor = new OtoWaveformEditorComponent(entry, jie, mou, [safe, file=entry.otoFile]
    {
        if (safe != nullptr) safe->reload(file);
    });
    if (configureOtoEditor) configureOtoEditor(*editor);
    options.content.setOwned(editor);
    if (auto* window = editorWindows.show(options,windowKey))
        window->setResizeLimits(720, 400, 1800, 1100);
}

void VoicebankSettingsComponent::duplicateSelectedEntry()
{
    const auto* selected = selectedEntry();
    if (selected == nullptr) return;
    const auto source = *selected;

    const auto aliasBase = source.alias.trim().isNotEmpty() ? source.alias.trim()
                                                             : source.sourceName;
    auto suggested = aliasBase + "_copy";
    const auto aliasExists = [this](const juce::String& alias)
    {
        return std::any_of(entries.begin(), entries.end(), [&](const auto& entry)
        {
            return entry.alias.equalsIgnoreCase(alias);
        });
    };
    for (auto suffix = 2; aliasExists(suggested); ++suffix)
        suggested = aliasBase + "_copy" + juce::String(suffix);

    auto* dialog = new juce::AlertWindow(I18n::uiText("复制 OTO 条目"),
        source.sourceName + (source.alias.isEmpty() ? juce::String{} : utf8("  ·  ") + source.alias)
            + "\n" + I18n::uiText("只复制 OTO 参数并继续引用原音频文件。请输入新别名："),
        juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor("alias", suggested, I18n::uiText("新别名："));
    if (auto* editor = dialog->getTextEditor("alias"))
        editor->setSelectAllWhenFocused(true);
    confirmOtoChange(*this, dialog, "确认复制",
        [source](VoicebankSettingsComponent& panel, juce::AlertWindow& prompt)
        {
            const auto alias = prompt.getTextEditorContents("alias").trim();
            juce::String error;
            if (!SampleSettings::duplicateVoicebankOtoEntry(source, alias, panel.jie, error))
            {
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                    utf8("无法复制 OTO"), error);
                return;
            }
            backend::UtauRenderer::invalidateVoicebankCache();
            panel.pendingAlias = alias;
            panel.reload();
            panel.statusLabel.setText(utf8("已复制 OTO，新别名：") + alias, juce::dontSendNotification);
        });
}

juce::String VoicebankSettingsComponent::formatMilliseconds(double value)
{
    auto text = juce::String(value, 3);
    while (text.containsChar('.') && text.endsWithChar('0')) text = text.dropLastCharacters(1);
    if (text.endsWithChar('.')) text = text.dropLastCharacters(1);
    return text;
}

juce::String VoicebankSettingsComponent::jieSummary(const VoicebankOtoEntry& entry)
{
    if (!entry.hasJieOto) return utf8("未拓展");
    return formatMilliseconds(entry.jieOnsetMs) + " / "
        + formatMilliseconds(entry.jieGlideMs) + " / "
        + formatMilliseconds(entry.jieNucleusMs);
}

void VoicebankSettingsComponent::createMouOto()
{
    if (table.getNumSelectedRows() > 1) return;
    auto written = 0;
    auto kept = 0;
    auto merged = 0;
    juce::String error;
    if (!SampleSettings::createMouOto(root, written, kept, merged, error))
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            utf8("无法生成谋•OTO"), error);
        return;
    }
    backend::UtauRenderer::invalidateVoicebankCache();
    reload();
    statusLabel.setText(utf8("谋•OTO：新建 ") + juce::String(written)
        + utf8(" 条，保留已有 ") + juce::String(kept) + utf8(" 条")
        + (merged > 0 ? utf8("，已备份并移除旧条目 ") + juce::String(merged)
                        + utf8(" 条") : juce::String()),
        juce::dontSendNotification);
}

void VoicebankSettingsComponent::createJieFromMou()
{
    if (!jie || mou || table.getNumSelectedRows() > 1) return;
    SampleSettings::JieFromMouResult result;
    juce::String error;
    if (!SampleSettings::createJieOtoFromMou(root, result, error))
    {
        if (result.written > 0) refreshFromDisk();
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            utf8("无法根据谋•OTO生成界•OTO"), error);
        return;
    }
    if (result.written > 0) refreshFromDisk();
    const auto text = utf8("界•OTO：生成/更新 ") + juce::String(result.written)
        + utf8("，相同 ") + juce::String(result.unchanged) + utf8("，跳过 ") + juce::String(result.skipped);
    statusLabel.setText(text, juce::dontSendNotification);
    statusLabel.setTooltip(text);
}

void VoicebankSettingsComponent::createJieOto()
{
    if (table.getNumSelectedRows() > 1) return;
    auto written = 0;
    auto kept = 0;
    juce::String error;
    if (!SampleSettings::createJieOto(root, written, kept, error))
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            utf8("无法生成界•OTO"), error);
        return;
    }
    backend::UtauRenderer::invalidateVoicebankCache();
    reload();
    statusLabel.setText(utf8("界•OTO：新建 ") + juce::String(written)
        + utf8(" 条，保留已有 ") + juce::String(kept) + utf8(" 条"),
        juce::dontSendNotification);
}
}
