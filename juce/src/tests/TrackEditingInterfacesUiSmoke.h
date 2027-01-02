#pragma once
#include "../MainComponent.h"
#include <iostream>

namespace hachi
{
inline bool MainComponent::diagnosticTrackEditingInterfacesUi(const juce::File& output)
{
    if(output.createDirectory().failed())return false;stopTimer();audio.stop();bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<'='<<pass<<std::endl;};
    project.resetDocument(ProjectData{});project.dispatchPendingMessages();selectedTrackId.clear();selectedClipId.clear();selectedNoteId.clear();pianoRoll.setReadsVoicebankInBackground(false);
    setSize(1400,1000);const auto startRevision=project.revisionNumber();
    menuItemSelected(36,2);const auto hachiId=selectedTrackId;
    menuItemSelected(861,2);const auto utauId=selectedTrackId;
    menuItemSelected(862,2);const auto dsId=selectedTrackId;
    const auto created=project.snapshot();
    check("existing_track_menu_creates_three_distinct_persisted_types",created.tracks.size()==3&&hachiId!=utauId&&utauId!=dsId
        &&effectiveTrackType(created.tracks[0])==TrackType::hachi&&effectiveTrackType(created.tracks[1])==TrackType::utau&&effectiveTrackType(created.tracks[2])==TrackType::diffSinger);
    check("typed_creation_one_undo_each",project.revisionNumber()==startRevision+3&&project.canUndo());
    check("fresh_tracks_never_autobind_a_global_voicebank",std::all_of(created.tracks.begin(),created.tracks.end(),[](const auto& t){return t.voicebankDirectory==juce::File{};}));
    const auto stable=project.contentFingerprint();const auto stableRevision=project.revisionNumber();
    const auto choose=[&](const juce::String& id){if(trackList.onTrackSelected)trackList.onTrackSelected(id);project.dispatchPendingMessages();refreshProjectControls();resized();};
    choose(hachiId);
    toolBanks[3].invoke(0);
    toolBanks[0].invoke(0);
    check("native_pointer_keeps_amplitude_lane", pianoRoll.currentTool()==PianoRollComponent::Tool::note
        && pianoRoll.amplitudeLaneVisible() && envelopeLane==EnvelopeLane::amplitude
        && toolBanks[0].getToggleState() && toolBanks[3].getToggleState());
    toolBanks[3].invoke(0);
    check("native_amplitude_button_closes_lane", !pianoRoll.amplitudeLaneVisible() && envelopeLane==EnvelopeLane::none);
    // dev 276 exposes these actions in F2/F4/F5/F6 banks, not duplicate loose buttons.
    const auto bankAction=[&](int index,const char* icon){const auto& bank=toolBanks[index];
        return bank.isVisible()&&!bank.getBounds().isEmpty()&&std::any_of(bank.choices.begin(),bank.choices.end(),
            [&](const auto& choice){return choice.icon==icon&&bool(choice.apply);});};
    check("hachi_interface_has_native_source_and_expression_groups",trackEditingHeading.getText().contains("HachiShifter")&&bankAction(4,"icon.trim")&&bankAction(5,"icon.connect")
        &&pitchAlgorithm.isVisible()&&bankAction(1,"icon.pitch")&&bankAction(1,"icon.drift")&&bankAction(3,"icon.breath")&&driftSlider.isVisible()&&!noteFlagsEditor.isVisible()&&!diffSingerTimingButton.isVisible());
    const auto inMore = [&](juce::Component& button)
    { return std::find(overflowComponents.begin(),overflowComponents.end(),&button)!=overflowComponents.end(); };
    const auto chooserInline = [&](const juce::String& name = {}) {
        return utauVoicebankButton.isVisible() && utauVoicebankButton.isEnabled() && utauVoicebankButton.onClick
            && utauVoicebankButton.getComponentID()=="utau-choose-voicebank"
            && utauVoicebankButton.getButtonText()==strings.text("utau.chooseVoicebank")
            && utauVoicebankHeading.getButtonText()==(name.isEmpty() ? juce::String{} : "UTAU | "+name)
            && (name.isEmpty() ? trackEditingHeading.isVisible() && !utauVoicebankHeading.isVisible() && utauVoicebankHeading.getBounds().isEmpty()
                && !inMore(utauVoicebankHeading) && utauVoicebankHeading.getTooltip().isEmpty()
                : !trackEditingHeading.isVisible() && trackEditingHeading.getBounds().isEmpty()
                && utauVoicebankHeading.isVisible() && utauVoicebankHeading.isEnabled() && utauVoicebankHeading.onClick
                && utauVoicebankHeading.getComponentID()=="utau-edit-voicebank"
                && utauVoicebankHeading.getWidth()>0 && utauVoicebankHeading.getRight()+3==utauVoicebankButton.getX()
                && utauVoicebankHeading.getY()==utauVoicebankButton.getY())
            && volumeParamButton.getWidth()>0 && utauVoicebankButton.getWidth()>0
            && volumeParamButton.getX()==utauVoicebankButton.getRight()+3
            && utauVoicebankButton.getY()==volumeParamButton.getY()
            && !spliceButton.isVisible() && spliceButton.getBounds().isEmpty() && !inMore(spliceButton);
    };
    check("native_connection_without_chooser",spliceButton.isVisible() && !utauVoicebankButton.isVisible()
        && utauVoicebankButton.getBounds().isEmpty() && !inMore(utauVoicebankButton));
    choose(utauId);
    check("empty_utau_voicebank_next_to_loudness",chooserInline());
    check("utau_interface_has_oto_velocity_flags_not_native_source_tools",trackEditingHeading.getText().contains("UTAU")&&wrenchButton.isVisible()&&noteAliasEditor.isVisible()
        &&noteConsonantVelocityEditor.isVisible()&&noteFlagsEditor.isVisible()&&flagCurveButton.isVisible()&&!trimButton.isVisible()&&!connectButton.isVisible()
        &&!pitchParamButton.isVisible()&&!diffSingerTimingButton.isVisible());
    choose(dsId);
    check("ds_has_no_stale_voicebank_or_connection",!utauVoicebankButton.isVisible()
        && utauVoicebankButton.getBounds().isEmpty() && !inMore(utauVoicebankButton)
        && !spliceButton.isVisible() && !inMore(spliceButton));
    check("unconfigured_DS_still_has_actual_DS_editing_interface",trackEditingHeading.getText().contains("DiffSinger")&&diffSingerModelButton.isVisible()&&diffSingerTimingButton.isVisible()
        &&diffSingerPronunciationButton.isVisible()&&diffSingerPitchButton.isVisible()&&diffSingerParametersButton.isVisible()&&diffSingerSettingsButton.isVisible()
        &&diffSingerContextLabel.isVisible()&&noteAliasEditor.isVisible()&&!noteFlagsEditor.isVisible()&&!noteConsonantVelocityEditor.isVisible()
        &&!pitchAlgorithm.isVisible()&&!stretchAlgorithm.isVisible()&&!trimButton.isVisible()&&!connectButton.isVisible()&&!wrenchButton.isVisible());
    check("DS_controls_reuse_existing_real_service_actions",bool(diffSingerModelButton.onClick)&&bool(diffSingerTimingButton.onClick)&&bool(diffSingerPronunciationButton.onClick)
        &&bool(diffSingerPitchButton.onClick)&&bool(diffSingerParametersButton.onClick)&&bool(diffSingerSettingsButton.onClick));
    choose(hachiId);choose(dsId);choose(utauId);choose(hachiId);
    check("interface_switch_is_view_only_no_score_engine_bank_type_mutation",project.contentFingerprint()==stable&&project.revisionNumber()==stableRevision);
    const auto current=project.snapshot();
    check("each_track_retains_own_type_after_repeated_selection",effectiveTrackType(current.tracks[0])==TrackType::hachi&&effectiveTrackType(current.tracks[1])==TrackType::utau&&effectiveTrackType(current.tracks[2])==TrackType::diffSinger);
    const auto screenshot=[&](const juce::String& id,const char* filename)
    {choose(id);auto out=output.getChildFile(filename).createOutputStream();return out&&juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()),*out);};
    check("actual_hachi_interface_screenshot",screenshot(hachiId,"interface-hachi.png"));
    check("actual_utau_interface_screenshot",screenshot(utauId,"interface-utau.png"));
    check("actual_DS_interface_screenshot",screenshot(dsId,"interface-diffsinger.png"));
    const auto onScreen=[&](const juce::Component& component){return component.isVisible()?(component.getWidth()>10&&component.getHeight()>10&&getLocalBounds().contains(component.getBounds()))
        :moreActionsButton.isVisible()&&!moreActionsButton.getBounds().isEmpty()&&std::find(overflowComponents.begin(),overflowComponents.end(),&component)!=overflowComponents.end();};
    setSize(980,1000);resized();
    check("DS_real_controls_have_nonempty_responsive_bounds",onScreen(diffSingerTimingButton)&&onScreen(diffSingerPronunciationButton)&&onScreen(diffSingerPitchButton)&&onScreen(diffSingerParametersButton)&&onScreen(diffSingerContextLabel));
    choose(utauId);
    check("utau_voicebank_compact_layout",chooserInline());
    setSize(640,800);resized();
    check("utau_voicebank_remains_reachable",chooserInline() ||
        (utauVoicebankButton.isVisible() && utauVoicebankButton.isEnabled() && inMore(utauVoicebankButton)
        && inMore(volumeParamButton) && moreActionsButton.isVisible() && !inMore(spliceButton)));
    setSize(980,1000);
    const auto longBank = output.getChildFile("Test voicebank with an unusually long folder name for the toolbar");
    check("utau_bind_test_bank",longBank.createDirectory().wasOk() && selectVoicebank(utauId,longBank));
    project.dispatchPendingMessages();
    check("utau_name_updates_on_binding",chooserInline(longBank.getFileName()) && utauVoicebankHeading.getWidth()<=300
        && utauVoicebankHeading.getTooltip().contains(longBank.getFullPathName())
        && utauVoicebankButton.getTooltip().contains(longBank.getFullPathName()));
    setSize(640,800);
    const auto more = diagnosticOverflowItems();
    const auto bankIndex = more.indexOf("UTAU | "+longBank.getFileName());
    check("utau_name_precedes_loudness_in_more",chooserInline(longBank.getFileName()) ||
        (bankIndex>=0 && more[bankIndex+1]==strings.text("utau.chooseVoicebank")
            && more[bankIndex+2]==volumeParamButton.getButtonText()));
    setSize(1280,800);
    check("utau_bank_second_row",editBarRows==2 && chooserInline(longBank.getFileName())
        && noteFlagsEditor.getY()==tuneViewButton.getY()+36 && !inMore(flagCurveButton)
        && noteFlagsEditor.getBottom()<=pianoViewport.getY());
    check("utau_bank_screenshot",screenshot(utauId,"utau-bank-wrap.png"));
    setSize(2400,900);
    check("utau_bank_single_row_when_wide",editBarRows==1 && !moreActionsButton.isVisible() && chooserInline(longBank.getFileName()));
    setSize(980,1000);choose(dsId);
    check("utau_bank_gone_on_switch",trackEditingHeading.isVisible() && !utauVoicebankHeading.isVisible() && utauVoicebankHeading.getBounds().isEmpty()
        && !inMore(utauVoicebankHeading) && utauVoicebankHeading.getButtonText().isEmpty());
    choose(utauId);
    check("utau_bank_name_on_return",chooserInline(longBank.getFileName()));
    const bool undone=project.undo();project.dispatchPendingMessages();
    check("utau_undo_restores_chooser",undone && chooserInline()
        && !utauVoicebankButton.getTooltip().contains(longBank.getFullPathName()));
    choose(dsId);
    const auto saved=output.getChildFile("three-track-interfaces.hachi");ProjectModel loaded;
    check("per_track_type_roundtrip",project.save(saved,error)&&loaded.load(saved,error)&&loaded.snapshot().tracks.size()==3
        &&effectiveTrackType(loaded.snapshot().tracks[0])==TrackType::hachi&&effectiveTrackType(loaded.snapshot().tracks[1])==TrackType::utau&&effectiveTrackType(loaded.snapshot().tracks[2])==TrackType::diffSinger);
    const auto right=trackAreaMenu(std::nullopt);bool rightHachi=false,rightUtau=false,rightDS=false;
    juce::PopupMenu::MenuItemIterator items(right,true);
    while(items.next()){const auto& item=items.getItem();rightHachi|=item.itemID==1;rightUtau|=item.itemID==861;rightDS|=item.itemID==862;}
    check("empty_area_reuses_the_same_three_typed_actions",rightHachi&&rightUtau&&rightDS);
    choose(dsId);
    const TimelineComponent::Anchor target{dsId,0.};
    const auto menu=trackAreaMenu(target);int offered=0,ticked=0;
    for(juce::PopupMenu::MenuItemIterator it(menu,true);it.next();){const auto& row=it.getItem();
        if(row.itemID>=editorTypeFirst&&row.itemID<=editorTypeLast){++offered;if(row.isTicked)ticked=row.itemID;}}
    check("all_editor_modes_in_ds_context",offered==5&&ticked==editorTypeLast);
    const auto base=project.revisionNumber();
    diffSingerBusy=true;trackAreaMenuItemChosen(editorTypeFirst,target);diffSingerBusy=false;
    check("prediction_blocks_conversion",project.revisionNumber()==base);
    trackAreaMenuItemChosen(editorTypeFirst,target);
    check("ds_to_dev_native_default",displayedTrackType==TrackType::hachi&&pitchAlgorithm.getSelectedId()==1&&bankAction(4,"icon.trim")&&project.revisionNumber()==base+1);
    menuItemSelected(editorTypeFirst+2,2);
    check("menu_chooses_jie_in_one_step",displayedTrackType==TrackType::utau&&pitchAlgorithm.getSelectedId()==8&&project.revisionNumber()==base+2);
    pitchAlgorithm.setSelectedId(9,juce::sendNotificationSync);
    check("picker_mou_no_bank_autobind",project.snapshot().tracks[2].utauMode==UtauMode::mou&&project.snapshot().tracks[2].voicebankDirectory==juce::File{}&&project.revisionNumber()==base+3);
    menuItemSelected(editorTypeLast,2);
    check("return_to_ds_controls",displayedTrackType==TrackType::diffSinger&&diffSingerPitchButton.isVisible()&&!pitchAlgorithm.isVisible());
    check("single_undo_restores_mou",project.undo()&&effectiveTrackType(project.snapshot().tracks[2])==TrackType::utau&&project.snapshot().tracks[2].utauMode==UtauMode::mou);
    check("redo_restores_ds",project.redo()&&trackIsDiffSinger(project.snapshot().tracks[2]));
    choose(hachiId);trackAreaMenuItemChosen(editorTypeFirst+1,target);
    check("context_target_not_active_track",selectedTrackId==hachiId&&displayedTrackType==TrackType::hachi&&effectiveTrackType(project.snapshot().tracks[2])==TrackType::utau);
    const auto pianoMenu=trackAreaMenu(target);bool piano=false;
    for(juce::PopupMenu::MenuItemIterator it(pianoMenu,true);it.next();)if(it.getItem().itemID==108)piano=it.getItem().isEnabled&&it.getItem().isTicked;
    check("utau_piano_default_and_menu",piano);trackAreaMenuItemChosen(108,target);
    check("piano_toggle_specific_track",!project.snapshot().tracks[2].utauPianoPreview&&project.snapshot().tracks[1].utauPianoPreview);
    const auto file=output.getChildFile("piano-off.hjpx");
    check("piano_setting_cold_reopen",project.save(file,error)&&loaded.load(file,error)&&!loaded.snapshot().tracks[2].utauPianoPreview);
    check("piano_setting_one_undo",project.undo()&&project.snapshot().tracks[2].utauPianoPreview&&project.redo()&&!project.snapshot().tracks[2].utauPianoPreview);
    const auto quickItem=[&](const TrackData& lane){
        juce::PopupMenu popup;addEditorTypeMenu(popup,lane);
        int result=0;
        for(juce::PopupMenu::MenuItemIterator it(popup,false);it.next();){
            const auto& row=it.getItem();
            if(row.itemID!=switchToUtau&&row.itemID!=switchToDiffSinger)continue;
            if(result!=0||row.text.isEmpty())return -1;
            if(row.isEnabled)result=row.itemID;
        }
        return result;
    };
    auto locked=created.tracks[1];locked.referenceOnly=true;
    check("quick_item_only_for_editable_singers",quickItem(created.tracks[0])==0&&quickItem(locked)==0
        &&quickItem(created.tracks[1])==switchToDiffSinger&&quickItem(created.tracks[2])==switchToUtau);
    auto score=created;
    const auto oto=output.getChildFile("oto-bank"),ds=output.getChildFile("ds-bank");
    oto.createDirectory();ds.createDirectory();ds.getChildFile("dsconfig.yaml").replaceWithText("acoustic: fixture.onnx\n");
    auto& lane=score.tracks[1];lane.utauMode=UtauMode::jie;lane.voicebankDirectory=oto;lane.clips.clear();
    ClipData phrase;phrase.id="exchange-clip";phrase.startSeconds=.25;phrase.durationSeconds=2;
    NoteData word;word.id="exchange-note";word.label="ni";word.midiNote=61;word.startSeconds=.5;word.durationSeconds=.75;
    word.utauFlags="HF2";word.utauConsonantVelocity=175;word.utauFlagCurveEnabled=false;
    word.pitchControlPoints={{-.04,59},{.32,63},{.75,61}};word.diffSingerPitchReference=word.pitchControlPoints;
    word.diffSingerPitchOffset={{0,.25f},{.75,-.25f}};phrase.notes.push_back(word);lane.clips.push_back(phrase);
    const auto intact=[&](const TrackData& t){
        if(t.id!=utauId||t.clips.size()!=1||t.clips[0].notes.size()!=1)return false;
        const auto& c=t.clips[0];const auto& n=c.notes[0];
        const auto samePoints=[](const auto& a,const auto& b){
            return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin(),[](const auto& p,const auto& q){
                return std::abs(p.timeSeconds-q.timeSeconds)<1.e-7&&p.targetMidi==q.targetMidi;});};
        return c.id==phrase.id&&c.startSeconds==.25&&n.id==word.id&&n.label==word.label&&n.midiNote==61
            &&n.startSeconds==.5&&n.durationSeconds==.75&&!n.utauFlagCurveEnabled&&n.utauFlags=="HF2"&&n.utauConsonantVelocity==175
            &&samePoints(n.pitchControlPoints,word.pitchControlPoints)&&samePoints(n.diffSingerPitchReference,word.diffSingerPitchReference)
            &&samePoints(n.diffSingerPitchOffset,word.diffSingerPitchOffset);
    };
    project.resetDocument(score);project.dispatchPendingMessages();choose(hachiId);
    selectTrackEditor(dsId,switchToUtau);
    check("first_ds_to_utau_defaults_mou",effectiveTrackType(project.snapshot().tracks[2])==TrackType::utau
        &&project.snapshot().tracks[2].utauMode==UtauMode::mou);
    choose(utauId);
    check("utau_project_shows_bound_name",chooserInline(oto.getFileName()));
    choose(dsId);
    check("utau_other_empty_track_has_no_stale_name",chooserInline());
    choose(hachiId);
    const auto beforeSwitch=project.revisionNumber();
    selectTrackEditor(utauId,switchToDiffSinger);
    const auto exchanged=project.snapshot().tracks[1];
    check("quick_target_preserves_score_and_other_track",selectedTrackId==hachiId&&project.revisionNumber()==beforeSwitch+1
        &&trackIsDiffSinger(exchanged)&&exchanged.voicebankDirectory==juce::File{}&&intact(exchanged));
    selectTrackEditor(utauId,switchToDiffSinger);
    check("stale_quick_action_ignored",project.revisionNumber()==beforeSwitch+1);
    check("quick_one_undo_redo",project.undo()&&intact(project.snapshot().tracks[1])&&project.snapshot().tracks[1].voicebankDirectory==oto
        &&project.redo()&&trackIsDiffSinger(project.snapshot().tracks[1]));
    project.setTrackVoicebankDirectory(utauId,ds);
    ProjectModel cold;const auto exchangeFile=output.getChildFile("exchange.hjpx");
    const bool reopened=project.save(exchangeFile,error)&&cold.load(exchangeFile,error)&&cold.snapshot().tracks.size()==3;
    check("quick_cold_reopen_score",reopened&&intact(cold.snapshot().tracks[1])&&cold.snapshot().tracks[1].voicebankDirectory==ds
        &&cold.snapshot().tracks[1].scorePitchSource==ScorePitchSource::utau);
    if(reopened){
        project.resetDocument(cold.snapshot());project.dispatchPendingMessages();choose(utauId);
        selectTrackEditor(utauId,switchToUtau);
        const auto returned=project.snapshot().tracks[1];
        check("quick_restores_jie_and_bank",effectiveTrackType(returned)==TrackType::utau&&returned.utauMode==UtauMode::jie
            &&returned.voicebankDirectory==oto&&intact(returned)&&pitchAlgorithm.getSelectedId()==8);
        selectTrackEditor(utauId,switchToDiffSinger);
        check("quick_restores_ds_and_bank",trackIsDiffSinger(project.snapshot().tracks[1])&&project.snapshot().tracks[1].voicebankDirectory==ds
            &&intact(project.snapshot().tracks[1])&&diffSingerPitchButton.isVisible());
    }
    auto wrapped=created;
    const auto demoBank=output.getChildFile(juce::String::fromUTF8("测试音源"));
    check("utau_demo_bank_ready",demoBank.createDirectory().wasOk());
    wrapped.tracks[1].voicebankDirectory=demoBank;
    wrapped.tracks[1].name="Different track name";
    setSize(1280,800);
    project.resetDocument(wrapped);project.dispatchPendingMessages();choose(utauId);
    check("utau_clickable_title_replaces_track_name",chooserInline(demoBank.getFileName())
        && utauVoicebankHeading.getMouseCursor()==juce::MouseCursor::PointingHandCursor
        && !trackEditingHeading.isVisible() && screenshot(utauId,"utau-bank-title.png"));
    wrapped.tracks[1].voicebankDirectory=longBank;
    for (auto mode:{UtauMode::classic,UtauMode::jie,UtauMode::mou})
    {
        wrapped.tracks[1].utauMode=mode;
        project.resetDocument(wrapped);project.dispatchPendingMessages();choose(utauId);
        bool fits=true;
        for (int width:{640,819,980,1280,1600,2400})
        {
            setSize(width,800);resized();
            std::vector<juce::Rectangle<int>> boxes{trackSettingsButton.getBounds()};
            if(moreActionsButton.isVisible()) boxes.push_back(moreActionsButton.getBounds());
            for(auto* item:placedEditBarComponents)
            {
                if(!item->isVisible()) continue;
                const auto bounds=item->getBounds();
                fits &= !bounds.isEmpty() && bounds.getRight()<=pianoViewport.getRight() && bounds.getBottom()<=pianoViewport.getY()
                    && std::none_of(boxes.begin(),boxes.end(),[&](auto b){return b.intersects(bounds);});
                boxes.push_back(bounds);
            }
            fits &= editBarRows<=2 && onScreen(noteConsonantVelocitySlider)
                && (chooserInline(longBank.getFileName()) || (moreActionsButton.isVisible()
                    && inMore(utauVoicebankHeading) && inMore(utauVoicebankButton) && inMore(volumeParamButton)));
        }
        check(("utau_bank_layout_"+utauModeKey(mode)).toRawUTF8(),fits);
    }
    const auto written=output.getChildFile("track-editing-interfaces-ui.txt").replaceWithText(log);return ok&&written;
}
}
