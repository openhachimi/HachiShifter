#pragma once
#include "Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace hachi {
// A bank displays the most recently selected member. Keep the small palette
// inside the editor so it follows the app's DPI, theme and keyboard focus.
class EditorToolBank final : public juce::TextButton, private juce::Timer
{
public:
    struct Choice {juce::String icon,title;std::function<void()> apply;std::function<bool()> allowed;};
    std::vector<Choice> choices;
    int current=0;
    std::function<void(juce::Point<int>)> secondary;
    std::function<void()> open;
    bool enabledAt(int i)const{return juce::isPositiveAndBelow(i,int(choices.size()))&&(!choices[i].allowed||choices[i].allowed());}
    void select(int i){
        if(!juce::isPositiveAndBelow(i,int(choices.size())))return;
        if(current==i&&getTitle()==choices[i].title&&getProperties()["editorGlyph"].toString()==choices[i].icon)return;
        current=i;getProperties().set("editorGlyph",choices[i].icon);setTooltip(choices[i].title);setTitle(choices[i].title);repaint();
    }
    void invoke(int i){if(isEnabled()&&isVisible()&&enabledAt(i)){auto f=choices[i].apply;select(i);f();if(afterSelection)afterSelection();}}
    std::function<void()> afterSelection;
    void paintButton(juce::Graphics& g,bool over,bool down)override{
        juce::TextButton::paintButton(g,over,down);
        if(choices.size()>1){const float x=float(getWidth()-3),y=float(getHeight()-4);
            juce::Path arrow;arrow.addTriangle(x-5,y-3,x,y-3,x-2.5f,y);
            g.setColour((getToggleState()?Palette::contrastingText(Palette::accent):Palette::text).withAlpha(isEnabled()?.9f:.35f));g.fillPath(arrow);}
    }
    void mouseDown(const juce::MouseEvent& e)override{
        if(!isEnabled())return;
        if(e.mods.isPopupMenu()){if(secondary)secondary(e.getScreenPosition());else if(open&&choices.size()>1)open();return;}
        if(!e.mods.isLeftButtonDown())return;
        armed=true;opened=false;setState(buttonDown);
        if(choices.size()>1){if(e.x>=getWidth()-11&&e.y>=getHeight()-12)expand();else startTimer(280);}
    }
    void mouseDrag(const juce::MouseEvent& e)override;
    void mouseUp(const juce::MouseEvent& e)override;
    void cancelPress(){stopTimer();armed=false;opened=false;setState(buttonNormal);}
    bool keyPressed(const juce::KeyPress& key)override{
        if(key==juce::KeyPress::downKey&&choices.size()>1&&open){open();return true;}
        return juce::TextButton::keyPressed(key);
    }
    std::function<void(juce::Point<int>,bool)> dragMenu;
private:
    bool armed=false,opened=false;
    void expand(){stopTimer();if(armed&&!opened&&open&&isVisible()&&isEnabled()){opened=true;open();}}
    void timerCallback()override{expand();}
};

inline void EditorToolBank::mouseDrag(const juce::MouseEvent& e){
    if(!armed)return;
    if(e.y>=getHeight()&&choices.size()>1)expand();
    if(opened&&dragMenu)dragMenu(e.getScreenPosition(),false);
}
inline void EditorToolBank::mouseUp(const juce::MouseEvent& e){
    if(!armed)return;
    const bool menu=opened;cancelPress();
    if(menu){if(dragMenu)dragMenu(e.getScreenPosition(),true);}
    else if(getLocalBounds().contains(e.getPosition()))invoke(current);
}

