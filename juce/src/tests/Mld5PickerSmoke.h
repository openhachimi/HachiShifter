#pragma once
namespace hachi
{
bool MainComponent::diagnosticMld5Picker(const juce::File& output)
{
    output.createDirectory();audio.stop();bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log<<name<<"="<<(pass?"PASS":"FAIL")<<" "<<error<<"\n";std::cout<<name<<"="<<pass<<std::endl;error.clear();};
    const auto other=project.addTypedTrack(TrackType::hachi,"Other"),selected=project.addTypedTrack(TrackType::hachi,"Pitch algorithm selection");
    project.setTrackPitchAlgorithm(selected, PitchAlgorithm::world);
    project.dispatchPendingMessages();diagnosticSelectTrack(selected);
    check("MLD5_is_an_enabled_native_algorithm_choice",pitchAlgorithm.indexOfItemId(1)>=0&&pitchAlgorithm.isItemEnabled(1));
    pitchAlgorithm.setSelectedId(1,juce::sendNotificationSync);project.dispatchPendingMessages();refreshProjectControls();
    bool chosen=false,unchanged=false;for(const auto& track:project.snapshot().tracks){if(track.id==selected)chosen=track.pitchAlgorithm==PitchAlgorithm::mld5;if(track.id==other)unchanged=track.pitchAlgorithm==defaultPitchAlgorithm();}
    check("real_combo_selects_MLD5_only_on_selected_track",chosen&&unchanged&&pitchAlgorithm.getSelectedId()==1);
    check("native_amplitude_lane_available",nativeAmplitudeButton.isVisible()&&nativeAmplitudeButton.isEnabled());
    nativeAmplitudeButton.onClick();
    check("amplitude_button_opens_native_lane",envelopeLane==EnvelopeLane::amplitude&&pianoRoll.currentTool()==PianoRollComponent::Tool::amplitude);
    nativeAmplitudeButton.onClick();
    check("amplitude_button_closes_native_lane",envelopeLane==EnvelopeLane::none);
    diagnosticSelectTrack(other);diagnosticSelectTrack(selected);refreshProjectControls();check("MLD5_remains_selected_after_track_switch",pitchAlgorithm.getSelectedId()==1);
    check("MLD5_selection_undo",project.undo());project.dispatchPendingMessages();refreshProjectControls();check("undo_restores_previous_WORLD",pitchAlgorithm.getSelectedId()==3);
    check("MLD5_selection_redo",project.redo());project.dispatchPendingMessages();refreshProjectControls();check("redo_restores_MLD5_item1",pitchAlgorithm.getSelectedId()==1);
    ProjectModel cold;const auto saved=output.getChildFile("mld5-selected.hjpx");bool persisted=project.save(saved,error)&&cold.load(saved,error);bool found=false;for(const auto& track:cold.snapshot().tracks)if(track.id==selected){found=true;persisted&=track.pitchAlgorithm==PitchAlgorithm::mld5;}
    check("MLD5_selection_save_cold_reopen",found&&persisted);
    const auto checkVariant = [](MldVariantPicker& picker, PitchAlgorithm expected)
    {
        int checked = 0;
        for (auto* child : picker.getChildren())
            if (auto* box = dynamic_cast<juce::ToggleButton*>(child); box && box->getToggleState())
            {
                ++checked;
                if (box->getComponentID() != pitchAlgorithmName(expected)) return false;
            }
        return checked == 1 && picker.algorithm() == expected;
    };
    const auto click = [](MldVariantPicker& picker, PitchAlgorithm algorithm)
    {
        auto* box = picker.findChildWithID(pitchAlgorithmName(algorithm));
        if (!box || !picker.isVisible() || !box->isEnabled() || box->getWidth() <= 0) return false;
        const auto at = box->getLocalBounds().getCentre().toFloat();
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), at,
            juce::ModifierKeys::leftButtonModifier, 0,0,0,0,0, box, box, now, at, now, 1, false);
        box->mouseDown(e);
        box->mouseUp(e);
        return true;
    };
    const auto selectionMatches = [&](PitchAlgorithm algorithm)
    {
        bool selectedMatches = false, otherMatches = false;
        for (const auto& track : project.snapshot().tracks)
        {
            if (track.id == selected) selectedMatches = track.pitchAlgorithm == algorithm;
            if (track.id == other) otherMatches = track.pitchAlgorithm == defaultPitchAlgorithm();
        }
        if (!selectedMatches || !otherMatches) return false;
        if (algorithm == PitchAlgorithm::psola)
            return pitchAlgorithm.getSelectedId() == psolaItem && !mldVariant.isVisible() && renderOrder.isVisible();
        const bool five = algorithm == PitchAlgorithm::mld5;
        return pitchAlgorithm.getText() == "MLD" && mldVariant.isVisible() && checkVariant(mldVariant, algorithm)
            && nativeAmplitudeButton.isVisible() == five && renderOrder.isVisible() == five
            && robustPitchCurveButton.isVisible() == five;
    };
    check("single_MLD_entry_and_default", pitchAlgorithm.indexOfItemId(mld3CrispItem) < 0
        && pitchAlgorithm.indexOfItemId(mld3SmoothItem) < 0 && selectionMatches(PitchAlgorithm::mld5));
    const auto before = project.revisionNumber();
    check("click_Crisp_once", click(mldVariant, PitchAlgorithm::mld3)
        && project.revisionNumber() == before + 1 && selectionMatches(PitchAlgorithm::mld3));
    check("cannot_uncheck_or_add_undo", click(mldVariant, PitchAlgorithm::mld3)
        && project.revisionNumber() == before + 1 && selectionMatches(PitchAlgorithm::mld3));
    check("click_Smooth_once", click(mldVariant, PitchAlgorithm::mld3Smooth)
        && project.revisionNumber() == before + 2 && selectionMatches(PitchAlgorithm::mld3Smooth));
    for (int width : { 640, 1280 })
    {
        setSize(width, 870);
        const auto row = pitchAlgorithm.getBounds().getUnion(mldVariant.getBounds());
        check("picker_fits", getLocalBounds().contains(row) && !pitchAlgorithm.getBounds().intersects(mldVariant.getBounds())
            && !mldVariant.getBounds().intersects(trackEditingHeading.getBounds()));
        if (width == 1280)
        {
            juce::FileOutputStream stream(output.getChildFile("mld.png"));
            check("picker_snapshot", juce::PNGImageFormat{}.writeImageToStream(
                createComponentSnapshot(row.expanded(5, 4), true, 1.5f), stream));
        }
    }
    const auto undone = project.undo();
    project.dispatchPendingMessages();refreshProjectControls();
    check("undo_restores_Crisp", undone && selectionMatches(PitchAlgorithm::mld3));
    const auto redone = project.redo();
    project.dispatchPendingMessages();refreshProjectControls();
    check("redo_restores_Smooth", redone && selectionMatches(PitchAlgorithm::mld3Smooth));
    ProjectModel smoothCold;
    const auto smoothFile = output.getChildFile("mld3-smooth-selected.hjpx");
    const auto smoothLoaded = project.save(smoothFile, error) && smoothCold.load(smoothFile, error);
    bool smoothFound = false;
    for (const auto& track : smoothCold.snapshot().tracks)
        if (track.id == selected) smoothFound = track.pitchAlgorithm == PitchAlgorithm::mld3Smooth;
    check("MLD3_Smooth_selection_save_cold_reopen", smoothLoaded && smoothFound);
    check("PSOLA_enabled", pitchAlgorithm.indexOfItemId(psolaItem)>=0 && pitchAlgorithm.isItemEnabled(psolaItem));
    pitchAlgorithm.setSelectedId(psolaItem, juce::sendNotificationSync);
    project.dispatchPendingMessages();refreshProjectControls();
    check("PSOLA_only_on_selected_track", selectionMatches(PitchAlgorithm::psola));
    const auto undoPS = project.undo();
    project.dispatchPendingMessages();refreshProjectControls();
    check("PSOLA_undo_restores_smooth", undoPS && selectionMatches(PitchAlgorithm::mld3Smooth));
    const auto redoPS = project.redo();
    project.dispatchPendingMessages();refreshProjectControls();
    check("PSOLA_redo", redoPS && selectionMatches(PitchAlgorithm::psola));
    const auto inactiveFile = output.getChildFile("mld-inactive.hjpx");
    check("save_inactive_and_load", project.save(inactiveFile,error) && project.load(inactiveFile,error));
    project.dispatchPendingMessages();
    diagnosticSelectTrack(selected);
    check("inactive_still_PSOLA", selectionMatches(PitchAlgorithm::psola));
    pitchAlgorithm.setSelectedId(MldVariantPicker::modeItem,juce::sendNotificationSync);
    check("return_to_Smooth_after_reopen", selectionMatches(PitchAlgorithm::mld3Smooth));
    diagnosticSelectTrack(other);
    pitchAlgorithm.setSelectedId(MldVariantPicker::modeItem,juce::sendNotificationSync);
    check("other_track_defaults_to_MLD5",checkVariant(mldVariant,PitchAlgorithm::mld5));
    check("other_track_Crisp",click(mldVariant,PitchAlgorithm::mld3) && checkVariant(mldVariant,PitchAlgorithm::mld3));
    diagnosticSelectTrack(selected);
    check("track_remembers_Smooth",checkVariant(mldVariant,PitchAlgorithm::mld3Smooth));
    check("return_to_MLD5_restores_tools",click(mldVariant,PitchAlgorithm::mld5)
        && checkVariant(mldVariant,PitchAlgorithm::mld5) && renderOrder.isVisible() && nativeAmplitudeButton.isVisible());
    diagnosticSelectTrack(other);
    check("track_remembers_Crisp",checkVariant(mldVariant,PitchAlgorithm::mld3));
    juce::PropertiesFile::Options options;
    options.applicationName = "MldImportTest";
    juce::PropertiesFile props(output.getChildFile("import.settings"), options);
    juce::AudioDeviceManager devices;
    const auto find = [](auto&& self, juce::Component& root, const juce::String& id) -> juce::Component*
    {
        if (root.getComponentID() == id) return &root;
        for (auto* child : root.getChildren())
            if (auto* match = self(self, *child, id)) return match;
        return nullptr;
    };
    for (int id : {1,5,13})
    {
        props.setValue("import.algorithm", id);
        SettingsComponent form(strings, devices, props, [] {});
        form.selectPage(4);
        auto* combo = dynamic_cast<juce::ComboBox*>(find(find,form,"settings.import.algorithm"));
        auto* variants = dynamic_cast<MldVariantPicker*>(find(find,form,"settings.import.mld"));
        auto* apply = dynamic_cast<juce::Button*>(find(find,form,"settings.apply"));
        check("import_controls", combo && variants && apply);
        if (!combo || !variants || !apply) break;
        check("import_read_legacy_id", combo->getText()=="MLD" && variants->isVisible()
            && variants->selectedItem()==id && !variants->getBounds().intersects(combo->getBounds()));
        if (id == 5)
        {
            juce::FileOutputStream stream(output.getChildFile("import.png"));
            check("import_snapshot", juce::PNGImageFormat{}.writeImageToStream(form.createComponentSnapshot(form.getLocalBounds()),stream));
        }
        combo->setSelectedId(3,juce::sendNotificationSync);
        check("import_hide_for_WORLD", !variants->isVisible());
        combo->setSelectedId(1,juce::sendNotificationSync);
        const int target = id==1 ? 5 : id==5 ? 13 : 1;
        check("import_click",variants->selectedItem()==id && click(*variants,MldVariantPicker::algorithmForItem(target)));
        apply->onClick();
        check("import_write_legacy_id",props.getIntValue("import.algorithm",0)==target);
    }
    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
