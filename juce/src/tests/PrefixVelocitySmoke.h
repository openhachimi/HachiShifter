#pragma once
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"

namespace hachi
{
inline bool consonantNoteMenuSmoke(ProjectData fixture, I18n& strings)
{
    auto& track = fixture.tracks.front();
    auto& clip = track.clips.front();
    const auto& target = clip.notes.back();
    clip.notes.front().midiNote = target.midiNote;
    const auto beat = clip.startSeconds + target.startSeconds;
    const auto popupAt = [&](PianoRollComponent& roll, ProjectModel& model, juce::Point<float> pos,
                             const juce::String& expected)
    {
        const auto time = juce::Time::getCurrentTime();
        juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), pos,
            juce::ModifierKeys::rightButtonModifier, 1.f, 0.f, 0.f, 0.f, 0.f, &roll, &roll, time, pos, time, 1, false);
        const auto revision = model.revisionNumber();
        juce::String selected;
        roll.onNoteSelected = [&](const juce::String& id){ selected = id; };
        roll.mouseDown(e);
        const bool opened = juce::Component::getCurrentlyModalComponent() != nullptr;
        juce::PopupMenu::dismissAllActiveMenus();
        roll.onNoteSelected = nullptr;
        return opened && selected == expected && model.revisionNumber() == revision;
    };
    const auto menuAt = [&](PianoRollComponent& roll, ProjectModel& model, double seconds, const juce::String& expected)
    {
        return popupAt(roll, model, {roll.diagnosticEdgeX(seconds), roll.diagnosticYForMidi(target.midiNote)}, expected);
    };
    bool ok = true;
    for (auto mode : {UtauMode::classic, UtauMode::jie, UtauMode::mou})
    {
        track.utauMode = mode;
        ProjectModel model;
        model.resetDocument(fixture);
        PianoRollComponent roll(model, strings);
        roll.setSize(1400, 700);
        roll.setPixelsPerSecond(400);
        roll.setFocusedTrack(track.id);
        roll.setFocusedClip(clip.id);
        roll.diagnosticRefresh();
        const auto headMidpoint = [&](const juce::String& id)
        {
            return (roll.diagnosticSoundingSpan(id).first + beat) * .5;
        };
        const auto ordinary = headMidpoint(target.id);
        const bool normalHead = ordinary < beat && menuAt(roll, model, ordinary, target.id);
        const auto prefix = model.insertPrefixNote(target.id, 0.0);
        roll.diagnosticRefresh();
        const auto head = headMidpoint(prefix);
        const bool prefixHead = prefix.isNotEmpty() && head < beat && menuAt(roll, model, head, prefix);
        const bool body = menuAt(roll, model, beat + .04, target.id);
        roll.setSelectedNoteIds({prefix,target.id});
        const bool group = menuAt(roll, model, head, prefix) && roll.selectedNoteIds().size()==2;
        std::cout << "note_popup_" << utauModeKey(mode) << "_ordinary_head=" << normalHead
                  << " prefix_head=" << prefixHead << " next_body=" << body << " multiselect=" << group << std::endl;
        ok &= normalHead && prefixHead && body && group;

        // The ornament remains usable even when the prefix is only a few pixels wide.
        const auto wide = roll.diagnosticPrefixBadgeBounds(prefix);
        roll.setPixelsPerSecond(40.f);
        roll.setRowHeight(12.f);
        roll.setShowLyrics(false);
        const auto badge = roll.diagnosticPrefixBadgeBounds(prefix);
        const auto pos = badge.getCentre();
        const bool geometry = badge.getWidth() >= 22.f && badge.getHeight() >= 18.f
            && badge.getWidth() == wide.getWidth() && badge.getHeight() == wide.getHeight()
            && badge.getBottom() < roll.diagnosticYForMidi(target.midiNote)
            && roll.diagnosticPrefixBadgeBounds(target.id).isEmpty();
        const auto revision = model.revisionNumber();
        const auto click = [&](int modifiers = 0, int clicks = 1)
        {
            const auto time = juce::Time::getCurrentTime();
            juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(), pos,
                juce::ModifierKeys::leftButtonModifier | modifiers, 1.f, 0.f, 0.f, 0.f, 0.f,
                &roll, &roll, time, pos, time, clicks, false);
            roll.mouseDown(event);
            roll.mouseUp(event);
            if (clicks == 2) roll.mouseDoubleClick(event);
        };
        using Tool = PianoRollComponent::Tool;
        bool select = true;
        for (auto tool : {Tool::note, Tool::points, Tool::draw, Tool::line, Tool::amplitude, Tool::flagCurve})
        {
            roll.setTool(tool);
            roll.setSelectedNoteIds({target.id});
            click();
            select &= roll.selectedNoteIds() == std::vector<juce::String>{prefix};
        }
        roll.setTool(Tool::points);
        roll.setSelectedNoteIds({target.id});
        click(juce::ModifierKeys::shiftModifier);
        const auto extended = roll.selectedNoteIds().size() == 2;
        click(juce::ModifierKeys::commandModifier);
        const auto toggled = roll.selectedNoteIds() == std::vector<juce::String>{target.id};
        const bool popup = popupAt(roll, model, pos, prefix);
        click(0, 2);
        const bool lyric = roll.diagnosticAliasEditorOpen() && roll.diagnosticAliasEditorNoteId() == prefix;
        roll.diagnosticCancelAliasEdit();
        const bool unchanged = revision == model.revisionNumber();
        std::cout << "prefix_badge_" << utauModeKey(mode) << " geometry=" << geometry << " select=" << select
                  << " shift=" << extended << " ctrl=" << toggled << " popup=" << popup
                  << " lyric=" << lyric << " unchanged=" << unchanged << std::endl;
        ok &= geometry && select && extended && toggled && popup && lyric && unchanged;
    }
    for (auto type : {TrackType::diffSinger, TrackType::hachi})
    {
        track.trackType = type;
        ProjectModel model;
        model.resetDocument(fixture);
        PianoRollComponent roll(model, strings);
        roll.setFocusedTrack(track.id);
        roll.setFocusedClip(clip.id);
        roll.setPixelsPerSecond(500);
        if (type == TrackType::diffSinger)
        {
            auto waves = std::make_shared<std::vector<UtauNoteWaveform>>(1);
            auto& wave = waves->front();
            wave.noteId = target.id;
            wave.audioHash = AudioEngine::utauNoteAudioHash(target);
            wave.phonemes = {{"t", "C", -.08, 0.}, {"a", "V", 0., .45}};
            roll.setUtauNoteWaveforms(waves);
        }
        roll.diagnosticRefresh();
        const bool ds = type == TrackType::diffSinger;
        const bool correct = menuAt(roll, model, ds ? beat - .04 : beat + .02, target.id);
        std::cout << (ds ? "ds_consonant_popup=" : "native_onset_popup=") << correct << std::endl;
        ok &= correct;
    }
    return ok;
}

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

