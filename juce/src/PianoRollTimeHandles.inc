// Native source timing tools. Adapted from HS-TimeHandles; see third_party/time_handles/LICENSE.
#include "NativeTimeHandles.h"
namespace hachi
{
void PianoRollComponent::paintTimeHandles(juce::Graphics& g) const
{
    const auto* track=shortcutTrack();if(!track||!trackShowsAllNativeRegions(*track)||track->referenceOnly)return;
    const auto visible=g.getClipBounds().toFloat();
    std::map<juce::String,const NoteHit*> hits;
    for(auto& h:noteHits)if(h.bounds.expanded(8,36).intersects(visible))hits.emplace(h.id,&h);
    const auto mint=juce::Colour(0xff65e6ce),gold=juce::Colour(0xffffcb72);
    for(auto& c:track->clips)for(auto& n:c.notes){
        const auto hit=hits.find(n.id);if(hit==hits.end())continue;
        auto area=timeHandleRegion(c,n);if(!area.owner)continue;
        const auto start=c.startSeconds+n.startSeconds;
        auto rect=hit->second->bounds;const float y=rect.getCentreY();
        if(tool==Tool::attackTiming){
            const int v=timeGesture&&timeGesture->id==n.id?attackDragVelocity:
                n.utauConsonantVelocity!=inheritedUtauConsonantVelocity?n.utauConsonantVelocity:
                n.automaticConsonantVelocity?juce::roundToInt(*n.automaticConsonantVelocity):track->utauConsonantVelocity;
            const auto x=timeToX(start)+4.f,cy=y+std::clamp((100.f-v)/100.f,-1.f,1.f)*rect.getHeight()*.45f;
            g.setColour(juce::Colours::black.withAlpha(.75f));g.fillEllipse(x-5,cy-5,10,10);
            g.setColour(juce::Colours::white);g.fillEllipse(x-3,cy-3,6,6);
        }
        for(const auto& p:area.owner->sourceTimeMap)if(p.userHandle){
            double local=p.targetSeconds-area.origin;if(local<area.begin-1.e-7||local>area.end+1.e-7)continue;
            const bool selected=timeSelectionRevision==layoutRevision&&std::any_of(timeSelection.begin(),timeSelection.end(),[&](auto& q){return q.first==n.id&&std::abs(q.second-local)<1.e-7;});
            if(selected&&timeGesture&&tool==Tool::timeHandle)local+=timeGesture->to-timeGesture->from;
            if(tool==Tool::attackTiming&&timeGesture&&timeGesture->id==n.id){
                const auto& d=*timeGesture;const double old=d.attackEnd-d.attackBegin;
                if(old>1.e-7&&d.sourceLength>0&&attackDragVelocity!=attackStartVelocity){
                    const double scale=d.sourceLength*std::exp2(1.-attackDragVelocity*.01)/old;
                    const double pivot=area.protectScore?std::min(0.,d.attackEnd):d.attackBegin;
                    const double boundary=pivot+(d.attackEnd-pivot)*scale;
                    if(boundary<area.end-.001&&scale*old>=.001){
                        if(local<=d.attackEnd)local=pivot+(local-pivot)*scale;
                        else if(local<area.end)local=boundary+(local-d.attackEnd)*(area.end-boundary)/(area.end-d.attackEnd);
                    }
                }
            }
            const float x=timeToX(start+local);
            g.setColour(juce::Colour(0xff162333));g.drawLine(x,rect.getY()-2,x,rect.getBottom()+2,3.5f);g.fillEllipse(x-5,y-5,10,10);
            g.setColour(selected?gold:mint);g.drawLine(x,rect.getY()-2,x,rect.getBottom()+2,1.5f);g.fillEllipse(x-3.5f,y-3.5f,7,7);
        }
    }
    if(!timeGesture)return;const auto& d=*timeGesture;
    const float x=timeToX(d.start+d.to);juce::String caption;
    if(tool==Tool::attackTiming)caption=strings.text("editor.attackSpeed")+"  "+juce::String(attackDragVelocity);
    else{
        caption=juce::String(1000*d.to,1)+" ms  ("+(d.to>d.from?"+":"")+juce::String(1000*(d.to-d.from),1)+")";
        const double a=d.low-.001,b=d.high+.001;
        const auto warp=[&](double t){return t<=a||t>=b?t:t<=d.from?a+(t-a)*(d.to-a)/(d.from-a):b-(b-t)*(b-d.to)/(b-d.from);};
        const auto duration=warp(d.attackEnd)-warp(d.attackBegin);
        if(d.sourceLength>0&&duration>1.e-7&&timeSelection.size()==1)caption+="   "+strings.text("editor.attackSpeed")+" "+juce::String(HandleAttack{d.attackBegin,d.attackEnd,d.sourceLength}.velocity(duration));
        g.setColour(gold);g.drawLine(x,d.y-17,x,d.y+14,1.5f);
    }
    juce::Rectangle<float> box(x-108,d.y-45,216,23);box=box.constrainedWithin(visible);
    g.setColour(juce::Colour(0xf01a202b));g.fillRoundedRectangle(box,5);g.setColour(gold);g.setFont(12.f);g.drawFittedText(caption,box.toNearestInt(),juce::Justification::centred,1);
}

void PianoRollComponent::timeMouseDown(const juce::MouseEvent& e,bool twice)
{
    timeGesture.reset();if(!twice&&e.getNumberOfClicks()>1)return;
    if(!twice)justAddedTimePin.reset();
    const auto* viewport=findParentComponentOfClass<juce::Viewport>();
    if(e.position.x<(viewport?viewport->getViewPositionX():0)+58.f||(!e.mods.isLeftButtonDown()&&!e.mods.isPopupMenu()))return;
    const auto* track=shortcutTrack();if(!track||!trackShowsAllNativeRegions(*track)||track->referenceOnly)return;
    if(model.revisionNumber()!=layoutRevision){refreshFromModel();return;}
    if(timeSelectionRevision!=layoutRevision){timeSelection.clear();justAddedTimePin.reset();}timeSelectionRevision=layoutRevision;
    if(isShowing())grabKeyboardFocus();
    const auto report=[&](const juce::String& error){if(error.isNotEmpty()&&onEditRejected)onEditRejected(error);};
    for(auto it=noteHits.rbegin();it!=noteHits.rend();++it){
        if(!it->bounds.expanded(3,2).contains(e.position))continue;
        for(auto& clip:track->clips)for(auto& n:clip.notes)if(n.id==it->id){
            const auto area=timeHandleRegion(clip,n);
            if(!area.owner){report("Time handles require an unambiguous native audio source.");return;}
            const auto id=n.id;const double start=clip.startSeconds+n.startSeconds;
            const auto rev=layoutRevision,document=model.documentIdentity();juce::String error;
            const bool multi=e.mods.isShiftDown()||e.mods.isCommandDown()||e.mods.isCtrlDown();
            if(tool==Tool::attackTiming){
                if(e.mods.isPopupMenu())return;
                const auto a=handleAttack(n,area,nativeClipClock(*area.owner));
                const int v=n.utauConsonantVelocity!=inheritedUtauConsonantVelocity?n.utauConsonantVelocity:
                    n.automaticConsonantVelocity?juce::roundToInt(*n.automaticConsonantVelocity):track->utauConsonantVelocity;
                auto ids=selectedNoteIds();if(std::find(ids.begin(),ids.end(),id)==ids.end()){if(!multi)ids.clear();ids.push_back(id);setSelectedNoteIds(ids);}
                if(twice){if(model.setNotesUtauConsonantVelocity(ids,100,&error))refreshFromModel();report(error);return;}
                attackStartVelocity=attackDragVelocity=v;
                timeGesture=TimeGesture{id,start,0,0,0,0,e.position.x,e.position.y,pixelsPerSecond,rev,document,a.begin,a.end,a.sourceLength};
                timeGesture->attackTargets=std::move(ids);repaint();return;
            }
            double at=(e.position.x-timeToX(start))/pixelsPerSecond;bool pinned=false;float nearest=6.f;
            for(auto& p:area.owner->sourceTimeMap)if(p.userHandle){const double t=p.targetSeconds-area.origin;
                if(t<area.begin-1.e-7||t>area.end+1.e-7)continue;
                const float dx=std::abs(timeToX(start+t)-e.position.x);if(dx<nearest){nearest=dx;at=t;pinned=true;}}
            const auto key=std::make_pair(id,at);
            auto found=std::find_if(timeSelection.begin(),timeSelection.end(),[&](auto& q){return q.first==id&&std::abs(q.second-at)<1.e-7;});
            if(e.mods.isPopupMenu()){
                if(pinned&&model.editTimeHandle(id,at,at,true,rev,error))refreshFromModel();timeSelection.clear();report(error);repaint();return;}
            if(twice){
                // JUCE delivers the first click's mouseUp before doubleClick.
                // Do not immediately restore the pin just created by that up.
                if(pinned&&justAddedTimePin&&justAddedTimePin->first==id&&timeSelectionRevision==rev
                    &&std::abs(justAddedTimePin->second-at)<TimeHandleRegion::eps){justAddedTimePin.reset();return;}
                if(pinned){if(found==timeSelection.end())timeSelection={key};
                    if(model.editTimeHandles(timeSelection,0.,true,rev,error))refreshFromModel();timeSelection.clear();}
                else if(model.editTimeHandle(id,at,at,false,rev,error)){refreshFromModel();timeSelection={key};timeSelectionRevision=model.revisionNumber();}
                setSelectedNoteIds({id});report(error);repaint();return;
            }
            if(!pinned){
                if(multi)return;
                timeSelection.clear();
                const auto [l,r]=area.bounds(at);
                if(at<l+.001||at>r-.001)return;
                const auto attack=handleAttack(n,area,nativeClipClock(*area.owner));
                timeGesture=TimeGesture{id,start,at,at,l+.001,r-.001,e.position.x,e.position.y,pixelsPerSecond,rev,document,attack.begin,attack.end,attack.sourceLength};
                timeGesture->creating=true;setSelectedNoteIds({id});repaint();return;
            }
            if(found==timeSelection.end()){if(!multi)timeSelection.clear();timeSelection.push_back(key);}
            else if(multi){timeSelection.erase(found);repaint();return;}
            auto [a,b]=area.bounds(at);a+=.001;b-=.001;if(a>b||at<a-1.e-7||at>b+1.e-7)return;
            if(timeSelection.size()>1){
                a=-std::numeric_limits<double>::infinity();b=-a;
                for(const auto& q:timeSelection)for(auto& parent:track->clips)for(auto& reader:parent.notes)if(reader.id==q.first){
                    auto region=timeHandleRegion(parent,reader);if(!region.owner)return;
                    double l=region.begin,r=region.end;
                    if(region.protectScore){if(q.second<0)r=std::min(0.,r);else l=std::max(0.,l);}
                    for(auto& pin:region.owner->sourceTimeMap)if(pin.userHandle){const double x=pin.targetSeconds-region.origin;
                        if(std::any_of(timeSelection.begin(),timeSelection.end(),[&](const auto& key){return key.first==q.first&&std::abs(key.second-x)<1.e-7;}))continue;
                        if(x<q.second)l=std::max(l,x);else r=std::min(r,x);}
                    a=std::max(a,at+l+.001-q.second);b=std::min(b,at+r-.001-q.second);
                }
                if(!std::isfinite(a)||!std::isfinite(b)||a>b)return;
            }
            const auto attack=handleAttack(n,area,nativeClipClock(*area.owner));
            timeGesture=TimeGesture{id,start,at,at,a,b,e.position.x,e.position.y,pixelsPerSecond,rev,document,attack.begin,attack.end,attack.sourceLength};
            setSelectedNoteIds({id});repaint();return;
        }
    }
    timeSelection.clear();repaint();
}

void PianoRollComponent::finishTimeHandle()
{
    if(!timeGesture)return;const auto d=*timeGesture;timeGesture.reset();repaint();
    if(d.document!=model.documentIdentity()||d.revision!=model.revisionNumber())return;
    juce::String error;
    if(tool==Tool::attackTiming){
        const auto live=selectedNoteIds();
        if(!std::is_permutation(d.attackTargets.begin(),d.attackTargets.end(),live.begin(),live.end()))return;
        if(attackDragVelocity!=attackStartVelocity&&model.setNotesUtauConsonantVelocity(d.attackTargets,attackDragVelocity,&error))refreshFromModel();
    }else if(d.creating){
        if(model.editTimeHandle(d.id,d.from,d.to,false,d.revision,error)){
            timeSelection={{d.id,d.to}};timeSelectionRevision=model.revisionNumber();
            justAddedTimePin=timeSelection.front();refreshFromModel();
        }
    }else if(model.editTimeHandles(timeSelection,d.to-d.from,false,d.revision,error)){
        for(auto& q:timeSelection)q.second+=d.to-d.from;
        timeSelectionRevision=model.revisionNumber();refreshFromModel();
    }
    if(error.isNotEmpty()&&onEditRejected)onEditRejected(error);
}
}
