#pragma once
#include "../MainComponent.h"
#include <algorithm>
#include <iostream>

namespace hachi
{
// Included once by MainComponent.cpp. Uses the real ComboBox notification,
// current-track writer, production refresh and binary save/load; no DSP or NN.
bool MainComponent::diagnosticMld5RenderOrderUi(const juce::File& output)
{
    if (output.createDirectory().failed()) return false;
    stopTimer(); audio.stop(); pianoRoll.setReadsVoicebankInBackground(false);
    bool ok = true;
    juce::String log, error;
    const auto check = [&](const juce::String& name, bool pass)
    {
        ok &= pass;
        log << name << '=' << (pass ? "PASS" : "FAIL") << ' ' << error << '\n';
        std::cout << name << '=' << pass << std::endl;
        error.clear();
    };
    project.resetDocument(ProjectData{});
    const auto other = project.addTypedTrack(TrackType::hachi, "Untouched NSF");
    project.setTrackPitchAlgorithm(other,PitchAlgorithm::nsfHifigan);
    project.setTrackRenderOrder(other,RenderOrder::stretchSpliceThenPitch,false);
    const auto selected = project.addTypedTrack(TrackType::hachi, "MLD5 render order");
    project.dispatchPendingMessages();
    setSize(1280, 760); setTrackSettingsVisible(true);
    const auto findTrack = [](const ProjectData& data, const juce::String& id) -> const TrackData*
    {
        const auto found = std::find_if(data.tracks.begin(), data.tracks.end(),
            [&](const auto& track) { return track.id == id; });
        return found == data.tracks.end() ? nullptr : &*found;
    };
    const auto hasOrder = [&](const ProjectData& data, const juce::String& id, int item)
    {
        const auto* track = findTrack(data, id);
        return track != nullptr
            && track->renderOrder == (item == 2 ? RenderOrder::stretchSpliceThenPitch : RenderOrder::processThenSplice)
            && track->mergeContiguousSource == (item == 3);
    };
    const auto initial = project.snapshot();
    const auto* otherInitial = findTrack(initial, other);
    const auto untouched = [&](const ProjectData& data)
    {
        const auto* track = findTrack(data, other);
        return track != nullptr && otherInitial != nullptr
            && track->pitchAlgorithm == otherInitial->pitchAlgorithm
            && track->stretchAlgorithm == otherInitial->stretchAlgorithm
            && track->renderOrder == otherInitial->renderOrder
            && track->mergeContiguousSource == otherInitial->mergeContiguousSource;
    };
    diagnosticSelectTrack(other);
    check("NSF_default_remains_item2", hasOrder(project.snapshot(), other, 2)
        && renderOrder.getSelectedId() == 2);
    diagnosticSelectTrack(selected);
    check("MLD5_engine_item_is_available", pitchAlgorithm.indexOfItemId(1) >= 0 && pitchAlgorithm.isItemEnabled(1));
    pitchAlgorithm.setSelectedId(1, juce::sendNotificationSync);
    project.dispatchPendingMessages(); refreshProjectControls();
    check("MLD5_default_is_splice_first_item2", hasOrder(project.snapshot(), selected, 2)
        && renderOrder.getSelectedId() == 2);
    for(auto mode:{PitchAlgorithm::mld3,PitchAlgorithm::mld3Smooth})
    {
        pitchAlgorithm.setSelectedId(pitchAlgorithmPickerItem(mode),juce::sendNotificationSync);
        project.dispatchPendingMessages();refreshProjectControls();
        check("MLD3_order_visible_and_splice_first",renderOrder.isVisible()&&hasOrder(project.snapshot(),selected,2));
        renderOrder.setSelectedId(3,juce::sendNotificationSync);check("MLD3_explicit_process",hasOrder(project.snapshot(),selected,3));
        renderOrder.setSelectedId(2,juce::sendNotificationSync);
    }
    for(auto& choice:nativeWcsChoices)
    {
        const auto mode=choice.algorithm;
        const auto name=pitchAlgorithmName(mode);
        if(!visibleWcs(mode)){
            check(name+"_not_listed",pitchAlgorithm.indexOfItemId(choice.id)<0);
            project.setTrackPitchAlgorithm(selected,mode);project.dispatchPendingMessages();refreshProjectControls();
            check(name+"_legacy_not_rewritten",findTrack(project.snapshot(),selected)->pitchAlgorithm==mode&&legacyTrackKernel
                &&pitchAlgorithm.getSelectedId()==0&&pitchAlgorithm.indexOfItemId(choice.id)<0&&renderOrder.isVisible());
            continue;
        }
        check(name+"_listed",pitchAlgorithm.indexOfItemId(choice.id)>=0);
        if((choice.id==19||choice.id==20)&&!backend::wcs_neural::available(juce::File(preferences->getValue("algorithm.hifiganPath")),choice.id==20)){
            const auto rev=project.revisionNumber();pitchAlgorithm.setSelectedId(choice.id,juce::sendNotificationSync);
            check(name+"_missing_pack_preserves_track",project.revisionNumber()==rev&&pitchAlgorithm.getSelectedId()!=choice.id);continue;}
        pitchAlgorithm.setSelectedId(pitchAlgorithmPickerItem(mode),juce::sendNotificationSync);
        project.dispatchPendingMessages();refreshProjectControls();resized();
        const auto snapshot=project.snapshot();const auto* lane=findTrack(snapshot,selected);
        check(name+"_native_picker",lane&&lane->pitchAlgorithm==mode&&trackShowsAllNativeRegions(*lane)&&!trackUsesVoicebankSynthesis(*lane)
            &&renderOrder.isVisible()&&renderOrder.getWidth()>0&&wcsToneButton.isVisible()&&untouched(snapshot));
        for(int item:{1,2}){renderOrder.setSelectedId(item,juce::sendNotificationSync);project.dispatchPendingMessages();refreshProjectControls();
            const auto data=project.snapshot();check(name+"_order_"+juce::String(item),hasOrder(data,selected,item)&&untouched(data));}
        if(auto stream=output.getChildFile(name+".png").createOutputStream())juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()),*stream);
    }
    pitchAlgorithm.setSelectedId(1,juce::sendNotificationSync);project.dispatchPendingMessages();refreshProjectControls();
    check("MLD5_order_picker_and_all_three_choices_are_visible", renderOrder.isVisible()
        && trackSettingsPanel.isVisible() && renderOrderLabel.isVisible() && renderOrder.getWidth() > 0
        && renderOrder.getNumItems() == 3 && renderOrder.indexOfItemId(1) >= 0
        && renderOrder.indexOfItemId(2) >= 0 && renderOrder.indexOfItemId(3) >= 0);
    check("engine_selection_keeps_other_NSF_track_unchanged", untouched(project.snapshot()));

    for (const auto item : { 1, 2, 3 })
    {
        const auto tag = "MLD5_item" + juce::String(item);
        renderOrder.setSelectedId(item, juce::sendNotificationSync);
        project.dispatchPendingMessages();
        const auto chosen = project.snapshot();
        check(tag + "_real_combo_updates_only_current_model_track", hasOrder(chosen, selected, item) && untouched(chosen));
        refreshProjectControls();
        check(tag + "_refresh_preserves_choice", renderOrder.getSelectedId() == item);
        refreshTexts(); refreshProjectControls();
        check(tag + "_text_refresh_preserves_choice", renderOrder.getSelectedId() == item);
        pitchAlgorithm.setSelectedId(3, juce::sendNotificationSync);
        project.dispatchPendingMessages(); refreshProjectControls();
        check(tag + "_WORLD_hides_native_order", !renderOrder.isVisible());
        pitchAlgorithm.setSelectedId(1, juce::sendNotificationSync);
        project.dispatchPendingMessages(); refreshProjectControls();
        check(tag + "_engine_roundtrip_preserves_explicit_choice", hasOrder(project.snapshot(), selected, item)
            && renderOrder.getSelectedId() == item && untouched(project.snapshot()));
        diagnosticSelectTrack(other);
        check(tag + "_switch_to_other_preserves_NSF_item2", renderOrder.getSelectedId() == 2 && untouched(project.snapshot()));
        diagnosticSelectTrack(selected);
        check(tag + "_switch_back_preserves_choice", renderOrder.getSelectedId() == item);
        ProjectModel cold;
        const auto file = output.getChildFile("mld5-order-item" + juce::String(item) + ".hjpx");
        const auto loaded = project.save(file, error) && cold.load(file, error);
        const auto reopened = cold.snapshot();
        const auto* reopenedTrack = findTrack(reopened, selected);
        check(tag + "_save_cold_load_preserves_exact_order_and_other_track", loaded
            && reopenedTrack != nullptr && reopenedTrack->pitchAlgorithm == PitchAlgorithm::mld5
            && hasOrder(reopened, selected, item) && untouched(reopened));
        if (loaded)
        {
            project.resetDocument(reopened); project.dispatchPendingMessages();
            diagnosticSelectTrack(selected); refreshProjectControls();
            check(tag + "_cold_snapshot_refresh_preserves_combo", renderOrder.getSelectedId() == item
                && renderOrder.isVisible() && untouched(project.snapshot()));
        }
    }

    // Invalid/stale events cannot cross semantic track domains or edit all tracks.
    for (const auto type : { TrackType::utau, TrackType::diffSinger })
    {
        const auto id = project.addTypedTrack(type, trackTypeName(type));
        project.dispatchPendingMessages(); diagnosticSelectTrack(id);
        check(trackTypeName(type) + "_hides_native_processing_order", !renderOrder.isVisible() && !renderOrderLabel.isVisible());
        const auto before = project.contentFingerprint();
        renderOrder.setSelectedId(renderOrder.getSelectedId() == 1 ? 2 : 1, juce::sendNotificationSync);
        project.dispatchPendingMessages();
        check(trackTypeName(type) + "_stale_order_event_is_noop", project.contentFingerprint() == before && untouched(project.snapshot()));
    }
    const auto world = project.addTypedTrack(TrackType::hachi, "WORLD order hidden");
    project.setTrackPitchAlgorithm(world, PitchAlgorithm::world);
    project.dispatchPendingMessages(); diagnosticSelectTrack(world);
    check("WORLD_hides_processing_order", !renderOrder.isVisible() && !renderOrderLabel.isVisible());
    auto before = project.contentFingerprint();
    renderOrder.setSelectedId(renderOrder.getSelectedId() == 1 ? 2 : 1, juce::sendNotificationSync);
    project.dispatchPendingMessages();
    check("WORLD_stale_order_event_is_noop", project.contentFingerprint() == before);
    selectedTrackId.clear(); refreshProjectControls();
    check("no_current_track_hides_processing_order", !renderOrder.isVisible());
    before = project.contentFingerprint();
    renderOrder.setSelectedId(renderOrder.getSelectedId() == 1 ? 2 : 1, juce::sendNotificationSync);
    project.dispatchPendingMessages();
    check("no_current_track_never_changes_all_tracks", project.contentFingerprint() == before && untouched(project.snapshot()));
    diagnosticSelectTrack(selected); refreshProjectControls();
    check("final_MLD5_choice_and_NSF_default_are_retained", renderOrder.getSelectedId() == 3
        && hasOrder(project.snapshot(), selected, 3) && untouched(project.snapshot()));
    const auto gridMenuState=[&]() -> std::optional<std::pair<bool,bool>>
    {
        auto menu=getMenuForIndex(2,{});
        for(juce::PopupMenu::MenuItemIterator item(menu);item.next();)
            if(item.getItem().itemID==mld5NativeGridMenuItem)return std::pair{item.getItem().isEnabled,item.getItem().isTicked};
        return {};
    };
    const auto gridOn=[&](const ProjectData& data){const auto* t=findTrack(data,selected);return t&&t->mld5UseNativeGrid;};
    const auto gridInitial=project.contentFingerprint();const auto gridRevision=project.revisionNumber();
    check("native_grid_menu_defaults_on_for_new_mld5_track",gridOn(project.snapshot())&&gridMenuState()==std::pair{true,true});
    menuItemSelected(mld5NativeGridMenuItem,2);project.dispatchPendingMessages();
    const auto gridCompatible=project.contentFingerprint();
    check("native_grid_menu_switch_is_one_track_local_revision",!gridOn(project.snapshot())&&untouched(project.snapshot())
        &&hasOrder(project.snapshot(),selected,3)&&project.revisionNumber()==gridRevision+1&&gridMenuState()==std::pair{true,false});
    const auto noOpRevision=project.revisionNumber();
    project.setTrackMld5UseNativeGrid(selected,false);
    check("native_grid_noop_does_not_push_history",project.revisionNumber()==noOpRevision&&project.contentFingerprint()==gridCompatible);
    check("native_grid_undo_restores_exact_content",project.undo()&&project.contentFingerprint()==gridInitial);
    project.dispatchPendingMessages();
    check("native_grid_menu_checked_after_undo",gridMenuState()==std::pair{true,true});
    check("native_grid_redo_restores_compatible_policy",project.redo()&&project.contentFingerprint()==gridCompatible);
    project.dispatchPendingMessages();
    {
        ProjectModel cold;
        const auto file=output.getChildFile("mld5-compatible-grid.hjpx");
        const bool loaded=project.save(file,error)&&cold.load(file,error);
        check("native_grid_compatibility_cold_load",loaded&&findTrack(cold.snapshot(),selected)!=nullptr
            &&!gridOn(cold.snapshot())&&untouched(cold.snapshot())&&hasOrder(cold.snapshot(),selected,3));
    }
    diagnosticSelectTrack(world);
    const auto worldBefore=project.contentFingerprint();const auto worldRevision=project.revisionNumber();
    check("non_mld5_cannot_choose_native_grid",!gridMenuState().value_or(std::pair{false,false}).first);
    menuItemSelected(mld5NativeGridMenuItem,2);project.setTrackMld5UseNativeGrid(world,false);
    check("non_mld5_grid_dispatch_and_model_are_noops",project.revisionNumber()==worldRevision&&project.contentFingerprint()==worldBefore);
    diagnosticSelectTrack(selected);menuItemSelected(mld5NativeGridMenuItem,2);project.dispatchPendingMessages();
    check("native_grid_menu_can_opt_in_again",gridOn(project.snapshot())&&gridMenuState()==std::pair{true,true}&&untouched(project.snapshot()));
    return output.getChildFile("verification.txt").replaceWithText(log) && ok;
}
}
