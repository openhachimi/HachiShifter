#pragma once
#include "../MainComponent.h"
#include "../NativeTrimSource.h"
#include "../SpliceEditor.h"
#include <iostream>
namespace hachi
{
// A recording dropped into the splice view must end up with its measured pitch,
// also when it is cut before the analysis arrives, and in older projects. With
// a song and recordings the real analysis models run; without, only the model.
inline bool MainComponent::diagnosticSplicePitch(const juce::File& output,const juce::File& song,const juce::StringArray& recordings)
{
    if(output.exists()||output.createDirectory().failed())return false;
    stopTimer();audio.stop();bool ok=true;juce::String error;
    const auto check=[&](const char* name,bool pass){ok&=pass;std::cout<<name<<'='<<pass<<std::endl;};
    const auto pump=[&]{
#if JUCE_WINDOWS
        MSG message{};for(int i=0;i<128&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i){TranslateMessage(&message);DispatchMessageW(&message);}
#endif
        juce::Thread::sleep(3);project.dispatchPendingMessages();};
    const auto wait=[&](const std::function<bool()>& ready,int ms){const auto end=juce::Time::getMillisecondCounterHiRes()+ms;while(!ready()&&juce::Time::getMillisecondCounterHiRes()<end)pump();return ready();};
    const auto tone=output.getChildFile("tone.wav");
    {
        juce::AudioBuffer<float> pcm(1,48000);for(int i=0;i<48000;++i)pcm.setSample(0,i,.2f*std::sin(float(juce::MathConstants<double>::twoPi*329.63*i/48000.)));
        juce::WavAudioFormat format;auto stream=tone.createOutputStream();std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.release(),48000,1,24,{},0));writer->writeFromAudioSampleBuffer(pcm,0,48000);
    }
    const auto block=[](const juce::File& f,const char* id,double at,double length){
        ClipData c;c.id=id;c.sourceFile=f;c.startSeconds=at;c.durationSeconds=c.sourceDurationSeconds=length;c.sourceTimeMap={{0,0},{length,length}};
        NoteData n;n.id=juce::String(id)+"-note";n.label=id;n.durationSeconds=length;n.midiNote=n.sourceMidiCenter=60;c.notes={n};return c;};
    // Facts: E4 for .1-.5 s, G4 for .5-.9 s, silence outside.
    std::vector<NoteData> facts;
    for(const auto [from,midi]:{std::pair{.1,64.f},{.5,67.f}}){NoteData n;n.startSeconds=from;n.durationSeconds=.4;n.midiNote=n.sourceMidiCenter=midi;
        for(double t=0;t<=.4;t+=.005){PitchPoint p;p.timeSeconds=t;p.voiced=true;p.relativeCents=p.withoutVibratoCents=float(10*std::sin(t*40));n.contour.push_back(p);}facts.push_back(n);}
    const auto sounding=[](const NoteData& n,double t){for(size_t i=1;i<n.contour.size();++i)if(n.contour[i].timeSeconds>=t)return n.sourceMidiCenter+n.contour[i].relativeCents/100.f;return -1.f;};
    {
        ProjectModel m;ProjectData data;TrackData lane;lane.id="lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;data.tracks={lane};m.resetDocument(data);
        check("insert",m.insertSpliceClips("lane",{block(tone,"whole",0,1),block(tone,"cut",2,1),block(tone,"tuned",4,1)},error));
        check("cut_before_analysis",m.splitSpliceClip("lane","cut",2.5,error));
        m.updateNotePitchCentres({"tuned-note"},[](const TrackData&,const NoteData&)->std::optional<float>{return 70.f;});
        const auto undoable=m.canUndo();const auto sha=juce::SHA256(tone).toHexString();
        check("facts_attached",m.setNativeTrimSourceAnalysis(tone,facts,sha,m.documentIdentity()));
        const auto view=m.snapshot();int blocks=0;
        for(const auto& c:view.tracks[0].clips){const auto& n=c.notes[0];blocks+=int(c.notes.size());
            std::cout<<c.id<<" midi="<<n.midiNote<<" centre="<<n.sourceMidiCenter<<" points="<<n.contour.size()<<std::endl;
            if(c.id=="whole")check("whole_measured",n.sourcePitchMeasured&&n.midiNote==n.sourceMidiCenter&&n.sourceMidiCenter>63.5f&&n.sourceMidiCenter<67.5f&&n.contour.size()>100&&std::abs(sounding(n,.3)-64.f)<.2f&&std::abs(sounding(n,.7)-67.f)<.2f&&!n.contour.front().voiced);
            else if(c.id=="tuned")check("chosen_pitch_kept",n.midiNote==70.f&&n.sourceMidiCenter>63.5f&&n.sourceMidiCenter<67.5f);
            else if(c.id=="cut")check("left_piece_own_centre",std::abs(n.sourceMidiCenter-64.f)<.2f&&n.contour.size()>50);
            else check("right_piece_own_centre",std::abs(n.sourceMidiCenter-67.f)<.2f&&std::abs(n.midiNote-67.f)<.2f);}
        check("blocks_stay_whole",blocks==4&&m.canUndo()==undoable);
        for(const auto& c:view.tracks[0].clips)check("nothing_left_to_measure",!hasSplicePlaceholder(c));
        // The state older builds saved: real reference, C4 as the centre.
        auto old=view;for(auto& c:old.tracks[0].clips)if(c.id=="tuned"){auto& n=c.notes[0];n.sourceMidiCenter=60;n.contour.resize(2);n.contour[0].relativeCents=400;n.contour[1].timeSeconds=1.;}
        ProjectModel stale,fresh;stale.resetDocument(old);const auto file=output.getChildFile("old.hjpx");
        check("old_project_repaired",stale.save(file,error)&&fresh.load(file,error)&&[&]{const auto again=fresh.snapshot();for(const auto& c:again.tracks[0].clips)if(c.id=="tuned")return c.notes[0].midiNote==70.f&&std::abs(c.notes[0].sourceMidiCenter-(view.tracks[0].clips.back().notes[0].sourceMidiCenter))<.01f&&c.notes[0].contour.size()>100;return false;}());
    }
    // Stretched while the analysis was still running, then resized afterwards.
    for(const double stretch:{.025,-.05,.3})
    {
        ProjectModel m;ProjectData data;TrackData lane;lane.id="lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;data.tracks={lane};m.resetDocument(data);
        const auto sha=juce::SHA256(tone).toHexString();
        const bool ready=m.insertSpliceClips("lane",{block(tone,"early",0,1)},error)&&m.editSpliceNote("lane","early-note",0.,1.+stretch,1.,0.,0.,m.revisionNumber(),error)&&m.setNativeTrimSourceAnalysis(tone,facts,sha,m.documentIdentity());
        const auto measured=m.snapshot().tracks[0].clips[0].notes[0];
        const bool back=m.resizeNativeNoteEdge("early-note",-stretch,false);const auto n=m.snapshot().tracks[0].clips[0].notes[0];
        std::cout<<"stretch "<<stretch<<" ready="<<ready<<" centre="<<measured.sourceMidiCenter<<" back="<<back<<" length="<<n.durationSeconds<<" "<<error<<std::endl;
        check("resize_after_late_analysis",ready&&back&&std::abs(n.durationSeconds-1.)<1.e-6);
        check("stretch_after_late_analysis",m.editSpliceNote("lane","early-note",0.,1.2,1.,0.,0.,m.revisionNumber(),error)&&std::abs(m.snapshot().tracks[0].clips[0].notes[0].durationSeconds-1.2)<1.e-6);
    }
    // A measured sample beside one which is not measured (yet): still editable.
    for(const double gap:{-.001,0.,.2})for(const bool leftMeasured:{false,true})
    {
        const auto twin=output.getChildFile("twin.wav");if(!twin.existsAsFile())tone.copyFileTo(twin);
        ProjectModel m;ProjectData data;TrackData lane;lane.id="lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;
        auto one=block(tone,"one",.5,1.),two=block(twin,"two",1.5+gap,1.);for(auto* c:{&one,&two}){c->spliceImported=true;c->audioDurationSeconds=1.;}
        lane.clips={one,two};data.tracks={lane};m.resetDocument(data);
        const auto file=leftMeasured?tone:twin;const juce::String id=leftMeasured?"one-note":"two-note";
        bool fine=m.editSpliceNote("lane",id,leftMeasured?.5:1.5+gap,leftMeasured?.9:1.1,1.,0.,0.,m.revisionNumber(),error);
        fine&=m.setNativeTrimSourceAnalysis(file,facts,juce::SHA256(file).toHexString(),m.documentIdentity());
        const bool shorter=m.resizeNativeNoteEdge(id,-.05,false),longer=m.resizeNativeNoteEdge(id,.02,false);
        std::cout<<"mixed gap="<<gap<<" left="<<leftMeasured<<" ready="<<fine<<" shorter="<<shorter<<" longer="<<longer<<" "<<error<<std::endl;
        check("resize_beside_unmeasured",fine&&shorter&&longer);
        if(leftMeasured&&gap>=0.) // growing stops at the neighbour
        {
            (void)m.resizeNativeNoteEdge(id,1.,false);const auto now=m.snapshot();double end=0.,next=0.;
            for(const auto& c:now.tracks[0].clips)(c.notes[0].id==id?end:next)=c.startSeconds+(c.notes[0].id==id?c.notes[0].durationSeconds:0.);
            std::cout<<"obstacle end="<<end<<" next="<<next<<std::endl;check("neighbour_still_limits",end<=next+1.e-6&&end>next-.02);
        }
    }
    // The offer to register recordings is not a running task.
    {
        ProjectData data;TrackData lane;lane.id="lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;auto c=block(tone,"offer",1,1);c.notes[0].sourcePitchMeasured=true;c.notes[0].sourceMidiCenter=c.notes[0].midiNote=64;
        lane.clips={c};data.tracks={lane};project.resetDocument(data);pump();selectedTrackId="lane";selectedClipId="offer";selectedNoteId="offer-note";pianoRoll.setFocusedTrack("lane");pianoRoll.setSelectedNoteIds({"offer-note"});
        offerMaterialFolderForImport(project.snapshot(),false);
        check("offer_shown",wait([&]{return registrationInfoBar.isVisible();},8000)&&projectRegistrationOperation!=nullptr);
        check("offer_is_not_busy",!projectRegistrationBusy());
        wrenchButton.onClick();check("wrench_during_offer",pianoRoll.registrationViewActive());
        if(const auto session=pianoRoll.registrationSession()){const bool named=session->nameSelection({session->rows().front().materialRegionId},"ka",error);pianoRoll.registrationEdited(named,error);
            check("annotate_during_offer",named&&project.snapshot().tracks[0].clips[0].notes[0].label=="ka");std::cout<<"status "<<statusLabel.getText()<<std::endl;}
        if(pianoRoll.registrationViewActive())finishRegistrationExit();cancelProjectMaterialRegistration();
    }
    if(preferences)for(const auto& [key,name]:{std::pair{"algorithm.gamePath","HACHISHIFTER_GAME_MODEL_DIR"},{"algorithm.fcpePath","HACHISHIFTER_FCPE_ONNX"}})
        if(const auto path=juce::SystemStats::getEnvironmentVariable(name,{});path.isNotEmpty())preferences->setValue(key,path);
    if(!recordings.isEmpty())
    {
        ProjectData data;TrackData lane;lane.id="lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;data.tracks={lane};project.resetDocument(data);pump();selectedTrackId="lane";setSize(1400,860);resized();
        spliceViewButton.onClick();pump();check("splice_open",spliceView&&spliceEditor);
        spliceEditor->setSize(1300,500);spliceEditor->filesDropped(recordings,400,150);
        check("recordings_dropped",project.snapshot().tracks[0].clips.size()==size_t(recordings.size()));
        const auto measured=[&]{const auto now=project.snapshot();for(const auto& c:now.tracks[0].clips)if(hasSplicePlaceholder(c))return false;return pendingNativeAnalyses==0;};
        check("drop_starts_analysis",wait([&]{return pendingNativeAnalyses>0;},4000));
        check("drop_measured",wait(measured,120000));
        for(const auto now=project.snapshot();const auto& c:now.tracks[0].clips)
        {
            const auto& n=c.notes[0];int voiced=0;for(const auto& p:n.contour)voiced+=p.voiced;
            std::cout<<"real "<<c.sourceFile.getFileName()<<" notes="<<c.notes.size()<<" midi="<<n.midiNote<<" centre="<<n.sourceMidiCenter<<" points="<<n.contour.size()<<" voiced="<<voiced<<" backend="<<lastNativeAnalysisBackend<<std::endl;
            check("real_pitch",c.notes.size()==1&&n.sourcePitchMeasured&&voiced>20&&n.sourceMidiCenter!=60.f&&n.midiNote==n.sourceMidiCenter);
            juce::String track;for(const auto& p:n.contour)track<<juce::String(p.timeSeconds,4)<<","<<(p.voiced?juce::String(n.sourceMidiCenter+p.relativeCents/100.f,3):juce::String("nan"))<<"\n";
            output.getChildFile(c.sourceFile.getFileNameWithoutExtension()+".csv").replaceWithText(track);
        }
        if(auto image=createComponentSnapshot(getLocalBounds()).convertedToFormat(juce::Image::RGB);image.isValid())if(auto stream=output.getChildFile("dropped.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(image,*stream);
        setSpliceView(false);
    }
    if(song.existsAsFile())
    {
        check("song_loads",project.load(song,error));pump();project.dispatchPendingMessages();
        const auto ready=[&]{const auto now=project.snapshot();for(const auto& t:now.tracks)for(const auto& c:t.clips)if(hasSplicePlaceholder(c))return false;return pendingNativeAnalyses==0;};
        if(!ready())scheduleNativeTrimSourceAnalysis(project.snapshot());
        check("song_all_measured",wait(ready,120000));
        for(const auto now=project.snapshot();const auto& t:now.tracks)for(const auto& c:t.clips)if(c.spliceImported)for(const auto& n:c.notes)
        {int voiced=0;for(const auto& p:n.contour)voiced+=p.voiced;std::cout<<"song "<<n.label<<" midi="<<n.midiNote<<" centre="<<n.sourceMidiCenter<<" points="<<n.contour.size()<<" voiced="<<voiced<<std::endl;}
    }
    return ok;
}
}
