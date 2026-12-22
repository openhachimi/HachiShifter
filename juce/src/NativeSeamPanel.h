#pragma once
#include "AudioEngine.h"
#include "I18n.h"
#include "MldVariantPicker.h"
#include "Theme.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <charconv>
#include <set>

namespace hachi
{
// Each render runs the same headless probe as the command line. The worker
// owns a private snapshot and the child process, never the open document.
class NativeSeamPanel final : public juce::Component, private juce::Timer
{
    friend class MainComponent;
    using String=juce::String;
    using File=juce::File;
    struct Run
    {
        const File folder=File::getSpecialLocation(File::tempDirectory).getChildFile("HachiSeam-"+juce::Uuid().toString());
        std::atomic<bool> cancel{false},done{false};
        String error;
        juce::var report;
        std::uint64_t revision=0;
        ~Run(){if(folder.exists()&&folder.getParentDirectory()==File::getSpecialLocation(File::tempDirectory)
                        &&folder.getFileName().startsWith("HachiSeam-"))folder.deleteRecursively();}
        void execute(ProjectData data,juce::StringArray args)
        {
            const auto input=folder.getChildFile("snapshot.hjpx");
            if(folder.createDirectory().failed()||!ProjectModel::saveRecoverySnapshot(std::move(data),input,{},error))
            {if(error.isEmpty())error="Could not write the diagnostic snapshot";return;}
            if(cancel)return;
            juce::ChildProcess process;
            if(!process.start(args,0)){error="Could not start the diagnostic renderer";return;}
            const auto limit=juce::Time::getMillisecondCounterHiRes()+210000.;
            while(process.isRunning())
            {
                if(cancel||juce::Time::getMillisecondCounterHiRes()>limit)
                {
                    process.kill();process.waitForProcessToFinish(2500);
                    if(!cancel)error="Diagnostic render timed out";
                    return;
                }
                juce::Thread::sleep(35);
            }
            input.deleteFile();
            const auto result=folder.getChildFile("report.json");
            if(process.getExitCode()==0&&result.existsAsFile())report=juce::JSON::parse(result);
            if(!report.isObject()||!folder.getChildFile("render.wav").existsAsFile())
            {
                error=folder.getChildFile("stages.txt").loadFileAsString().fromLastOccurrenceOf("FAILED: ",false,false).trim();
                if(error.isEmpty())error="No diagnostic audio was produced";
            }
        }
    };

