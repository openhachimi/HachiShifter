#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../Pinyin.h"
#include "../backend/AnalysisService.h"
#include "../backend/NativeAnalyzer.h"
#include "../backend/UtauRenderer.h"
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"
#include "../SampleSettings.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <iostream>
#include <thread>
#include <set>
#include <limits>

namespace hachi::cli
{
static void commandDialogEnter(const juce::StringArray&, Session&)
{
    // Return must not stand in for pressing Apply.  The dialogs stop it
    // by not registering the key against any button, and this is the
    // behaviour that makes that enough: JUCE fires a button for a key
    // it is registered against, and otherwise answers Return only when
    // a window has a single button.  Every dialog here has two or
    // three, so nothing else has to be done -- but if that ever
    // changed, Return would quietly start applying things again.
    // keyPressed is protected, so ask through a window of our own.
    struct Probe : juce::AlertWindow
    {
        using juce::AlertWindow::AlertWindow;
        bool press(const juce::KeyPress& key) { return keyPressed(key); }
    };
    const auto pressReturn = [](Probe& window)
    {
        return window.press(juce::KeyPress(juce::KeyPress::returnKey));
    };
    Probe twoButtons("t", "m", juce::MessageBoxIconType::NoIcon);
    twoButtons.addButton("Apply", 1);
    twoButtons.addButton("Cancel", 0);
    const auto ignoresReturn = !pressReturn(twoButtons);

    // The same window with the shortcut back on: Return fires it.  If
    // this did not hold, the check above would pass for the wrong
    // reason and would never catch the binding coming back.
    Probe bound("t", "m", juce::MessageBoxIconType::NoIcon);
    bound.addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
    bound.addButton("Cancel", 0);
    const auto shortcutStillWorks = pressReturn(bound);

    // A lone button still answers Return, which is why the button count
    // matters; stated here so the reason is on the record.
    Probe onlyOne("t", "m", juce::MessageBoxIconType::NoIcon);
    onlyOne.addButton("OK", 1);
    const auto singleButtonAnswers = pressReturn(onlyOne);

    // Escape still cancels: nothing is applied by it, and it is the
    // one key nobody presses by accident while typing a number.
    Probe escapable("t", "m", juce::MessageBoxIconType::NoIcon);
    escapable.addButton("Apply", 1);
    escapable.addButton("Cancel", 0);
    const auto escapeCancels =
        escapable.press(juce::KeyPress(juce::KeyPress::escapeKey));

    std::cout << "two_buttons_ignore_return=" << (ignoresReturn ? 1 : 0)
              << "|a_bound_shortcut_still_fires=" << (shortcutStillWorks ? 1 : 0)
              << "|single_button_answers_return=" << (singleButtonAnswers ? 1 : 0)
              << "|escape_still_cancels=" << (escapeCancels ? 1 : 0)
              << std::endl;
    completeCommand(
        ignoresReturn && shortcutStillWorks && singleButtonAnswers
            && escapeCancels ? 0 : 4);
}

static void commandKeyboardLabels(const juce::StringArray& arguments, Session&)
{
    // Every key carries its name when the rows are tall enough, and
    // the rule steps down rather than letting names collide.  An empty
    // project keeps the canvas small enough to photograph the strip.
    const auto shown = [](int midi, float rowHeight)
    {
        return PianoRollComponent::keyboardLabelVisible(midi, rowHeight);
    };
    const auto countAt = [&](float rowHeight)
    {
        auto total = 0;
        for (int midi = 60; midi < 72; ++midi)
            if (shown(midi, rowHeight)) ++total;
        return total;
    };
    const auto allTwelve = countAt(22.0f) == 12 && countAt(11.0f) == 12;
    const auto naturalsOnly = countAt(9.0f) == 7 && countAt(7.5f) == 7;
    const auto cOnly = countAt(6.0f) == 1 && countAt(2.0f) == 1;
    // C never drops out, whatever the height.
    auto cAlwaysThere = true;
    for (const auto height : { 40.0f, 22.0f, 11.0f, 9.0f, 6.0f, 1.0f })
        cAlwaysThere = cAlwaysThere && shown(60, height) && shown(48, height);

    I18n keyStrings;
    ProjectModel keyProject;
    PianoRollComponent keyRoll(keyProject, keyStrings);
    keyRoll.setRowHeight(22.0f);
    keyRoll.setBounds(0, 0, 260, 460);
    keyRoll.resized();
    const auto shot = keyRoll.createComponentSnapshot(
        juce::Rectangle<int>(0, 0, 60, 460), true, 3.0f);
    juce::File out(arguments[1].unquoted());
    out.deleteFile();
    juce::PNGImageFormat png;
    std::unique_ptr<juce::FileOutputStream> stream(out.createOutputStream());
    const auto written = stream != nullptr && png.writeImageToStream(shot, *stream);
    stream.reset();

    std::cout << "at_22px=" << countAt(22.0f)
              << "|at_9px=" << countAt(9.0f)
              << "|at_6px=" << countAt(6.0f)
              << "|all_twelve_when_tall=" << (allTwelve ? 1 : 0)
              << "|naturals_when_short=" << (naturalsOnly ? 1 : 0)
              << "|c_only_when_tiny=" << (cOnly ? 1 : 0)
              << "|c_never_drops=" << (cAlwaysThere ? 1 : 0)
              << "|written=" << (written ? 1 : 0)
              << std::endl;
    completeCommand(
        allTwelve && naturalsOnly && cOnly && cAlwaysThere && written ? 0 : 4);
}

static void commandLyricEnvelope(const juce::StringArray& arguments, Session&)
{
    // An imported note has no lyric, so no voicebank entry, so no
    // envelope at all -- and no envelope is not the shape it is drawn
    // with, it is no shaping whatever.  Typing a lyric should hand it
    // that shape without anyone reaching for the preset button.
    I18n shapeStrings;
    ProjectModel shapeProject;
    juce::String shapeError;
    if (!shapeProject.load(juce::File(arguments[1].unquoted()), shapeError))
    {
        std::cout << "loaded=0|error=" << shapeError << std::endl;
        completeCommand(3);
        return;
    }
    const auto alias = arguments[3].unquoted();
    PianoRollComponent shapeRoll(shapeProject, shapeStrings);
    shapeRoll.setBounds(0, 0, 1600, 900);
    shapeRoll.resized();
    constexpr std::size_t probe = 2;
    const auto noteId = shapeProject.snapshot()
        .tracks.front().clips.front().notes[probe].id;
    const auto storedPoints = [&]
    {
        return shapeProject.snapshot()
            .tracks.front().clips.front().notes[probe].amplitudeEnvelope;
    };
    const auto ramps = [&]
    {
        const auto points = storedPoints();
        if (points.size() < 4) return std::pair<double, double> { -1.0, -1.0 };
        return std::pair<double, double> {
            points[1].timeSeconds - points[0].timeSeconds,
            points.back().timeSeconds - points[points.size() - 2].timeSeconds };
    };

    // An imported note: no lyric, nothing shaped.
    shapeProject.setNoteLabel(noteId, {});
    shapeRoll.ensureDefaultEnvelope(noteId);
    const auto whileEmpty = storedPoints().size();

    shapeProject.setNoteLabel(noteId, alias);
    shapeRoll.ensureDefaultEnvelope(noteId);
    const auto afterLyric = storedPoints().size();
    const auto written = ramps();

    // Anything already shaped by hand must survive a later lyric.
    const std::vector<AmplitudeEnvelopePoint> byHand {
        { 0.0f, -60.0f }, { 0.2f, 0.0f }, { 0.3f, -6.0f }, { 0.4f, -60.0f } };
    shapeProject.setNotesAmplitudeEnvelopes({ { noteId, byHand } });
    shapeProject.setNoteLabel(noteId, alias + " ");
    shapeRoll.ensureDefaultEnvelope(noteId);
    const auto handRamps = ramps();

    const auto startedBare = whileEmpty == 0;
    const auto shaped = afterLyric == 4
        && std::abs(written.first - 0.015) < 1.0e-6
        && std::abs(written.second - 0.035) < 1.0e-6;
    const auto handKept = std::abs(handRamps.first - 0.2) < 1.0e-6;
    std::cout << "points_while_empty=" << whileEmpty
              << "|points_after_lyric=" << afterLyric
              << "|written_ramps=" << written.first << "," << written.second
              << "|hand_ramps=" << handRamps.first << "," << handRamps.second
              << "|bare_until_lyric=" << (startedBare ? 1 : 0)
              << "|soft_rise_written=" << (shaped ? 1 : 0)
              << "|hand_shape_kept=" << (handKept ? 1 : 0) << std::endl;
    completeCommand(
        startedBare && shaped && handKept ? 0 : 4);
}

static void commandLyricTiming(const juce::StringArray& arguments, Session&)
{
    // Pin a note's timing by hand, then give it a different lyric.
    // Preutterance and overlap are marks on one recording, so carrying
    // them across pinned the new sound's lead-in to a length its own
    // oto never asked for -- and a pin outranks the velocity, so the
    // consonant handle stopped answering as well.
    I18n lyricStrings;
    ProjectModel lyricProject;
    juce::String lyricError;
    if (!lyricProject.load(juce::File(arguments[1].unquoted()), lyricError))
    {
        std::cout << "loaded=0|error=" << lyricError << std::endl;
        completeCommand(3);
        return;
    }
    const juce::File voicebank(arguments[2].unquoted());
    const auto first = arguments[3].unquoted();
    const auto second = arguments[4].unquoted();
    PianoRollComponent lyricRoll(lyricProject, lyricStrings);
    lyricRoll.setBounds(0, 0, 1600, 900);
    lyricRoll.resized();
    // Not the first note: a lead-in cannot reach back past the start
    // of the piece, so on that one every preutterance looks like zero.
    constexpr std::size_t probe = 2;
    const auto noteId = lyricProject.snapshot()
        .tracks.front().clips.front().notes[probe].id;
    const auto leadIn = [&]
    {
        lyricRoll.diagnosticRefresh();
        const auto& note = lyricRoll.diagnosticNotes()[probe];
        return note.start - note.soundingStart;
    };
    const auto pinned = [&]
    {
        const auto& note = lyricProject.snapshot()
            .tracks.front().clips.front().notes[probe];
        return note.utauPreutteranceOverrideEnabled
            || note.utauOverlapOverrideEnabled;
    };
    const auto splitPinned = [&]
    {
        const auto& note = lyricProject.snapshot()
            .tracks.front().clips.front().notes[probe];
        return note.utauJieSplitSet || note.utauJieSplit1 != 0.0
            || note.utauJieSplit2 != 0.0 || note.utauJieSplit3 != 0.0;
    };
    const auto otoLeadIn = [&](const juce::String& alias, int velocity)
    {
        const auto timing = backend::UtauRenderer::sampleTiming(
            voicebank, alias, 62.0f, velocity, false);
        return timing ? timing->preutteranceSeconds : -1.0;
    };

    lyricProject.setNoteLabel(noteId, first);
    const auto firstOwn = otoLeadIn(first, 100);
    const auto secondOwn = otoLeadIn(second, 100);
    // Pin something neither lyric would ever ask for.
    constexpr auto pin = 0.25;
    lyricProject.setNoteUtauTimingOverrides(noteId, true, pin, 0.05);
    // Where the consonant, glide and tail sit in this one recording.
    lyricProject.setNotesUtauJieSplit({ noteId }, 0.1, 0.2, 0.3);
    const auto splitTook = splitPinned();
    const auto whilePinned = leadIn();
    lyricProject.setNoteLabel(noteId, second);
    const auto afterSwap = leadIn();
    const auto stillPinned = pinned();
    const auto splitSurvived = splitPinned();
    // With the pin gone the consonant velocity has to reach the
    // lead-in again; while it was in place this did nothing at all.
    lyricProject.setNotesUtauConsonantVelocity({ noteId }, 200);
    const auto afterVelocity = leadIn();
    lyricProject.setNotesUtauConsonantVelocity({ noteId }, 100);

    const auto differs = std::abs(firstOwn - secondOwn) > 0.005;
    const auto tookThePin = std::abs(whilePinned - pin) < 1.0e-6;
    const auto released = !stillPinned
        && std::abs(afterSwap - secondOwn) < 1.0e-6;
    const auto splitReleased = splitTook && !splitSurvived;
    const auto velocityWorks = std::abs(afterVelocity - afterSwap) > 1.0e-4;
    std::cout << "oto_lead_in=" << firstOwn << "," << secondOwn
              << "|while_pinned=" << whilePinned
              << "|after_swap=" << afterSwap
              << "|still_pinned=" << (stillPinned ? 1 : 0)
              << "|split_pinned_then_released="
              << (splitTook ? 1 : 0) << (splitSurvived ? 1 : 0)
              << "|after_velocity=" << afterVelocity
              << "|aliases_differ=" << (differs ? 1 : 0)
              << "|pin_took_effect=" << (tookThePin ? 1 : 0)
              << "|released_on_swap=" << (released ? 1 : 0)
              << "|velocity_reaches_lead_in=" << (velocityWorks ? 1 : 0)
              << std::endl;
    completeCommand(
        differs && tookThePin && released && velocityWorks
            && splitReleased ? 0 : 4);
}

static void commandPasteAtPointer(const juce::StringArray&, Session&)
{
    // Copying a note off a UTAU track looked like it did nothing.
    // Paste went to the start of the selection, which after a copy is
    // the very notes copied, and outside UTAU notes are placed rather
    // than pushed along -- so the copy landed exactly on top of its
    // original.  And past the end of the clip nothing was inserted at
    // all, silently: measured before the fix, pasting at 1.0, 1.5 and
    // 3.0 seconds into a one-second clip inserted nothing.
    I18n strings;

    // The roll has to report where the pointer is, or the rule above
    // it has nothing to act on.
    ProjectModel project;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-anchor-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=a\r\n"
                        "[#0000]\r\nLength=480\r\nLyric=a\r\nNoteNum=60\r\n"
                        "[#0001]\r\nLength=480\r\nLyric=i\r\nNoteNum=62\r\n"
                        "[#TRACKEND]\r\n");
    juce::String ustError;
    juce::StringArray ustWarnings;
    const auto built = project.addUstFile(ust, ustError, ustWarnings);
    ust.deleteFile();
    if (!built)
    {
        std::cout << "built=0|error=" << ustError << std::endl;
        completeCommand(3);
        return;
    }
    const auto trackId = project.snapshot().tracks.front().id;
    const auto clipId = project.snapshot().tracks.front().clips.front().id;
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::mld5);

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);
    roll.setFocusedClip(clipId);
    roll.setTool(PianoRollComponent::Tool::note);

    const auto quietAtFirst = !roll.pasteAnchorSeconds().has_value();
    const auto eventAt = [&roll](double seconds)
    {
        const juce::Point<float> where(
            58.0f + static_cast<float>(seconds) * 200.0f,
            roll.diagnosticYForMidi(64.0f));
        return juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &roll, &roll, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 1, false);
    };
    roll.mouseMove(eventAt(2.6));
    const auto anchor = roll.pasteAnchorSeconds();
    const auto followsThePointer = anchor.has_value();
    // Snapped, like everything else placed on the roll, and near where
    // the pointer actually was.
    const auto snapped = followsThePointer
        && std::abs(*anchor - 2.6) <= 0.13;
    const auto onAGridLine = followsThePointer
        && std::abs(*anchor / 0.125 - std::round(*anchor / 0.125)) < 1.0e-6;
    roll.mouseExit(eventAt(2.6));
    const auto forgottenOnLeaving = !roll.pasteAnchorSeconds().has_value();

    // A clip with no recording behind it stretches to take the paste,
    // wherever it lands.  These were the positions that inserted
    // nothing at all.
    const auto phrase = std::vector<NoteData> {
        project.snapshot().tracks.front().clips.front().notes.front() };
    auto landedEverywhere = true;
    for (const auto at : { 1.0, 1.5, 3.0 })
    {
        ProjectModel scratch;
        const auto copy = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-anchor-" + juce::Uuid().toDashedString() + ".ust");
        copy.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                             "Tempo=120.00\r\nTracks=1\r\nProjectName=a\r\n"
                             "[#0000]\r\nLength=480\r\nLyric=a\r\nNoteNum=60\r\n"
                             "[#0001]\r\nLength=480\r\nLyric=i\r\nNoteNum=62\r\n"
                             "[#TRACKEND]\r\n");
        juce::String error;
        juce::StringArray warnings;
        scratch.addUstFile(copy, error, warnings);
        copy.deleteFile();
        const auto scratchTrack = scratch.snapshot().tracks.front().id;
        scratch.setTrackPitchAlgorithm(scratchTrack, PitchAlgorithm::mld5);
        const auto scratchClip =
            scratch.snapshot().tracks.front().clips.front().id;
        auto anchored = phrase;
        anchored.front().startSeconds = 0.0;
        if (scratch.insertNotes(scratchClip, anchored, at).empty())
            landedEverywhere = false;
    }

    // A recording ends where its audio does, so a paste past it lands
    // nowhere -- and the window says so rather than going quiet.
    ProjectModel recorded;
    const auto wav = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-anchor-" + juce::Uuid().toDashedString() + ".wav");
    {
        juce::AudioBuffer<float> buffer(1, 44100);
        for (int index = 0; index < buffer.getNumSamples(); ++index)
            buffer.setSample(0, index,
                0.3f * std::sin(static_cast<float>(index) * 0.05f));
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(wav.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), 44100.0, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
        }
    }
    const auto recordedClip = recorded.addAudioFile(wav, 1.0, 0.0, {});
    auto anchored = phrase;
    anchored.front().startSeconds = 0.0;
    const auto withinTheAudio =
        !recorded.insertNotes(recordedClip, anchored, 0.2).empty();
    const auto pastTheAudio =
        recorded.insertNotes(recordedClip, anchored, 3.0).empty();
    wav.deleteFile();

    const auto ok = quietAtFirst && followsThePointer && snapped
        && onAGridLine && forgottenOnLeaving && landedEverywhere
        && withinTheAudio && pastTheAudio;
    std::cout << "quiet_before_the_pointer_arrives=" << (quietAtFirst ? 1 : 0)
              << "|follows_the_pointer=" << (followsThePointer ? 1 : 0)
              << "|near_where_it_pointed=" << (snapped ? 1 : 0)
              << "|on_a_grid_line=" << (onAGridLine ? 1 : 0)
              << "|forgotten_on_leaving=" << (forgottenOnLeaving ? 1 : 0)
              << "|composed_clip_takes_it_anywhere=" << (landedEverywhere ? 1 : 0)
              << "|recording_takes_it_within=" << (withinTheAudio ? 1 : 0)
              << "|recording_refuses_past_its_end=" << (pastTheAudio ? 1 : 0)
              << "|anchor=" << (anchor ? *anchor : -1.0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNoteMenuSplit(const juce::StringArray&, Session&)
{
    // The note menu offered everything on every track, most of it
    // greyed and none of it able to work: timing and the region editor
    // come from a voicebank entry, flags and the four regions and the
    // forced consonant reset are voicebank ideas, and a lyric names the
    // sample to sing.  Pitch-line edits and vibrato are shared.
    const auto utau = PianoRollComponent::noteMenuItemsFor(true);
    const auto plain = PianoRollComponent::noteMenuItemsFor(false);
    const auto has = [](const std::vector<int>& items, int id)
    {
        return std::find(items.begin(), items.end(), id) != items.end();
    };

    // Everything the handler can be asked to do has to appear in at
    // least one of the menus, or an item exists that nothing offers.
    const std::vector<int> handled { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10,
                                     11, 12, 13, 14, 15, 16, 17, 18, 19,
                                     20, 21, 22, 23, 24, 28, 29, 30 };
    auto allReachable = true;
    for (const auto id : handled)
        if (!has(utau, id) && !has(plain, id)) allReachable = false;
    // Everything but the plain-only ones is on the UTAU menu.
    const auto utauKeepsEverything = utau.size() == handled.size() - 4
        && allReachable && !has(utau, 18);

    // The plain menu is the general pitch/note edits, including
    // vibrato, plus the plain-only pitch-line reset.
    const std::vector<int> general { 1, 2, 5, 6, 7, 8, 13, 18, 11, 10, 24, 23, 28, 29, 30 };
    auto plainIsGeneral = plain.size() == general.size();
    for (const auto id : general)
        if (!has(plain, id)) plainIsGeneral = false;

    // Named individually, because "the plain menu is short" would pass
    // even if the wrong items were the ones dropped.
    const auto timingGone = !has(plain, 3);
    const auto regionEditorGone = !has(plain, 4);
    const auto vibratoShared = has(plain, 5) && has(plain, 6)
        && has(plain, 7) && has(plain, 8);
    const auto flagsGone = !has(plain, 9) && !has(plain, 14);
    const auto consonantResetGone = !has(plain, 12);
    const auto gapsGone = !has(plain, 15) && !has(plain, 16);
    const auto lyricsGone = !has(plain, 17);
    // And the ones that do work are still there.
    const auto splitStays = has(plain, 1) && has(plain, 2);
    const auto deleteStays = has(plain, 10);
    const auto transposeStays = has(plain, 11);

    // The shared order: dropping items must not reshuffle the rest.
    // Compared over the ids the two menus have in common, since each
    // now carries some the other does not.
    std::vector<int> sharedInUtau, sharedInPlain;
    for (const auto id : utau) if (has(plain, id)) sharedInUtau.push_back(id);
    for (const auto id : plain) if (has(utau, id)) sharedInPlain.push_back(id);
    const auto sameOrder = !sharedInUtau.empty()
        && sharedInUtau == sharedInPlain;

    // No id twice, in either.
    auto noDuplicates = true;
    for (const auto& items : { utau, plain })
    {
        auto sorted = items;
        std::sort(sorted.begin(), sorted.end());
        if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end())
            noDuplicates = false;
    }

    // And the menu has to actually consult that list.  Everything
    // above is the list on its own, which a menu that ignores it
    // passes perfectly -- the same hole that let a disconnected rule
    // through in an earlier check here.  So build the real menu on a
    // real note and walk what it carries.
    I18n strings;
    ProjectModel project;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-menu-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=menu\r\n"
                        "[#0000]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
                        "[#0001]\r\nLength=960\r\nLyric=i\r\nNoteNum=62\r\n"
                        "[#TRACKEND]\r\n");
    juce::String ustError;
    juce::StringArray ustWarnings;
    const auto built = project.addUstFile(ust, ustError, ustWarnings);
    ust.deleteFile();
    if (!built)
    {
        std::cout << "built=0|error=" << ustError << std::endl;
        completeCommand(3);
        return;
    }
    const auto trackId = project.snapshot().tracks.front().id;
    const auto noteId = project.snapshot().tracks.front()
        .clips.front().notes.front().id;

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);
    const auto shownOnUtau = roll.diagnosticNoteMenuIds(noteId);
    const auto layoutOnUtau = roll.diagnosticNoteMenuLayout(noteId);
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::mld5);
    roll.diagnosticRefresh();
    const auto shownOnPlain = roll.diagnosticNoteMenuIds(noteId);
    const auto layoutOnPlain = roll.diagnosticNoteMenuLayout(noteId);

    // 6 and 7 are the two faces of one item, so only one is ever built.
    const auto builtUtauMatches = shownOnUtau.size() == utau.size() - 1;
    const auto builtPlainMatches = shownOnPlain.size() == plain.size() - 1;
    const auto builtPlainHasTheFlatten = has(shownOnPlain, 18)
        && !has(shownOnUtau, 18);
    auto builtPlainIsGeneral = builtPlainMatches;
    for (const auto id : general)
        if (id != 6 && id != 7 && !has(shownOnPlain, id))
            builtPlainIsGeneral = false;
    builtPlainIsGeneral = builtPlainIsGeneral
        && (has(shownOnPlain, 6) != has(shownOnPlain, 7));
    const auto builtDropsTheUtauOnes = !has(shownOnPlain, 3)
        && !has(shownOnPlain, 9) && !has(shownOnPlain, 17);

    // 高级: STP, 单独OTO编辑, 恢复为音源OTO and flag 拆分 one level down,
    // in that order, opening right after 区域编辑器 -- and none of the
    // four left on the menu itself.
    const auto advancedRow = juce::String::fromUTF8("高级[19,21,22,9]");
    const auto advancedAt = std::find(layoutOnUtau.begin(), layoutOnUtau.end(),
                                      advancedRow);
    const auto advancedHoldsTheFour = advancedAt != layoutOnUtau.end();
    const auto advancedAfterRegionEditor = advancedHoldsTheFour
        && advancedAt != layoutOnUtau.begin()
        && *(advancedAt - 1) == juce::String("4");
    auto advancedNotAtTopLevel = true;
    for (const auto* id : { "19", "21", "22", "9" })
        if (std::find(layoutOnUtau.begin(), layoutOnUtau.end(), juce::String(id))
            != layoutOnUtau.end())
            advancedNotAtTopLevel = false;
    // Off UTAU none of them is offered, so there is no 高级 at all.
    const auto plainHasNoAdvanced = std::none_of(layoutOnPlain.begin(),
        layoutOnPlain.end(), [](const juce::String& row)
        { return row.startsWith(juce::String::fromUTF8("高级")); });

    const auto ok = utauKeepsEverything && plainIsGeneral && timingGone
        && regionEditorGone && vibratoShared && flagsGone
        && consonantResetGone && gapsGone && lyricsGone && splitStays
        && deleteStays && transposeStays && sameOrder && noDuplicates
        && builtUtauMatches && builtPlainIsGeneral && builtDropsTheUtauOnes
        && builtPlainHasTheFlatten && advancedHoldsTheFour
        && advancedAfterRegionEditor && advancedNotAtTopLevel
        && plainHasNoAdvanced;
    std::cout << "utau_keeps_everything=" << (utauKeepsEverything ? 1 : 0)
              << "|plain_is_the_general_edits=" << (plainIsGeneral ? 1 : 0)
              << "|timing_gone=" << (timingGone ? 1 : 0)
              << "|region_editor_gone=" << (regionEditorGone ? 1 : 0)
              << "|vibrato_shared=" << (vibratoShared ? 1 : 0)
              << "|flags_gone=" << (flagsGone ? 1 : 0)
              << "|consonant_reset_gone=" << (consonantResetGone ? 1 : 0)
              << "|gaps_gone=" << (gapsGone ? 1 : 0)
              << "|lyrics_gone=" << (lyricsGone ? 1 : 0)
              << "|split_and_merge_stay=" << (splitStays ? 1 : 0)
              << "|delete_stays=" << (deleteStays ? 1 : 0)
              << "|transpose_stays=" << (transposeStays ? 1 : 0)
              << "|order_kept=" << (sameOrder ? 1 : 0)
              << "|no_duplicates=" << (noDuplicates ? 1 : 0)
              << "|built_utau_menu_matches=" << (builtUtauMatches ? 1 : 0)
              << "|built_plain_menu_is_general=" << (builtPlainIsGeneral ? 1 : 0)
              << "|built_menu_drops_the_utau_ones=" << (builtDropsTheUtauOnes ? 1 : 0)
              << "|built_plain_menu_has_the_flatten=" << (builtPlainHasTheFlatten ? 1 : 0)
              << "|counts=" << utau.size() << "/" << plain.size()
              << "|built=" << shownOnUtau.size() << "/" << shownOnPlain.size()
              << "|advanced_holds_the_four=" << (advancedHoldsTheFour ? 1 : 0)
              << "|advanced_after_region_editor=" << (advancedAfterRegionEditor ? 1 : 0)
              << "|advanced_not_at_top_level=" << (advancedNotAtTopLevel ? 1 : 0)
              << "|plain_has_no_advanced=" << (plainHasNoAdvanced ? 1 : 0)
              << "|layout=" << juce::StringArray(layoutOnUtau.data(),
                     static_cast<int>(layoutOnUtau.size())).joinIntoString(" ")
              << "|plain_layout=" << juce::StringArray(layoutOnPlain.data(),
                     static_cast<int>(layoutOnPlain.size())).joinIntoString(" ")
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandLyricGate(const juce::StringArray&, Session&)
{
    // Double-clicking a note opened a lyric box whatever the track
    // was.  Committing one calls prepareUtauTrackForNote, which sets
    // the track's algorithm to UTAU -- so on a track being pitch
    // shifted from its own recording, a double-click quietly converted
    // it.  There is nothing for a lyric to choose there: the sound is
    // the recording, not a sample named by the label.
    //
    // Driven through the component's own mouseDoubleClick, since the
    // gate is in that handler and a rule tested on its own would not
    // say whether the handler asks it.
    I18n strings;
    ProjectModel project;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-gate-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=gate\r\n"
                        "[#0000]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
                        "[#TRACKEND]\r\n");
    juce::String ustError;
    juce::StringArray ustWarnings;
    const auto built = project.addUstFile(ust, ustError, ustWarnings,
        ProjectModel::UstImportMode::addTrack, nullptr, 0, TrackType::utau);
    ust.deleteFile();
    if (!built)
    {
        std::cout << "built=0|error=" << ustError << std::endl;
        completeCommand(3);
        return;
    }
    const auto trackId = project.snapshot().tracks.front().id;
    const auto clipId = project.snapshot().tracks.front().clips.front().id;
    const auto note = project.snapshot().tracks.front().clips.front().notes.front();

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);
    roll.setFocusedClip(clipId);
    roll.setTool(PianoRollComponent::Tool::note);
    // The window listens to this and answers by setting the track's
    // algorithm to UTAU.  Counting it here is what says the conversion
    // is out of reach, rather than merely that a box stayed shut.
    auto namings = 0;
    roll.onNoteAliasCommitted = [&namings](const juce::String&) { ++namings; };

    const auto doubleClickNote = [&roll]
    {
        const auto where = roll.diagnosticHitBounds(0).getCentre();
        const juce::MouseEvent event(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &roll, &roll, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 2, false);
        roll.mouseDoubleClick(event);
    };

    // A UTAU track: the lyric is how the sample is chosen, so the box
    // still opens.  Checked first, because a gate that never opens it
    // would pass the important half for the wrong reason.
    doubleClickNote();
    const auto opensOnUtau = roll.diagnosticAliasEditorOpen();
    roll.diagnosticCommitAliasEdit("ka");
    const auto namesOnUtau = namings == 1;

    const juce::KeyPress enter(juce::KeyPress::returnKey);
    const auto enterOnSelected = [&]
    {
        roll.setSelectedNoteIds({note.id});
        const auto expected = project.snapshot().tracks.front().clips.front().notes.front().label;
        const bool opened = roll.keyPressed(enter) && roll.diagnosticAliasEditorNoteId() == note.id
            && roll.diagnosticAliasEditorText() == expected;
        roll.diagnosticCancelAliasEdit();
        return opened;
    };
    bool allUtauModes = true;
    for (const auto mode : {UtauMode::classic, UtauMode::jie, UtauMode::mou})
    {
        project.setTrackUtauMode(trackId, mode);
        roll.diagnosticRefresh();
        allUtauModes &= enterOnSelected();
    }
    auto dsProject = project.snapshot();
    dsProject.tracks.front().trackType = TrackType::diffSinger;
    project.resetDocument(dsProject);
    roll.diagnosticRefresh();
    const bool opensOnDs = enterOnSelected();

    // The same note on a track pitch shifting its own recording.
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::mld5);
    roll.diagnosticRefresh();
    doubleClickNote();
    const auto silentOnPlainTrack = !roll.diagnosticAliasEditorOpen();
    // Nothing to accept, so the window is never told a note was named
    // and never converts the track.  Trying anyway must change nothing.
    roll.diagnosticCommitAliasEdit("ka");
    const auto nothingToName = namings == 1;
    const auto stillPlain = project.snapshot().tracks.front().pitchAlgorithm
        == PitchAlgorithm::mld5;
    // A native double-click selects and flattens the pitch, while
    // keeping the UTAU lyric editor out of reach.
    const auto stillSelects = !roll.selectedNoteIds().empty();
    const bool opensOnNative = enterOnSelected();
    roll.setSourceEditMode(true);
    roll.setSelectedNoteIds({note.id});
    roll.keyPressed(enter);
    const bool sourceBlocked = !roll.diagnosticAliasEditorOpen();

    const auto ok = opensOnUtau && namesOnUtau && silentOnPlainTrack
        && nothingToName && stillPlain && stillSelects && allUtauModes
        && opensOnDs && opensOnNative && sourceBlocked;
    std::cout << "opens_on_a_utau_track=" << (opensOnUtau ? 1 : 0)
              << "|naming_reaches_the_window=" << (namesOnUtau ? 1 : 0)
              << "|silent_on_a_plain_track=" << (silentOnPlainTrack ? 1 : 0)
              << "|nothing_to_name_there=" << (nothingToName ? 1 : 0)
              << "|track_not_converted=" << (stillPlain ? 1 : 0)
              << "|still_selects_the_note=" << (stillSelects ? 1 : 0)
              << "|enter_all_utau_modes=" << allUtauModes << "|enter_diffsinger=" << opensOnDs
              << "|enter_native=" << opensOnNative << "|source_editor_blocked=" << sourceBlocked
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandLyricTab(const juce::StringArray&, Session&)
{
    // Naming a run of notes meant a double-click and Return for every
    // one of them.  Tab in the lyric box now keeps that lyric and
    // opens the box on the next note on the track; Shift+Tab goes
    // back one; Tab on the last note ends it as Return does.
    //
    // The roll sits in a viewport on the desktop and Tab goes in
    // through the peer, which is the path a real key takes: the box
    // first, then its parents, then the window's focus traversal.  A
    // keyPressed called on the roll directly would say nothing about
    // whether the box lets Tab through or the window gets it first.
    //
    // In two halves with the message loop between them.  The editor
    // reports losing focus by message, so a box that let go of focus
    // for a moment on the way to the next note would only close
    // itself after the first half had already looked.
    []
    {
        struct Fixture
        {
            I18n strings;
            ProjectModel project;
            std::unique_ptr<PianoRollComponent> roll;
            std::unique_ptr<juce::Viewport> viewport;
            std::vector<NoteData> notes;
            int namings = 0;
        };
        auto fixture = std::make_shared<Fixture>();
        const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-tab-" + juce::Uuid().toDashedString() + ".ust");
        ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                            "Tempo=120.00\r\nTracks=1\r\nProjectName=tab\r\n"
                            "[#0000]\r\nLength=480\r\nLyric=a\r\nNoteNum=60\r\n"
                            "[#0001]\r\nLength=480\r\nLyric=i\r\nNoteNum=62\r\n"
                            "[#0002]\r\nLength=480\r\nLyric=u\r\nNoteNum=64\r\n"
                            "[#TRACKEND]\r\n");
        juce::String ustError;
        juce::StringArray ustWarnings;
        const auto built = fixture->project.addUstFile(ust, ustError, ustWarnings,
            ProjectModel::UstImportMode::addTrack, nullptr, 0, TrackType::utau);
        ust.deleteFile();
        if (!built)
        {
            std::cout << "built=0|error=" << ustError << std::endl;
            completeCommand(3);
            return;
        }
        const auto data = fixture->project.snapshot();
        const auto trackId = data.tracks.front().id;
        const auto clipId = data.tracks.front().clips.front().id;
        fixture->notes = data.tracks.front().clips.front().notes;

        fixture->roll = std::make_unique<PianoRollComponent>(
            fixture->project, fixture->strings);
        auto& roll = *fixture->roll;
        // Wide enough that the third note starts past the right edge
        // of the view, so going on to it has to bring it into sight.
        roll.setPixelsPerSecond(2400.0f);
        roll.setFocusedTrack(trackId);
        roll.setFocusedClip(clipId);
        roll.setTool(PianoRollComponent::Tool::note);
        roll.onNoteAliasCommitted = [raw = fixture.get()](const juce::String&)
        {
            ++raw->namings;
        };
        fixture->viewport = std::make_unique<juce::Viewport>();
        fixture->viewport->setViewedComponent(&roll, false);
        fixture->viewport->setBounds(40, 40, 1000, 520);
        fixture->viewport->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        fixture->viewport->setVisible(true);

        const auto labelOf = [raw = fixture.get()](const juce::String& id)
        {
            const auto now = raw->project.snapshot();
            for (const auto& track : now.tracks)
                for (const auto& clip : track.clips)
                    for (const auto& note : clip.notes)
                        if (note.id == id) return note.label;
            return juce::String("<gone>");
        };
        const auto press = [raw = fixture.get()](bool shift)
        {
            const juce::KeyPress key(juce::KeyPress::tabKey,
                shift ? juce::ModifierKeys::shiftModifier : 0, 0);
            return raw->viewport->getPeer() != nullptr
                && raw->viewport->getPeer()->handleKeyPress(key);
        };
        const auto openOn = [raw = fixture.get()](int index, const juce::String& text)
        {
            const auto& r = *raw->roll;
            return r.diagnosticAliasEditorNoteId()
                    == raw->notes[static_cast<std::size_t>(index)].id
                && r.diagnosticAliasEditorText() == text
                && r.diagnosticAliasEditorHasFocus()
                && r.diagnosticAliasEditorAllSelected();
        };
        const auto selected = [raw = fixture.get()](int index)
        {
            const auto ids = raw->roll->selectedNoteIds();
            return ids.size() == 1
                && ids.front() == raw->notes[static_cast<std::size_t>(index)].id;
        };
        const auto inView = [raw = fixture.get()]
        {
            const auto view = raw->viewport->getViewArea();
            const auto box = raw->roll->diagnosticAliasEditorBounds();
            return box.getX() >= view.getX() + 58 && box.getX() + 84 <= view.getRight()
                && box.getY() >= view.getY() && box.getBottom() <= view.getBottom();
        };

        // The premise: the third note is out of sight to begin with.
        fixture->viewport->setViewPosition(0,
            juce::roundToInt(roll.diagnosticYForMidi(62.0f)) - 260);
        const auto thirdStartsHidden = 58.0f
            + static_cast<float>(fixture->notes[2].startSeconds) * 2400.0f
            > static_cast<float>(fixture->viewport->getViewArea().getRight());

        const auto where = roll.diagnosticHitBounds(0).getCentre();
        const juce::MouseEvent event(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &roll, &roll, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 2, false);
        roll.mouseDoubleClick(event);
        const auto opensOnFirst = openOn(0, "a");

        roll.diagnosticTypeInAliasEditor("ka");
        const auto tabTaken = press(false);
        const auto firstNamed = labelOf(fixture->notes[0].id) == "ka";
        const auto onSecond = openOn(1, "i");
        const auto secondSelected = selected(1);
        const auto secondUntouched = labelOf(fixture->notes[1].id) == "i";

        juce::Timer::callAfterDelay(400,
            [fixture, labelOf, press, openOn, selected, inView,
             thirdStartsHidden, opensOnFirst, tabTaken, firstNamed,
             onSecond, secondSelected, secondUntouched]
        {
            auto& roll = *fixture->roll;
            // Still there once the loop has run: nothing it posted on
            // the way over closed it.
            const auto stillOnSecond = openOn(1, "i");

            roll.diagnosticTypeInAliasEditor("sa");
            const auto backTaken = press(true);
            const auto secondNamed = labelOf(fixture->notes[1].id) == "sa";
            const auto backOnFirst = openOn(0, "ka");

            press(false);
            const auto forwardAgain = openOn(1, "sa")
                && labelOf(fixture->notes[0].id) == "ka";
            press(false);
            const auto onThird = openOn(2, "u") && selected(2);
            const auto thirdInView = inView();

            roll.diagnosticTypeInAliasEditor("ta");
            press(false);
            const auto thirdNamed = labelOf(fixture->notes[2].id) == "ta";
            const auto closesAtEnd = !roll.diagnosticAliasEditorOpen();
            // Every lyric reached the window, as Return's do: that is
            // what renders the note and binds a voicebank.
            const auto everyNamingHeard = fixture->namings == 5;
            const auto secondKept = labelOf(fixture->notes[1].id) == "sa";

            const auto ok = thirdStartsHidden && opensOnFirst && tabTaken
                && firstNamed && onSecond && secondSelected && secondUntouched
                && stillOnSecond && backTaken && secondNamed && backOnFirst
                && forwardAgain && onThird && thirdInView && thirdNamed
                && closesAtEnd && everyNamingHeard && secondKept;
            std::cout << "third_starts_hidden=" << (thirdStartsHidden ? 1 : 0)
                      << "|opens_on_first=" << (opensOnFirst ? 1 : 0)
                      << "|tab_taken=" << (tabTaken ? 1 : 0)
                      << "|first_named=" << (firstNamed ? 1 : 0)
                      << "|box_on_second=" << (onSecond ? 1 : 0)
                      << "|second_selected=" << (secondSelected ? 1 : 0)
                      << "|second_untouched=" << (secondUntouched ? 1 : 0)
                      << "|still_on_second_after_loop=" << (stillOnSecond ? 1 : 0)
                      << "|shift_tab_taken=" << (backTaken ? 1 : 0)
                      << "|second_named=" << (secondNamed ? 1 : 0)
                      << "|back_on_first=" << (backOnFirst ? 1 : 0)
                      << "|forward_again=" << (forwardAgain ? 1 : 0)
                      << "|box_on_third=" << (onThird ? 1 : 0)
                      << "|third_scrolled_into_view=" << (thirdInView ? 1 : 0)
                      << "|third_named=" << (thirdNamed ? 1 : 0)
                      << "|tab_on_last_closes=" << (closesAtEnd ? 1 : 0)
                      << "|namings=" << fixture->namings
                      << "|second_kept=" << (secondKept ? 1 : 0)
                      << std::endl;
            const auto enter = [&](int modifiers = 0)
            {
                return fixture->viewport->getPeer()->handleKeyPress(
                    juce::KeyPress(juce::KeyPress::returnKey, modifiers, 0));
            };
            roll.grabKeyboardFocus();
            roll.clearNoteSelection();
            enter();
            const bool emptyClosed = !roll.diagnosticAliasEditorOpen();
            roll.setSelectedNoteIds({fixture->notes[1].id, fixture->notes[2].id});
            enter();
            const bool multiClosed = !roll.diagnosticAliasEditorOpen() && roll.selectedNoteIds().size() == 2;
            roll.setSelectedNoteIds({fixture->notes[2].id});
            enter(juce::ModifierKeys::shiftModifier);
            const bool modifiedClosed = !roll.diagnosticAliasEditorOpen();
            const bool enterOpens = enter() && openOn(2, labelOf(fixture->notes[2].id));
            const int beforeEnterCommit = fixture->namings;
            roll.diagnosticTypeInAliasEditor("ma");
            const bool acceptedKey = enter();
            juce::Timer::callAfterDelay(100, [fixture, labelOf, ok, emptyClosed,
                                              multiClosed, modifiedClosed, enterOpens, acceptedKey, beforeEnterCommit]
            {
                const bool saved = acceptedKey && !fixture->roll->diagnosticAliasEditorOpen()
                    && labelOf(fixture->notes[2].id) == "ma" && fixture->namings == beforeEnterCommit + 1;
                std::cout << "empty_stays_closed=" << emptyClosed << "|multiple_stay_closed=" << multiClosed
                          << "|modified_return_stays_closed=" << modifiedClosed << "|enter_opens_selected=" << enterOpens
                          << "|enter_commits_once_and_closes=" << saved << std::endl;
                fixture->viewport->removeFromDesktop();
                completeCommand(ok && emptyClosed && multiClosed && modifiedClosed && enterOpens && saved ? 0 : 4);
            });
        });
    }();
}

