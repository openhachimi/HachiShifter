#pragma once
#include "I18n.h"
#include "Theme.h"

namespace hachi
{
enum class EditorLane { none, amplitude, flagCurve };

class ParameterLaneTabs final : public juce::Component, private juce::ComponentListener
{
public:
    static constexpr int stripHeight = 28;
    ParameterLaneTabs()
    {
        setOpaque(true);
        addAndMakeVisible(add);
        add.setComponentID("add-lane");
        add.setButtonText("+");
        add.onClick = [this]
        {
            juce::PopupMenu menu;
            for (auto* tab : {&amplitude, &flag})
                menu.addItem(static_cast<int>(tab->lane), tab->button.getButtonText(),
                             tab->button.isEnabled() && !tab->button.isVisible(), tab->button.isVisible());
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&add),
                [safe=juce::Component::SafePointer<ParameterLaneTabs>(this)](int chosen)
                {
                    if (safe && safe->isShowing() && safe->isEnabled() && chosen != 0) safe->addTab(static_cast<EditorLane>(chosen));
                });
        };
        for (auto* tab : {&amplitude, &flag})
        {
            const juce::String id = tab->lane == EditorLane::amplitude ? "loudness-tab" : "flag-tab";
            tab->button.setComponentID(id);
            tab->remove.setComponentID(id+"-close");
            addChildComponent(tab->button);
            addChildComponent(tab->remove);
            tab->remove.setButtonText(juce::String::fromUTF8("×"));
            tab->button.onClick = [this,tab]
            {
                if (onSelect) onSelect(tab->button.getToggleState() ? EditorLane::none : tab->lane);
            };
            tab->remove.onClick = [this,tab]
            {
                if (tab->button.getToggleState() && onSelect) onSelect(EditorLane::none);
                setAdded(*tab,false);
            };
        }
    }
    ~ParameterLaneTabs() override
    {
        if (viewport) viewport->getHorizontalScrollBar().removeComponentListener(this);
    }
    void attach(juce::Viewport& target, juce::PropertiesFile& settings)
    {
        viewport=&target;
        preferences=&settings;
        target.addAndMakeVisible(*this);
        for (auto* tab : {&amplitude,&flag}) setAdded(*tab,settings.getBoolValue(tab->key,false));
        target.getHorizontalScrollBar().addComponentListener(this);
        positionAboveScrollBar();
    }
    void refreshTexts(const I18n& strings)
    {
        amplitude.button.setButtonText(strings.text("响度包络"));
        flag.button.setButtonText(strings.text("线性flag"));
        add.setTooltip(strings.text("添加"));
        add.setTitle(add.getTooltip());
        for (auto* tab : {&amplitude,&flag})
        {
            const auto title=strings.text("asset.remove")+" "+tab->button.getButtonText();
            tab->remove.setTooltip(title);
            tab->remove.setTitle(title);
        }
    }
    void setAvailable(bool loudness, bool flagAvailable)
    {
        amplitude.button.setEnabled(loudness);
        flag.button.setEnabled(flagAvailable);
        add.setEnabled((loudness && !amplitude.button.isVisible()) || (flagAvailable && !flag.button.isVisible()));
    }
    void addTab(EditorLane lane)
    {
        for (auto* tab : {&amplitude,&flag})
            if (tab->lane==lane && tab->button.isEnabled()) setAdded(*tab,true);
    }
    void setActive(EditorLane lane)
    {
        for (auto* tab : {&amplitude,&flag})
        {
            const bool active=tab->lane==lane;
            if (active) setAdded(*tab,true);
            tab->button.setToggleState(active,juce::dontSendNotification);
            tab->remove.repaint();
        }
    }
    void positionAboveScrollBar()
    {
        if (!viewport) return;
        const auto& bar=viewport->getHorizontalScrollBar();
        const int bottom=bar.isVisible() ? bar.getY() : viewport->getHeight();
        const int height=juce::jlimit(0,stripHeight,bottom);
        // The dev viewport already owns five zoom controls in the right corner.
        setBounds(0,bottom-height,std::max(0,viewport->getMaximumVisibleWidth()-180),height);
    }
    void resized() override
    {
        auto row=getLocalBounds().reduced(4,2);
        add.setBounds(row.removeFromLeft(26));
        const int count=int(amplitude.button.isVisible()) + int(flag.button.isVisible());
        const int width=std::min(139,std::max(0,row.getWidth()/std::max(1,count)-4));
        for (auto* tab : {&amplitude,&flag})
            if (tab->button.isVisible())
            {
                row.removeFromLeft(4);
                auto box=row.removeFromLeft(width);
                tab->button.setBounds(box);
                tab->remove.setBounds(box.removeFromRight(closeWidth).reduced(2));
            }
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::panel);
        g.setColour(Palette::border);
        g.drawHorizontalLine(0,0.0f,static_cast<float>(getWidth()));
    }
    std::function<void(EditorLane)> onSelect;
private:
    static constexpr int closeWidth=24;
    struct TabButton final : juce::TextButton
    {
        void paintButton(juce::Graphics& g,bool over,bool down) override
        {
            auto& look=getLookAndFeel();
            look.drawButtonBackground(g,*this,findColour(buttonColourId),over,down);
            g.setFont(look.getTextButtonFont(*this,getHeight()));
            g.setColour(Palette::contrastingText(getToggleState()?Palette::primaryButton:Palette::button,!isEnabled()));
            g.drawFittedText(getButtonText(),getLocalBounds().withTrimmedRight(closeWidth).reduced(3,0),
                             juce::Justification::centred,1);
        }
    };
    struct CloseButton final : juce::TextButton
    {
        explicit CloseButton(TabButton& parentTab) : tab(parentTab) {}
        void paintButton(juce::Graphics& g,bool over,bool down) override
        {
            auto ink=Palette::contrastingText(tab.getToggleState()?Palette::primaryButton:Palette::button);
            if(over || down || hasKeyboardFocus(false))
            {
                g.setColour(ink.withAlpha(down?.24f:.14f));
                g.fillRoundedRectangle(getLocalBounds().toFloat(),3.f);
            }
            g.setColour(ink);
            const auto c=getLocalBounds().getCentre().toFloat();
            g.drawLine(c.x-3,c.y-3,c.x+3,c.y+3,1.3f);
            g.drawLine(c.x+3,c.y-3,c.x-3,c.y+3,1.3f);
        }
        TabButton& tab;
    };
    struct Tab
    {
        EditorLane lane;
        const char* key;
        TabButton button;
        CloseButton remove{button};
    };
    Tab amplitude{EditorLane::amplitude,"ui.loudnessLaneTab",{}};
    Tab flag{EditorLane::flagCurve,"ui.flagLaneTab",{}};
    juce::TextButton add;
    juce::Viewport* viewport = nullptr;
    juce::PropertiesFile* preferences = nullptr;
    void setAdded(Tab& tab,bool added)
    {
        if (tab.button.isVisible()==added) return;
        tab.button.setVisible(added);
        tab.remove.setVisible(added);
        if (preferences) preferences->setValue(tab.key,added);
        setAvailable(amplitude.button.isEnabled(),flag.button.isEnabled());
        resized();
    }
    void componentMovedOrResized(juce::Component&,bool,bool) override { positionAboveScrollBar(); }
    void componentVisibilityChanged(juce::Component&) override { positionAboveScrollBar(); }
};
}
