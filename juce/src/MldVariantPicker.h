#pragma once

#include "I18n.h"
#include "ProjectModel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace hachi
{
// The top-level MLD item keeps the former MLD5 id. The three ids below
// remain the file-import preference values, never new render algorithms.
class MldVariantPicker final : public juce::Component
{
public:
    static constexpr int modeItem = 1;
    static bool isMldItem(int id)
    {
        return id == modeItem || id == mld3CrispItem || id == mld3SmoothItem;
    }
    static PitchAlgorithm algorithmForItem(int id)
    {
        return id == mld3CrispItem ? PitchAlgorithm::mld3
             : id == mld3SmoothItem ? PitchAlgorithm::mld3Smooth : PitchAlgorithm::mld5;
    }
    MldVariantPicker()
    {
        setTitle("MLD");
        const auto add = [this](juce::ToggleButton& button, int id)
        {
            addAndMakeVisible(button);
            button.setComponentID(pitchAlgorithmName(algorithmForItem(id)));
            button.setRadioGroupId(1, juce::dontSendNotification);
            button.onClick = [this, &button, id]
            {
                // JUCE also sends a click to the option that was cleared.
                if (!button.getToggleState() || id == current) return;
                current = id;
                if (onChange) onChange();
            };
        };
        add(mld5, modeItem);
        add(crisp, mld3CrispItem);
        add(smooth, mld3SmoothItem);
        setItem(modeItem);
    }
    void setLabels(const I18n& strings)
    {
        mld5.setButtonText("MLD5");
        crisp.setButtonText(strings.text("algo.pitch.mld3Crisp"));
        smooth.setButtonText(strings.text("algo.pitch.mld3Smooth"));
    }
    void setItem(int id)
    {
        current = isMldItem(id) ? id : modeItem;
        selectedButton().setToggleState(true, juce::dontSendNotification);
    }
    void setAlgorithm(PitchAlgorithm value)
    {
        setItem(value == PitchAlgorithm::mld3 ? mld3CrispItem
              : value == PitchAlgorithm::mld3Smooth ? mld3SmoothItem : modeItem);
    }
    int selectedItem() const { return current; }
    PitchAlgorithm algorithm() const { return algorithmForItem(current); }
    juce::String selectedText() const
    {
        return (current == mld3CrispItem ? crisp : current == mld3SmoothItem ? smooth : mld5).getButtonText();
    }
    void resized() override
    {
        auto row = getLocalBounds();
        mld5.setBounds(row.removeFromLeft(juce::jmin(80, row.getWidth() / 4)));
        crisp.setBounds(row.removeFromLeft(row.getWidth() / 2));
        smooth.setBounds(row);
    }
    std::function<void()> onChange;

private:
    juce::ToggleButton& selectedButton()
    {
        return current == mld3CrispItem ? crisp : current == mld3SmoothItem ? smooth : mld5;
    }
    int current = modeItem;
    juce::ToggleButton mld5, crisp, smooth;
};
}
