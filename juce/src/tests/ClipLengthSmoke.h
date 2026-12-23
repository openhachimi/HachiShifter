#pragma once
#include <iostream>

namespace hachi
{
bool MainComponent::diagnosticClipLength(const juce::File& output)
{
    if (output.createDirectory().failed()) return false;
    stopTimer(); audio.stop(); pianoRoll.setReadsVoicebankInBackground(false);
    bool ok = true; juce::String log;
    const auto check = [&](const juce::String& name, bool pass)
    { ok &= pass; log += name + "=" + (pass ? "PASS" : "FAIL") + "\n"; std::cout << name << '=' << pass << std::endl; };
    const auto near = [](double a, double b) { return std::abs(a - b) < 1.e-8; };
    {
        const float exact=.123456789f;
        DecibelGainDialog gain(strings,"gain",exact,4.f,this);PanValueDialog pan(strings,"pan",-exact,this);
        check("mix_readout_no_rounding",gain.value()==exact&&pan.value()==-exact);
        check("db_range_and_mute",DecibelGainDialog::parse(" -inf dB ",2)==0.f&&DecibelGainDialog::parse("-120",4)==1.e-6f
            &&!DecibelGainDialog::parse("+7",2)&&DecibelGainDialog::parse("+7 dB",4).has_value());
        check("pan_range",PanValueDialog::parse(" -1 ")==-1.f&&PanValueDialog::parse(".125")==.125f&&!PanValueDialog::parse("1.1"));
        for(const auto* bad:{"","NaN","inf","--1","0.5x"})check("invalid_mix_input",!PanValueDialog::parse(bad)&&!DecibelGainDialog::parse(bad,4));
        ProjectModel mix;ProjectData d;TrackData t;t.id="mix";t.trackType=TrackType::hachi;ClipData c;c.id="gain";c.gain=0;c.durationSeconds=1;t.clips={c};d.tracks={t};mix.resetDocument(d);
        mix.setClipGain(c.id,1.e-6f);check("minus_120_is_not_silence",mix.snapshot().tracks[0].clips[0].gain==1.e-6f&&mix.undo()&&!mix.canUndo());
        TrackListComponent list(mix,strings);list.setSize(320,230);mix.dispatchPendingMessages();
        juce::String gainId,panId;list.onTrackGainRequested=[&](auto id){gainId=id;};list.onTrackPanRequested=[&](auto id){panId=id;};
        const auto event=[&](float x,float y){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),{x,y},juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,&list,&list,juce::Time::getCurrentTime(),{x,y},juce::Time::getCurrentTime(),1,false);};
        for(const auto& click:{event(190,90),event(90,108)}){list.mouseDown(click);list.mouseUp(click);}
        check("readouts_target_track_without_drag",gainId==t.id&&panId==t.id&&!mix.canUndo());
        const auto drag=event(180,66);list.mouseDown(drag);mix.setTrackVolume(t.id,.73f);list.mouseUp(drag);
        check("stale_mixer_drag_rejected",mix.snapshot().tracks[0].volume==.73f&&mix.undo()&&!mix.canUndo());
        list.mouseDown(drag);list.mouseUp(drag);check("normal_rail_drag_preserved",mix.canUndo()&&mix.undo()&&!mix.canUndo());
        auto other=t;other.id="second";other.clips.clear();d.tracks.push_back(other);mix.resetDocument(d);mix.dispatchPendingMessages();
        const auto title=event(48,37),bottom=title.withNewPosition(juce::Point<int>{48,210}),outside=title.withNewPosition(juce::Point<int>{-10,210});
        const auto start=mix.savePoint();list.mouseDown(title);list.mouseDrag(bottom);
        check("reorder_preview_only",mix.savePoint()==start&&!mix.canUndo());
        const auto escaped=list.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));list.mouseUp(bottom);
        check("reorder_escape",escaped&&mix.savePoint()==start);
        list.mouseDown(title);list.mouseDrag(bottom);list.mouseUp(outside);check("reorder_outside_cancel",mix.savePoint()==start);
        list.mouseDown(title);list.mouseDrag(bottom);mix.setTrackPan(t.id,.25f);list.mouseUp(bottom);
        check("reorder_stale_no_write",mix.snapshot().tracks.front().id==t.id&&mix.undo()&&!mix.canUndo());
        list.mouseDown(title);list.mouseDrag(bottom);list.mouseUp(bottom);
        check("reorder_title_one_undo",mix.snapshot().tracks.front().id==other.id&&mix.undo()&&mix.savePoint()==start&&!mix.canUndo());
    }
    {
        ProjectModel local;ProjectData data;TrackData lane;lane.id="owner";lane.compose=true;lane.trackType=TrackType::hachi;
        lane.pitchAlgorithm=PitchAlgorithm::mld5;ClipData clip;clip.id="edit";clip.durationSeconds=clip.sourceDurationSeconds=1.;
        clip.sourceFile=output.getChildFile("derived.wav");clip.nativeSourcePitchPending=true;
        NoteData n;n.id="note";n.durationSeconds=1.;n.midiNote=n.sourceMidiCenter=60;n.sourcePitchMeasured=true;
        n.contour={{0,0,0,true},{.5,20,15,true},{1,0,0,true}};clip.notes={n};lane.clips={clip};data.tracks={lane};local.resetDocument(data);
        const auto current=[&]{return local.snapshot().tracks[0].clips[0];};const auto origin=local.savePoint();
        local.setClipGain(clip.id,.4f);local.setClipFades(clip.id,.1,.2);local.setClipGainEnvelope(clip.id,{{0,-6},{.5,-3}});
        local.setClipMuted(clip.id,true);local.setClipNoteHints(clip.id,true);local.setClipNormalDisplay(clip.id,true);
        check("delta_length",local.setClipEditableLength(clip.id,.7));const auto edited=local.savePoint();
        check("late_pitch_after_clip_changes",local.setNativeTrimSourceAnalysis(clip.sourceFile,{n},{},local.documentIdentity())&&current().nativeSourcePitchComplete);
        const auto facts=current().nativeSourcePitch;
        check("undo_length_retains_late_pitch",facts&&local.undo()&&near(current().durationSeconds,1)&&current().nativeSourcePitch==facts&&!current().nativeSourcePitchPending);
        check("independent_display_undo",local.undo()&&!current().showNormalDisplay&&current().showNoteHints&&local.undo()&&!current().showNoteHints);
        check("independent_mute_envelope_fades_gain",local.undo()&&!current().muted&&local.undo()&&current().gainEnvelope.empty()
            &&local.undo()&&near(current().fadeInSeconds,0)&&near(current().fadeOutSeconds,0)&&local.undo()&&current().gain==1.f);
        check("clip_history_exact_save_point",local.savePoint()==origin&&!local.canUndo()&&current().nativeSourcePitch==facts);
        int count=0;while(local.redo())++count;const auto after=current();
        check("seven_redos_keep_analysis",count==7&&after.nativeSourcePitch==facts&&after.gain==.4f&&after.muted&&after.showNormalDisplay&&after.showNoteHints
            &&after.gainEnvelope.size()==2&&near(after.fadeOutSeconds,.2)&&near(after.durationSeconds,.7)&&local.savePoint()==edited);
        auto pair=data;auto sibling=n;sibling.id="sibling";sibling.startSeconds=1.;pair.tracks[0].clips[0].notes.push_back(sibling);
        local.resetDocument(pair);const auto baseline=local.savePoint();const auto revision=local.revisionNumber();
        auto view=local.snapshot();local.setNoteGain(n.id,.6f);
        check("single_gain_keeps_dev_fast_refresh",local.refreshNativeGain(view,revision)&&view.tracks[0].clips[0].notes[0].gain==.6f);
        check("mute_keeps_previous_level",local.toggleNativeNoteAmplitudeMute(n.id)&&current().notes[0].gainBeforeAmplitudeMute==.6f);
        check("revision_guarded_group_gain",local.setNoteGains({{n.id,.4f},{sibling.id,.8f}},local.revisionNumber())&&current().notes[0].gainBeforeAmplitudeMute==0);
        local.setNotesAmplitudeEnvelopeBase({n.id,sibling.id},135);
        const std::vector<AmplitudeEnvelopePoint> line{{0,-12},{.5,-3,true,true}};
        check("two_envelopes_one_step",local.setNotesAmplitudeEnvelopes({{n.id,line},{sibling.id,line}}));
        const auto latest=local.savePoint();
        check("reject_incomplete_loudness_transactions",!local.setNoteGains({{n.id,1},{"missing",1}})&&!local.setNoteGains({{n.id,1}},revision)
            &&!local.setNotesAmplitudeEnvelopes({{n.id,{{0,-4},{.5,-1}}},{sibling.id,{}}})&&latest==local.savePoint());
        check("late_analysis_after_note_delta",local.setNativeTrimSourceAnalysis(clip.sourceFile,{n},{},local.documentIdentity()));
        const auto late=current().nativeSourcePitch;
        check("undo_envelopes_and_base",local.undo()&&current().notes[0].amplitudeEnvelope.empty()&&current().notes[1].amplitudeEnvelope.empty()
            &&current().notes[1].amplitudeEnvelopeBasePercent==135&&local.undo()&&current().notes[0].amplitudeEnvelopeBasePercent==100);
        check("undo_group_recovers_mute_memory",local.undo()&&current().notes[0].gain==0&&current().notes[0].gainBeforeAmplitudeMute==.6f&&current().notes[1].gain==1);
        check("undo_preserves_measurement_and_savepoint",local.undo()&&current().notes[0].gain==.6f&&local.undo()&&!local.canUndo()&&local.savePoint()==baseline&&late&&current().nativeSourcePitch==late);
        local.setNoteGain(n.id,1);local.setNoteGain(n.id,std::numeric_limits<float>::quiet_NaN());
        int replayed=0;while(local.redo())++replayed;
        check("redo_levels_preserves_seam_and_source",replayed==5&&local.savePoint()==latest&&current().nativeSourcePitch==late
            &&current().notes[0].amplitudeEnvelope.at(1).nativeSeamAnchor&&current().notes[1].amplitudeEnvelope.at(1).linearToNext);
        {
            const juce::ScopedValueSetter<decltype(pianoRoll.onNoteSelected)> silent(pianoRoll.onNoteSelected,{});
            project.resetDocument(pair);selectedTrackId=lane.id;selectedClipId=clip.id;selectedNoteId=n.id;
            pianoRoll.setFocusedTrack(lane.id);pianoRoll.setFocusedClip(clip.id);pianoRoll.diagnosticRefresh();
            pianoRoll.setSelectedNoteIds({n.id,sibling.id});parameterMode=ParameterMode::volume;
            smoothSlider.setEnabled(true);smoothSlider.setRange(-60,12,.1);smoothSlider.onDragStart();
            for(double db:{-3.,-5.,-6.})smoothSlider.setValue(db,juce::sendNotificationSync);
            check("volume_drag_preview_does_not_commit",!project.canUndo());smoothSlider.onDragEnd();
            const auto batch=project.snapshot();const auto& editedNotes=batch.tracks[0].clips[0].notes;
            check("volume_slider_group_one_commit",std::abs(editedNotes[0].gain-.501187f)<.0001f&&editedNotes[0].gain==editedNotes[1].gain&&project.undo()&&!project.canUndo());
            smoothSlider.setEnabled(true);smoothSlider.onDragStart();smoothSlider.setValue(-8.,juce::sendNotificationSync);
            pianoRoll.setSelectedNoteIds({n.id});smoothSlider.onDragEnd();
            check("changed_selection_keeps_volume_redo",!project.canUndo()&&project.canRedo());
        }
        auto& pending=data.tracks[0].clips[0];pending.materialSourceAnalysisPending=true;pending.muted=true;pending.materialSourceResumeMuted=false;
        local.resetDocument(data);local.setClipMuted(clip.id,true);
        check("pending_mute_intent_and_undo",current().muted&&current().materialSourceResumeMuted&&local.undo()&&current().muted&&!current().materialSourceResumeMuted);
        project.resetDocument(data);
        const auto checked=[&]{auto menu=clipContextMenu(clip.id,.25);for(juce::PopupMenu::MenuItemIterator i(menu);i.next();)if(i.getItem().itemID==8)return i.getItem().isTicked;return false;};
        check("pending_menu_shows_requested_not_forced_mute",!checked());
        project.setClipMuted(clip.id,true);check("pending_menu_tracks_user_mute_and_undo",checked()&&project.undo()&&!checked()&&project.snapshot().tracks[0].clips[0].muted);
        local.setClipGain(clip.id,std::numeric_limits<float>::quiet_NaN());local.setClipFades(clip.id,0,std::numeric_limits<double>::infinity());
        check("invalid_mixer_input_preserves_redo",local.canRedo()&&!local.canUndo());
        data.tracks.front().clips.push_back(clip);local.resetDocument(data);local.setClipGain(clip.id,.2f);
        check("duplicate_clip_rejected_without_history",!local.canUndo()&&current().gain==1.f);
    }
    for (int mode = 0; mode < 4; ++mode)
    {
        ProjectData fixture; TrackData track; track.id = "length-track";
        track.trackType = mode == 1 ? TrackType::utau : mode == 2 ? TrackType::diffSinger : TrackType::hachi;
        track.compose = mode != 3; track.accompaniment = mode == 3;
        track.pitchAlgorithm = mode == 1 || mode == 2 ? PitchAlgorithm::utau : PitchAlgorithm::nsfHifigan;
        ClipData clip; clip.id = "length-clip"; clip.startSeconds = 3; clip.durationSeconds = 4;
        NoteData note; note.id = "length-note"; note.startSeconds = 1; note.durationSeconds = 2;
        note.midiNote = 60; note.pitchControlPoints = {{0,60}, {2,62}};
        clip.notes = {note}; clip.fadeInSeconds = .2; clip.fadeOutSeconds = .4;
        track.clips = {clip}; fixture.tracks = {track};
        project.resetDocument(fixture); project.dispatchPendingMessages();
        const auto first = [&] { return project.snapshot().tracks[0].clips[0]; };
        const auto tag = juce::String(mode) + "_";
        const auto revision = project.revisionNumber();
        auto menu = clipContextMenu(clip.id, 4);
        bool entry = false;
        bool outerOutput = false;
        for (juce::PopupMenu::MenuItemIterator i(menu); i.next();)
        {
            if (i.getItem().itemID == 7) entry = i.getItem().isEnabled && i.getItem().text == strings.text("clip.editLength");
            if (i.getItem().text == strings.text("output.choose")) outerOutput = i.getItem().subMenu != nullptr;
        }
        check(tag + "menu_available", entry);
        check(tag + "outer_output_menu_preserved", outerOutput);
        {
            auto dialog = makeClipLengthDialog(clip.id);
            check(tag + "dialog_current_seconds", dialog && near(dialog->getTextEditorContents("length").getDoubleValue(), 4));
            if (dialog)
            {
                auto* outputChoice = dialog->getComboBoxComponent("output");
                check(tag + "output_options_match_existing_menu", outputChoice && outputChoice->getNumItems() == 3
                    && outputChoice->getSelectedId() == 1 && outputChoice->isEnabled() == (mode == 1));
                if (outputChoice) outputChoice->setSelectedId(3, juce::sendNotificationSync);
                auto* editor = dialog->getTextEditor("length");
                editor->setText("0", false); editor->onTextChange();
                check(tag + "invalid_disables_apply", !dialog->getButton(0)->isEnabled());
                editor->setText("8.000000", false); editor->onTextChange();
                check(tag + "valid_enables_apply", dialog->getButton(0)->isEnabled());
                if (mode == 1)
                {
                    dialog->setSize(600, 360);
                    const auto image = dialog->createComponentSnapshot(dialog->getLocalBounds());
                    auto stream = output.getChildFile("clip-length-dialog.png").createOutputStream();
                    check("dialog_capture", stream && juce::PNGImageFormat().writeImageToStream(image, *stream));
                }
            }
        }
        check(tag + "open_cancel_no_edit", project.revisionNumber() == revision && near(first().durationSeconds, 4));
        for (const auto* invalid : {"", "0", "-1", "0.001", "nan", "inf", "1.2.3", "8oops"})
            check(tag + "reject_" + invalid, !applyClipLengthText(clip.id, invalid) && project.revisionNumber() == revision);
        check(tag + "extend_exactly", applyClipLengthText(clip.id, "8") && near(first().durationSeconds, 8) && near(first().startSeconds, 3));
        check(tag + "notes_pitch_fades_unchanged", near(first().notes[0].startSeconds, 1)
            && near(first().notes[0].durationSeconds, 2) && near(first().notes[0].pitchControlPoints.back().timeSeconds, 2)
            && near(first().notes[0].pitchControlPoints.back().targetMidi, 62) && near(first().fadeOutSeconds, .4));
        check(tag + "single_undo", project.revisionNumber() == revision + 1 && project.undo() && near(first().durationSeconds, 4));
        check(tag + "redo", project.redo() && near(first().durationSeconds, 8));
        const auto unchanged = project.revisionNumber();
        check(tag + "unchanged_no_undo", applyClipLengthText(clip.id, "8.000000") && project.revisionNumber() == unchanged);
        check(tag + "shorten_exactly", applyClipLengthText(clip.id, "2") && near(first().durationSeconds, 2)
            && near(first().notes[0].durationSeconds, 2) && near(first().notes[0].startSeconds, 1) && near(first().startSeconds, 3));
        juce::String error; ProjectModel loaded;
        const auto file = output.getChildFile(tag + "length.hjpx");
        check(tag + "save_reopen", project.save(file, error) && loaded.load(file, error)
            && near(loaded.snapshot().tracks[0].clips[0].durationSeconds, 2)
            && near(loaded.snapshot().tracks[0].clips[0].notes[0].startSeconds, 1)
            && near(loaded.snapshot().tracks[0].clips[0].notes[0].durationSeconds, 2));
        check(tag + "reextend_keeps_hidden_note_tail", loaded.setClipEditableLength(clip.id, 8)
            && near(loaded.snapshot().tracks[0].clips[0].notes[0].durationSeconds, 2));
        check(tag + "hide_whole_note_without_deleting", applyClipLengthText(clip.id, "0.5")
            && first().notes.size() == 1 && near(first().notes[0].startSeconds, 1)
            && applyClipLengthText(clip.id, "4") && near(first().notes[0].durationSeconds, 2));
        check(tag + "stale_id_rejected", !applyClipLengthText("deleted", "2") && !makeClipLengthDialog("deleted"));
        if (mode == 1)
        {
            project.resetDocument(fixture);
            auto edit = makeClipLengthDialog(clip.id);
            auto* draft = dynamic_cast<ClipEditDialog*>(edit.get());
            check("edit_dialog_has_shared_tool_configuration", draft != nullptr);
            if (draft)
            {
                const auto executable = output.getChildFile("fixture-resampler.exe");
                check("tool_path_fixture", executable.replaceWithText("UI fixture only; never executed"));
                draft->getComboBoxComponent("output")->setSelectedId(3, juce::sendNotificationSync);
                check("resampler_configuration_enabled", draft->configure.isEnabled());
                draft->resampler = executable;
                draft->getTextEditor("length")->setText("bad", false);
                const auto before = project.contentFingerprint();
                check("invalid_length_applies_neither_draft", !applyClipEditDialog(clip.id, *draft, error)
                    && project.contentFingerprint() == before);
                draft->getTextEditor("length")->setText("6", false);
                draft->wavtool = output.getChildFile("missing-tool.exe");
                check("invalid_tool_applies_neither_draft", !applyClipEditDialog(clip.id, *draft, error)
                    && project.contentFingerprint() == before);
                draft->wavtool = juce::File{};
                check("apply_length_and_resampler", applyClipEditDialog(clip.id, *draft, error)
                    && near(first().durationSeconds, 6) && near(first().notes[0].startSeconds, 1)
                    && near(first().notes[0].durationSeconds, 2)
                    && project.snapshot().tracks[0].outputEngine == UtauOutputEngine::resampler
                    && project.snapshot().tracks[0].outputResampler == executable);
                check("length_and_engine_one_undo",project.undo()&&project.contentFingerprint()==before&&project.redo()
                    &&near(first().durationSeconds,6)&&project.snapshot().tracks[0].outputResampler==executable);
                check("reject_stale_editor",!applyClipEditDialog(clip.id,*draft,error));
                auto reflected = makeClipLengthDialog(clip.id);
                check("editor_reads_back_selected_engine", reflected && reflected->getComboBoxComponent("output")->getSelectedId() == 3);
                auto outside = clipContextMenu(clip.id, 4); bool resamplerTicked = false;
                for (juce::PopupMenu::MenuItemIterator i(outside, true); i.next();)
                    if (i.getItem().itemID == 103) resamplerTicked = i.getItem().isTicked;
                check("outer_menu_reflects_editor_change", resamplerTicked);
                const auto saved = output.getChildFile("edit-engine.hjpx"); ProjectModel reopened;
                check("editor_engine_persists_in_project", project.save(saved, error) && reopened.load(saved, error)
                    && reopened.snapshot().tracks[0].outputEngine == UtauOutputEngine::resampler
                    && reopened.snapshot().tracks[0].outputResampler == executable);
                reflected->getComboBoxComponent("output")->setSelectedId(2, juce::dontSendNotification);
                const bool modelReady = backend::NsfHifiganRenderer::modelAvailable(preferences != nullptr
                    ? juce::File(preferences->getValue("algorithm.hifiganPath")) : juce::File{});
                const auto beforeHifi = project.contentFingerprint();
                check("editor_hifisampler_uses_existing_model_guard", applyClipEditDialog(clip.id, *reflected, error) == modelReady
                    && (modelReady ? project.snapshot().tracks[0].outputEngine == UtauOutputEngine::pcNsfHifigan
                                   : project.contentFingerprint() == beforeHifi));
                check("outside_engine_choice_still_works", outputEngineItemChosen(101, track.id)
                    && project.snapshot().tracks[0].outputEngine == UtauOutputEngine::inherit);
                reflected = makeClipLengthDialog(clip.id);
                check("editor_reflects_outside_choice", reflected && reflected->getComboBoxComponent("output")->getSelectedId() == 1);
                check("deleted_clip_rejects_editor_apply", !applyClipEditDialog("deleted", *draft, error));
            }
        }
        if (mode == 0)
        {
            auto collision = fixture;
            collision.tracks[0].allowNativeAudioOverlap = false;
            collision.tracks[0].clips[0].sourceFile = output.getChildFile("source.wav");
            auto next = collision.tracks[0].clips[0]; next.id = "neighbor"; next.startSeconds = 8;
            collision.tracks[0].clips.push_back(next);
            project.resetDocument(collision);
            check("extend_edit_area_without_extending_audio", applyClipLengthText(clip.id, "8")
                && near(first().durationSeconds, 8) && near(first().audioLength(), 4)
                && near(project.snapshot().tracks[0].clips[1].startSeconds, 8));
            check("shorten_keeps_full_audio_window", applyClipLengthText(clip.id, "0.5")
                && near(first().audioLength(), 4) && near(first().notes[0].durationSeconds, 2));
            const auto retained = output.getChildFile("retained-audio.hjpx");
            check("save_retained_audio", project.save(retained, error));
            ProjectModel retainedModel;
            check("reload_retains_audio_window", retainedModel.load(retained, error)
                && near(retainedModel.snapshot().tracks[0].clips[0].audioLength(), 4));
            check("reextend_restores_audio_window", retainedModel.setClipEditableLength(clip.id, 4)
                && near(retainedModel.snapshot().tracks[0].clips[0].audioLength(), 4));
            auto& source=collision.tracks[0].clips[0];source.audioStartSeconds=.75;source.audioDurationSeconds=3.;
            source.sourceOffsetSeconds=1.25;source.sourceDurationSeconds=2.;source.sourceTimeMap={{.75,0},{1.25,.9},{3.75,2}};
            project.resetDocument(collision);
            check("hide_entire_offset_recording",project.setClipEditableLength(clip.id,.25));
            check("short_edit_window_cold_load",retainedModel.loadSerializedState(project.serializeState(retained),retained,error));
            const auto reloaded=retainedModel.snapshot().tracks[0].clips[0];
            check("hidden_non_linear_clock_is_intact",near(reloaded.audioStartSeconds,.75)&&near(reloaded.audioLength(),3.)
                &&near(reloaded.sourceOffsetSeconds,1.25)&&reloaded.sourceTimeMap.size()==3
                &&near(reloaded.sourceTimeMap[1].targetSeconds,1.25)&&near(reloaded.sourceTimeMap[1].sourceSeconds,.9)
                &&near(reloaded.sourceTimeMap.back().targetSeconds,3.75));
            clipContextMenuItemChosen(8,clip.id,3.);check("clip_mute_toggle_and_undo",first().muted&&project.undo()&&!first().muted);
            collision.tracks[0].scoreReferenceOnly=true;project.resetDocument(collision);
            check("reference_score_read_only",!makeClipLengthDialog(clip.id)&&!project.setClipEditableLength(clip.id,8)&&!project.canUndo());
        }
    }
    return output.getChildFile("clip-length.txt").replaceWithText(log) && ok;
}
}
