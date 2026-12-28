#pragma once
#include "../FbfqLabels.h"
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
    const auto yu = juce::String::fromUTF8("羽");
    const auto jiao = juce::String::fromUTF8("角 ");
    const auto compact = juce::String::fromUTF8("FBFQ·");
    const auto prefixFor = [&](I18n::Language language)
    {
        if (language == I18n::Language::zhCN) return juce::String::fromUTF8("辅伴赋曲·");
        if (language == I18n::Language::zhTW) return juce::String::fromUTF8("輔伴賦曲·");
        return compact;
    };
    const auto family = prefixFor(strings.getLanguage());
    check("FBFQ_display_names_keep_engine_ids",
        caption(1)==family+yu && caption(5)==family+strings.text("algo.pitch.mld3Crisp")
        && caption(13)==family+strings.text("algo.pitch.mld3Smooth")
        && caption(5).startsWith(family+jiao) && caption(13).startsWith(family+jiao) && caption(5)!=caption(13)
        && strings.text("track.mld5NativeGrid").startsWith(compact+yu+" "));
    check("FBFQ_historical_numbers_are_not_picker_ids",
          fbfq::warningText("MLD1 MLD2 MLD3 MLD4 MLD5 test")==juce::String::fromUTF8("FBFQ·宫 FBFQ·商 FBFQ·角 FBFQ·徵 FBFQ·羽 test")
          && fbfq::warningText("MLD10 test")=="MLD10 test");
    {
        I18n language;
        const auto original=language.getLanguage();
        juce::ComboBox picker;
        bool translated=true;
        for (int i=0;i<5;++i)
        {
            language.setLanguage(I18n::Language(i));
            fbfq::updateChoices(picker, language);
            const auto prefix=prefixFor(language.getLanguage());
            const auto crisp=language.text("algo.pitch.mld3Crisp"),smooth=language.text("algo.pitch.mld3Smooth");
            translated &= picker.getNumItems()==3 && picker.getItemId(0)==1 && picker.getItemId(1)==5 && picker.getItemId(2)==13
                && picker.getItemText(0)==prefix+yu && picker.getItemText(1)==prefix+crisp
                && picker.getItemText(2)==prefix+smooth && crisp.startsWith(jiao) && smooth.startsWith(jiao) && crisp!=smooth
                && language.text("algo.pitch.fbfq").contains("FBFQ")
                && language.text("track.mld5NativeGrid").startsWith(compact+yu+" ")
                && fbfq::shortLabel(fbfq::variantKey(PitchAlgorithm::mld5))==compact+yu
                && fbfq::shortLabel(fbfq::variantKey(PitchAlgorithm::mld3Smooth))==compact+smooth
                && fbfq::rendererLabel("world",language)=="world"
                && fbfq::warningText("MLD5 recovered DSP failed")==compact+yu+" recovered DSP failed"
                && fbfq::warningText("Cannot decode source: MLD3.wav")=="Cannot decode source: MLD3.wav"
                && fbfq::warningText("MLD1: MLD2, MLD3; MLD4 / MLD5")
                    =="FBFQ·宫: FBFQ·商, FBFQ·角; FBFQ·徵 / FBFQ·羽"
                && fbfq::statusText("mld5-recovered + mld3-melodic-crisp-case5 + mld3-melodic-smooth-case6 + world",language)
                    ==compact+yu+"-recovered + "+compact+crisp+"-case5 + "+compact+smooth+"-case6 + world";
        }
        language.setLanguage(original);
        check("FBFQ_five_languages_and_renderer_labels",translated);
    }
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
    pitchAlgorithm.setSelectedId(psolaItem,juce::sendNotificationSync);
    project.dispatchPendingMessages();refreshProjectControls();
    check("psola_picker",selectionMatches(PitchAlgorithm::psola,psolaItem)&&caption(psolaItem)=="PSOLA");
    pianoRoll.setTool(PianoRollComponent::Tool::points);
    pitchAlgorithm.setSelectedId(speechItem,juce::sendNotificationSync);
    project.dispatchPendingMessages();refreshProjectControls();
    check("speech_picker",selectionMatches(PitchAlgorithm::speech,speechItem)
        && caption(speechItem)==strings.text("algo.pitch.speech") && !toolBanks[1].isEnabled());
    pianoRoll.setTool(PianoRollComponent::Tool::pitchCentre);
    check("speech_no_pitch_tool",pianoRoll.currentTool()==PianoRollComponent::Tool::note);
    pianoRoll.setTool(PianoRollComponent::Tool::timing);
    check("speech_timing_tool",pianoRoll.currentTool()==PianoRollComponent::Tool::timing);
    diagnosticSelectTrack(other);diagnosticSelectTrack(selected);refreshProjectControls();
    check("speech_after_track_change",selectionMatches(PitchAlgorithm::speech,speechItem));
    pitchAlgorithm.setSelectedId(psolaItem,juce::sendNotificationSync);
    project.dispatchPendingMessages();refreshProjectControls();
    pianoRoll.setTool(PianoRollComponent::Tool::pitchCentre);
    check("leave_speech_restores_pitch",pianoRoll.currentTool()==PianoRollComponent::Tool::pitchCentre && toolBanks[1].isEnabled());
    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
