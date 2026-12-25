#pragma once
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"

namespace hachi
{
// Compare the same projection that feeds the roll and UTAU request, including
// the incoming and outgoing notes. A match at the handles alone misses bends.
inline bool prefixMergePitchMatches(const TrackData& before, const TrackData& after)
{
    const auto oldLines = AudioEngine::projectTrackNotePitch(before, {});
    const auto newLines = AudioEngine::projectTrackNotePitch(after, {});
    int checked = 0;
    double maximum = 0;
    for (const auto& line : newLines)
    {
        const auto old = std::find_if(oldLines.begin(), oldLines.end(),
            [&](const auto& p){ return p.noteId == line.noteId; });
        if (old == oldLines.end() || old->absoluteStartSeconds != line.absoluteStartSeconds
            || old->durationSeconds != line.durationSeconds || old->midiNote != line.midiNote
            || bool(old->continuousLocalCents) != bool(line.continuousLocalCents)) return false;
        if (!line.continuousLocalCents) continue;
        for (int ms = -80; ms <= line.durationSeconds * 1000 + 80; ++ms)
        {
            const auto t = ms * .001;
            const auto diff = std::abs(old->continuousLocalCents(t) - line.continuousLocalCents(t));
            if (!std::isfinite(diff)) return false;
            maximum = std::max(maximum, double(diff));
            ++checked;
        }
    }
    std::cout << "prefix_merge_samples=" << checked << " max_cents=" << maximum << std::endl;
    return checked > 0 && maximum == 0;
}

inline bool prefixMergeSmoke(ProjectData fixture, const juce::File& work, I18n& strings)
{
    auto& track = fixture.tracks.front();
    auto& clip = track.clips.front();
    auto next = clip.notes.back();
    next.id = "following";
    next.startSeconds += next.durationSeconds;
    next.durationSeconds = .25;
    next.midiNote = 65.f;
    next.pitchControlPoints = {{.04, 64.f}, {.18, 65.f}};
    clip.notes.push_back(next);
    auto& lead = clip.notes.front();
    auto& target = clip.notes[1];
    lead.pitchControlPoints = {{.01, 59.f}, {lead.durationSeconds - .06, 60.f}};
    target.pitchControlPoints = {{-.012, 60.5f}, {.070, 62.5f, PitchCurveShape::customBezier,
                                  .1f, .25f, .64f, 1.15f}, {.51, 62.f}};
    target.pitchSupportAuthored = true;
    target.utauAutoPitchTransition = false;
    target.vibratoEnabled = true;
    for (auto mode : {UtauMode::classic, UtauMode::jie, UtauMode::mou})
    {
        track.utauMode = mode;
        ProjectModel model;
        model.resetDocument(fixture);
        const auto prefixId = model.insertPrefixNote(target.id, .04);
        if (prefixId.isEmpty()) return false;
        model.setNoteLabel(prefixId, "aa");
        auto original = model.snapshot();
        auto& before = original.tracks.front();
        const bool extra = mode == UtauMode::mou;
        if (extra)
        {
            auto& prefix = before.clips.front().notes[1];
            prefix.pitchControlPoints = {{-.047, 59.7f}, {-.021, 60.2f}};
            prefix.pitchSupportAuthored = true;
            model.resetDocument(original);
        }
        PianoRollComponent roll(model, strings);
        roll.setSize(1600, 700);
        roll.setFocusedTrack(track.id);
        roll.setFocusedClip(clip.id);
        roll.diagnosticRefresh();
        const auto at = clip.startSeconds + target.startSeconds;
        const auto drawn = roll.diagnosticPitchLineAt(target.id, at + .025);
        std::vector<juce::String> ids{prefixId, target.id};
        if (mode == UtauMode::jie) std::reverse(ids.begin(), ids.end());
        roll.setSelectedNoteIds(ids);
        roll.applyNoteMenuChoice(ids.front(), 2, 0., ids);
        roll.diagnosticRefresh();
        const auto after = model.snapshot().tracks.front();
        const auto& notes = after.clips.front().notes;
        const bool merged = notes.size() == 3 && notes[1].id == target.id && notes[1].label == target.label
            && notes[1].pitchControlPoints.size() == (extra ? 5u : 3u)
            && notes[1].pitchControlPoints.back().timeSeconds == .51 && notes[1].vibratoEnabled
            && !notes[1].utauAutoPitchTransition && roll.selectedNoteIds() == std::vector<juce::String>{target.id}
            && drawn && drawn == roll.diagnosticPitchLineAt(target.id, at + .025)
            && prefixMergePitchMatches(before, after);
        juce::String error;
        const auto file = work.getChildFile("merged-" + utauModeKey(mode) + ".hjpx");
        ProjectModel reopened;
        const bool ok = merged && model.undo() && model.snapshot().tracks.front().clips.front().notes.size() == 4
            && model.redo() && model.save(file, error) && reopened.load(file, error)
            && prefixMergePitchMatches(before, reopened.snapshot().tracks.front());
        std::cout << "prefix_merge_" << utauModeKey(mode) << "=" << ok << " " << error << std::endl;
        if (!ok) return false;
    }
    // Automatic neighbours used to widen their transition from 2 to 20 ms
    // after the consonant disappeared. Exercise each side independently.
    for (int mask = 1; mask <= 3; ++mask)
    {
        auto automatic = fixture;
        auto& notes = automatic.tracks.front().clips.front().notes;
        for (int index = 0; index < 2; ++index)
            if (mask & (1 << index))
            {
                notes[index].pitchControlPoints.clear();
                notes[index].pitchSupportAuthored = false;
                notes[index].utauAutoPitchTransition = true;
                notes[index].vibratoEnabled = false;
            }
        ProjectModel model;
        model.resetDocument(automatic);
        const auto prefixId = model.insertPrefixNote(target.id, .04);
        if (prefixId.isEmpty()) return false;
        const auto before = model.snapshot().tracks.front();
        if (model.mergeNotes({prefixId, target.id}) != target.id
            || !prefixMergePitchMatches(before, model.snapshot().tracks.front())) return false;
    }
    ProjectModel ordinary;
    ordinary.resetDocument(fixture);
    return ordinary.mergeNotes({target.id, lead.id}) == lead.id
        && ordinary.snapshot().tracks.front().clips.front().notes.front().pitchControlPoints.empty();
}
inline bool prefixVelocitySmoke(ProjectData fixture, const juce::File& work, I18n& strings)
{
    auto& track = fixture.tracks.front();
    auto& clip = track.clips.front();
    auto source = clip.notes.back();
    clip.notes = {source};
    struct Setting { int velocity; std::optional<double> exact; bool ambiguous; };
    const Setting settings[] = {{238, 238.25, false}, {-24, {}, false},
        {inheritedUtauConsonantVelocity, {}, false}, {100, {}, true}};
    bool allPassed = true;
    for (const auto mode : {UtauMode::classic, UtauMode::jie, UtauMode::mou})
    {
        track.utauMode = mode;
        for (const auto& setting : settings)
        {
            source.utauConsonantVelocity = setting.velocity;
            source.importedConsonantVelocity = setting.exact;
            source.importedConsonantVelocityAmbiguous = setting.ambiguous;
            clip.notes.front() = source;
            ProjectModel model;
            model.resetDocument(fixture);
            PianoRollComponent roll(model, strings);
            roll.setFocusedTrack(track.id);
            roll.setFocusedClip(clip.id);
            roll.diagnosticRefresh();
            roll.applyNoteMenuChoice(source.id, 20, 0.0, {});
            const auto prefix = roll.selectedNoteIds();
            if (prefix.size() != 1 || prefix.front() == source.id) return false;
            model.setNoteLabel(prefix.front(), "aa");
            const auto pairMatches = [&](const ProjectData& data)
            {
                const auto& current = data.tracks.front();
                const auto& notes = current.clips.front().notes;
                const auto request = AudioEngine::diagnosticUtauRequestNotes(data, clip.id);
                const int effective = setting.velocity == inheritedUtauConsonantVelocity
                    ? current.utauConsonantVelocity : setting.velocity;
                return notes.size() == 2 && request.size() == 2
                    && std::all_of(notes.begin(), notes.end(), [&](const auto& note)
                    {
                        return note.utauConsonantVelocity == setting.velocity
                            && note.importedConsonantVelocity == setting.exact
                            && note.importedConsonantVelocityAmbiguous == setting.ambiguous;
                    })
                    && std::all_of(request.begin(), request.end(), [&](const auto& note)
                    { return note.consonantVelocity == effective; });
            };
            const auto name = utauModeKey(mode) + "-" + juce::String(setting.velocity);
            const auto saved = work.getChildFile(name + ".hjpx");
            juce::String error;
            ProjectModel reopened;
            bool passed = pairMatches(model.snapshot()) && model.save(saved, error)
                && reopened.load(saved, error) && pairMatches(reopened.snapshot());
            reopened.setTrackUtauConsonantVelocity(track.id, 167);
            passed = passed && pairMatches(reopened.snapshot());
            std::cout << "prefix_velocity_" << name << "=" << passed << std::endl;
            allPassed &= passed;
        }
    }
    return allPassed;
}

inline bool runPrefixPairSmoke(const juce::File& folder)
{
    if(folder.createDirectory().failed())return false;
    ProjectData fixture;TrackData track;track.id="voice";track.trackType=TrackType::utau;
    track.compose=true;track.pitchAlgorithm=PitchAlgorithm::utau;track.utauConsonantVelocity=132;
    ClipData clip;clip.id="pair";clip.durationSeconds=2.;
    NoteData n;n.id="lead";n.label="a";n.durationSeconds=1.;n.midiNote=60;n.contour={{0,0,0,true},{1,0,0,true}};clip.notes={n};
    n.id="vowel";n.startSeconds=1.;n.durationSeconds=.5;n.midiNote=62;n.label="ba";n.contour.back().timeSeconds=.5;
    clip.notes.push_back(n);track.clips={clip};fixture.tracks={track};I18n strings;
    bool ok=prefixVelocitySmoke(fixture,folder,strings);
    const auto check=[&](const char* label,bool pass){ok&=pass;std::cout<<label<<'='<<pass<<std::endl;};
    check("three_mode_pitch_exact",prefixMergeSmoke(fixture,folder,strings));
    for(const auto mode:{UtauMode::classic,UtauMode::jie,UtauMode::mou}){
        auto doc=fixture;auto& t=doc.tracks.front();t.utauMode=mode;
        ProjectModel editor;editor.resetDocument(doc);const auto id=editor.insertPrefixNote(n.id,.04);
        PianoRollComponent roll(editor,strings);roll.setFocusedTrack(t.id);roll.setFocusedClip(clip.id);
        roll.setSize(1400,2000);roll.setPixelsPerSecond(400);roll.diagnosticRefresh();
        const auto wide=roll.diagnosticPrefixBadgeBounds(id);
        roll.setPixelsPerSecond(40);roll.setRowHeight(12);roll.setShowLyrics(false);roll.diagnosticRefresh();
        const auto box=roll.diagnosticPrefixBadgeBounds(id);const auto pos=box.getCentre();
        check("badge_constant_size_above_prefix",box.getWidth()>=22&&box.getHeight()>=18&&wide.getWidth()==box.getWidth()
            &&wide.getHeight()==box.getHeight()&&box.getBottom()<roll.diagnosticYForMidi(n.midiNote)&&roll.diagnosticPrefixBadgeBounds(n.id).isEmpty());
        if(box.isEmpty())return false;
        const auto revision=editor.revisionNumber();
        const auto click=[&](int mods=0,int count=1){
            const auto now=juce::Time::getCurrentTime();juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(),pos,
                mods|juce::ModifierKeys::leftButtonModifier,1,0,0,0,0,&roll,&roll,now,pos,now,count,false);
            roll.mouseDown(e);roll.mouseUp(e);if(count==2)roll.mouseDoubleClick(e);
        };
        using Tool=PianoRollComponent::Tool;
        for(auto tool:{Tool::note,Tool::points,Tool::draw,Tool::line,Tool::amplitude,Tool::flagCurve}){
            roll.setTool(tool);roll.setSelectedNoteIds({n.id});click();
            check("badge_intercepts_tool_without_edit",roll.selectedNoteIds()==std::vector<juce::String>{id}&&editor.revisionNumber()==revision);
        }
        roll.setTool(Tool::points);roll.setSelectedNoteIds({n.id});click(juce::ModifierKeys::shiftModifier);
        check("badge_shift_extends",roll.selectedNoteIds().size()==2);
        const auto now=juce::Time::getCurrentTime();juce::MouseEvent popup(juce::Desktop::getInstance().getMainMouseSource(),pos,
            juce::ModifierKeys::rightButtonModifier,1,0,0,0,0,&roll,&roll,now,pos,now,1,false);
        juce::String chosen;roll.onNoteSelected=[&](const auto& value){chosen=value;};roll.mouseDown(popup);
        check("badge_popup_keeps_group",chosen==id&&roll.selectedNoteIds().size()==2&&juce::Component::getCurrentlyModalComponent()!=nullptr);
        juce::PopupMenu::dismissAllActiveMenus();roll.onNoteSelected=nullptr;
        click(juce::ModifierKeys::commandModifier);check("badge_ctrl_toggles",roll.selectedNoteIds()==std::vector<juce::String>{n.id});
        click(0,2);check("badge_lyrics_target_prefix",roll.diagnosticAliasEditorOpen()&&roll.diagnosticAliasEditorNoteId()==id);
        roll.diagnosticCancelAliasEdit();check("badge_no_musical_write",editor.revisionNumber()==revision);
        const auto second=editor.insertPrefixNote(n.id,.04);roll.diagnosticRefresh();
        const auto a=roll.diagnosticPrefixBadgeBounds(id),b=roll.diagnosticPrefixBadgeBounds(second);
        check("coincident_prefixes_separate",!a.isEmpty()&&!b.isEmpty()&&!a.intersects(b));
        roll.setSourceEditMode(true);check("no_badges_in_source_mode",roll.diagnosticPrefixBadgeBounds(id).isEmpty());
    }
    {
        auto doc=fixture;auto& t=doc.tracks.front();t.trackType=TrackType::diffSinger;t.utauMode=UtauMode::mou;
        t.voicebankDirectory=folder.getChildFile("mock-bank");if(t.voicebankDirectory.createDirectory().failed())return false;
        t.clips.front().notes.front().midiNote=n.midiNote;
        ProjectModel editor;editor.resetDocument(doc);PianoRollComponent roll(editor,strings);
        roll.setSize(1400,2000);roll.setFocusedTrack(t.id);roll.setFocusedClip(clip.id);roll.setPixelsPerSecond(500);
        auto waves=std::make_shared<std::vector<UtauNoteWaveform>>(1);auto& w=waves->front();
        w.noteId=n.id;w.audioHash=AudioEngine::utauNoteAudioHash(n);w.phonemes={{"b","C",-.08,0.},{"a","V",0.,.45}};
        roll.setUtauNoteWaveforms(waves);roll.diagnosticRefresh();
        juce::String chosen;roll.onNoteSelected=[&](const auto& id){chosen=id;};
        const auto now=juce::Time::getCurrentTime();const juce::Point<float> at{roll.diagnosticEdgeX(.96),roll.diagnosticYForMidi(n.midiNote)};
        roll.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,juce::ModifierKeys::rightButtonModifier,
            1,0,0,0,0,&roll,&roll,now,at,now,1,false));
        check("consonant_popup_beats_previous_grid",chosen==n.id&&!editor.canUndo());
        juce::PopupMenu::dismissAllActiveMenus();roll.onNoteSelected=nullptr;
    }
    ProjectModel model;model.resetDocument(fixture);const auto prefix=model.insertPrefixNote(n.id,.037);
    check("prefix_keeps_vowel_id_and_end",prefix.isNotEmpty()&&model.mergeNotes({n.id,prefix})==n.id
        &&model.snapshot().tracks[0].clips[0].notes[1].durationSeconds==.5);
    check("merged_only_one_voice_at_beat",AudioEngine::diagnosticUtauRequestNotes(model.snapshot(),clip.id).size()==2);
    const auto replacement=model.insertPrefixNote(n.id,.037);
    check("new_prefix_owns_attack",replacement.isNotEmpty()&&!model.snapshot().tracks[0].clips[0].notes.back().utauPitchAttackOffset);
    const auto rev=model.revisionNumber();
    check("zero_length_cannot_be_split_again",model.insertPrefixNote(replacement,0).isEmpty()&&model.revisionNumber()==rev);
    check("stale_pair_rejected",model.mergeNotes({n.id,prefix}).isEmpty()&&model.revisionNumber()==rev);
    for(auto type:{TrackType::hachi,TrackType::diffSinger}){
        fixture.tracks.front().trackType=type;model.resetDocument(fixture);
        check("not_a_spelling_track",model.insertPrefixNote(n.id,0).isEmpty()&&!model.canUndo());
    }
    return ok;
}
}