// Optional local regression on a supplied project. Only write into the test directory.
inline bool prefixMergeProjectSmoke(const juce::File& input, const juce::File& work)
{
    ProjectModel model, reopened;
    juce::String error;
    if (!model.load(input, error)) return false;
    const auto original = model.snapshot();
    int pairs = 0;
    for (const auto& track : original.tracks)
    {
        if (track.accompaniment || effectiveTrackType(track) != TrackType::utau) continue;
        for (const auto& clip : track.clips)
            for (size_t i = 1; i < clip.notes.size(); ++i)
            {
                const auto& prefix = clip.notes[i-1];
                const auto& body = clip.notes[i];
                if (prefix.durationSeconds > 1.e-9 || body.durationSeconds <= 1.e-9
                    || std::abs(prefix.startSeconds - body.startSeconds) >= 1.e-9) continue;
                if (model.mergeNotes({body.id, prefix.id}) != body.id) return false;
                ++pairs;
            }
    }
    std::cout << "project_prefix_pairs=" << pairs << std::endl;
    const auto output = work.getChildFile("merged.hjpx");
    if (!pairs || !model.save(output, error) || !reopened.load(output, error)) return false;
    const auto after = reopened.snapshot();
    if (after.tracks.size() != original.tracks.size()) return false;
    for (size_t i = 0; i < original.tracks.size(); ++i)
    {
        const auto& track = original.tracks[i];
        if (track.accompaniment || effectiveTrackType(track) != TrackType::utau) continue;
        if (!prefixMergePitchMatches(track, after.tracks[i])) return false;
    }
    return true;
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
            source.ustxConsonantVelocity = setting.exact;
            source.ambiguousUstxVelocity = setting.ambiguous;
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
                            && note.ustxConsonantVelocity == setting.exact
                            && note.ambiguousUstxVelocity == setting.ambiguous;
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
}
