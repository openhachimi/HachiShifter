#pragma once
#include "../NativeTrimEdges.h"
namespace hachi
{
inline bool runNativeTrimEdgesSmoke(const juce::File& folder)
{
    folder.createDirectory(); bool ok = true; juce::String log;
    const auto check = [&](const juce::String& name, bool pass) {
        ok &= pass; log += name + "=" + (pass ? "PASS" : "FAIL") + "\n";
        std::cout << name << "=" << pass << std::endl;
    };
    const auto wave = folder.getChildFile("original.wav");
    juce::WavAudioFormat format;
    auto stream = wave.createOutputStream(); if (!stream) return false;
    stream->setPosition(0); stream->truncate();
    std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.release(), 48000, 1, 24, {}, 0));
    if (!writer) return false;
    juce::AudioBuffer<float> pcm(1,192000);
    for (int i=0;i<pcm.getNumSamples();++i) pcm.setSample(0,i,float(.1*std::sin(i*.0288)));
    if (!writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples())) return false;
    writer.reset(); const auto hash = juce::SHA256(wave).toHexString();
    ProjectData plain; TrackData track; track.id="track"; track.pitchAlgorithm=PitchAlgorithm::world;
    track.normalizeVolume=false; track.allowNativeAudioOverlap=true;
    for (int i=0;i<2;++i)
    {
        ClipData clip; clip.id="clip"+juce::String(i); clip.sourceFile=wave;
        clip.startSeconds=1+i; clip.durationSeconds=clip.sourceDurationSeconds=1.2;
        clip.sourceOffsetSeconds=.4+i; clip.sourceTimeMap={{0,0},{.5,.4},{1.2,1.2}};
        NoteData note; note.id=i==0?"a":"b"; note.durationSeconds=1.2; note.midiNote=note.sourceMidiCenter=60+i*3;
        note.contour={{0,0,0,true},{1.2,0,0,true}};
        note.pitchControlPoints={{0,0},{1.2,0}}; note.amplitudeEnvelope={{0,-3},{1.2,-3}};
        bindNativeNoteSource(note,clip);clip.notes={note};track.clips.push_back(clip);
    }
    plain.tracks={track};
    ProjectModel model;I18n strings;PianoRollComponent roll(model,strings);
    const auto event=[](juce::Component& c,juce::Point<float> p,juce::Point<float> down,bool button=true) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),p,
            button?juce::ModifierKeys::leftButtonModifier:0,0,0,0,0,0,&c,&c,juce::Time::getCurrentTime(),down,
            juce::Time::getCurrentTime(),1,p!=down);
    };
    const auto crop=[&](const ProjectData& data,int index,bool left,bool allowed,const juce::String& tag) {
        model.resetDocument(data);model.dispatchPendingMessages();
        roll.setFocusedTrack("track");roll.setFocusedClip("clip"+juce::String(index));
        roll.setTool(PianoRollComponent::Tool::trim);roll.setPixelsPerSecond(250);roll.setRowHeight(24);
        roll.setSize(1400,roll.getHeight());roll.diagnosticRefresh();
        juce::Rectangle<float> bounds;
        for (std::size_t hit=0;hit<roll.diagnosticHitCount();++hit)
        {
            const auto candidate=roll.diagnosticHitBounds(hit);
            if (std::abs(candidate.getX()-(58.f+(1+index)*250.f))<.1f
                && std::abs(candidate.getCentreY()-roll.diagnosticYForMidi(float(60+index*3)))<.1f)
            { bounds=candidate; break; }
        }
        check(tag+"_hit",!bounds.isEmpty()); if(bounds.isEmpty())return;
        const juce::Point<float> down(left?bounds.getX()+.5f:bounds.getRight()-.5f,bounds.getCentreY());
        const juce::Point<float> to(down.x+(left?50.f:-50.f),down.y);
        juce::String rejection;roll.onEditRejected=[&](const auto& reason){rejection=reason;};
        roll.mouseMove(event(roll,down,down,false));
        check(tag+"_hover",roll.getMouseCursor()==juce::MouseCursor(allowed?juce::MouseCursor::LeftRightResizeCursor:juce::MouseCursor::NormalCursor));
        const auto before=model.contentFingerprint();
        roll.mouseDown(event(roll,down,down));roll.mouseDrag(event(roll,to,down));
        const auto image=roll.createComponentSnapshot(roll.getLocalBounds());
        check(tag+"_preview_no_commit",model.contentFingerprint()==before&&image.isValid());
        roll.mouseUp(event(roll,to,down));model.dispatchPendingMessages();
        const auto after=model.snapshot();
        check(tag+"_commit",(model.contentFingerprint()!=before)==allowed);
        check(tag+"_explanation",rejection.isNotEmpty()!=allowed);
        if(allowed)
        {
            const auto& c=after.tracks[0].clips[std::size_t(index)];
            check(tag+"_crop_without_stretch",std::abs(c.durationSeconds-1)<1.e-6
                &&std::abs(c.startSeconds-(1+index+(left?.2:0)))<1.e-6);
            check(tag+"_connections_retained",after.nativeConnections.size()==data.nativeConnections.size()
                &&after.tracks[0].nativeVirtualGroups.size()==data.tracks[0].nativeVirtualGroups.size());
            for(const auto& group:after.tracks[0].nativeVirtualGroups)
            {
                NativeVirtualConnectionPlan plan;juce::String error;
                check(tag+"_group_resolves",planNativeVirtualConnection(after.tracks[0],group.orderedNoteIds,plan,error,NativeVirtualResolveMode::retainedConnection));
            }
            juce::String error;ProjectModel reopened;
            check(tag+"_save_reopen",model.save(folder.getChildFile(tag+".hjpx"),error)
                &&reopened.load(folder.getChildFile(tag+".hjpx"),error)
                &&reopened.snapshot().tracks[0].nativeVirtualGroups.size()==data.tracks[0].nativeVirtualGroups.size());
            const auto committed=model.contentFingerprint();
            check(tag+"_undo",model.undo()&&model.contentFingerprint()==before);
            check(tag+"_redo",model.redo()&&model.contentFingerprint()==committed);
        }
        else check(tag+"_no_undo",!model.canUndo());
        roll.onEditRejected=nullptr;
    };
    for(const bool enabled:{true,false})
    {
        auto data=plain;data.tracks[0].nativeVirtualGroups={{"group",{"a","b"},enabled}};
        const auto tag=enabled?juce::String("enabled"):juce::String("disabled");
        crop(data,0,true,true,tag+"_a_outer");crop(data,1,false,true,tag+"_b_outer");
        crop(data,0,false,false,tag+"_a_inner");crop(data,1,true,false,tag+"_b_inner");
    }
    auto connected=plain;NativeConnection edge;edge.id="a-b";edge.leftNoteId="a";edge.rightNoteId="b";
    connected.nativeConnections={edge};
    crop(connected,0,false,false,"graph_inner");crop(connected,1,false,true,"graph_opposite_outer");
    auto flags=plain;flags.tracks[0].clips[0].notes[0].connectedToNext=true;
    crop(flags,0,false,false,"flag_inner");crop(flags,0,true,true,"flag_opposite_outer");
    auto glide=plain;glide.tracks[0].clips[1].glideConnectedFromPrevious=true;
    crop(glide,1,true,false,"glide_inner");crop(glide,1,false,true,"glide_opposite_outer");
    crop(plain,0,true,true,"unconnected_head");crop(plain,1,false,true,"unconnected_tail");
    model.resetDocument(connected);const auto before=model.contentFingerprint();
    check("direct_model_call_rejects_connected_edge",!model.trimNativeNoteEdge("a",-.2,false)&&model.contentFingerprint()==before&&!model.canUndo());
    juce::String groupError; model.resetDocument(plain);
    check("explicit_group_creation",model.setNativeVirtualConnection({"a","b"},true,groupError));
    check("explicit_disconnect_restores_crop",model.removeNativeVirtualConnection({"a","b"})&&model.trimNativeNoteEdge("a",-.2,false));
    auto nested=plain;nested.tracks[0].clips={assembledLinkedAudio(plain.tracks[0].clips)};
    const auto& compound=nested.tracks[0];
    check("linked_parent_only_inner_edges_protected",nativeNoteEdgeHasConnectedSeam(compound,{},"a",false)
        &&nativeNoteEdgeHasConnectedSeam(compound,{},"b",true)&&!nativeNoteEdgeHasConnectedSeam(compound,{},"a",true)
        &&!nativeNoteEdgeHasConnectedSeam(compound,{},"b",false));
    nested.tracks[0].clips[0].nativeAudioLinked=false;
    nested.tracks[0].clips[0].parts.back().glideConnectedToNext=true;
    check("nested_source_glide_retained",nativeNoteEdgeHasConnectedSeam(nested.tracks[0],{},"b",false));
    check("source_pcm_unchanged",juce::SHA256(wave).toHexString()==hash);
    folder.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}