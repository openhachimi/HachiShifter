#pragma once
namespace hachi
{
inline bool MainComponent::diagnosticMld5Picker(const juce::File& output)
{
    output.createDirectory();audio.stop();bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log<<name<<"="<<(pass?"PASS":"FAIL")<<" "<<error<<"\n";std::cout<<name<<"="<<pass<<std::endl;error.clear();};
    const auto other=project.addTypedTrack(TrackType::hachi,"Other"),selected=project.addTypedTrack(TrackType::hachi,"Pitch algorithm selection");
    project.setTrackPitchAlgorithm(selected, PitchAlgorithm::world);
    project.dispatchPendingMessages();diagnosticSelectTrack(selected);
    check("MLD5_is_an_enabled_native_algorithm_choice",pitchAlgorithm.indexOfItemId(1)>=0&&pitchAlgorithm.isItemEnabled(1));
    const auto caption=[&](int id){return pitchAlgorithm.getItemText(pitchAlgorithm.indexOfItemId(id));};
    check("F8FQ_display_names_keep_engine_ids",caption(1)=="F8FQ-A"&&caption(5).startsWith("F8FQ-B ")
        &&caption(13).startsWith("F8FQ-B ")&&caption(5)!=caption(13)&&strings.text("track.mld5NativeGrid").startsWith("F8FQ-A "));
    pitchAlgorithm.setSelectedId(1,juce::sendNotificationSync);project.dispatchPendingMessages();refreshProjectControls();
    bool chosen=false,unchanged=false;for(const auto& track:project.snapshot().tracks){if(track.id==selected)chosen=track.pitchAlgorithm==PitchAlgorithm::mld5;if(track.id==other)unchanged=track.pitchAlgorithm==defaultPitchAlgorithm();}
    check("real_combo_selects_MLD5_only_on_selected_track",chosen&&unchanged&&pitchAlgorithm.getSelectedId()==1);
    diagnosticSelectTrack(other);diagnosticSelectTrack(selected);refreshProjectControls();check("MLD5_remains_selected_after_track_switch",pitchAlgorithm.getSelectedId()==1);
    check("MLD5_selection_undo",project.undo());project.dispatchPendingMessages();refreshProjectControls();check("undo_restores_previous_WORLD",pitchAlgorithm.getSelectedId()==3);
    check("MLD5_selection_redo",project.redo());project.dispatchPendingMessages();refreshProjectControls();check("redo_restores_MLD5_item1",pitchAlgorithm.getSelectedId()==1);
    ProjectModel cold;const auto saved=output.getChildFile("mld5-selected.hjpx");bool persisted=project.save(saved,error)&&cold.load(saved,error);bool found=false;for(const auto& track:cold.snapshot().tracks)if(track.id==selected){found=true;persisted&=track.pitchAlgorithm==PitchAlgorithm::mld5;}
    check("MLD5_selection_save_cold_reopen",found&&persisted);
    const auto selectionMatches = [&](PitchAlgorithm algorithm, int item)
    {
        bool selectedMatches = false, otherMatches = false;
        for (const auto& track : project.snapshot().tracks)
        {
            if (track.id == selected) selectedMatches = track.pitchAlgorithm == algorithm;
            if (track.id == other) otherMatches = track.pitchAlgorithm == defaultPitchAlgorithm();
        }
        return selectedMatches && otherMatches && pitchAlgorithm.getSelectedId() == item;
    };
    check("MLD3_Crisp_and_Smooth_are_enabled_native_choices",
        pitchAlgorithm.isItemEnabled(5) && pitchAlgorithm.isItemEnabled(13));
    pitchAlgorithm.setSelectedId(5, juce::sendNotificationSync);
    project.dispatchPendingMessages();refreshProjectControls();
    check("real_combo_selects_MLD3_Crisp", selectionMatches(PitchAlgorithm::mld3, 5));
    pitchAlgorithm.setSelectedId(13, juce::sendNotificationSync);
    project.dispatchPendingMessages();refreshProjectControls();
    check("real_combo_selects_MLD3_Smooth", selectionMatches(PitchAlgorithm::mld3Smooth, 13));
    const auto undone = project.undo();
    project.dispatchPendingMessages();refreshProjectControls();
    check("undo_restores_Crisp", undone && selectionMatches(PitchAlgorithm::mld3, 5));
    const auto redone = project.redo();
    project.dispatchPendingMessages();refreshProjectControls();
    check("redo_restores_Smooth", redone && selectionMatches(PitchAlgorithm::mld3Smooth, 13));
    ProjectModel smoothCold;
    const auto smoothFile = output.getChildFile("mld3-smooth-selected.hjpx");
    const auto smoothLoaded = project.save(smoothFile, error) && smoothCold.load(smoothFile, error);
    bool smoothFound = false;
    for (const auto& track : smoothCold.snapshot().tracks)
        if (track.id == selected) smoothFound = track.pitchAlgorithm == PitchAlgorithm::mld3Smooth;
    check("MLD3_Smooth_selection_save_cold_reopen", smoothLoaded && smoothFound);
    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
