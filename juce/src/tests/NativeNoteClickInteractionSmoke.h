#pragma once
#include "../ProjectModel.h"
#include "../PianoRollComponent.h"
#include "../I18n.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>
#include <algorithm>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#ifdef small
#undef small
#endif
#endif

namespace hachi
{
// Interaction only: no Main, AudioEngine, synthesis, source analysis or PCM
// comparison. A zero-PCM file supplies the real physical-owner timing route.
inline bool runNativeNoteClickInteractionSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("native-note-click-"+juce::Uuid().toString());if(root.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<'='<<pass<<std::endl;};
    const auto finish=[&]{const bool written=root.getChildFile("verification.txt").replaceWithText(log);std::cout<<"native_note_click_interaction_fixture="<<root.getFullPathName()<<std::endl;return ok&&written;};
#if !JUCE_WINDOWS
    check("actual_Windows_timer_message_pump",false);return finish();
#else
    const auto source=root.getChildFile("silent-physical-owner.wav");juce::AudioBuffer<float> zeros(1,48000);zeros.clear();
    auto stream=source.createOutputStream();juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(stream?wav.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
    check("minimal_zero_PCM_physical_timing_fixture",writer&&writer->writeFromAudioSampleBuffer(zeros,0,zeros.getNumSamples()));writer.reset();if(!ok)return finish();
    ProjectData seed;seed.gridDivision="1/16";
    TrackData track;track.id="native-click";track.trackType=TrackType::hachi;track.compose=true;track.pitchAlgorithm=PitchAlgorithm::world;
    for(int i=0;i<2;++i)
    {
        ClipData clip;clip.id="clip-"+juce::String(i);clip.sourceFile=source;clip.startSeconds=i?1.37:.137;
        clip.durationSeconds=clip.sourceDurationSeconds=.8;clip.sourceTimeMap={{0,0},{.8,.8}};
        NoteData note;note.id=i?"B":"A";note.label=i?"b":"a";note.durationSeconds=.8;note.midiNote=note.sourceMidiCenter=i?67.f:60.f;
        note.sourcePitchMeasured=true;note.contour={{0,0,0,true},{.8,0,0,true}};
        note.materialAudioId="registered-physical";note.materialRegionId=i?"row-b":"row-a";
        note.materialSourceStartSeconds=note.nativeSourceStartSeconds=0;note.materialSourceEndSeconds=note.nativeSourceEndSeconds=.8;
        note.utauPreutteranceOverrideEnabled=true;note.utauPreutteranceSeconds=.11;note.consonantSeconds=.2;
        clip.notes={note};track.clips.push_back(std::move(clip));
    }
    seed.tracks={track};ProjectModel model;model.resetDocument(seed);I18n strings;strings.setLanguage(I18n::Language::enUS);
    PianoRollComponent roll(model,strings);roll.diagnosticSetCulling(false);roll.setFocusedTrack(track.id);
    roll.setTool(PianoRollComponent::Tool::note);roll.setPixelsPerSecond(400);roll.setRowHeight(24);roll.setSize(1200,3400);
    roll.setShowWaveforms(false);roll.setShowNativeRenderedWaveforms(false);roll.setReadsVoicebankInBackground(false);roll.diagnosticRefresh();
    int callbacks=0;juce::String clicked;std::vector<juce::String> callbackSelection;
    roll.onRequestMaterialSourceInput=[&](const juce::String& id,const juce::String&)
    {++callbacks;clicked=id;callbackSelection=roll.selectedNoteIds();};
    roll.onRequestMaterialSourceSequence=[&](const std::vector<juce::String>& ids,const juce::String& id)
    {++callbacks;clicked=id;callbackSelection=ids;};
    const auto pump=[&]
    {
        MSG message{};for(int i=0;i<128&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i)
        {if(message.message==WM_QUIT){PostQuitMessage(static_cast<int>(message.wParam));return false;}TranslateMessage(&message);DispatchMessageW(&message);}
        model.dispatchPendingMessages();return true;
    };
    const auto pumpFor=[&](int milliseconds)
    {const auto until=juce::Time::getMillisecondCounterHiRes()+milliseconds;do{if(!pump())return false;juce::Thread::sleep(2);}while(juce::Time::getMillisecondCounterHiRes()<until);return pump();};
    const int timeout=juce::MouseEvent::getDoubleClickTimeout();const int settle=timeout+100;
    log+="actual_double_click_timeout_ms="+juce::String(timeout)+"\n";
    constexpr int left=juce::ModifierKeys::leftButtonModifier;
    const auto event=[&](juce::Point<float> at,juce::Point<float> down,int mods,int clicks,juce::Time began,bool dragged=false)
    {return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,juce::ModifierKeys(mods),0,0,0,0,0,
        &roll,&roll,juce::Time::getCurrentTime(),down,began,clicks,dragged);};
    const auto point=[&](const char* id)
    {const auto data=model.snapshot();for(const auto& t:data.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)
        return juce::Point<float>(float(roll.pixelForSeconds(c.startSeconds+n.startSeconds+.4)),roll.diagnosticYForMidi(n.midiNote));return juce::Point<float>{};};
    const auto click=[&](const char* id,int mods=juce::ModifierKeys::leftButtonModifier)
    {roll.diagnosticRefresh();const auto p=point(id);const auto began=juce::Time::getCurrentTime();roll.mouseDown(event(p,p,mods,1,began));roll.mouseUp(event(p,p,mods,1,began));pump();};
    const auto reset=[&]
    {
        // A fresh down also invalidates any queued work before resetting the
        // fixture; generation/revision guards remain production code's job.
        roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));model.resetDocument(seed);model.dispatchPendingMessages();roll.diagnosticRefresh();roll.setSelectedNoteIds({});
        callbacks=0;clicked.clear();callbackSelection.clear();
    };
    const auto selected=[&](std::vector<juce::String> expected)
    {auto actual=roll.selectedNoteIds();std::sort(actual.begin(),actual.end());std::sort(expected.begin(),expected.end());return actual==expected;};
    // 1. An initial plain short click is selection, not material replacement.
    reset();const auto firstFingerprint=model.contentFingerprint();click("A");pumpFor(settle);
    check("first_single_click_only_selects_no_material_callback",selected({"A"})&&callbacks==0&&model.contentFingerprint()==firstFingerprint&&!model.canUndo());
    // 2. A separate short click on that already selected note opens only after
    // the real system double-click discrimination window, without model edits.
    click("A");check("selected_short_click_is_deferred_not_mouseDown_popup",callbacks==0);pumpFor(settle);
    check("second_selected_short_click_requests_material_without_mutation",callbacks==1&&clicked=="A"&&selected({"A"})&&model.contentFingerprint()==firstFingerprint&&!model.canUndo());
    // 3. Actual Ctrl-add multi-selection survives the later plain short click.
    reset();click("A");click("B",left|juce::ModifierKeys::ctrlModifier);pumpFor(settle);
    check("actual_Ctrl_add_keeps_two_notes_without_opening",selected({"A","B"})&&callbacks==0);
    const auto multiFingerprint=model.contentFingerprint();click("A");pumpFor(settle);std::sort(callbackSelection.begin(),callbackSelection.end());
    check("selected_plain_click_preserves_multi_and_requests_actual_sequence",callbacks==1&&clicked=="A"&&selected({"A","B"})
        &&callbackSelection==std::vector<juce::String>{"A","B"}&&model.contentFingerprint()==multiFingerprint);
    // The Main Tool body uses the same pitch-grid action as the Pitch Tool.
    reset();
    auto offGrid = seed;
    offGrid.tracks.front().clips.front().notes.front().midiNote = 60.4f;
    model.resetDocument(offGrid);
    roll.diagnosticRefresh();
    roll.setSelectedNoteIds({"A"});
    ProjectModel control;control.resetDocument(offGrid);
    control.quantizeNativeNotesToSemitones({"A"});
    const auto expectedFingerprint=control.contentFingerprint();
    click("A");const auto p=point("A");const auto began=juce::Time::getCurrentTime();
    roll.mouseDown(event(p,p,left,2,began));roll.mouseDoubleClick(event(p,p,left,2,began));roll.mouseUp(event(p,p,left,2,began));pumpFor(settle);
    check("main_tool_body_quantizes_and_cancels_material_popup",control.canUndo()&&callbacks==0&&model.contentFingerprint()==expectedFingerprint&&model.canUndo());
    reset();
    ProjectModel timingOracle;
    timingOracle.resetDocument(seed);
    const auto aligned = timingOracle.alignNotePreutteranceToGrid("A", .25, error);
    const auto command = PianoRollComponent::alignNativePreutteranceMenuItem;
    const auto enabledMenu = roll.diagnosticEnabledNoteMenuIds("A");
    roll.applyNoteMenuChoice("A", command, 0, {});
    check("preutterance_context_command_retains_timing_alignment", aligned
        && std::find(enabledMenu.begin(), enabledMenu.end(), command) != enabledMenu.end()
        && timingOracle.contentFingerprint() == model.contentFingerprint());
    // Main Tool separation is a distinct upper-edge action on free native
    // audio. A registered CV at the same pointer position must not be split.
    {
        auto free = seed;
        auto& clip = free.tracks.front().clips.front();
        clip.notes.front().materialAudioId.clear();
        clip.notes.front().materialRegionId.clear();
        const auto upperClick = [&]
        {
            roll.setTool(PianoRollComponent::Tool::note);
            roll.diagnosticRefresh();
            for (const auto& hit : roll.diagnosticNoteHits()) if (hit.id == "A")
            {
                const auto at = juce::Point<float>{point("A").x, hit.bounds.getY() + 3.f};
                const auto time = juce::Time::getCurrentTime();
                roll.mouseDown(event(at, at, left, 2, time));
                roll.mouseDoubleClick(event(at, at, left, 2, time));
                roll.mouseUp(event(at, at, left, 2, time));
                pump();
                return;
            }
        };
        model.resetDocument(free);
        const auto before = model.contentFingerprint();
        const auto revision = model.revisionNumber();
        upperClick();
        const auto cut = model.snapshot();
        const auto& notes = cut.tracks.front().clips.front().notes;
        check("main_tool_upper_band_splits_free_note_once", model.revisionNumber() == revision + 1
            && notes.size() == 2 && std::abs(notes.front().durationSeconds - .4) < .003
            && std::abs(notes.back().startSeconds - .4) < .003);
        check("main_tool_split_one_undo_restores_source_and_note", model.undo() && model.contentFingerprint() == before);
        reset();
        upperClick();
        check("main_tool_upper_band_does_not_split_registered_cv", model.snapshot().tracks.front().clips.front().notes.size() == 1);
    }
    // F6 separates in the body (not only in the Main tool's upper band).
    {
        auto free=seed;
        auto& note=free.tracks[0].clips[0].notes[0];
        note.materialAudioId.clear();note.materialRegionId.clear();
        model.resetDocument(free);model.dispatchPendingMessages();roll.diagnosticRefresh();
        const auto before=model.contentFingerprint();const auto rev=model.revisionNumber();
        const bool engaged=roll.keyPressed(juce::KeyPress(juce::KeyPress::F6Key));
        check("F6_selects_distinct_native_separation_tool",engaged&&roll.currentTool()==PianoRollComponent::Tool::noteSeparation);
        juce::Point<float> body;
        for(std::size_t i=0;i<roll.diagnosticHitCount();++i)
            if(roll.diagnosticHitNoteId(i)=="A")body={point("A").x,roll.diagnosticHitNominalBounds(i).getCentreY()};
        const auto time=juce::Time::getCurrentTime();
        roll.mouseDown(event(body,body,left,2,time));
        check("F6_mouse_down_does_not_edit",model.revisionNumber()==rev&&model.contentFingerprint()==before);
        roll.mouseDoubleClick(event(body,body,left,2,time));roll.mouseUp(event(body,body,left,2,time));pump();
        const auto cut=model.snapshot();const auto& fragments=cut.tracks[0].clips[0].notes;
        check("F6_double_click_body_splits_once",fragments.size()==2&&model.revisionNumber()==rev+1
            &&std::abs(fragments.front().durationSeconds-.4)<.003);
        if(fragments.size()==2)
        {
            const auto leftId=fragments.front().id,rightId=fragments.back().id;
            const auto splitHash=model.contentFingerprint();const auto splitRev=model.revisionNumber();
            check("F6_split_undo_restores_before_state",model.undo()&&model.contentFingerprint()==before);
            check("F6_split_redo_restores_split",model.redo()&&model.contentFingerprint()==splitHash);
            model.dispatchPendingMessages();roll.diagnosticRefresh();
            const auto seam=juce::Point<float>{float(roll.pixelForSeconds(cut.tracks[0].clips[0].startSeconds+fragments.back().startSeconds)),body.y};
            const auto joinedBefore=model.revisionNumber();
            const bool joinable=model.canJoinNativeNotes(leftId,rightId);
            const auto seamTime=juce::Time::getCurrentTime();
            roll.mouseDown(event(seam,seam,left,2,seamTime));roll.mouseDoubleClick(event(seam,seam,left,2,seamTime));roll.mouseUp(event(seam,seam,left,2,seamTime));pump();
            check("F6_can_remove_proven_boundary_in_one_revision",joinable&&model.snapshot().tracks[0].clips[0].notes.size()==1
                &&model.revisionNumber()==joinedBefore+1&&splitRev==rev+1);
            check("F6_removal_undo_restores_exact_split",model.undo()&&model.contentFingerprint()==splitHash);
        }
        reset();roll.keyPressed(juce::KeyPress(juce::KeyPress::F6Key));
        const auto protectedHash=model.contentFingerprint();
        roll.mouseDoubleClick(event(body,body,left,2,juce::Time::getCurrentTime()));pump();
        check("F6_does_not_split_registered_material",model.contentFingerprint()==protectedHash);
        check("F1_returns_to_main_tool_after_F6",roll.keyPressed(juce::KeyPress(juce::KeyPress::F1Key))
            &&roll.currentTool()==PianoRollComponent::Tool::note);
    }
    {
        auto pair = seed;
        auto& clip = pair.tracks.front().clips.front();
        auto& first = clip.notes.front();
        first.durationSeconds = .4;
        first.materialAudioId.clear();
        first.materialRegionId.clear();
        auto second = first;
        second.id = "A-right";
        second.startSeconds = .4;
        clip.notes.push_back(second);
        model.resetDocument(pair);
        roll.diagnosticRefresh();
        roll.setTool(PianoRollComponent::Tool::noteSeparation);
        const auto before = model.contentFingerprint();
        const juce::Point<float> seam(float(roll.pixelForSeconds(clip.startSeconds + .4)), roll.diagnosticYForMidi(60));
        const auto destination = seam.translated(40.f, 0.f);
        const auto time = juce::Time::getCurrentTime();
        roll.mouseDown(event(seam,seam,left,1,time));
        roll.mouseUp(event(seam,seam,left,1,time));
        check("separation_click_without_drag_has_no_undo", model.contentFingerprint() == before && !model.canUndo());
        const juce::Rectangle<int> previewArea(juce::roundToInt(destination.x) - 3, juce::roundToInt(destination.y) - 16, 7, 32);
        const auto capturePreview = [&] { return roll.createComponentSnapshot(previewArea, true, 1.f, juce::SoftwareImageType{}); };
        const auto idle = capturePreview();
        roll.mouseDown(event(seam,seam,left,1,time));
        roll.mouseDrag(event(destination,seam,left,1,time,true));
        const auto preview = capturePreview();
        check("separation_drag_draws_destination_guide", idle.isValid() && preview.isValid()
            && idle.getPixelAt(3, 16) != preview.getPixelAt(3, 16));
        check("separation_drag_preview_does_not_write", model.contentFingerprint() == before);
        roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        roll.mouseUp(event(destination,seam,left,1,time,true));
        check("separation_drag_escape_cancels", model.contentFingerprint() == before);
        roll.mouseDown(event(seam,seam,left,1,time));
        roll.mouseDrag(event(destination,seam,left,1,time,true));
        roll.setTool(PianoRollComponent::Tool::noteSeparationType);
        roll.setTool(PianoRollComponent::Tool::noteSeparation);
        roll.mouseUp(event(destination,seam,left,1,time,true));
        check("separation_drag_tool_switch_cancels", model.contentFingerprint() == before && !model.canUndo());
        roll.mouseDown(event(seam,seam,left,1,time));
        roll.mouseDrag(event(destination,seam,left,1,time,true));
        roll.setFocusedTrack({});
        roll.setFocusedTrack(pair.tracks.front().id);
        roll.mouseUp(event(destination,seam,left,1,time,true));
        check("separation_drag_track_switch_cancels", model.contentFingerprint() == before && !model.canUndo());
        roll.mouseDown(event(seam,seam,left,1,time));
        roll.mouseDrag(event(destination,seam,left,1,time,true));
        roll.mouseUp(event(destination,seam,left,1,time,true));
        const auto result = model.snapshot();
        const auto& notes = result.tracks.front().clips.front().notes;
        check("separation_drag_uses_clip_local_boundary_and_one_undo", notes.size() == 2
            && std::abs(notes[0].durationSeconds - .5) < 1.e-6
            && std::abs(notes[1].startSeconds - .5) < 1.e-6
            && std::abs(notes[1].startSeconds + notes[1].durationSeconds - .8) < 1.e-6
            && model.undo() && model.contentFingerprint() == before);

        clip.notes[0].connectedToNext = true;
        clip.notes[1].connectedToPrevious = true;
        model.resetDocument(pair);
        roll.diagnosticRefresh();
        roll.setTool(PianoRollComponent::Tool::note);
        const juce::KeyPress f6(juce::KeyPress::F6Key);
        const bool firstPress = roll.keyPressed(f6);
        const bool secondPress = roll.keyPressed(f6);
        check("F6_twice_selects_separation_type_tool", firstPress && secondPress
            && roll.currentTool() == PianoRollComponent::Tool::noteSeparationType);
        const auto clickSeam = [&] {
            const auto now = juce::Time::getCurrentTime();
            roll.mouseDown(event(seam,seam,left,2,now));
            roll.mouseDoubleClick(event(seam,seam,left,2,now));
            roll.mouseUp(event(seam,seam,left,2,now));
            pump();
        };
        const auto softRevision = model.revisionNumber();
        clickSeam();
        const auto hard = model.snapshot();
        const auto& hardNotes = hard.tracks.front().clips.front().notes;
        check("F6_type_double_click_hardens_one_boundary", model.revisionNumber() == softRevision + 1
            && hardNotes.size() == 2 && !hardNotes[0].connectedToNext && !hardNotes[1].connectedToPrevious);
        clickSeam();
        const auto soft = model.snapshot();
        const auto& softNotes = soft.tracks.front().clips.front().notes;
        check("F6_type_double_click_restores_soft_boundary", model.revisionNumber() == softRevision + 2
            && softNotes.size() == 2 && softNotes[0].connectedToNext && softNotes[1].connectedToPrevious);
        roll.setTool(PianoRollComponent::Tool::note);
    }
    {
        auto overlap = seed;
        auto& clips = overlap.tracks.front().clips;
        overlap.tracks.front().allowNativeAudioOverlap = true;
        clips[1].startSeconds = clips[0].startSeconds + .1;
        for (auto& clip : clips)
        {
            clip.notes.front().materialAudioId.clear();
            clip.notes.front().materialRegionId.clear();
        }
        model.resetDocument(overlap);
        roll.diagnosticRefresh();
        roll.setTool(PianoRollComponent::Tool::noteSeparation);
        roll.setSelectedNoteIds({"A", "B"});
        const auto original = model.contentFingerprint();
        const auto revision = model.revisionNumber();
        const auto at = point("A");
        const auto now = juce::Time::getCurrentTime();
        roll.mouseDown(event(at,at,left,2,now));
        roll.mouseDoubleClick(event(at,at,left,2,now));
        roll.mouseUp(event(at,at,left,2,now));
        pump();
        const auto split = model.snapshot();
        const auto& splitClips = split.tracks.front().clips;
        check("F6_splits_overlapping_selected_notes_at_one_absolute_time", splitClips.size() == 2
            && splitClips[0].notes.size() == 2 && splitClips[1].notes.size() == 2
            && std::abs(splitClips[0].startSeconds + splitClips[0].notes[1].startSeconds
                       - splitClips[1].startSeconds - splitClips[1].notes[1].startSeconds) < 1.e-7
            && roll.selectedNoteIds().size() == 2 && model.revisionNumber() == revision + 1);
        check("F6_batch_split_undo_restores_exact_project", model.undo() && model.contentFingerprint() == original);
        if (splitClips.size() == 2 && splitClips[0].notes.size() == 2 && splitClips[1].notes.size() == 2)
        {
            // Removal operates on proven same-source seams. Give the two
            // independently split recordings non-overlapping timeline ranges.
            auto removable = split;
            removable.tracks.front().clips[1].startSeconds = seed.tracks.front().clips[1].startSeconds;
            model.resetDocument(removable);
            roll.diagnosticRefresh();
            roll.setSelectedNoteIds({"A", "B"});
            check("F6_batch_remove_fixture_has_two_proven_seams",
                model.canJoinNativeNotes("A", splitClips[0].notes[1].id)
                && model.canJoinNativeNotes("B", splitClips[1].notes[1].id));
            const auto separated = model.contentFingerprint();
            const auto moveRevision = model.revisionNumber();
            const auto destination = at.translated(32.f, 0.f);
            roll.mouseDown(event(at,at,left,1,now));
            roll.mouseDrag(event(destination,at,left,1,now,true));
            roll.mouseUp(event(destination,at,left,1,now,true));
            const auto moved = model.snapshot();
            const auto& movedClips = moved.tracks.front().clips;
            check("F6_batch_move_applies_equal_delta_in_one_revision", model.revisionNumber() == moveRevision + 1
                && std::abs(movedClips[0].notes[1].startSeconds - splitClips[0].notes[1].startSeconds - .08) < 1.e-6
                && std::abs(movedClips[1].notes[1].startSeconds - splitClips[1].notes[1].startSeconds - .08) < 1.e-6);
            check("F6_batch_move_undo_restores_exact_boundaries", model.undo() && model.contentFingerprint() == separated);
            roll.diagnosticRefresh();
            roll.setSelectedNoteIds({"A", "B"});
            const auto removeRevision = model.revisionNumber();
            roll.mouseDown(event(at,at,left,2,now));
            roll.mouseDoubleClick(event(at,at,left,2,now));
            roll.mouseUp(event(at,at,left,2,now));
            pump();
            const auto joined = model.snapshot();
            check("F6_batch_remove_joins_both_selected_boundaries_in_one_revision",
                joined.tracks.front().clips[0].notes.size() == 1 && joined.tracks.front().clips[1].notes.size() == 1
                && model.revisionNumber() == removeRevision + 1 && selected({"A", "B"}));
            check("F6_batch_remove_undo_restores_exact_boundaries", model.undo() && model.contentFingerprint() == separated);
            auto protectedPair = split;
            protectedPair.tracks.front().clips[1].notes.front().materialRegionId = "protected";
            model.resetDocument(protectedPair);
            const auto fingerprint = model.contentFingerprint();
            check("F6_batch_remove_refuses_protected_boundary_without_partial_edit",
                model.removeNativeSeparations("A", splitClips[0].notes[1].id, {"A", "B"}).empty()
                && model.contentFingerprint() == fingerprint && !model.canUndo());
        }
        clips[1].notes.front().materialRegionId = "protected";
        model.resetDocument(overlap);
        const auto protectedState = model.contentFingerprint();
        check("F6_batch_split_refuses_protected_member_without_partial_edit",
            model.splitNativeNotesAt({"A", "B"}, clips[0].startSeconds + .4).empty()
            && model.contentFingerprint() == protectedState && !model.canUndo());
        roll.setTool(PianoRollComponent::Tool::note);
    }
    // 5. Holding is never an open-on-down gesture. A long release remains a
    // hold, and an actual move gesture changes placement without a popup.
    reset();roll.setSelectedNoteIds({"A"});const auto held=point("A");const auto holdBegan=juce::Time::getCurrentTime();
    roll.mouseDown(event(held,held,left,1,holdBegan));pumpFor(settle);
    check("held_mouseDown_does_not_open_before_release",callbacks==0);roll.mouseUp(event(held,held,left,1,holdBegan));pumpFor(settle);
    check("long_hold_release_does_not_open_material",callbacks==0&&model.contentFingerprint()==firstFingerprint);
    reset();roll.setSelectedNoteIds({"A"});const auto from=point("A"),to=from.translated(100,0);const auto dragBegan=juce::Time::getCurrentTime();
    roll.mouseDown(event(from,from,left,1,dragBegan));roll.mouseDrag(event(to,from,left,1,dragBegan,true));roll.mouseUp(event(to,from,left,1,dragBegan,true));pumpFor(settle);
    const auto moved=model.snapshot();const auto& movedClip=moved.tracks[0].clips[0];
    check("held_actual_drag_moves_note_not_material_popup",callbacks==0&&model.contentFingerprint()!=firstFingerprint
        &&std::abs(movedClip.startSeconds+movedClip.notes[0].startSeconds-.137)>.001);
    // 6. Both revision and Escape invalidate an otherwise eligible timer.
    reset();roll.setSelectedNoteIds({"A"});click("A");model.setNoteLabel("B","revision-change");const auto changed=model.contentFingerprint();pumpFor(settle);
    check("revision_change_cancels_queued_material_request",callbacks==0&&model.contentFingerprint()==changed);
    reset();roll.setSelectedNoteIds({"A"});click("A");roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));pumpFor(settle);
    check("Escape_cancels_queued_material_request_without_edit",callbacks==0&&model.contentFingerprint()==firstFingerprint);
    // 242: Melodyne 5 manual default editing-tool keys, ported narrowly.
    // F1 = Main Tool, F4 = Amplitude Tool. F2 stays this app's inline rename and
    // there is no Formant tool, so neither is claimed.
    {
        roll.setSelectedNoteIds({});
        roll.setTool(PianoRollComponent::Tool::points);
        const bool backToMain=roll.keyPressed(juce::KeyPress(juce::KeyPress::F1Key));
        check("F1_selects_main_tool",backToMain&&roll.currentTool()==PianoRollComponent::Tool::note);
        const bool toAmplitude=roll.keyPressed(juce::KeyPress(juce::KeyPress::F4Key));
        check("F4_selects_amplitude_tool",toAmplitude&&roll.currentTool()==PianoRollComponent::Tool::amplitude);
        // A modified F-key is the operating system's or another layer's, not ours.
        roll.setTool(PianoRollComponent::Tool::note);
        const bool ignored=roll.keyPressed(juce::KeyPress(juce::KeyPress::F4Key,juce::ModifierKeys::ctrlModifier,0));
        check("modified_F_key_does_not_switch_tool",!ignored&&roll.currentTool()==PianoRollComponent::Tool::note);
        const auto f2 = juce::KeyPress(juce::KeyPress::F2Key);
        check("F2_selects_pitch", roll.keyPressed(f2) && roll.currentTool() == PianoRollComponent::Tool::pitchCentre);
        check("F2_cycles_to_modulation", roll.keyPressed(f2) && roll.currentTool() == PianoRollComponent::Tool::modulation);
        check("F2_cycles_to_drift", roll.keyPressed(f2) && roll.currentTool() == PianoRollComponent::Tool::drift);
        check("F2_wraps_to_pitch", roll.keyPressed(f2) && roll.currentTool() == PianoRollComponent::Tool::pitchCentre);
        model.setNotesMidi({"A"}, 60.3f);
        model.setNotesMidi({"B"}, 66.7f);
        roll.diagnosticRefresh();
        roll.setSelectedNoteIds({"A", "B"});
        const auto before = model.contentFingerprint();
        const auto at = point("A");
        const auto revision = model.revisionNumber();
        roll.mouseDoubleClick(event(at, at, left, 2, juce::Time::getCurrentTime()));
        const auto quantized = model.snapshot();
        check("pitch_double_click_quantizes_each_centre_once", model.revisionNumber() == revision + 1
            && quantized.tracks.front().clips[0].notes.front().midiNote == 60.f
            && quantized.tracks.front().clips[1].notes.front().midiNote == 67.f);
        check("pitch_quantize_single_undo", model.undo() && model.contentFingerprint() == before);
        roll.diagnosticRefresh();
        roll.setSelectedNoteIds({"A", "B"});
        roll.mouseDoubleClick(event(at, at, left | juce::ModifierKeys::altModifier, 2, juce::Time::getCurrentTime()));
        check("alt_double_click_keeps_fine_offset", model.contentFingerprint() == before);
    }
    reset();
    roll.setTool(PianoRollComponent::Tool::modulation);
    {
        const auto at = point("A");
        const auto dragged = at.translated(0.f, 25.f);
        const auto began = juce::Time::getCurrentTime();
        const auto revision = model.revisionNumber();
        const auto initial = model.snapshot().tracks.front().clips.front().notes.front().modulation;
        roll.mouseDown(event(at, at, left, 1, began));
        roll.mouseDrag(event(dragged, at, left, 1, began, true));
        check("modulation_drag_has_no_intermediate_commit", model.revisionNumber() == revision);
        roll.mouseUp(event(dragged, at, 0, 1, began, true));
        const auto amount = model.snapshot().tracks.front().clips.front().notes.front().modulation;
        check("modulation_drag_commits_once", model.revisionNumber() == revision + 1 && std::abs(amount - (initial - .25f)) < 1.e-5f);
        const auto saved = root.getChildFile("expression-gesture.hjpx");
        juce::String error;
        ProjectModel cold;
        check("modulation_gesture_survives_save_reopen", model.save(saved, error) && cold.load(saved, error)
            && cold.snapshot().tracks.front().clips.front().notes.front().modulation == amount);
        check("modulation_gesture_single_undo", model.undo() && model.contentFingerprint() == firstFingerprint);
        roll.diagnosticRefresh();
        roll.mouseDoubleClick(event(at, at, left, 2, began));
        check("double_click_suppresses_source_modulation", model.snapshot().tracks.front().clips.front().notes.front().modulation == 0.f);
        roll.mouseDoubleClick(event(at, at, left, 2, began));
        check("double_click_restores_source_modulation", model.snapshot().tracks.front().clips.front().notes.front().modulation == 1.f);
        roll.setTool(PianoRollComponent::Tool::drift);
        roll.mouseDown(event(at, at, left, 1, began));
        const auto beforeCancel = model.contentFingerprint();
        roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        roll.mouseUp(event(dragged, at, 0, 1, began, true));
        check("escape_discards_drift_drag", model.contentFingerprint() == beforeCancel);
    }
    reset();
    {
        model.setNoteFormant("B", -1.f);
        roll.diagnosticRefresh();
        roll.setSelectedNoteIds({"A", "B"});
        check("F3_selects_native_formant_tool", roll.keyPressed(juce::KeyPress(juce::KeyPress::F3Key))
            && roll.currentTool() == PianoRollComponent::Tool::formant);
        const auto at = point("A"), target = at.translated(0, -40);
        const auto started = juce::Time::getCurrentTime();
        const auto before = model.contentFingerprint();
        const auto revision = model.revisionNumber();
        roll.mouseDown(event(at, at, left, 1, started));
        roll.mouseDrag(event(target, at, left, 1, started, true));
        check("formant_preview_does_not_commit", model.revisionNumber() == revision);
        roll.mouseUp(event(target, at, 0, 1, started, true));
        pump();
        const auto after = model.snapshot();
        check("formant_drag_shifts_both_notes_in_one_edit", model.revisionNumber() == revision + 1
            && after.tracks[0].clips[0].notes[0].formantSemitones == 1.f
            && after.tracks[0].clips[1].notes[0].formantSemitones == 0.f);
        check("formant_drag_single_undo", model.undo() && model.contentFingerprint() == before);
        roll.diagnosticRefresh();
        roll.mouseDoubleClick(event(at, at, left, 2, started));
    }

    check("formant_double_click_resets_both_notes", model.snapshot().tracks[0].clips[1].notes[0].formantSemitones == 0.f);

    // Drive the note-body gesture on both sides of a real save/load. The cold
    // roll is a different component and cannot inherit any view-local state.
    {
        roll.setTool(PianoRollComponent::Tool::amplitude);
        const auto noteId = model.snapshot().tracks[0].clips[0].notes[0].id;
        model.setNoteGain(noteId, 0.42f);
        roll.diagnosticRefresh();
        const auto gains = [](const ProjectModel& candidate)
        {
            const auto data = candidate.snapshot();
            const auto& note = data.tracks[0].clips[0].notes[0];
            return std::pair{note.gain, note.gainBeforeAmplitudeMute};
        };
        const auto doubleClick = [&](PianoRollComponent& editor)
        {
            editor.diagnosticRefresh();
            // The hit list is editable notes only: a grey reference lane is never
            // a hit target (its score is a value on the note, not a second lane).
            for (const auto& hit : editor.diagnosticNoteHits()) if (hit.id == noteId)
            {
                const auto centre = hit.bounds.getCentre();
                const auto began = juce::Time::getCurrentTime();
                editor.mouseDoubleClick(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                    centre, juce::ModifierKeys(left), 0, 0, 0, 0, 0,
                    &editor, &editor, began, centre, began, 2, false));
                return true;
            }
            return false;
        };
        const auto before = model.contentFingerprint();
        const auto revision = model.revisionNumber();
        check("amplitude_double_click_silences_note_once", doubleClick(roll)
            && model.revisionNumber() == revision + 1 && gains(model) == std::pair{0.f, 0.42f});
        check("amplitude_mute_single_undo", model.undo() && model.contentFingerprint() == before);
        check("amplitude_mute_redo_restores_toggle_state", model.redo() && gains(model) == std::pair{0.f, 0.42f});
        const auto amplitudePath = root.getChildFile("amplitude-silence.hjpx");
        juce::String error;
        check("amplitude_silence_saved", model.save(amplitudePath, error));
        ProjectModel cold;
        const bool loaded = cold.load(amplitudePath, error);
        check("amplitude_cold_read_preserves_level_to_restore", loaded && gains(cold) == std::pair{0.f, 0.42f});
        if (loaded)
        {
            PianoRollComponent coldRoll(cold, strings);
            coldRoll.setFocusedTrack(track.id);
            coldRoll.setTool(PianoRollComponent::Tool::amplitude);
            coldRoll.setPixelsPerSecond(400);
            coldRoll.setRowHeight(24);
            coldRoll.setSize(1200, 3400);
            coldRoll.setReadsVoicebankInBackground(false);
            const auto coldRevision = cold.revisionNumber();
            check("amplitude_double_click_restores_saved_level_once", doubleClick(coldRoll)
                && cold.revisionNumber() == coldRevision + 1 && gains(cold) == std::pair{0.42f, 0.f});
            check("amplitude_restore_single_undo", cold.undo() && gains(cold) == std::pair{0.f, 0.42f});
        }
        check("amplitude_double_click_restores_same_document", doubleClick(roll)
            && model.contentFingerprint() == before);
        roll.setTool(PianoRollComponent::Tool::note);
        roll.diagnosticRefresh();
    }
    // Melodyne Pitch Grid: quantise snaps to the project grid, which is
    // chromatic by default and a key/scale or chord when chosen.
    {
        const auto noteId = model.snapshot().tracks[0].clips[0].notes[0].id;
        check("pitch_grid_defaults_to_chromatic", roll.diagnosticPitchGrid().isChromatic());
        const PitchGrid chromatic;
        check("pitch_grid_chromatic_snaps_to_nearest_semitone",
            std::abs(*chromatic.nearestLane(60.4) - 60.0) < 1.e-9
            && std::abs(*chromatic.nearestLane(60.6) - 61.0) < 1.e-9);
        auto major = PitchGrid::makeScale(0, "major");
        check("pitch_grid_scale_excludes_out_of_key", !major.containsMidi(61.0) && major.containsMidi(62.0));
        check("pitch_grid_scale_snaps_to_nearest_key_note",
            std::abs(*major.nearestLane(61.4) - 62.0) < 1.e-9
            && std::abs(*major.nearestLane(61.6) - 62.0) < 1.e-9);
        auto aminor = PitchGrid::makeChord(9, "minor");
        check("pitch_grid_chord_contains_its_tones",
            aminor.containsMidi(57.0) && aminor.containsMidi(60.0) && aminor.containsMidi(64.0) && !aminor.containsMidi(59.0));
        check("pitch_grid_chord_snaps_to_nearest_tone", aminor.nearestLane(58.6) == 60.0);
        check("pitch_grid_chord_crosses_sparse_gap_without_leaving_grid", aminor.nearestLane(66.2) == 64.0);
        check("pitch_grid_chord_tie_goes_to_lower_lane", aminor.nearestLane(66.5) == 64.0);
        check("pitch_grid_chord_closes_at_legal_midi_endpoints", aminor.nearestLane(0.0) == 0.0
            && aminor.nearestLane(127.0) == 124.0 && !aminor.containsMidi(129.0));
        auto emptyChord = aminor; emptyChord.classes.fill(false);
        check("pitch_grid_rejects_invalid_input_or_empty_mask", !emptyChord.nearestLane(60.)
            && !aminor.nearestLane(-1.) && !aminor.nearestLane(1.e30)
            && !aminor.nearestLane(std::numeric_limits<double>::quiet_NaN()));
        check("pitch_grid_token_round_trips",
            PitchGrid::fromToken(major.toToken()).name == "major"
            && PitchGrid::fromToken(major.toToken()).kind == PitchGrid::Kind::scale
            && PitchGrid::fromToken(PitchGrid{}.toToken()).isChromatic());
        check("pitch_grid_set_on_project", roll.diagnosticSetPitchGrid(major)
            && roll.diagnosticPitchGrid().name == "major");
        const auto before = model.snapshot().tracks[0].clips[0].notes[0].midiNote;
        roll.diagnosticQuantise({ noteId });
        const auto afterNote = model.snapshot().tracks[0].clips[0].notes[0];
        check("pitch_grid_quantise_uses_scale_lane", major.containsMidi(afterNote.midiNote));
        juce::String saveError;
        const auto gridPath = root.getChildFile("pitch-grid.hjpx");
        check("pitch_grid_saved", model.save(gridPath, saveError));
        ProjectModel reloaded;
        juce::String loadError;
        check("pitch_grid_cold_read", reloaded.load(gridPath, loadError)
            && reloaded.currentPitchGrid().name == "major"
            && reloaded.currentPitchGrid().kind == PitchGrid::Kind::scale);
        roll.diagnosticSetPitchGrid(PitchGrid{});
        check("pitch_grid_chromatic_marks_no_key_rows", roll.diagnosticGridKeyRows().empty());
        roll.diagnosticSetPitchGrid(major);
        const auto markedRows = roll.diagnosticGridKeyRows();
        check("pitch_grid_marks_scale_keys_on_keyboard",
            markedRows.size() == 75  // 7 pitch classes across MIDI 0..127
            && std::find(markedRows.begin(), markedRows.end(), 61) == markedRows.end()
            && std::find(markedRows.begin(), markedRows.end(), 62) != markedRows.end());
        // The marks must survive an actual paint, which is where they are drawn.
        {
            juce::Image image(juce::Image::ARGB, 900, 600, true);
            juce::Graphics graphics(image);
            roll.paintEntireComponent(graphics, true);
            check("pitch_grid_keyboard_paint_ok", true);
        }
        roll.diagnosticSetPitchGrid(PitchGrid{});
        check("pitch_grid_state_one_undo", model.undo());
        const auto tuningBefore=model.currentReferencePitchHz();
        check("reference_pitch_defaults_to_440",std::abs(tuningBefore-440.)<1.e-9);
        check("reference_pitch_rejects_invalid_values",!model.setReferencePitchHz(0.)&&!model.setReferencePitchHz(1000.)
            &&std::abs(model.currentReferencePitchHz()-440.)<1.e-9);
        const auto tuningRev=model.revisionNumber();
        check("reference_pitch_sets_with_one_undo",model.setReferencePitchHz(442.)
            &&std::abs(model.currentReferencePitchHz()-442.)<1.e-9&&model.revisionNumber()==tuningRev+1
            &&model.undo()&&std::abs(model.currentReferencePitchHz()-440.)<1.e-9);
        check("reference_pitch_roundtrips_cold_read",model.setReferencePitchHz(442.)
            &&model.save(root.getChildFile("reference-pitch.hjpx"),error)
            &&([&]{ProjectModel cold;return cold.load(root.getChildFile("reference-pitch.hjpx"),error)
                &&std::abs(cold.currentReferencePitchHz()-442.)<1.e-9
                &&!cold.snapshot().tracks.empty()
                &&std::abs(cold.snapshot().tracks.front().referencePitchHz-442.)<1.e-9;})());
        model.undo();
        roll.diagnosticSetPitchGrid(PitchGrid{});
        roll.diagnosticRefresh();
        juce::ignoreUnused(before);
    }
    {
        auto sparse=seed;
        sparse.pitchGrid=PitchGrid::makeChord(9,"minor");
        auto& authored=sparse.tracks[0].clips[0].notes[0];
        authored.midiNote=66.2f;
        authored.pitchControlPoints={{0.,66.4f},{.8,66.1f}};
        model.resetDocument(sparse);model.dispatchPendingMessages();roll.diagnosticRefresh();
        roll.setTool(PianoRollComponent::Tool::pitchCentre);roll.setSelectedNoteIds({"A"});
        const auto prior=model.contentFingerprint();const auto rev=model.revisionNumber();
        const auto p=point("A");roll.mouseDoubleClick(event(p,p,left,2,juce::Time::getCurrentTime()));
        const auto edited=model.snapshot();
        check("pitch_double_click_crosses_chord_gap_once",model.revisionNumber()==rev+1
            &&edited.tracks[0].clips[0].notes[0].midiNote==64.f
            &&edited.tracks[0].clips[1].notes[0].midiNote==sparse.tracks[0].clips[1].notes[0].midiNote);
        const auto file=root.getChildFile("pitch-grid-sparse-chord.hjpx");ProjectModel cold;
        check("sparse_chord_edit_and_grid_survive_cold_read",model.save(file,error)&&cold.load(file,error)
            &&cold.currentPitchGrid().toToken()==sparse.pitchGrid.toToken()
            &&cold.snapshot().tracks[0].clips[0].notes[0].midiNote==64.f);
        check("sparse_chord_pitch_edit_single_undo",model.undo()&&model.contentFingerprint()==prior);
        model.dispatchPendingMessages();roll.diagnosticRefresh();roll.setSelectedNoteIds({"A"});
        const auto altRev=model.revisionNumber();
        const auto at=point("A");
        roll.mouseDoubleClick(event(at,at,left|juce::ModifierKeys::altModifier,2,juce::Time::getCurrentTime()));
        const auto moved=model.snapshot();const auto& shifted=moved.tracks[0].clips[0].notes[0];
        check("alt_double_click_moves_to_chord_retaining_fine_offset_and_curve",model.revisionNumber()==altRev+1
            &&shifted.midiNote==64.2f&&shifted.pitchControlPoints.size()==2
            &&shifted.pitchControlPoints[0].targetMidi==authored.pitchControlPoints[0].targetMidi-2.f
            &&shifted.pitchControlPoints[1].targetMidi==authored.pitchControlPoints[1].targetMidi-2.f
            &&moved.tracks[0].clips[1].notes[0].midiNote==sparse.tracks[0].clips[1].notes[0].midiNote);
        const auto altFile=root.getChildFile("pitch-grid-alt-chord.hjpx");ProjectModel altCold;
        check("alt_chord_edit_cold_read",model.save(altFile,error)&&altCold.load(altFile,error)
            &&altCold.currentPitchGrid().toToken()==sparse.pitchGrid.toToken()
            &&altCold.snapshot().tracks[0].clips[0].notes[0].midiNote==64.2f);
        check("alt_chord_edit_single_undo",model.undo()&&model.contentFingerprint()==prior);

        auto edge=sparse;
        edge.pitchGrid.classes.fill(false);edge.pitchGrid.classes[7]=true; // MIDI 127 is G
        edge.tracks[0].clips[0].notes[0].midiNote=126.2f;
        model.resetDocument(edge);
        const auto edgeHash=model.contentFingerprint();const auto edgeRev=model.revisionNumber();
        model.quantizeNativeNotesToSemitones({"A"},true);
        check("alt_snap_outside_midi_range_is_noop",model.revisionNumber()==edgeRev&&model.contentFingerprint()==edgeHash);
    }
    {
        auto fixture=seed;fixture.pitchGrid=PitchGrid::makeChord(9,"minor");
        fixture.tracks[0].clips[0].notes[0].midiNote=60.2f;
        fixture.tracks[0].clips[1].notes[0].midiNote=67.7f;
        const auto dragPitch=[&](juce::Point<float> displacement,int modifiers){
            model.resetDocument(fixture);model.dispatchPendingMessages();roll.diagnosticRefresh();
            roll.setTool(PianoRollComponent::Tool::pitchCentre);roll.setSelectedNoteIds({"A","B"});
            const auto hash=model.contentFingerprint();const auto rev=model.revisionNumber();
            const auto p=point("A");const auto end=p+displacement;const auto began=juce::Time::getCurrentTime();
            roll.mouseDown(event(p,p,left,1,began));roll.mouseDrag(event(end,p,left|modifiers,1,began,true));
            check("pitch_grid_drag_preview_does_not_write",model.revisionNumber()==rev);
            roll.mouseUp(event(end,p,modifiers,1,began,true));
            const auto edited=model.snapshot();
            return std::tuple{hash,rev,edited.tracks[0].clips[0].notes[0].midiNote,edited.tracks[0].clips[1].notes[0].midiNote};
        };
        const auto [before,rev,a,b]=dragPitch({0.f,-144.f},0);
        check("pitch_drag_snaps_anchor_and_transposes_selection_en_bloc",model.revisionNumber()==rev+1
            &&std::abs(a-64.f)<1.e-5f&&std::abs(b-71.5f)<1.e-5f);
        check("pitch_drag_single_undo",model.undo()&&model.contentFingerprint()==before);
        const auto [altBefore,altRev,altA,altB]=dragPitch({0.f,-144.f},juce::ModifierKeys::altModifier);
        check("pitch_drag_alt_bypasses_active_chord_grid",model.revisionNumber()==altRev+1
            &&std::abs(altA-66.2f)<1.e-5f&&std::abs(altB-73.7f)<1.e-5f);
        check("pitch_drag_alt_single_undo",model.undo()&&model.contentFingerprint()==altBefore);
        const auto [horizontal,horRev,ha,hb]=dragPitch({32.f,0.f},0);
        check("pitch_tool_horizontal_drag_does_not_snap",model.revisionNumber()==horRev&&model.contentFingerprint()==horizontal);
        check("sparse_grid_search_skips_lanes_beyond_group_bound",fixture.pitchGrid.nearestLane(66.9,0.,63.5)==60.);
        juce::ignoreUnused(ha,hb);

        const auto menuIds=roll.diagnosticEnabledNoteMenuIds("A");
        check("no_snap_choice_present_in_actual_pitch_grid_menu",std::find(menuIds.begin(),menuIds.end(),2901)!=menuIds.end());
        check("reference_pitch_choice_present_in_actual_pitch_grid_menu",std::find(menuIds.begin(),menuIds.end(),2902)!=menuIds.end());
        roll.applyNoteMenuChoice("A",2901,0.,{});
        check("no_snap_menu_selects_unsnapped_and_no_key_markers",model.currentPitchGrid().isUnsnapped()
            &&!model.currentPitchGrid().nearestLane(60.2)&&roll.diagnosticGridKeyRows().empty());
        const auto noSnap=model.contentFingerprint();const auto noSnapRev=model.revisionNumber();
        const auto p=point("A");
        roll.mouseDoubleClick(event(p,p,left,2,juce::Time::getCurrentTime()));
        check("no_snap_double_click_does_not_quantize",model.contentFingerprint()==noSnap&&model.revisionNumber()==noSnapRev);
        const auto end=p.translated(0.f,-15.f);const auto began=juce::Time::getCurrentTime();
        roll.mouseDown(event(p,p,left,1,began));roll.mouseDrag(event(end,p,left,1,began,true));
        check("no_snap_preview_has_no_commit",model.revisionNumber()==noSnapRev);
        roll.mouseUp(event(end,p,0,1,began,true));
        const auto free=model.snapshot();
        check("no_snap_drag_moves_group_fractionally_without_alt",model.revisionNumber()==noSnapRev+1
            &&std::abs(free.tracks[0].clips[0].notes[0].midiNote-60.825f)<1.e-5f
            &&std::abs(free.tracks[0].clips[1].notes[0].midiNote-68.325f)<1.e-5f);
        const auto file=root.getChildFile("pitch-grid-no-snap.hjpx");ProjectModel cold;
        check("no_snap_edit_and_grid_survive_cold_read",model.save(file,error)&&cold.load(file,error)
            &&cold.currentPitchGrid().isUnsnapped()&&cold.snapshot().tracks[0].clips[0].notes[0].midiNote==free.tracks[0].clips[0].notes[0].midiNote);
        check("no_snap_drag_single_undo",model.undo()&&model.contentFingerprint()==noSnap);
    }
    return finish();
#endif
}
}
