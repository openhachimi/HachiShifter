#pragma once
#include "../SpliceEditor.h"
#include "../NativeVirtualConnectionPlan.h"
#include "../NativeVirtualGroupPlan.h"
#include "NativeVirtualGroupModelSmoke.h"
#include "NativePermanentSeamSmoke.h"
#include "NativeBatchFlattenSmoke.h"
#include "NativeLinkedPitchSmoke.h"

namespace hachi::editingChecks
{
// Keep two physical notes on one source clock. Nothing in these UI checks
// depends on a user's preferences, an installed voicebank or playback device.
inline ProjectData pairFixture(const juce::File& source)
{
    ProjectData data;
    TrackData track; track.id="native"; track.trackType=TrackType::hachi; track.compose=true;
    track.pitchAlgorithm=PitchAlgorithm::mld5; track.normalizeVolume=false; track.spliceLanes={SpliceKind::normal};
    ClipData clip; clip.id="pair"; clip.sourceFile=source; clip.durationSeconds=clip.sourceDurationSeconds=2;
    clip.sourceTimeMap={{0,0},{1,1},{2,2}};
    for(int i=0;i<2;++i)
    {
        NoteData note; note.id=i?"B":"A"; note.label="a"; note.startSeconds=i; note.durationSeconds=1;
        note.sourcePitchMeasured=true; note.midiNote=note.sourceMidiCenter=i?64.f:60.25f;
        note.nativeSourceStartSeconds=i; note.nativeSourceEndSeconds=i+1;
        note.contour={{0,0,0,true},{.5,20,20,true},{1,0,0,true}};
        clip.notes.push_back(note);
    }
    track.clips={clip}; data.tracks={track}; return data;
}

inline bool tone(const juce::File& file)
{
    constexpr int rate=44100;
    juce::AudioBuffer<float> pcm(1,rate*2);
    for(int i=0;i<pcm.getNumSamples();++i)
    {
        const auto phase=juce::MathConstants<double>::twoPi*220.*i/rate;
        pcm.setSample(0,i,float(.5*std::sin(phase)+.15*std::sin(2*phase)));
    }
    auto out=file.createOutputStream(); if(!out)return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(out.release(),rate,1,16,{},0));
    return writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
}

inline juce::MouseEvent pointer(juce::Component& owner,juce::Point<float> here,juce::Point<float> down,int count=1)
{
    const auto now=juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),here,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
            1,0,0,0,0,&owner,&owner,now,down,now,count,here!=down};
}