class EditorToolPalette final : public juce::Component
{
public:
    EditorToolPalette(){setWantsKeyboardFocus(true);setComponentID("tools.palette");}
    void show(EditorToolBank& bank){
        dismiss();owner=&bank;const auto b=bank.getBounds();const int height=32*int(bank.choices.size())+6;
        const int w=std::min(std::max(32,b.getWidth()),getWidth());
        box={std::clamp(b.getX(),0,getWidth()-w),b.getBottom()+height<=getHeight()?b.getBottom():std::max(0,b.getY()-height),w,height};
        for(int i=0;i<int(bank.choices.size());++i){
            auto& option=bank.choices[i];auto& row=*rows.emplace_back(std::make_unique<juce::TextButton>());
            row.setComponentID(option.icon);row.setTitle(option.title);row.setTooltip(option.title);row.setEnabled(bank.enabledAt(i));
            row.setToggleState(bank.current==i,juce::dontSendNotification);row.setBounds(box.getX()+3,box.getY()+3+32*i,w-6,32);
            row.setInterceptsMouseClicks(false,false);addAndMakeVisible(row);
        }
        hover=-1;setVisible(true);toFront(false);if(isShowing())grabKeyboardFocus();repaint();
    }
    void dismiss(){if(!owner)return;owner=nullptr;setVisible(false);rows.clear();hover=-1;}
    void pointer(juce::Point<int> p,bool commit){
        if(!owner)return;
        const auto next=box.reduced(3).contains(p)?(p.y-box.getY()-3)/32:-1;
        if(next!=hover){hover=next;repaint();}
        if(commit&&hover>=0)choose(hover);
    }
    void mouseMove(const juce::MouseEvent& e)override{pointer(e.getPosition(),false);}
    void mouseDown(const juce::MouseEvent& e)override{if(!box.contains(e.getPosition()))dismiss();else pointer(e.getPosition(),true);}
    bool keyPressed(const juce::KeyPress& key)override{
        if(!owner)return false;
        if(key==juce::KeyPress::escapeKey){auto* b=owner;dismiss();if(b->afterSelection)b->afterSelection();return true;}
        if(key==juce::KeyPress::returnKey){choose(hover<0?owner->current:hover);return true;}
        if(key==juce::KeyPress::upKey||key==juce::KeyPress::downKey){int n=int(rows.size());if(hover<0)hover=owner->current;
            for(int i=0;i<n;++i){hover=(hover+n+(key==juce::KeyPress::upKey?-1:1))%n;if(owner->enabledAt(hover))break;}repaint();return true;}
        dismiss();return false;
    }
    void focusLost(FocusChangeType)override{dismiss();}
    void paint(juce::Graphics& g)override{
        if(!owner)return;
        g.setColour(Palette::panelRaised);g.fillRoundedRectangle(box.toFloat(),5);
        g.setColour(Palette::border);g.drawRoundedRectangle(box.toFloat().reduced(.5f),5,1);
        if(!juce::isPositiveAndBelow(hover,int(rows.size())))return;
        auto& row=*rows[hover];auto r=row.getBounds();
        g.setColour(Palette::accent);g.fillRoundedRectangle(r.expanded(1).toFloat(),4);
        const juce::Font font(14.f);g.setFont(font);
        const int width=std::min(getWidth(),font.getStringWidth(row.getTitle())+18);
        const int x=box.getRight()+width+5<=getWidth()?box.getRight()+5:std::max(0,box.getX()-width-5);
        const juce::Rectangle<int> hint(x,r.getY()+3,width,26);
        g.setColour(Palette::panel);g.fillRoundedRectangle(hint.toFloat(),4);
        g.setColour(Palette::border);g.drawRoundedRectangle(hint.toFloat(),4,1);
        g.setColour(row.isEnabled()?Palette::text:Palette::textMuted);g.drawFittedText(row.getTitle(),hint.reduced(5,0),juce::Justification::centred,1);
    }
    juce::Rectangle<int> box;
    EditorToolBank* owner=nullptr;
private:
    void choose(int index){if(owner&&owner->enabledAt(index)){auto* bank=owner;dismiss();bank->invoke(index);}}
    int hover=-1;
    std::vector<std::unique_ptr<juce::TextButton>> rows;
};
}
