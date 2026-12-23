#pragma once
#include "../AudioEngine.h"
namespace hachi {
inline bool runNativeLiveEditSmoke(const juce::File& directory,const juce::String& path)
{
    bool pass=true;directory.createDirectory();juce::String error;
    auto check=[&](juce::String name,bool ok){std::cout<<name<<"="<<ok<<" "<<error<<std::endl;pass&=ok;error.clear();};
    const auto wait=[](auto condition){for(int i=0;i<60000;++i){if(condition())return true;juce::Thread::sleep(5);}return false;};
    {
        struct Job final:juce::ThreadPoolJob{
            std::function<void()> run;
            Job(std::function<void()> body):ThreadPoolJob("live"),run(std::move(body)){}
            JobStatus runJob()override{run();return jobHasFinished;}
        };
        std::vector<int> order;std::atomic<int> done=0;backend::PlaybackRenderQueue queue(1);queue.beginUpdate();
        for(int i:{0,1,2})queue.add(std::make_unique<Job>([&,i]{order.push_back(i);if(i==2)queue.setPosition(11.1);++done;}),{std::to_string(i),double(i),double(i+1),{}});
        queue.setPosition(.25);queue.endUpdate({"0","1","2"},{{"0",{{21,22}}},{"1",{{11,12}}},{"2",{{80,81},{0,1}}}});
        check("reprioritise_moved_duplicate_and_seek",wait([&]{return done==3;})&&order==std::vector<int>{2,1,0});
    }
    const auto file=directory.getChildFile("source.wav");juce::AudioBuffer<float> input(1,48000);
    for(int i=0;i<48000;++i)input.setSample(0,i,float(.18*std::sin(juce::MathConstants<double>::twoPi*220*i/48000.)));
    {juce::WavAudioFormat fmt;auto stream=file.createOutputStream();if(!stream)return false;
        std::unique_ptr<juce::AudioFormatWriter> w(fmt.createWriterFor(stream.release(),48000,1,24,{},0));if(!w||!w->writeFromAudioSampleBuffer(input,0,48000))return false;}
    ProjectData data;TrackData t;t.id="live";t.trackType=TrackType::hachi;t.compose=true;t.pitchAlgorithm=PitchAlgorithm::mld5;t.normalizeVolume=false;
    t.renderOrder=RenderOrder::stretchSpliceThenPitch;
    for(int i=0;i<3;++i){ClipData c;c.id="clip"+juce::String(i);c.sourceFile=file;c.startSeconds=2.*i;c.durationSeconds=c.sourceDurationSeconds=1.;c.sourceTimeMap={{0,0},{1,1}};
        NoteData n;n.id="n"+juce::String(i);n.label="a";n.sourcePitchMeasured=true;n.sourceMidiCenter=57;n.midiNote=60+i;n.durationSeconds=1;n.nativeIndependentPitch=true;n.contour={{0,0,0,true},{1,0,0,true}};c.notes={n};t.clips.push_back(c);}
    data.tracks={t};
    const auto submit=[&](AudioEngine& engine,const ProjectData& d,int doc=42){auto gen=engine.queueSnapshot(std::make_shared<const ProjectData>(d),false,WavExportComponent::full,doc);
        return wait([&]{return engine.completedPreparationGeneration()==gen;});};
    const auto ready=[&](AudioEngine& e){return wait([&]{return !e.renderProgress();})&&e.activeRenderWarnings().isEmpty();};
    const auto block=[](AudioEngine& e){juce::AudioBuffer<float> b(2,128);e.getNextAudioBlock({&b,0,128});return b;};
    const auto initial=data;
    AudioEngine engine(false);engine.prepareToPlay(128,48000);check("original_ready",submit(engine,data)&&ready(engine));
    engine.setPosition(.2);engine.play();auto x=block(engine);check("playing",x.getRMSLevel(0,0,128)>.001f);
    engine.diagnosticHoldRenderQueue(true);data.tracks[0].clips[0].notes[0].midiNote=66;check("edit_published",submit(engine,data));
    const auto counts=engine.diagnosticNativeUpdate();std::cout<<"submitted="<<counts.submitted<<" reused="<<counts.reused<<" bridged="<<counts.bridged<<std::endl;
    check("one_edit_two_reused",counts.submitted==1&&counts.reused==2&&counts.bridged==1);
    auto start=engine.position();auto old=block(engine);
    check("pending_plays_without_stall",engine.renderProgress()&&!engine.playbackNeedsRender(.1)&&engine.position()>start&&old.getRMSLevel(0,0,128)>.001f);
    check("offline_refuses_stale",!engine.exportWav(directory.getChildFile("forbidden.wav"),error,t.id,0,1));
    engine.diagnosticHoldRenderQueue(false);check("new_ready",ready(engine));
    auto from=engine.position();auto fade=block(engine);block(engine);block(engine);auto fresh=block(engine);engine.stop();
    const auto reference=[&](const ProjectData& d,int advance){AudioEngine ref(false);ref.prepareToPlay(128,48000);ref.syncProject(d);if(!ready(ref))return juce::AudioBuffer<float>{};ref.setPosition(from);ref.play();for(int i=0;i<advance;++i)block(ref);return block(ref);};
    auto first=reference(initial,0),last=reference(data,3);
    check("fade_starts_from_previous",first.getNumSamples()&&std::abs(fade.getSample(0,0)-first.getSample(0,0))<1.e-5);
    check("handoff_reaches_new",last.getNumSamples()&&std::equal(fresh.getReadPointer(0),fresh.getReadPointer(0)+128,last.getReadPointer(0)));
    engine.setPosition(.25);engine.play();engine.diagnosticHoldRenderQueue(true);data.tracks[0].clips[0].notes[0].midiNote=68;submit(engine,data);
    engine.setPosition(.35);check("seek_disarms",engine.playbackNeedsRender(.1)&&block(engine).getMagnitude(0,128)==0);
    engine.diagnosticHoldRenderQueue(false);check("seek_ready",ready(engine));
    engine.diagnosticHoldRenderQueue(true);data.tracks[0].pitchAlgorithm=PitchAlgorithm::world;submit(engine,data);
    check("backend_switch_disarms",engine.diagnosticNativeUpdate().bridged==0&&engine.playbackNeedsRender(.1));engine.diagnosticHoldRenderQueue(false);check("world_ready",ready(engine));
    engine.diagnosticHoldRenderQueue(true);data.tracks[0].clips[0].notes[0].midiNote=71;submit(engine,data,43);
    check("different_document_disarms",engine.diagnosticNativeUpdate().bridged==0);engine.diagnosticHoldRenderQueue(false);engine.stop();
    if(path.isNotEmpty()){
        ProjectModel project;if(!project.load(juce::File(path),error))return false;auto real=project.snapshot();
        std::erase_if(real.tracks,[](auto& track){return !trackShowsAllNativeRegions(track)||track.referenceOnly;});if(real.tracks.empty())return false;
        real.tracks.resize(1);auto& tr=real.tracks.front();tr.muted=tr.solo=false;tr.pitchAlgorithm=PitchAlgorithm::mld5;tr.renderOrder=RenderOrder::stretchSpliceThenPitch;
        std::erase_if(real.nativeVirtualGroups,[&](auto& g){return g.trackId!=tr.id;});
        AudioEngine song(false);song.prepareToPlay(512,48000);check("song_initial",submit(song,real)&&ready(song));auto total=song.diagnosticNativeUpdate().submitted;
        if(real.nativeVirtualGroups.empty())return false;bool edited=false;double at=0;
        for(auto& g:real.nativeVirtualGroups)if(!edited&&g.enabled)for(auto& c:tr.clips)for(auto& note:c.notes)if(!edited&&!note.nativeUnpitched&&std::find(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),note.id)!=g.orderedNoteIds.end()){
            note.formantSemitones+=1;edited=true;at=c.startSeconds+note.startSeconds;}
        check("song_one_edit",edited&&submit(song,real)&&ready(song));const auto r=song.diagnosticNativeUpdate();
        std::cout<<"groups="<<real.nativeVirtualGroups.size()<<" initial="<<total<<" submitted="<<r.submitted<<" reused="<<r.reused<<" skipped_assemblies="<<r.skippedAssemblies<<std::endl;
        check("song_local_invalidation",r.submitted>0&&r.submitted<total&&r.skippedAssemblies>0&&r.reused>0);
        const auto live=directory.getChildFile("live-mld5.wav"),full=directory.getChildFile("rebuilt-mld5.wav");
        const auto left=std::max(0.,at-1.);
        check("song_export",song.exportWav(live,error,tr.id,left,at+8.));
        AudioEngine rebuilt(false);rebuilt.prepareToPlay(512,48000);rebuilt.syncProject(real);
        check("song_incremental_matches_rebuild",ready(rebuilt)&&rebuilt.exportWav(full,error,tr.id,left,at+8.)&&live.getSize()>1000&&juce::SHA256(live)==juce::SHA256(full));
    }
    return pass;
}
}
