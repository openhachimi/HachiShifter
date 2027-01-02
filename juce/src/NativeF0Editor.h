#pragma once
#include "NativeF0Analysis.h"
#include "I18n.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace hachi::nativeF0
{
constexpr int astraItem=48208, fcpeItem=48209;
constexpr int firstItem=48210;
inline juce::String caption(NativeF0Mode mode)
{
    switch (mode)
    {
        case NativeF0Mode::original: return I18n::uiText("原始 F0");
        case NativeF0Mode::weak: return I18n::uiText("弱基频增强识别");
        case NativeF0Mode::gaps: return I18n::uiText("F0 断点自动修复");
        case NativeF0Mode::manual: return I18n::uiText("手动指定原始音高…");
        case NativeF0Mode::forced: return I18n::uiText("强制周期变调…");
    }
    return {};
}

inline juce::PopupMenu menu(const NoteData& note,bool defaultAstra=true)
{
    juce::PopupMenu source;
    const bool astra=note.pitchDetector==NativePitchDetector::unknown
        ? defaultAstra : note.pitchDetector==NativePitchDetector::astraF0;
    source.addItem(astraItem,"AstraF0",true,astra);
    source.addItem(fcpeItem,"FCPE",true,!astra);
    source.addSeparator();
    const auto active=note.sourceF0 ? note.sourceF0->mode : NativeF0Mode::original;
    for (int i=0;i<=int(NativeF0Mode::forced);++i)
    {
        const auto choice=static_cast<NativeF0Mode>(i);
        source.addItem(firstItem+i,caption(choice),true,choice==active);
    }
    return source;
}

class Editor final : public juce::Component
{
public:
    using Apply=std::function<void(NativeF0Curve,bool)>;
    Editor(const NoteData& note, NativeF0Mode mode,Apply apply)
        : forced(mode==NativeF0Mode::forced), action(std::move(apply))
    {
        const auto raw=measured(note);
        const auto detected=note.sourceF0 ? *note.sourceF0 : raw;
        const auto targets=renderedContourCents(note);
        for (std::size_t i=0;i<targets.size();++i)
            target.points.push_back({note.contour[i].timeSeconds/std::max(note.durationSeconds,1.e-9),
                                     note.midiNote+.01f*targets[i]});
        const float initial=note.sourceMidiCenter>0?note.sourceMidiCenter:note.midiNote;
        float last=initial;
        curve.mode=mode;
        if (!forced && note.sourceF0 && note.sourceF0->mode==mode && note.sourceF0->points.size()>=128)
            curve=*note.sourceF0;
        else
        {
            for (int i=0;i<=256;++i)
            {
                const double x=double(i)/256.;
                const auto m=detected.at(x);
                if(m>0) last=m;
                curve.points.push_back({x,last});
            }
        }
        centre=std::clamp(curve.at(.5),toMidi(55.),toMidi(1600.));
        if (forced) curve.points={{0.,centre},{1.,centre}};
        rawLine=raw;
        for (auto* button:{&down,&up,&ok,&cancel}) addAndMakeVisible(button);
        down.setButtonText(I18n::uiText("− 八度"));
        up.setButtonText(I18n::uiText("+ 八度"));
        ok.setButtonText(I18n::uiText("dialog.apply"));
        cancel.setButtonText(I18n::uiText("dialog.cancel"));
        ok.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff7862c6));
        addAndMakeVisible(input);
        input.setInputRestrictions(10,"0123456789.");
        input.setText(juce::String(forced?1000./toHz(centre):toHz(centre),4),false);
        input.onTextChange=[this]{typed=true; repaint();};
        input.onReturnKey=[this]{setFlat();};
        down.onClick=[this]{shift(-12.f);};
        up.onClick=[this]{shift(12.f);};
        addAndMakeVisible(follow);
        follow.setVisible(!forced);
        follow.setButtonText(I18n::uiText("在指定音高附近跟踪实际周期，保留清音"));
        cancel.onClick=[this]{close();};
        ok.onClick=[this]{
            if(typed && !setFlat())return;
            auto fn=action;auto out=curve;
            const bool refine=!forced && follow.getToggleState();
            close();fn(std::move(out),refine);
        };
        setSize(626,forced?194:390);
    }

    void resized() override
    {
        const int w=getWidth(),h=getHeight();
        input.setBounds(112,15,115,31);
        down.setBounds(238,15,80,31);up.setBounds(325,15,80,31);
        plot={52,89,w-74,199};
        follow.setBounds(18,h-88,w-36,30);
        ok.setBounds(w-126,h-48,106,32); cancel.setBounds(w-229,h-48,94,32);
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff29292c));g.setColour(juce::Colour(0xffe7e7e9));
        const auto text=[&](const char* s,int x,int y,int w){
            g.drawText(I18n::uiText(s),x,y,w,24,juce::Justification::centredLeft);
        };
        text(forced?"周期 (ms)":"源 F0 (Hz)",20,18,90);
        const double hz=typed?enteredHz():toHz(centre);
        const bool valid=hz>=54.99 && hz<=1600.1;
        g.setColour(valid?juce::Colour(0xff81dcc5):juce::Colour(0xffffac88));
        g.drawText(valid ? juce::String(hz,2)+" Hz   "+juce::MidiMessage::getMidiNoteName(
            juce::roundToInt(toMidi(hz)),true,true,3) : I18n::uiText("范围 55–1600 Hz"),418,18,196,24,juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xffd5d5da));
        if (forced)
        {
            text("按固定周期处理整个音节，包括原先未检测到 F0 的部分。",20,61,585);
            text("可能使辅音或气声产生机械音。目标音高线保持不变。",20,89,585);
            return;
        }
        text("输入频率后回车可拉平。拖动画绿色源音高线，白色为目标，灰色为原始检测。",20,53,593);
        g.setColour(juce::Colour(0xff1f1f22));g.fillRect(plot);
        for(int j=-12;j<=12;j+=6)
        {
            int y=plot.getCentreY()-j*plot.getHeight()/26;
            g.setColour(juce::Colour(0xff49494f));g.drawHorizontalLine(y,float(plot.getX()),float(plot.getRight()));
            g.setColour(juce::Colour(0xffb6b6be));
            g.drawText(juce::MidiMessage::getMidiNoteName(juce::roundToInt(centre)+j,true,true,3),4,y-9,43,18,juce::Justification::centredRight);
        }
        juce::Graphics::ScopedSaveState scope(g);
        g.reduceClipRegion(plot);
        const auto draw=[&](const NativeF0Curve& line,unsigned colour,float width) {
            juce::Path path;bool start=true;
            for(int i=0;i<=plot.getWidth();++i)
            {
                const auto m=line.at(double(i)/plot.getWidth());
                if (m<=0) {start=true;continue;}
                float x=float(plot.getX()+i),y=plot.getCentreY()-(m-centre)*plot.getHeight()/26.f;
                if(start) path.startNewSubPath(x,y); else path.lineTo(x,y);
                start=false;
            }
            g.setColour(juce::Colour(colour));g.strokePath(path,juce::PathStrokeType(width));
        };
        draw(rawLine,0xff777781,3.f);draw(target,0xffeeeeee,1.4f);draw(curve,0xff51dfbb,2.2f);
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        drawing=!forced && plot.contains(e.getPosition());
        if(!drawing || (typed && !setFlat())){drawing=false;return;}
        lastIndex=-1;mouseDrag(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if(!drawing)return;
        const auto x=std::clamp((e.position.x-plot.getX())/plot.getWidth(),0.f,1.f);
        const auto value=std::clamp(centre+26.f*(plot.getCentreY()-e.position.y)/plot.getHeight(),toMidi(55.),toMidi(1600.));
        auto right=std::lower_bound(curve.points.begin(),curve.points.end(),double(x),
            [](auto k,double p){return k.x<p;});
        int i=std::min(int(right-curve.points.begin()),int(curve.points.size())-1);
        if(i>0 && x-curve.points[i-1].x<curve.points[i].x-x)--i;
        if(lastIndex>=0 && lastIndex!=i)
            for(int k=std::min(i,lastIndex)+1;k<std::max(i,lastIndex);++k)
                curve.points[k].midi=lastValue+(value-lastValue)*float((curve.points[k].x-curve.points[lastIndex].x)/
                    (curve.points[i].x-curve.points[lastIndex].x));
        curve.points[i].midi=value;lastIndex=i;lastValue=value;
        repaint();
    }
