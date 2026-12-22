#pragma once
#include "../MainComponent.h"
#include "../Theme.h"
#include <iostream>

namespace hachi
{
// Included once by MainComponent.cpp: exercise the production menu, dispatch
// and look-and-feel without launching a transient native popup window.
bool MainComponent::diagnosticEngineViewCapabilities(const juce::File& output)
{
    if (output.createDirectory().failed()) return false;
    stopTimer(); audio.stop(); pianoRoll.setReadsVoicebankInBackground(false);
    bool ok = true; juce::String log;
    const auto check = [&](const juce::String& name, bool pass)
    { ok &= pass; log += name + "=" + (pass ? "PASS" : "FAIL") + "\n"; std::cout << name << '=' << pass << std::endl; };
    ProjectData fixture;
    for (const auto type : { TrackType::hachi, TrackType::utau, TrackType::diffSinger })
    {
        TrackData track; track.id = trackTypeName(type); track.name = track.id;
        track.trackType = type; track.compose = true;
        track.pitchAlgorithm = type == TrackType::hachi ? PitchAlgorithm::nsfHifigan : PitchAlgorithm::utau;
        fixture.tracks.push_back(track);
    }
    project.resetDocument(fixture); project.dispatchPendingMessages();
    selectedClipId.clear(); selectedNoteId.clear();
    const auto choose = [&](int index)
    { diagnosticSelectTrack(fixture.tracks[static_cast<std::size_t>(index)].id); };
    const auto enabled = [&](int id) -> std::optional<bool>
    {
        auto menu = getMenuForIndex(3, {});
        for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
            if (item.getItem().itemID == id) return item.getItem().isEnabled;
        return {};
    };
    const auto revision = project.revisionNumber(); const auto fingerprint = project.contentFingerprint();
    viewOptions.phonemeInfo = true;
    if (preferences) storeViewOptions(*preferences, viewOptions);
    for (int i = 0; i < 3; ++i)
    {
        choose(i);
        check("semantic_type_" + juce::String(i), selectedEditorTrackType() == *fixture.tracks[static_cast<std::size_t>(i)].trackType);
        check("actual_menu_phoneme_" + juce::String(i), enabled(609) == std::optional<bool>(i != 0));
        check("actual_menu_native_wave_" + juce::String(i), enabled(605) == std::optional<bool>(i == 0));
        check("actual_menu_consonant_dash_" + juce::String(i), enabled(608) == std::optional<bool>(i == 0));
        check("common_pitch_and_envelope_" + juce::String(i), enabled(602).value_or(false) && enabled(604).value_or(false) && enabled(607).value_or(false));
    }
    choose(0);
    // A stale UTAU picker cannot grant a semantic Hachi feature.
    pitchAlgorithm.addItem("stale UTAU", 7); pitchAlgorithm.setSelectedId(7, juce::dontSendNotification);
    check("stale_picker_cannot_enable_Hachi_spelling", !enabled(609).value_or(true));
    menuItemSelected(609, 3); applyEditorViewChoice(9);
    check("disabled_dispatch_preserves_preference", viewOptions.phonemeInfo && preferences && preferences->getBoolValue("ui.showPhonemeInfo", false));
    choose(1); menuItemSelected(609, 3);
    check("UTAU_dispatch_toggles_real_preference", !viewOptions.phonemeInfo && preferences && !preferences->getBoolValue("ui.showPhonemeInfo", true));
    choose(2); menuItemSelected(609, 3);
    check("DS_native_alternative_dispatch_and_retained_preference", viewOptions.phonemeInfo && preferences && preferences->getBoolValue("ui.showPhonemeInfo", false));
    viewOptions.nativeRenderedWaveform = true; viewOptions.consonantPitchDashed = true;
    menuItemSelected(605, 3); menuItemSelected(608, 3);
    check("DS_disabled_native_dispatch_is_noop", viewOptions.nativeRenderedWaveform && viewOptions.consonantPitchDashed);
    for (const auto type : { TrackType::hachi, TrackType::utau, TrackType::diffSinger })
    {
        ViewOptions initial; const auto after = afterViewMenuChoice(initial, 3, type);
        check("waveform_routing_" + trackTypeName(type), type == TrackType::hachi
            ? after.nativeWaveform != initial.nativeWaveform && after.utauWaveform == initial.utauWaveform
            : after.utauWaveform != initial.utauWaveform && after.nativeWaveform == initial.nativeWaveform);
    }
    choose(0); choose(1); choose(2); choose(0);
    check("view_selection_dispatch_never_edits_music", project.revisionNumber() == revision && project.contentFingerprint() == fingerprint);
    for (const auto mode : { UtauMode::classic, UtauMode::jie, UtauMode::mou })
    {
        auto variant = fixture; variant.tracks[1].utauMode = mode;
        project.resetDocument(variant); project.dispatchPendingMessages(); choose(1);
        check("all_UTAU_modes_keep_spelling_" + utauModeKey(mode), enabled(609).value_or(false));
    }
    auto nsf = fixture; nsf.tracks[1].pitchAlgorithm = PitchAlgorithm::nsfHifigan;
    nsf.tracks[1].outputEngine = UtauOutputEngine::pcNsfHifigan;
    project.resetDocument(nsf); project.dispatchPendingMessages(); choose(1);
    check("UTAU_NSF_output_retains_semantic_capability", enabled(609).value_or(false) && !enabled(605).value_or(true));
    project.resetDocument(fixture); project.dispatchPendingMessages();
    const auto oldTheme = preferences ? preferences->getValue("ui.theme", "dark") : juce::String("dark");
    for (const auto theme : { juce::String("dark"), juce::String("light") })
    {
        Palette::applyTheme(theme, juce::Colour(0xff7f69ca), juce::Colour(0xffcbcbfa), juce::Colour(0xff269b9b));
        HachiLookAndFeel look;
        juce::Image image(juce::Image::RGB, 1020, 380, true);
        { // Flush deferred native graphics before encoding the evidence PNG.
        juce::Graphics graphics(image);
        graphics.fillAll(Palette::panelRaised);
        for (int i = 0; i < 3; ++i)
        {
            choose(i); graphics.setColour(Palette::text); graphics.setFont(17.f);
            graphics.drawText(fixture.tracks[static_cast<std::size_t>(i)].name, i * 340 + 12, 5, 320, 30, juce::Justification::centredLeft);
            auto menu = getMenuForIndex(3, {}); int row = 0;
            for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
            {
                const auto& entry = item.getItem();
                if (entry.itemID < 601 || entry.itemID > 609) continue;
                look.drawPopupMenuItem(graphics, { i * 340, 40 + row++ * 36, 338, 36 }, false,
                    entry.isEnabled, false, entry.isTicked, false, entry.text, {}, nullptr, nullptr);
            }
        }
        }
        check("menu_capture_contains_painted_surface_" + theme, image.getPixelAt(0, 0) == Palette::panelRaised);
        auto stream = output.getChildFile("engine-view-" + theme + ".png").createOutputStream();
        check("actual_menu_render_" + theme, stream && juce::PNGImageFormat().writeImageToStream(image, *stream));
        juce::Image disabled(juce::Image::RGB, 338, 36, true), hovered(juce::Image::RGB, 338, 36, true);
        { juce::Graphics g(disabled); g.fillAll(Palette::panelRaised); look.drawPopupMenuItem(g, disabled.getBounds(), false, false, false, true, false, "Disabled spelling information", {}, nullptr, nullptr); }
        { juce::Graphics g(hovered); g.fillAll(Palette::panelRaised); look.drawPopupMenuItem(g, hovered.getBounds(), false, false, true, true, false, "Disabled spelling information", {}, nullptr, nullptr); }
        int mutedPixels = 0; bool identical = true;
        for (int y = 0; y < 36; ++y) for (int x = 0; x < 338; ++x)
        { mutedPixels += disabled.getPixelAt(x, y) == Palette::textMuted.withAlpha(1.f); identical &= disabled.getPixelAt(x, y) == hovered.getPixelAt(x, y); }
        check("disabled_uses_opaque_muted_not_white_" + theme, mutedPixels > 5 && Palette::textMuted != juce::Colours::white);
        check("disabled_never_highlights_" + theme, identical);
    }
    // Exercise the real selected-note field and its batch commit in each kernel.
    setSize(1600,900);
    project.resetDocument(fixture);project.dispatchPendingMessages();choose(0);
    check("non_wcs_kernel_hidden",!wcsKernel.isVisible());
    pitchAlgorithm.setSelectedId(wcsModeItem,juce::sendNotificationSync);
    check("single_WCSNDM_mode_defaults_to_HF",pitchAlgorithm.getText()=="WCSNDM"
        &&pitchAlgorithm.getNumItems()==10
        &&pitchAlgorithm.getItemText(pitchAlgorithm.indexOfItemId(MldVariantPicker::modeItem))=="MLD"
        &&!mldVariant.isVisible() && pitchAlgorithm.indexOfItemId(psolaItem)>=0
        &&wcsKernel.isVisible() && wcsKernel.getNumItems()==4
        &&project.snapshot().tracks[0].pitchAlgorithm==PitchAlgorithm::wcsHF);
    for(auto algorithm:{PitchAlgorithm::wcsK1,PitchAlgorithm::wcsK2,PitchAlgorithm::wcsHF,PitchAlgorithm::wcsK0}){
        wcsKernel.setSelectedId(static_cast<int>(algorithm),juce::sendNotificationSync);
        check("kernel_picker_switch_"+nativeWcsPitchName(algorithm),project.snapshot().tracks[0].pitchAlgorithm==algorithm);
        choose(1);check("kernel_hidden_on_UTAU_"+nativeWcsPitchName(algorithm),!wcsKernel.isVisible());
        choose(0);check("kernel_restored_"+nativeWcsPitchName(algorithm),wcsKernel.getSelectedId()==static_cast<int>(algorithm));
    }
    wcsKernel.setSelectedId(static_cast<int>(PitchAlgorithm::wcsK2),juce::sendNotificationSync);
    pitchAlgorithm.setSelectedId(3,juce::sendNotificationSync); // Save track A in WORLD.
    choose(1);pitchAlgorithm.setSelectedId(wcsModeItem,juce::sendNotificationSync);
    check("other_track_still_defaults_to_HF",project.snapshot().tracks[1].pitchAlgorithm==PitchAlgorithm::wcsHF);
    wcsKernel.setSelectedId(static_cast<int>(PitchAlgorithm::wcsHF),juce::sendNotificationSync);
    pitchAlgorithm.setSelectedId(10,juce::sendNotificationSync); // Save track B in DiffSinger.
    juce::String memoryError;
    const auto memoryFile=output.getChildFile("wcs-kernel-memory.hjpx");
    check("inactive_kernel_save_and_reopen",project.save(memoryFile,memoryError)&&project.load(memoryFile,memoryError));
    project.dispatchPendingMessages();choose(0);
    check("reopened_WORLD_stays_WORLD",pitchAlgorithm.getSelectedId()==3&&!wcsKernel.isVisible());
    pitchAlgorithm.setSelectedId(wcsModeItem,juce::sendNotificationSync);
    check("WORLD_to_WCS_restores_K2",project.snapshot().tracks[0].pitchAlgorithm==PitchAlgorithm::wcsK2
        &&wcsKernel.getText()=="K2");
    check("undo_reentry_preserves_kernel",project.undo()&&project.snapshot().tracks[0].pitchAlgorithm==PitchAlgorithm::world
        &&project.snapshot().tracks[0].preferredWcsKernel()==PitchAlgorithm::wcsK2);
    project.dispatchPendingMessages();choose(1);
    check("reopened_DS_stays_DS",pitchAlgorithm.getSelectedId()==10&&!wcsKernel.isVisible());
    pitchAlgorithm.setSelectedId(wcsModeItem,juce::sendNotificationSync);
    check("DS_to_WCS_restores_HF",project.snapshot().tracks[1].pitchAlgorithm==PitchAlgorithm::wcsHF
        &&wcsKernel.getText()=="HF"&&project.snapshot().tracks[0].preferredWcsKernel()==PitchAlgorithm::wcsK2);
    for(const auto algorithm:{PitchAlgorithm::wcsK0,PitchAlgorithm::wcsK1,PitchAlgorithm::wcsK2,PitchAlgorithm::wcsHF}){
        auto native=fixture;native.tracks.resize(1);native.tracks[0].pitchAlgorithm=algorithm;
        ClipData clip;clip.id="flag-clip";clip.durationSeconds=2;
        NoteData a;a.id="flag-a";a.durationSeconds=1;NoteData b=a;b.id="flag-b";b.startSeconds=1;clip.notes={a,b};native.tracks[0].clips={clip};
        project.resetDocument(native);project.dispatchPendingMessages();diagnosticSelectTrack("hachi");
        selectedClipId=clip.id;selectedNoteId=a.id;pianoRoll.setSelectedNoteIds({a.id});refreshSelectedNoteParameter();resized();
        const auto name=nativeWcsPitchName(algorithm);
        check(name+"_flag_field_visible",noteFlagsEditor.isVisible()&&noteFlagsEditor.isEnabled()&&noteFlagsEditor.getWidth()>=100);
        noteFlagsEditor.setText("g10Mo20Mg25Mc35MG45MC55",false);noteFlagsDirty=true;commitNoteFlags();
        const auto single=project.snapshot();check(name+"_single_flag_commit",single.tracks[0].clips[0].notes[0].nativeWcsFlags=="g10Mo20Mg25Mc35MG45MC55"&&single.tracks[0].clips[0].notes[1].nativeWcsFlags.isEmpty());
        pianoRoll.setSelectedNoteIds({a.id,b.id});refreshSelectedNoteParameter();
        check(name+"_mixed_flags_visible",noteFlagsMixed&&noteFlagsEditor.getText()=="-");
        const auto rev=project.revisionNumber();commitNoteFlags();check(name+"_mixed_focus_no_edit",project.revisionNumber()==rev);
        noteFlagsEditor.setText("NA30",false);noteFlagsDirty=true;commitNoteFlags();
        const auto batch=project.snapshot();check(name+"_batch_flag_commit",std::all_of(batch.tracks[0].clips[0].notes.begin(),batch.tracks[0].clips[0].notes.end(),[](const auto& n){return n.nativeWcsFlags=="NA30"&&n.utauFlags.isEmpty();}));
        pianoRoll.setSelectedNoteIds({a.id});refreshSelectedNoteParameter();
        const auto beforeTyping=project.revisionNumber();
        noteFlagsEditor.setText("K",false);noteFlagsEditor.onTextChange();
        check(name+"_incomplete_flag_waits_for_commit",project.revisionNumber()==beforeTyping);
        noteFlagsEditor.setText("K2g12",false);noteFlagsEditor.onTextChange();
        pianoRoll.setSelectedNoteIds({b.id});
        noteFlagsEditor.onFocusLost(); // A click must commit to the original edit selection.
        const auto solo=project.snapshot().tracks[0];
        check(name+"_typed_kernel_and_flag_isolate",solo.pitchAlgorithm==algorithm&&solo.clips[0].notes[0].nativeWcsKernel==PitchAlgorithm::wcsK2
            &&solo.clips[0].notes[0].nativeWcsFlags=="g12"&&!solo.clips[0].notes[1].nativeWcsKernel&&solo.clips[0].notes[1].nativeWcsFlags=="NA30");
        pianoRoll.setSelectedNoteIds({a.id,b.id});refreshSelectedNoteParameter();
        check(name+"_mixed_note_kernel_display",wcsKernel.getSelectedId()==(algorithm==PitchAlgorithm::wcsK2?static_cast<int>(algorithm):0));
        wcsKernel.setSelectedId(static_cast<int>(PitchAlgorithm::wcsK1),juce::sendNotificationSync);
        const auto both=project.snapshot().tracks[0];
        check(name+"_batch_kernel_preserves_flags",both.pitchAlgorithm==algorithm&&both.clips[0].notes[0].nativeWcsKernel==PitchAlgorithm::wcsK1
            &&both.clips[0].notes[1].nativeWcsKernel==PitchAlgorithm::wcsK1&&both.clips[0].notes[0].nativeWcsFlags=="g12"&&both.clips[0].notes[1].nativeWcsFlags=="NA30");
        juce::String issue;ProjectModel restored;
        pianoRoll.setSelectedNoteIds({a.id});refreshSelectedNoteParameter();
        check(name+"_native_linear_button",flagCurveButton.isVisible()&&flagCurveButton.isEnabled());
        flagCurveButton.setToggleState(true,juce::dontSendNotification);flagCurveButton.onClick();
        if(envelopeLane!=EnvelopeLane::flagCurve)flagEnvelopeButton.onClick();
        pianoRoll.diagnosticRefresh();
        for(const auto& kind:nativeWcsFlagCurveKinds()){
            pianoRoll.setFlagLaneFlag(kind.flag);
            check(name+"_lane_"+kind.flag,pianoRoll.flagLaneFlag()==kind.flag);
        }
        pianoRoll.setFlagLaneFlag("WCS:g");
        const auto current=project.snapshot().tracks[0].clips[0].notes;
        auto flat=pianoRoll.flagLaneCurveFor(current[0]);
        check(name+"_static_text_as_initial_line",flat.size()==1&&flat.front().value==12&&
            current[0].nativeWcsCurveEnabled&&!current[1].nativeWcsCurveEnabled&&!current[0].utauFlagCurveEnabled);
        const auto at=pianoRoll.diagnosticFlagHandleCentre(a.id,0);
        const auto drag=at.translated(0,18);
        const auto mouse=[&](juce::Point<float> p,bool moved){
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),p,juce::ModifierKeys::leftButtonModifier,
                juce::MouseInputSource::defaultPressure,0,0,0,0,&pianoRoll,&pianoRoll,juce::Time::getCurrentTime(),at,juce::Time::getCurrentTime(),1,moved);
        };
        pianoRoll.mouseDown(mouse(at,false));pianoRoll.mouseDrag(mouse(drag,true));pianoRoll.mouseUp(mouse(drag,true));
        const auto drawn=flagCurvePointsFor(project.snapshot().tracks[0].clips[0].notes[0],"WCS:g");
        check(name+"_drag_native_FLAG_point",drawn.size()==1&&std::abs(drawn.front().value-12)>1);
        check(name+"_native_curve_isolated",flagCurvePointsFor(project.snapshot().tracks[0].clips[0].notes[1],"WCS:g").empty());
        const auto file=output.getChildFile(name+"-note-kernels.hjpx");
        check(name+"_note_controls_roundtrip",project.save(file,issue)&&restored.load(file,issue)
            &&restored.snapshot().tracks[0].clips[0].notes[1].nativeWcsKernel==PitchAlgorithm::wcsK1
            &&restored.snapshot().tracks[0].clips[0].notes[0].nativeWcsFlags=="g12");
        check(name+"_curve_roundtrip",restored.snapshot().tracks[0].clips[0].notes[0].nativeWcsCurveEnabled
            &&flagCurvePointsFor(restored.snapshot().tracks[0].clips[0].notes[0],"WCS:g").size()==1);
        if(algorithm==PitchAlgorithm::wcsK0){
            project.setNotesUtauFlagCurveEnabled({b.id},true);
            project.dispatchPendingMessages();pianoRoll.diagnosticRefresh();pianoRoll.setSelectedNoteIds({a.id});
            pianoRoll.setFlagEditMode(PianoRollComponent::FlagEditMode::continuous);
            const juce::Point<float> begin{pianoRoll.diagnosticEdgeX(.2),drag.y},end{pianoRoll.diagnosticEdgeX(1.35),at.y};
            pianoRoll.mouseDown(mouse(begin,false));pianoRoll.mouseDrag(mouse(end,true));pianoRoll.mouseUp(mouse(end,true));
            const auto notes=project.snapshot().tracks[0].clips[0].notes;
            check("native_continuous_stroke_stays_in_selection",flagCurvePointsFor(notes[0],"WCS:g").size()>1&&flagCurvePointsFor(notes[1],"WCS:g").empty());
            pianoRoll.setFlagEditMode(PianoRollComponent::FlagEditMode::perNote);
        }
        refreshSelectedNoteParameter();resized();
        auto shot=output.getChildFile(name+"-flags-ui.png").createOutputStream();
        check(name+"_flags_ui_snapshot",shot&&juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()),*shot));
    }
    Palette::applyTheme(oldTheme, juce::Colour(0xff7f69ca), juce::Colour(0xffcbcbfa), juce::Colour(0xff269b9b));
    return output.getChildFile("engine-view-capabilities.txt").replaceWithText(log) && ok;
}
}
