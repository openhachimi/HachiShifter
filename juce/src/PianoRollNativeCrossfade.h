#pragma once
// Included by PianoRollComponent.cpp; state and commits stay in the existing editor/model.
namespace hachi
{
void PianoRollComponent::paintNativeCrossfades(juce::Graphics& g)
{
    nativeFadeHits.clear();
    if(sourceEditMode)return;
    const juce::Graphics::ScopedSaveState save(g);
    g.reduceClipRegion(getLocalBounds().withTrimmedLeft(58));
    for(const auto& [track,plan]:nativeFadePlans)
    {
        if(focusedTrack.isNotEmpty()&&focusedTrack!=track)continue;
        for(auto fade:plan)
        {
            // The real note must be visible; hidden/background regions do not
            // leave interactive handles behind over unrelated notes.
            const auto noteHit=std::find_if(noteHits.begin(),noteHits.end(),[&](const auto& h){return h.id==fade.rightNote;});
            if(noteHit==noteHits.end())continue;
            if(nativeFadeDrag&&nativeFadeDrag->track==track&&nativeFadeDrag->fade.setting.left==fade.setting.left
                &&nativeFadeDrag->fade.setting.right==fade.setting.right)fade.setting=nativeFadePreview;
            const auto left=timeToX(fade.start),right=timeToX(fade.end);
            // Use the actual note rectangle, including its row margins and
            // zoom, rather than the taller waveform visualization. Inset by
            // half the stroke so the yellow line stays inside the note edge.
            const auto top=noteHit->bounds.getY()+.75f;
            const auto height=std::max(1.f,noteHit->bounds.getHeight()-1.5f);
            juce::Rectangle<float> area(left,top,std::max(1.f,right-left),height);
            if(!area.intersects(getLocalBounds().toFloat()))continue;
            if(fade.setting.enabled)
            {
                g.setColour(juce::Colour(0xffffd35a).withAlpha(.07f));g.fillRect(area);
                for(bool incoming:{false,true})
                {
                    juce::Path path;
                    const int steps=std::clamp(static_cast<int>(right-left),8,1200);
                    for(int i=0;i<=steps;++i)
                    {
                        const auto u=static_cast<double>(i)/steps;
                        const auto phase=fade.reverseTime?1-u:u;
                        const auto gain=nativeCrossfadeCurve(incoming?phase:1-phase,incoming?fade.setting.inPower:fade.setting.outPower,fade.setting.cosine,fade.setting.smoothstep);
                        const auto x=left+(right-left)*static_cast<float>(u),y=top+height*(1-gain);
                        if(!i)path.startNewSubPath(x,y);else path.lineTo(x,y);
                    }
                    g.setColour(juce::Colour(0xffffd35a));g.strokePath(path,juce::PathStrokeType(1.5f));
                }
            }
            const auto handle=[&](bool incoming)
            {
                const auto x=incoming?right:left;
                const juce::Rectangle<float> box(x-6,top-14,12,12);
                g.setColour(fade.setting.enabled?juce::Colour(0xffdac369):Palette::textMuted);
                g.fillRoundedRectangle(box,2);
                g.setColour(juce::Colours::black.withAlpha(.8f));
                g.drawLine(box.getX()+2,box.getBottom()-2,box.getRight()-2,box.getY()+2,1.4f);
                nativeFadeHits.push_back({fade,track,box,incoming});
            };
            handle(true);if(!fade.setting.linked)handle(false);
        }
    }
}

bool PianoRollComponent::nativeCrossfadeMouseDown(const juce::MouseEvent& event)
{
    for(auto it=nativeFadeHits.rbegin();it!=nativeFadeHits.rend();++it)
        if(it->bounds.expanded(3.f).contains(event.position))
        {
            if(event.mods.isPopupMenu()){nativeCrossfadeMenu(*it,event.getScreenPosition());return true;}
            if(!event.mods.isLeftButtonDown())return false;
            nativeFadeDrag=*it;nativeFadePreview=it->fade.setting;nativeFadeDragY=event.position.y;
            nativeFadeRevision=model.revisionNumber();grabKeyboardFocus();return true;
        }
    return false;
}

void PianoRollComponent::nativeCrossfadeMenu(const NativeFadeHit& hit,juce::Point<int> position)
{
    juce::PopupMenu menu;
    const auto& s=hit.fade.setting;
    menu.addItem(1,I18n::uiText("启用交叉淡化"),true,s.enabled);
    menu.addSeparator();
    menu.addItem(2,I18n::uiText(hit.fade.virtualGroup?"等功率":"等功率（默认）"));
    menu.addItem(3,I18n::uiText("直线"));
    menu.addItem(4,I18n::uiText("余弦 S 曲线"));
    menu.addSeparator();
    menu.addItem(5,I18n::uiText("两侧联动"),true,s.linked);
    menu.addItem(6,I18n::uiText("两侧独立"),true,!s.linked);
    menu.setLookAndFeel(&getLookAndFeel());
    const auto revision=model.revisionNumber();
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({position.x,position.y,1,1}),
        [safe=juce::Component::SafePointer<PianoRollComponent>(this),hit,revision](int choice)
        {
            if(!safe||!choice)return;
            auto setting=hit.fade.setting;
            if(choice==1)setting.enabled=!setting.enabled;
            if(choice>=2&&choice<=4)
            {
                setting.enabled=true;setting.cosine=choice==4;setting.smoothstep=false;
                setting.inPower=setting.outPower=choice==2?.5:1.;
            }
            if(choice==5){setting.linked=true;setting.outPower=setting.inPower;}
            if(choice==6)setting.linked=false;
            safe->model.setNativeCrossfade(hit.track,setting,revision);
            safe->refreshFromModel();safe->repaint();
        });
}
}