private:
    double enteredHz() const
    {
        const auto text=input.getText();
        if(text.indexOfChar('.')!=text.lastIndexOfChar('.'))return 0.;
        const auto v=text.getDoubleValue();
        return forced && v>0?1000./v:v;
    }
    bool setFlat()
    {
        const auto hz=enteredHz();
        if(!(hz>=54.99 && hz<=1600.1)) {input.grabKeyboardFocus();return false;}
        centre=toMidi(std::clamp(hz,55.,1600.));
        for(auto& k:curve.points)k.midi=centre;
        typed=false; repaint();return true;
    }
    void shift(float steps)
    {
        if(typed && !setFlat())return;
        if(centre+steps<toMidi(55.) || centre+steps>toMidi(1600.))return;
        centre+=steps;
        for(auto& k:curve.points)if(k.midi>0)k.midi=std::clamp(k.midi+steps,toMidi(55.),toMidi(1600.));
        input.setText(juce::String(forced?1000./toHz(centre):toHz(centre),4),false);
        repaint();
    }
    void close(){if(auto* d=findParentComponentOfClass<juce::DialogWindow>())d->exitModalState(0);}
    bool forced,typed=false,drawing=false;
    Apply action;
    NativeF0Curve curve,target,rawLine;
    juce::Rectangle<int> plot;
    juce::TextEditor input;
    juce::TextButton up,down,ok,cancel;
    juce::ToggleButton follow;
    float centre=60,lastValue=60;
    int lastIndex=-1;
};
}
