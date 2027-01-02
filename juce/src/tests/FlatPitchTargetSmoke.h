#pragma once
#include "../FlatPitchHost.h"
#include "../NativeF0Analysis.h"
#include "../backend/Mld5Renderer.h"

namespace hachi
{
// Feed the same packed target format as the plugin through the real host.
// The fixture has a 400 ms voiced region followed by a 100 ms silent region.
inline bool runFlatPitchTargetSmoke(const juce::File& folder, TrackData lane,
                                    const juce::AudioBuffer<float>& pcm)
{
    bool ok=true;
    auto check=[&](const char* name,bool pass)
    {
        ok&=pass;std::cout<<"flatpitch_"<<name<<"="<<pass<<std::endl;
    };
    auto capture=[](flatpitch::Exchange& x){
        auto q=flatpitch::message("request");
        q.getDynamicObject()->setProperty("op","capture");
        q.getDynamicObject()->setProperty("scope","auto");
        return x.request(q);
    };
    auto apply=[](flatpitch::Exchange& x,const juce::var& score,const std::vector<float>& points){
        auto q=flatpitch::message("request");auto* d=q.getDynamicObject();
        d->setProperty("op","apply");d->setProperty("ticket",score["ticket"]);d->setProperty("confirmed",true);
        d->setProperty("midi",juce::Base64::toBase64(points.data(),points.size()*sizeof(float)));
        return x.request(q)["kind"].toString()=="applied";
    };
    auto& note=lane.clips[0].notes[0];
    auto& rest=lane.clips[0].notes[1];
    note.label="RR"; // This is just a label on a recording.
    note.vibratoEnabled=note.vibratoRealLine=note.robustPitchCurve=true;
    const auto near=[](float a,float b){return std::abs(a-b)<.00002f;};
    for(bool previouslyEdited:{false,true})
    {
        note.pitchUserAuthored=previouslyEdited;
        ProjectData project;project.tracks={lane};ProjectModel m;m.resetDocument(project);
        flatpitch::Focus focus{lane.id,{note.id},false};
        flatpitch::Exchange x(m,[&]{return focus;});
        const auto score=capture(x);
        if(int(score["points"])!=81){check("capture_native",false);return false;}
        std::vector<float> preview(81,58.f);
        for(int i=0;i<16;++i)preview[i]+=float(.3*std::sin(i*.37));
        check("apply_native",apply(x,score,preview));
        const auto snapshot=m.snapshot();
        const auto& out=snapshot.tracks[0].clips[0].notes.front();
        const auto rendered=AudioEngine::diagnosticNativeTargetMidi(snapshot,0,0);
        const auto request=AudioEngine::diagnosticNativeRequest(snapshot.tracks[0].clips[0],snapshot.tracks[0]);
        double maxCents=0;
        for(std::size_t i=0;i<80 && i<rendered.size();++i)
            maxCents=std::max(maxCents,100.*std::abs(rendered[i]-preview[i]));
        std::cout<<"flatpitch_peak_cents="<<maxCents<<std::endl;
        check(previouslyEdited?"manual_target_matches":"fresh_target_matches",rendered.size()>=80 && maxCents<.002);
        check("no_double_expression",out.pitchUserAuthored && !out.vibratoEnabled && !out.vibratoRealLine
              && !out.robustPitchCurve && out.sourceF0 && near(out.sourceF0->at(.5),note.sourceF0->at(.5)));
        if(!previouslyEdited && rendered.size()>=80)
        {
            backend::Mld5RenderRequest r;r.input=&pcm;r.sampleRate=48000;r.sourceMidi=request.sourceMidi;r.targetMidi=rendered;
            r.targetSamples=24000;r.exportMix=true;r.mld5UseNativeGrid=true;
            const auto wave=backend::Mld5Renderer{}.render(r);
            std::vector<float> samples;
            for(int j=0;j<wave.getNumSamples();j+=4)samples.push_back(wave.getSample(0,j));
            nativeF0::Probe probe;
            const double actual=nativeF0::toHz(probe.measure(samples,12000,2400));
            std::cout<<"flatpitch_target_hz="<<nativeF0::toHz(58)<<" output_hz="<<actual<<std::endl;
            check("mld5_output",std::abs(actual-nativeF0::toHz(58))<4.);
        }
        ProjectModel reopened;juce::String error;
        const auto file=folder.getChildFile(previouslyEdited?"hand.hjpx":"plain.hjpx");
        check("reopen",m.save(file,error)&&reopened.load(file,error)
              && AudioEngine::diagnosticNativeTargetMidi(reopened.snapshot(),0,0)==rendered);
        check("undo",m.undo()&&!m.canUndo() && m.snapshot().tracks[0].clips[0].notes[0].vibratoEnabled
              && m.snapshot().tracks[0].clips[0].notes[0].robustPitchCurve);
    }
    lane.trackType=TrackType::utau;lane.pitchAlgorithm=PitchAlgorithm::utau;
    note.label="a";note.sourceF0.reset();note.nativeUnpitched=false;
    note.vibratoEnabled=note.vibratoRealLine=note.robustPitchCurve=false;
    for(auto& p:note.contour)p.voiced=true;
    rest.label=" rR ";rest.nativeUnpitched=false;
    for(auto& p:rest.contour)p.voiced=true;
    for (auto mode:{UtauMode::classic,UtauMode::jie,UtauMode::mou})
    {
        lane.utauMode=mode;
        ProjectData project;project.tracks={lane};ProjectModel m;m.resetDocument(project);
        flatpitch::Focus focus{lane.id,{rest.id},false};
        flatpitch::Exchange x(m,[&]{return focus;});
        check("rest_only_rejected",capture(x)["error"].toString()=="noPitchedSelection");
        focus.selection.clear();
        auto score=capture(x);
        check("no_rest_context",int(score["targets"])==1 && int(score["skipped"])==1
              && score["notes"].size()==1 && int(score["points"])==81);
        check("utau_apply",apply(x,score,std::vector<float>(81,60.f)));
        auto changed=m.snapshot().tracks[0].clips[0].notes;
        check("rest_untouched",changed[0].contour[0].hasManualTarget && !changed[1].contour[0].hasManualTarget
              && m.undo() && !m.canUndo());
    }
    return ok;
}
}