enum class Edit { boundary, fade, initial, reference, loudness, sparse };
inline bool edit(const juce::File& out,Edit action)
{
    const auto source=out.getChildFile("tone.wav");
    if(!out.createDirectory()||!tone(source))return false;
    const auto hash=juce::SHA256(source).toHexString();
    ProjectModel model; model.resetDocument(pairFixture(source)); model.dispatchPendingMessages();
    const auto before=model.contentFingerprint(); const auto revision=model.revisionNumber();
    I18n strings; PianoRollComponent roll(model,strings); roll.setFocusedTrack("native"); roll.setFocusedClip("pair");
    roll.setPixelsPerSecond(400); roll.setRowHeight(24); roll.setSize(1200,3400); roll.diagnosticRefresh();
    switch(action)
    {
        case Edit::boundary:
            if(!model.stretchNativeNoteBoundary("A","B",.125,revision)
                ||model.stretchNativeNoteBoundary("A","B",-.125,revision))return false;
            break;
        case Edit::fade:
        {
            // One normal splice lane, left edge of B at 142 + 305 px.
            AudioEngine engine(false); SpliceEditor editor(model,engine,strings);
            editor.setSize(1120,480); editor.showTrack("native",0,"B");
            if(!editor.canSeparate())return false;
            const juce::Point<float> from(447,110),to(478,110);
            editor.mouseDown(pointer(editor,from,from)); editor.mouseDrag(pointer(editor,to,from));
            if(model.revisionNumber()!=revision)return false;
            editor.mouseUp(pointer(editor,to,from)); break;
        }
        case Edit::initial:
        {
            // In dev the main tool aligns preutterance. Pitch-centre owns quantisation.
            roll.setTool(PianoRollComponent::Tool::pitchCentre); roll.setSelectedNoteIds({"A"});
            const auto at=roll.diagnosticHitBounds(0).getCentre(); roll.mouseDoubleClick(pointer(roll,at,at,2)); break;
        }
        case Edit::reference:
            if(roll.setReferencePitchHz(0.)||roll.setReferencePitchHz(1000.)||!roll.setReferencePitchHz(442.))return false;
            break;
        case Edit::loudness:
            if(!model.setNoteGains({{"A",.5f},{"B",.25f}},revision)
                ||model.setNoteGains({{"A",1.f}},revision)||model.setNoteGains({{"B",1.f},{"missing",1.f}}))return false;
            break;
        case Edit::sparse:
            if(!model.setNotePitchCurve("A",{{0,60.f},{.5,62.f,PitchCurveShape::linear},{1,61.f,PitchCurveShape::linear}},true,true,true))return false;
            break;
    }
    if(model.revisionNumber()!=revision+1||!model.undo()||model.contentFingerprint()!=before||!model.redo())return false;
    juce::String error; ProjectModel cold; const auto file=out.getChildFile("edited.hjpx");
    if(!model.save(file,error)||!cold.load(file,error)||juce::SHA256(source).toHexString()!=hash)return false;
    const auto data=cold.snapshot();
    if(data.tracks.size()!=1||data.tracks[0].clips.size()!=1||data.tracks[0].clips[0].notes.size()!=2)return false;
    const auto& track=data.tracks[0]; const auto& clip=track.clips[0]; const auto& a=clip.notes[0]; const auto& b=clip.notes[1];
    const auto near=[](double x,double y){return std::abs(x-y)<1.e-6;};
    if(!near(a.startSeconds,0)||!near(b.startSeconds+b.durationSeconds,2)||!near(b.midiNote,64))return false;
    switch(action)
    {
        case Edit::boundary:
        {
            if(!near(a.durationSeconds,1.125)||!near(b.startSeconds,1.125)||!near(clip.sourceDurationSeconds,2)
                ||!near(nativeSourceTimeAt(nativeClipClock(clip),1.125),1))return false;
            const auto prior=cold.contentFingerprint(); const auto rev=cold.revisionNumber();
            if(!cold.scaleNativeNotes({"A","B"},"B",.25,rev)||cold.revisionNumber()!=rev+1
                ||cold.scaleNativeNotes({"A","B"},"B",-.25,rev))return false;
            const auto scaled=cold.snapshot(); const auto& c=scaled.tracks[0].clips[0];
            if(c.notes.size()!=2||c.sourceFile!=clip.sourceFile||!near(c.sourceOffsetSeconds,clip.sourceOffsetSeconds)
                ||!near(c.sourceDurationSeconds,2)||!near(c.notes[0].durationSeconds,1.125*1.125)
                ||!near(c.notes[1].startSeconds,1.125*1.125)||!near(c.notes[1].durationSeconds,.875*1.125))return false;
            const auto clock=nativeClipClock(c);
            return near(nativeSourceTimeAt(clock,0),0)&&near(nativeSourceTimeAt(clock,c.notes[1].startSeconds),1)
                &&near(nativeSourceTimeAt(clock,2.25),2)&&cold.undo()&&cold.contentFingerprint()==prior
                &&juce::SHA256(source).toHexString()==hash;
        }
        case Edit::fade:return near(b.spliceFadeIn,31./305.)&&a.spliceFadeOut==0&&b.spliceFadeOut==0&&near(b.startSeconds,1);
        case Edit::initial:return a.midiNote==60&&near(a.sourceMidiCenter,60.25)&&near(a.durationSeconds,1)&&runNativeBatchFlattenSmoke();
        case Edit::reference:return near(cold.currentReferencePitchHz(),442)&&near(track.referencePitchHz,442)
            &&near(AudioEngine::diagnosticNativeRequest(clip,track).referencePitchHz,442)&&near(a.midiNote,60.25);
        case Edit::loudness:return near(a.gain,.5)&&near(b.gain,.25)&&near(a.midiNote,60.25)&&near(a.durationSeconds,1);
        case Edit::sparse:
        {
            PianoRollComponent view(cold,strings); view.setFocusedTrack(track.id); view.setFocusedClip(clip.id);
            view.setTool(PianoRollComponent::Tool::points); view.diagnosticRefresh();
            const auto shown=view.diagnosticPitchLineAt(a.id,.5); const auto request=AudioEngine::diagnosticNativeRequest(clip,track);
            if(request.framePeriodMs<=0)return false;
            const auto frame=std::size_t(std::lround(500./request.framePeriodMs));
            return a.pitchControlPoints.size()==3&&b.pitchControlPoints.empty()&&shown&&near(*shown,62)
                &&frame<request.targetMidi.size()&&near(request.targetMidi[frame],62);
        }
    }
    return false;
}

