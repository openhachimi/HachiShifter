#pragma once
#include "../MainComponent.h"
#include "../DiffSingerPhonemeEditor.h"
#include "../DiffSingerPronunciationEditor.h"
#include <iostream>

namespace hachi
{
inline void MainComponent::diagnosticLoadDiffSingerBank(const juce::String& trackId, const juce::File& directory)
{
    loadDiffSingerVoicebank(trackId, directory);
}

inline bool MainComponent::diagnosticDiffSingerExpressionLane()
{
    const auto data=project.snapshot();
    const auto& track=data.tracks.front();
    std::vector<juce::String> ids;
    for (const auto& note:track.clips.front().notes) ids.push_back(note.id);
    pianoRoll.setSelectedNoteIds(ids);
    refreshSelectedNoteParameter();
    if (!flagCurveButton.isEnabled()) return false;
    flagCurveButton.setToggleState(true,juce::dontSendNotification);
    flagCurveButton.onClick();
    if (!flagEnvelopeButton.isEnabled()) return false;
    project.setNoteUtauFlagCurve(ids.front(),"DS:DYN",{{0,-120},{.7,0}});
    project.setNoteUtauFlagCurve(ids.front(),"DS:GENC",{{0,-60},{.7,60}});
    project.dispatchPendingMessages(); pianoRoll.diagnosticRefresh();
    // The FLAG button already opened the lane; this one toggles it.
    if(pianoRoll.currentTool()!=PianoRollComponent::Tool::flagCurve)flagEnvelopeButton.onClick();
    pianoRoll.setFlagLaneFlag("DS:GENC");
    const auto gender=pianoRoll.flagLaneFlag()=="DS:GENC";
    pianoRoll.setFlagLaneFlag("DS:BREC");
    const auto disabled=pianoRoll.flagLaneFlag()=="DS:GENC";
    pianoRoll.setFlagLaneFlag("DS:PEXP");
    const auto default100=pianoRoll.flagLaneCurveFor(project.snapshot().tracks.front().clips.front().notes.front()).front().value==100;
    pianoRoll.setFlagLaneFlag("DS:DYN"); resized();
    std::cout<<"lane gender="<<gender<<" unsupported_refused="<<disabled<<" default="<<default100<<" active="<<pianoRoll.flagCurveActiveFor(ids.front())<<" tool="<<(pianoRoll.currentTool()==PianoRollComponent::Tool::flagCurve)<<std::endl;
    return gender && disabled && default100 && pianoRoll.flagCurveActiveFor(ids.front())
        && pianoRoll.currentTool()==PianoRollComponent::Tool::flagCurve;
}

struct DiffSingerUiSmoke : juce::Timer, std::enable_shared_from_this<DiffSingerUiSmoke>
{
    MainComponent component;
    juce::File folder;
    std::function<void(bool)> done;
    std::shared_ptr<DiffSingerUiSmoke> keep;
    juce::File targetBank;
    juce::String targetTrack;
    std::uint64_t revision = 0;
    int phase = 0, ticks = 0;
    bool ok = true;
    std::vector<PitchCurveEditPoint> lockedPitch, lockedReference;
    juce::String originalLyric;
    std::map<juce::String,juce::String> timingBefore;
    void start(const juce::File& projectFile,bool timingOnly)
    {
        // The checks below look for Chinese captions; the default follows the OS.
        I18n captions; captions.setLanguage(I18n::Language::zhCN);
        keep = shared_from_this();
        juce::String error;
        auto& model = component.diagnosticProject();
        if (!model.load(projectFile, error)) { finish(false); return; }
        auto data = model.snapshot();
        if(data.tracks.empty()||data.tracks.front().clips.empty()||data.tracks.front().clips.front().notes.empty()){finish(false);return;}
        if(timingOnly){
            auto& track=data.tracks.front();
            if(!trackIsDiffSinger(track)||track.clips.front().notes.size()!=2){finish(false);return;}
            auto remote=track.clips.front();remote.id=juce::Uuid().toString();remote.startSeconds+=8;
            auto note=remote.notes.front();note.id=juce::Uuid().toString();note.startSeconds=0;note.durationSeconds=1;
            remote.notes={note};note.id=juce::Uuid().toString();note.startSeconds=.1;remote.notes.push_back(note);
            track.clips.push_back(remote);model.replace(data);model.dispatchPendingMessages();
            component.diagnosticSelectTrack(track.id);component.diagnosticRefreshControls();component.setSize(1400,860);
            component.diagnosticSelectNotes({track.clips.front().notes.front().id});revision=model.revisionNumber();phase=8;
            for(const auto& c:model.snapshot().tracks.front().clips)for(const auto& n:c.notes)timingBefore[n.id]=n.diffSingerTiming;
            component.diagnosticChooseMenuItem(55);startTimer(100);return;
        }
        for (auto& track : data.tracks) for (auto& clip : track.clips) for (auto& note : clip.notes)
        { note.pitchControlPoints.clear(); note.contour.clear(); }
        targetBank = data.tracks.front().voicebankDirectory;
        targetTrack = data.tracks.front().id;
        data.tracks.front().voicebankDirectory = juce::File{};
        model.replace(data); model.dispatchPendingMessages();
        component.diagnosticSelectTrack(data.tracks.front().id);
        component.diagnosticRefreshControls(); component.setSize(1400, 860);
        phase = -1;
        component.diagnosticLoadDiffSingerBank(targetTrack, targetBank);
        ok = component.diagnosticEditMenuItemEnabled(54).value_or(false);
        startTimer(100);
    }
    void timerCallback() override
    {
        if (++ticks > 1200) { finish(false); return; }
        if (component.diagnosticEditMenuItemEnabled(54).value_or(false)) return;
        auto& model = component.diagnosticProject();
        if(phase==8){
            auto* dialog=dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
            auto* editor=dialog?dynamic_cast<DiffSingerPhonemeEditor*>(dialog->getContentComponent()):nullptr;
            if(!editor){finish(false);return;}
            const auto& rows=editor->phonemes();const auto shown=editor->displayedPhonemes();
            ok=rows.size()==6&&!shown.empty()&&editor->timings().size()==1&&revision==model.revisionNumber()
                &&std::all_of(shown.begin(),shown.end(),[](const auto& row){return row.id=="0";})
                &&std::any_of(rows.begin(),rows.end(),[](const auto& row){return row.id=="1";});
            std::cout<<"selected_timing_retains_context="<<ok<<std::endl;
            dialog->exitModalState(0);phase=9;return;
        }
        if(phase==9){
            if(juce::Component::getCurrentlyModalComponent())return;
            component.diagnosticSelectNotes({model.snapshot().tracks.front().clips.back().notes.front().id});
            phase=10;component.diagnosticChooseMenuItem(55);return;
        }
        if(phase==10){
            auto* alert=dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
            if(!alert){finish(false);return;}
            bool warned=false;
            for(auto* child:alert->getChildren())if(auto* label=dynamic_cast<juce::Label*>(child))
                warned|=label->getText().contains(juce::String::fromUTF8("重叠"));
            std::cout<<"selected_overlap_rejected="<<warned<<std::endl;
            // A finished render stores its own prediction; that is not an edit,
            // so check the artist data and history rather than the revision.
            std::cout<<"timing_revisions="<<int(model.revisionNumber()-revision)<<std::endl;
            const auto after=model.snapshot();bool untouched=true;
            for(const auto& c:after.tracks.front().clips)for(const auto& n:c.notes)untouched&=n.diffSingerTiming==timingBefore[n.id];
            std::cout<<"timing_untouched="<<untouched<<std::endl;
            alert->exitModalState(0);finish(ok&&warned&&untouched);return;
        }
        if (phase == -1)
        {
            ok = model.snapshot().tracks.front().voicebankDirectory == targetBank
                && model.snapshot().tracks.front().utauMode == UtauMode::mou && ok;
            ok = component.diagnosticStatusText().contains(juce::String::fromUTF8("预检通过")) && ok;
            std::cout << "ui_preflight_load=" << ok << "|status=" << component.diagnosticStatusText() << std::endl;
            component.diagnosticRefreshControls();
            // Local and whole-track generation are separate commands now.
            ok = component.diagnosticEditMenuItemEnabled(57).value_or(false) && ok;
            revision = model.revisionNumber();
            phase = 0;
            component.diagnosticChooseMenuItem(57);
        }
        else if (phase == 0)
        {
            ok = model.revisionNumber() == revision + 1 && ok;
            const auto data = model.snapshot();
            for (const auto& note : data.tracks.front().clips.front().notes)
                ok = note.pitchControlPoints.size() > 100
                    && note.diffSingerPitchReference.size()==note.pitchControlPoints.size()
                    && std::count_if(note.pitchControlPoints.begin(),note.pitchControlPoints.end(),
                        [](const auto& p){return !p.diffSingerRestoreSupport;})<=16 && ok;
            std::cout << "ui_pitch_written=" << ok << "|revisions=" << int(model.revisionNumber()-revision) << std::endl;
            component.diagnosticRefreshControls();
            ok = component.diagnosticDiffSingerExpressionLane() && ok;
            const auto screenshot = component.createComponentSnapshot(component.getLocalBounds());
            if (auto stream = folder.getChildFile("DiffSinger-editor.png").createOutputStream())
                juce::PNGImageFormat().writeImageToStream(screenshot, *stream);
            std::cout << "ui_generate=" << ok << "|status=" << component.diagnosticStatusText() << std::endl;
            revision = model.revisionNumber(); phase = 1;
            component.diagnosticChooseMenuItem(57);
            component.diagnosticChooseMenuItem(54);
        }
        else if (phase == 1)
        {
            ok = model.revisionNumber() == revision && ok;
            std::cout << "ui_cancel_preserves_project=" << ok << std::endl;
            ok = component.diagnosticEditMenuItemEnabled(55).value_or(false) && ok;
            component.diagnosticSelectNotes({model.snapshot().tracks.front().clips.front().notes.back().id});
            phase = 2; component.diagnosticChooseMenuItem(55);
        }
        else if (phase == 2)
        {
            auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
            auto* editor = dialog != nullptr ? dynamic_cast<DiffSingerPhonemeEditor*>(dialog->getContentComponent()) : nullptr;
            if (editor == nullptr) { finish(false); return; }
            const auto rows = editor->phonemes();
            ok = rows.size() == 6 && editor->displayedPhonemes().size()==2
                && editor->timings().size()==1 && ok;
            if (rows.size() != 6) { dialog->exitModalState(0); finish(false); return; }
            ok = editor->moveBoundary(3,rows[3].start-.06) && ok;
            if (auto stream=folder.getChildFile("DS-phoneme-dialog.png").createOutputStream())
                juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),*stream);
            for (auto* child : editor->getChildren())
                if (auto* button=dynamic_cast<juce::TextButton*>(child); button != nullptr
                    && button->getButtonText()==juce::String::fromUTF8("应用")) { button->onClick(); break; }
            ok = model.revisionNumber()==revision+1 && ok;
            ok = model.snapshot().tracks.front().clips.front().notes.back().diffSingerTiming.isNotEmpty() && ok;
            std::cout << "ui_phoneme_dialog_apply=" << ok << std::endl;
            // Closing a JUCE modal is asynchronous. In a fast GPU worker the
            // next preview may finish before the old modal has left the stack.
            // Start the next user action only after the previous window closes.
            phase = 7;
        }
        else if (phase == 7)
        {
            if (juce::Component::getCurrentlyModalComponent() != nullptr) return;
            phase = 3;
            component.diagnosticChooseMenuItem(56);
        }
        else if (phase == 3)
        {
            auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
            auto* editor = dialog != nullptr ? dynamic_cast<DiffSingerPronunciationEditor*>(dialog->getContentComponent()) : nullptr;
            if (editor == nullptr) { finish(false); return; }
            ok = editor->readings().size()==1 && editor->previewText("1").contains("zh/") && !editor->previewText("1").contains("zh/b") && ok;
            std::cout<<"reading_preview="<<ok<<"|count="<<editor->readings().size()<<"|text="<<editor->previewText("1")<<std::endl;
            originalLyric = model.snapshot().tracks.front().clips.front().notes.back().label;
            editor->setReading("1", "[zh/b zh/ang]");
            phase=4; editor->validate(false);
        }
        else if (phase == 4)
        {
            auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
            auto* editor = dialog != nullptr ? dynamic_cast<DiffSingerPronunciationEditor*>(dialog->getContentComponent()) : nullptr;
            if (editor == nullptr) { finish(false); return; }
            ok = editor->previewText("1").contains("zh/b") && ok;
            std::cout<<"reading_edited="<<ok<<"|text="<<editor->previewText("1")<<std::endl;
            if (auto stream=folder.getChildFile("DS-pronunciation-dialog.png").createOutputStream())
                juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),*stream);
            revision=model.revisionNumber(); phase=5; editor->validate(true);
        }
        else if (phase == 5)
        {
            auto data=model.snapshot();
            const auto& note=data.tracks.front().clips.front().notes.back();
            ok = model.revisionNumber()==revision+1 && note.label==originalLyric
                && note.diffSingerPronunciation=="[zh/b zh/ang]" && note.diffSingerTiming.isEmpty() && ok;
            std::cout<<"reading_applied="<<ok<<"|revisions="<<int(model.revisionNumber()-revision)<<"|value="<<note.diffSingerPronunciation<<"|timing="<<note.diffSingerTiming.isEmpty()<<std::endl;
            juce::String error;
            const auto saved=folder.getChildFile("pronunciation-roundtrip.hjpx");
            ok=model.save(saved,error)&&ok; ProjectModel reopened;
            ok=reopened.load(saved,error)&&ok;
            ok=reopened.snapshot().tracks.front().clips.front().notes.back().diffSingerPronunciation=="[zh/b zh/ang]"&&ok;
            model.undo();
            ok=model.snapshot().tracks.front().clips.front().notes.back().diffSingerPronunciation.isEmpty()&&ok;
            model.redo();
            ok=model.snapshot().tracks.front().clips.front().notes.back().diffSingerPronunciation=="[zh/b zh/ang]"&&ok;
            lockedPitch=model.snapshot().tracks.front().clips.front().notes.front().pitchControlPoints;
            lockedReference=model.snapshot().tracks.front().clips.front().notes.front().diffSingerPitchReference;
            std::cout<<"ui_pronunciation_preview_apply_save_undo="<<ok<<std::endl;
            revision=model.revisionNumber(); phase=6;
            component.diagnosticChooseMenuItem(53);
        }
        else if (phase == 6)
        {
            const auto data=model.snapshot();
            const auto& first=data.tracks.front().clips.front().notes.front();
            ok=model.revisionNumber()==revision+1 && first.pitchControlPoints.size()==lockedPitch.size()&&ok;
            for (size_t i=0;i<std::min(first.pitchControlPoints.size(),lockedPitch.size());++i)
                ok=first.pitchControlPoints[i].timeSeconds==lockedPitch[i].timeSeconds
                    && first.pitchControlPoints[i].targetMidi==lockedPitch[i].targetMidi&&ok;
            ok=data.tracks.front().clips.front().notes.back().pitchControlPoints.size()>100&&ok;
            ok=first.diffSingerPitchReference.size()==lockedReference.size()&&ok;
            for(size_t i=0;i<std::min(first.diffSingerPitchReference.size(),lockedReference.size());++i)
                ok=first.diffSingerPitchReference[i].timeSeconds==lockedReference[i].timeSeconds
                    &&first.diffSingerPitchReference[i].targetMidi==lockedReference[i].targetMidi&&ok;
            const auto& last=data.tracks.front().clips.front().notes.back();
            ok=last.diffSingerPitchReference.size()==last.pitchControlPoints.size()&&ok;
            for(size_t i=0;i<std::min(last.diffSingerPitchReference.size(),last.pitchControlPoints.size());++i)
                ok=last.diffSingerPitchReference[i].targetMidi==last.pitchControlPoints[i].targetMidi&&ok;
            const auto insideHandles=std::count_if(last.pitchControlPoints.begin(),last.pitchControlPoints.end(),
                [&](const auto& p){return !p.diffSingerRestoreSupport&&p.timeSeconds>=0&&p.timeSeconds<=last.durationSeconds;});
            ok=insideHandles<=16&&ok;
            std::cout<<"ui_compact_regenerated_handles="<<insideHandles<<"|passed="<<ok<<std::endl;
            std::cout<<"ui_reference_generation_and_local_retake="<<ok<<std::endl;
            std::cout<<"ui_local_pitch_preserves_other_note="<<ok<<"|status="<<component.diagnosticStatusText()<<std::endl;
            finish(ok);
        }
    }
    void finish(bool success)
    {
        stopTimer();
        if (!success)
        {
            auto* modal = juce::Component::getCurrentlyModalComponent();
            std::cout << "ui_failure_phase=" << phase << "|modal=" << (modal ? modal->getName() : juce::String("none"))
                << "|status=" << component.diagnosticStatusText() << std::endl;
        }
        auto self = keep;
        juce::MessageManager::callAsync([self, success]
        { self->done(success); self->keep.reset(); });
    }
};
inline void runDiffSingerUiSmoke(const juce::File& project, const juce::File& folder,
                                 std::function<void(bool)> done,bool timingOnly=false)
{
    if(timingOnly&&(!project.existsAsFile()||folder.exists()||folder.createDirectory().failed())){done(false);return;}
    auto test = std::make_shared<DiffSingerUiSmoke>();
    test->folder = folder; folder.createDirectory(); test->done = std::move(done);
    test->start(project,timingOnly);
}
}