    struct Choice {File file;int channel=-1;double offset=0;};
    ProjectModel& project;
    AudioEngine& engine;
    I18n& strings;
    const String trackId;
    String trackName;
    std::function<std::vector<String>()> selection;
    juce::Label track,fromLabel,toLabel,backendLabel,gridLabel,status,summary,joinTitle,audioTitle;
    juce::TextEditor fromBox,toBox;
    juce::ComboBox backend,grid,joins,clips;
    MldVariantPicker variant;
    juce::TextButton useSelection,run,play,stop,save;
    juce::ToggleButton phase,support,continuous,strict,vc;
    juce::Rectangle<int> graph;
    juce::AudioBuffer<float> pcm;
    juce::AudioTransportSource transport;
    juce::AudioSourcePlayer player;
    std::unique_ptr<juce::MemoryAudioSource> source;
    bool attached=false;
    std::unique_ptr<juce::FileChooser> chooser;
    std::shared_ptr<Run> job,result;
    juce::ThreadPool pool{1};
    std::vector<Choice> choices;
    double startSeconds=0,endSeconds=1,audioOffset=0,audioRate=48000.;
    bool stale=false;
    String tr(const char* key) const {return strings.text(String("seam.")+key);}
    static double value(const juce::TextEditor& editor)
    {
        const auto s=editor.getText().trim().replaceCharacter(',','.').toStdString();
        double v=0;const auto r=std::from_chars(s.data(),s.data()+s.size(),v);
        return r.ec==std::errc{}&&r.ptr==s.data()+s.size()&&std::isfinite(v)?v:-1.;
    }
    static String seconds(double t){return String(t,4).trimCharactersAtEnd("0").trimCharactersAtEnd(".");}
    static String db(double amp){return amp<=1.e-6?String("-inf"):String(20.*std::log10(amp),1);}
    void message(String text,bool issue=false)
    {
        status.setText(text,juce::dontSendNotification);status.setTooltip(text);
        status.setColour(juce::Label::textColourId,issue?Palette::warning:Palette::textMuted);
    }
    bool usesMld() const {return backend.getSelectedId()==MldVariantPicker::modeItem;}
    bool usesMld5() const {return usesMld()&&variant.algorithm()==PitchAlgorithm::mld5;}
    String backendKey() const
    {
        if(usesMld())return pitchAlgorithmName(variant.algorithm());
        return backend.getSelectedId()==4?"world":"project";
    }
    void enableControls()
    {
        const bool idle=!job;
        variant.setVisible(usesMld());
        variant.setEnabled(idle&&usesMld());
        for(auto* c:std::initializer_list<juce::Component*>{&fromBox,&toBox,&useSelection,&backend})c->setEnabled(idle);
        for(auto* c:std::initializer_list<juce::Component*>{&phase,&support,&continuous,&strict,&vc,&grid})c->setEnabled(idle&&usesMld5());
        run.setButtonText(tr(idle?"run":"cancel"));
        play.setEnabled(idle&&pcm.getNumSamples()>0);
        stop.setEnabled(attached);
        save.setEnabled(idle&&result!=nullptr);
        joins.setEnabled(idle&&joins.getNumItems()>0);
        clips.setEnabled(idle&&clips.getNumItems()>0);
    }

public:
    NativeSeamPanel(ProjectModel& p,AudioEngine& a,I18n& i,const String& id,const std::vector<String>& ids,
                    std::function<std::vector<String>()> getSelection)
        :project(p),engine(a),strings(i),trackId(id),selection(std::move(getSelection))
    {
        for(auto* c:std::initializer_list<juce::Component*>{&track,&fromLabel,&toLabel,&backendLabel,&gridLabel,&status,
                &summary,&joinTitle,&audioTitle,&fromBox,&toBox,&backend,&variant,&grid,&joins,&clips,&useSelection,&run,
                &play,&stop,&save,&phase,&support,&continuous,&strict,&vc})addAndMakeVisible(c);
        auto label=[&](juce::Label& l,const char* key){l.setText(tr(key),juce::dontSendNotification);};
        label(fromLabel,"from");label(toLabel,"to");label(backendLabel,"engine");label(gridLabel,"grid");
        label(joinTitle,"join");label(audioTitle,"audio");
        track.setFont(juce::Font(18.f,juce::Font::bold));
        summary.setMinimumHorizontalScale(.86f);
        backend.addItem("MLD",MldVariantPicker::modeItem);backend.addItem("WORLD",4);
        backend.addItem(tr("project"),5);backend.setSelectedId(MldVariantPicker::modeItem,juce::dontSendNotification);
        variant.setLabels(strings);variant.setItem(MldVariantPicker::modeItem);
        grid.addItem(tr("project"),1);grid.addItem(tr("native"),2);grid.addItem("48 kHz",3);
        grid.setSelectedId(1,juce::dontSendNotification);
        for(auto* b:{&fromBox,&toBox})b->setInputRestrictions(16,"0123456789.,");
        useSelection.setButtonText(tr("range"));play.setButtonText(tr("play"));stop.setButtonText(tr("stop"));
        save.setButtonText(tr("save"));phase.setButtonText(tr("phase"));support.setButtonText(tr("support"));
        continuous.setButtonText(tr("continuous"));strict.setButtonText(tr("strict"));vc.setButtonText(tr("vc"));
        run.setColour(juce::TextButton::buttonColourId,Palette::primaryButton);
        run.onClick=[this]{if(job){job->cancel=true;run.setEnabled(false);}else begin();};
        useSelection.onClick=[this]{setRangeFromNotes(selection());};
        backend.onChange=[this]{enableControls();resized();repaint();};
        variant.onChange=[this]{enableControls();};
        joins.onChange=[this]{showJoin();};
        clips.onChange=[this]{loadChoice();};
        play.onClick=[this]{audition();};stop.onClick=[this]{stopPlayback();};
        save.onClick=[this]{saveFiles();};
        setSize(810,584);setRangeFromNotes(ids);enableControls();startTimerHz(20);
    }
    ~NativeSeamPanel() override
    {
        stopTimer();if(job)job->cancel=true;
        stopPlayback();pool.removeAllJobs(true,-1);
    }
    void setRangeFromNotes(const std::vector<String>& ids)
    {
        if(job)return;
        const auto data=project.snapshot();
        const auto t=std::find_if(data.tracks.begin(),data.tracks.end(),[&](const auto& v){return v.id==trackId;});
        if(t==data.tracks.end()){message(tr("missing"),true);return;}
        trackName=t->name;
        if(!result)track.setText(trackName,juce::dontSendNotification);
        const std::set<String> chosen(ids.begin(),ids.end());
        double first=1.e20,last=-1.,total=0.;
        for(const auto& c:t->clips)
        {
            total=std::max(total,c.startSeconds+c.durationSeconds);
            for(const auto& n:c.notes)if(chosen.contains(n.id))
            {
                first=std::min(first,c.startSeconds+n.startSeconds);
                last=std::max(last,c.startSeconds+n.startSeconds+n.durationSeconds);
            }
        }
        if(last<0){first=std::clamp(engine.position(),0.,total);last=first;first-=.7;last+=.7;}
        const auto begin=std::max(0.,first-.15);
        const auto end=std::min({begin+10.,last+.15,total});
        fromBox.setText(seconds(begin),false);toBox.setText(seconds(end),false);
        message(tr(last+.15>begin+10.?"limited":"hint"));
    }
    void resized() override
    {
        auto body=getLocalBounds().reduced(18,12);
        auto row=body.removeFromTop(32);useSelection.setBounds(row.removeFromRight(161));track.setBounds(row);
        body.removeFromTop(7);
        row=body.removeFromTop(22);auto fields=body.removeFromTop(31);
        const int col=std::max(100,(fields.getWidth()-129)/5);
        const auto field=[&](juce::Label& caption,juce::Component& c,int width){
            caption.setBounds(row.removeFromLeft(width));c.setBounds(fields.removeFromLeft(width).reduced(4,0));};
        field(fromLabel,fromBox,col);field(toLabel,toBox,col);field(backendLabel,backend,col*3/2);
        field(gridLabel,grid,col*3/2);run.setBounds(fields.reduced(3,0));
        if(usesMld())
        {
            body.removeFromTop(4);
            row=body.removeFromTop(30);
            row.removeFromLeft(backend.getX()-row.getX());
            variant.setBounds(row.removeFromLeft(335));
        }
        body.removeFromTop(7);row=body.removeFromTop(30);int width=row.getWidth()/5;
        for(auto* button:{&phase,&support,&continuous,&strict,&vc})button->setBounds(row.removeFromLeft(width));
        status.setBounds(body.removeFromTop(33));
        body.removeFromBottom(2);row=body.removeFromBottom(34);
        save.setBounds(row.removeFromRight(162));row.removeFromRight(12);
        play.setBounds(row.removeFromLeft(140));row.removeFromLeft(9);stop.setBounds(row.removeFromLeft(112));
        body.removeFromBottom(10);
        row=body.removeFromBottom(32);audioTitle.setBounds(row.removeFromLeft(100));clips.setBounds(row);
        body.removeFromBottom(9);summary.setBounds(body.removeFromBottom(55));
        row=body.removeFromBottom(31);joinTitle.setBounds(row.removeFromLeft(100));joins.setBounds(row);
        graph=body.reduced(3,10);
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::panel);g.setColour(Palette::graphBackground);g.fillRoundedRectangle(graph.toFloat(),6);
        if(pcm.getNumSamples()==0)
        {
            g.setColour(Palette::textMuted);g.drawFittedText(tr("empty"),graph.reduced(15),juce::Justification::centred,2);return;
        }
        auto area=graph.reduced(10,5);const auto ticks=area.removeFromBottom(22);
        const auto xAt=[&](double s){return area.getX()+float((s-startSeconds)/(endSeconds-startSeconds)*area.getWidth());};
        const auto mid=area.getCentreY();
        const int w=area.getWidth();
        g.setFont(13.f);
        for(int k=0;k<=5;++k)
        {
            const float xpos=float(area.getX()+w*k/5);
            g.setColour(Palette::grid);g.drawVerticalLine(int(xpos),float(area.getY()),float(area.getBottom()));
            g.setColour(Palette::textMuted);g.drawText(String(startSeconds+(endSeconds-startSeconds)*k/5.,3),
                int(xpos)-(k==0?0:k==5?64:32),ticks.getY(),64,22,k==0?juce::Justification::centredLeft:k==5?juce::Justification::centredRight:juce::Justification::centred);
        }
        g.saveState();g.reduceClipRegion(area);
        const auto bounds=joinRange();
        const float scale=area.getHeight()*.46f/std::max(.001f,pcm.getMagnitude(0,pcm.getNumSamples()));
        g.setColour(Palette::accentLight);
        for(int k=0;k<w;++k)
        {
            const auto first=(startSeconds-audioOffset+(endSeconds-startSeconds)*k/w)*audioRate;
            const auto left=std::max(0,int(std::floor(first)));
            const auto right=std::min(pcm.getNumSamples(),int(std::ceil(first+(endSeconds-startSeconds)*audioRate/w)));
            if(right<=left)continue;
            const auto peak=pcm.getMagnitude(left,right-left)*scale;
            g.drawVerticalLine(area.getX()+k,mid-peak,mid+std::max(1.f,peak));
        }
        if(bounds)
        {
            g.setColour(Palette::warning.withAlpha(.27f));
            const auto left=xAt(bounds->getStart());
            g.fillRect(left,float(area.getY()),std::max(2.f,xAt(bounds->getEnd())-left),float(area.getHeight()));
            g.setColour(Palette::warning);g.drawVerticalLine(int(left),float(area.getY()),float(area.getBottom()));
        }
        if(attached){g.setColour(Palette::playhead);g.drawVerticalLine(int(xAt(audioOffset+transport.getCurrentPosition())),float(area.getY()),float(area.getBottom()));}
        g.restoreState();
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        if(job||!graph.contains(event.getPosition())||!pcm.getNumSamples())return;
        const auto at=startSeconds+std::clamp(double(event.x-graph.getX()-10)/(graph.getWidth()-20),0.,1.)*(endSeconds-startSeconds);
        if(at>=audioOffset&&at<audioOffset+pcm.getNumSamples()/audioRate)audition(at-audioOffset);
    }
private:
    void begin()
    {
        const auto a=value(fromBox),b=value(toBox);
        if(a<0||b<=a||b-a>10.000000001||b>1.e8){message(tr("badRange"),true);return;}
        auto data=project.snapshot();
        std::erase_if(data.tracks,[&](const TrackData& t){return t.id!=trackId||!trackShowsAllNativeRegions(t)||t.referenceOnly;});
        if(data.tracks.empty()){message(tr("missing"),true);return;}
        auto& t=data.tracks.front();t.solo=true;t.muted=false;
        data.lastActiveTrackId=t.id;data.materialBrowserState.clear();
        stopPlayback();
        String flags="ui";
        if(usesMld5())
        {
            if(phase.getToggleState())flags+=",phase";
            if(support.getToggleState())flags+=",support";
            if(continuous.getToggleState())flags+=",continuous";
            if(strict.getToggleState())flags+=",strict";
            if(vc.getToggleState())flags+=",vc";
            if(grid.getSelectedId()==2)flags+=",native";
            if(grid.getSelectedId()==3)flags+=",legacy";
        }
        job=std::make_shared<Run>();job->revision=project.revisionNumber();
        juce::StringArray args{File::getSpecialLocation(File::currentExecutableFile).getFullPathName(),"--render-native-seam",
            job->folder.getChildFile("snapshot.hjpx").getFullPathName(),seconds(a),seconds(b),job->folder.getFullPathName(),"off",
            backendKey(),flags};
        pool.addJob([work=job,data=std::move(data),args]()mutable{
            try{work->execute(std::move(data),args);}catch(const std::exception& e){work->error=e.what();}
            catch(...){work->error="Diagnostic failed";}
            work->done.store(true,std::memory_order_release);
        });
        message(tr("working"));enableControls();
    }

