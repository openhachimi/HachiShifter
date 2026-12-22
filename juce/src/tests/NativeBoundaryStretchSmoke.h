#pragma once
#include "../NativeAudioLink.h"
#include "../NativeNoteTiming.h"
namespace hachi
{
inline bool runNativeBoundaryStretchSmoke(const juce::File& folder)
{
    folder.createDirectory();bool ok=true;int count=0;
    const auto check=[&](const char* name,bool pass){ok&=pass;++count;std::cout<<name<<'='<<pass<<std::endl;};
    const auto near=[](double a,double b){return std::abs(a-b)<2.e-6;};
    const auto file=folder.getChildFile("source.wav");juce::WavAudioFormat wav;auto stream=file.createOutputStream();
    if(!stream)return false;stream->setPosition(0);stream->truncate();
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(),48000,1,24,{},0));if(!writer)return false;
    juce::AudioBuffer<float> pcm(1,76800);
    for(int i=0;i<76800;++i)pcm.setSample(0,i,float(.1*(1+i/19200)*std::sin(i*220*juce::MathConstants<double>::twoPi/48000)));
    writer->writeFromAudioSampleBuffer(pcm,0,76800);writer.reset();const auto hash=juce::SHA256(file).toHexString();
    const auto fixture=[&](int mode, bool withGaps = false){
        ProjectData d;TrackData t;t.id="native";t.trackType=TrackType::hachi;t.pitchAlgorithm=PitchAlgorithm::mld5;
        ClipData whole;whole.id="whole";whole.sourceFile=file;whole.startSeconds=1;whole.durationSeconds=whole.sourceDurationSeconds=1.6;
        std::vector<ClipData> parts;
        const std::array<double,4> starts{0,.35,.75,1.35}, durations{.2,.25,.25,.2};
        for(int i=0;i<4;++i){
            const double offset=withGaps?starts[i]:i*.4, length=withGaps?durations[i]:.4;
            auto c=whole;c.id="part"+juce::String(i);c.startSeconds=1+offset;c.sourceOffsetSeconds=offset;c.durationSeconds=c.sourceDurationSeconds=length;
            NoteData n;n.id="n"+juce::String(i);n.durationSeconds=length;n.midiNote=n.sourceMidiCenter=57;n.sourcePitchMeasured=true;n.utauAutoPitchTransition=false;
            for(int f=0;f<=80;++f)n.contour.push_back({f*length/80,0,0,true});n.pitchControlPoints={{0,57},{length*.5,57},{length,57}};
            if(withGaps)n.amplitudeEnvelope={{0,-2,true},{length*.4,-6,true},{length,-2,true}};
            bindNativeNoteSource(n,c);c.notes={n};parts.push_back(c);n.startSeconds=offset;whole.notes.push_back(n);}
        t.clips=mode==0?std::vector<ClipData>{whole}:mode==1?std::vector<ClipData>{assembledLinkedAudio(parts)}:parts;
        d.tracks={t};return d;
    };
    const auto span=[](const ProjectData& d,const juce::String& id){for(const auto& t:d.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)
        if(n.id==id)return juce::Range<double>(c.startSeconds+n.startSeconds,c.startSeconds+n.startSeconds+n.durationSeconds);return juce::Range<double>{};};
    ProjectModel model;I18n strings;PianoRollComponent roll(model,strings);roll.setSize(1700,1000);roll.setPixelsPerSecond(500);roll.setRowHeight(25);
    const auto refresh=[&]{model.dispatchPendingMessages();roll.diagnosticRefresh();};
    const auto install=[&](const ProjectData& d){model.resetDocument(d);refresh();roll.setFocusedTrack("native");roll.setFocusedClip(d.tracks[0].clips[0].id);roll.setTool(PianoRollComponent::Tool::note);refresh();};
    const auto event=[&](juce::Point<float> p,juce::Point<float> down,bool freeTiming=true){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),p,
        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier|(freeTiming?juce::ModifierKeys::altModifier:0)),0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),1,p!=down);};
    for(int mode=0;mode<3;++mode)for(bool fromRight:{false,true})for(double delta:{-.2,.2})
    {
        const auto original=fixture(mode);install(original);
        const auto a=roll.diagnosticHitBounds(1),b=roll.diagnosticHitBounds(2);
        const juce::Point<float> boxStart(a.getX()+3,a.getY()-15),boxEnd(b.getRight()-3,b.getBottom()+15);
        roll.mouseDown(event(boxStart,boxStart));roll.mouseDrag(event(boxEnd,boxStart));roll.mouseUp(event(boxEnd,boxStart));
        check("marquee_selects_only_adjacent_pair",roll.selectedNoteIds().size()==2);
        const auto before=model.contentFingerprint();const auto revision=model.revisionNumber();
        const juce::Point<float> down(fromRight?b.getX()+1:a.getRight()-1,fromRight?b.getCentreY():a.getCentreY());const auto up=down.translated(float(delta*500),0);
        roll.mouseDown(event(down,down));roll.mouseDrag(event(up,down));
        auto image=roll.createComponentSnapshot({550,int(a.getY())-20,800,90});
        if(mode==0&&!fromRight&&delta>0)if(auto out=folder.getChildFile("shared-boundary-preview.png").createOutputStream())juce::PNGImageFormat{}.writeImageToStream(image,*out);
        check("preview_does_not_commit",model.contentFingerprint()==before);
        roll.mouseUp(event(up,down));refresh();const auto changed=model.snapshot();
        const auto x=span(changed,"n1"),y=span(changed,"n2");
        check("drag_changes_common_boundary_both_directions",near(x.getEnd(),1.8+delta)&&near(y.getStart(),1.8+delta));
        check("pair_outer_edges_and_total_length_fixed",near(x.getStart(),1.4)&&near(y.getEnd(),2.2)&&near(x.getLength()+y.getLength(),.8));
        check("unselected_neighbours_keep_positions",near(span(changed,"n0").getStart(),1)&&near(span(changed,"n0").getEnd(),1.4)
            &&near(span(changed,"n3").getStart(),2.2)&&near(span(changed,"n3").getEnd(),2.6));
        bool clocks=true,points=true;
        for(const auto& parent:changed.tracks[0].clips)for(const auto& c:expandedClipParts(parent))for(const auto& n:c.notes)if(n.id=="n1"||n.id=="n2")
        {
            const auto clock=nativeClipClock(c);const auto sourceStart=c.sourceOffsetSeconds+nativeSourceTimeAt(clock,n.startSeconds);
            const auto sourceEnd=c.sourceOffsetSeconds+nativeSourceTimeAt(clock,n.startSeconds+n.durationSeconds);
            clocks &= near(sourceStart,n.id=="n1"?.4:.8)&&near(sourceEnd,n.id=="n1"?.8:1.2);
            points &= n.pitchControlPoints.size()==3&&near(n.pitchControlPoints[1].timeSeconds,n.durationSeconds*.5);
        }
        check("each_note_stretches_its_complete_original_audio",clocks);check("pitch_points_follow_stretched_clock",points);
        check("selection_survives_drag",roll.selectedNoteIds().size()==2);
        check("one_undo_restores_both_notes",model.revisionNumber()==revision+1&&model.undo()&&model.contentFingerprint()==before);
        check("redo_restores_boundary",model.redo()&&near(span(model.snapshot(),"n1").getEnd(),1.8+delta));
        juce::String error;ProjectModel reopened;check("save_reopen_preserves_pair",model.save(folder.getChildFile("pair.hjpx"),error)&&reopened.load(folder.getChildFile("pair.hjpx"),error)
            &&near(span(reopened.snapshot(),"n1").getEnd(),1.8+delta)&&near(span(reopened.snapshot(),"n2").getEnd(),2.2));
    }
    const auto original=fixture(0);install(original);roll.setSelectedNoteIds({"n1","n2"});
    const auto b=roll.diagnosticHitBounds(1);const juce::Point<float> down(b.getRight()-1,b.getCentreY()),up=down.translated(100,0);
    const auto before=model.contentFingerprint();roll.mouseDown(event(down,down));roll.mouseDrag(event(up,down));roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));roll.mouseUp(event(up,down));
    check("escape_cancels_entire_pair",before==model.contentFingerprint());
    check("stale_gesture_rejected",!model.stretchNativeNoteBoundary("n1","n2",.2,model.revisionNumber()-1)&&before==model.contentFingerprint());
    check("nonadjacent_selection_rejected",!model.stretchNativeNoteBoundary("n0","n2",.2,model.revisionNumber()));
    auto overlap=original;auto n=overlap.tracks[0].clips[0].notes[1];n.id="overlap";n.startSeconds+=.1;overlap.tracks[0].clips[0].notes.push_back(n);install(overlap);
    check("unselected_overlapping_voice_protected",!model.stretchNativeNoteBoundary("n1","n2",.2,model.revisionNumber()));
    for(double delta:{-10.,10.}){install(original);model.stretchNativeNoteBoundary("n1","n2",delta,model.revisionNumber());const auto d=model.snapshot();
        check("extreme_drag_keeps_both_notes_positive_and_total_fixed",span(d,"n1").getLength()>=.01-1.e-7&&span(d,"n2").getLength()>=.01-1.e-7
            &&near(span(d,"n1").getStart(),1.4)&&near(span(d,"n2").getEnd(),2.2));}
    install(original);model.stretchNativeNoteBoundary("n1","n2",.2,model.revisionNumber());const auto stretched=model.snapshot();
    const auto render=[&](const ProjectData& d,const char* name){AudioEngine engine(false);engine.prepareToPlay(256,48000);engine.syncProject(d);
        for(int i=0;i<2000&&engine.renderProgress();++i)juce::Thread::sleep(10);
        WavExportOptions options;options.sampleRate=48000;options.channels=1;options.bitDepth=32;juce::String error;
        const auto output=folder.getChildFile(name);check(name,engine.hasCurrentRenderedAudio()&&engine.exportWav(output,error,"native",1,2.6,options));
        juce::AudioFormatManager formats;formats.registerBasicFormats();std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(output));
        juce::AudioBuffer<float> samples(1,76800);samples.clear();if(reader)reader->read(&samples,0,76800,0,true,false);return samples;};
    const auto audioBefore=render(original,"before.wav"),audioAfter=render(stretched,"after.wav");
    const auto rms=[](const auto& audio,double t){return audio.getRMSLevel(0,int(t*48000),2400);};
    check("actual_audio_boundary_follows_new_seam",rms(audioBefore,.86)>.05&&std::abs(rms(audioAfter,.86)/rms(audioBefore,.86)-2.f/3.f)<.13);
    check("other_audio_and_pair_tail_still_sound",std::abs(rms(audioAfter,.2)-rms(audioBefore,.2))<.01&&rms(audioAfter,1.1)>.08&&rms(audioAfter,1.4)>.1);

    const auto selectWithBox = [&](int last, int expected = 0) {
        const auto firstBox = roll.diagnosticHitBounds(0);
        const auto lastBox = roll.diagnosticHitBounds(last);
        const juce::Point<float> from(firstBox.getX() + 2, firstBox.getY() - 15);
        const juce::Point<float> to(lastBox.getRight() - 2, lastBox.getBottom() + 15);
        roll.mouseDown(event(from, from, false));
        roll.mouseDrag(event(to, from, false));
        roll.mouseUp(event(to, from, false));
        check("marquee_selects_group", roll.selectedNoteIds().size() == static_cast<std::size_t>(expected ? expected : last + 1));
    };
    const auto dragTail = [&](int index, double travel, bool cancel = false) {
        const auto box = roll.diagnosticHitBounds(index);
        const juce::Point<float> down(box.getRight() - 4, box.getCentreY());
        const auto up = down.translated(static_cast<float>(travel * 500), 0);
        const auto revision = model.revisionNumber();
        roll.mouseDown(event(down, down, false));
        roll.mouseDrag(event(up, down, false));
        (void)roll.createComponentSnapshot(roll.getLocalBounds());
        check("group_preview_is_uncommitted", revision == model.revisionNumber());
        if (cancel) roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        roll.mouseUp(event(up, down, false));
        refresh();
    };
    install(original);
    NoteData vibrato;
    vibrato.vibratoLengthPercent = 90;
    vibrato.vibratoDepthCents = 50;
    vibrato.vibratoCycleMs = 213;
    model.setNotesVibrato({"n0","n1"}, vibrato, true, true);
    refresh();
    selectWithBox(1);
    dragTail(0, -.125);
    check("two_touching_notes_scale_from_inside_first_tail", near(span(model.snapshot(),"n0").getEnd(),1.275)
        && near(span(model.snapshot(),"n1").getStart(),1.275) && near(span(model.snapshot(),"n1").getEnd(),1.55));
    const auto pair = model.snapshot();
    const auto following = span(pair,"n2"), lastFollowing = span(pair,"n3");
    check("touching_unselected_run_follows_tail_at_original_durations",
        near(following.getStart(),1.55) && near(following.getLength(),.4)
        && near(lastFollowing.getStart(),1.95) && near(lastFollowing.getLength(),.4));
    vibrato.vibratoEnabled = true;
    vibrato.durationSeconds = .55;
    bool joinedClock = true;
    for (int i = 0; i < 2; ++i)
    {
        const auto& note = pair.tracks.front().clips.front().notes[i];
        joinedClock &= near(note.vibratoReferenceDurationSeconds, .55) && near(note.vibratoTimeOffsetSeconds, i * .275);
        for (int f = 0; f < 50; ++f)
            joinedClock &= near(vibratoCentsAt(note, f * .005), vibratoCentsAt(vibrato, i * .275 + f * .005));
    }
    check("group_keeps_joined_vibrato_on_one_resized_clock", joinedClock);

    auto skippedMiddle = original;
    auto& middle = skippedMiddle.tracks.front().clips.front().notes[1];
    middle.midiNote = middle.sourceMidiCenter = 65;
    for (auto& point : middle.pitchControlPoints) point.targetMidi = 65;
    install(skippedMiddle);
    selectWithBox(2,2);
    const auto selected = roll.selectedNoteIds();
    check("marquee_excludes_higher_middle_note",
        std::find(selected.begin(),selected.end(),juce::String("n0")) != selected.end()
        && std::find(selected.begin(),selected.end(),juce::String("n2")) != selected.end());
    juce::String rejection;
    roll.onEditRejected = [&](const juce::String& reason) { rejection = reason; };
    const auto unchanged = model.contentFingerprint();
    for (double travel : {-.125,.125})
    {
        rejection.clear();
        dragTail(2,travel);
        check("interleaved_shared_source_reports_limit_without_edit", rejection.isNotEmpty()
            && model.contentFingerprint() == unchanged && !model.canUndo());
    }
    roll.onEditRejected = nullptr;

    const auto sourceClockAndCurvesMatch = [&](const ProjectData& result, const ProjectData& input) {
        int verified = 0;
        for (const auto& parent : result.tracks.front().clips)
            for (const auto& part : expandedClipParts(parent))
                for (const auto& note : part.notes)
                {
                    const auto source = span(input, note.id);
                    const auto clock = nativeClipClock(part);
                    for (const double fraction : {0., .25, .5, .75, 1.})
                    {
                        const double t = note.startSeconds + fraction * note.durationSeconds;
                        if (!near(part.sourceOffsetSeconds + nativeSourceTimeAt(clock, t),
                                  source.getStart() - 1 + fraction * source.getLength())) return false;
                    }
                    const bool loudness = std::any_of(note.amplitudeEnvelope.begin(), note.amplitudeEnvelope.end(),
                        [&](const auto& point) { return near(point.timeSeconds, note.durationSeconds * .4) && near(point.gainDb, -6); });
                    if (note.pitchControlPoints.size() != 3 || !loudness
                        || !near(note.pitchControlPoints[1].timeSeconds, note.durationSeconds * .5)
                        || note.contour.empty() || !near(note.contour.back().timeSeconds, note.durationSeconds)) return false;
                    ++verified;
                }
        return verified == 4;
    };
    for (int mode = 0; mode < 3; ++mode)
    {
        const auto input = fixture(mode, true);
        for (int handle = 0; handle < 3; ++handle)
            for (int direction : {-1, 1})
            {
                install(input);
                roll.setNativeStretchMode(mode == 2);
                selectWithBox(2);
                const auto fingerprint = model.contentFingerprint();
                const auto revision = model.revisionNumber();
                const double travel = direction * (handle == 0 ? .03125 : .125);
                dragTail(handle, travel);
                const auto changed = model.snapshot();
                const auto anchor = span(input,"n0").getStart();
                const auto handleEnd = span(input,"n" + juce::String(handle)).getEnd();
                const auto scale = 1 + travel / (handleEnd - anchor);
                bool positionsMatch = true;
                for (int n = 0; n < 3; ++n)
                {
                    const auto id = "n" + juce::String(n);
                    const auto oldRange = span(input,id), newRange = span(changed,id);
                    positionsMatch &= near(newRange.getStart(), anchor + (oldRange.getStart() - anchor) * scale)
                        && near(newRange.getLength(), oldRange.getLength() * scale);
                }
                check("group_scales_note_lengths_and_gaps_about_first_onset", positionsMatch);
                check("group_keeps_outside_note_fixed", near(span(changed,"n3").getStart(),span(input,"n3").getStart())
                    && near(span(changed,"n3").getEnd(),span(input,"n3").getEnd()));
                check("group_preserves_source_clock_and_retimes_pitch_loudness", sourceClockAndCurvesMatch(changed,input));
                check("group_retains_three_note_selection", roll.selectedNoteIds().size() == 3);
                const auto after = model.contentFingerprint();
                check("group_undo_is_one_edit", model.revisionNumber() == revision + 1 && model.undo()
                    && model.contentFingerprint() == fingerprint);
                check("group_redo_restores_all_edits", model.redo() && model.contentFingerprint() == after);
                if (mode == 2 && handle == 1 && direction == 1)
                {
                    ProjectModel loaded;
                    juce::String error;
                    const auto saved = folder.getChildFile("group-stretched.hjpx");
                    bool roundTrip = model.save(saved, error) && loaded.load(saved, error);
                    if (roundTrip)
                    {
                        const auto reopened = loaded.snapshot();
                        roundTrip &= sourceClockAndCurvesMatch(reopened, input);
                        for (int n = 0; n < 4; ++n)
                        {
                            const auto id = "n" + juce::String(n);
                            roundTrip &= near(span(reopened,id).getStart(), span(changed,id).getStart())
                                && near(span(reopened,id).getEnd(), span(changed,id).getEnd());
                        }
                    }
                    check("group_survives_save_and_reopen", roundTrip);
                    const auto beforePcm = render(input,"group-before.wav");
                    const auto afterPcm = render(changed,"group-after.wav");
                    // Export starts at project time 1. The third note moves from [.75,1] to [.90625,1.20833].
                    check("group_pcm_moves_third_note_into_former_silence",
                        rms(beforePcm,.79) > .02f && rms(afterPcm,.79) < .002f
                        && rms(beforePcm,1.07) < .002f && rms(afterPcm,1.07) > .02f);
                }
            }
    }
    install(fixture(2,true));
    selectWithBox(2);
    dragTail(2,-1.25);
    const auto limited = model.snapshot();
    check("group_stops_uniformly_at_shortest_note_limit", near(span(limited,"n0").getLength(),.01)
        && near(span(limited,"n1").getStart(),1 + .35 * .05) && near(span(limited,"n1").getLength(),.25 * .05)
        && near(span(limited,"n2").getStart(),1 + .75 * .05) && near(span(limited,"n2").getEnd(),1.05)
        && near(span(limited,"n3").getStart(),2.35));
    install(fixture(0,true));
    roll.setNativeStretchMode(false);
    selectWithBox(2);
    const auto prior = model.contentFingerprint();
    dragTail(1,.125,true);
    check("escape_cancels_all_selected_notes", model.contentFingerprint() == prior && !model.canUndo());
    check("original_audio_file_unchanged",hash==juce::SHA256(file).toHexString());
    folder.getChildFile("result.json").replaceWithText("{\"checks\":"+juce::String(count)+",\"ok\":"+(ok?"true":"false")+"}");return ok;
}
}
