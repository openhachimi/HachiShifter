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
        for (juce::PopupMenu::MenuItemIterator item(menu,true); item.next();)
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
        check("actual_menu_phoneme_" + juce::String(i), i?enabled(609).value_or(false):!enabled(609));
        check("actual_menu_native_wave_" + juce::String(i), enabled(605) == std::optional<bool>(i == 0));
        check("actual_menu_consonant_dash_" + juce::String(i), enabled(608) == std::optional<bool>(i == 0));
        check("actual_menu_intended_frames_" + juce::String(i), enabled(614) == std::optional<bool>(i == 0));
        check("common_pitch_and_envelope_" + juce::String(i), enabled(602).value_or(false) && enabled(604).value_or(false) && enabled(607).value_or(false));
    }
    choose(0);
    // Exercise the actual View command, checkmark and roll, not just the settings codec.
    const auto intendedTick = [&]() -> std::optional<bool>
    {
        auto menu = getMenuForIndex(3, {});
        for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
            if (item.getItem().itemID == 614 && item.getItem().text == strings.text("view.showIntendedNotes"))
                return item.getItem().isTicked;
        return {};
    };
    juce::PropertySet clean;
    check("intended_frames_default_off", !viewOptionsFrom(clean).intendedNotes);
    clean.setValue("ui.tuning.cleanNotes",false);clean.setValue("ui.showIntendedNotes",true);
    check("recover_forced_detail_272",viewOptionsFrom(clean).cleanNotes&&!viewOptionsFrom(clean).intendedNotes);
    check("clean_notes_default_on",viewOptionsFrom(clean).cleanNotes&&pianoRoll.usesCleanNotes()&&enabled(616).value_or(false)&&intendedTick()==std::optional<bool>(false));
    clean.setValue("ui.cleanNotes",false);clean.setValue("ui.showNativeWaveforms",false);clean.setValue("ui.showWaveforms",false);
    check("legacy_forced_detail_migrates",viewOptionsFrom(clean).cleanNotes&&viewOptionsFrom(clean).nativeWaveform&&viewOptionsFrom(clean).tuningWaves);
    const auto tick=[&](int id){auto menu=getMenuForIndex(3,{});for(juce::PopupMenu::MenuItemIterator i(menu,true);i.next();)if(i.getItem().itemID==id)return i.getItem().isTicked;return false;};
    check("no_duplicate_wave_follow_or_spelling",!enabled(603)&&!enabled(617)&&!enabled(609));
    bool layers=tick(43)&&!tick(605)&&pianoRoll.showsSourceWave();
    for(int id:{43,43,605,43,43,605}){
        const bool before=tick(id);menuItemSelected(id,3);
        layers&=tick(id)!=before&&tick(616)&&pianoRoll.usesCleanNotes()&&!pianoRoll.showsOriginalPitchLine()&&!pianoRoll.showsIntendedNotes()
            &&tick(43)==pianoRoll.showsSourceWave()&&tick(605)==pianoRoll.showsRenderedWave()&&preferences&&viewOptionsFrom(*preferences).tuningWaves==tick(43);
    }
    check("wave_commands_independent_and_reversible",layers&&project.revisionNumber()==revision);
    const bool reference=tick(615);
    for(int id:{614,601,602,607,614}){
        bool isolated=true;
        for(bool on:{true,false,true,false}){
            menuItemSelected(id,3);
            const auto saved=viewOptionsFrom(*preferences);
            isolated&=tick(id)==on&&tick(616)&&pianoRoll.usesCleanNotes()&&saved.cleanNotes
                &&tick(615)==reference&&tick(43)&&pianoRoll.showsSourceWave()&&!tick(605)
                &&pianoRoll.showsIntendedNotes()==(id==614&&on)&&saved.intendedNotes==(id==614&&on)
                &&pianoRoll.showsOriginalPitchLine()==(id==607&&on);
            for(int other:{601,602,607,614})if(other!=id)isolated&=!tick(other);
        }
        check("clean_layer_round_trip_"+juce::String(id),isolated);
    }
    for(int id:{604,606,608,612,613,615}){
        const bool original=tick(id);menuItemSelected(id,3);bool changed=tick(id)!=original;
        if(id==604)changed&=!enabled(608).value_or(true)&&!pianoRoll.showsPitchLine();
        if(id==608)changed&=pianoRoll.showsConsonantPitchDashed()==tick(id);
        if(id==613)changed&=pianoRoll.showsOverlap()==tick(id);
        menuItemSelected(id,3);check("native_toggle_"+juce::String(id),changed&&tick(id)==original&&tick(616)&&!tick(614)&&tick(43));
    }
    menuItemSelected(614,3);menuItemSelected(607,3);choose(1);choose(0);
    check("clean_layers_survive_track_switch",tick(616)&&tick(614)&&tick(607)&&pianoRoll.showsIntendedNotes()&&pianoRoll.showsOriginalPitchLine());
    menuItemSelected(614,3);menuItemSelected(607,3);
    menuItemSelected(616,3);
    check("detail_mode_restores_previous_layers",!pianoRoll.usesCleanNotes()&&intendedTick()==std::optional<bool>(viewOptions.intendedNotes)&&preferences&&!viewOptionsFrom(*preferences).cleanNotes);
    const bool wasShown = viewOptions.intendedNotes;
    menuItemSelected(614, 3);
    check("intended_command_updates_checkmark_roll_and_preference", intendedTick() == std::optional<bool>(!wasShown)
        && pianoRoll.showsIntendedNotes() == !wasShown && preferences
        && preferences->containsKey("ui.showIntendedNotes") && viewOptionsFrom(*preferences).intendedNotes == !wasShown);
    menuItemSelected(614, 3);
    check("intended_command_reversible_without_music_edit", intendedTick() == std::optional<bool>(wasShown)
        && pianoRoll.showsIntendedNotes() == wasShown && project.revisionNumber() == revision
        && project.contentFingerprint() == fingerprint);
    const auto scoreTick = [&]() -> std::optional<bool>
    {
        auto menu = getMenuForIndex(3, {});
        for (juce::PopupMenu::MenuItemIterator item(menu,true); item.next();)
            if (item.getItem().itemID == 615 && item.getItem().text == strings.text("view.showScoreReference"))
                return item.getItem().isTicked;
        return {};
    };
    const bool referenceWasShown = viewOptions.scoreReference;
    check("score_reference_default_on", viewOptionsFrom(clean).scoreReference && enabled(615).value_or(false));
    menuItemSelected(615, 3);
    check("score_reference_command_updates_roll_and_preference", scoreTick() == std::optional<bool>(!referenceWasShown)
        && pianoRoll.showsScoreReferenceGhosts() == !referenceWasShown && preferences
        && preferences->containsKey("ui.showScoreReference") && viewOptionsFrom(*preferences).scoreReference == !referenceWasShown);
    menuItemSelected(615, 3);
    check("score_reference_command_reversible_without_music_edit", scoreTick() == std::optional<bool>(referenceWasShown)
        && pianoRoll.showsScoreReferenceGhosts() == referenceWasShown && pianoRoll.showsIntendedNotes() == wasShown
        && project.revisionNumber() == revision && project.contentFingerprint() == fingerprint);
    // A stale UTAU picker cannot grant a semantic Hachi feature.
    pitchAlgorithm.addItem("stale UTAU", 7); pitchAlgorithm.setSelectedId(7, juce::dontSendNotification);
    check("stale_picker_cannot_enable_Hachi_spelling", !enabled(609));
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
        juce::Image image(juce::Image::RGB, 1020, 410, true);
        { // Flush deferred native graphics before encoding the evidence PNG.
        juce::Graphics graphics(image);
        graphics.fillAll(Palette::panelRaised);
        for (int i = 0; i < 3; ++i)
        {
            choose(i); graphics.setColour(Palette::text); graphics.setFont(17.f);
            graphics.drawText(fixture.tracks[static_cast<std::size_t>(i)].name, i * 340 + 12, 5, 320, 30, juce::Justification::centredLeft);
            auto menu = getMenuForIndex(3, {}); int row = 0;
            for (juce::PopupMenu::MenuItemIterator item(menu,true); item.next();)
            {
                const auto& entry = item.getItem();
                if ((entry.itemID < 601 || entry.itemID > 609) && entry.itemID != 614) continue;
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
    Palette::applyTheme(oldTheme, juce::Colour(0xff7f69ca), juce::Colour(0xffcbcbfa), juce::Colour(0xff269b9b));
    return output.getChildFile("engine-view-capabilities.txt").replaceWithText(log) && ok;
}
}
