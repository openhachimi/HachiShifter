#pragma once
#include "FlatPitchTargetSmoke.h"
#include "../NativeF0Editor.h"
#include "../NativePitchVoicingDisplay.h"
#include "../backend/Mld5Renderer.h"

namespace hachi
{
inline bool runNativeF0RepairSmoke(const juce::File& folder)
{
    bool ok=true;
    auto check=[&](const char* key,bool value){ok&=value;std::cout<<"f0_"<<key<<"="<<value<<std::endl;};
    auto source=folder.getChildFile("missing-fundamental.wav");
    juce::AudioBuffer<float> pcm(1,24000);pcm.clear();
    for (int i=0;i<19200;++i)
    {
        const double a=juce::MathConstants<double>::twoPi*180*i/48000.;
        pcm.setSample(0,i,float(.24*std::sin(a*2)+.23*std::sin(a*3)+.20*std::sin(a*4)));
    }
    auto stream=source.createOutputStream();
    if(!stream)return false;
    stream->setPosition(0);stream->truncate();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(),48000,1,16,{},0));
    if(!writer)return false;
    stream.release(); if(!writer->writeFromAudioSampleBuffer(pcm,0,24000))return false; writer.reset();
    ClipData clip;clip.id="F0-audio";clip.sourceFile=source;
    clip.durationSeconds=clip.sourceDurationSeconds=.5;
    NoteData n;n.id="missing";n.durationSeconds=.4;n.consonantSeconds=0;
    n.midiNote=57;n.sourceMidiCenter=57;n.nativeUnpitched=true;n.sourcePitchMeasured=true;
    n.utauAutoPitchTransition=false;
    n.contour={{0,0,0,false},{.4,0,0,false}};
    NoteData rest=n;rest.startSeconds=.4;rest.durationSeconds=.1;rest.id="silent";
    rest.contour.back().timeSeconds=.1;
    clip.notes={n,rest};
    const auto recovered=nativeF0::analyse(clip,n,NativeF0Mode::weak);
    const auto hz=nativeF0::toHz(recovered.curve.at(.5));
    std::cout<<"estimated_hz="<<hz<<std::endl;
    check("missing_fundamental",recovered.error.isEmpty() && std::abs(hz-180.)<2.);
    check("no_borrowed_silence",nativeF0::analyse(clip,rest,NativeF0Mode::weak).error.isNotEmpty());
    check("gap_needs_two_anchors",nativeF0::analyse(clip,n,NativeF0Mode::gaps).error.isNotEmpty());
    NoteData partial=n;partial.nativeUnpitched=false;partial.sourceMidiCenter=nativeF0::toMidi(180);
    partial.contour={{0,0,0,true},{.15,0,0,true},{.2,0,0,false},{.25,0,0,true},{.4,0,0,true}};
    const auto gap=nativeF0::analyse(clip,partial,NativeF0Mode::gaps);
    check("bounded_gap",gap.error.isEmpty() && std::abs(gap.curve.at(.5)-partial.sourceMidiCenter)<.01);
    NativeF0Curve draw{NativeF0Mode::manual,false,{{0,51},{.5,53},{1.,54}}};
    const auto guided=nativeF0::analyse(clip,n,NativeF0Mode::manual,draw);
    check("guided_search",guided.error.isEmpty() && std::abs(nativeF0::toHz(guided.curve.at(.5))-180)<2);
    TrackData track;track.id="vocal";track.pitchAlgorithm=PitchAlgorithm::mld5;track.clips={clip};
    ProjectData data;data.tracks={track};
    ProjectModel model;model.replace(data);
    const auto original=AudioEngine::nativeClipWaveformHash(clip,track);
    I18n strings;PianoRollComponent roll(model,strings);
    roll.setFocusedTrack(track.id);roll.setFocusedClip(clip.id);roll.diagnosticRefresh();
    const auto menu=roll.diagnosticEnabledNoteMenuIds(n.id);
    bool offered=true;
    for(int k=0;k<5;++k)offered&=std::find(menu.begin(),menu.end(),nativeF0::firstItem+k)!=menu.end();
    check("five_choices",offered);
    const auto ticks=[](const NoteData& note){
        auto items=nativeF0::menu(note);
        int mask=0;
        for(juce::PopupMenu::MenuItemIterator it(items);it.next();)
            if(it.getItem().isTicked && it.getItem().itemID>=nativeF0::firstItem)
                mask|=1<<(it.getItem().itemID-nativeF0::firstItem);
        return mask;
    };
    const auto layout=[](const NoteData& note,bool defaultAstra,bool astra)
    {
        auto items=nativeF0::menu(note,defaultAstra);
        int i=0,checks=0;
        for(juce::PopupMenu::MenuItemIterator it(items);it.next();++i)
        {
            const auto& item=it.getItem();
            if(i==0 && (item.itemID!=nativeF0::astraItem || item.text!="AstraF0" || item.isTicked!=astra))return false;
            if(i==1 && (item.itemID!=nativeF0::fcpeItem || item.text!="FCPE" || item.isTicked==astra))return false;
            if(i==2 && !item.isSeparator)return false;
            if(i>=3 && item.itemID!=nativeF0::firstItem+i-3)return false;
            if(item.isTicked)++checks;
        }
        return i==8 && checks==2;
    };
    check("detector_layout_and_default",layout(n,true,true)&&layout(n,false,false)
        &&std::find(menu.begin(),menu.end(),nativeF0::astraItem)!=menu.end()
        &&std::find(menu.begin(),menu.end(),nativeF0::fcpeItem)!=menu.end());
    auto marked=n;marked.pitchDetector=NativePitchDetector::fcpe;
    check("detector_independent_from_repair",layout(marked,true,false)&&ticks(marked)==1);
    check("original_default",ticks(n)==1 && !n.sourceF0);
    for (auto mode:{NativeF0Mode::manual,NativeF0Mode::forced})
    {
        NativeF0Curve applied;
        nativeF0::Editor panel(n,mode,[&](NativeF0Curve c,bool){applied=std::move(c);});
        juce::TextButton* apply=nullptr;
        for(auto* child:panel.getChildren())
        {
            if(auto* button=dynamic_cast<juce::TextButton*>(child))
                if(button->getButtonText()==I18n::uiText("dialog.apply"))apply=button;
            if(auto* text=dynamic_cast<juce::TextEditor*>(child))
            {
                text->setText(mode==NativeF0Mode::manual?"200":"5",false);
                text->onReturnKey();
            }
        }
        if(mode==NativeF0Mode::manual)
        {
            auto event=[&](float x,float y){
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),{x,y},
                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,&panel,&panel,
                    juce::Time::getCurrentTime(),{260.f,170.f},juce::Time::getCurrentTime(),1,true);
            };
            panel.mouseDown(event(260,170)); panel.mouseDrag(event(396,145));
        }
        if(apply) apply->onClick();
        check(mode==NativeF0Mode::manual?"manual_editor_draw":"period_entry_ms",
            applied.valid() && applied.mode==mode && std::abs(nativeF0::toHz(applied.at(0))-200.)<.1 &&
            (mode==NativeF0Mode::manual?applied.at(.5)>applied.at(0)+1:applied.at(.5)==applied.at(0)));
    }
    check("activate_missing",model.setNativeSourceF0(n.id,recovered.curve));
    auto lane=model.snapshot().tracks.front();
    check("only_clicked_note",!lane.clips[0].notes[0].nativeUnpitched && lane.clips[0].notes[1].nativeUnpitched
        && !lane.clips[0].notes[1].sourceF0 && ticks(lane.clips[0].notes[0])==2);
    check("waveform_invalidated",original!=AudioEngine::nativeClipWaveformHash(lane.clips[0],lane));
    if(lane.clips[0].notes[0].sourceF0)ok &= runFlatPitchTargetSmoke(folder,lane,pcm);
    const auto request=AudioEngine::diagnosticNativeRequest(lane.clips[0],lane);
    backend::Mld5RenderRequest r;r.input=&pcm;r.sampleRate=48000;r.sourceMidi=request.sourceMidi;r.targetMidi=request.targetMidi;
    r.targetSamples=24000;r.exportMix=true;r.mld5UseNativeGrid=true;
    const auto result=backend::Mld5Renderer{}.render(r);
    double outputHz=0;
    if(result.getNumSamples()==24000)
    {
        std::vector<float> decimated;
        for(int i=0;i<24000;i+=4)decimated.push_back(result.getSample(0,i));
        nativeF0::Probe probe;
        outputHz=nativeF0::toHz(probe.measure(decimated,12000,2400));
    }
    std::cout<<"mld5_output_hz="<<outputHz<<std::endl;
    check("mld5_real_pitch_shift",std::abs(outputHz-220.)<6);
    check("restore_from_menu",([&]{
        model.dispatchPendingMessages();roll.diagnosticRefresh();roll.applyNoteMenuChoice(n.id,nativeF0::firstItem,0,{});
        const auto restored=model.snapshot().tracks[0];
        return restored.clips[0].notes[0].nativeUnpitched && !restored.clips[0].notes[0].sourceF0
            && AudioEngine::nativeClipWaveformHash(restored.clips[0],restored)==original;
    })());
    model.undo();
    check("undo_returns_to_recovered",ticks(model.snapshot().tracks[0].clips[0].notes[0])==2);
    check("manual",model.setNativeSourceF0(n.id,draw));
    check("retune",model.setNotePitchCurve(n.id,{{0,61},{.4,64}},true,false,true));
    auto tuned=model.snapshot().tracks[0];
    const auto tunedRequest=AudioEngine::diagnosticNativeRequest(tuned.clips[0],tuned);
    check("target_does_not_move_source",std::abs(tunedRequest.sourceMidi.at(40)-53)<.001 && tunedRequest.targetMidi.at(40)>61);
    NativeF0Curve fixed{NativeF0Mode::forced,false,{{0.,55.f},{1.,55.f}}};
    check("force",model.setNativeSourceF0(n.id,fixed));
    auto forced=model.snapshot().tracks[0];
    const auto forcedRequest=AudioEngine::diagnosticNativeRequest(forced.clips[0],forced);
    check("source_does_not_move_target",forcedRequest.targetMidi==tunedRequest.targetMidi && forcedRequest.sourceMidi.at(40)==55
        && ticks(forced.clips[0].notes[0])==16 && !forced.clips[0].notes[0].contour[0].voiced);
    for(auto mode:{PitchAlgorithm::mld3,PitchAlgorithm::mld3Smooth,PitchAlgorithm::mld5,PitchAlgorithm::world,
                   PitchAlgorithm::nsfHifigan,PitchAlgorithm::wcsHF,PitchAlgorithm::wcsHN,PitchAlgorithm::psola,PitchAlgorithm::speech})
    {
        forced.pitchAlgorithm=mode;
        const auto test=AudioEngine::diagnosticNativeRequest(forced.clips[0],forced);
        const auto name="route_"+std::to_string(int(mode));
        check(name.c_str(),mode==PitchAlgorithm::speech?test.sourceMidi.at(40)==0 && test.targetMidi.at(40)==0
            :test.sourceMidi.at(40)==55 && test.targetMidi.at(40)>61 && test.sourceMidi.at(90)==0);
    }
    const auto file=folder.getChildFile("repair.hjpx");juce::String error;
    ProjectModel reopened;
    const auto saved=model.save(file,error)&&reopened.load(file,error);
    check("saved",saved);
    if(saved)
    {
        const auto after=reopened.snapshot().tracks[0];
        const auto afterRequest=AudioEngine::diagnosticNativeRequest(after.clips[0],after);
        check("reload_corrected_curve",ticks(after.clips[0].notes[0])==16 && afterRequest.sourceMidi==forcedRequest.sourceMidi
            && afterRequest.targetMidi==forcedRequest.targetMidi);
        check("reset_after_reload",reopened.setNativeSourceF0(n.id,{}) && reopened.snapshot().tracks[0].clips[0].notes[0].nativeUnpitched);
    }
    model.setNativeSourceF0(n.id,draw);
    const auto right=model.splitNote(n.id,.2);
    const auto split=model.snapshot().tracks[0].clips[0].notes;
    check("split",right.isNotEmpty() && split.size()==3 && split[0].sourceF0 && split[1].sourceF0
        && split[0].sourceF0->at(1)==53 && split[1].sourceF0->at(0)==53);
    data.tracks[0].trackType=TrackType::utau;data.tracks[0].pitchAlgorithm=PitchAlgorithm::utau;
    model.replace(data);model.dispatchPendingMessages();roll.diagnosticRefresh();
    const auto other=roll.diagnosticEnabledNoteMenuIds(n.id);
    check("voicebank_excluded",std::find(other.begin(),other.end(),nativeF0::firstItem)==other.end()&&!model.setNativeSourceF0(n.id,draw));
    data.tracks[0].trackType=TrackType::diffSinger;
    model.replace(data);model.dispatchPendingMessages();roll.diagnosticRefresh();
    const auto ds=roll.diagnosticEnabledNoteMenuIds(n.id);
    check("diffsinger_excluded",std::find(ds.begin(),ds.end(),nativeF0::firstItem)==ds.end()&&!model.setNativeSourceF0(n.id,draw));
    return ok;
}
}
