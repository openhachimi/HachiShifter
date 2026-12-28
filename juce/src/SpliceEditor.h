#pragma once
#include "AudioEngine.h"
#include "backend/AudioFileReader.h"
#include "I18n.h"
#include "ClipParts.h"
#include "NativeSourceTimeMap.h"
#include "NativeMaterialContinuity.h"
#include "SpliceTiming.h"
#include "SpliceReference.h"
#include "SourceWaveformPreview.h"
#include "NativeVocalEnvelope.h"
#include "NativeSharedEnvelope.h"
#include "Theme.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace hachi
{
// A time-only lens on a single native track. No second transport or mixer.
class SpliceEditor final : public juce::Component, public juce::FileDragAndDropTarget,
                           private juce::Timer, private juce::ChangeListener, private juce::ScrollBar::Listener
{
    struct Block
    {
        juce::String clip,note,label;
        juce::File file;
        int lane=0,storedLane=0,level=0;
        double start=0,length=0,in=0,out=0,gain=1,source=0,span=0;
        double clipGain=1,storedIn=0,storedOut=0;
        bool independent=false,stacked=false,marked=false,raw=false,shared=false,continuous=false,transition=false;
        bool hasP()const{return marked&&!transition;}
        double support()const{return prefix+length+suffix;}
        bool softLeft=false,softRight=false,groupOn=false,pitchable=false;
        bool hardLeft=false,hardRight=false;
        float midi=60;
        double anchor()const{return start+(hasP()?p:0.);}
        juce::String group;
        double prefix=0,suffix=0,p=0;
        juce::Range<double> vowel;
        std::vector<SourceTimePoint> map;
        float normalization=1.f;
    };
    enum Action {none,move,left,right,fadeIn,fadeOut,pan,boundary,marquee};
    std::set<juce::String> draggingClips;
    bool groupDrag=false,marqueeAdds=false;       // dragging all selected notes / extending the selection
    juce::Point<float> marqueeFrom,marqueeTo;
    static bool tabHeld(){return juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::tabKey);}
    bool editsBlock()const{return action!=none&&action!=pan&&action!=boundary&&action!=marquee;}
    enum Mode {pointer,separate,separationType};
    Mode mode=pointer;
    std::set<juce::String> selection;
    juce::String seamLeft,seamRight;
    double seamTime=0,seamPreview=0;
    juce::TextButton alignPitch;
    SpliceReference reference;
    ProjectModel& model;AudioEngine& audio;I18n& strings;
    juce::String track,selected,message;
    std::vector<SpliceKind> lanes;
    std::vector<Block> blocks;
    std::map<juce::String,std::vector<AmplitudeEnvelopePoint>> displayCurves;
    const std::vector<AmplitudeEnvelopePoint>* curveFor(const Block& b){
        if(!readEnvelope||!editable||b.note.startsWith("view-only:"))return nullptr;
        auto it=displayCurves.find(b.note);
        if(it==displayCurves.end()){
            auto points=readEnvelope(b.note,revision,document);
            if(points.empty())return nullptr;
            it=displayCurves.emplace(b.note,std::move(points)).first;
        }
        return &it->second;
    }
    std::uint64_t levelRevision=0;
    bool monitorsLevel=false;
    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache cache{128};
    std::map<juce::String,std::unique_ptr<juce::AudioThumbnail>> waves;
    juce::TextButton add,cut,remove,loop,less,more,minus,plus;
    juce::ComboBox snap;
    juce::ComboBox presets;
    juce::Slider gain,clipLevel;
    juce::Label inMs,outMs;
    juce::ScrollBar horizontal{false};
    juce::Rectangle<int> body;
    static constexpr int head=142;
    double offset=0,pps=305,endTime=8,previousPosition=0,downOffset=0;
    int activeLane=0,dropLane=-1;double dropTime=0;
    Action action=none;Block before,ghost;
    std::uint64_t revision=0,document=0;
    bool looping=false,editable=false;
    double loopStart=0,loopEnd=0;
    juce::String tr(const char* key)const{return strings.text(juce::String("splice.")+key);}
    juce::String kind(SpliceKind k)const{return tr(k==SpliceKind::raw?"raw":k==SpliceKind::transition?"transition":"normal");}
    juce::Colour ink(int i)const
    {
        if(lanes[i]==SpliceKind::raw)return Palette::noteEdge;
        return nativeNotePhaseColour(false,lanes[i]==SpliceKind::transition,false);
    }
    float px(double t)const{return float(head+(t-offset)*pps);}
    double seconds(int x)const{return std::max(0.,offset+(x-head)/pps);}
    double snapped(double t,bool free=false)const{return free?t:reference.quantise(snap.getSelectedId(),t,pps);}
    double dragDelta(double anchor,double distance,bool free,bool edge=false,bool ending=false)const
    {
        const auto setting=snap.getSelectedId();
        if(free||std::abs(distance)<1.e-10)return distance;
        if(setting<=SpliceReference::oneMs)return snapped(distance);
        return reference.quantise(setting,anchor+distance,pps,ending,edge?std::optional<double>(anchor):std::nullopt)-anchor;
    }
    int laneAt(int y)const{return body.getHeight()<=0||lanes.empty()||y<body.getY()||y>=body.getBottom()?-1:std::min(int(lanes.size())-1,(y-body.getY())*int(lanes.size())/body.getHeight());}
    juce::Rectangle<int> row(int i)const{const int n=std::max(1,int(lanes.size()));return {0,body.getY()+body.getHeight()*i/n,getWidth(),body.getHeight()*(i+1)/n-body.getHeight()*i/n};}
    juce::Rectangle<float> bounds(const Block& b)const
    {
        auto r=row(b.lane).toFloat().reduced(0,5);
        if(b.stacked){r.setHeight(r.getHeight()*.5f-1);if(b.level)r.translate(0,r.getHeight()+2);}
        return {px(b.start-b.prefix),r.getY(),std::max(3.f,float((b.prefix+b.length+b.suffix)*pps)),r.getHeight()};
    }
    const Block* current()const{for(const auto& b:blocks)if(b.note==selected)return &b;return nullptr;}
    Block linkedPreview(const Block& b)const
    {
        auto next=b;
        const auto originalEnd=before.start+before.length;
        const auto movedEnd=ghost.start+ghost.length;
        if(std::abs(b.start+b.length-before.start)<1.e-7)
            next.length=std::max(.01,ghost.start-b.start);
        else if(std::abs(b.start-originalEnd)<1.e-7)
        {
            next.start=std::min(movedEnd,b.start+b.length-.01);
            next.length=b.start+b.length-next.start;
        }
        if(b.length>0)next.p*=next.length/b.length;
        return next;
    }
    void report(juce::String s){s=I18n::message(s);message=s;if(onStatus&&s.isNotEmpty())onStatus(s);repaint();}
    bool ready(){if(!editable){report(tr("readOnly"));return false;}if((canEdit&&!canEdit())||document!=model.documentIdentity()||revision!=model.revisionNumber()){report(tr("stale"));return false;}return true;}
    void updateScroll()
    {
        const auto visible=std::max(1,getWidth()-head)/pps;
        offset=std::clamp(offset,0.,std::max(0.,endTime-visible));
        horizontal.setRangeLimits(0.,std::max(endTime,visible),juce::dontSendNotification);
        horizontal.setCurrentRange(offset,visible,juce::dontSendNotification);repaint();
    }
    void zoom(double factor,int x){const auto t=seconds(x);pps=std::clamp(pps*factor,40.,8000.);offset=t-(x-head)/pps;updateScroll();}
    void choose(const juce::String& id,bool retain=false)
    {
        if(!retain)selection.clear();if(id.isNotEmpty())selection.insert(id);
        selected=id;const auto* b=current();const bool writable=b&&editable&&!b->note.startsWith("view-only:");
        gain.setEnabled(writable);cut.setEnabled(writable&&b->independent);remove.setEnabled(editable&&!ids().empty());
        presets.setEnabled(writable&&!selection.empty());
        for(auto* button:{&minus,&plus})button->setEnabled(writable);loop.setEnabled(b!=nullptr);
        clipLevel.setEnabled(writable&&b->independent);
        if(b){activeLane=b->lane;gain.setValue(juce::Decibels::gainToDecibels(b->gain,-60.),juce::dontSendNotification);
            clipLevel.setValue(juce::Decibels::gainToDecibels(b->clipGain,-90.),juce::dontSendNotification);}
        else {gain.setValue(0,juce::dontSendNotification);clipLevel.setValue(0,juce::dontSendNotification);}
        for(auto* field:{&inMs,&outMs}){field->setEnabled(writable);field->setText(b?juce::String((field==&inMs?b->in:b->out)*1000.,1):juce::String("-"),juce::dontSendNotification);}
        updateAlignment();
        repaint();
    }
    void updateAlignment()
    {
        if(onModeChanged)onModeChanged();
        if(onSelection&&editable&&isVisible())onSelection(track,selectedNotes());
        alignPitch.setEnabled(editable&&!reference.guides.empty()&&std::any_of(blocks.begin(),blocks.end(),[&](const auto& b){return b.pitchable&&selection.contains(b.note)&&reference.pitchAt(b.anchor());}));
        alignPitch.setTooltip(tr(reference.guides.empty()?"noReference":"alignHelp"));
    }
    void alignToReference()
    {
        if(!ready())return;
        std::unordered_map<juce::String,float> targets;
        std::vector<juce::String> notes;
        for(const auto& b:blocks)if(b.pitchable&&selection.contains(b.note))if(const auto* g=reference.pitchAt(b.anchor()))
            if(std::abs(g->midi-b.midi)>1.e-6f){targets.emplace(b.note,g->midi);notes.push_back(b.note);}
        if(notes.empty()){report(tr("noChange"));return;}
        model.updateNotePitchCentres(notes,[&](const TrackData& t,const NoteData& n)->std::optional<float>{
            if(t.id!=track||!trackShowsAllNativeRegions(t))return {};
            const auto i=targets.find(n.id);if(i==targets.end())return {};return i->second;
        });
        model.dispatchPendingMessages();report(tr("aligned")+"  "+juce::String(int(notes.size()))+" / "+juce::String(int(selection.size())));
    }
    void apply(Block b)
    {
        if(!ready())return;
        const auto* old=current();if(!old||old->note!=b.note||b.note.startsWith("view-only:"))return;
        juce::String error;bool ok=false;
        // Automatic overlap ramps are a projection. A nudge or gain edit must
        // not manufacture permanent manual ramps or copy clip gain to a note.
        if(b.in==old->in)b.in=old->storedIn;
        if(b.out==old->out)b.out=old->storedOut;
        if(b.independent&&(!b.marked||std::abs(b.length-old->length)<1.e-9))ok=model.editSpliceClip(track,b.clip,b.lane==old->lane?old->storedLane:b.lane,b.start,b.length,b.clipGain,std::min(b.in,b.length),std::min(b.out,b.length),revision,error);
        else if(b.lane!=old->lane)error=tr("linked");
        else ok=model.editSpliceNote(track,b.note,b.start,b.length,b.gain,b.in,b.out,revision,error);
        if(!ok){report(error.startsWith("splice.")?strings.text(error):error.isNotEmpty()?error:tr("blocked"));choose(b.note,true);}else{report({});model.dispatchPendingMessages();}
    }
    void adjust(double d){if(ids().size()>1){moveNotes(ids(),d,{});return;}if(auto* b=current()){auto next=*b;next.start=std::max(0.,next.start+d);apply(next);}}
    void moveNotes(const std::vector<juce::String>& notes,double delta,std::optional<int> lane)
    {
        if(!ready()||notes.empty())return;
        const auto keep=selection;const auto focus=selected;juce::String error;
        if(!model.moveSpliceNotes(track,notes,delta,lane,revision,error))
        {report(error.startsWith("splice.")?strings.text(error):error.isNotEmpty()?error:tr("blocked"));return;}
        report({});model.dispatchPendingMessages();selection=keep;choose(focus,true);
    }
    // How a block looks while the drag is on: the group, or every note of the
    // clip whose lane changes, follows the pointer.
    Block draggedPreview(const Block& b)const
    {
        auto next=b;
        if(action!=move)return next;
        if(groupDrag && selection.contains(b.note)) next.start+=ghost.start-before.start;
        // A lane belongs to the physical clip, including its unselected notes.
        if(ghost.lane!=before.lane && (groupDrag ? draggingClips.contains(b.clip) : b.clip==before.clip))
            next.lane=ghost.lane;
        return next;
    }
    void adjustEdge(bool first,double d)
    {
        if(auto* b=current();b&&!b->raw){auto next=*b;if(first)next.start+=d;next.length+=first?-d:d;if(next.start>=0.&&next.length>=.01)apply(next);}
    }
    std::vector<juce::String> ids()const
    {
        std::vector<juce::String> result;for(const auto& b:blocks)if(selection.contains(b.note))result.push_back(b.note);return result;
    }
    void setMode(Mode m){mode=editable?m:pointer;action=none;if(onModeChanged)onModeChanged();repaint();}
    bool seamAt(juce::Point<float> at)
    {
        seamLeft.clear();seamRight.clear();
        for(const auto& a:blocks)if(!a.raw&&a.lane==laneAt(int(at.y))&&std::abs(px(a.start+a.length)-at.x)<=7.f)
            for(const auto& b:blocks)if(a.note!=b.note&&b.lane==a.lane&&std::abs(a.start+a.length-b.start)<1.e-7
                &&(a.clip==b.clip||(mode==separate&&model.nativeFragmentJoinable(a.note,b.note))||(mode==separationType&&ProjectModel::nativeSeparationState(*model.readSnapshot(),a.note,b.note).has_value())))
            {seamLeft=a.note;seamRight=b.note;seamPreview=seamTime=b.start;return true;}
        return false;
    }
    void separateAt(double at)
    {
        if(!ready())return;
        std::vector<juce::String> targets;
        for(const auto& b:blocks)if(selection.contains(b.note)&&!b.raw&&at>b.start&&at<b.start+b.length)targets.push_back(b.note);
        auto created=model.splitNativeNotesAt(targets,at);
        if(created.empty()){report(tr("softBlocked"));return;}
        selected=created.front();selection={created.begin(),created.end()};report({});model.dispatchPendingMessages();
    }
    void deleteSelection()
    {
        const auto targets=ids();if(targets.empty()||!ready())return;
        action=none;stopLoop(false);
        // A split note still shares its recording. Cut its playback span in
        // one undo step, without replacing the user's clipboard.
        if(!model.cutNativeAudioNotes(targets,document,revision)){report(tr("blocked"));return;}
        clearSelection();report({});model.dispatchPendingMessages();
    }
    void execute(int command,double at)
    {
        if(!ready()||!current())return;
        const auto targets=ids();const auto b=*current();juce::String error;bool ok=false;
        if(command==1){separateAt(at);return;}
        if(command==2){auto made=model.separateNotesAsTrills(targets);ok=!made.empty();if(ok){selected=made.front();selection={made.begin(),made.end()};}}
        if(command==3&&targets.size()==2){auto joined=model.removeNativeSeparations(targets[0],targets[1],{});
            if(joined.empty()&&model.nativeFragmentJoinable(targets[0],targets[1]))if(const auto kept=model.joinNativeNotes(targets[0],targets[1]);kept.isNotEmpty())joined={kept};
            ok=!joined.empty();if(ok){selected=joined.front();selection={selected};}}
        if(command==4&&targets.size()==2){const auto state=ProjectModel::nativeSeparationState(*model.readSnapshot(),targets[0],targets[1]);
            ok=model.setNativeSeparationHard(targets[0],targets[1],!state.value_or(true),error);}
        if(command==5||command==6)ok=model.setNativeVirtualConnectionForNotes(targets,true,command==6,error);
        if(command==7)ok=model.setNativeVirtualConnectionEnabled(b.group,!b.groupOn,error);
        if(command==8)ok=model.removeNativeVirtualConnection(b.group,error);
        if(command==9){const auto data=model.snapshot();for(const auto& group:data.nativeVirtualGroups)if(group.id==b.group){selection={group.orderedNoteIds.begin(),group.orderedNoteIds.end()};updateAlignment();repaint();return;}}
        if(command==10)ok=model.disconnectNativeAudio(targets);
        if(command==16&&b.hasP()){auto next=b;next.start=audio.position()-b.p;if(next.start<b.prefix){report(tr("blocked"));return;}apply(next);return;}
        if(command==17&&b.hasP()){audio.setPosition(b.anchor());repaint();return;}
        if(command==18){offset=std::max(0.,b.start-b.prefix-.1);pps=std::clamp((getWidth()-head)/(b.support()+.2),40.,8000.);updateScroll();return;}
        if(command==11&&b.independent)ok=model.splitSpliceClip(track,b.clip,at,error);
        if(command>=12&&command<=15){auto next=b;next.in=next.out=std::min(b.support()*.5,command==12?0.:command==13?.005:command==14?.015:.03);apply(next);return;}
        if(ok){report({});model.dispatchPendingMessages();}else report(error.isNotEmpty()?error:tr("blocked"));
    }
    juce::PopupMenu::Options popupAt(juce::Point<int> screenPoint)
    {
        // Set the owner first: withTargetComponent also sets the whole window as the target.
        return juce::PopupMenu::Options().withTargetComponent(getTopLevelComponent())
            .withTargetScreenArea(juce::Rectangle<int>{}.withPosition(screenPoint));
    }
    void contextMenu(double at, juce::Point<int> screenPoint)
    {
        const auto* b=current();if(!b)return;
        juce::PopupMenu menu;const auto list=ids();
        menu.addItem(19,strings.text("edit.copyAudioNotes"),bool(onCopyAudioNotes));
        menu.addItem(21,strings.text("edit.cutNotes"),bool(onCutAudioNotes));
        menu.addItem(20,strings.text("edit.pasteAudioNotes"),canPasteAudioNotes&&canPasteAudioNotes());
        menu.addItem(22,tr("delete")+" (Del)",editable&&!list.empty());
        menu.addSeparator();
        if(editable&&!b->note.startsWith("view-only:"))
        {
            juce::PopupMenu to;for(int i=0;i<int(lanes.size());++i)to.addItem(30+i,juce::String(i+1)+"  "+kind(lanes[i]),true,b->lane==i);
            menu.addSubMenu(tr("toLane"),to);
        }
        menu.addItem(18,tr("zoomSample"));
        if(b->hasP()){menu.addItem(17,tr("seekP"));menu.addItem(16,tr("alignP"));}
        menu.addSeparator();
        juce::PopupMenu fade;fade.addItem(12,tr("resetFade"));fade.addItem(13,"5 ms");fade.addItem(14,"15 ms");fade.addItem(15,"30 ms");menu.addSubMenu(tr("fade"),fade);menu.addSeparator();
        const bool pitched=std::none_of(blocks.begin(),blocks.end(),[&](const auto& n){return selection.contains(n.note)&&(n.raw||n.note.startsWith("view-only:"));});
        menu.addItem(5,strings.text("virtual.title"),pitched&&list.size()>=2);
        menu.addItem(6,strings.text("virtual.generatePitch"),pitched&&list.size()>=2);
        if(b->group.isNotEmpty()){menu.addItem(9,strings.text("virtual.selectGroup"));menu.addItem(7,strings.text("virtual.enabled"),true,b->groupOn);menu.addItem(8,strings.text("virtual.dissolve"));}
        menu.addSeparator();menu.addItem(1,tr("soft"),pitched);menu.addItem(11,tr("cut"),b->independent);
        menu.addItem(2,strings.text("melodyne.separateTrills"),pitched);
        menu.addItem(3,tr("join"),pitched&&list.size()==2);menu.addItem(4,strings.text("melodyne.separationTypeTool"),pitched&&list.size()==2);
        menu.addItem(10,tr("detach"),pitched&&list.size()>1&&b->shared&&b->group.isEmpty());
        juce::Component::SafePointer<SpliceEditor> self(this);
        menu.showMenuAsync(popupAt(screenPoint),[self,at,list,id=selected,rev=revision,doc=document,owner=track](int v){
            if(!v||!self||!self->isVisible()||self->document!=doc||self->track!=owner||self->revision!=rev||self->selected!=id||self->ids()!=list||!self->ready())return;
            if(v==19){if(self->onCopyAudioNotes)self->onCopyAudioNotes();return;}
            if(v==21){if(self->onCutAudioNotes)self->onCutAudioNotes();return;}
            if(v==22){self->deleteSelection();return;}
            if(v>=30&&v<30+int(self->lanes.size())){self->moveNotes(list,0.,v-30);return;}
            if(v==20){if(self->onPasteAudioNotes)self->onPasteAudioNotes(at);return;}
            self->execute(v,at);});
    }
    void laneMenu(int index)
    {
        if(!ready())return;
        juce::PopupMenu menu;
        for(int i=0;i<3;++i)menu.addItem(1+i,kind(SpliceKind(i)),true,index>=0&&lanes[index]==SpliceKind(i));
        if(index>0&&index==int(lanes.size())-1){menu.addSeparator();menu.addItem(5,tr("removeLane"));}
        juce::Component::SafePointer<SpliceEditor> self(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(index<0?add.getScreenBounds():localAreaToGlobal(row(index).withWidth(head).withHeight(46))),[self,index,rev=revision,owner=track](int v){
            if(!self||!v||self->track!=owner||self->revision!=rev||!self->ready())return;
            auto next=self->lanes;if(v==5)next.pop_back();else if(index<0)next.push_back(SpliceKind(v-1));else next[index]=SpliceKind(v-1);
            juce::String err;self->model.setSpliceLanes(owner,next,err);self->report(err);
        });
    }
    void stopLoop(bool stopTransport=true){if(looping){looping=false;audio.setPlayUntil(0);if(stopTransport)audio.stop();loop.setToggleState(false,juce::dontSendNotification);}}
    void timerCallback()override
    {
        if(monitorsLevel&&action==none&&levelRevision!=nativeLevelRevision()&&!audio.preparationPending())refresh();
        const auto t=audio.position();if(looping&&t>=loopEnd-.002){audio.setPosition(loopStart);audio.setPlayUntil(loopEnd);audio.play();}
        else if(looping&&!audio.isPlaying())stopLoop();
        if(t!=previousPosition){for(double p:{previousPosition,t})repaint(int(px(p))-4,37,10,body.getBottom());previousPosition=t;}
        // Start a bounded number of visible recordings per message tick.
        int count=0;
        for(const auto& b:blocks)if(px(b.start+b.length)>=head&&px(b.start)<=getWidth()&&b.file!=juce::File{}&&!waves.contains(b.file.getFullPathName()))
        {
            auto& w=waves[b.file.getFullPathName()];w=std::make_unique<juce::AudioThumbnail>(64,formats,cache);w->addChangeListener(this);
            backend::setSourceThumbnail(*w,formats,b.file);if(++count>=2)break;
        }
    }
    void changeListenerCallback(juce::ChangeBroadcaster* src)override{if(src==&model){if(isVisible())refresh();}else repaint(body);}
    void drawTimeGrid(juce::Graphics& g)const
    {
        const auto& clock=reference.clock;
        const auto first=clock.quarterPositionForSeconds(offset),last=clock.quarterPositionForSeconds(seconds(getWidth()));
        const auto bar=4.*std::max(1,clock.numerator)/std::max(1,clock.denominator);
        auto step=editorGrid::quarters(clock);
        while((last-first)/step>std::max(1,body.getWidth()/5))step*=2.;
        for(auto i=std::floor(first/step);i<=std::ceil(last/step);++i)
        {
            const auto q=i*step;const auto x=px(clock.secondsForQuarterPosition(q));
            g.setColour(std::abs(q-std::round(q))<1.e-6?Palette::beatGrid:Palette::grid);
            g.drawVerticalLine(juce::roundToInt(x),float(body.getY()),float(body.getBottom()));
        }
        for(auto i=std::floor(first/bar);i<=std::ceil(last/bar);++i)
        {
            const auto x=px(clock.secondsForQuarterPosition(i*bar));g.setColour(Palette::border);
            g.drawVerticalLine(juce::roundToInt(x),float(body.getY()),float(body.getBottom()));
        }
    }
    void drawReference(juce::Graphics& g)const
    {
        if(reference.guides.empty())return;
        const auto y=body.getY()-21;
        const auto bg=Palette::panelRaised.overlaidWith(Palette::accent.withAlpha(.13f));
        g.setColour(bg);g.fillRect(head,y,body.getWidth(),21);
        const auto ink=Palette::contrastingText(bg);g.setFont(ui::Metrics::body);
        const auto colour=Palette::isLight()?Palette::accent:Palette::accentLight;
        const auto* b=action==move||action==left||action==right?&ghost:current();
        const auto* match=b&&b->pitchable?reference.pitchAt(b->anchor()):nullptr;
        for(auto it=reference.lower(offset-1.e-7);it!=reference.guides.end();)
        {
            const auto& guide=*it;const auto x=px(guide.start);if(x>getWidth())break;
            auto name=guide.name;
            for(++it;it!=reference.guides.end()&&std::abs(guide.start-it->start)<1.e-6;++it)name+=" / "+it->name;
            const auto bound=it==reference.guides.end()?float(getWidth()):px(it->start);
            const auto selectedLine=match&&std::abs(match->start-guide.start)<1.e-6;
            g.setColour(colour.withAlpha(selectedLine?1.f:.7f));
            g.drawLine(x,float(y),x,float(body.getY()),selectedLine?2.f:1.f);
            // Keep the solid gold P legible where a score guide coincides.
            const float pattern[]{4.f,4.f};
            g.drawDashedLine({x,float(body.getY()),x,float(body.getBottom())},pattern,2,selectedLine?1.6f:1.f);
            g.drawLine(x,float(y+20),std::min(bound,px(guide.end)),float(y+20),2.f);
            if(bound-x>22){g.setColour(ink);g.drawText(name,int(x)+5,y,int(bound-x)-7,19,juce::Justification::centredLeft,true);}
        }
    }
    void scrollBarMoved(juce::ScrollBar*,double v)override{offset=v;repaint();}
    void drawBlock(juce::Graphics& g,const Block& b)
    {
        const auto r=bounds(b);if(r.getRight()<head||r.getX()>getWidth()||r.getHeight()<3)return;
        const bool picked=selection.contains(b.note);const auto col=ink(b.lane);
        const auto fill=Palette::graphBackground.overlaidWith(col.withAlpha(picked?.36f:.22f));
        const auto titleFill=fill.overlaidWith(col.withAlpha(.17f));
        const auto waveInk=Palette::contrastRatio(col,fill)>=3.?col:col.interpolatedWith(Palette::contrastingText(fill),.51f);
        g.setColour(fill);g.fillRoundedRectangle(r,3.f);
        const auto h=std::min(34.f,r.getHeight()*.32f);auto title=r.withHeight(h).reduced(6,0);
        g.setColour(titleFill);g.fillRect(r.withHeight(h));g.setColour(Palette::contrastingText(titleFill));g.setFont(std::min(ui::Metrics::title,h*.75f));
        if(title.getWidth()>198){g.setColour(Palette::contrastingText(titleFill,true));g.drawText(juce::String(juce::roundToInt(b.length*1000))+" ms",title.removeFromRight(85),juce::Justification::centredRight,false);g.setColour(Palette::contrastingText(titleFill));}
        if(title.getWidth()>0)g.drawText(b.label,title,juce::Justification::centredLeft,true);
        auto wave=r.withTrimmedTop(h).reduced(2,4);g.setColour(col.withAlpha(.28f));g.drawHorizontalLine(int(wave.getCentreY()),wave.getX(),wave.getRight());
        const auto at=waves.find(b.file.getFullPathName());
        if(at!=waves.end()&&wave.getHeight()>1&&wave.getWidth()>1&&b.span>0)
        {
            g.setColour(waveInk);
            for(size_t j=1;j<b.map.size();++j)
            {
                const auto& a=b.map[j-1];const auto& z=b.map[j];
                const auto x1=wave.getX()+float(a.targetSeconds)*wave.getWidth(),x2=wave.getX()+float(z.targetSeconds)*wave.getWidth();
                if(x2<=x1||z.sourceSeconds<=a.sourceSeconds)continue;
                const auto clipped=wave.withX(x1).withWidth(x2-x1).getIntersection(body.toFloat());if(clipped.isEmpty())continue;
                const auto rate=(z.sourceSeconds-a.sourceSeconds)/(x2-x1);
                at->second->drawChannel(g,clipped.toNearestInt(),a.sourceSeconds+(clipped.getX()-x1)*rate,a.sourceSeconds+(clipped.getRight()-x1)*rate,0,float(b.gain*b.clipGain));
            }
        }
        if(const auto* envelope=curveFor(b);envelope&&wave.getWidth()>2&&wave.getHeight()>3){
            const auto visible=wave.getIntersection(body.toFloat());
            juce::Path path;
            for(int x=int(visible.getX());x<=int(visible.getRight());++x){
                const auto local=(x-px(b.start))/pps;
                const auto db=nativeEnvelopeDbAt(*envelope,local);
                const auto y=wave.getBottom()-wave.getHeight()*std::clamp(juce::Decibels::decibelsToGain(db,-60.f)*.8f,0.f,1.f);
                if(x==int(visible.getX()))path.startNewSubPath(float(x),y);else path.lineTo(float(x),y);
            }
            g.setColour(Palette::contrastingText(fill).withAlpha(.9f));g.strokePath(path,juce::PathStrokeType(1.6f));
        }
        if(b.hasP())
        {
            const auto p=juce::jlimit(r.getX(),r.getRight(),px(b.start+b.p));
            const auto colour=nativeNotePhaseColour(true,false,picked);
            g.setColour(colour.withAlpha(.16f));g.fillRect(r.withWidth(p-r.getX()));
            g.setColour(Palette::contrastRatio(colour,fill)>2.5?colour:Palette::warningInk(fill));
            g.drawLine(p,r.getY()+h,p,r.getBottom(),1.7f);
            if(r.getRight()-p>14){g.setFont(ui::Metrics::body);g.drawText("P",int(p)+3,int(r.getY()+h),12,16,juce::Justification::centredLeft);}
        }
        g.setColour(picked?Palette::contrastingText(fill):col);g.drawRoundedRectangle(r.reduced(.8f),3.f,picked?2.f:1.f);
        if(b.group.isNotEmpty()){g.setColour(Palette::accentLight.withAlpha(b.groupOn?.95f:.35f));g.fillRect(r.withHeight(3.f));}
        if(b.softRight){g.setColour(Palette::contrastingText(fill));const auto x=px(b.start+b.length);g.drawLine(x,r.getY()+4,x,r.getBottom()-4,1.f);}
        for(bool first:{true,false})if(first?b.hardLeft:b.hardRight){
            const auto x=px(first?b.start:b.start+b.length)+(first?2.f:-2.f),tip=x+(first?4.f:-4.f);
            const auto y=r.getCentreY();g.setColour(Palette::contrastingText(fill));
            g.drawLine(x,y-7,x,y+7,1.6f);for(auto dy:{-7.f,7.f})g.drawLine(x,y+dy,tip,y+dy,1.6f);
        }
        if(picked&&!b.raw&&!b.vowel.isEmpty())
        {
            g.setColour(Palette::contrastingText(fill).withAlpha(.84f));
            g.drawLine(px(b.start+b.vowel.getStart()),r.getBottom()-5,px(b.start+b.vowel.getEnd()),r.getBottom()-5,2.f);
        }
        if(picked&&r.getWidth()>16&&!b.raw)for(auto x:{r.getX(),r.getRight()})g.fillRoundedRectangle(x-2,r.getCentreY()-10,4,20,2);
        if(editable&&!b.note.startsWith("view-only:"))for(bool l:{true,false})
        {
            const auto amount=l?b.in:b.out;if(!picked&&amount<=0.)continue;
            const auto x=l?r.getX():r.getRight(),handle=x+float((l?1.:-1.)*std::min(amount,b.support())*pps);
            g.setColour(Palette::contrastingText(fill).withAlpha(picked?1.f:.65f));
            if(amount>0.)g.drawLine(x,r.getBottom()-2,handle,r.getY()+h,1.4f);
            if(picked)g.fillEllipse(handle-4,r.getY()+h-4,8,8);
        }
    }
public:
    friend bool runSpliceSmoke(const juce::File&);
    juce::ComboBox& envelopePicker(){return presets;}
    std::function<std::vector<AmplitudeEnvelopePoint>(const juce::String&,std::uint64_t,std::uint64_t)> readEnvelope;
    std::function<int(int,const std::vector<juce::String>&,const juce::String&,std::uint64_t,std::uint64_t)> onPreset;
    std::function<void()> onModeChanged;
    std::function<void()> onCopyAudioNotes,onCutAudioNotes;
    std::function<void(double)> onPasteAudioNotes;
    std::function<bool()> canPasteAudioNotes;
    std::optional<double> pasteAnchor()const{
        const auto p=getMouseXYRelative();return body.contains(p)?std::optional<double>(seconds(p.x)):std::nullopt;
    }
    std::function<void(const juce::String&,const std::vector<juce::String>&)> onSelection;
    void selectTool(bool splitMode=false,bool typeMode=false){setMode(typeMode?separationType:splitMode?separate:pointer);if(isShowing())grabKeyboardFocus();}
    bool splitting()const{return mode==separate;}
    bool changingSeparation()const{return mode==separationType;}
    bool canSeparate()const{return editable;}
    void followGrid(bool useGrid){snap.setSelectedId(useGrid?SpliceReference::grid:SpliceReference::editUnit,juce::dontSendNotification);repaint();}
    void clearSelection(){choose({});}
    std::optional<juce::Rectangle<float>> diagnosticBlock(const juce::String& note)const{for(const auto& b:blocks)if(b.note==note)return bounds(b);return {};}
    juce::Rectangle<int> diagnosticLane(int i)const{return row(i);}
    double diagnosticPixelsPerSecond()const{return pps;}
    double dropPosition(int x)const{return snapped(seconds(x),juce::ModifierKeys::getCurrentModifiers().isAltDown());}
    void selectAllSamples()
    {
        if(!editable)return;
        selection.clear();juce::String first;
        for(const auto& b:blocks)if(!b.note.startsWith("view-only:")){selection.insert(b.note);if(first.isEmpty())first=b.note;}
        choose(selection.contains(selected)?selected:first,true);
    }
    bool canConnectSelection()const
    {
        if(!editable||selection.size()<2)return false;
        return std::none_of(blocks.begin(),blocks.end(),[&](const auto& b){return selection.contains(b.note)&&(b.raw||b.note.startsWith("view-only:"));});
    }
    void connectSelection(){if(canConnectSelection())execute(5,0.);}
    void cancelLoop(){stopLoop();}
    bool diagnosticWaveReady(){timerCallback();return !waves.empty()&&std::all_of(waves.begin(),waves.end(),[](const auto& item){return item.second->isFullyLoaded();});}
    std::function<bool()> canEdit;
    std::function<void(juce::String)> onStatus;
    SpliceEditor(ProjectModel& p,AudioEngine& a,I18n& s):model(p),audio(a),strings(s)
    {
        setComponentID("editor.splice");formats.registerBasicFormats();model.addChangeListener(this);setWantsKeyboardFocus(true);setOpaque(true);
        for(auto* b:{&add,&cut,&remove,&loop,&less,&more,&minus,&plus,&alignPitch})addAndMakeVisible(b);
        alignPitch.setComponentID("splice.alignPitch");alignPitch.onClick=[this]{alignToReference();};
        addAndMakeVisible(snap);addAndMakeVisible(horizontal);addAndMakeVisible(gain);
        addAndMakeVisible(presets);presets.setComponentID("splice.envelopePreset");
        presets.onChange=[this]{
            const auto index=presets.getSelectedId()-1;presets.setSelectedId(0,juce::dontSendNotification);
            if(index<0||!onPreset||!ready()||action!=none)return;
            const auto targets=selectedNotes();
            if(targets.empty()||targets.size()!=selection.size())return;
            const auto applied=onPreset(index,targets,track,revision,document);
            report(applied?presets.getTextWhenNothingSelected()+"  "+juce::String(applied):tr("noChange"));
        };
        for(auto* field:{&inMs,&outMs})
        {
            addAndMakeVisible(field);field->setJustificationType(juce::Justification::centred);field->setEditable(true,true,false);
            field->setTooltip(tr(field==&inMs?"inMs":"outMs"));
            field->onTextChange=[this,field]{if(const auto* b=current()){
                auto next=*b;const auto text=field->getText().trim().replaceCharacter(',', '.');
                if(text.isEmpty()||!text.containsOnly("0123456789.")||text.fromFirstOccurrenceOf(".",false,false).contains(".")||!text.containsAnyOf("0123456789")){choose(selected,true);return;}
                (field==&inMs?next.in:next.out)=std::min(b->support(),text.getDoubleValue()*.001);apply(next);
            }};
        }
        minus.setTooltip(tr("nudge"));plus.setTooltip(tr("nudge"));
        horizontal.setAutoHide(false);horizontal.addListener(this);
        addAndMakeVisible(clipLevel);
        for(auto* s:{&gain,&clipLevel}){
            s->setRange(s==&gain?-60.:-90.,12.,.1);s->setSliderStyle(juce::Slider::LinearHorizontal);
            s->setTextBoxStyle(juce::Slider::TextBoxRight,false,78,23);s->setTextValueSuffix(" dB");
        }
        const auto setLevel=[this]{
            if(!current()||!ready())return;
            const auto value=gain.getValue();const float factor=value<=-59.9?0.f:float(std::pow(10.,value/20.));
            std::map<juce::String,float> levels;for(const auto& id:selectedNotes())levels.emplace(id,factor);
            if(levels.size()!=selection.size()||!model.setNoteGains(levels,revision)){choose(selected,true);return;}
            report({});model.dispatchPendingMessages();
        };
        gain.onDragEnd=setLevel;gain.onValueChange=[this,setLevel]{if(!gain.isMouseButtonDown())setLevel();};
        const auto setClipLevel=[this]{if(const auto* b=current();b&&b->independent){auto next=*b;
            next.clipGain=juce::Decibels::decibelsToGain(clipLevel.getValue(),-90.);apply(next);}};
        clipLevel.onDragEnd=setClipLevel;clipLevel.onValueChange=[this,setClipLevel]{if(!clipLevel.isMouseButtonDown())setClipLevel();};
        add.onClick=[this]{laneMenu(-1);};minus.onClick=[this]{adjust(-.001);};plus.onClick=[this]{adjust(.001);};
        less.onClick=[this]{zoom(.75,body.getCentreX());};more.onClick=[this]{zoom(1.333333,body.getCentreX());};
        remove.setComponentID("splice.delete");remove.onClick=[this]{deleteSelection();};
        cut.onClick=[this]{if(auto* b=current();b&&ready()){juce::String e;model.splitSpliceClip(track,b->clip,audio.position(),e);report(e);model.dispatchPendingMessages();}};
        loop.onClick=[this]{if(looping){stopLoop();return;}if(auto* b=current()){juce::String err;if(!audio.ensureOutputDevice(err)){report(err);return;}loopStart=std::max(0.,b->start-.15);loopEnd=std::min(model.snapshot().durationSeconds(),b->start+b->length+.15);audio.setPosition(loopStart);audio.setPlayUntil(loopEnd);looping=true;loop.setToggleState(true,juce::dontSendNotification);audio.play();}};
        snap.onChange=[this]{repaint();};
        refreshSnapOptions();
        less.setButtonText("-");more.setButtonText("+");minus.setButtonText("-1 ms");plus.setButtonText("+1 ms");
    }
    ~SpliceEditor()override{stopTimer();stopLoop();horizontal.removeListener(this);model.removeChangeListener(this);}
    void refreshSnapOptions()
    {
        const auto currentMode=snap.getSelectedId();
        snap.clear(juce::dontSendNotification);
        snap.addItem(tr("autoSnap"),SpliceReference::automatic);
        snap.addItem(tr("grid")+"  "+reference.clock.gridDivision,SpliceReference::grid);
        snap.addItem(tr("unit")+"  1/"+juce::String(reference.clock.noteEditDivision),SpliceReference::editUnit);
        snap.addItem("1 ms",SpliceReference::oneMs);snap.addItem("10 ms",SpliceReference::tenMs);snap.addItem(tr("free"),SpliceReference::off);
        snap.setSelectedId(currentMode?currentMode:int(SpliceReference::automatic),juce::dontSendNotification);snap.setTooltip(tr("snapHelp"));
    }
    void visibilityChanged()override{if(isVisible()){startTimerHz(30);if(document!=model.documentIdentity()||revision!=model.revisionNumber())refresh();}else{stopTimer();stopLoop(false);action=none;}}
    double leftTime()const{return offset;}
    std::optional<juce::Range<double>> loopRange()const
    {
        if(looping&&loopEnd>loopStart)return juce::Range<double>(loopStart,loopEnd);
        return {};
    }
    bool followingBlocked()const{return action!=none||horizontal.isMouseButtonDown()||isMouseButtonDown(true);}
    void followPlayback(double t)
    {
        const auto width=body.getWidth();if(width<=0||followingBlocked())return;
        const auto span=width/pps,margin=std::min(56.,width*.12)/pps;
        if(looping&&loopEnd>loopStart&&loopEnd-loopStart<=span-2*margin)
        {
            if(loopStart>=offset&&loopEnd<=offset+span-margin)return;
            offset=std::max(0.,loopStart-margin);
        }
        else
        {
            if(t>=offset&&t<=offset+span-margin)return;
            offset=std::max(0.,t-span*.25);
        }
        endTime=std::max(endTime,offset+span);updateScroll();
    }
    juce::String selectedId()const{return current()&&editable&&!selected.startsWith("view-only:")?selected:juce::String{};}
    std::vector<juce::String> selectedNotes()const
    {
        auto list=ids();std::erase_if(list,[](const auto& id){return id.startsWith("view-only:");});
        if(auto it=std::find(list.begin(),list.end(),selected);it!=list.end())std::rotate(list.begin(),it,list.end());
        return list;
    }
    void selectFromTuning(const std::vector<juce::String>& list)
    {
        selection.clear();const std::unordered_set<juce::String> wanted(list.begin(),list.end());
        for(const auto& b:blocks)if(wanted.contains(b.note))selection.insert(b.note);
        if(!selection.contains(selected))choose(selection.empty()?juce::String{}:*std::find_if(list.begin(),list.end(),[&](const auto& id){return selection.contains(id);}),true);
        updateAlignment();
        repaint();
    }
    void lookAndFeelChanged()override
    {
        for(auto* field:{&inMs,&outMs}){field->setColour(juce::Label::backgroundColourId,Palette::panelRaised);field->setColour(juce::Label::textColourId,Palette::contrastingText(Palette::panelRaised));field->setColour(juce::Label::outlineColourId,Palette::border);}
        snap.setColour(juce::ComboBox::backgroundColourId,Palette::button);
        snap.setColour(juce::ComboBox::textColourId,Palette::contrastingText(Palette::button));
        snap.setColour(juce::ComboBox::arrowColourId,Palette::contrastingText(Palette::button));
        for(auto* level:{&gain,&clipLevel}){
            level->setColour(juce::Slider::textBoxTextColourId,Palette::contrastingText(Palette::panelRaised));
            level->setColour(juce::Slider::textBoxBackgroundColourId,Palette::panelRaised);
            level->setColour(juce::Slider::trackColourId,Palette::accent);level->setColour(juce::Slider::thumbColourId,Palette::noteEdge);
        }
        horizontal.setColour(juce::ScrollBar::thumbColourId,Palette::scrollThumb);repaint();
    }
    void showTrack(juce::String id,double start,juce::String focus={})
    {
        if(track!=id){selected.clear();selection.clear();waves.clear();stopLoop(false);}track=id;offset=std::max(0.,start);refresh();
        if(focus.isNotEmpty())choose(focus);
        if(const auto* b=current();b&&(px(b->start+b->length)<head||px(b->start)>getWidth()))offset=std::max(0.,b->start-.25);
        updateScroll();
    }
    void refresh()
    {
        const bool hadScore=!reference.guides.empty();
        displayCurves.clear();
        const auto data=model.snapshot();const bool reopened=document!=model.documentIdentity();
        if(reopened){waves.clear();selected.clear();selection.clear();message.clear();stopLoop();}
        revision=model.revisionNumber();document=model.documentIdentity();action=none;lanes.clear();blocks.clear();endTime=std::max(8.,data.durationSeconds()+3.);editable=false;
        reference.guides.clear();reference.ends.clear();
        std::unordered_set<juce::String> transitions,connected;
        std::unordered_map<juce::String,const NativeVirtualGroup*> groups;
        for(const auto& group:data.nativeVirtualGroups)
        {
            for(const auto& id:group.orderedNoteIds)groups.emplace(id,&group);
            const auto mark=[&](const auto& pair){transitions.insert(pair.frontNoteId);transitions.insert(pair.backNoteId);};
            if(group.splitTransition)mark(*group.splitTransition);
            for(const auto& pair:group.extraSplitTransitions)mark(pair);
        }
        for(const auto& a:data.logicalTransitions){transitions.insert(a.evidence.frontNoteId);transitions.insert(a.evidence.backNoteId);}
        for(const auto& group:data.nativeVirtualGroups)connected.insert(group.orderedNoteIds.begin(),group.orderedNoteIds.end());
        for(const auto& edge:data.nativeConnections){connected.insert(edge.leftNoteId);connected.insert(edge.rightNoteId);}
        for(const auto& t:data.tracks)if(t.id==track)
        {
            editable=trackShowsAllNativeRegions(t);
            monitorsLevel=editable&&t.normalizeVolume;levelRevision=nativeLevelRevision();
            const auto automatic=vocal::automatic(t,std::set<juce::String>(connected.begin(),connected.end()));
            reference.reload(data,t);
            if(!reference.ends.empty())endTime=std::max(endTime,reference.ends.back()+3.);
            lanes=t.spliceLanes.empty()?defaultSpliceLanes:t.spliceLanes;
            for(const auto& c:t.clips)
            {
                const auto collect=[&](const ClipData& src){
                const auto clock=nativeClipClock(src);
                auto emit=[&](const NoteData& n,bool synthetic){
                Block b;b.note=n.id;b.clip=c.id;b.lane=std::clamp(c.spliceLane,0,int(lanes.size())-1);b.label=n.label.isNotEmpty()?n.label:src.sourceFile.getFileNameWithoutExtension();b.file=src.sourceFile;
                b.start=src.startSeconds+n.startSeconds;b.length=n.durationSeconds;if(!(b.length>0))return;
                b.raw=isRawSpliceClip(t,c);b.storedLane=b.lane;
                b.transition=transitions.contains(n.id)||n.pronunciationKind==PronunciationKind::transition||n.nativeRole==NativeSegmentRole::transition||n.nativeTransition.has_value();
                if(!c.spliceLaneAssigned&&!c.spliceImported&&c.spliceLane==0&&!b.raw)
                {
                    const bool breath=t.accompaniment||n.pronunciationKind==PronunciationKind::breath||n.nativeRole==NativeSegmentRole::breath||n.label.trim().equalsIgnoreCase("br");
                    const auto target=b.transition?SpliceKind::transition:breath?SpliceKind::raw:SpliceKind::normal;
                    const auto at=std::find(lanes.begin(),lanes.end(),target);if(at!=lanes.end())b.lane=int(at-lanes.begin());
                }
                b.shared=c.notes.size()>1||c.nativeAudioLinked||connected.contains(n.id)||n.connectedToPrevious||n.connectedToNext;
                b.midi=n.midiNote;
                b.pitchable=editable&&!trackIsSpeech(t)&&!synthetic&&!b.raw&&!n.nativeUnpitched&&n.pronunciationKind==PronunciationKind::normal
                    &&lanes[b.lane]==SpliceKind::normal&&!n.nativeTransition&&!transitions.contains(n.id)&&!n.melodyneConsonantCandidate
                    &&n.nativeRole!=NativeSegmentRole::transition&&n.nativeRole!=NativeSegmentRole::breath&&n.nativeRole!=NativeSegmentRole::noise
                    &&n.nativeRole!=NativeSegmentRole::silence&&!backend::isRestLyric(n.label);
                b.softLeft=n.connectedToPrevious;b.softRight=n.connectedToNext;
                b.hardLeft=!b.softLeft&&n.originallySoftPreviousNoteId.isNotEmpty();
                b.hardRight=!b.softRight&&n.originallySoftNextNoteId.isNotEmpty();
                if(const auto at=groups.find(n.id);at!=groups.end()){b.group=at->second->id;b.groupOn=at->second->enabled;}
                b.independent=!synthetic&&!b.shared&&c.parts.empty()&&c.notes.size()==1&&std::abs(n.startSeconds)<1.e-8&&std::abs(c.durationSeconds-n.durationSeconds)<1.e-8&&!n.nativeScoreMaterialAligned;
                b.continuous=src.notes.size()>1;
                b.in=b.independent?c.fadeInSeconds:n.spliceFadeIn;b.out=b.independent?c.fadeOutSeconds:n.spliceFadeOut;
                b.storedIn=b.in;b.storedOut=b.out;b.gain=n.gain;b.clipGain=src.gain;
                const auto visual=nativeNoteVisualSpan(n,src,&clock);
                if(editable&&!synthetic){
                    b.normalization=monitorsLevel?nativeLevelGain(src,false):1.f;
                    if(auto it=automatic.find(n.id);it!=automatic.end()){
                        if(it->second.in>0)b.in=it->second.in;
                        if(it->second.out>0)b.out=it->second.out;
                    }
                }
                b.marked=!synthetic&&(n.nativeScoreMaterialAligned||n.materialRegionId.isNotEmpty()||n.utauPreutteranceOverrideEnabled||std::abs(n.utauPreutteranceSeconds)>1.e-9||n.nativePronunciationEdges||(!n.nativeSegments.empty()&&b.file!=juce::File{}));
                b.prefix=std::max(0.,b.start-visual.from);b.suffix=std::max(0.,visual.to-b.start-b.length);b.p=visual.p-b.start;
                if(b.transition)b.p=0.; // the V/C middle is not an alignment point
                const auto lo=n.startSeconds-b.prefix,hi=n.startSeconds+b.length+b.suffix;
                const auto vowel=splice::vowelBody(src,n,n.startSeconds,clock);
                if(!vowel.isEmpty())b.vowel={vowel.getStart()-n.startSeconds,vowel.getEnd()-n.startSeconds};
                b.source=std::max(0.,src.sourceOffsetSeconds+nativeSourceTimeAt(clock,lo));b.span=src.sourceOffsetSeconds+nativeSourceTimeAt(clock,hi)-b.source;
                b.map.push_back({0,b.source});
                for(const auto& point:clock)if(point.targetSeconds>lo&&point.targetSeconds<hi)b.map.push_back({(point.targetSeconds-lo)/(hi-lo),src.sourceOffsetSeconds+point.sourceSeconds});
                if(!vowel.isEmpty())for(auto t:{vowel.getStart(),vowel.getEnd()})if(t>lo&&t<hi)
                {
                    const auto fraction=(t-lo)/(hi-lo);
                    const auto where=std::lower_bound(b.map.begin(),b.map.end(),fraction,[](const auto& p,double f){return p.targetSeconds<f;});
                    if(where==b.map.end()||std::abs(where->targetSeconds-fraction)>1.e-9)b.map.insert(where,{fraction,src.sourceOffsetSeconds+nativeSourceTimeAt(clock,t)});
                }
                b.map.push_back({1,b.source+b.span});
                endTime=std::max(endTime,b.start+b.length+3);blocks.push_back(std::move(b));
                };
                for(const auto& n:src.notes)emit(n,false);
                if(src.notes.empty()&&src.sourceFile!=juce::File{}){NoteData n;n.id="view-only:"+src.id;n.label=src.sourceFile.getFileNameWithoutExtension();n.startSeconds=src.audioStartSeconds;n.durationSeconds=src.audioLength();emit(n,true);}
                };
                if(c.parts.empty())collect(c);else for(const auto& part:expandedClipParts(c))collect(part);
            }
        }
        std::stable_sort(blocks.begin(),blocks.end(),[](const auto& a,const auto& b){return a.start<b.start;});
        std::array<std::array<Block*,2>,3> active{};
        for(auto& b:blocks){auto& pair=active[b.lane];for(auto& prev:pair)if(prev&&prev->start+prev->length+prev->suffix<=b.start-b.prefix+1.e-9)prev=nullptr;
            b.level=pair[0]?1:0;if(auto* other=pair[1-b.level])b.stacked=other->stacked=true;pair[b.level]=&b;}
        activeLane=std::clamp(activeLane,0,std::max(0,int(lanes.size())-1));
        if(reopened&&!blocks.empty()&&px(blocks.front().start)>getWidth())offset=std::max(0.,blocks.front().start-.25);
        if(blocks.empty()&&!reference.guides.empty()&&(px(reference.guides.front().start)>getWidth()||px(reference.ends.back())<head))offset=std::max(0.,reference.guides.front().start-.25);
        if(hadScore!=(!reference.guides.empty()))resized();
        if(!current())selected.clear();
        if(!selection.empty())
        {
            std::unordered_set<juce::String> live;
            for(const auto& b:blocks)live.insert(b.note);
            std::erase_if(selection,[&](const auto& id){return !live.contains(id);});
        }
        refreshSnapOptions();alignPitch.setButtonText(tr("alignPitch"));
        lookAndFeelChanged();setMode(mode);add.setButtonText(tr("add"));add.setEnabled(editable&&lanes.size()<3);remove.setButtonText(tr("delete"));cut.setButtonText(tr("cut"));loop.setButtonText(tr("loop"));choose(selected,true);updateScroll();
    }
    void resized()override
    {
        auto area=getLocalBounds();auto bar=area.removeFromTop(40).reduced(5,5);
        more.setBounds(bar.removeFromRight(32));less.setBounds(bar.removeFromRight(32));snap.setBounds(bar.removeFromRight(getWidth()<780?112:158).reduced(4,0));
        presets.setBounds(bar.removeFromRight(std::min(116,bar.getWidth()/3)).reduced(2,0));
        const int maxButton=bar.getWidth()/5;
        for(auto item:{std::pair{&add,112},{&cut,90},{&remove,64},{&loop,106},{&alignPitch,132}})item.first->setBounds(bar.removeFromLeft(std::min(item.second,maxButton)).reduced(2,0));
        area.removeFromTop(reference.guides.empty()?31:52);auto footer=area.removeFromBottom(61).reduced(9,14);
        auto levels=footer.removeFromRight(std::min(212,getWidth()/3)).expanded(0,11);
        gain.setBounds(levels.removeFromTop(27));clipLevel.setBounds(levels.removeFromBottom(27));
        footer.removeFromRight(75);plus.setBounds(footer.removeFromRight(63));minus.setBounds(footer.removeFromRight(63));
        for(auto* field:{&outMs,&inMs}){field->setVisible(getWidth()>810);if(field->isVisible()){footer.removeFromRight(12);field->setBounds(footer.removeFromRight(65).reduced(0,3));footer.removeFromRight(80);}}
        horizontal.setBounds(area.removeFromBottom(14).withTrimmedLeft(head));body=area.withTrimmedLeft(head);updateScroll();
    }
    void paint(juce::Graphics& g)override
    {
        g.fillAll(Palette::graphBackground);g.setColour(Palette::panel);g.fillRect(0,0,getWidth(),70);g.fillRect(0,getHeight()-61,getWidth(),61);
        g.setColour(Palette::contrastingText(Palette::panel));g.setFont(ui::Metrics::title);g.drawText(tr("lanes")+"  "+juce::String(int(lanes.size()))+" / 3",10,39,head-12,30,juce::Justification::centredLeft);
        if(lanes.empty()){g.drawText(tr("choose"),getLocalBounds(),juce::Justification::centred);return;}
        if(!reference.guides.empty())
        {
            g.setColour(Palette::panelRaised);g.fillRect(0,71,head,21);g.setColour(Palette::contrastingText(Palette::panelRaised));
            g.setFont(ui::Metrics::body);g.drawText(tr("score"),10,71,head-12,21,juce::Justification::centredLeft);
        }
        for(int i=0;i<int(lanes.size());++i)
        {
            auto r=row(i);const auto bg=i==activeLane?Palette::panelRaised.overlaidWith(Palette::selection.withAlpha(.14f)):Palette::panel;
            g.setColour(bg);g.fillRect(r.withWidth(head));g.setColour(ink(i));g.fillRect(r.withWidth(4));
            g.setColour(Palette::contrastingText(bg));g.setFont(ui::Metrics::title);
            g.drawFittedText(juce::String(i+1)+"  "+kind(lanes[i]),r.withWidth(head-16).reduced(10,2),juce::Justification::centredLeft,2);
            if(editable){const auto cy=float(r.getCentreY());g.drawLine(120,cy-2,125,cy+3,1.5f);g.drawLine(125,cy+3,130,cy-2,1.5f);}
            g.setColour(Palette::border);g.drawHorizontalLine(r.getY(),0,float(getWidth()));
        }
        g.setColour(Palette::contrastingText(Palette::panel));g.setFont(ui::Metrics::body);
        for(auto* level:{&gain,&clipLevel})g.drawFittedText(strings.text(level==&gain?"param.volume":"clip.gain"),level->getX()-73,level->getY(),70,level->getHeight(),juce::Justification::centred,1);
        auto detail=message;if(detail.isEmpty()){const Block* b=editsBlock()?&ghost:current();detail=b?b->label+"     "+juce::String(b->start,3)+" s  —  "+juce::String(b->start+b->length,3)+" s     "+juce::String(b->length*1000,1)+" ms     "+tr("fade")+"  "+juce::String(b->in*1000,0)+" / "+juce::String(b->out*1000,0)+" ms":tr("hint");}
        if(selection.size()>1&&message.isEmpty())detail=juce::String(int(selection.size()))+"  ·  "+tr("connectHint");
        else if(message.isEmpty()&&current()&&current()->pitchable&&!reference.guides.empty())
        {
            const auto& b=action==move||action==left||action==right?ghost:*current();
            if(const auto* guide=reference.pitchAt(b.anchor()))detail+="     "+juce::MidiMessage::getMidiNoteName(juce::roundToInt(b.midi),true,true,4)+juce::String::fromUTF8(" → ")+guide->name;
        }
        if(message.isEmpty()&&selection.size()<=1)if(const auto* b=current()){
            if(monitorsLevel)detail+="   N "+juce::String(juce::Decibels::gainToDecibels(b->normalization),1)+" dB";
        }
        if(inMs.isVisible())for(auto* field:{&inMs,&outMs})g.drawFittedText(tr(field==&inMs?"inMs":"outMs"),field->getX()-80,field->getY(),76,field->getHeight(),juce::Justification::centredRight,1);
        g.drawFittedText(detail,12,getHeight()-58,std::max(1,(inMs.isVisible()?inMs.getX()-80:minus.getX())-22),52,juce::Justification::centredLeft,2);
        g.reduceClipRegion(head,40,body.getWidth(),body.getBottom()-40);double step=.01;while(step*pps<70)step*=10;if(step*pps>=350)step/=5;else if(step*pps>=140)step/=2;
        drawTimeGrid(g);
        for(auto i=int(std::floor(offset/step));px(i*step)<getWidth();++i){float x=px(i*step);g.setColour(Palette::border);g.drawVerticalLine(int(x),63,70);g.setColour(Palette::contrastingText(Palette::panel,true));g.drawText(juce::String(i*step,2)+" s",int(x)+4,40,85,28,juce::Justification::centredLeft);}
        const bool relocating=action==move&&(groupDrag||ghost.lane!=before.lane);
        for(const auto& b:blocks)if(b.note!=selected)
        {
            if(relocating){drawBlock(g,draggedPreview(b));continue;}
            if((action==move||action==left||action==right)&&before.continuous&&b.clip==before.clip&&b.file==before.file
                &&!(b.start<before.start?before.hardLeft:before.hardRight))
                drawBlock(g,linkedPreview(b));
            else drawBlock(g,b);
        }
        if(auto* b=current())drawBlock(g,editsBlock()?ghost:*b);
        if(action==marquee){const juce::Rectangle<float> area(marqueeFrom,marqueeTo);g.setColour(Palette::selection.withAlpha(.18f));g.fillRect(area);g.setColour(Palette::selection);g.drawRect(area,1.f);}
        drawReference(g);
        if(action==boundary){g.setColour(Palette::selection);g.drawVerticalLine(int(px(seamPreview)),70,float(body.getBottom()));}
        if(dropLane>=0&&dropLane<int(lanes.size())){g.setColour(ink(dropLane).withAlpha(.18f));g.fillRect(row(dropLane));g.setColour(ink(dropLane));g.drawVerticalLine(int(px(dropTime)),float(row(dropLane).getY()),float(row(dropLane).getBottom()));}
        g.setColour(Palette::playhead);g.drawVerticalLine(int(px(audio.position())),40,float(body.getBottom()));
    }
    void mouseDown(const juce::MouseEvent& e)override
    {
        // Selection can change the viewport. Keep the click position and edit time independent.
        const auto popupPoint=e.mods.isPopupMenu()?e.getScreenPosition():juce::Point<int>{};
        const auto at=seconds(e.x);
        grabKeyboardFocus();stopLoop(false);message.clear();action=none;const int i=laneAt(e.y);
        if(e.mods.isMiddleButtonDown()){action=pan;downOffset=offset;return;}
        if(e.x<head){if(i>=0)laneMenu(i);return;}
        if(i<0){if(e.y>=40&&e.y<71)audio.setPosition(seconds(e.x));else if(e.y>=71&&e.y<body.getY()){
            auto it=reference.lower(seconds(e.x)+.5/pps);if(it!=reference.guides.begin())audio.setPosition(std::prev(it)->start);
        }return;}activeLane=i;
        if(mode==separate&&editable&&!e.mods.isPopupMenu()&&seamAt(e.position)){action=boundary;return;}
        // Match the z-order: selected handles are painted last. Give the
        // nearest physical edge priority over a neighbour's overlapping P lead.
        const Block* hit=nullptr;float best=-1.f;
        for(const auto& b:blocks)
        {
            const auto r=bounds(b);if(!r.expanded(3.f,0.f).contains(e.position))continue;
            const auto x=e.position.x;const auto dist=std::min(std::abs(r.getX()-x),std::abs(r.getRight()-x));
            const bool onFade=selection.contains(b.note)&&std::abs(e.position.y-r.getY()-std::min(34.f,r.getHeight()*.32f))<9
                &&std::min(std::abs(x-r.getX()-float(b.in*pps)),std::abs(x-r.getRight()+float(b.out*pps)))<9;
            const auto rank=onFade?100.f:dist<7.f&&mode==pointer?40.f-dist+(b.note==selected?8.f:0.f):r.contains(e.position)?(b.note==selected?20.f:10.f):-1.f;
            if(rank>best){best=rank;hit=&b;}
        }
        if(const auto* it=hit)
        {
            const bool multi=e.mods.isCtrlDown()||e.mods.isCommandDown()||e.mods.isShiftDown()||tabHeld();
            groupDrag=!multi&&!e.mods.isPopupMenu()&&mode==pointer&&selection.size()>1&&selection.contains(it->note);
            if(multi&&selection.contains(it->note)&&!e.mods.isPopupMenu()){selection.erase(it->note);choose(selection.empty()?juce::String{}:*selection.begin(),true);return;}
            choose(it->note,multi||groupDrag||(e.mods.isPopupMenu()&&selection.contains(it->note)));before=ghost=*it;const auto r=bounds(*it);
            if(!editable||it->note.startsWith("view-only:")){report(tr("readOnly"));return;}
            if(e.mods.isPopupMenu()){contextMenu(at,popupPoint);return;}
            if(mode!=pointer||multi)return;
            const bool raw=it->raw;
            const float dxIn=e.position.x-r.getX()-float(it->in*pps),dxOut=e.position.x-r.getRight()+float(it->out*pps);
            const bool nearFade=std::abs(e.position.y-r.getY()-std::min(34.f,r.getHeight()*.32f))<9;
            if(nearFade&&std::min(std::abs(dxIn),std::abs(dxOut))<9)
                action=(std::abs(dxIn-dxOut)<1.f?dxIn<=0:std::abs(dxIn)<std::abs(dxOut))?fadeIn:fadeOut;
            else if(!raw&&e.position.x-r.getX()<std::min(8.f,r.getWidth()/3))action=left;
            else if(!raw&&r.getRight()-e.position.x<std::min(8.f,r.getWidth()/3))action=right;
            else action=move;
            if(action!=move)groupDrag=false;
            draggingClips.clear();
            if(groupDrag)for(const auto& b:blocks)if(selection.contains(b.note))draggingClips.insert(b.clip);
            return;
        }
        if(e.mods.isPopupMenu()){
            if(!editable||!canPasteAudioNotes||!canPasteAudioNotes())return;
            juce::PopupMenu menu;menu.addItem(20,strings.text("edit.pasteAudioNotes"));
            juce::Component::SafePointer<SpliceEditor> self(this);
            menu.showMenuAsync(popupAt(popupPoint),
                [self,at,rev=revision,doc=document,owner=track](int result){
                    if(result&&self&&self->isVisible()&&self->document==doc&&self->revision==rev&&self->track==owner
                        &&self->ready()&&self->onPasteAudioNotes)self->onPasteAudioNotes(at);
                });return;
        }
        marqueeAdds=e.mods.isCtrlDown()||e.mods.isCommandDown()||e.mods.isShiftDown()||tabHeld();
        if(!marqueeAdds)choose({});
        action=marquee;marqueeFrom=marqueeTo=e.position;
        audio.setPosition(seconds(e.x));repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent& e)override
    {
        if(mode==pointer||e.mods.isPopupMenu()||!editable||e.x<head||laneAt(e.y)<0)return;
        action=none;
        if(seamAt(e.position)){
            const auto focus=seamRight;selection={seamLeft,seamRight};choose(seamLeft,true);execute(mode==separate?3:4,seamTime);
            if(mode==separationType)choose(focus);
            return;
        }
        if(mode==separate&&current()&&bounds(*current()).contains(e.position))separateAt(seconds(e.x));
    }
    void mouseDrag(const juce::MouseEvent& e)override
    {
        if(action==none||e.getDistanceFromDragStart()<3)return;
        const auto d=e.getDistanceFromDragStartX()/pps;
        if(action==boundary){seamPreview=seamTime+dragDelta(seamTime,d,e.mods.isAltDown(),true);repaint();return;}
        if(action==pan){offset=downOffset-d;updateScroll();return;}
        if(action==marquee){marqueeTo=e.position;repaint();return;}
        ghost=before;const auto anchor=action==right?before.start+before.length:before.anchor();
        const auto dx=dragDelta(anchor,d,e.mods.isAltDown(),action==left||action==right,action==right);
        if(action==move)
        {
            ghost.start=std::max(before.prefix,before.start+dx);ghost.lane=laneAt(e.y)>=0 ? laneAt(e.y) : before.lane;
            if(groupDrag)
            {
                double first=before.start-before.prefix;for(const auto& b:blocks)if(selection.contains(b.note))first=std::min(first,b.start-b.prefix);
                ghost.start=before.start+std::max(dx,-first);repaint();return;
            }
            // Changing lanes takes the whole clip along and keeps its timing;
            // only an independent sample can do both in one gesture.
            if(ghost.lane!=before.lane&&!before.independent){ghost.start=before.start;repaint();return;}
        }
        if(action==left){ghost.start=std::clamp(before.start+dx,0.,before.start+before.length-std::min(.01,before.length));ghost.length=before.start+before.length-ghost.start;}
        if(action==right)ghost.length=std::max(.01,before.length+dx);
        if(action==fadeIn)ghost.in=std::clamp(before.in+d,0.,before.support());
        if(action==fadeOut)ghost.out=std::clamp(before.out-d,0.,before.support());
        if(before.continuous&&(action==move||action==left||action==right))
        {
            const double end=before.start+before.length;
            for(const auto& b:blocks)if(b.clip==before.clip&&b.file==before.file&&b.note!=before.note)
            {
                if(!before.hardLeft&&action!=right&&std::abs(b.start+b.length-before.start)<1.e-7)
                {ghost.start=std::max(ghost.start,b.start+std::min(.01,b.length));if(action==left)ghost.length=end-ghost.start;}
                if(!before.hardRight&&action!=left&&std::abs(b.start-end)<1.e-7)
                {const auto limit=b.start+b.length-std::min(.01,b.length);if(action==move)ghost.start=std::min(ghost.start,limit-ghost.length);else ghost.length=std::min(ghost.length,limit-ghost.start);}
            }
        }
        ghost.p=before.p;
        if((action==left||action==right)&&before.marked&&!before.continuous&&!before.vowel.isEmpty())
        {
            const double a=before.vowel.getStart(),z=before.vowel.getEnd();
            const double delta=std::max(.001-(z-a),ghost.length-before.length);
            ghost.length=before.length+delta;if(action==left)ghost.start=before.start-delta;
            ghost.vowel={a,z+delta};
            for(auto& point:ghost.map){const auto time=point.targetSeconds*before.support()-before.prefix;
                point.targetSeconds=(splice::warpVowel(time,a,z,delta)+before.prefix)/ghost.support();}
        }
        repaint();
    }
    void mouseUp(const juce::MouseEvent& e)override
    {
        const auto op=action;const bool grouped=std::exchange(groupDrag,false),dragged=e.getDistanceFromDragStart()>=3;
        if(op==marquee)
        {
            action=none;
            if(dragged)
            {
                const juce::Rectangle<float> area(marqueeFrom,marqueeTo);
                if(!marqueeAdds)selection.clear();juce::String focus=marqueeAdds?selected:juce::String{};
                for(const auto& b:blocks)if(editable&&!b.note.startsWith("view-only:")&&bounds(b).intersects(area)){selection.insert(b.note);if(focus.isEmpty())focus=b.note;}
                choose(focus,true);
            }
            repaint();return;
        }
        if(op==move&&grouped&&!dragged){action=none;choose(before.note);return;}
        if(op==move&&dragged&&(grouped||ghost.lane!=before.lane))
        {
            action=none;const auto lane=ghost.lane!=before.lane?std::optional<int>(ghost.lane):std::nullopt;
            moveNotes(grouped?ids():std::vector<juce::String>{before.note},ghost.start-before.start,lane);repaint();return;
        }
        action=none;if(op!=none&&op!=pan&&e.getDistanceFromDragStart()>=3){if(op==boundary){if(ready()){juce::String err;model.moveNativeSeparations(seamLeft,seamRight,seamPreview-seamTime,ids(),err);report(err);model.dispatchPendingMessages();}}else apply(ghost);}repaint();}
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& w)override{if(e.mods.isCtrlDown())zoom(std::exp(w.deltaY*1.5),e.x);else{offset-=(w.deltaX+w.deltaY)*450/pps;updateScroll();}}
    bool keyPressed(const juce::KeyPress& k)override
    {
        if(k==juce::KeyPress::F6Key){if(editable)setMode(mode==separate?separationType:separate);return true;}
        if(k==juce::KeyPress::F1Key){setMode(pointer);return true;}
        if(k.isKeyCode(juce::KeyPress::tabKey))return true; // held: clicks extend the selection
        if(k.isKeyCode('S')&&!k.getModifiers().isAnyModifierKeyDown()){if(editable&&current()&&!current()->raw)separateAt(audio.position());return true;}
        if(k==juce::KeyPress::escapeKey){setMode(pointer);stopLoop();repaint();return true;}
        if(k.isKeyCode(juce::KeyPress::deleteKey)||k.isKeyCode(juce::KeyPress::backspaceKey)){deleteSelection();return true;}
        if(k.isKeyCode(juce::KeyPress::leftKey)||k.isKeyCode(juce::KeyPress::rightKey))
        {
            const double d=k.isKeyCode(juce::KeyPress::leftKey)?-.001:.001;
            if(k.getModifiers().isShiftDown())adjustEdge(true,d);else if(k.getModifiers().isAltDown())adjustEdge(false,d);else adjust(d);
            return true;
        }
        return false;
    }
    bool isInterestedInFileDrag(const juce::StringArray& files)override{for(auto& path:files)if(juce::File(path).hasFileExtension("wav;flac;mp3;ogg;aif;aiff"))return true;return false;}
    void fileDragMove(const juce::StringArray&,int x,int y)override{dropLane=laneAt(y);dropTime=dropPosition(x);repaint();}
    void fileDragExit(const juce::StringArray&)override{dropLane=-1;repaint();}
    void filesDropped(const juce::StringArray& files,int x,int y)override
    {
        dropLane=-1;const int i=laneAt(y);if(i<0||!ready())return;double at=dropPosition(x);std::vector<ClipData> clips;
        for(auto& path:files){juce::File f(path);const auto length=audio.probeDuration(f);if(!length||*length<.01){report(tr("badFile"));return;}
            ClipData clip;clip.id="splice-"+juce::Uuid().toString();clip.startSeconds=at;clip.durationSeconds=clip.sourceDurationSeconds=*length;clip.sourceFile=f;clip.spliceLane=i;clip.sourceTimeMap={{0,0},{*length,*length}};
            NoteData n;n.id="sample-"+juce::Uuid().toString();n.label=f.getFileNameWithoutExtension();n.durationSeconds=*length;n.midiNote=n.sourceMidiCenter=60;n.nativeUnpitched=lanes[i]==SpliceKind::raw;clip.notes.push_back(n);clips.push_back(std::move(clip));at+=*length;}
        if(clips.empty())return;const auto id=clips.front().notes.front().id;juce::String e;
        if(model.insertSpliceClips(track,std::move(clips),e)){selected=id;selection={id};activeLane=i;report({});model.dispatchPendingMessages();}else report(e);
    }
};
}