inline bool seam(const juce::File& input,const juce::File& out)
{
    ProjectModel model; juce::String error;
    if(!input.existsAsFile()||!model.load(input,error)||!out.createDirectory())return false;
    const auto data=model.snapshot(); const auto before=model.contentFingerprint();
    for(const auto& track:data.tracks)if(trackShowsAllNativeRegions(track))
    {
        std::vector<juce::String> ids;
        for(const auto& clip:track.clips)for(const auto& n:clip.notes)ids.push_back(n.id);
        if(ids.size()<2)continue;
        I18n strings; AudioEngine engine(false); SpliceEditor editor(model,engine,strings);
        editor.setSize(1280,560); editor.showTrack(track.id,0,ids.front()); editor.selectAllSamples();
        if(!editor.canConnectSelection())continue;
        editor.selectTool(true); if(!editor.splitting())return false;
        editor.selectTool(false,true); if(!editor.changingSeparation())return false;
        auto stream=out.getChildFile("splice.png").createOutputStream();
        return stream&&juce::PNGImageFormat{}.writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()),*stream)
            &&before==model.contentFingerprint()&&runNativePermanentSeamSmoke(out.getChildFile("separation"));
    }
    return false;
}

inline bool virtualGroups(const juce::File& out,const juce::File& input,const juce::File& models)
{
    juce::String error; ProjectModel model;
    if(!models.isDirectory()||!input.existsAsFile()||!model.load(input,error)||!out.createDirectory())return false;
    const auto original=model.snapshot(); const auto before=model.contentFingerprint();
    for(const auto& track:original.tracks)if(trackShowsAllNativeRegions(track))
    {
        std::vector<std::pair<double,juce::String>> notes;
        for(const auto& c:track.clips)for(const auto& n:c.notes)if(!n.nativeUnpitched)notes.emplace_back(c.startSeconds+n.startSeconds,n.id);
        std::sort(notes.begin(),notes.end());
        for(std::size_t i=1;i<notes.size();++i)
        {
            const std::vector<juce::String> ids{notes[i-1].second,notes[i].second};
            error.clear(); const auto id=model.createNativeVirtualConnection(ids,false,error);
            if(id.isEmpty())continue;
            const auto file=out.getChildFile("group-enabled.hjpx"); ProjectModel cold;
            if(!model.save(file,error)||!cold.load(file,error)||!model.undo()||model.contentFingerprint()!=before)return false;
            const auto active=cold.snapshot();
            const auto found=std::find_if(active.nativeVirtualGroups.begin(),active.nativeVirtualGroups.end(),[&](const auto& g){return g.id==id&&g.enabled&&g.orderedNoteIds==ids;});
            if(found==active.nativeVirtualGroups.end()||!cold.setNativeVirtualConnectionEnabled(id,false,error)||!cold.undo())return false;
            auto render=active;
            std::erase_if(render.tracks,[&](const auto& t){return t.id!=track.id;});
            if(render.tracks.size()!=1)return false;
            auto& lane=render.tracks.front(); lane.pitchAlgorithm=PitchAlgorithm::mld5; lane.muted=false;
            NativeVirtualConnectionPlan plan;
            if(!resolveNativeVirtualGroup(lane,*found,plan,error))return false;
            AudioEngine engine(false); engine.setHifiganModelDirectory(models); engine.prepareToPlay(256,48000); engine.syncProject(render,true);
            for(int j=0;j<18000&&engine.renderProgress();++j)juce::Thread::sleep(10);
            if(engine.renderProgress()||engine.activeRenderWarnings().isNotEmpty())return false;
            return engine.exportWav(out.getChildFile("group-enabled.wav"),error,track.id,std::max(0.,notes[i-1].first-.1),notes[i].first+.2)
                &&runNativeVirtualGroupModelSmoke(out.getChildFile("transactions"));
        }
    }
    return false;
}
}
