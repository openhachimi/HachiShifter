#pragma once
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"
#include "../ClipParts.h"
#include "../I18n.h"
#include <iostream>

namespace hachi
{
// Cold-load the cache-on fixture (not a model clone or a regenerated score).
// This is the real host mixer callback without a hardware device or listening claim.
inline bool runMld5LiveViewAcceptance(const juce::File& projectFile,const juce::File& out)
{
    if(!projectFile.existsAsFile() || out.exists() || !out.createDirectory().wasOk()) return false;
    juce::String error,log; bool ok=true;
    auto record=[&](const juce::String& s){log<<s<<"\n";std::cout<<s<<std::endl;out.getChildFile("checks.txt").replaceWithText(log);};
    auto check=[&](const char* label,bool pass){ok &= pass;record(juce::String(label)+(pass?"=PASS":"=FAIL"));return pass;};
    const auto projectHash=juce::SHA256(projectFile).toHexString();
    ProjectModel model;if(!check("cold_load",model.load(projectFile,error)))return false;
    const auto data=model.snapshot();std::map<juce::String,juce::String> hashes;
    if(!check("one_native_grid_track",data.tracks.size()==1 && data.tracks[0].pitchAlgorithm==PitchAlgorithm::mld5 && data.tracks[0].mld5UseNativeGrid))return false;
    const auto& track=data.tracks[0];juce::String parentId;int matches=0;double start=0,end=0;
    for(const auto& parent:track.clips)for(const auto& owner:expandedClipParts(parent)){
        if(!check("source_present",owner.sourceFile.existsAsFile()))return false;
        hashes[owner.sourceFile.getFullPathName()]=juce::SHA256(owner.sourceFile).toHexString();
        for(const auto& n:owner.notes)if(n.id=="n2" && n.nativeMaterialPitchVersion==1 && n.modulation==.65f && n.drift==.45f){
            ++matches;parentId=parent.id; start=owner.startSeconds+n.startSeconds;end=start+n.durationSeconds;
        }
    }
    if(!check("unique_edited_binding",matches==1 && !hashes.empty()))return false;
    const auto request=AudioEngine::diagnosticPreparedNativeTargetMidi(data,"n2");
    I18n strings;PianoRollComponent roll(model,strings);roll.setBounds(0,0,2000,2300);roll.setPixelsPerSecond(1000);roll.setRowHeight(48);
    roll.setFocusedTrack(track.id);roll.setFocusedClip(parentId);roll.setShowOriginalPitchLine(false);roll.setShowNativeWaveforms(false);
    roll.setShowNativeRenderedWaveforms(false);roll.setShowWaveforms(false);roll.setShowLyrics(false);roll.setShowEnvelope(false);roll.setShowNoteLabels(false);roll.diagnosticRefresh();
    // Real pitch-only ink via paired paints; the scalar accessor alone has no UV mask.
    const int left=int(std::floor(roll.diagnosticEdgeX(start)))-3,top=int(std::floor(roll.diagnosticYForMidi(70)));
    const juce::Rectangle<int> area(left,top,int(std::ceil(roll.diagnosticEdgeX(end)))-left+4,240);
    roll.setShowPitchLine(true);const auto on=roll.createComponentSnapshot(area);roll.setShowPitchLine(false);const auto off=roll.createComponentSnapshot(area);roll.setShowPitchLine(true);
    if(!check("painted_both_states",on.isValid() && off.isValid() && on.getBounds()==off.getBounds() && on.getBounds()==area.withPosition(0,0)))return false;
    int voiced=0,misses=0,uv=0,uvInk=0;double maxCents=0;
    for(std::size_t i=1;i+1<request.size();++i){const auto [t,midi]=request[i];if(t<=start || t>=end)continue;
        const auto x=juce::roundToInt(roll.diagnosticEdgeX(t))-left;
        if(x<0 || x>=on.getWidth()){check("paint_time_in_bounds",false);continue;}
        auto changed=[&](int y){return on.getPixelAt(x,y)!=off.getPixelAt(x,y);};
        if(midi>0 && request[i-1].second>0 && request[i+1].second>0){++voiced;
            const auto shown=roll.diagnosticPitchLineAt("n2",t);if(!shown || !std::isfinite(*shown)){++misses;continue;}
            maxCents=std::max(maxCents,100.*std::abs(double(*shown)-midi));
            const int y=juce::roundToInt(roll.diagnosticYForMidi(midi))-top;
            bool ink=false;for(int yy=std::max(0,y-2);yy<=std::min(on.getHeight()-1,y+2);++yy)ink|=changed(yy);if(!ink)++misses;
        }else if(midi==0 && request[i-1].second==0 && request[i+1].second==0){++uv;for(int y=0;y<on.getHeight();++y)if(changed(y)){++uvInk;break;}}
    }
    record("voicedInterior="+juce::String(voiced)+" inkMiss="+juce::String(misses)+" maxTargetCents="+juce::String(maxCents,6)+" uvInterior="+juce::String(uv)+" uvColumnsWithInk="+juce::String(uvInk));
    check("displayed_v1_target_and_uv_gap",voiced>10 && misses==0 && maxCents<=1.0 && uv>0 && uvInk==0);
    constexpr int rate=48000,blockSize=512; AudioEngine engine(false);engine.prepareToPlay(blockSize,rate);engine.syncProject(data);
    const auto deadline=juce::Time::getMillisecondCounterHiRes()+60000.;while(auto progress=engine.renderProgress()){if(*progress>=.999 || juce::Time::getMillisecondCounterHiRes()>=deadline)break;juce::Thread::sleep(10);}
    const auto progress=engine.renderProgress();const auto backend=engine.activeRenderBackends();record("backend="+backend);
    if(!check("v6_prepared",(!progress || *progress>=.999) && engine.activeRenderWarnings().isEmpty() && backend.contains("v6-native-grid")))return false;
    // Start exactly on a nonzero integral sample to avoid automatic score preroll.
    constexpr int begin=12000,length=45000;constexpr double from=double(begin)/rate,to=double(begin+length)/rate;
    juce::AudioBuffer<float> live(2,length);live.clear();engine.stop();engine.setPlayUntil(0);engine.setPosition(from);engine.play();
    if(!check("transport_origin",engine.position()==from))return false;
    for(int at=0;at<length;at+=blockSize)engine.getNextAudioBlock({&live,at,std::min(blockSize,length-at)});
    check("transport_advanced",std::abs(engine.position()-to)<.5/rate);engine.stop();
    const auto file=out.getChildFile("offline.wav");WavExportOptions format;format.channels=2;format.sampleRate=rate;format.bitDepth=24;
    if(!check("offline_render",engine.exportWav(file,error,{},from,to,format))){record(error);return false;}
    juce::AudioFormatManager fm;fm.registerBasicFormats();std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if(!check("offline_format",reader && reader->numChannels==2 && reader->bitsPerSample==24 && reader->sampleRate==rate && reader->lengthInSamples==length))return false;
    juce::AudioBuffer<float> disk(2,length);if(!reader->read(&disk,0,length,0,true,true))return false;
    double peak=0,maxDiff=0;bool finite=true;for(int c=0;c<2;++c)for(int i=0;i<length;++i){const double x=live.getSample(c,i),y=disk.getSample(c,i);finite &=std::isfinite(x)&&std::isfinite(y);peak=std::max(peak,std::abs(x));maxDiff=std::max(maxDiff,std::abs(x-y));}
    record("live_peak="+juce::String(peak,8)+" max_stereo_diff_24bit_LSB="+juce::String(maxDiff*8388608.,6));check("callback_equals_offline_within_quantization",finite && peak>.001 && maxDiff<=1.5/8388608.);
    bool same=juce::SHA256(projectFile).toHexString()==projectHash;for(const auto& [path,h]:hashes)same &=juce::SHA256(juce::File(path)).toHexString()==h;
    check("cold_project_and_physical_sources_unchanged",same);record("hardware device and subjective listening NOT tested");return ok;
}
}
