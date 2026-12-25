#pragma once
#include "../backend/WcsK0Compatibility.h"
#include "../backend/WcsNativeFlags.h"
namespace hachi {
inline bool runWcsCaseSmoke(const juce::File& folder)
{
    if(folder.exists()||folder.createDirectory().failed())return false;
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
}