static void commandSyllableCuts(const juce::StringArray&, Session&)
{
    // A note only ended where the pitch tracker went quiet for more
    // than 80 ms.  Sung legato there is no such gap, so a phrase came
    // in as one note: a 17.8 second vocal gave 23 notes, the longest
    // running 1.795 seconds across five syllables.  A voiced run is
    // now also divided at the energy valleys between syllables.
    //
    // Both directions matter.  Splitting too little was the report;
    // splitting too much would shred a held syllable, and this is the
    // same rule that has to leave 490 single-syllable recordings
    // alone, so the shape of a sustained note is checked too.
    constexpr auto guard = 18;        // 90 ms at the 5 ms hop
    constexpr auto depth = 0.25f;

    // Two syllables joined without a break: full, valley, full.
    std::vector<float> pair;
    for (int frame = 0; frame < 60; ++frame) pair.push_back(0.20f);
    for (int frame = 0; frame < 6; ++frame) pair.push_back(0.02f);
    for (int frame = 0; frame < 60; ++frame) pair.push_back(0.20f);
    const auto pairCuts = backend::NativeAnalyzer::syllableCuts(pair, guard, depth);
    const auto joinFound = pairCuts.size() == 1
        && std::abs(pairCuts.front() - 63) <= 3;

    // One held syllable with vibrato: the level wavers but never
    // falls away, so there is nothing to cut.
    std::vector<float> held;
    for (int frame = 0; frame < 160; ++frame)
        held.push_back(0.20f + 0.05f
            * std::sin(static_cast<float>(frame) * 0.4f));
    const auto heldCuts = backend::NativeAnalyzer::syllableCuts(held, guard, depth);
    const auto vibratoLeftAlone = heldCuts.empty();

    // A dip that only halves the level is not a join.
    std::vector<float> shallow;
    for (int frame = 0; frame < 60; ++frame) shallow.push_back(0.20f);
    for (int frame = 0; frame < 6; ++frame) shallow.push_back(0.10f);
    for (int frame = 0; frame < 60; ++frame) shallow.push_back(0.20f);
    const auto shallowLeftAlone =
        backend::NativeAnalyzer::syllableCuts(shallow, guard, depth).empty();

    // A valley beside one loud syllable and one soft one is judged by
    // the soft one, or every fade would read as a join.  The pair of
    // cases is the rule: the same 0.03 valley that is far below the
    // loud side is only half the quiet side, and is left alone; drop
    // it to 0.005 and it is a join against both.
    const auto unevenWith = [](float valley)
    {
        std::vector<float> uneven;
        for (int frame = 0; frame < 60; ++frame) uneven.push_back(0.40f);
        for (int frame = 0; frame < 6; ++frame) uneven.push_back(valley);
        for (int frame = 0; frame < 60; ++frame) uneven.push_back(0.06f);
        return backend::NativeAnalyzer::syllableCuts(uneven, guard, depth);
    };
    const auto quietNeighbourWins = unevenWith(0.03f).empty()
        && unevenWith(0.005f).size() == 1;

    // Nothing is cut so close to an edge that a piece could not hold
    // a syllable, and three syllables give two cuts, not a shower.
    std::vector<float> three;
    for (int group = 0; group < 3; ++group)
    {
        if (group > 0)
            for (int frame = 0; frame < 6; ++frame) three.push_back(0.02f);
        for (int frame = 0; frame < 50; ++frame) three.push_back(0.20f);
    }
    const auto threeCuts = backend::NativeAnalyzer::syllableCuts(three, guard, depth);
    const auto twoJoins = threeCuts.size() == 2;
    auto keptApart = true;
    auto previous = 0;
    for (const auto cut : threeCuts)
    {
        if (cut - previous < guard) keptApart = false;
        previous = cut;
    }
    if (!threeCuts.empty()
        && static_cast<int>(three.size()) - threeCuts.back() < guard)
        keptApart = false;

    // Too short to hold two syllables: nothing is cut at all.
    std::vector<float> brief;
    for (int frame = 0; frame < 20; ++frame) brief.push_back(0.20f);
    brief[10] = 0.01f;
    const auto briefLeftAlone =
        backend::NativeAnalyzer::syllableCuts(brief, guard, depth).empty();

    // Silence has no valleys, only division by nothing.
    const std::vector<float> quiet(120, 0.0f);
    const auto silenceLeftAlone =
        backend::NativeAnalyzer::syllableCuts(quiet, guard, depth).empty();

    // And the rule has to actually reach the analysis.  Everything
    // above is the function on its own, which a version that computes
    // cuts and then ignores them passes perfectly -- disconnecting it
    // was the first break tried here, and it went unnoticed.
    //
    // Two steady tones with a 30 ms trough between them: too short for
    // the 80 ms unvoiced gap to be what divides them, so a second note
    // can only come from the valley.
    const auto tone = [](juce::AudioBuffer<float>& buffer, double rate,
                         double from, double to, double level)
    {
        const auto first = static_cast<int>(from * rate);
        const auto last = std::min(buffer.getNumSamples(),
                                   static_cast<int>(to * rate));
        for (int index = first; index < last; ++index)
        {
            const auto phase = 2.0 * juce::MathConstants<double>::pi
                * 220.0 * static_cast<double>(index) / rate;
            const auto value = std::sin(phase) + 0.5 * std::sin(2.0 * phase)
                + 0.25 * std::sin(3.0 * phase);
            buffer.setSample(0, index, static_cast<float>(level * value));
        }
    };
    const auto writeWav = [](const juce::File& target,
                             const juce::AudioBuffer<float>& buffer, double rate)
    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(target.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
        }
    };
    constexpr auto rate = 44100.0;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-cuts-" + juce::Uuid().toDashedString());
    folder.createDirectory();

    const auto joined = folder.getChildFile("joined.wav");
    {
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 0.73));
        buffer.clear();
        tone(buffer, rate, 0.0, 0.34, 0.35);
        // 60 ms: wider than the 25 ms the level is measured over, so
        // the bottom is actually reached, and still short of the 80 ms
        // that the unvoiced-gap rule needs -- so a second note here
        // can only have come from the valley.
        tone(buffer, rate, 0.34, 0.40, 0.010);
        tone(buffer, rate, 0.40, 0.73, 0.35);
        writeWav(joined, buffer, rate);
    }
    const auto sustained = folder.getChildFile("sustained.wav");
    {
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 0.73));
        buffer.clear();
        tone(buffer, rate, 0.0, 0.73, 0.35);
        writeWav(sustained, buffer, rate);
    }
    juce::String analysisError;
    const auto config = backend::AnalysisService::configFromEnvironment();
    const auto joinedNotes =
        backend::AnalysisService::analyse(joined, config, analysisError).notes.size();
    const auto sustainedNotes =
        backend::AnalysisService::analyse(sustained, config, analysisError).notes.size();
    folder.deleteRecursively();
    const auto analysisDividesIt = joinedNotes == 2;
    const auto analysisHoldsOne = sustainedNotes == 1;

    const auto ok = joinFound && vibratoLeftAlone && shallowLeftAlone
        && quietNeighbourWins && twoJoins && keptApart && briefLeftAlone
        && silenceLeftAlone && analysisDividesIt && analysisHoldsOne;
    std::cout << "join_found=" << (joinFound ? 1 : 0)
              << "|vibrato_left_alone=" << (vibratoLeftAlone ? 1 : 0)
              << "|shallow_dip_left_alone=" << (shallowLeftAlone ? 1 : 0)
              << "|quiet_neighbour_decides=" << (quietNeighbourWins ? 1 : 0)
              << "|three_syllables_two_joins=" << (twoJoins ? 1 : 0)
              << "|pieces_can_hold_a_syllable=" << (keptApart ? 1 : 0)
              << "|too_short_left_alone=" << (briefLeftAlone ? 1 : 0)
              << "|silence_left_alone=" << (silenceLeftAlone ? 1 : 0)
              << "|analysis_divides_a_joined_pair=" << (analysisDividesIt ? 1 : 0)
              << "|analysis_holds_a_sustained_one=" << (analysisHoldsOne ? 1 : 0)
              << "|cut_at=" << (pairCuts.empty() ? -1 : pairCuts.front())
              << "|notes=" << joinedNotes << "/" << sustainedNotes
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandSingleSyllable(const juce::StringArray&, Session&)
{
    // One recording of one syllable must import as one note.
    //
    // A voicebank writes several oto entries against the same file --
    // different aliases over the same sound -- and each was becoming
    // its own note, stacked on the others.  New Geping's a.wav is
    // 0.41 seconds of "a" with three rows against it, and imported as
    // three overlapping notes; across that bank 434 of 490 files came
    // in stacked.  On a track that sings one note at a time the extras
    // cannot sound, which is what "the second half is silent" was.
    using Span = ProjectModel::RegionSpan;

    // The real rows from that file.
    const std::vector<Span> alternatives {
        { 0.041, 0.309237288 }, { 0.041, 0.263139288 }, { 0.074, 0.222553288 }
    };
    const auto kept = ProjectModel::regionsToImport(alternatives);
    const auto oneSyllableOneNote = kept.size() == 1 && kept.front() == 0;

    // Rows that do not overlap are separate sounds in one file, and
    // all of them stay, in the order the file gave them.
    const std::vector<Span> sequence { { 0.0, 0.2 }, { 0.25, 0.4 }, { 0.5, 0.9 } };
    const auto sequenceKept = ProjectModel::regionsToImport(sequence);
    const auto sequenceAllKept = sequenceKept.size() == 3
        && sequenceKept[0] == 0 && sequenceKept[1] == 1 && sequenceKept[2] == 2;

    // Mixed: a long one, a short one inside it, and one clear of both.
    const std::vector<Span> mixed { { 0.0, 0.5 }, { 0.1, 0.2 }, { 0.6, 0.8 } };
    const auto mixedKept = ProjectModel::regionsToImport(mixed);
    const auto mixedRight = mixedKept.size() == 2
        && mixedKept[0] == 0 && mixedKept[1] == 2;

    // Same length, overlapping: the earlier row wins, so the answer
    // does not depend on how the sort happened to order them.
    const std::vector<Span> tied { { 0.1, 0.3 }, { 0.2, 0.4 } };
    const auto tiedKept = ProjectModel::regionsToImport(tied);
    const auto tieGoesToFirst = tiedKept.size() == 1 && tiedKept.front() == 0;

    // An empty row is not a note.
    const std::vector<Span> empty { { 0.1, 0.1 }, { 0.2, 0.6 } };
    const auto emptyKept = ProjectModel::regionsToImport(empty);
    const auto emptyDropped = emptyKept.size() == 1 && emptyKept.front() == 1;

    // And the whole import, on a file with those three rows beside it.
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-syl-" + juce::Uuid().toDashedString());
    folder.createDirectory();
    const auto wav = folder.getChildFile("a.wav");
    constexpr auto rate = 44100.0;
    const auto samples = static_cast<int>(rate * 0.406553);
    {
        juce::AudioBuffer<float> buffer(1, samples);
        for (int index = 0; index < samples; ++index)
            buffer.setSample(0, index, 0.3f
                * std::sin(static_cast<float>(index) * 0.03f));
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(wav.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, samples);
        }
    }
    const auto sidecar = SampleSettings::sidecarFor(wav);
    sidecar.replaceWithText(
        "name,region_start_sec,region_end_sec,note_alignment_sec,"
        "fixed_duration_sec,relative_pitch_cents,melodyne_project_data,"
        "melodyne_pitch_center_cents,melodyne_original_pitch_center_cents,"
        "melodyne_pitch_drift_factor,melodyne_pitch_modulation_factor,"
        "melodyne_transition_sec,melodyne_formant_offset_cents,"
        "melodyne_amplitude_factor,melodyne_sibilant_balance,"
        "melodyne_attack_duration_sec,melodyne_decay_elongation,"
        "utau_overlap_sec\n"
        "a,0.041,0.309237288,0.049938,0.087688,0,0,0,0,1,1,0,0,1,0,0,0,0.004457\n"
        "a -,0.041,0.263139288,0.049938,0.087688,0,0,0,0,1,1,0,0,1,0,0,0,0.004457\n"
        "a,0.074,0.222553288,0.083,0.054,0,0,0,0,1,1,0,0,1,0,0,0,0.004\n");

    ProjectModel project;
    const auto clipId = project.addAudioFile(wav, 0.406553, 0.0, {});
    const auto clip = project.snapshot().tracks.front().clips.front();
    const auto sidecarWasRead = clipId.isNotEmpty() && !clip.notes.empty();
    const auto importedOne = clip.notes.size() == 1;
    const auto keptTheFullest = importedOne
        && std::abs(clip.notes.front().startSeconds - 0.041) < 1.0e-6
        && std::abs(clip.notes.front().startSeconds
                    + clip.notes.front().durationSeconds - 0.309237288) < 1.0e-6;
    folder.deleteRecursively();

    const auto ok = oneSyllableOneNote && sequenceAllKept && mixedRight
        && tieGoesToFirst && emptyDropped && sidecarWasRead && importedOne
        && keptTheFullest;
    std::cout << "one_syllable_one_note=" << (oneSyllableOneNote ? 1 : 0)
              << "|separate_sounds_all_kept=" << (sequenceAllKept ? 1 : 0)
              << "|mixed_case=" << (mixedRight ? 1 : 0)
              << "|tie_goes_to_the_first=" << (tieGoesToFirst ? 1 : 0)
              << "|empty_row_dropped=" << (emptyDropped ? 1 : 0)
              << "|sidecar_was_read=" << (sidecarWasRead ? 1 : 0)
              << "|import_makes_one_note=" << (importedOne ? 1 : 0)
              << "|and_it_is_the_fullest=" << (keptTheFullest ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandDrawUnit(const juce::StringArray&, Session&)
{
    // The step a drawn note grows by, now settable from the draw
    // button's own right-click menu.  What matters is that the chosen
    // step is the one the drag actually uses -- a setting that is read
    // back correctly but never reaches the drag would look identical
    // in the menu and do nothing.
    I18n strings;

    const auto offered = PianoRollComponent::drawLengthDivisions();
    // 1/128 of a bar up to 1/4, doubling, coarsest last.
    const auto expected = std::vector<int> { 128, 64, 32, 16, 8, 4 };
    const auto listIsRight = offered == expected;

    ProjectModel project;
    const auto trackId = project.addTrack("unit", true);
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);
    roll.setTool(PianoRollComponent::Tool::draw);
    roll.setDrawAction(PianoRollComponent::DrawAction::notes);

    // 120 bpm in 4/4: a bar is two seconds.
    constexpr auto bar = 2.0;
    const auto startsAtASixtyFourth = roll.drawLengthDivision() == 64;
    // A settings file can say anything; a step of 1/37 of a bar is not
    // a thing to honour, and the one in force must not change.
    roll.setDrawLengthDivision(37);
    const auto strayIgnored = roll.drawLengthDivision() == 64;
    roll.setDrawLengthDivision(0);
    const auto zeroIgnored = roll.drawLengthDivision() == 64;

    const auto eventAt = [&roll](double seconds, float midi)
    {
        const juce::Point<float> where(
            58.0f + static_cast<float>(seconds) * 200.0f,
            roll.diagnosticYForMidi(midi));
        return juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &roll, &roll, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 1, false);
    };

    // Every step offered, drawn with: a press that never moves is one
    // unit long, and one unit is a bar over the divisor.
    auto everyStepReachesTheDrag = true;
    juce::String measured;
    auto where = 0.0;
    for (const auto division : offered)
    {
        roll.setDrawLengthDivision(division);
        roll.diagnosticRefresh();
        const auto midi = 60.0f + static_cast<float>(division % 12);
        roll.mouseDown(eventAt(where, midi));
        const auto pressed = roll.diagnosticDrawnLength();
        roll.mouseUp(eventAt(where, midi));
        const auto wanted = bar / static_cast<double>(division);
        if (std::abs(pressed - wanted) > 1.0e-9) everyStepReachesTheDrag = false;
        measured += juce::String(division) + ":" + juce::String(pressed, 5) + " ";
        // Well clear of the last one, whatever its length.
        where += 1.0;
    }

    // The coarsest and the finest differ by the factor the list says.
    roll.setDrawLengthDivision(4);
    roll.diagnosticRefresh();
    roll.mouseDown(eventAt(20.0, 72.0f));
    const auto coarse = roll.diagnosticDrawnLength();
    roll.mouseUp(eventAt(20.0, 72.0f));
    roll.setDrawLengthDivision(128);
    roll.diagnosticRefresh();
    roll.mouseDown(eventAt(25.0, 74.0f));
    const auto fine = roll.diagnosticDrawnLength();
    roll.mouseUp(eventAt(25.0, 74.0f));
    const auto thirtyTwoFoldRange = std::abs(coarse - fine * 32.0) < 1.0e-9;

    const auto ok = listIsRight && startsAtASixtyFourth && strayIgnored
        && zeroIgnored && everyStepReachesTheDrag && thirtyTwoFoldRange;
    std::cout << "list_is_right=" << (listIsRight ? 1 : 0)
              << "|starts_at_a_64th=" << (startsAtASixtyFourth ? 1 : 0)
              << "|stray_value_ignored=" << (strayIgnored ? 1 : 0)
              << "|zero_ignored=" << (zeroIgnored ? 1 : 0)
              << "|every_step_reaches_the_drag=" << (everyStepReachesTheDrag ? 1 : 0)
              << "|coarsest_is_32x_the_finest=" << (thirtyTwoFoldRange ? 1 : 0)
              << "|seconds=" << measured.trim()
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNewTrackDraw(const juce::StringArray&, Session&)
{
    // A new project, a new track, and the draw tool.  This did nothing
    // at all: a track starts with no clips, every note-making path
    // needs one, and nothing in the interface made one.  No error said
    // so -- the click simply had no effect.
    //
    // Both branches are exercised, because a new track is mld5 until
    // it is switched over, and the UTAU one draws by press and release.
    I18n strings;

    // --- the click-to-create tool ---------------------------------
    ProjectModel plain;
    const auto plainTrack = plain.addTrack("plain", true);
    const auto startsWithNoClips = plain.snapshot().tracks.back().clips.empty();
    const auto startsWithNativeDefault = plain.snapshot().tracks.back().pitchAlgorithm
        == defaultPitchAlgorithm();

    PianoRollComponent plainRoll(plain, strings);
    plainRoll.setBounds(0, 0, 1400, 700);
    plainRoll.setPixelsPerSecond(200.0f);
    plainRoll.setFocusedTrack(plainTrack);
    plainRoll.setTool(PianoRollComponent::Tool::draw);
    plainRoll.setDrawAction(PianoRollComponent::DrawAction::notes);

    const auto eventOn = [](PianoRollComponent& roll, double seconds, float midi)
    {
        const juce::Point<float> where(
            58.0f + static_cast<float>(seconds) * 200.0f,
            roll.diagnosticYForMidi(midi));
        return juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &roll, &roll, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 1, false);
    };
    const auto notesOf = [](ProjectModel& project)
    {
        std::vector<NoteData> all;
        for (const auto& track : project.snapshot().tracks)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    all.push_back(note);
        return all;
    };

    plainRoll.mouseDown(eventOn(plainRoll, 1.0, 64.0f));
    plainRoll.mouseUp(eventOn(plainRoll, 1.0, 64.0f));
    const auto clickMadeANote = notesOf(plain).size() == 1;
    const auto clipAppeared = plain.snapshot().tracks.back().clips.size() == 1;
    // From the start of the timeline, so the bars before the first
    // note are not left unreachable.
    const auto clipStartsAtZero = clipAppeared
        && std::abs(plain.snapshot().tracks.back().clips.front().startSeconds) < 1.0e-9;

    // A second note well past the seed clip's end: a clip with no
    // recording behind it stretches, so this must not hit a wall.
    plainRoll.diagnosticRefresh();
    plainRoll.mouseDown(eventOn(plainRoll, 9.0, 67.0f));
    plainRoll.mouseUp(eventOn(plainRoll, 9.0, 67.0f));
    const auto grewToFit = notesOf(plain).size() == 2;

    // --- the UTAU press-drag-release tool -------------------------
    ProjectModel utau;
    const auto utauTrack = utau.addTrack("utau", true);
    utau.setTrackPitchAlgorithm(utauTrack, PitchAlgorithm::utau);

    PianoRollComponent utauRoll(utau, strings);
    utauRoll.setBounds(0, 0, 1400, 700);
    utauRoll.setPixelsPerSecond(200.0f);
    utauRoll.setFocusedTrack(utauTrack);
    utauRoll.setTool(PianoRollComponent::Tool::draw);
    utauRoll.setDrawAction(PianoRollComponent::DrawAction::notes);

    utauRoll.mouseDown(eventOn(utauRoll, 1.0, 64.0f));
    // The branch is chosen by the track, not by a focused clip -- a
    // new track has no clip to be focused, and gating on one sent the
    // first stroke down the click-to-create path instead.
    const auto utauDrawStarted = utauRoll.diagnosticDrawingNote();
    utauRoll.mouseDrag(eventOn(utauRoll, 1.5, 64.0f));
    utauRoll.mouseUp(eventOn(utauRoll, 1.5, 64.0f));
    const auto utauMadeANote = notesOf(utau).size() == 1;
    const auto utauClipAppeared = utau.snapshot().tracks.back().clips.size() == 1;

    // An audio track is not a place to draw, and never gets a clip
    // this way.
    ProjectModel audio;
    const auto audioTrack = audio.addTrack("audio", false);
    const auto audioRefused = audio.addClip(audioTrack, 0.0, 1.0).isEmpty();

    const auto ok = startsWithNoClips && startsWithNativeDefault && clickMadeANote
        && clipAppeared && clipStartsAtZero && grewToFit
        && utauDrawStarted && utauMadeANote && utauClipAppeared
        && audioRefused;
    std::cout << "starts_with_no_clips=" << (startsWithNoClips ? 1 : 0)
              << "|starts_with_native_default=" << (startsWithNativeDefault ? 1 : 0)
              << "|click_made_a_note=" << (clickMadeANote ? 1 : 0)
              << "|clip_appeared=" << (clipAppeared ? 1 : 0)
              << "|clip_starts_at_zero=" << (clipStartsAtZero ? 1 : 0)
              << "|clip_grew_to_fit=" << (grewToFit ? 1 : 0)
              << "|utau_draw_started=" << (utauDrawStarted ? 1 : 0)
              << "|utau_made_a_note=" << (utauMadeANote ? 1 : 0)
              << "|utau_clip_appeared=" << (utauClipAppeared ? 1 : 0)
              << "|audio_track_refused=" << (audioRefused ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandDrawDrag(const juce::StringArray&, Session&)
{
    // Drawing in the UTAU modes: press puts a start point down, the
    // drag sizes the note in sixty-fourths of a bar, and only letting
    // go makes it.  Pressing where something is already sounding puts
    // the start after it instead.
    //
    // Driven through the component's own mouse handlers, so the
    // snapping, the unit, the preview state and the model call are all
    // in the picture.
    I18n strings;
    ProjectModel project;
    // 120 bpm, 4/4: a bar is two seconds, so a unit is 1/32 second.
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-drag-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=drag\r\n"
                        "[#0000]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
                        "[#0001]\r\nLength=1920\r\nLyric=R\r\nNoteNum=60\r\n"
                        "[#0002]\r\nLength=960\r\nLyric=i\r\nNoteNum=62\r\n"
                        "[#TRACKEND]\r\n");
    juce::String ustError;
    juce::StringArray ustWarnings;
    const auto built = project.addUstFile(ust, ustError, ustWarnings);
    ust.deleteFile();
    if (!built)
    {
        std::cout << "built=0|error=" << ustError << std::endl;
        completeCommand(3);
        return;
    }
    const auto clipId = project.snapshot().tracks.front().clips.front().id;
    const auto notesNow = [&project]
    {
        return project.snapshot().tracks.front().clips.front().notes;
    };
    constexpr auto unit = 2.0 / 64.0;   // a sixty-fourth of a two-second bar

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(project.snapshot().tracks.front().id);
    roll.setFocusedClip(clipId);
    roll.setTool(PianoRollComponent::Tool::draw);
    roll.setDrawAction(PianoRollComponent::DrawAction::notes);

    const auto eventAt = [&roll](double seconds, float midi)
    {
        const juce::Point<float> where(
            58.0f + static_cast<float>(seconds) * 200.0f,
            roll.diagnosticYForMidi(midi));
        return juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &roll, &roll, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 1, false);
    };
    const auto press = [&](double seconds, float midi)
    { roll.mouseDown(eventAt(seconds, midi)); };
    const auto moveTo = [&](double seconds, float midi)
    { roll.mouseDrag(eventAt(seconds, midi)); };
    const auto release = [&](double seconds, float midi)
    { roll.mouseUp(eventAt(seconds, midi)); };
    const auto notePitched = [](const std::vector<NoteData>& notes, float midi)
    {
        for (const auto& note : notes)
            if (std::abs(note.midiNote - midi) < 0.01f) return note;
        return NoteData{};
    };
    const auto near = [](double left, double right)
    { return std::abs(left - right) < 1.0e-6; };

    const auto before = notesNow().size();

    // 1.  Press in the silence and let go without moving: one unit.
    press(1.5, 64.0f);
    const auto drawingStarted = roll.diagnosticDrawingNote();
    const auto nothingYet = notesNow().size() == before;
    const auto oneUnitWhilePressed = near(roll.diagnosticDrawnLength(), unit);
    release(1.5, 64.0f);
    const auto madeOne = notesNow().size() == before + 1;
    const auto shortest = notePitched(notesNow(), 64.0f);
    const auto pressAloneIsOneUnit = near(shortest.durationSeconds, unit);

    // 2.  Press and drag five and a half units past the start: the
    //     unit under the pointer counts, so six.
    //
    //     Measured from the start the press produced, not from where
    //     the press landed -- those differ, because the start snaps
    //     back to its grid cell, and reading the click position here
    //     instead was wrong the first time.
    press(1.7, 66.0f);
    const auto grew = roll.diagnosticDrawnStart() + 5.5 * unit;
    moveTo(grew, 66.0f);
    const auto sixWhilePressed = near(roll.diagnosticDrawnLength(), 6.0 * unit);
    release(grew, 66.0f);
    const auto dragged = notePitched(notesNow(), 66.0f);
    const auto dragSizesIt = near(dragged.durationSeconds, 6.0 * unit);

    // 3.  Press on the first note, which is sounding from 0 to 1: the
    //     start goes after it, not inside it.
    press(0.5, 67.0f);
    const auto startedAfterIt = near(roll.diagnosticDrawnStart(), 1.0);
    release(0.5, 67.0f);
    const auto afterIt = notePitched(notesNow(), 67.0f);
    const auto occupiedCellStartsAfter = near(afterIt.startSeconds, 1.0);

    // 4.  Drag far past the next note: the length stops where it
    //     begins.  The last note runs from 3 s, so a draw starting at
    //     2.5 s has half a second of room and no more.
    press(2.5, 69.0f);
    moveTo(9.0, 69.0f);
    release(9.0, 69.0f);
    const auto clamped = notePitched(notesNow(), 69.0f);
    const auto stopsAtTheNext = near(clamped.startSeconds + clamped.durationSeconds, 3.0);

    const auto after = notesNow();
    auto overlaps = 0;
    for (std::size_t a = 0; a < after.size(); ++a)
        for (std::size_t b = a + 1; b < after.size(); ++b)
        {
            const auto aEnd = after[a].startSeconds + after[a].durationSeconds;
            const auto bEnd = after[b].startSeconds + after[b].durationSeconds;
            if (after[a].startSeconds < bEnd - 1.0e-9
                && after[b].startSeconds < aEnd - 1.0e-9) ++overlaps;
        }
    const auto noOverlaps = overlaps == 0;

    // The two rules on their own, at their edges.
    using Span = ProjectModel::NoteSpan;
    const std::vector<Span> abutting { { 0.0, 1.0 }, { 1.0, 1.0 } };
    const auto throughARun = near(
        ProjectModel::firstFreeStartFrom(0.5, abutting), 2.0);
    const auto freeStaysPut = near(
        ProjectModel::firstFreeStartFrom(2.5, abutting), 2.5);
    const auto neverShorterThanAUnit = near(
        PianoRollComponent::drawnLengthFor(-5.0, 0.1, 10.0), 0.1);
    const auto roomWins = near(
        PianoRollComponent::drawnLengthFor(100.0, 0.1, 0.25), 0.25);

    const auto ok = drawingStarted && nothingYet && oneUnitWhilePressed
        && madeOne && pressAloneIsOneUnit && sixWhilePressed
        && dragSizesIt && startedAfterIt && occupiedCellStartsAfter
        && stopsAtTheNext && noOverlaps && throughARun && freeStaysPut
        && neverShorterThanAUnit && roomWins;
    std::cout << "drawing_started=" << (drawingStarted ? 1 : 0)
              << "|nothing_written_while_pressed=" << (nothingYet ? 1 : 0)
              << "|one_unit_while_pressed=" << (oneUnitWhilePressed ? 1 : 0)
              << "|release_makes_one=" << (madeOne ? 1 : 0)
              << "|press_alone_is_one_unit=" << (pressAloneIsOneUnit ? 1 : 0)
              << "|six_units_while_pressed=" << (sixWhilePressed ? 1 : 0)
              << "|drag_sizes_the_note=" << (dragSizesIt ? 1 : 0)
              << "|occupied_press_starts_after=" << (startedAfterIt ? 1 : 0)
              << "|and_the_note_lands_there=" << (occupiedCellStartsAfter ? 1 : 0)
              << "|stops_at_the_next=" << (stopsAtTheNext ? 1 : 0)
              << "|no_overlaps=" << (noOverlaps ? 1 : 0)
              << "|start_walks_a_run=" << (throughARun ? 1 : 0)
              << "|free_start_stays=" << (freeStaysPut ? 1 : 0)
              << "|never_shorter_than_a_unit=" << (neverShorterThanAUnit ? 1 : 0)
              << "|room_wins=" << (roomWins ? 1 : 0)
              << "|unit_seconds=" << unit
              << std::endl;
    for (const auto& note : after)
        std::cout << "  midi=" << note.midiNote
                  << " start=" << note.startSeconds
                  << " end=" << (note.startSeconds + note.durationSeconds)
                  << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandDrawOverlap(const juce::StringArray&, Session&)
{
    // All melodic modes share the pencil's press/release gesture.
    // Notes occupy [0, 1) and [3, 4); the hole lets us test both an
    // empty grid cell and a start moved to the next free position.
    I18n strings;
    ProjectModel project;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-draw-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=draw\r\n"
                        "[#0000]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
                        "[#0001]\r\nLength=1920\r\nLyric=R\r\nNoteNum=60\r\n"
                        "[#0002]\r\nLength=960\r\nLyric=i\r\nNoteNum=62\r\n"
                        "[#TRACKEND]\r\n");
    juce::String ustError;
    juce::StringArray ustWarnings;
    const auto built = project.addUstFile(ust, ustError, ustWarnings);
    ust.deleteFile();
    if (!built)
    {
        std::cout << "built=0|error=" << ustError << std::endl;
        completeCommand(3);
        return;
    }
    const auto clipId = project.snapshot().tracks.front().clips.front().id;
    project.setTrackPitchAlgorithm(project.snapshot().tracks.front().id,
                                   PitchAlgorithm::mld5);
    project.setGridDivision("1/16");
    const auto notesNow = [&project]
    {
        return project.snapshot().tracks.front().clips.front().notes;
    };
    const auto notesBefore = notesNow();

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(project.snapshot().tracks.front().id);
    roll.setFocusedClip(clipId);
    roll.setTool(PianoRollComponent::Tool::draw);
    roll.setDrawAction(PianoRollComponent::DrawAction::notes);

    roll.setDrawLengthDivision(64);
    const auto clickAt = [&roll](double seconds, float midi)
    {
        const juce::Point<float> where(
            58.0f + static_cast<float>(seconds) * 200.0f,
            roll.diagnosticYForMidi(midi));
        const juce::MouseEvent event(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &roll, &roll, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 1, false);
        roll.mouseDown(event);
        roll.mouseUp(event);
    };
    const auto overlapsIn = [](const std::vector<NoteData>& notes)
    {
        auto count = 0;
        for (std::size_t a = 0; a < notes.size(); ++a)
            for (std::size_t b = a + 1; b < notes.size(); ++b)
            {
                const auto aEnd = notes[a].startSeconds + notes[a].durationSeconds;
                const auto bEnd = notes[b].startSeconds + notes[b].durationSeconds;
                if (notes[a].startSeconds < bEnd - 1.0e-9
                    && notes[b].startSeconds < aEnd - 1.0e-9) ++count;
            }
        return count;
    };
    // Look up by pitch so an incorrect placement cannot pass by index.
    const auto notePitched = [](const std::vector<NoteData>& notes, float midi)
    {
        for (const auto& note : notes)
            if (std::abs(note.midiNote - midi) < 0.01f) return note;
        return NoteData{};
    };
    // The hole is where it should be, or nothing below means anything.
    const auto fixtureReaches = notesBefore.size() == 2
        && std::abs(notesBefore[0].startSeconds) < 1.0e-6
        && std::abs(notesBefore[0].durationSeconds - 1.0) < 1.0e-6
        && std::abs(notesBefore[1].startSeconds - 3.0) < 1.0e-6;

    // At 120 BPM each 1/16 cell is 0.125 s. Both clicks are near the
    // right side of the cell; the default click length is only 1/64 bar.
    clickAt(1.49, 64.0f);
    const auto firstMadeOne = notesNow().size() == 3;
    clickAt(1.6, 69.0f);
    const auto madeTwo = notesNow().size() == 4;
    const auto first = notePitched(notesNow(), 64.0f);
    const auto second = notePitched(notesNow(), 69.0f);
    const auto snappedDown = std::abs(first.startSeconds - 1.375) < 1.0e-9
        && std::abs(second.startSeconds - 1.5) < 1.0e-9;
    const auto hitTheRightRows = first.id.isNotEmpty() && second.id.isNotEmpty()
        && std::abs(first.durationSeconds - 0.03125) < 1.0e-9
        && std::abs(second.durationSeconds - 0.03125) < 1.0e-9;

    // The clicked row is empty but an existing note occupies this time.
    // Its end is the earliest free start for the new note.
    clickAt(0.5, 67.0f);
    const auto nextFree = notePitched(notesNow(), 67.0f);
    const auto followsExisting = notesNow().size() == 5 && nextFree.id.isNotEmpty()
        && std::abs(nextFree.startSeconds - 1.0) < 1.0e-9;

    clickAt(1.49, 71.0f);
    const auto repeated = notePitched(notesNow(), 71.0f);
    const auto followsFirstClick = notesNow().size() == 6 && repeated.id.isNotEmpty()
        && std::abs(repeated.startSeconds - (first.startSeconds + first.durationSeconds)) < 1.0e-9;

    const auto after = notesNow();
    const auto noOverlaps = overlapsIn(after) == 0;

    // And the rule itself, at its edges.
    using Span = ProjectModel::NoteSpan;
    const std::vector<Span> one { { 1.0, 1.0 } };
    const auto beforeIt = ProjectModel::plannedNoteFor(0.5, 1.0, 4.0, one);
    const auto stopsAtTheNext = beforeIt.create
        && std::abs(beforeIt.durationSeconds - 0.5) < 1.0e-9;
    const auto onIt = ProjectModel::plannedNoteFor(1.0, 0.5, 4.0, one);
    const auto startTakenRefused = !onIt.create;
    const auto justAfter = ProjectModel::plannedNoteFor(2.0, 0.5, 4.0, one);
    const auto abuttingAllowed = justAfter.create;
    const auto pastEnd = ProjectModel::plannedNoteFor(4.0, 0.5, 4.0, {});
    const auto pastEndRefused = !pastEnd.create;
    // A hole too small to fill without the model widening it back to
    // its own floor, which would put the overlap straight back.
    const std::vector<Span> tight { { 0.005, 1.0 } };
    const auto sliver = ProjectModel::plannedNoteFor(0.0, 0.5, 4.0, tight);
    const auto sliverRefused = !sliver.create;

    const auto ok = fixtureReaches && followsExisting
        && firstMadeOne && madeTwo
        && snappedDown && hitTheRightRows && followsFirstClick
        && noOverlaps && stopsAtTheNext && startTakenRefused
        && abuttingAllowed && pastEndRefused && sliverRefused;
    std::cout << "fixture_reaches=" << (fixtureReaches ? 1 : 0)
              << "|occupied_start_finds_next_free=" << (followsExisting ? 1 : 0)
              << "|first_click_makes_one=" << (firstMadeOne ? 1 : 0)
              << "|two_clicks_two_notes=" << (madeTwo ? 1 : 0)
              << "|start_snaps_down_to_cell=" << (snappedDown ? 1 : 0)
              << "|hit_the_right_rows=" << (hitTheRightRows ? 1 : 0)
              << "|repeat_abuts_first_click=" << (followsFirstClick ? 1 : 0)
              << "|no_overlaps=" << (noOverlaps ? 1 : 0)
              << "|stops_at_the_next=" << (stopsAtTheNext ? 1 : 0)
              << "|taken_start_refused=" << (startTakenRefused ? 1 : 0)
              << "|abutting_allowed=" << (abuttingAllowed ? 1 : 0)
              << "|past_clip_end_refused=" << (pastEndRefused ? 1 : 0)
              << "|sliver_refused=" << (sliverRefused ? 1 : 0)
              << "|notes=" << after.size()
              << std::endl;
    for (const auto& note : after)
        std::cout << "  midi=" << note.midiNote
                  << " start=" << note.startSeconds
                  << " end=" << (note.startSeconds + note.durationSeconds)
                  << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandBatchLyrics(const juce::StringArray&, Session&)
{
    // "a ba ca da" fills four notes in the order they are sung.  Two
    // things about that are easy to get wrong: what counts as a space
    // -- an input method set to Chinese types U+3000, not U+0020, so
    // reading only the ASCII one puts the whole line on the first
    // note -- and whether the whole line undoes in one step, since to
    // the person typing it that was one action.
    const auto split = [](const char* utf8)
    {
        return PianoRollComponent::splitBatchLyrics(
            juce::String::fromUTF8(utf8));
    };
    const auto plain = split("a ba ca da");
    const auto splitsOnSpaces = plain.size() == 4 && plain[0] == "a"
        && plain[1] == "ba" && plain[2] == "ca" && plain[3] == "da";
    // Runs of spaces, and space at either end, are not empty lyrics.
    const auto messy = split("  a   ba  ");
    const auto ignoresRuns = messy.size() == 2 && messy[0] == "a"
        && messy[1] == "ba";
    // The full-width space.
    // The character itself rather than its bytes: \x in C++ eats every
    // hex digit after it, so "\x80ba" is one number, not a byte and a b.
    const auto wide = split("a　ba　ca");
    const auto splitsFullWidth = wide.size() == 3 && wide[0] == "a"
        && wide[1] == "ba" && wide[2] == "ca";
    // Newlines and tabs separate too, so a line pasted from a lyric
    // sheet does not arrive as one word.
    const auto pasted = split("a\nba\tca");
    const auto splitsPasted = pasted.size() == 3;
    const auto nothing = split("   ").isEmpty();

    // And the model side: four notes, filled in order, in one step.
    I18n strings;
    ProjectModel project;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-lyrics-" + juce::Uuid().toDashedString() + ".ust");
    juce::String body = "[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=lyrics\r\n";
    for (int index = 0; index < 4; ++index)
        body += "[#000" + juce::String(index) + "]\r\nLength=480\r\n"
                "Lyric=zz\r\nNoteNum=60\r\n";
    body += "[#TRACKEND]\r\n";
    ust.replaceWithText(body);
    juce::String ustError;
    juce::StringArray ustWarnings;
    const auto built = project.addUstFile(ust, ustError, ustWarnings);
    ust.deleteFile();
    if (!built)
    {
        std::cout << "built=0|error=" << ustError << std::endl;
        completeCommand(3);
        return;
    }
    const auto notesOf = [&project]
    {
        return project.snapshot().tracks.front().clips.front().notes;
    };
    const auto before = notesOf();
    std::vector<std::pair<juce::String, juce::String>> labels;
    for (int index = 0; index < 4; ++index)
        labels.emplace_back(before[static_cast<std::size_t>(index)].id,
                            plain[index]);
    project.setNoteLabels(labels);

    const auto after = notesOf();
    auto inOrder = after.size() == 4;
    for (std::size_t index = 0; index < after.size() && inOrder; ++index)
        if (after[index].label != plain[static_cast<int>(index)]) inOrder = false;

    // One Ctrl+Z takes the whole line back, not one syllable.
    project.undo();
    const auto undone = notesOf();
    auto oneStep = undone.size() == 4;
    for (const auto& note : undone)
        if (note.label != "zz") oneStep = false;

    const auto ok = splitsOnSpaces && ignoresRuns && splitsFullWidth
        && splitsPasted && nothing && inOrder && oneStep;
    std::cout << "splits_on_spaces=" << (splitsOnSpaces ? 1 : 0)
              << "|runs_and_edges_ignored=" << (ignoresRuns ? 1 : 0)
              << "|full_width_space_splits=" << (splitsFullWidth ? 1 : 0)
              << "|newline_and_tab_split=" << (splitsPasted ? 1 : 0)
              << "|blank_gives_nothing=" << (nothing ? 1 : 0)
              << "|fills_notes_in_order=" << (inOrder ? 1 : 0)
              << "|undoes_in_one_step=" << (oneStep ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandHanziPinyin(const juce::StringArray&, Session&)
{
    // Edit > 汉字转拼音: every Chinese character in a UTAU track's
    // lyrics to the pinyin its voicebank's aliases are spelt in, the
    // rest of each lyric as it was, in one undoable step, and only
    // where the track is UTAU.
    []
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        const auto utf8 = [](const char* text) { return juce::String::fromUTF8(text); };

        // ---- the conversion itself
        const std::vector<std::pair<const char*, const char*>> cases {
            { "你", "ni" }, { "好", "hao" }, { "的", "de" },
            // u umlaut as the voicebanks spell it; after j q x y it is u
            { "绿", "lv" }, { "女", "nv" }, { "略", "lve" },
            { "去", "qu" }, { "雪", "xue" }, { "鱼", "yu" },
            // a traditional character reads as its simplified form
            { "愛", "ai" }, { "說", "shuo" },
            // everything that is not a Chinese character stays
            { "- 你", "- ni" }, { "你 R", "ni R" }, { "_爱", "_ai" },
            { "a", "a" }, { "R", "R" }, { "", "" }, { "ka3", "ka3" },
            { "你好", "nihao" }, { "〇", "ling" }, { "。", "。" },
        };
        auto wrong = 0;
        juce::String firstWrong;
        for (const auto& [lyric, pinyin] : cases)
            if (lyricInPinyin(utf8(lyric)) != utf8(pinyin))
            {
                if (wrong++ == 0)
                    firstWrong = utf8(lyric) + "->" + lyricInPinyin(utf8(lyric));
            }
        report.add("cases=" + juce::String(static_cast<int>(cases.size()))
                   + ",wrong=" + juce::String(wrong)
                   + (firstWrong.isNotEmpty() ? ",first=" + firstWrong : juce::String()));
        expect("each_lyric_as_its_voicebank_spells_it", wrong == 0);

        // ---- on a project: the UTAU track only, in one step
        ProjectData data;
        const auto track = [&utf8](const char* id, PitchAlgorithm algorithm,
                                   std::initializer_list<const char*> lyrics)
        {
            TrackData made;
            made.id = id;
            made.name = id;
            made.compose = true;
            made.pitchAlgorithm = algorithm;
            ClipData clip;
            clip.id = juce::String(id) + "-clip";
            clip.durationSeconds = 8.0;
            auto at = 0.5;
            for (const auto* lyric : lyrics)
            {
                NoteData note;
                note.id = juce::String(id) + "-" + juce::String(static_cast<int>(clip.notes.size()));
                note.label = utf8(lyric);
                note.startSeconds = at;
                note.durationSeconds = 0.4;
                note.midiNote = 60.0f;
                note.sourceMidiCenter = 60.0f;
                note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
                note.contour.push_back({ 0.4, 0.0f, 0.0f, true });
                clip.notes.push_back(std::move(note));
                at += 0.5;
            }
            made.clips.push_back(std::move(clip));
            return made;
        };
        data.tracks.push_back(track("utau", PitchAlgorithm::utau,
                                    { "你", "- 爱", "a", "绿 R", "好" }));
        data.tracks.push_back(track("plain", PitchAlgorithm::mld5, { "你", "好" }));
        const auto labelsOf = [](const ProjectData& project, const char* trackId)
        {
            juce::StringArray labels;
            for (const auto& each : project.tracks)
                if (each.id == trackId)
                    for (const auto& clip : each.clips)
                        for (const auto& note : clip.notes) labels.add(note.label);
            return labels.joinIntoString("/");
        };
        {
            auto model = std::make_unique<ProjectModel>();
            model->replace(data);
            const auto changed = model->convertTrackLyricsToPinyin("utau");
            const auto untouched = model->convertTrackLyricsToPinyin("plain");
            const auto after = model->snapshot();
            report.add("utau=" + labelsOf(after, "utau") + ",plain=" + labelsOf(after, "plain")
                       + ",changed=" + juce::String(changed));
            expect("the_utau_track_is_converted",
                   labelsOf(after, "utau") == "ni/- ai/a/lv R/hao" && changed == 4);
            expect("native_track_converts_too",
                   untouched == 2 && labelsOf(after, "plain") == "ni/hao");
            model->undo();
            expect("native_conversion_undo_is_separate",
                   labelsOf(model->snapshot(), "plain") == utf8("你/好")
                   && labelsOf(model->snapshot(), "utau") == "ni/- ai/a/lv R/hao");
            model->undo();
            const auto undone = model->snapshot();
            expect("one_undo_puts_every_lyric_back",
                   labelsOf(undone, "utau") == utf8("你/- 爱/a/绿 R/好"));
        }

        // ---- in the window: offered on a UTAU track, and only there
        {
            auto window = std::make_unique<MainComponent>();
            window->setBounds(0, 0, 1280, 760);
            window->diagnosticProject().replace(data);
            window->diagnosticSelectTrack("utau");
            const auto onUtau = window->diagnosticEditMenuItemEnabled(
                MainComponent::hanziToPinyinMenuItem);
            window->diagnosticChooseMenuItem(MainComponent::hanziToPinyinMenuItem);
            const auto chosen = window->diagnosticProject().snapshot();
            window->diagnosticSelectTrack("plain");
            const auto onPlain = window->diagnosticEditMenuItemEnabled(
                MainComponent::hanziToPinyinMenuItem);
            window->diagnosticChooseMenuItem(MainComponent::hanziToPinyinMenuItem);
            const auto plainAfter = window->diagnosticProject().snapshot();
            report.add(juce::String("menu_on_utau=") + (onUtau ? (*onUtau ? "on" : "off") : "absent")
                       + ",on_plain=" + (onPlain ? (*onPlain ? "on" : "off") : "absent"));
            expect("the_edit_menu_offers_it_on_a_utau_track",
                   onUtau.has_value() && *onUtau
                   && labelsOf(chosen, "utau") == "ni/- ai/a/lv R/hao");
            expect("native_menu_converts_lyrics",
                   onPlain.has_value() && *onPlain
                   && labelsOf(plainAfter, "plain") == "ni/hao");
        }

        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandPasteNotes(const juce::StringArray& arguments, Session&)
{
    // Three things, measured in this order because each one changes
    // the clip for the next: where a paste decides to go, what a paste
    // onto its own track does to what it lands on, and what a paste
    // carried to another track replaces.
    I18n pasteStrings;
    ProjectModel pasteProject;
    juce::String pasteError;
    if (!pasteProject.load(juce::File(arguments[1].unquoted()), pasteError))
    {
        std::cout << "loaded=0|error=" << pasteError << std::endl;
        completeCommand(3);
        return;
    }
    // By value, every time: the snapshot comes back by value and
    // front() is a call, so anything reaching through it into the
    // temporary is dangling before it can be read.
    const auto firstClip = [&pasteProject]
    {
        return pasteProject.snapshot().tracks.front().clips.front();
    };
    const auto clip = firstClip();
    const auto clipId = clip.id;
    const auto clipStart = clip.startSeconds;
    const auto layout = [&firstClip]
    {
        std::vector<std::pair<juce::String, double>> times;
        const auto now = firstClip();
        for (const auto& note : now.notes)
            times.emplace_back(note.id, note.startSeconds);
        return times;
    };
    const auto startOf = [&](const juce::String& id)
    {
        const auto now = firstClip();
        for (const auto& note : now.notes)
            if (note.id == id) return clipStart + note.startSeconds;
        return -1.0;
    };
    // Two notes, half a second each, held relative to the first.
    const auto phraseLength = 1.0;
    std::vector<NoteData> phrase;
    for (int index = 0; index < 2; ++index)
    {
        NoteData note;
        note.startSeconds = index * 0.5;
        note.durationSeconds = 0.5;
        note.midiNote = 70.0f + index;
        note.label = "pasted";
        phrase.push_back(note);
    }

    // 1. Where it goes when nothing says otherwise.
    constexpr auto playhead = 7.25;
    constexpr auto origin = 3.5;
    constexpr auto selected = 9.0;
    const auto across = MainComponent::pasteTargetSeconds(
        false, playhead, origin, selected, std::nullopt, std::nullopt);
    const auto within = MainComponent::pasteTargetSeconds(
        true, playhead, origin, selected, std::nullopt, std::nullopt);
    const auto withinBare = MainComponent::pasteTargetSeconds(
        true, playhead, origin, std::nullopt, std::nullopt, std::nullopt);
    const auto askedWithin = MainComponent::pasteTargetSeconds(
        true, playhead, origin, selected, 1.25, std::nullopt);
    const auto negative = MainComponent::pasteTargetSeconds(
        false, playhead, -4.0, std::nullopt, std::nullopt, std::nullopt);
    const auto ruleHolds = std::abs(across - origin) < 1.0e-9
        && std::abs(within - selected) < 1.0e-9
        && std::abs(withinBare - playhead) < 1.0e-9
        && std::abs(askedWithin - 1.25) < 1.0e-9
        && negative == 0.0;

    // 1b. The pointer wins over the selection and the playhead, on
    //     either track.  It has to: after a copy the selection is the
    //     notes that were copied, so pasting at the selection put the
    //     copy exactly on top of its own original -- and where notes
    //     are placed rather than pushed along, that looked like the
    //     paste had done nothing at all.
    constexpr auto pointer = 5.75;
    const auto pointedWithin = MainComponent::pasteTargetSeconds(
        true, playhead, origin, selected, std::nullopt, pointer);
    const auto pointedAcross = MainComponent::pasteTargetSeconds(
        false, playhead, origin, selected, std::nullopt, pointer);
    // An explicit request still outranks it, which is what Shift does.
    const auto askedBeatsPointer = MainComponent::pasteTargetSeconds(
        true, playhead, origin, selected, 1.25, pointer);
    const auto pointerRuleHolds =
        std::abs(pointedWithin - pointer) < 1.0e-9
        && std::abs(pointedAcross - pointer) < 1.0e-9
        && std::abs(askedBeatsPointer - 1.25) < 1.0e-9;

    // 2. Onto its own track: in, not over.  Notes are half a second
    // each from zero, so this lands on the one at 1.5.
    const auto beforeRipple = layout();
    const auto landOn = clipStart + 1.5;
    juce::String landedOn, neighbour;
    for (const auto& entry : beforeRipple)
    {
        const auto at = clipStart + entry.second;
        if (std::abs(at - landOn) < 1.0e-9) landedOn = entry.first;
        if (std::abs(at - (landOn - 0.5)) < 1.0e-9) neighbour = entry.first;
    }
    const auto neighbourStart = startOf(neighbour);
    const auto rippled = pasteProject.insertNotes(clipId, phrase, landOn);
    const auto afterRipple = layout();
    const auto pushedAlong = landedOn.isNotEmpty()
        && std::abs(startOf(landedOn) - (landOn + phraseLength)) < 1.0e-9;
    const auto neighbourStayed = neighbour.isNotEmpty()
        && std::abs(startOf(neighbour) - neighbourStart) < 1.0e-9;
    const auto wentInFront = rippled.size() == 2
        && std::abs(startOf(rippled.front()) - landOn) < 1.0e-9;
    const auto grew = afterRipple.size() == beforeRipple.size() + 2;

    // 3. Carried to another track: over, not in.  A stretch that ends
    // exactly where one note begins and begins exactly where another
    // ends, so finding two rather than four says touching is not
    // overlapping.
    const auto beforeOverwrite = layout();
    const auto from = clipStart + 12.0;
    const auto to = from + phraseLength;
    const auto hit = pasteProject.notesOverlapping(clipId, from, to);
    auto hitTheRightTwo = hit.size() == 2;
    for (const auto& id : hit)
    {
        const auto at = startOf(id);
        hitTheRightTwo = hitTheRightTwo
            && (std::abs(at - from) < 1.0e-9
                || std::abs(at - (from + 0.5)) < 1.0e-9);
    }
    pasteProject.removeNotes(hit);
    const auto inserted = pasteProject.insertNotes(clipId, phrase, from);
    const auto after = layout();
    const auto insertedTwo = inserted.size() == 2;
    const auto landedRight = insertedTwo
        && std::abs(startOf(inserted.front()) - from) < 1.0e-9
        && std::abs(startOf(inserted.back()) - (from + 0.5)) < 1.0e-9;
    // Two out, two in, and everything not replaced still where it was.
    auto untouched = after.size() == beforeOverwrite.size();
    for (const auto& entry : beforeOverwrite)
    {
        if (std::find(hit.begin(), hit.end(), entry.first) != hit.end())
            continue;
        const auto still = std::find_if(after.begin(), after.end(),
            [&entry](const auto& candidate)
            {
                return candidate.first == entry.first;
            });
        untouched = untouched && still != after.end()
            && std::abs(still->second - entry.second) < 1.0e-9;
    }

    std::cout << "across_tracks=" << juce::String(across, 3)
              << "|within_track=" << juce::String(within, 3)
              << "|within_bare=" << juce::String(withinBare, 3)
              << "|paste_target_rule=" << (ruleHolds ? 1 : 0)
              << "|pointer_wins_over_selection=" << (pointerRuleHolds ? 1 : 0)
              << "|pushed_along=" << (pushedAlong ? 1 : 0)
              << "|neighbour_stayed=" << (neighbourStayed ? 1 : 0)
              << "|went_in_front=" << (wentInFront ? 1 : 0)
              << "|piece_grew=" << (grew ? 1 : 0)
              << "|overlapping=" << hit.size()
              << "|notes_before=" << beforeOverwrite.size()
              << "|notes_after=" << after.size()
              << "|found_what_it_lands_on=" << (hitTheRightTwo ? 1 : 0)
              << "|pasted_both=" << (insertedTwo ? 1 : 0)
              << "|landed_where_asked=" << (landedRight ? 1 : 0)
              << "|rest_unmoved=" << (untouched ? 1 : 0) << std::endl;
    completeCommand(
        ruleHolds && pointerRuleHolds && pushedAlong && neighbourStayed && wentInFront && grew
            && hitTheRightTwo && insertedTwo && landedRight && untouched
            && beforeRipple.size() > 30 ? 0 : 4);
}

std::span<const Command> noteCommands()
{
    static constexpr Command cases[] {
        { "--smoke-dialog-enter", 0, commandDialogEnter },
        { "--smoke-keyboard-labels", 1, commandKeyboardLabels },
        { "--smoke-lyric-envelope", 3, commandLyricEnvelope },
        { "--smoke-lyric-timing", 4, commandLyricTiming },
        { "--smoke-paste-at-pointer", 0, commandPasteAtPointer },
        { "--smoke-note-menu-split", 0, commandNoteMenuSplit },
        { "--smoke-lyric-gate", 0, commandLyricGate },
        { "--smoke-lyric-tab", 0, commandLyricTab },
        { "--smoke-syllable-cuts", 0, commandSyllableCuts },
        { "--smoke-single-syllable", 0, commandSingleSyllable },
        { "--smoke-draw-unit", 0, commandDrawUnit },
        { "--smoke-new-track-draw", 0, commandNewTrackDraw },
        { "--smoke-draw-drag", 0, commandDrawDrag },
        { "--smoke-draw-overlap", 0, commandDrawOverlap },
        { "--smoke-batch-lyrics", 0, commandBatchLyrics },
        { "--smoke-hanzi-pinyin", 0, commandHanziPinyin },
        { "--smoke-paste-notes", 1, commandPasteNotes },
    };
    return cases;
}
}
