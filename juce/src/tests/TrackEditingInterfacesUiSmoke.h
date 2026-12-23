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
    // dev 276 exposes these actions in F2/F4/F5/F6 banks, not duplicate loose buttons.
    const auto bankAction=[&](int index,const char* icon){const auto& bank=toolBanks[index];
        return bank.isVisible()&&!bank.getBounds().isEmpty()&&std::any_of(bank.choices.begin(),bank.choices.end(),
            [&](const auto& choice){return choice.icon==icon&&bool(choice.apply);});};
    check("hachi_interface_has_native_source_and_expression_groups",trackEditingHeading.getText().contains("HachiShifter")&&bankAction(4,"icon.trim")&&bankAction(5,"icon.connect")
        &&pitchAlgorithm.isVisible()&&bankAction(1,"icon.pitch")&&bankAction(1,"icon.drift")&&bankAction(3,"icon.breath")&&driftSlider.isVisible()&&!noteFlagsEditor.isVisible()&&!diffSingerTimingButton.isVisible());
    choose(utauId);
    check("utau_interface_has_oto_velocity_flags_not_native_source_tools",trackEditingHeading.getText().contains("UTAU")&&wrenchButton.isVisible()&&noteAliasEditor.isVisible()
        &&noteConsonantVelocityEditor.isVisible()&&noteFlagsEditor.isVisible()&&flagCurveButton.isVisible()&&!trimButton.isVisible()&&!connectButton.isVisible()
        &&!pitchParamButton.isVisible()&&!diffSingerTimingButton.isVisible());
    choose(dsId);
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
    const auto written=output.getChildFile("track-editing-interfaces-ui.txt").replaceWithText(log);return ok&&written;
}
}
