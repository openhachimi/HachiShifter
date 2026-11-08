#pragma once
#include "../NativeSharedEnvelope.h"
namespace hachi
{
// Edge fade handles on native sample notes (FL Studio / Reaper style):
// dragging the small handle at a note's top-left/right corner fades that note
// only. Linked neighbours share one gain line and must not change.
inline bool runNativeFadeHandleSmoke(const juce::File& folder)
{
    folder.createDirectory();bool ok=true;int checks=0;
    const auto check=[&](const char* key,bool pass){ok &= pass;++checks;std::cout<<key<<'='<<pass<<std::endl;};
    const auto source=folder.getChildFile("source.wav");juce::AudioBuffer<float> buffer(1,57600);
    for(int i=0;i<57600;++i)buffer.setSample(0,i,static_cast<float>(.24*std::sin(i*2*juce::MathConstants<double>::pi*220/48000)));
    {
        juce::WavAudioFormat wav;auto stream=source.createOutputStream();if(stream){stream->setPosition(0);stream->truncate();}
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(),48000,1,24,{},0));if(!writer)return false;
        stream.release();check("source_written",writer->writeFromAudioSampleBuffer(buffer,0,57600));
    }
    ClipData clip;clip.id="audio";clip.startSeconds=2;clip.durationSeconds=2;clip.sourceDurationSeconds=1.2;clip.sourceFile=source;
    clip.sourceTimeMap={{0,0},{.3,.2},{.8,.4},{1.6,.9},{2,1.2}};
    const double boundaries[]={0,.3,.8,1.6,2};
    for(int i=0;i<4;++i)
    {
        NoteData n;n.id="n"+juce::String(i);n.label="baip";n.startSeconds=boundaries[i];n.durationSeconds=boundaries[i+1]-boundaries[i];
        n.midiNote=n.sourceMidiCenter=57;n.sourcePitchMeasured=true;
        n.amplitudeEnvelope={{0,-1},{n.durationSeconds,0}};
        for(int k=0;k<=static_cast<int>(std::round(n.durationSeconds/.005));++k)n.contour.push_back({k*.005,0,0,true});
        bindNativeNoteSource(n,clip);clip.notes.push_back(n);
    }
    TrackData track;track.id="native";track.pitchAlgorithm=PitchAlgorithm::world;track.normalizeVolume=false;track.allowNativeAudioOverlap=true;track.clips={clip};
    ProjectData data;data.tracks={track};ProjectModel model;model.replace(data);model.setNotesConnection({"n0","n1","n2","n3"},true);

    // Effective gain (dB) a note is rendered with at a note-local time, exactly
    // as the native renderer reads it: shared line for linked notes, own envelope otherwise.
    const auto gainAt=[](const ProjectData& d,const juce::String& id,double local)->float
    {
        for(const auto& t:d.tracks)
        {
            const auto shared=nativeSharedEnvelopes(t);
            for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)
            {
                if(const auto found=shared.find(id);found!=shared.end())
                    return nativeEnvelopeDbAt(*found->second.points,c.startSeconds+n.startSeconds+local);
                return nativeEnvelopeDbAt(n.amplitudeEnvelope,local);
            }
        }
        return -999.f;
    };
    const auto noteOf=[](const ProjectData& d,const juce::String& id)->NoteData{
        for(const auto& t:d.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)return n;return {};};
    const auto sameGain=[&](const ProjectData& a,const ProjectData& b,const juce::String& id){
        const auto dur=noteOf(a,id).durationSeconds;
        for(double t=0;t<=dur;t+=.005)if(std::abs(gainAt(a,id,t)-gainAt(b,id,t))>.05f)return false;return true;};
    const auto linked=model.snapshot();
    check("neighbours_share_one_gain_line",nativeSharedEnvelopes(linked.tracks[0]).count("n1")==1);

    I18n strings;PianoRollComponent roll(model,strings);roll.setFocusedTrack("native");roll.setFocusedClip("audio");
    roll.setTool(PianoRollComponent::Tool::note);roll.setPixelsPerSecond(240);roll.setRowHeight(24);roll.setSize(1400,roll.getHeight());roll.diagnosticRefresh();
    const auto event=[](juce::Component& c,juce::Point<float> at,juce::Point<float> down,int mods){
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,juce::ModifierKeys(mods),0,0,0,0,0,
            &c,&c,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),1,at!=down);};
    const auto drag=[&](const juce::String& id,bool fadeIn,float dx,const char* previewKey)->bool{
        const auto handle=roll.diagnosticNativeFadeHandle(id,fadeIn);if(!handle)return false;
        const auto begin=*handle,end=begin.translated(dx,0);const auto revision=model.revisionNumber();
        const auto mods=juce::ModifierKeys::leftButtonModifier;
        roll.mouseDown(event(roll,begin,begin,mods));roll.mouseDrag(event(roll,end,begin,mods));
        check(previewKey,model.revisionNumber()==revision);
        roll.mouseUp(event(roll,end,begin,mods));model.dispatchPendingMessages();roll.diagnosticRefresh();
        return model.revisionNumber()==revision+1;
    };
    check("fade_in_handle_visible",roll.diagnosticNativeFadeHandle("n1",true).has_value());
    check("fade_out_handle_visible",roll.diagnosticNativeFadeHandle("n1",false).has_value());

    check("fade_in_drag_is_one_edit",drag("n1",true,24.f,"fade_in_preview_does_not_modify_project"));
    auto faded=model.snapshot();const auto n1=noteOf(faded,"n1");
    check("fade_in_length_follows_drag",std::abs(n1.nativeFadeInSeconds-.1)<.02&&n1.nativeFadeOutSeconds<1.e-6);
    check("fade_in_starts_silent",gainAt(faded,"n1",.002)<-30.f);
    check("fade_in_reaches_full_level",std::abs(gainAt(faded,"n1",.3)-gainAt(linked,"n1",.3))<.1f);
    check("fade_in_leaves_previous_neighbour",sameGain(linked,faded,"n0"));
    check("fade_in_leaves_next_neighbour",sameGain(linked,faded,"n2")&&sameGain(linked,faded,"n3"));

    check("fade_out_drag_is_one_edit",drag("n1",false,-24.f,"fade_out_preview_does_not_modify_project"));
    faded=model.snapshot();const auto n1b=noteOf(faded,"n1");
    check("fade_out_length_follows_drag",std::abs(n1b.nativeFadeOutSeconds-.1)<.02&&std::abs(n1b.nativeFadeInSeconds-.1)<.02);
    check("fade_out_ends_silent",gainAt(faded,"n1",n1b.durationSeconds-.002)<-30.f);
    check("fade_out_leaves_neighbours",sameGain(linked,faded,"n0")&&sameGain(linked,faded,"n2")&&sameGain(linked,faded,"n3"));

    const auto file=folder.getChildFile("faded.hjpx");juce::String error;ProjectModel reopened;
    check("fades_saved_and_reopened",model.save(file,error)&&reopened.load(file,error)
        &&std::abs(noteOf(reopened.snapshot(),"n1").nativeFadeInSeconds-.1)<.02
        &&std::abs(gainAt(reopened.snapshot(),"n1",.002)-gainAt(faded,"n1",.002))<.1f);

    model.undo();model.undo();model.dispatchPendingMessages();const auto undone=model.snapshot();
    check("undo_removes_both_fades",noteOf(undone,"n1").nativeFadeInSeconds<1.e-6&&noteOf(undone,"n1").nativeFadeOutSeconds<1.e-6);
    check("undo_restores_original_gain",sameGain(linked,undone,"n1")&&sameGain(linked,undone,"n0")&&sameGain(linked,undone,"n2"));
    std::cout<<"native_fade_handles_ok="<<ok<<"; checks="<<checks<<std::endl;
    return ok;
}
}
