#pragma once
#include "I18n.h"
#include "Theme.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace hachi
{
class AboutPanel final : public juce::Component
{
public:
    explicit AboutPanel(const I18n& strings)
        : heading(strings.text("app.title")),
          intro(strings.text("help.aboutText").replace("{version}",JUCE_APPLICATION_VERSION_STRING)),
          disclaimer(strings.text("help.aboutDisclaimer")),
          projectTitle(strings.text("help.aboutProjects"))
    {
        addAndMakeVisible(toggle);
        toggle.setComponentID("about.projects");
        toggle.setClickingTogglesState(true);
        toggle.onClick=[this]{updateDisclosure();};
        addChildComponent(credits);
        credits.setComponentID("about.credits");
        credits.setMultiLine(true,true);
        credits.setReadOnly(true);
        credits.setCaretVisible(false);
        credits.setFont(juce::Font(juce::FontOptions(14.f)));
        credits.setText(juce::String::fromUTF8(
            "JUCE  ·  Tabler Icons  ·  ONNX Runtime\n"
            "Signalsmith Stretch  ·  Signalsmith Linear  ·  WORLD\n"
            "libllsm2  ·  ciglet  ·  OpenUtau  ·  hifisampler\n"
            "OpenVPI / SingingVocoders  ·  DiffSinger  ·  NSF-HiFiGAN\n"
            "GAME  ·  FCPE  ·  TIFA\n"
            "CMUdict  ·  g2p-en  ·  pypinyin"),false);
        updateDisclosure();
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::panel);
        g.setColour(Palette::text);g.setFont(juce::Font(juce::FontOptions(25.f,juce::Font::bold)));
        g.drawText(heading,24,15,getWidth()-48,36,juce::Justification::centredLeft);
        g.setFont(juce::Font(juce::FontOptions(15.f)));
        g.drawFittedText(intro,24,60,getWidth()-48,84,juce::Justification::topLeft,4,1.f);
        g.drawFittedText(disclaimer,24,getHeight()-132,getWidth()-48,118,juce::Justification::topLeft,6,.92f);
    }
    void resized() override
    {
        toggle.setBounds(24,146,getWidth()-48,34);
        credits.setBounds(24,188,getWidth()-48,144);
    }
private:
    void updateDisclosure()
    {
        const bool expanded=toggle.getToggleState();
        toggle.setButtonText(juce::String::fromUTF8(expanded?"▾  ":"▸  ")+projectTitle);
        credits.setVisible(expanded);
        setSize(640,expanded?482:330);
        if(auto* window=findParentComponentOfClass<juce::DialogWindow>())
        {
            window->setContentComponentSize(getWidth(),getHeight());
            if(const auto* screen=juce::Desktop::getInstance().getDisplays().getDisplayForRect(window->getBounds()))
                window->setTopLeftPosition(window->getBounds().constrainedWithin(screen->userArea).getPosition());
        }
        repaint();
    }
    const juce::String heading,intro,disclaimer,projectTitle;
    juce::TextButton toggle;
    juce::TextEditor credits;
};
}
