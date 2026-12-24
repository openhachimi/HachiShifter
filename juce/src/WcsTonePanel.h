#pragma once
#include "ProjectModel.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace hachi
{
// Detached edit draft. Changing the channel does not commit or discard points;
// Apply submits only the displayed parameter for the captured selection.
class WcsTonePanel final:public juce::Component
{
    juce::ComboBox channel,kernel;
    juce::Slider level;
    juce::ToggleButton automation,continuous;
    juce::TextButton reset,apply;
    juce::Label hint;
    std::array<backend::WcsLane,14> draft;
    std::array<backend::WcsLane,14> alternate;
    std::array<bool,14> alternateDirty{};
    std::array<bool,14> mixed{};
    std::function<bool(std::optional<backend::WcsLane>,bool,int)> commit;
    std::vector<std::pair<double,double>> ranges;
    std::array<bool,14> dirty{};
    bool kernelChanged=false;
    int index=0,drag=-1;
    juce::Rectangle<float> grid()const{return getLocalBounds().toFloat().reduced(16,0).withTrimmedTop(126).withTrimmedBottom(62);}
    float low()const{return backend::wcsMin(index);}
    float high()const{return backend::wcsMax(index);}
    juce::Point<float> pixel(double x,float y)const{return {grid().getX()+float(x)*grid().getWidth(),grid().getBottom()-grid().getHeight()*(y-low())/(high()-low())};}
    void select(int i)
    {
        index=i;drag=-1;auto& l=draft[i];level.setRange(low(),high(),.1);level.setValue(l.value,juce::dontSendNotification);
        automation.setToggleState(l.enabled,juce::dontSendNotification);level.setEnabled(!l.enabled||l.points.empty());
        channel.setSelectedId(i+1,juce::dontSendNotification);repaint();
    }
public:
    WcsTonePanel(const std::vector<NoteData>& notes,const std::vector<double>& starts,
                 const std::function<juce::String(juce::String)>& text,
                 std::function<bool(std::optional<backend::WcsLane>,bool,int)> callback):commit(std::move(callback))
    {
        addAndMakeVisible(kernel);addAndMakeVisible(continuous);
        kernel.setComponentID("wcs-note-kernel");kernel.addItem(text("wcs.inherit"),1);
        for(auto& c:nativeWcsChoices)if(visibleWcs(c.algorithm))kernel.addItem(c.label,c.id);
        const auto current=notes.front().wcsKernel;
        if(std::all_of(notes.begin(),notes.end(),[&](const auto& n){return n.wcsKernel==current;}))
        {
            if(current&&legacyWcs(*current))kernel.setTextWhenNothingSelected("WCSNDM");
            else kernel.setSelectedId(current?pitchAlgorithmPickerItem(*current):1,juce::dontSendNotification);
        }
        else kernel.setTextWhenNothingSelected(text("wcs.mixed"));
        kernel.onChange=[this]{kernelChanged=true;};
        continuous.setButtonText(text("wcs.continuous"));continuous.setComponentID("wcs-span");
        if(starts.size()==notes.size()&&notes.size()>1){
            const double first=*std::min_element(starts.begin(),starts.end());double end=first;
            for(size_t i=0;i<notes.size();++i)end=std::max(end,starts[i]+notes[i].durationSeconds);
            if(end>first)for(size_t i=0;i<notes.size();++i)ranges.emplace_back((starts[i]-first)/(end-first),(starts[i]+notes[i].durationSeconds-first)/(end-first));
        }
        continuous.setEnabled(!ranges.empty());continuous.onClick=[this]{
            std::swap(draft,alternate);std::swap(dirty,alternateDirty);select(index);};
        for(int i=0;i<14;++i){
            const auto lane=[i](const NoteData& note){for(const auto& l:note.wcsTone.lanes)if(l.parameter==i)return l;backend::WcsLane l;l.parameter=i;return l;};
            draft[i]=lane(notes.front());mixed[i]=std::any_of(notes.begin(),notes.end(),[&](auto& n){return lane(n)!=draft[i];});
            alternate[i]=draft[i];
            if(!ranges.empty()&&mixed[i]){
                // Reopen an already sliced curve on the selection's actual clock.
                // Keep local and continuous drafts separate until Apply.
                auto& global=alternate[i];global.points.clear();global.enabled=true;
                std::map<double,float> knots;
                for(size_t n=0;n<ranges.size();++n){auto [a,b]=ranges[n];const auto l=lane(notes[n]);
                    knots[a]=l.at(0);knots[b]=l.at(1);
                    if(l.enabled)for(auto [x,y]:l.points)if(x>0&&x<1)knots[a+x*(b-a)]=y;}
                if(knots.size()<=4094)global.points.assign(knots.begin(),knots.end());
            }
            channel.addItem(juce::String(backend::wcsNames[i])+"   "+text("wcs.p"+juce::String(i))+(mixed[i]?"  *":""),i+1);
        }
        addAndMakeVisible(channel);addAndMakeVisible(automation);addAndMakeVisible(level);addAndMakeVisible(hint);addAndMakeVisible(reset);addAndMakeVisible(apply);
        automation.setButtonText(text("wcs.curve"));reset.setButtonText(text("wcs.reset"));apply.setButtonText(text("dialog.apply")+"  ("+juce::String(int(notes.size()))+")");
        hint.setText(text("wcs.help"),juce::dontSendNotification);hint.setFont(juce::FontOptions(12.f));
        level.setSliderStyle(juce::Slider::LinearHorizontal);level.setTextBoxStyle(juce::Slider::TextBoxRight,false,66,24);
        level.onValueChange=[this]{dirty[index]=true;draft[index].value=float(level.getValue());repaint();};
        channel.onChange=[this]{select(channel.getSelectedId()-1);};
        automation.onClick=[this]{dirty[index]=true;draft[index].enabled=automation.getToggleState();select(index);};
        reset.onClick=[this]{dirty[index]=true;draft[index]={};draft[index].parameter=index;select(index);};
        apply.onClick=[this]{
            const int id=kernelChanged?(kernel.getSelectedId()==1?0:kernel.getSelectedId()):-1;
            const bool span=continuous.getToggleState();
            std::optional<backend::WcsLane> lane;
            if(dirty[index])lane=draft[index];
            if(commit(lane,span,id))if(auto* popup=findParentComponentOfClass<juce::CallOutBox>())popup->dismiss();};
        setSize(510,366);select(1);
    }
    void resized()override
    {
        kernel.setBounds(14,10,260,30);continuous.setBounds(284,10,212,30);
        channel.setBounds(14,48,260,30);automation.setBounds(284,48,212,30);level.setBounds(10,84,486,32);
        hint.setBounds(10,309,306,52);reset.setBounds(322,320,74,30);apply.setBounds(402,320,94,30);
    }
    void paint(juce::Graphics& g)override
    {
        g.fillAll(findColour(juce::ResizableWindow::backgroundColourId));
        auto& l=draft[index];const auto area=grid();g.setColour(juce::Colour(0xff242429));g.fillRoundedRectangle(area,4.f);
        if(continuous.getToggleState())for(auto [a,b]:ranges){
            const float x=pixel(a,0).x;g.setColour(juce::Colour(0xff78cbb6).withAlpha(.09f));
            g.fillRect(x,area.getY(),pixel(b,0).x-x,area.getHeight());g.setColour(juce::Colour(0xff78cbb6).withAlpha(.54f));
            g.drawVerticalLine(int(x),area.getY(),area.getBottom());}
        g.setColour(juce::Colours::white.withAlpha(.12f));for(int i=1;i<4;++i){auto p=pixel(.25*i,low()+.25f*i*(high()-low()));g.drawVerticalLine(int(p.x),area.getY(),area.getBottom());g.drawHorizontalLine(int(p.y),area.getX(),area.getRight());}
        juce::Path line;line.startNewSubPath(pixel(0,l.at(0)));if(l.enabled)for(auto [x,y]:l.points)line.lineTo(pixel(x,y));line.lineTo(pixel(1,l.at(1)));
        g.setColour(juce::Colour(0xffbba7ff));g.strokePath(line,juce::PathStrokeType(2.f));
        if(l.enabled)for(auto [x,y]:l.points){auto p=pixel(x,y);g.fillEllipse(p.x-4,p.y-4,8,8);}
        g.setColour(juce::Colours::white.withAlpha(.7f));g.setFont(11.f);
        g.drawText(juce::String(int(high())),area.toNearestInt().reduced(6,2),juce::Justification::topLeft);
        g.drawText(juce::String(int(low())),area.toNearestInt().reduced(6,2),juce::Justification::bottomLeft);
    }
    void mouseDown(const juce::MouseEvent& e)override
    {
        drag=-1;if(!grid().expanded(4).contains(e.position))return;
        auto& l=draft[index];auto& pts=l.points;
        for(size_t i=0;i<pts.size();++i)if(pixel(pts[i].first,pts[i].second).getDistanceFrom(e.position)<9){drag=int(i);break;}
        if(e.mods.isPopupMenu()){if(drag>=0){pts.erase(pts.begin()+drag);dirty[index]=true;}select(index);return;}
        if(drag<0){if(pts.size()>=4096)return;double x=std::clamp(double((e.position.x-grid().getX())/grid().getWidth()),0.,1.);
            auto it=std::lower_bound(pts.begin(),pts.end(),x,[](auto p,double x){return p.first<x;});
            if(it!=pts.begin()&&x-std::prev(it)->first<.001)--it;
            drag=int(it-pts.begin());if(it==pts.end()||std::abs(it->first-x)>=.001)pts.insert(it,{x,0});}
        l.enabled=true;automation.setToggleState(true,juce::dontSendNotification);level.setEnabled(false);mouseDrag(e);
    }
    void mouseDrag(const juce::MouseEvent& e)override
    {
        if(drag<0)return;dirty[index]=true;auto& pts=draft[index].points;auto& pt=pts[size_t(drag)];
        const double x=(e.position.x-grid().getX())/grid().getWidth();
        pt.first=std::clamp(x,drag?std::nextafter(pts[drag-1].first,1.):0.,size_t(drag+1)<pts.size()?std::nextafter(pts[drag+1].first,0.):1.);
        pt.second=std::clamp(low()+(grid().getBottom()-e.position.y)/grid().getHeight()*(high()-low()),low(),high());repaint();
    }
    void mouseUp(const juce::MouseEvent&)override{drag=-1;}
};
}
