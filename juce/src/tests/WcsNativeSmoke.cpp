#include "../ProjectModel.h"
#include "../AudioEngine.h"
#include "../ClipParts.h"
#include "../NativeCrossfade.h"
#include "../NativeSharedEnvelope.h"
#include "../NativeVirtualConnectionPlan.h"
#include "../PianoRollComponent.h"
#include "../backend/NsfHifiganRenderer.h"
#include "../backend/WcsNativeRenderer.h"
#include "../backend/WcsK0Compatibility.h"
#include "../backend/UtauRenderer.h"
#include "../ProjectFileIO.h"
#include <iostream>
namespace hachi {
bool runWcsCaseSmoke(const juce::File& folder)
{
    folder.createDirectory();
    const auto wcs=folder.getChildFile("WCSNDM.exe");
    for(const auto peer:{"K0","K1","K2","L1","HF","HF2","HN1","PK","V1","M1"}) {
        const auto first=backend::wcsK0Compatibility(wcs,juce::String("RE")+peer+"g10");
        const auto last=backend::wcsK0Compatibility(wcs,juce::String(peer)+"REg10");
        if(!first.reActive||first.active||last.reActive)return false;
        if(juce::String(peer)=="K0"&&(!last.active||last.flags!="K0g10"))return false;
    }
    if(backend::wcsK0Compatibility(folder.getChildFile("other.exe"),"RE").reActive
        ||backend::UtauRenderer::supportsComponentExport(wcs,"REK2"))return false;
    if(!backend::wcsK0Compatibility(wcs,"RL3RE").reActive
        ||backend::UtauRenderer::supportsComponentExport(wcs,"RL3REK2"))return false;
    std::cout<<"RE_kernel_selection_and_component_scope=1"<<std::endl;
    const auto reEngine=juce::SystemStats::getEnvironmentVariable("HACHI_RE_TEST_ENGINE",{});
    const auto reSample=juce::SystemStats::getEnvironmentVariable("HACHI_RE_TEST_SAMPLE",{});
    if(reEngine.isNotEmpty()&&reSample.isNotEmpty()) {
        auto bank=folder.getChildFile("re-bank");bank.createDirectory();
        if(!juce::File(reSample).copyFileTo(bank.getChildFile("a.wav"))
            ||!bank.getChildFile("oto.ini").replaceWithText("a.wav=a,0,80,-500,50,20\n"))return false;
        backend::UtauRenderRequest request;
        request.voicebankDirectory=bank;request.resamplerExecutable=juce::File(reEngine);
        request.requestedFamily=backend::RequestedVoicebankFamily::utau;
        request.pianoPreviewEnabled=false;request.targetDurationSeconds=1.;
        backend::UtauNoteRenderSpec n;n.alias="a";n.flags="RE";n.durationSeconds=.65;
        request.notes={n};
        const auto peak=[](const backend::UtauRenderResult& r){return r.buffer.getNumChannels()>0&&r.buffer.getNumSamples()>0
            ?r.buffer.getMagnitude(0,r.buffer.getNumSamples()):0.f;};
        auto good=backend::UtauRenderer::render(request);
        std::cout<<"RE_host_render peak="<<peak(good)<<" warning="<<good.warning<<std::endl;
        if(peak(good)<.00001f||good.warning.isNotEmpty())return false;
        auto warm=backend::UtauRenderer::render(request);
        if(peak(warm)!=peak(good)||warm.buffer.getNumSamples()!=good.buffer.getNumSamples())return false;
        for(int ch=0;ch<good.buffer.getNumChannels();++ch)
            for(int i=0;i<good.buffer.getNumSamples();++i)
                if(good.buffer.getSample(ch,i)!=warm.buffer.getSample(ch,i))return false;
        request.notes[0].flagCurve=true;
        request.notes[0].flagCurves={{"RE:B",{{0.,0.},{.65,90.}}},{"RE:g",{{0.,-20.},{.65,20.}}}};
        auto curved=backend::UtauRenderer::render(request);
        if(peak(curved)<.00001f||curved.warning.isNotEmpty())return false;
        request.notes[0].flagCurves[0].second.back().second=10.;
        auto movedCurve=backend::UtauRenderer::render(request);
        if(peak(movedCurve)<.00001f||movedCurve.warning.isNotEmpty())return false;
        double curveDelta=0;
        for(int i=0;i<std::min(curved.buffer.getNumSamples(),movedCurve.buffer.getNumSamples());++i)
            curveDelta+=std::abs(curved.buffer.getSample(0,i)-movedCurve.buffer.getSample(0,i));
        if(curveDelta<.01)return false;
        std::cout<<"RE_host_curve_cache_delta="<<curveDelta<<std::endl;
        request.notes[0].flagCurve=false;request.notes[0].flagCurves.clear();
        if(!bank.getChildFile("oto4.ini").replaceWithText("a.wav=0,60,150,400\n")
            ||!bank.getChildFile("otomou.ini").replaceWithText("a.wav=CVC,0,60,350,450\n"))return false;
        backend::UtauRenderer::invalidateVoicebankCache();
        request.fourRegion=true;
        request.notes[0].flags="RERL3";
        request.notes[0].jieSplitSet=true;request.notes[0].jieSplit={.15,.35,.8};
        auto four=backend::UtauRenderer::render(request);
        if(peak(four)<.00001f||four.warning.isNotEmpty())return false;
        request.notes[0].jieSplit={.2,.5,.85};
        auto moved=backend::UtauRenderer::render(request);
        if(peak(moved)<.00001f||moved.warning.isNotEmpty())return false;
        double difference=0;
        for(int i=0;i<std::min(four.buffer.getNumSamples(),moved.buffer.getNumSamples());++i)
            difference+=std::abs(four.buffer.getSample(0,i)-moved.buffer.getSample(0,i));
        if(difference<.01)return false;
        request.notes[0].flagSplit=true;request.notes[0].regionFlags={"g-20","g20","B40","RL5"};
        auto split=backend::UtauRenderer::render(request);
        if(peak(split)<.00001f||split.warning.isNotEmpty())return false;
        request.consonantClasses=true;request.notes[0].jieSplitSet=false;
        auto three=backend::UtauRenderer::render(request);
        std::cout<<"RE_host_three_four_regions peak="<<peak(three)<<" warning="<<three.warning<<std::endl;
        if(peak(three)<.00001f||three.warning.isNotEmpty())return false;
        std::cout<<"RE_region_boundary_cache_invalidation=1"<<std::endl;
        auto absent=folder.getChildFile("no-backend");absent.createDirectory();
        if(!request.resamplerExecutable.copyFileTo(absent.getChildFile("WCSNDM.exe")))return false;
        request.resamplerExecutable=absent.getChildFile("WCSNDM.exe");
        auto missing=backend::UtauRenderer::render(request);
        if(peak(missing)!=0.f||!missing.warning.contains("no native fallback"))return false;
        std::cout<<"RE_host_cache_and_no_fallback=1"<<std::endl;
    }
    juce::String error;
    juce::ValueTree tree("HachiShifterProject"), track("Track"), clip("Clip"), note("Note");
    const juce::String flags="Mo25Mt-30Mb40Mg52Mc38MG27MC14";
    track.setProperty("utauGlobalFlags",flags,nullptr);
    note.setProperty("utauFlags",flags,nullptr);
    note.setProperty("nativeWcsFlags",flags,nullptr);
    note.setProperty("utauRegionFlags2",flags,nullptr);
    note.setProperty("durationSeconds",1.,nullptr);
    for(auto key:{"Mt","WCS:Mb"}) {
        juce::ValueTree point("FlagCurvePoint");
        point.setProperty("flag",key,nullptr); point.setProperty("value",15.,nullptr);
        note.addChild(point,-1,nullptr);
    }
    clip.addChild(note,-1,nullptr);track.addChild(clip,-1,nullptr);tree.addChild(track,-1,nullptr);
    auto other=track.createCopy();
    other.setProperty("outputEngine","resampler",nullptr);
    other.setProperty("outputResampler",folder.getChildFile("other.exe").getFullPathName(),nullptr);
    tree.addChild(other,-1,nullptr);
    const auto old=folder.getChildFile("legacy.hjpx"), saved=folder.getChildFile("new.hjpx");
    juce::MemoryOutputStream bytes;tree.writeToStream(bytes);
    ProjectModel model;
    if(!projectio::save(old,bytes.getMemoryBlock(),error,false)||!model.load(old,error))return false;
    auto data=model.snapshot();
    if(data.tracks.size()!=2||data.tracks[0].clips.empty()||data.tracks[0].clips[0].notes.empty())return false;
    auto& n=data.tracks[0].clips[0].notes[0];
    const juce::String upper="MO25MT-30MB40NG52NC38MG27MC14";
    if(n.utauFlags!=upper||n.nativeWcsFlags!=upper||n.utauRegionFlags2!=upper
        ||data.tracks[0].utauGlobalFlags!=upper||flagCurvePointsFor(n,"MT").empty()
        ||flagCurvePointsFor(n,"WCS:MB").empty()||data.tracks[1].utauGlobalFlags!=flags)return false;
    tree.setProperty("wcsFlagDialect",2,nullptr);
    auto v2=folder.getChildFile("dialect2.hjpx");
    juce::MemoryOutputStream v2bytes;tree.writeToStream(v2bytes);
    ProjectModel previous;
    if(!projectio::save(v2,v2bytes.getMemoryBlock(),error,false)||!previous.load(v2,error))return false;
    const auto v2data=previous.snapshot();
    if(v2data.tracks[0].utauGlobalFlags!="Mo25Mt-30Mb40NG52NC38MG27MC14"
       || v2data.tracks[1].utauGlobalFlags!=flags)return false;
    backend::WcsNativeFlagValues rendered{};
    if(!backend::parseWcsNativeFlags("Mg25.5MC18Mc120MG-3",rendered) ||
       rendered[10]!=25.5f || rendered[11]!=100.f || rendered[12]!=0 || rendered[13]!=18.f)return false;
    n.nativeWcsFlags=upper+flags;n.utauFlags=n.nativeWcsFlags;
    model.replace(data);if(!model.save(saved,error)||!model.load(saved,error))return false;
    const auto loaded=model.snapshot().tracks[0].clips[0].notes[0];
    if(loaded.nativeWcsFlags!=upper+flags || loaded.utauFlags!=upper+flags)return false;
    auto stored=model.snapshot();
    auto& reTrack=stored.tracks.front();
    reTrack.id="re-track";reTrack.clips.front().id="re-clip";
    reTrack.trackType=TrackType::utau;reTrack.compose=true;
    reTrack.pitchAlgorithm=PitchAlgorithm::utau;
    auto& notes=reTrack.clips.front().notes;
    notes.front().id="re-target";notes.front().utauFlags="RE";notes.front().utauFlagCurveEnabled=true;
    auto otherNote=notes.front();otherNote.id="re-neighbour";otherNote.utauFlags="K2";
    notes.push_back(otherNote);
    const auto targetId=notes.front().id;
    model.replace(stored);
    const std::vector<FlagCurvePoint> points{{0.,5.f},{.5,95.f}};
    if(!model.setNoteUtauFlagCurve(targetId,"RE:B",points)
        ||model.setNoteUtauFlagCurve(otherNote.id,"RE:B",points)
        ||!model.save(saved,error)||!model.load(saved,error))return false;
    const auto reopened=model.snapshot();
    const auto& reopenedNotes=reopened.tracks.front().clips.front().notes;
    I18n strings;
    PianoRollComponent roll(model,strings);
    roll.setFocusedTrack(reopened.tracks.front().id);
    roll.setFocusedClip("re-clip");roll.diagnosticRefresh();
    roll.setSelectedNoteIds({targetId});
    roll.setReFlagResampler(wcs);
    for(const auto& kind:reFlagCurveKinds()){
        roll.setFlagLaneFlag(kind.flag);
        if(roll.flagLaneFlag()!=kind.flag)return false;
    }
    roll.setSelectedNoteIds({otherNote.id});
    roll.setReFlagResampler(wcs);
    roll.setFlagLaneFlag("RE:B");
    if(roll.flagLaneFlag().startsWith("RE:"))return false;
    std::cout<<"RE_lanes_save_reopen_and_neighbour_isolation=1"<<std::endl;
    auto restored=flagCurvePointsFor(reopenedNotes.front(),"RE:B");
    return restored.size()==2 && restored.back().value==95.f
        && flagCurvePointsFor(reopenedNotes.back(),"RE:B").empty();
}
bool runWcsNativeSmoke(const juce::File& folder,const juce::File& projectFile)
{
    folder.createDirectory();bool ok=true;int checks=0;juce::String error;
    const auto check=[&](const juce::String& name,bool pass){ok&=pass;++checks;std::cout<<name<<"="<<pass<<std::endl;};
    const auto save=[&](const juce::String& name,const juce::AudioBuffer<float>& pcm,double rate){
        auto stream=folder.getChildFile(name).createOutputStream();if(!stream)return false;stream->setPosition(0);stream->truncate();
        juce::WavAudioFormat wav;std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(),rate,pcm.getNumChannels(),24,{},0));
        return writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());};
    check("native_engine_present",backend::WcsNativeRenderer::executable().existsAsFile());
    backend::Mld5FileRenderRequest identityRequest;identityRequest.preserveUneditedSource=true;
    identityRequest.sourceDurationSeconds=identityRequest.targetDurationSeconds=1.;identityRequest.sourceMidi=identityRequest.targetMidi={57,57};
    check("neutral_source_preserved",backend::canPreserveNativeSource(identityRequest,48000,48000,48000));
    identityRequest.nativeWcsFlags={backend::WcsNativeFlagValues{20,0,0,0,0,0}};
    check("flags_prevent_source_bypass",!backend::canPreserveNativeSource(identityRequest,48000,48000,48000));

    ProjectModel model;check("load_existing_project",model.load(projectFile,error));if(!ok)return false;
    auto original=model.snapshot(),expanded=original;expandProjectClipParts(expanded,false);
    TrackData track;bool found=false;
    for(const auto& t:expanded.tracks)if(trackShowsAllNativeRegions(t)){
        std::vector<ClipData> candidates;
        for(const auto& c:t.clips)if(c.sourceFile.existsAsFile()&&!c.muted&&!c.notes.empty()&&!c.notes.front().nativeUnpitched
            &&c.durationSeconds>=.12&&c.durationSeconds<=3.)candidates.push_back(c);
        std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.startSeconds<b.startSeconds;});
        for(size_t i=1;i<candidates.size();++i)if(std::abs(candidates[i].startSeconds-(candidates[i-1].startSeconds+candidates[i-1].durationSeconds))<.02){
            track=t;track.clips={candidates[i-1],candidates[i]};found=true;break;
        }
        if(found)break;
    }
    check("real_adjacent_native_pair",found);if(!found)return false;
    const double origin=track.clips.front().startSeconds;
    for(auto& c:track.clips)c.startSeconds-=origin;
    track.nativeVirtualGroups.clear();track.nativeCrossfades.clear();track.muted=false;track.solo=false;track.volume=1;
    track.allowNativeAudioOverlap=true;
    // Expanded sources retain the saved recording clocks and author pitch data.
    ProjectData fixture=original;fixture.tracks={track};fixture.nativeConnections.clear();
    model.resetDocument(fixture);
    model.save(folder.getChildFile("actual-pair.hjpx"),error);
    std::cout<<"track="<<track.name<<";source="<<track.clips[0].sourceFile.getFullPathName()<<";at="<<origin<<std::endl;
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    AudioEngine engine(false);engine.prepareToPlay(256,48000);
    WavExportOptions opts;opts.sampleRate=48000;opts.channels=2;opts.bitDepth=32;
    const auto render=[&](const ProjectData& data,const juce::String& name){
        engine.syncProject(data,true);
        for(int i=0;i<30000&&engine.renderProgress();++i)juce::Thread::sleep(10);
        double end=0;for(const auto& c:data.tracks[0].clips)end=std::max(end,(c.startSeconds+c.durationSeconds));
        const bool exported=!engine.renderProgress()&&engine.activeRenderWarnings().isEmpty()
            &&engine.exportWav(folder.getChildFile(name+".wav"),error,data.tracks[0].id,0,end,opts);
        check(name+"_export",exported);std::cout<<"backend="<<engine.activeRenderBackends()<<";warning="<<engine.activeRenderWarnings()<<";error="<<error<<std::endl;
        juce::AudioBuffer<float> pcm;
        if(exported){std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(folder.getChildFile(name+".wav")));
            if(reader){pcm.setSize(2,(int)reader->lengthInSamples);reader->read(&pcm,0,pcm.getNumSamples(),0,true,true);}}
        check(name+"_audible",pcm.getNumSamples()>0&&pcm.getRMSLevel(0,0,pcm.getNumSamples())>1.e-5f);
        return pcm;
    };
    const auto peakStamp=[&]{
        engine.refreshNativeWaveforms();juce::MemoryOutputStream bytes;
        if(const auto waves=engine.nativeClipWaveforms())for(const auto& w:*waves)if(w.peaks){
            bytes.writeInt(w.peaks->sampleCount);
            for(float v:w.peaks->minima)bytes.writeFloat(v);
            for(float v:w.peaks->maxima)bytes.writeFloat(v);
        }
        return std::string(static_cast<const char*>(bytes.getData()),bytes.getDataSize());
    };
    for(const auto algorithm:{PitchAlgorithm::wcsK0,PitchAlgorithm::wcsK1,PitchAlgorithm::wcsK2,PitchAlgorithm::wcsHF}){
        const auto name=nativeWcsPitchName(algorithm);
        model.resetDocument(fixture);
        model.setTrackEditingType(track.id,TrackType::hachi,algorithm);
        check(name+"_native_mode",model.snapshot().tracks[0].pitchAlgorithm==algorithm&&trackShowsAllNativeRegions(model.snapshot().tracks[0]));
        model.save(folder.getChildFile(name+".hjpx"),error);ProjectModel reopened;
        check(name+"_roundtrip",reopened.load(folder.getChildFile(name+".hjpx"),error)&&reopened.snapshot().tracks[0].pitchAlgorithm==algorithm);
        std::vector<juce::String> ids;for(const auto& c:track.clips)for(const auto& n:c.notes)ids.push_back(n.id);
        model.transposeNotes(ids,3.f);
        auto pitched=model.snapshot();render(pitched,name+"-pitch");
        const auto& a=pitched.tracks[0].clips[0];
        model.resizeClip(a.id,a.startSeconds,a.durationSeconds*1.4);
        auto stretched=model.snapshot();check(name+"_stretch_duration",stretched.tracks[0].clips[0].durationSeconds>a.durationSeconds*1.35);
        render(stretched,name+"-stretch");
        auto overlap=pitched;overlap.tracks[0].clips[1].startSeconds-=std::min(.08,overlap.tracks[0].clips[0].durationSeconds*.3);
        auto plans=nativeCrossfadesFor(overlap.tracks[0]);check(name+"_crossfade_plan",!plans.empty());
        auto combined=render(overlap,name+"-overlap");
        const auto originalPeaks=peakStamp();
        check(name+"_native_backend",engine.activeRenderBackends().contains("WCSNDM"));
        if(!plans.empty()&&combined.getNumSamples()>0){
            auto onlyA=overlap,onlyB=overlap;
            // Keep both notes in the pitch context. Muting/removing a note changes
            // the shared line and cannot isolate the mixer's gain alone.
            onlyA.tracks[0].clips[1].gain=0;onlyB.tracks[0].clips[0].gain=0;
            auto disabled=plans[0].setting;disabled.enabled=false;
            onlyA.tracks[0].nativeCrossfades={disabled};onlyB.tracks[0].nativeCrossfades={disabled};
            auto pcmA=render(onlyA,name+"-part-a"),pcmB=render(onlyB,name+"-part-b");
            float diff=0;bool tested=false;
            for(int i=(int)std::ceil(plans[0].start*48000)+5;i<(int)std::floor(plans[0].end*48000)-5&&i<combined.getNumSamples()&&i<pcmA.getNumSamples()&&i<pcmB.getNumSamples();++i){
                const float expected=pcmA.getSample(0,i)*nativeCrossfadeGain(plans,onlyA.tracks[0].clips[0].id,i/48000.)
                    +pcmB.getSample(0,i)*nativeCrossfadeGain(plans,onlyB.tracks[0].clips[1].id,i/48000.);
                diff=std::max(diff,std::abs(expected-combined.getSample(0,i)));tested=true;
            }
            check(name+"_single_mixer_crossfade",tested&&diff<.0001f);std::cout<<"mix_error="<<diff<<std::endl;
        }
        // Actual saved sources and author controls, with group explicitly on.
        auto independent=overlap;
        auto& edited=independent.tracks[0].clips.front().notes.front();
        edited.nativeWcsCurveEnabled=true;
        edited.utauFlagCurves.push_back({"WCS:g",{{0,-45},{edited.durationSeconds,45}}});
        auto curved=render(independent,name+"-single-curve");
        float curveDiff=0;
        for(int i=0;i<std::min(curved.getNumSamples(),combined.getNumSamples());++i)
            curveDiff=std::max(curveDiff,std::abs(curved.getSample(0,i)-combined.getSample(0,i)));
        check(name+"_single_curve_changes_audio",curveDiff>1e-6f);
        const auto curvedPeaks=peakStamp();
        check(name+"_single_curve_visible_wave_changed",!curvedPeaks.empty()&&curvedPeaks!=originalPeaks);
        check(name+"_single_curve_wave_key",AudioEngine::nativeClipWaveformHash(independent.tracks[0].clips[0],independent.tracks[0])
            !=AudioEngine::nativeClipWaveformHash(overlap.tracks[0].clips[0],overlap.tracks[0]));
        edited.nativeWcsCurveEnabled=false;
        auto off=render(independent,name+"-single-curve-off");
        bool matches=off.getNumSamples()==combined.getNumSamples()&&off.getNumSamples()>0;
        for(int i=0;matches&&i<off.getNumSamples();i++)
            matches=std::abs(off.getSample(0,i)-combined.getSample(0,i))<1e-6f;
        check(name+"_single_curve_off_restores_pcm",matches);
        model.resetDocument(overlap);
        check(name+"_group_enable",model.setNativeVirtualConnection(ids,true,error));
        auto grouped=model.snapshot();
        NativeVirtualConnectionPlan groupPlan;juce::String planIssue;
        if(planNativeVirtualConnection(grouped.tracks[0],ids,groupPlan,planIssue,NativeVirtualResolveMode::retainedConnection)){
            juce::String csv="note,from,to,source_from,source_to\n";
            for(const auto& m:groupPlan.members)csv+=m.noteId+","+juce::String(m.from,9)+","+juce::String(m.to,9)+","+juce::String(m.sourceFromSeconds,9)+","+juce::String(m.sourceToSeconds,9)+"\n";
            folder.getChildFile(name+"-group-support.csv").replaceWithText(csv);
        }
        model.save(folder.getChildFile(name+"-group.hjpx"),error);
        ProjectModel groupReload;
        check(name+"_group_roundtrip",groupReload.load(folder.getChildFile(name+"-group.hjpx"),error)
            &&groupReload.snapshot().tracks[0].nativeVirtualGroups.size()==1&&groupReload.snapshot().tracks[0].nativeVirtualGroups[0].enabled);
        auto groupPcm=render(grouped,name+"-group");
        auto traces=engine.diagnosticVirtualTargets();
        std::cout<<"group_count="<<traces.size()<<";sources="<<(traces.empty()?0:traces[0].sources)<<";selected="<<ids.size()<<std::endl;
        check(name+"_one_group_synthesis",traces.size()==1&&traces[0].sources==ids.size()&&engine.activeRenderBackends().contains("source-assembly-v1"));
        auto lines=sharedPitchLines(grouped.tracks[0],grouped.nativeConnections);
        double pitchError=0;juce::String targetCsv="seconds,midi\n";
        if(!traces.empty())for(size_t i=0;i<traces[0].targetMidi.size();i++){
            const double t=std::min(traces[0].to,traces[0].from+i*.005);
            const auto* member=lines.memberFor(ids[0]);
            pitchError=std::max(pitchError,member&&member->line?double(std::abs(traces[0].targetMidi[i]-(member->line->midiAt(t)+member->virtualVibratoMidi(t)))):100.);
            targetCsv+=juce::String(t,9)+","+juce::String(traces[0].targetMidi[i],7)+"\n";
        }
        folder.getChildFile(name+"-group-target.csv").replaceWithText(targetCsv);
        check(name+"_group_matches_shared_pitch",!traces.empty()&&pitchError<.0002);
        engine.refreshNativeWaveforms();check(name+"_group_waveform",engine.nativeClipWaveforms()&&!engine.nativeClipWaveforms()->empty());
        // Source stretch must remain a target->source mapping inside the group.
        model.resizeClip(grouped.tracks[0].clips[0].id,0,grouped.tracks[0].clips[0].durationSeconds*1.25);
        render(model.snapshot(),name+"-group-stretch");
        auto gap=grouped;gap.tracks[0].clips[1].startSeconds=gap.tracks[0].clips[0].durationSeconds+.12;
        auto gapPcm=render(gap,name+"-group-gap");
        float gapPeak=0;const int gapA=int(std::ceil(gap.tracks[0].clips[0].durationSeconds*48000))+2;
        const int gapB=int(std::floor(gap.tracks[0].clips[1].startSeconds*48000))-2;
        for(int i=gapA;i<gapB&&i<gapPcm.getNumSamples();i++)gapPeak=std::max(gapPeak,std::abs(gapPcm.getSample(0,i)));
        check(name+"_retained_group_gap_silent",gapPcm.getNumSamples()>gapB&&gapPeak<1e-7f);
        model.resetDocument(grouped);model.setNativeVirtualConnection({ids[0]},false,error);
        auto disabledPcm=render(model.snapshot(),name+"-group-disabled");
        check(name+"_disabled_individual_pipeline",engine.diagnosticVirtualTargets().empty());
        float restoredError=0;bool sameSize=combined.getNumSamples()==disabledPcm.getNumSamples();
        if(sameSize)for(int ch=0;ch<2;ch++)for(int i=0;i<combined.getNumSamples();i++)restoredError=std::max(restoredError,std::abs(combined.getSample(ch,i)-disabledPcm.getSample(ch,i)));
        check(name+"_disabled_pcm_matches_original",sameSize&&restoredError<1e-7);
        model.setNativeVirtualConnection({ids[0]},true,error);
        auto again=render(model.snapshot(),name+"-group-reenabled");
        float repeatError=0;sameSize=groupPcm.getNumSamples()==again.getNumSamples();
        if(sameSize)for(int ch=0;ch<2;ch++)for(int i=0;i<again.getNumSamples();i++)repeatError=std::max(repeatError,std::abs(groupPcm.getSample(ch,i)-again.getSample(ch,i)));
        check(name+"_reenabled_pcm_matches",sameSize&&repeatError<1e-7);
        auto vibratoData=grouped;
        for(auto& c:vibratoData.tracks[0].clips)for(auto& n:c.notes){n.vibratoEnabled=true;n.vibratoDepthCents=65;}
        const auto pitchBefore=sharedPitchLines(vibratoData.tracks[0]);
        const auto fades=nativeCrossfadesForEditing(vibratoData.tracks[0]);
        for(const auto& f:fades)if(f.virtualGroup){auto setting=f.setting;setting.enabled=false;vibratoData.tracks[0].nativeCrossfades.push_back(setting);}
        const auto pitchAfter=sharedPitchLines(vibratoData.tracks[0]);bool stablePitch=true;
        for(double t=0;t<1.;t+=.003){const auto* a=pitchBefore.memberFor(ids[0]);const auto* b=pitchAfter.memberFor(ids[0]);
            stablePitch&=a&&b&&std::abs(a->virtualVibratoMidi(t)-b->virtualVibratoMidi(t))<1e-7;}
        check(name+"_crossfade_does_not_reshape_vibrato",stablePitch);
        // Reuse this engine/cache through real model edits, not fresh renderers.
        model.resetDocument(grouped);
        auto currentPcm=std::move(again);
        const auto identity=[&](const ProjectData& d){std::vector<std::uint64_t> hashes;
            for(const auto& c:d.tracks[0].clips)hashes.push_back(AudioEngine::nativeClipWaveformHash(c,d.tracks[0]));return hashes;};
        const auto mutation=[&](const juce::String& label,const auto& edit){
            const auto before=model.snapshot();const auto oldIds=identity(before);const auto oldPeaks=peakStamp();
            const auto scheduled=engine.diagnosticScheduledVirtualRenders();
            edit();const auto after=model.snapshot();const auto newIds=identity(after);
            bool allChanged=oldIds.size()==newIds.size();for(size_t i=0;i<oldIds.size()&&i<newIds.size();i++)allChanged&=oldIds[i]!=newIds[i];
            check(name+label+"_all_peer_wave_keys_changed",allChanged);
            engine.syncProject(after,false);engine.refreshNativeWaveforms();
            bool stale=false;if(const auto waves=engine.nativeClipWaveforms())for(const auto& w:*waves)
                stale|=std::find(oldIds.begin(),oldIds.end(),w.audioHash)!=oldIds.end();
            check(name+label+"_no_old_waveform_while_pending",!stale);
            auto next=render(after,name+label);
            check(name+label+"_new_group_render",engine.diagnosticScheduledVirtualRenders()>scheduled);
            float changed=0;for(int i=0;i<std::min(next.getNumSamples(),currentPcm.getNumSamples());i++)changed=std::max(changed,std::abs(next.getSample(0,i)-currentPcm.getSample(0,i)));
            check(name+label+"_new_audio",changed>1e-6f);
            const auto newPeaks=peakStamp();check(name+label+"_new_peak_values",newPeaks!=oldPeaks&&!newPeaks.empty());
            bool allPublished=true;const auto waves=engine.nativeClipWaveforms();
            for(auto hash:newIds)allPublished&=waves&&std::any_of(waves->begin(),waves->end(),[&](const auto& w){return w.audioHash==hash;});
            check(name+label+"_new_peer_waveforms_published",allPublished);
            const auto count=engine.diagnosticScheduledVirtualRenders();engine.syncProject(after,false);
            check(name+label+"_unchanged_sync_reuses_current",engine.diagnosticScheduledVirtualRenders()==count);
            const double at=.43;const int start=int(std::llround(at*48000));
            engine.setPosition(at);engine.play();juce::AudioBuffer<float> live(2,256);engine.getNextAudioBlock({&live,0,256});engine.stop();
            float difference=0;if(start+256<=next.getNumSamples())for(int i=0;i<256;i++)difference=std::max(difference,std::abs(live.getSample(0,i)-next.getSample(0,start+i)));
            check(name+label+"_live_matches_updated_export",start+256<=next.getNumSamples()&&difference<1e-5f);
            currentPcm=std::move(next);
        };
        const auto targetId=ids[ids.size()-2];NoteData targetNote;
        for(const auto& c:grouped.tracks[0].clips)for(const auto& n:c.notes)if(n.id==targetId)targetNote=n;
        mutation("-edit-pitch",[&]{model.setNotePitchCurve(targetId,{{-.02,targetNote.midiNote+2},{targetNote.durationSeconds*.5,targetNote.midiNote+3},{targetNote.durationSeconds+.02,targetNote.midiNote+2}},true,true);});
        mutation("-edit-note-gain",[&]{model.setNoteGain(targetId,.45f);});
        mutation("-edit-note-envelope",[&]{model.setNoteAmplitudeEnvelope(targetId,{{0,-9},{targetNote.durationSeconds,0}});});
        const auto ownerId=grouped.tracks[0].clips.back().id;const auto ownerDuration=grouped.tracks[0].clips.back().durationSeconds;
        mutation("-edit-clip-envelope",[&]{model.setClipGainEnvelope(ownerId,{{0,-3},{ownerDuration*.6,-12},{ownerDuration,-3}});});
        mutation("-edit-clip-fades",[&]{model.setClipFades(ownerId,.06,.07);});
        auto editable=nativeCrossfadesForEditing(model.snapshot().tracks[0]);
        const auto virtualFade=std::find_if(editable.begin(),editable.end(),[](const auto& f){return f.virtualGroup;});
        check(name+"_group_crossfade_editable",virtualFade!=editable.end());
        if(virtualFade!=editable.end()){
            auto setting=virtualFade->setting;
            mutation("-edit-linear",[&]{setting.smoothstep=false;setting.cosine=false;setting.inPower=setting.outPower=1.;check(name+"_linear_commit",model.setNativeCrossfade(track.id,setting,model.revisionNumber()));});
            mutation("-edit-curve",[&]{setting.cosine=true;setting.inPower=.3;setting.outPower=2.;setting.linked=false;model.setNativeCrossfade(track.id,setting,model.revisionNumber());});
            mutation("-edit-fade-off",[&]{setting.enabled=false;model.setNativeCrossfade(track.id,setting,model.revisionNumber());});
            mutation("-edit-fade-on",[&]{setting.enabled=true;setting.cosine=false;setting.inPower=setting.outPower=.5;model.setNativeCrossfade(track.id,setting,model.revisionNumber());});
            model.save(folder.getChildFile(name+"-edited-group.hjpx"),error);ProjectModel saved;
            check(name+"_edited_group_roundtrip",saved.load(folder.getChildFile(name+"-edited-group.hjpx"),error)&&saved.snapshot().tracks[0].nativeCrossfades==model.snapshot().tracks[0].nativeCrossfades);
        }
        check(name+"_flags_reject_routing",!model.setNotesNativeWcsFlags({targetId},"K2u1",error)&&error.isNotEmpty());
        check(name+"_flags_reject_range",!model.setNotesNativeWcsFlags({targetId},"g51",error)&&error.isNotEmpty());
        for(const auto* flags:{"g30","Mo70","ME70","Mr70","NA70","Mt70"})
            mutation(juce::String("-edit-flag-")+flags,[&]{check(name+"_flags_commit",model.setNotesNativeWcsFlags({targetId},flags,error)&&error.isEmpty());});
        const auto flagData=model.snapshot();bool isolated=true;
        for(const auto& c:flagData.tracks[0].clips)for(const auto& n:c.notes)if(n.id!=targetId)isolated&=n.nativeWcsFlags.isEmpty();
        check(name+"_flags_unselected_unchanged",isolated);
        model.save(folder.getChildFile(name+"-flags.hjpx"),error);ProjectModel flagReload;
        bool loaded=flagReload.load(folder.getChildFile(name+"-flags.hjpx"),error),hasFlag=false;
        const auto savedFlagData=flagReload.snapshot();
        if(loaded)for(const auto& c:savedFlagData.tracks[0].clips)for(const auto& n:c.notes)if(n.id==targetId)hasFlag=n.nativeWcsFlags=="Mt70";
        check(name+"_flags_saved",loaded&&hasFlag);
        model.undo();bool restored=false;
        const auto undoFlagData=model.snapshot();
        for(const auto& c:undoFlagData.tracks[0].clips)for(const auto& n:c.notes)if(n.id==targetId)restored=n.nativeWcsFlags=="NA70";
        check(name+"_flags_undo",restored);model.redo();
        mutation("-clear-flags",[&]{model.setNotesNativeWcsFlags({targetId},{},error);});
        if(algorithm==PitchAlgorithm::wcsK0)
            mutation("-mixed-kernel",[&]{model.setNotesNativeWcsControls({targetId},PitchAlgorithm::wcsK2,std::nullopt,error);});
        const auto curveId=algorithm==PitchAlgorithm::wcsK0?ids.front():targetId;
        mutation("-linear-FLAG",[&]{
            model.setNotesUtauFlagCurveEnabled({curveId},true);
            model.setNoteUtauFlagCurve(curveId,"WCS:g",{{0,-44},{.15,44}});
        });
        mutation("-reshape-FLAG",[&]{model.setNoteUtauFlagCurve(curveId,"WCS:g",{{0,-44},{.15,44,PitchCurveShape::easeIn}});});
        mutation("-reverse-FLAG",[&]{model.setNoteUtauFlagCurve(curveId,"WCS:g",{{0,44},{.15,-44}});});
        mutation("-disable-FLAG",[&]{model.setNotesUtauFlagCurveEnabled({curveId},false);});
        // Queue consecutive edits without waiting; an older completion must
        // never publish peaks under the new key or replace the latest output.
        model.setNoteGain(targetId,.25f);engine.syncProject(model.snapshot(),false);
        model.setNoteGain(targetId,.8f);auto latest=model.snapshot();engine.syncProject(latest,false);
        auto rapid=render(latest,name+"-rapid-latest");
        const auto serial=model.snapshot();engine.syncProject(grouped,false);
        auto fresh=render(serial,name+"-rapid-replay");float rapidError=0;
        if(rapid.getNumSamples()==fresh.getNumSamples())for(int i=0;i<rapid.getNumSamples();i++)rapidError=std::max(rapidError,std::abs(rapid.getSample(0,i)-fresh.getSample(0,i)));
        check(name+"_rapid_edit_latest_wins",rapid.getNumSamples()>0&&rapid.getNumSamples()==fresh.getNumSamples()&&rapidError<1e-7f);
        // Exercise the same model transactions used by the editor. Compare each
        // spelling with the same dry take; a change away from a previous flag
        // by itself would not prove the newly selected flag reached the worker.
        for(bool groupOn : {false,true}){
            const auto& setup=groupOn?grouped:overlap;
            const auto& clip=setup.tracks.front().clips.back();
            const auto& member=*std::max_element(clip.notes.begin(),clip.notes.end(),
                [](const auto& a,const auto& b){ return a.durationSeconds<b.durationSeconds; });
            const auto label=name+(groupOn?"-growl-group":"-growl-single");
            const auto dry=render(setup,label+"-dry");
            const auto dryPeaks=peakStamp();
            std::vector<juce::AudioBuffer<float>> takes;
            const auto diff=[](const auto& a,const auto& b){
                if(!a.getNumSamples() || a.getNumSamples()!=b.getNumSamples())return -1.f;
                float largest=0;
                for(int i=0;i<a.getNumSamples();++i)
                    largest=std::max(largest,std::abs(a.getSample(0,i)-b.getSample(0,i)));
                return largest;
            };
            for(const juce::String key:{"Mg","Mc","MG","MC"}){
                // Numeric suffix keeps differently cased take names distinct on Windows.
                const auto take=label+"-"+juce::String(int(takes.size()))+"-"+key;
                model.resetDocument(setup);
                check(take+"_commit",model.setNotesNativeWcsFlags({member.id},key+"55",error));
                auto wet=render(model.snapshot(),take);
                check(take+"_audible_flag",diff(dry,wet)>1.e-6f);
                const auto wetPeaks=peakStamp();
                check(take+"_wave_updated",!wetPeaks.empty()&&wetPeaks!=dryPeaks);
                if(takes.size()>=2)check(take+"_case_distinct",diff(wet,takes[takes.size()-2])>1.e-6f);
                model.setNotesUtauFlagCurveEnabled({member.id},true);
                model.setNoteUtauFlagCurve(member.id,"WCS:"+key,{{0,0},{member.durationSeconds,95}});
                const auto ramp=render(model.snapshot(),take+"-ramp");
                check(take+"_curve_overrides_static",diff(ramp,wet)>1.e-6f && diff(ramp,dry)>1.e-6f);
                check(take+"_curve_wave_updated",peakStamp()!=wetPeaks);
                // Compare playback inside the edited note against this export.
                const double at=clip.startSeconds+member.startSeconds+member.durationSeconds*.5;
                engine.setPosition(at);
                const int start=int(std::llround(engine.position()*48000));
                engine.play();
                juce::AudioBuffer<float> live(2,256);engine.getNextAudioBlock({&live,0,256});engine.stop();
                bool match=start>=0 && start+256<=ramp.getNumSamples() && live.getMagnitude(0,0,256)>1.e-6f;
                for(int i=0;i<256&&match;++i)match=std::abs(live.getSample(0,i)-ramp.getSample(0,start+i))<1.e-5f;
                check(take+"_playback_matches_export",match);
                model.setNotesUtauFlagCurveEnabled({member.id},false);
                check(take+"_off_restores_static",diff(render(model.snapshot(),take+"-off"),wet)==0.f);
                takes.push_back(std::move(wet));
            }
        }

    }
    engine.releaseResources();
    // Exercise complete float pitch and nonlinear source clocks with measurable harmonics.
    constexpr int rate=44100;juce::AudioBuffer<float> source(1,rate*2);
    for(int i=0;i<source.getNumSamples();++i){const double t=i/double(rate);float value=0;
        for(int h=1;h<=8;++h)value+=(float)(.08/h*std::sin(juce::MathConstants<double>::twoPi*220*h*t));
        source.setSample(0,i,value);}
    save("tone-source.wav",source,rate);
    backend::Mld5FileRenderRequest toneRequest;
    std::vector<juce::AudioBuffer<float>> references;
    for(const auto backend:{backend::PitchRenderBackend::wcsK0,backend::PitchRenderBackend::wcsK1,backend::PitchRenderBackend::wcsK2,backend::PitchRenderBackend::wcsHF}){
        backend::Mld5FileRenderRequest req;req.pitchBackend=backend;req.framePeriodMs=5;req.targetDurationSeconds=2.5;
        req.timeMap={{0,0},{.5,.3},{1.5,1.6},{2.5,2.}};
        for(int i=0;i<=500;++i)req.targetMidi.push_back(float(69.+12.*std::log2(330./440.)+.8*std::sin(i*.005*juce::MathConstants<double>::twoPi*3)));
        juce::String issue;auto pcm=backend::WcsNativeRenderer::render(source,rate,110250,req,[]{return false;},issue);
        const juce::String name=backend==backend::PitchRenderBackend::wcsK0?"K0":backend==backend::PitchRenderBackend::wcsK1?"K1":backend==backend::PitchRenderBackend::wcsK2?"K2":"HF";
        check(name+"_float_pitch_duration",issue.isEmpty()&&pcm.getNumSamples()==110250);
        if(pcm.getNumSamples())save(name+"-tone.wav",pcm,rate);
        references.push_back(std::move(pcm));
        toneRequest=req;
        std::cout<<"tone_error="<<issue<<std::endl;
    }
    TrackData toneTrack;toneTrack.pitchAlgorithm=PitchAlgorithm::wcsHF;
    ClipData toneClip;toneClip.durationSeconds=2.5;
    for(auto k:{PitchAlgorithm::wcsK0,PitchAlgorithm::wcsK1,PitchAlgorithm::wcsK2,PitchAlgorithm::wcsHF}){
        NoteData n;n.id=juce::String(toneClip.notes.size()+1);n.startSeconds=toneClip.notes.size()*.625;
        n.durationSeconds=.625;n.nativeWcsKernel=k;toneClip.notes.push_back(n);
    }
    auto planned=AudioEngine::diagnosticNativeRequest(toneClip,toneTrack);
    toneClip.notes[1].nativeWcsFlags="Mo19g7";toneClip.notes[1].nativeWcsCurveEnabled=true;
    toneClip.notes[1].utauFlagCurves={{"WCS:g",{{0,-40},{.5,40}}},{"WCS:Mt",{{0,30},{.5,-30}}}};
    const auto controls=AudioEngine::diagnosticNativeRequest(toneClip,toneTrack).nativeWcsFlags;
    check("note_local_curve_time_and_static_flags",controls[100][0]==0&&std::abs(controls[150][0]+20)<.01
        &&std::abs(controls[200][0]-20)<.01&&controls[150][7]==19&&std::abs(controls[150][8]-15)<.01&&controls[300][0]==0);
    toneClip.notes[1].nativeWcsCurveEnabled=false;
    check("curve_off_restores_static_text",AudioEngine::diagnosticNativeRequest(toneClip,toneTrack).nativeWcsFlags[150][0]==7);
    check("note_kernel_plan",planned.wcsKernelSpans.size()==4&&!planned.preserveUneditedSource);
    toneRequest.wcsKernelSpans=planned.wcsKernelSpans;
    juce::String mixedError;
    auto mixedPcm=backend::WcsNativeRenderer::render(source,rate,110250,toneRequest,[]{return false;},mixedError);
    bool matches=mixedPcm.getNumSamples()==110250&&mixedError.isEmpty();
    for(size_t j=0;j<references.size()&&matches;j++){
        matches=references[j].getNumSamples()==110250;
        for(int i=int((j*.625+.02)*rate);matches&&i<int(((j+1)*.625-.02)*rate);i++)
            matches=std::abs(mixedPcm.getSample(0,i)-references[j].getSample(0,i))<1e-6;
    }
    check("four_note_kernels_match_individual_audio",matches);
    std::cout<<"wcs_native_ok="<<ok<<";checks="<<checks<<std::endl;return ok;
}
}