    juce::var selectedJoin() const
    {
        if(!result)return {};
        const auto list=result->report.getProperty("overlaps",{});
        const int index=joins.getSelectedItemIndex();
        if(const auto* rows=list.getArray();rows&&index>=0&&index<rows->size())return (*rows)[index];
        return {};
    }
    std::optional<juce::Range<double>> joinRange() const
    {
        const auto row=selectedJoin();
        if(!row.isObject())return {};
        const double t=row["from"];
        return juce::Range<double>(t,t+double(row["samples"])/48000.);
    }
    void showJoin()
    {
        const auto row=selectedJoin();
        String text=tr("noJoin");
        if(row.isObject())
        {
            const int count=row["samples"];
            text=tr("duration")+" "+String(count/48.,2)+" ms";
            if(count==0)text+="    "+tr("jump")+" "+String(double(row["edgeJump"]),5);
            else if(row.hasProperty("correlation"))
                text+="    "+tr("corr")+" "+String(double(row["correlation"]),3)
                     +"    "+tr("sum")+" "+String(double(row["sumVsIncoherentDb"]),2)+" dB";
            else text+="    "+tr("weak");
            text+="\n"+tr("levels")+"  "+db(row["beforeJoinRms"])+" / "+db(row["afterJoinRms"])+" dBFS";
        }
        summary.setText(text,juce::dontSendNotification);summary.setTooltip(text);repaint();
    }
    void updateReport()
    {
        const auto& report=result->report;
        track.setText(trackName+"  ·  "+(usesMld()?variant.selectedText():backend.getText())
                      +"    "+seconds(report["rangeFrom"])+" – "+seconds(report["rangeTo"])+" s",juce::dontSendNotification);
        startSeconds=report["rangeFrom"];endSeconds=report["rangeTo"];
        joins.clear(juce::dontSendNotification);
        joins.setTextWhenNothingSelected(tr("noJoin"));
        if(const auto* pairs=report["overlaps"].getArray())
            for(const auto& row:*pairs)
            {
                const int id=joins.getNumItems()+1;
                joins.addItem(String(id)+"    "+seconds(row["from"])+" s    "+tr(bool(row["sameMediaPath"])?"same":"different"),id);
            }
        if(joins.getNumItems())joins.setSelectedId(1,juce::dontSendNotification);
        showJoin();
        clips.clear(juce::dontSendNotification);choices.clear();
        const auto add=[&](const String& caption,const String& wav,int channel,double at){
            choices.push_back({result->folder.getChildFile(wav),channel,at});
            clips.addItem(caption,int(choices.size()));
        };
        add(tr("mix"),"render.wav",-1,startSeconds);
        const bool trial=report.hasProperty("experimentalMix");
        if(trial)add(tr("trial"),"trial.wav",-1,startSeconds);
        if(const auto* rows=report["owners"].getArray())
        {
            int id=0;
            for(const auto& row:*rows)
            {
                String label;
                if(const auto* notes=row["notes"].getArray();notes&&!notes->isEmpty())label=notes->getFirst()["label"].toString();
                const auto name=String(++id)+"   "+label+"   "+seconds(row["from"])+" s   ";
                const auto at=startSeconds+double(row["tapStartSample"])/48000.;
                for(int ch:{0,1})add(name+tr(ch?"post":"pre")+"   "+File(row["source"].toString()).getFileName(),
                                     row["tap"].toString(),ch,at);
            }
        }
        clips.setSelectedId(1,juce::dontSendNotification);
        message(tr(!trial&&(phase.getToggleState()||support.getToggleState())&&usesMld5()?"noTrial":"ready"));
        loadChoice();
    }
    void loadChoice()
    {
        stopPlayback();
        const int n=clips.getSelectedItemIndex();
        if(n<0||n>=int(choices.size()))return;
        const auto& item=choices[n];
        juce::AudioFormatManager formats;formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(item.file));
        pcm.setSize(0,0);
        if(reader&&reader->lengthInSamples>0&&reader->lengthInSamples<=480002&&reader->sampleRate>0
           &&int(reader->numChannels)>std::max(item.channel,0))
        {
            const auto length=int(reader->lengthInSamples);
            juce::AudioBuffer<float> buf(2,length);
            if(reader->read(&buf,0,length,0,true,true))
            {
                pcm.setSize(item.channel<0?2:1,length);
                for(int c=0;c<pcm.getNumChannels();++c)
                    pcm.copyFrom(c,0,buf,item.channel<0?c:item.channel,0,length);
                audioOffset=item.offset;audioRate=reader->sampleRate;
            }
        }
        if(!pcm.getNumSamples())message(tr("readError"),true);
        enableControls();repaint();
    }
    void stopPlayback()
    {
        if(!attached)return;
        transport.stop();
        engine.devices().removeAudioCallback(&player);player.setSource(nullptr);
        transport.setSource(nullptr);source.reset();attached=false;
        enableControls();repaint(graph);
    }
    void audition(double position=0.)
    {
        if(!pcm.getNumSamples()||job)return;
        stopPlayback();
        String error;
        if(!engine.ensureOutputDevice(error)){message(error,true);return;}
        engine.stop();
        source=std::make_unique<juce::MemoryAudioSource>(pcm,false,false);
        transport.setSource(source.get(),0,nullptr,audioRate);player.setSource(&transport);
        engine.devices().addAudioCallback(&player);attached=true;
        transport.setPosition(position);transport.start();enableControls();
    }
    static bool exportReport(const File& base,const Run& data,File& target)
    {
        target=base.getNonexistentChildFile("MLD5-Seam",{},false);
        if(target.createDirectory().failed())return false;
        for(const auto& f:data.folder.findChildFiles(File::findFiles,false))
            if(f.hasFileExtension("wav;txt;json")&&!f.copyFileTo(target.getChildFile(f.getFileName())))return false;
        return target.getChildFile("report.json").existsAsFile()&&target.getChildFile("render.wav").existsAsFile();
    }
    void saveFiles()
    {
        if(!result)return;
        chooser=std::make_unique<juce::FileChooser>(tr("save"));
        chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectDirectories,
            [safe=juce::Component::SafePointer<NativeSeamPanel>(this),data=result](const juce::FileChooser& dialog){
                auto folder=dialog.getResult();if(!safe||!folder.isDirectory())return;
                File target;
                if(exportReport(folder,*data,target))target.revealToUser();
                else safe->message(safe->tr("saveError"),true);
            });
    }
    void timerCallback() override
    {
        if(job&&job->done.load(std::memory_order_acquire))
        {
            auto work=std::move(job);
            run.setEnabled(true);
            if(work->cancel)message(tr("cancelled"));
            else if(work->error.isNotEmpty())message(tr("failed")+" "+work->error,true);
            else{result=std::move(work);stale=false;updateReport();}
            enableControls();
        }
        if(!job&&result&&!stale&&result->revision!=project.revisionNumber()){stale=true;message(tr("stale"),true);}
        if(attached){if(!transport.isPlaying())stopPlayback();else repaint(graph);}
    }
};
}
