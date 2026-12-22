#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../Pinyin.h"
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"
#include "../TimelineComponent.h"
#include "../Theme.h"
#include "../TrackListComponent.h"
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
static void commandNoteAcrossTracks(const juce::StringArray&, Session&)
{
    // Copy a note, switch to another track, point at a spot in the
    // roll, paste.  Every piece of that chain, since the failure was
    // at the end of it: a track made a moment ago has no clip, every
    // note-making path needs one, and the paste returned silently.
    I18n strings;
    juce::String error;
    juce::StringArray warnings;
    const auto phraseFile = []
    {
        const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-na-" + juce::Uuid().toDashedString() + ".ust");
        ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                            "Tempo=120.00\r\nTracks=1\r\nProjectName=n\r\n"
                            "[#0000]\r\nLength=480\r\nLyric=a\r\nNoteNum=60\r\n"
                            "[#0001]\r\nLength=480\r\nLyric=i\r\nNoteNum=62\r\n"
                            "[#TRACKEND]\r\n");
        return ust;
    };

    // Two tracks that both carry material.
    ProjectModel two;
    const auto firstUst = phraseFile();
    two.addUstFile(firstUst, error, warnings);
    firstUst.deleteFile();
    const auto secondUst = phraseFile();
    two.addUstFile(secondUst, error, warnings);
    secondUst.deleteFile();
    const auto twoData = two.snapshot();
    const auto fixtureReaches = twoData.tracks.size() == 2
        && !twoData.tracks[0].clips.empty() && !twoData.tracks[1].clips.empty();
    const auto trackB = fixtureReaches ? twoData.tracks[1].id : juce::String{};

    // Copied from track A, so sameTrack is false: the pointer decides
    // where it goes, on either track.
    const auto pointed = MainComponent::pasteTargetSeconds(
        false, 0.0, 0.0, std::nullopt, std::nullopt, 0.7);
    const auto followsThePointer = std::abs(pointed - 0.7) < 1.0e-9;
    const auto clipUnderIt =
        MainComponent::pasteTargetClipIn(twoData, trackB, 0.7);
    const auto findsTheClip = clipUnderIt.isNotEmpty();
    // Past the end of that track's material it still finds the clip to
    // grow, rather than giving up.
    const auto clipBeyond =
        MainComponent::pasteTargetClipIn(twoData, trackB, 3.0);
    const auto findsItBeyond = clipBeyond.isNotEmpty();

    // And the notes actually land on the other track.
    //
    // Two cases, because a paste onto a UTAU track goes in rather than
    // over: in free space it lands exactly where the pointer said, and
    // where it would land inside a note it enters at that note's
    // start and pushes it along.  Asserting the pointer position in
    // both was wrong -- the fixture's track is solid from 0 to 1, so
    // 0.7 correctly came out at 0.5.
    const auto startOfInserted = [](ProjectModel& model,
                                    const juce::String& trackId,
                                    const juce::String& noteId)
    {
        for (const auto& track : model.snapshot().tracks)
            if (track.id == trackId)
                for (const auto& clip : track.clips)
                    for (const auto& note : clip.notes)
                        if (note.id == noteId) return note.startSeconds;
        return -1.0;
    };
    auto landed = false;
    auto goesInNotOver = false;
    juce::String landingDetail;
    if (findsTheClip)
    {
        auto phrase = twoData.tracks[0].clips.front().notes;
        for (auto& note : phrase) note.startSeconds = 0.0;

        // Free space past the end of that track's material.
        const auto free = two.insertNotes(clipUnderIt, { phrase.front() }, 1.5);
        const auto freeStart = free.size() == 1
            ? startOfInserted(two, trackB, free.front()) : -1.0;
        landed = free.size() == 1 && std::abs(freeStart - 1.5) < 1.0e-6;

        // Inside the note running from 0.5: it goes in there.
        const auto inside = two.insertNotes(clipUnderIt, { phrase.front() }, 0.7);
        const auto insideStart = inside.size() == 1
            ? startOfInserted(two, trackB, inside.front()) : -1.0;
        goesInNotOver = inside.size() == 1
            && std::abs(insideStart - 0.5) < 1.0e-6;
        landingDetail = "free=" + juce::String(freeStart, 4)
            + " inside=" + juce::String(insideStart, 4);
    }

    // The track made a moment ago: no clip, and before the fix the
    // paste stopped here without a word.
    ProjectModel fresh;
    const auto freshUst = phraseFile();
    fresh.addUstFile(freshUst, error, warnings);
    freshUst.deleteFile();
    const auto freshTrack = fresh.addTrack("empty", true);
    const auto freshData = fresh.snapshot();
    const auto nothingToFind =
        MainComponent::pasteTargetClipIn(freshData, freshTrack, 1.0).isEmpty();
    // What the window decides about it, asked of the window's own rule.
    const auto plan = MainComponent::pasteClipPlanFor(freshData, freshTrack, 1.0);
    const auto planSaysMakeOne = plan.clipId.isEmpty() && plan.makeOne
        && plan.seedSeconds > 0.05
        && std::abs(plan.startSeconds) < 1.0e-9;
    const auto madeClip = plan.makeOne
        ? fresh.addClip(freshTrack, plan.startSeconds, plan.seedSeconds)
        : juce::String{};
    auto landedOnTheFreshTrack = false;
    if (madeClip.isNotEmpty())
    {
        auto phrase = freshData.tracks[0].clips.front().notes;
        for (auto& note : phrase) note.startSeconds = 0.0;
        landedOnTheFreshTrack =
            fresh.insertNotes(madeClip, { phrase.front() }, 1.0).size() == 1;
    }
    const auto clipStartsAtZero = madeClip.isNotEmpty()
        && [&]
        {
            for (const auto& track : fresh.snapshot().tracks)
                if (track.id == freshTrack && !track.clips.empty())
                    return std::abs(track.clips.front().startSeconds) < 1.0e-9;
            return false;
        }();

    // An audio track has nothing to sing notes through, so no clip is
    // made there and the window says so instead of going quiet.
    ProjectModel audio;
    const auto audioTrack = audio.addTrack("audio", false);
    const auto audioPlan = MainComponent::pasteClipPlanFor(
        audio.snapshot(), audioTrack, 1.0);
    const auto audioRefused = audioPlan.clipId.isEmpty() && !audioPlan.makeOne
        && audio.addClip(audioTrack, 0.0, 1.0).isEmpty();

    const auto ok = fixtureReaches && followsThePointer && findsTheClip
        && findsItBeyond && landed && goesInNotOver && nothingToFind
        && planSaysMakeOne && landedOnTheFreshTrack && clipStartsAtZero
        && audioRefused;
    std::cout << "fixture_reaches=" << (fixtureReaches ? 1 : 0)
              << "|follows_the_pointer=" << (followsThePointer ? 1 : 0)
              << "|finds_the_clip_there=" << (findsTheClip ? 1 : 0)
              << "|finds_it_past_the_end=" << (findsItBeyond ? 1 : 0)
              << "|notes_land_on_the_other_track=" << (landed ? 1 : 0)
              << "|goes_in_not_over=" << (goesInNotOver ? 1 : 0)
              << "|fresh_track_has_no_clip=" << (nothingToFind ? 1 : 0)
              << "|plan_says_make_one=" << (planSaysMakeOne ? 1 : 0)
              << "|paste_makes_one=" << (landedOnTheFreshTrack ? 1 : 0)
              << "|and_it_starts_at_zero=" << (clipStartsAtZero ? 1 : 0)
              << "|where=" << landingDetail
              << "|audio_track_refused=" << (audioRefused ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandClipAcrossTracks(const juce::StringArray&, Session&)
{
    // Copying a piece of material onto another track.  The model could
    // always do it; what was missing was any way to say which track.
    // Clicking an empty lane reports "no clip" and does not name the
    // lane, so a paste could only ever go to the track already in
    // hand -- and copying sets that to the track the material came
    // from, so it landed back beside the original.
    I18n strings;

    // The rule.  The pointer names a track and a moment; without it,
    // the track in hand and the playhead, and not before the original.
    using Target = MainComponent::ClipPasteTarget;
    const auto pointed = MainComponent::clipPasteTargetFor(
        "track-b", 4.5, "track-a", 0.0, 1.0, 2.0);
    const auto followsThePointer = pointed.trackId == "track-b"
        && std::abs(pointed.seconds - 4.5) < 1.0e-9;
    // Half a pointer is not a pointer: a lane with no moment falls
    // back, or a paste would land at zero on the right track.
    const auto halfPointer = MainComponent::clipPasteTargetFor(
        "track-b", std::nullopt, "track-a", 9.0, 1.0, 2.0);
    const auto needsBoth = halfPointer.trackId == "track-a"
        && std::abs(halfPointer.seconds - 9.0) < 1.0e-9;
    // No pointer, playhead past the original: it goes to the playhead.
    const auto ahead = MainComponent::clipPasteTargetFor(
        {}, std::nullopt, "track-a", 9.0, 1.0, 2.0);
    const auto usesThePlayhead = ahead.trackId == "track-a"
        && std::abs(ahead.seconds - 9.0) < 1.0e-9;
    // No pointer, playhead not past it: right after the original, so
    // repeated pastes lay copies end to end.
    const auto behind = MainComponent::clipPasteTargetFor(
        {}, std::nullopt, "track-a", 0.5, 1.0, 2.0);
    const auto stacksEndToEnd = std::abs(behind.seconds - 3.0) < 1.0e-9;

    // The timeline has to report the lane, or the rule has nothing to
    // act on.  Its lanes are stacked below the ruler, one row each.
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-across-" + juce::Uuid().toDashedString());
    folder.createDirectory();
    const auto wav = folder.getChildFile("tone.wav");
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

    ProjectModel project;
    const auto sourceClip = project.addAudioFile(wav, 1.0, 0.0, {});
    const auto sourceTrack = project.snapshot().tracks.front().id;
    const auto melodic = project.addTrack("melodic", true);
    const auto material = project.addTrack("material", false, true);

    TimelineComponent timeline(project);
    timeline.setBounds(0, 0, 1200, 400);
    timeline.setPixelsPerSecond(100.0f);
    timeline.diagnosticRefresh();
    const auto quietAtFirst = !timeline.pointerAnchor().has_value();
    const auto moveTo = [&timeline](int y, double seconds)
    {
        const juce::Point<float> where(
            static_cast<float>(seconds * 100.0), static_cast<float>(y));
        timeline.mouseMove(juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &timeline, &timeline, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 1, false));
    };
    // Each lane names a different track, or the pointer could not
    // distinguish them.
    std::vector<juce::String> lanes;
    for (int lane = 0; lane < 3; ++lane)
    {
        moveTo(timeline.diagnosticRulerHeight()
                   + lane * timeline.diagnosticRowHeight() + 4, 3.0);
        const auto anchor = timeline.pointerAnchor();
        lanes.push_back(anchor ? anchor->trackId : juce::String{});
    }
    const auto lanesNameTheirTracks = lanes.size() == 3
        && lanes[0] == sourceTrack && lanes[1] == melodic
        && lanes[2] == material;
    const auto anchorCarriesTime = [&]
    {
        moveTo(timeline.diagnosticRulerHeight()
                   + timeline.diagnosticRowHeight() + 4, 3.0);
        const auto anchor = timeline.pointerAnchor();
        return anchor && std::abs(anchor->seconds - 3.0) < 1.0e-6;
    }();

    // And it is forgotten on the way out, or a paste would land on
    // whichever lane the pointer happened to leave from.
    timeline.mouseExit(juce::MouseEvent(
        juce::Desktop::getInstance().getMainMouseSource(), { 0.0f, 0.0f },
        juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        &timeline, &timeline, juce::Time::getCurrentTime(), { 0.0f, 0.0f },
        juce::Time::getCurrentTime(), 1, false));
    const auto forgottenOnLeaving = !timeline.pointerAnchor().has_value();

    // And the model puts it where the rule says, in every direction.
    const auto clipsOn = [&project](const juce::String& trackId)
    {
        for (const auto& track : project.snapshot().tracks)
            if (track.id == trackId) return track.clips.size();
        return std::size_t{};
    };
    const auto ontoMelodic = project.duplicateClip(sourceClip, 2.0, melodic);
    const auto ontoMaterial = project.duplicateClip(sourceClip, 2.0, material);
    const auto backAgain = ontoMaterial.isNotEmpty()
        ? project.duplicateClip(ontoMaterial, 4.0, sourceTrack) : juce::String{};
    const auto travelsBothWays = ontoMelodic.isNotEmpty()
        && ontoMaterial.isNotEmpty() && backAgain.isNotEmpty()
        && clipsOn(melodic) == 1 && clipsOn(material) == 1
        && clipsOn(sourceTrack) == 2;
    // And it lands where it was told, not beside the original.
    auto landedAtTwo = false;
    for (const auto& track : project.snapshot().tracks)
        if (track.id == melodic)
            for (const auto& clip : track.clips)
                if (std::abs(clip.startSeconds - 2.0) < 1.0e-9) landedAtTwo = true;
    folder.deleteRecursively();

    const auto ok = followsThePointer && needsBoth && usesThePlayhead
        && stacksEndToEnd && quietAtFirst && lanesNameTheirTracks
        && anchorCarriesTime && forgottenOnLeaving && travelsBothWays
        && landedAtTwo;
    std::cout << "follows_the_pointer=" << (followsThePointer ? 1 : 0)
              << "|needs_a_lane_and_a_moment=" << (needsBoth ? 1 : 0)
              << "|uses_the_playhead=" << (usesThePlayhead ? 1 : 0)
              << "|stacks_end_to_end=" << (stacksEndToEnd ? 1 : 0)
              << "|quiet_before_the_pointer=" << (quietAtFirst ? 1 : 0)
              << "|lanes_name_their_tracks=" << (lanesNameTheirTracks ? 1 : 0)
              << "|anchor_carries_the_time=" << (anchorCarriesTime ? 1 : 0)
              << "|forgotten_on_leaving=" << (forgottenOnLeaving ? 1 : 0)
              << "|travels_both_ways=" << (travelsBothWays ? 1 : 0)
              << "|landed_where_told=" << (landedAtTwo ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandReferenceTrack(const juce::StringArray&, Session&)
{
    // A material track: something to work against rather than part of
    // the piece.  It is heard while it is the track in hand and silent
    // whenever anything else is playing.
    using Engine = AudioEngine;

    // The rule on its own, including what it must leave alone.
    const auto ordinaryUnchanged =
        Engine::trackIsAudible(false, false, false, false, false)
        && !Engine::trackIsAudible(true, false, false, false, false)
        && !Engine::trackIsAudible(false, false, true, false, false)
        && Engine::trackIsAudible(false, true, true, false, false);
    const auto materialSilentElsewhere =
        !Engine::trackIsAudible(false, false, false, true, false);
    const auto materialHeardInHand =
        Engine::trackIsAudible(false, false, false, true, true);
    // Muting still wins: a material track muted by hand stays muted
    // even while it is the one being worked on.
    const auto muteStillWins =
        !Engine::trackIsAudible(true, false, false, true, true);
    // And solo still wins, or soloing something else would let the
    // material back in.
    const auto soloStillWins =
        !Engine::trackIsAudible(false, false, true, true, true);

    // And the mix, rendered.  Two tracks of audio, one of them
    // material: with the other in hand only one should be heard.
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-ref-" + juce::Uuid().toDashedString());
    folder.createDirectory();
    constexpr auto rate = 44100.0;
    const auto tone = [&folder](const char* name, double hertz)
    {
        const auto file = folder.getChildFile(name);
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate));
        for (int index = 0; index < buffer.getNumSamples(); ++index)
            buffer.setSample(0, index, static_cast<float>(0.3
                * std::sin(2.0 * juce::MathConstants<double>::pi * hertz
                           * static_cast<double>(index) / rate)));
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
        }
        return file;
    };
    const auto workWav = tone("work.wav", 220.0);
    const auto materialWav = tone("material.wav", 660.0);

    ProjectModel project;
    const auto workClip = project.addAudioFile(workWav, 1.0, 0.0, {});
    const auto workTrack = project.snapshot().tracks.front().id;
    const auto materialTrack = project.addTrack("material", false, true);
    const auto materialClip =
        project.addAudioFile(materialWav, 1.0, 0.0, materialTrack);
    const auto fixtureReaches = workClip.isNotEmpty()
        && materialClip.isNotEmpty()
        && project.snapshot().tracks.size() == 2
        && project.snapshot().tracks.back().referenceOnly;

    const auto loudnessWith = [](const ProjectData& data,
                                 const juce::String& inHand)
    {
        AudioEngine engine;
        engine.setAuditionTrack(inHand);
        engine.syncProject(data);
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 10'000.0;
        while (juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            if (!engine.renderProgress()) break;
            juce::Thread::sleep(10);
        }
        auto output = juce::File::createTempFile("hachi-ref-out.wav");
        juce::String error;
        auto rms = -1.0;
        if (engine.exportWav(output, error))
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            if (auto reader = std::unique_ptr<juce::AudioFormatReader>(
                    formats.createReaderFor(output)))
            {
                juce::AudioBuffer<float> buffer(
                    static_cast<int>(reader->numChannels),
                    static_cast<int>(reader->lengthInSamples));
                reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
                auto squareSum = 0.0;
                for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
                    {
                        const auto value = buffer.getSample(channel, sample);
                        squareSum += static_cast<double>(value) * value;
                    }
                rms = std::sqrt(squareSum / static_cast<double>(
                    std::max(1, buffer.getNumChannels() * buffer.getNumSamples())));
            }
        }
        output.deleteFile();
        return rms;
    };

    const auto data = project.snapshot();
    const auto workingOnTheWork = loudnessWith(data, workTrack);
    const auto workingOnTheMaterial = loudnessWith(data, materialTrack);

    // For scale: the same project with the material track deleted, so
    // "the material is not in there" is measured rather than assumed.
    ProjectModel alone;
    const auto aloneClip = alone.addAudioFile(workWav, 1.0, 0.0, {});
    juce::ignoreUnused(aloneClip);
    const auto workAlone = loudnessWith(alone.snapshot(), {});
    folder.deleteRecursively();

    const auto everythingSounded = workingOnTheWork > 1.0e-4
        && workingOnTheMaterial > 1.0e-4 && workAlone > 1.0e-4;
    // With the work in hand the mix is the work alone: the material is
    // not being added to it.
    const auto materialKeptOut = everythingSounded
        && std::abs(workingOnTheWork - workAlone) < 1.0e-6;
    // With the material in hand it is heard, so the mix is not that.
    const auto materialAudibleInHand = everythingSounded
        && std::abs(workingOnTheMaterial - workAlone) > 1.0e-4;

    const auto ok = ordinaryUnchanged && materialSilentElsewhere
        && materialHeardInHand && muteStillWins && soloStillWins
        && fixtureReaches && everythingSounded && materialKeptOut
        && materialAudibleInHand;
    std::cout << "ordinary_tracks_unchanged=" << (ordinaryUnchanged ? 1 : 0)
              << "|material_silent_elsewhere=" << (materialSilentElsewhere ? 1 : 0)
              << "|material_heard_in_hand=" << (materialHeardInHand ? 1 : 0)
              << "|mute_still_wins=" << (muteStillWins ? 1 : 0)
              << "|solo_still_wins=" << (soloStillWins ? 1 : 0)
              << "|fixture_reaches=" << (fixtureReaches ? 1 : 0)
              << "|everything_sounded=" << (everythingSounded ? 1 : 0)
              << "|material_kept_out_of_the_mix=" << (materialKeptOut ? 1 : 0)
              << "|material_audible_in_hand=" << (materialAudibleInHand ? 1 : 0)
              << "|rms=" << workingOnTheWork << "/" << workingOnTheMaterial
              << "/" << workAlone
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandDeletedNotesSilent(const juce::StringArray&, Session&)
{
    // Deleting every note of a recording left it sounding.  The notes
    // are what a recording is played through; with none left the clip
    // rendered its source straight out, so the material stayed at full
    // volume with its waveform drawn.  Measured before the fix at
    // 0.1996 RMS against 0 for no clip at all.
    //
    // Rendered for real here rather than reasoned about, because
    // "the clip is gone from the project" and "nothing comes out of
    // the speakers" are not the same claim.
    const auto wav = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-sil-" + juce::Uuid().toDashedString() + ".wav");
    {
        juce::AudioBuffer<float> buffer(1, 44100);
        for (int index = 0; index < buffer.getNumSamples(); ++index)
            buffer.setSample(0, index,
                0.4f * std::sin(static_cast<float>(index) * 0.06f));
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

    const auto measure = [](ProjectData data)
    {
        AudioEngine engine;
        engine.syncProject(data);
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 8'000.0;
        while (juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            if (!engine.renderProgress()) break;
            juce::Thread::sleep(10);
        }
        auto output = juce::File::createTempFile("hachi-sil-out.wav");
        juce::String error;
        auto rms = -1.0;
        if (engine.exportWav(output, error))
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            if (auto reader = std::unique_ptr<juce::AudioFormatReader>(
                    formats.createReaderFor(output)))
            {
                juce::AudioBuffer<float> buffer(
                    static_cast<int>(reader->numChannels),
                    static_cast<int>(reader->lengthInSamples));
                reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
                auto squareSum = 0.0;
                for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
                    {
                        const auto value = buffer.getSample(channel, sample);
                        squareSum += static_cast<double>(value) * value;
                    }
                rms = std::sqrt(squareSum
                    / static_cast<double>(std::max(1, buffer.getNumChannels()
                                                      * buffer.getNumSamples())));
            }
        }
        output.deleteFile();
        return rms;
    };
    const auto clipCount = [](const ProjectData& data)
    {
        auto clips = 0;
        for (const auto& track : data.tracks)
            clips += static_cast<int>(track.clips.size());
        return clips;
    };

    ProjectModel project;
    const auto clipId = project.addAudioFile(wav, 1.0, 0.0, {});
    const auto first = project.addNote(clipId, 0.0, 0.4, 60.0f);
    const auto second = project.addNote(clipId, 0.5, 0.4, 62.0f);
    const auto fixtureReaches = first.isNotEmpty() && second.isNotEmpty()
        && clipCount(project.snapshot()) == 1;
    const auto soundsAtFirst = measure(project.snapshot());

    // One of the two: the recording is still being played through the
    // other, so it stays.
    project.removeNotes({ first });
    const auto keptOnPartial = clipCount(project.snapshot()) == 1;
    const auto stillSounds = measure(project.snapshot());

    // The last one: nothing is left to play it through.
    project.removeNotes({ second });
    const auto clipWentToo = clipCount(project.snapshot()) == 0;
    const auto silent = measure(project.snapshot());

    // And it comes back together, in one step: the notes and the
    // recording went in one operation, so they return in one.
    project.undo();
    const auto undoBringsBoth = clipCount(project.snapshot()) == 1
        && !project.snapshot().tracks.front().clips.front().notes.empty();

    // A composed clip has nothing to sound and is kept -- with no
    // notes it is the silent span a new track is drawn into.
    ProjectModel composed;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-sil-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=s\r\n"
                        "[#0000]\r\nLength=480\r\nLyric=a\r\nNoteNum=60\r\n"
                        "[#TRACKEND]\r\n");
    juce::String ustError;
    juce::StringArray ustWarnings;
    const auto ustBuilt = composed.addUstFile(ust, ustError, ustWarnings);
    ust.deleteFile();
    std::vector<juce::String> everyNote;
    for (const auto& track : composed.snapshot().tracks)
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes) everyNote.push_back(note.id);
    composed.removeNotes(everyNote);
    const auto composedKept = ustBuilt && clipCount(composed.snapshot()) == 1;
    const auto composedSilent = measure(composed.snapshot());
    // A UST clip keeps the .ust as its source, so "has a source file"
    // could not tell the two apart -- this is what says the kept one
    // makes no sound of its own.
    const auto keptOneIsSilent = composedSilent >= 0.0
        && composedSilent <= 1.0e-5;

    const auto ok = fixtureReaches && soundsAtFirst > 1.0e-5 && keptOnPartial
        && stillSounds > 1.0e-5 && clipWentToo && silent >= 0.0
        && silent <= 1.0e-5 && undoBringsBoth && composedKept
        && keptOneIsSilent;
    std::cout << "fixture_reaches=" << (fixtureReaches ? 1 : 0)
              << "|sounds_with_notes=" << (soundsAtFirst > 1.0e-5 ? 1 : 0)
              << "|partial_delete_keeps_it=" << (keptOnPartial ? 1 : 0)
              << "|and_it_still_sounds=" << (stillSounds > 1.0e-5 ? 1 : 0)
              << "|last_note_takes_the_clip=" << (clipWentToo ? 1 : 0)
              << "|and_it_is_silent=" << (silent >= 0.0 && silent <= 1.0e-5 ? 1 : 0)
              << "|undo_brings_both_back=" << (undoBringsBoth ? 1 : 0)
              << "|composed_clip_kept=" << (composedKept ? 1 : 0)
              << "|and_the_kept_one_is_silent=" << (keptOneIsSilent ? 1 : 0)
              << "|rms=" << soundsAtFirst << "/" << stillSounds << "/" << silent
              << std::endl;
    wav.deleteFile();
    completeCommand(ok ? 0 : 4);
}

static void commandDeleteClip(const juce::StringArray&, Session&)
{
    // An imported clip could not be deleted from the keyboard.  The
    // piano roll deletes notes and knows nothing of clips, and a clip
    // just imported has no notes at all until its analysis finishes --
    // so Delete was not handled by anything, and the material stayed
    // with its waveform showing.  Reproduced before the fix: the roll
    // reported the key unhandled and the clip count never moved.
    I18n strings;

    // The rule: notes first, since a selection of them is the more
    // specific thing to have asked for; the clip when there are none.
    using Target = MainComponent::DeleteTarget;
    const auto notesWin = MainComponent::deleteTargetFor(true, true) == Target::notes;
    const auto notesAlone = MainComponent::deleteTargetFor(true, false) == Target::notes;
    const auto clipWhenNoNotes =
        MainComponent::deleteTargetFor(false, true) == Target::clip;
    const auto nothingWhenNothing =
        MainComponent::deleteTargetFor(false, false) == Target::nothing;

    // And the model end: removing the clip takes the waveform with it,
    // because the waveform is drawn from the clip's source file.
    ProjectModel project;
    const auto wav = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-del-" + juce::Uuid().toDashedString() + ".wav");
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
    const auto clipId = project.addAudioFile(wav, 1.0, 0.0, {});
    const auto countClips = [&project]
    {
        auto clips = 0;
        for (const auto& track : project.snapshot().tracks)
            clips += static_cast<int>(track.clips.size());
        return clips;
    };
    const auto countNotes = [&project]
    {
        auto notes = 0;
        for (const auto& track : project.snapshot().tracks)
            for (const auto& clip : track.clips)
                notes += static_cast<int>(clip.notes.size());
        return notes;
    };
    const auto imported = clipId.isNotEmpty() && countClips() == 1;
    // The heart of the report: freshly imported, it has no notes, so
    // there is nothing a note selection could reach.
    const auto arrivesWithNoNotes = countNotes() == 0;

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    if (!project.snapshot().tracks.empty())
        roll.setFocusedTrack(project.snapshot().tracks.front().id);
    roll.setFocusedClip(clipId);
    roll.selectAllNotes();
    const auto selectsNothing = roll.diagnosticSelectedCount() == 0;
    const auto rollDeclinesTheKey =
        !roll.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
    const auto stillThere = countClips() == 1;

    // Which is why the window has to take it.  Standing in for the
    // window, whose Delete branch is the rule above plus this call.
    project.removeClip(clipId);
    const auto clipGone = countClips() == 0;

    const auto ok = notesWin && notesAlone && clipWhenNoNotes
        && nothingWhenNothing && imported && arrivesWithNoNotes
        && selectsNothing && rollDeclinesTheKey && stillThere && clipGone;
    std::cout << "notes_win_over_clip=" << (notesWin ? 1 : 0)
              << "|notes_alone=" << (notesAlone ? 1 : 0)
              << "|clip_when_no_notes=" << (clipWhenNoNotes ? 1 : 0)
              << "|nothing_when_nothing=" << (nothingWhenNothing ? 1 : 0)
              << "|imported=" << (imported ? 1 : 0)
              << "|arrives_with_no_notes=" << (arrivesWithNoNotes ? 1 : 0)
              << "|select_all_finds_nothing=" << (selectsNothing ? 1 : 0)
              << "|roll_declines_the_key=" << (rollDeclinesTheKey ? 1 : 0)
              << "|clip_survives_the_roll=" << (stillThere ? 1 : 0)
              << "|remove_clip_clears_it=" << (clipGone ? 1 : 0)
              << std::endl;
    wav.deleteFile();
    completeCommand(ok ? 0 : 4);
}

static void commandDropdownArrow(const juce::StringArray&, Session&)
{
    // The 显示 button now wears the mode switcher's chevron, and its
    // label has to stay clear of it.  Both are measured off the painted
    // picture rather than worked out from the numbers in the layout
    // code, because it is exactly those numbers that would be wrong.
    Palette::applyTheme("dark", juce::Colour(0xff7f69ca),
                        juce::Colour(0xffcbcbfa), juce::Colour(0xff7f69ca));
    HachiLookAndFeel look;

    const auto paint = [](juce::Button& button)
    {
        juce::Image image(juce::Image::RGB, button.getWidth(), button.getHeight(), true);
        juce::Graphics graphics(image);
        button.paintEntireComponent(graphics, true);
        return image;
    };
    // Every column where the two pictures differ; the ink of whatever
    // one of them draws and the other does not.
    const auto inkedColumns = [](const juce::Image& left, const juce::Image& right)
    {
        std::vector<int> columns;
        for (int x = 0; x < left.getWidth(); ++x)
            for (int y = 0; y < left.getHeight(); ++y)
                if (left.getPixelAt(x, y) != right.getPixelAt(x, y))
                {
                    columns.push_back(x);
                    break;
                }
        return columns;
    };

    const auto width = 72, height = 26;
    DropdownButton labelled;
    labelled.setLookAndFeel(&look);
    labelled.setButtonText(juce::String::fromUTF8("显示"));
    labelled.setBounds(0, 0, width, height);

    DropdownButton bare;
    bare.setLookAndFeel(&look);
    bare.setBounds(0, 0, width, height);

    juce::TextButton plain;
    plain.setLookAndFeel(&look);
    plain.setBounds(0, 0, width, height);

    const auto labelledImage = paint(labelled);
    const auto bareImage = paint(bare);
    const auto plainImage = paint(plain);

    // The arrow alone: the difference between an empty dropdown button
    // and an empty ordinary one.
    const auto arrowColumns = inkedColumns(bareImage, plainImage);
    const auto arrowDrawn = !arrowColumns.empty();
    const auto arrowLeft = arrowDrawn ? arrowColumns.front() : 0;
    const auto arrowRight = arrowDrawn ? arrowColumns.back() : 0;

    // The text alone: the difference the label makes to the same button.
    const auto textColumns = inkedColumns(labelledImage, bareImage);
    const auto textDrawn = !textColumns.empty();
    const auto textRight = textDrawn ? textColumns.back() : 0;

    const auto clearOfEachOther = arrowDrawn && textDrawn
        && textRight < arrowLeft;
    // And the arrow sits at the right-hand end, where a dropdown's
    // does, rather than anywhere that happens to be clear of the text.
    const auto arrowOnTheRight = arrowDrawn && arrowLeft > width / 2;

    // The rule the painting follows, asked directly: the text area must
    // not reach into the arrow's columns.
    const auto area = DropdownButton::textAreaFor({ 0, 0, width, height });
    const auto areaStopsShort = area.getRight() <= arrowLeft;

    const auto ok = arrowDrawn && textDrawn && clearOfEachOther
        && arrowOnTheRight && areaStopsShort;
    std::cout << "arrow_drawn=" << (arrowDrawn ? 1 : 0)
              << "|text_drawn=" << (textDrawn ? 1 : 0)
              << "|clear_of_each_other=" << (clearOfEachOther ? 1 : 0)
              << "|arrow_on_the_right=" << (arrowOnTheRight ? 1 : 0)
              << "|text_area_stops_short=" << (areaStopsShort ? 1 : 0)
              << "|text_right=" << textRight
              << "|arrow=" << arrowLeft << ".." << arrowRight
              << "|text_area_right=" << area.getRight()
              << std::endl;
    labelled.setLookAndFeel(nullptr);
    bare.setLookAndFeel(nullptr);
    plain.setLookAndFeel(nullptr);
    completeCommand(ok ? 0 : 4);
}

static void commandViewMenu(const juce::StringArray&, Session&)
{
    // The two view switches now live in a dropdown instead of a pair
    // of buttons.  What that move can quietly break is the settings:
    // the keys have to stay the ones the buttons wrote, or everyone
    // who had the range box switched off gets it back and no error
    // says why.  So the check writes the historical names by hand and
    // reads them through the new path.
    juce::PropertySet saved;
    saved.setValue("ui.showNoteRange", false);
    saved.setValue("ui.showEnvelope", true);
    saved.setValue("ui.showUtauWaveforms", true);
    saved.setValue("ui.showPitchLine", false);
    saved.setValue("ui.showOriginalPitchLine", false);
    saved.setValue("ui.consonantPitchDashed", true);
    const auto restored = MainComponent::viewOptionsFrom(saved);
    const auto readsOldSettings = !restored.noteRange && restored.envelope
        && restored.utauWaveform && !restored.pitchLine && !restored.originalPitchLine && restored.consonantPitchDashed;

    // A fresh install: the box on, the envelope off, as before.
    juce::PropertySet fresh;
    const auto nativeEnvelopeDefault = MainComponent::viewOptionsFrom(fresh).envelope;
    // Test toggling from an explicitly hidden envelope as well as the
    // new first-run default, which shows the imported fade shape.
    fresh.setValue("ui.nativeEnvelope", false);
    const auto defaults = MainComponent::viewOptionsFrom(fresh);
    const auto defaultsKept = nativeEnvelopeDefault && defaults.noteRange && !defaults.envelope
        && !defaults.utauWaveform && defaults.pitchLine && defaults.originalPitchLine && !defaults.consonantPitchDashed;

    // Each item flips its own switch and leaves the other alone.
    const auto first = MainComponent::afterViewMenuChoice(defaults, 1);
    const auto firstIsRange = !first.noteRange && !first.envelope
        && !first.utauWaveform && first.pitchLine;
    const auto second = MainComponent::afterViewMenuChoice(defaults, 2);
    const auto secondIsEnvelope = second.noteRange && second.envelope
        && !second.utauWaveform && second.pitchLine;
    const auto third = MainComponent::afterViewMenuChoice(defaults, 3);
    const auto thirdIsWaveform = third.noteRange && !third.envelope
        && third.utauWaveform && third.pitchLine;
    const auto fourth = MainComponent::afterViewMenuChoice(defaults, 4);
    const auto fourthIsPitchLine = fourth.noteRange && !fourth.envelope
        && !fourth.utauWaveform && !fourth.pitchLine && fourth.originalPitchLine;
    const auto seventh = MainComponent::afterViewMenuChoice(defaults, 7, false);
    const auto seventhIsOriginal = !seventh.originalPitchLine && seventh.pitchLine
        && seventh.lyrics == defaults.lyrics && seventh.nativeWaveform == defaults.nativeWaveform
        && MainComponent::viewMenuItemEnabled(7, false);
    const auto eighth = MainComponent::afterViewMenuChoice(defaults, 8, false);
    const auto eighthIsConsonant = eighth.consonantPitchDashed && eighth.pitchLine == defaults.pitchLine
        && eighth.originalPitchLine == defaults.originalPitchLine && MainComponent::viewMenuItemEnabled(8, false)
        && !MainComponent::viewMenuItemEnabled(8, true)
        && !MainComponent::afterViewMenuChoice(defaults, 8, true).consonantPitchDashed;

    // Both modes now have waveforms: synthesized UTAU peaks or the
    // approximate native source warped by the render time map.
    const auto greyRuleHolds =
        MainComponent::viewMenuItemEnabled(1, false)
        && MainComponent::viewMenuItemEnabled(2, false)
        && MainComponent::viewMenuItemEnabled(3, false)
        && MainComponent::viewMenuItemEnabled(4, false)
        && MainComponent::viewMenuItemEnabled(1, true)
        && MainComponent::viewMenuItemEnabled(2, true)
        && MainComponent::viewMenuItemEnabled(3, true)
        && MainComponent::viewMenuItemEnabled(4, true)
        && !MainComponent::viewMenuItemEnabled(0, true)
        && !MainComponent::viewMenuItemEnabled(5, true);
    // Dismissing the menu, and an id no item owns, change nothing.
    const auto dismissed = MainComponent::afterViewMenuChoice(defaults, 0);
    const auto stray = MainComponent::afterViewMenuChoice(defaults, 5);
    const auto nothingOnMiss =
        dismissed.noteRange == defaults.noteRange
        && dismissed.envelope == defaults.envelope
        && dismissed.utauWaveform == defaults.utauWaveform
        && dismissed.pitchLine == defaults.pitchLine
        && stray.noteRange == defaults.noteRange
        && stray.envelope == defaults.envelope
        && stray.utauWaveform == defaults.utauWaveform
        && stray.pitchLine == defaults.pitchLine;

    juce::PropertySet written;
    MainComponent::storeViewOptions(written, restored);
    const auto back = MainComponent::viewOptionsFrom(written);
    const auto roundTrips = back.noteRange == restored.noteRange
        && back.envelope == restored.envelope
        && back.utauWaveform == restored.utauWaveform
        && back.pitchLine == restored.pitchLine
        && back.originalPitchLine == restored.originalPitchLine && back.consonantPitchDashed == restored.consonantPitchDashed;

    const auto ninth=MainComponent::afterViewMenuChoice(defaults,9,true);
    juce::PropertySet phonemePreferences;MainComponent::storeViewOptions(phonemePreferences,ninth);
    const auto phonemeOption=ninth.phonemeInfo&&!defaults.phonemeInfo
        &&MainComponent::viewOptionsFrom(phonemePreferences).phonemeInfo
        &&!MainComponent::afterViewMenuChoice(ninth,9,true).phonemeInfo
        &&!MainComponent::viewMenuItemEnabled(9,false);
    const auto ok = phonemeOption && readsOldSettings && defaultsKept && firstIsRange
        && secondIsEnvelope && thirdIsWaveform && fourthIsPitchLine
        && greyRuleHolds && nothingOnMiss && roundTrips && seventhIsOriginal && eighthIsConsonant;
    std::cout << "reads_old_settings=" << (readsOldSettings ? 1 : 0)
              << "|ninth_item_phoneme_info_persists=" << phonemeOption
              << "|defaults_kept=" << (defaultsKept ? 1 : 0)
              << "|first_item_is_range=" << (firstIsRange ? 1 : 0)
              << "|second_item_is_envelope=" << (secondIsEnvelope ? 1 : 0)
              << "|third_item_is_waveform=" << (thirdIsWaveform ? 1 : 0)
              << "|fourth_item_is_pitch_line=" << (fourthIsPitchLine ? 1 : 0)
              << "|seventh_item_is_original_pitch=" << (seventhIsOriginal ? 1 : 0)
              << "|eighth_item_is_consonant_pitch=" << (eighthIsConsonant ? 1 : 0)
              << "|waveform_greys_outside_utau=" << (greyRuleHolds ? 1 : 0)
              << "|nothing_on_dismiss_or_stray_id=" << (nothingOnMiss ? 1 : 0)
              << "|round_trips=" << (roundTrips ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandMelodyneProvider(const juce::StringArray&, Session&)
{
    const auto installation = backend::MelodyneProvider::detect();
    const auto vst3 = backend::MelodyneProvider::probeVst3();
    const auto detected = installation.has_value();
    const auto candidate = detected && installation->isUsableCandidate();
    const auto disabled = !backend::MelodyneProvider::nativeImportAvailable()
        && !backend::MelodyneProvider::nativeRenderAvailable()
        && backend::MelodyneProvider::experimentalSelfImportEnabled()
        && !backend::MelodyneProvider::experimentalMergedRenderEnabled();
    std::cout << "detected=" << (detected ? 1 : 0)
              << "|candidate=" << (candidate ? 1 : 0)
              << "|native_import=" << (backend::MelodyneProvider::nativeImportAvailable() ? 1 : 0)
              << "|native_render=" << (backend::MelodyneProvider::nativeRenderAvailable() ? 1 : 0)
              << "|ui_test_import_policy=" << (disabled ? 1 : 0)
              << "|vst3_candidate=" << (vst3.candidateFound ? 1 : 0)
              << "|vst3_host_supported=" << (vst3.hostPlatformSupported ? 1 : 0)
              << "|vst3_described=" << (vst3.pluginDescribed ? 1 : 0)
              << "|vst3_detail=" << vst3.detail
              << "|status=" << backend::MelodyneProvider::statusText()
              << std::endl;
    completeCommand(disabled && (!detected || candidate) ? 0 : 4);
}

static void commandNativeTiming(const juce::StringArray&, Session&)
{
    const auto file = juce::File::createTempFile(".wav");
    file.create();
    ProjectData data;
    TrackData track;
    track.id = "timing-track";
    track.pitchAlgorithm = PitchAlgorithm::world;
    ClipData clip;
    clip.id = "timing-clip";
    clip.sourceFile = file;
    clip.sourceOffsetSeconds = 10.0;
    clip.sourceDurationSeconds = 2.0;
    clip.durationSeconds = 1.0;
    clip.sourceTimeMap = { { 0.0, 0.0 }, { 0.2, 0.4 }, { 1.0, 2.0 } };
    NoteData note;
    note.id = "timing-note";
    note.durationSeconds = 1.0;
    note.consonantSeconds = 0.2;
    note.attackSpeed = 1.0f;
    note.contour = { { 0.0, 0.0f, 0.0f, false },
        { 0.4, 10.0f, 10.0f, true }, { 0.6, 20.0f, 20.0f, true } };
    note.amplitudeEnvelope = { { 0.0, -60.0f }, { 0.2, 0.0f }, { 1.0, -60.0f } };
    clip.notes.push_back(note);
    track.clips.push_back(clip);
    data.tracks.push_back(track);
    juce::StringArray warnings;
    const auto converted = SampleSettings::convertMelodyneProject(data, warnings);
    const auto rows = SampleSettings::loadOrDerive(file, {});
    const auto boundaries = rows.size() == 1 && rows[0].segments.size() == 3
        && std::abs(rows[0].alignmentSeconds - 10.4) < 1.0e-6
        && std::abs(rows[0].fixedDurationSeconds - 0.4) < 1.0e-6
        && rows[0].segments[0].role == NativeSegmentRole::consonant
        && rows[0].segments[1].role == NativeSegmentRole::vowel;
    ProjectModel model;
    model.replace(data);
    model.setNotesUtauConsonantVelocity({ note.id }, 200);
    const auto updated = model.snapshot().tracks.front().clips.front();
    const auto& moved = updated.notes.front();
    const auto timing = std::abs(moved.consonantSeconds - 0.1) < 1.0e-6
        && std::abs(moved.durationSeconds - 1.0) < 1.0e-6
        && std::abs(updated.sourceOffsetSeconds - 10.0) < 1.0e-6
        && std::abs(updated.sourceTimeMap[1].targetSeconds - 0.1) < 1.0e-6
        && std::abs(updated.sourceTimeMap[1].sourceSeconds - 0.4) < 1.0e-6
        && std::abs(moved.contour[1].relativeCents - 10.0f) < 1.0e-6f
        && std::abs(moved.amplitudeEnvelope[1].timeSeconds - 0.1) < 1.0e-6;
    model.undo();
    const auto restored = std::abs(model.snapshot().tracks.front().clips.front()
        .notes.front().consonantSeconds - 0.2) < 1.0e-6;
    file.deleteFile();
    SampleSettings::sidecarFor(file).deleteFile();
    std::cout << "converted=" << converted << "|separate_boundaries=" << boundaries
              << "|velocity_remaps_time=" << timing << "|undo=" << restored << std::endl;
    completeCommand(converted && boundaries && timing && restored ? 0 : 4);
}

static void commandWheel(const juce::StringArray&, Session&)
{
    // Wheel scrolls, modifiers zoom.  Four bindings, and the two axes
    // cross over between them -- shift means horizontal when scrolling
    // and horizontal when zooming, but ctrl alone is the vertical zoom
    // -- so each is named rather than left to be read off an if-chain.
    using Wheel = MainComponent::WheelAction;
    const auto with = [](bool control, bool shift)
    {
        auto modifiers = juce::ModifierKeys();
        if (control) modifiers = modifiers.withFlags(juce::ModifierKeys::commandModifier);
        if (shift) modifiers = modifiers.withFlags(juce::ModifierKeys::shiftModifier);
        return MainComponent::wheelActionFor(modifiers);
    };
    const auto plain = with(false, false) == Wheel::scrollVertically;
    const auto shifted = with(false, true) == Wheel::scrollHorizontally;
    const auto controlled = with(true, false) == Wheel::zoomVertically;
    const auto both = with(true, true) == Wheel::zoomHorizontally;

    // Alt is the fine-edit modifier for dragging and must not be read
    // as one of these; it leaves the wheel alone.
    const auto altIgnored =
        MainComponent::wheelActionFor(
            juce::ModifierKeys(juce::ModifierKeys::altModifier))
                == Wheel::scrollVertically
        && MainComponent::wheelActionFor(
            juce::ModifierKeys(juce::ModifierKeys::altModifier
                               | juce::ModifierKeys::commandModifier))
                == Wheel::zoomVertically;

    const auto ok = plain && shifted && controlled && both && altIgnored;
    std::cout << "wheel_scrolls_up_and_down=" << (plain ? 1 : 0)
              << "|shift_scrolls_sideways=" << (shifted ? 1 : 0)
              << "|ctrl_zooms_vertically=" << (controlled ? 1 : 0)
              << "|ctrl_shift_zooms_horizontally=" << (both ? 1 : 0)
              << "|alt_changes_nothing=" << (altIgnored ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandActiveResampler(const juce::StringArray&, Session&)
{
    const auto here = juce::File::getSpecialLocation(
        juce::File::currentExecutableFile).getParentDirectory();
    const auto shipped = AudioEngine::bundledUtauResampler(here);
    AudioEngine engine(false);
    const auto hifi = [&] { return engine.currentUtauOutputEngine() == UtauOutputEngine::pcNsfHifigan; };
    juce::PropertySet empty;
    engine.applyUtauOutputPreferences(empty);
    const bool firstRun = hifi();
    engine.setUtauResamplerFile(shipped);
    const bool chosen = !hifi() && engine.diagnosticUtauResamplerFile() == shipped;
    engine.setUtauResamplerFile({});
    const bool cleared = hifi();
    engine.setUtauResamplerFile(shipped);
    engine.setUtauResamplerFile(here.getChildFile("moved-away.exe"));
    const bool stale = hifi();
    const bool explicitCandidate = engine.diagnosticUtauResamplerFile() == shipped;
    std::cout << "first_run_hifisampler=" << firstRun
              << "|chosen_resampler=" << chosen << "|cleared_hifisampler=" << cleared
              << "|missing_hifisampler=" << stale << "|bundled_available_for_explicit_tracks="
              << explicitCandidate << std::endl;
    completeCommand(firstRun && chosen && cleared && stale && explicitCandidate ? 0 : 4);
}

static void commandBundledResampler(const juce::StringArray&, Session&)
{
    // Verify discovery for explicit external tracks, independent of the default engine.
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-resampler-smoke-" + juce::Uuid().toDashedString());
    const auto engines = root.getChildFile("engines");
    engines.createDirectory();
    const auto beside = root.getChildFile("WCSNDM.exe");
    const auto inFolder = engines.getChildFile("WCSNDM.exe");
    const auto elsewhere = root.getChildFile("chosen.exe");
    const auto write = [](const juce::File& file) { file.replaceWithText("x"); };

    // Nothing anywhere: nothing to drive, and say so rather than
    // handing the renderer a path that is not there.
    const auto emptyHanded =
        AudioEngine::resolveUtauResampler({}, root) == juce::File{};

    // Beside the executable.
    write(beside);
    const auto findsItBeside =
        AudioEngine::resolveUtauResampler({}, root) == beside;

    // The engines folder is looked at first, so a copy put there wins
    // over one loose in a folder already full of DLLs.
    write(inFolder);
    const auto prefersTheFolder =
        AudioEngine::resolveUtauResampler({}, root) == inFolder;

    // A chosen engine is never quietly swapped for the bundled one.
    write(elsewhere);
    const auto settingsWin = AudioEngine::resolveUtauResampler(
        elsewhere.getFullPathName(), root) == elsewhere;
    // Quoted and padded, as a path pasted into a settings field is.
    const auto tolerantOfPasting = AudioEngine::resolveUtauResampler(
        "  \"" + elsewhere.getFullPathName() + "\"  ", root) == elsewhere;

    // A setting left over from another machine names a file that is
    // not there; fall through to the bundled engine instead of failing.
    const auto stale = AudioEngine::resolveUtauResampler(
        root.getChildFile("gone.exe").getFullPathName(), root);
    const auto survivesAStalePath = stale == inFolder;

    root.deleteRecursively();
    const auto ok = emptyHanded && findsItBeside && prefersTheFolder
        && settingsWin && tolerantOfPasting && survivesAStalePath;
    std::cout << "nothing_bundled_resolves_to_nothing=" << (emptyHanded ? 1 : 0)
              << "|finds_one_beside_the_exe=" << (findsItBeside ? 1 : 0)
              << "|prefers_the_engines_folder=" << (prefersTheFolder ? 1 : 0)
              << "|a_chosen_engine_still_wins=" << (settingsWin ? 1 : 0)
              << "|a_pasted_path_still_works=" << (tolerantOfPasting ? 1 : 0)
              << "|a_stale_setting_falls_back=" << (survivesAStalePath ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandTrackToggleTips(const juce::StringArray&, Session&)
{
    // The five switches on a track row are painted, not built out of
    // buttons, so nothing about them carried a name: hovering said
    // nothing and C M S A N had to be guessed at.  A tooltip needs
    // two things here -- the panel has to be a TooltipClient at all,
    // and it has to work out which switch the pointer is on, because
    // JUCE asks the whole component and never says where.
    I18n strings;
    ProjectModel project;
    const auto first = project.addTrack("one", true);
    project.addTrack("two", true);

    TrackListComponent list(project, strings);
    list.setRowHeight(96.0f);
    list.setBounds(0, 0, 280, 400);

    // Without this the text below could be perfect and never reach a
    // screen: JUCE looks for a TooltipClient and gives up otherwise.
    auto* client = dynamic_cast<juce::TooltipClient*>(&list);
    const auto offersTooltips = client != nullptr;

    const auto at = [](int x, int y)
    {
        return juce::Point<float>(static_cast<float>(x), static_cast<float>(y));
    };
    const auto hover = [&list, &at](int x, int y)
    {
        const auto where = at(x, y);
        list.mouseMove(juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &list, &list, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 1, false));
    };
    const auto click = [&list, &at](int x, int y)
    {
        const auto where = at(x, y);
        list.mouseDown(juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, &list, &list, juce::Time::getCurrentTime(),
            where, juce::Time::getCurrentTime(), 1, false));
    };
    const auto tip = [client]
    {
        return client != nullptr ? client->getTooltip() : juce::String();
    };

    struct Switches { bool compose, muted, solo, smooth, normalize; };
    const auto readSwitches = [&project](const juce::String& id)
    {
        Switches out { false, false, false, false, false };
        for (const auto& track : project.snapshot().tracks)
            if (track.id == id)
                out = { track.compose, track.muted, track.solo,
                        track.smoothOverlaps, track.normalizeVolume };
        return out;
    };
    using Toggle = TrackListComponent::TrackToggle;
    const auto flipped = [](const Switches& before, const Switches& after)
    {
        auto changes = 0;
        auto which = Toggle::none;
        if (before.compose != after.compose) { ++changes; which = Toggle::compose; }
        if (before.muted != after.muted) { ++changes; which = Toggle::muted; }
        if (before.solo != after.solo) { ++changes; which = Toggle::solo; }
        if (before.smooth != after.smooth)
        { ++changes; which = Toggle::smoothOverlaps; }
        if (before.normalize != after.normalize)
        { ++changes; which = Toggle::normalizeVolume; }
        return changes == 1 ? which : Toggle::none;
    };

    // The switches are painted in 28-pixel boxes at 10, 41, 72, 103
    // and 134, in the band 34..56 of a row.  Under the ruler, that is
    // where the pointer has to be answered.
    constexpr auto rowTop = 24;
    constexpr auto band = rowTop + 45;
    const std::array<int, 5> boxes { 10, 41, 72, 103, 134 };

    // The heart of it: what the tooltip says is what the click does.
    // Read off the model rather than off the rule, so a tooltip that
    // named the wrong switch would show up as a different switch
    // moving.
    std::vector<juce::String> tips;
    auto namesWhatItFlips = true;
    for (const auto left : boxes)
    {
        const auto x = left + 14;
        hover(x, band);
        const auto shown = tip();
        tips.push_back(shown);
        const auto before = readSwitches(first);
        click(x, band);
        const auto* key = TrackListComponent::tooltipKeyFor(
            flipped(before, readSwitches(first)));
        if (key == nullptr || shown.isEmpty() || shown != strings.text(key))
            namesWhatItFlips = false;
    }
    const auto allFiveSpeak = tips.size() == 5
        && std::none_of(tips.begin(), tips.end(),
            [](const juce::String& text) { return text.isEmpty(); });
    auto allDifferent = tips.size() == 5;
    for (std::size_t a = 0; a + 1 < tips.size(); ++a)
        for (auto b = a + 1; b < tips.size(); ++b)
            if (tips[a] == tips[b]) allDifferent = false;

    // And it lines up with what is drawn.  The boxes are 28 wide with
    // a three-pixel gutter, and a tooltip that spilled into the
    // gutter would be describing a switch the pointer is not on.
    auto edgesLineUp = true;
    for (const auto left : boxes)
    {
        hover(left, band);
        if (tip().isEmpty()) edgesLineUp = false;
        hover(left + 27, band);
        if (tip().isEmpty()) edgesLineUp = false;
        hover(left - 1, band);
        if (tip().isNotEmpty()) edgesLineUp = false;
        hover(left + 28, band);
        if (tip().isNotEmpty()) edgesLineUp = false;
    }
    hover(24, rowTop + 33);
    const auto quietAboveTheBand = tip().isEmpty();
    hover(24, rowTop + 56);
    const auto quietBelowTheBand = tip().isEmpty();
    hover(200, band);
    const auto quietOverTheFaders = tip().isEmpty();

    // Every row answers for itself, not for the first one.
    hover(24, rowTop + 96 + 45);
    const auto secondRowAnswers = tip() == strings.text("track.tip.compose");
    hover(24, rowTop + 96 * 2 + 45);
    const auto quietBelowTheTracks = tip().isEmpty();

    // And now off the picture rather than off a literal, which
    // could drift away from the paint without anything noticing.  A
    // fresh panel, so no row carries the selection highlight: the
    // switches are then the only thing painted over the row colour in
    // this band, and each one is a run of pixels that is not it.
    juce::Image shot(juce::Image::ARGB, 280, 400, true);
    {
        TrackListComponent painted(project, strings);
        painted.setRowHeight(96.0f);
        painted.setBounds(0, 0, 280, 400);
        juce::Graphics graphics(shot);
        painted.paint(graphics);
    }
    std::vector<juce::Range<int>> runs;
    {
        // Near the top of the band: below the rounded corners and
        // above the letter, which on a lit switch is drawn in the row
        // colour and would split the run in two.
        const auto scanY = rowTop + 36;
        const auto rowColour = shot.getPixelAt(4, scanY);
        auto start = -1;
        for (int x = 0; x < 166; ++x)
        {
            const auto painted = shot.getPixelAt(x, scanY) != rowColour;
            if (painted && start < 0) start = x;
            if (!painted && start >= 0)
            {
                runs.push_back(juce::Range<int>(start, x));
                start = -1;
            }
        }
        if (start >= 0) runs.push_back(juce::Range<int>(start, 166));
    }
    const auto fiveBoxesDrawn = runs.size() == 5;
    auto everyBoxDrawnAnswers = fiveBoxesDrawn;
    for (const auto& run : runs)
    {
        hover(run.getStart() + run.getLength() / 2, band);
        if (tip().isEmpty()) everyBoxDrawnAnswers = false;
    }
    auto gapsBetweenAreQuiet = fiveBoxesDrawn;
    for (std::size_t index = 0; index + 1 < runs.size(); ++index)
    {
        hover((runs[index].getEnd() + runs[index + 1].getStart()) / 2, band);
        if (tip().isNotEmpty()) gapsBetweenAreQuiet = false;
    }

    // Leaving forgets, or the last switch hovered would keep
    // answering after the pointer had gone somewhere else.  On a
    // switch that is answering, or leaving it proves nothing: over
    // the empty space there is no tooltip to lose.
    hover(24, band);
    const auto answeringBeforeLeaving = tip().isNotEmpty();
    {
        const auto where = at(24, band);
        list.mouseExit(juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &list, &list, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 1, false));
    }
    const auto forgottenOnLeaving = tip().isEmpty();

    // A key with a column missing comes back as the key itself, which
    // would put "track.tip.solo" on screen in that language.
    const std::array<const char*, 5> keys {
        "track.tip.compose", "track.tip.mute", "track.tip.solo",
        "track.tip.smooth", "track.tip.normalize" };
    auto everyLanguageFilled = true;
    for (const auto language : { I18n::Language::zhCN, I18n::Language::zhTW,
                                 I18n::Language::jaJP, I18n::Language::koKR,
                                 I18n::Language::enUS })
    {
        I18n other;
        other.setLanguage(language);
        for (const auto* key : keys)
        {
            const auto text = other.text(key);
            if (text.isEmpty() || text == juce::String(key))
                everyLanguageFilled = false;
        }
    }

    const auto ok = offersTooltips && namesWhatItFlips && allFiveSpeak
        && allDifferent && edgesLineUp && quietAboveTheBand
        && quietBelowTheBand && quietOverTheFaders && secondRowAnswers
        && quietBelowTheTracks && answeringBeforeLeaving
        && forgottenOnLeaving && everyLanguageFilled
        && fiveBoxesDrawn && everyBoxDrawnAnswers && gapsBetweenAreQuiet;
    std::cout << "offers_tooltips=" << (offersTooltips ? 1 : 0)
              << "|names_what_it_flips=" << (namesWhatItFlips ? 1 : 0)
              << "|all_five_speak=" << (allFiveSpeak ? 1 : 0)
              << "|all_different=" << (allDifferent ? 1 : 0)
              << "|edges_line_up=" << (edgesLineUp ? 1 : 0)
              << "|quiet_above=" << (quietAboveTheBand ? 1 : 0)
              << "|quiet_below=" << (quietBelowTheBand ? 1 : 0)
              << "|quiet_over_the_faders=" << (quietOverTheFaders ? 1 : 0)
              << "|second_row_answers=" << (secondRowAnswers ? 1 : 0)
              << "|quiet_below_the_tracks=" << (quietBelowTheTracks ? 1 : 0)
              << "|answering_before_leaving=" << (answeringBeforeLeaving ? 1 : 0)
              << "|forgotten_on_leaving=" << (forgottenOnLeaving ? 1 : 0)
              << "|every_language_filled=" << (everyLanguageFilled ? 1 : 0)
              << "|five_boxes_drawn=" << (fiveBoxesDrawn ? 1 : 0)
              << "|every_box_drawn_answers=" << (everyBoxDrawnAnswers ? 1 : 0)
              << "|gaps_between_are_quiet=" << (gapsBetweenAreQuiet ? 1 : 0)
              << "|boxes=" << static_cast<int>(runs.size())
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandTrackAreaMenu(const juce::StringArray&, Session&)
{
    // Right-clicking the space around the tracks offers to make one.
    // Two halves: the rule for what counts as that space, and the
    // component actually asking for the menu when a press lands there.
    constexpr auto ruler = 24;
    constexpr auto row = 96;

    // The rule, on a list of three tracks.
    const auto onTheRuler = TrackListComponent::rowIndexAt(10, ruler, row, 3) < 0;
    const auto onTheFirstRow = TrackListComponent::rowIndexAt(ruler + 5, ruler, row, 3) == 0;
    const auto onTheLastRow =
        TrackListComponent::rowIndexAt(ruler + row * 3 - 1, ruler, row, 3) == 2;
    const auto pastTheLastRow =
        TrackListComponent::rowIndexAt(ruler + row * 3 + 1, ruler, row, 3) < 0;
    // An empty project is all empty space, which is the case that
    // matters most: a project with no tracks needs a way to get one.
    const auto anEmptyListIsAllSpace =
        TrackListComponent::rowIndexAt(ruler + 5, ruler, row, 0) < 0;

    // And the component, through its real mouseDown.
    I18n strings;
    ProjectModel project;
    project.addTrack("one", true);
    TrackListComponent list(project, strings);
    list.setRowHeight(static_cast<float>(row));
    list.setBounds(0, 0, 300, ruler + row * 4);
    list.resized();
    auto menusAsked = 0;
    list.onEmptyAreaMenu = [&menusAsked](juce::Point<int>) { ++menusAsked; };

    list.diagnosticRightClick(150, ruler + row + 20);   // under the one track
    const auto asksBelowTheTracks = menusAsked == 1;
    list.diagnosticRightClick(150, 8);                  // on the ruler
    const auto asksOnTheRuler = menusAsked == 2;
    menusAsked = 0;
    list.diagnosticRightClick(150, ruler + 20);         // on the track itself
    const auto leavesTheTrackAlone = menusAsked == 0;

    // The menu's first item makes a track, and it is the same call
    // the Track menu makes, so there is one way a track comes into being.
    const auto before = project.snapshot().tracks.size();
    project.addTrack(strings.text("track.compose"), true);
    const auto makesOne = project.snapshot().tracks.size() == before + 1;
    const auto named = strings.text("track.newHere").isNotEmpty()
        && strings.text("track.delete").isNotEmpty();

    // The second item removes the selected track.  Deleting it has to
    // move the selection somewhere real: left pointing at a track that
    // no longer exists, every "selected track" item stays enabled and
    // silently does nothing, this one included -- so a second delete
    // would look available and remove nothing.
    std::vector<TrackData> three(3);
    three[0].id = "a";
    three[1].id = "b";
    three[2].id = "c";
    const auto downwards = MainComponent::selectionAfterRemoving(three, "a") == "b"
        && MainComponent::selectionAfterRemoving(three, "b") == "c";
    // The last one has nothing after it, so the selection steps back.
    const auto backwardsAtTheEnd =
        MainComponent::selectionAfterRemoving(three, "c") == "b";
    // The only track leaves nothing to select.
    std::vector<TrackData> alone(1);
    alone[0].id = "a";
    const auto nothingLeft =
        MainComponent::selectionAfterRemoving(alone, "a").isEmpty();
    // A track that is not there at all: say so rather than inventing a
    // selection, which would move it off a perfectly good track.
    const auto leavesAStranger =
        MainComponent::selectionAfterRemoving(three, "z") == "z";

    // And it really removes it, through the model the menu calls.
    const auto standing = project.snapshot().tracks.size();
    project.removeTrack(project.snapshot().tracks.front().id);
    const auto removesOne = project.snapshot().tracks.size() == standing - 1;

    const auto ok = onTheRuler && onTheFirstRow && onTheLastRow && pastTheLastRow
        && anEmptyListIsAllSpace && asksBelowTheTracks && asksOnTheRuler
        && leavesTheTrackAlone && makesOne && named
        && downwards && backwardsAtTheEnd && nothingLeft && leavesAStranger
        && removesOne;
    std::cout << "space_below_the_tracks_is_not_a_row=" << (pastTheLastRow ? 1 : 0)
              << "|rows_are_still_rows="
              << (onTheFirstRow && onTheLastRow ? 1 : 0)
              << "|the_ruler_is_not_a_row=" << (onTheRuler ? 1 : 0)
              << "|an_empty_list_is_all_space=" << (anEmptyListIsAllSpace ? 1 : 0)
              << "|a_right_click_there_asks_for_the_menu="
              << (asksBelowTheTracks && asksOnTheRuler ? 1 : 0)
              << "|a_right_click_on_a_track_does_not="
              << (leavesTheTrackAlone ? 1 : 0)
              << "|the_item_makes_a_track=" << (makesOne && named ? 1 : 0)
              << "|deleting_removes_the_track=" << (removesOne ? 1 : 0)
              << "|the_selection_moves_to_the_next="
              << (downwards && backwardsAtTheEnd ? 1 : 0)
              << "|the_last_track_leaves_none=" << (nothingLeft ? 1 : 0)
              << "|a_track_not_there_moves_nothing=" << (leavesAStranger ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandGapMenu(const juce::StringArray& arguments, Session&)
{
    // The silence between two notes is a thing you can right-click.
    // Closing it draws the two together and pulls the rest of the
    // track forward; opening a note into it pushes the rest back.
    I18n strings;
    ProjectModel project;
    juce::String loadError;
    if (!project.load(juce::File(arguments[1].unquoted()), loadError))
    {
        std::cout << "loaded=0|error=" << loadError << std::endl;
        completeCommand(3);
        return;
    }
    const auto trackId = project.snapshot().tracks.front().id;
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1600, 900);
    roll.resized();

    const auto notesOf = [&project]
    {
        return project.snapshot().tracks.front().clips.front().notes;
    };
    const auto clipLength = [&project]
    {
        return project.snapshot().tracks.front().clips.front().durationSeconds;
    };
    const auto startOf = [&notesOf](const juce::String& id)
    {
        for (const auto& note : notesOf())
            if (note.id == id) return note.startSeconds;
        return -1.0;
    };

    // The fixture is a note every half second, each half a second
    // long, so shorten one to open a silence behind it.
    constexpr std::size_t before = 3;
    const auto beforeId = notesOf()[before].id;
    const auto nextId = notesOf()[before + 1].id;
    const auto laterId = notesOf()[before + 3].id;
    project.resizeNote(beforeId, notesOf()[before].startSeconds, 0.2);
    roll.diagnosticRefresh();
    const auto gapFrom = notesOf()[before].startSeconds + 0.2;
    const auto gapTo = startOf(nextId);
    const auto gap = gapTo - gapFrom;

    // Found by pointing at it, and only there: over a note there is
    // no gap, and neither is there past the last note.
    const auto pointAt = [&roll](double seconds)
    {
        return juce::Point<float>(
            roll.diagnosticEdgeX(seconds), roll.diagnosticNoteY(0));
    };
    const auto found = roll.diagnosticGapAt(pointAt((gapFrom + gapTo) / 2));
    const auto overANote = roll.diagnosticGapAt(
        pointAt(notesOf()[before].startSeconds + 0.1));
    const auto namesTheNeighbours = found.startsWith(beforeId + ".." + nextId);
    const auto onlyInTheSilence = overANote.isEmpty();

    // Closing it: the two notes meet and the rest of the track follows.
    const auto laterWas = startOf(laterId);
    const auto lengthWas = clipLength();
    roll.diagnosticCloseGapAt(pointAt((gapFrom + gapTo) / 2));
    roll.diagnosticRefresh();
    const auto met = std::abs(startOf(nextId) - gapFrom) < 1.0e-9;
    const auto restCameForward = std::abs(startOf(laterId)
                                          - (laterWas - gap)) < 1.0e-9;
    const auto trackShrank = std::abs(clipLength()
                                      - (lengthWas - gap)) < 1.0e-9;
    const auto beforeStayed = std::abs(startOf(beforeId)
        - notesOf()[before].startSeconds) < 1.0e-9;

    // And opening a note into a silence.  The two are touching now,
    // so one has to be reopened -- shorter than before, or shortening
    // it to the length it already has leaves them touching still.
    project.resizeNote(beforeId, startOf(beforeId), 0.1);
    roll.diagnosticRefresh();
    const auto reopenedFrom = startOf(beforeId) + 0.1;
    const auto laterBefore = startOf(laterId);
    const auto lengthBefore = clipLength();
    const auto countBefore = notesOf().size();
    const auto added = roll.diagnosticInsertNoteAt(
        pointAt(reopenedFrom + (startOf(nextId) - reopenedFrom) / 2));
    roll.diagnosticRefresh();
    const auto quarterBar = roll.diagnosticQuarterBarSeconds(beforeId);
    auto placed = added.isNotEmpty() && notesOf().size() == countBefore + 1;
    for (const auto& note : notesOf())
        if (note.id == added)
            placed = placed
                && std::abs(note.startSeconds - reopenedFrom) < 1.0e-9
                && std::abs(note.durationSeconds - quarterBar) < 1.0e-9
                && std::abs(note.midiNote
                            - notesOf()[before].midiNote) < 1.0e-6;
    const auto restWentBack = std::abs(startOf(laterId)
                                       - (laterBefore + quarterBar)) < 1.0e-9;
    const auto trackGrew = std::abs(clipLength()
                                    - (lengthBefore + quarterBar)) < 1.0e-9;

    std::cout << "names_the_neighbours=" << (namesTheNeighbours ? 1 : 0)
              << "|only_in_the_silence=" << (onlyInTheSilence ? 1 : 0)
              << "|closing_draws_them_together=" << (met ? 1 : 0)
              << "|the_rest_came_forward=" << (restCameForward ? 1 : 0)
              << "|the_track_shrank=" << (trackShrank ? 1 : 0)
              << "|what_was_in_front_stayed=" << (beforeStayed ? 1 : 0)
              << "|the_note_lands_in_the_silence=" << (placed ? 1 : 0)
              << "|the_rest_went_back=" << (restWentBack ? 1 : 0)
              << "|the_track_grew=" << (trackGrew ? 1 : 0)
              << "|gap=" << juce::String(gap, 4)
              << " quarter_bar=" << juce::String(quarterBar, 4)
              << " found=[" << found << "]" << std::endl;
    completeCommand(namesTheNeighbours && onlyInTheSilence && met
                              && restCameForward && trackShrank
                              && beforeStayed && placed && restWentBack
                              && trackGrew ? 0 : 4);
}

static void commandInsertGap(const juce::StringArray& arguments, Session&)
{
    // A silence opened in front of a note.  What was before it stays,
    // the note itself and everything after move later by the amount
    // asked for, and the track grows by it -- the inverse of the
    // timing delete, which closes one up.
    I18n strings;
    ProjectModel project;
    juce::String loadError;
    if (!project.load(juce::File(arguments[1].unquoted()), loadError))
    {
        std::cout << "loaded=0|error=" << loadError << std::endl;
        completeCommand(3);
        return;
    }
    const auto trackId = project.snapshot().tracks.front().id;
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1600, 900);
    roll.resized();

    const auto clipOf = [&project]
    {
        return project.snapshot().tracks.front().clips.front();
    };
    const auto layout = [&clipOf]
    {
        std::vector<std::pair<juce::String, double>> times;
        for (const auto& note : clipOf().notes)
            times.emplace_back(note.id, note.startSeconds);
        return times;
    };
    const auto startOf = [&clipOf](const juce::String& id)
    {
        for (const auto& note : clipOf().notes)
            if (note.id == id) return note.startSeconds;
        return -1.0;
    };

    // Not the first note, so there is something in front to hold still.
    constexpr std::size_t probe = 3;
    const auto noteId = clipOf().notes[probe].id;
    const auto before = layout();
    const auto wasDuration = clipOf().durationSeconds;
    const auto at = startOf(noteId);

    // Offered in every UTAU mode, and nowhere else.
    auto offeredEverywhere = true;
    for (const auto mode : { UtauMode::classic, UtauMode::jie, UtauMode::mou })
    {
        project.setTrackUtauMode(trackId, mode);
        roll.diagnosticRefresh();
        offeredEverywhere = offeredEverywhere
            && roll.diagnosticGapItemsEnabled(noteId);
    }
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::world);
    roll.diagnosticRefresh();
    offeredEverywhere = offeredEverywhere
        && !roll.diagnosticGapItemsEnabled(noteId);
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    roll.diagnosticRefresh();

    // The one-click amount is a quarter bar, and the dialog counts in
    // 128ths of a quarter note: a quarter bar of 4/4 is 128 of them.
    const auto unit = roll.diagnosticGapUnitSeconds(noteId);
    const auto quarterBar = roll.diagnosticQuarterBarSeconds(noteId);
    const auto unitsPerQuarterBar = quarterBar / unit;
    const auto unitsAreRight = std::abs(unitsPerQuarterBar - 128.0) < 1.0e-6;

    project.insertGapBeforeNote(noteId, quarterBar);
    auto beforeHeld = true, fromHereMoved = true;
    for (const auto& entry : before)
    {
        const auto now = startOf(entry.first);
        const auto want = entry.second >= at - 1.0e-9
            ? entry.second + quarterBar : entry.second;
        (entry.second >= at - 1.0e-9 ? fromHereMoved : beforeHeld)
            = (entry.second >= at - 1.0e-9 ? fromHereMoved : beforeHeld)
              && std::abs(now - want) < 1.0e-9;
    }
    const auto sameCount = layout().size() == before.size();
    const auto grew = std::abs(clipOf().durationSeconds
                               - (wasDuration + quarterBar)) < 1.0e-9;

    // And a length given in units lands on exactly that many.
    const auto second = clipOf().notes[probe].id;
    const auto beforeUnits = startOf(second);
    project.insertGapBeforeNote(second, 5 * unit);
    const auto byUnits = std::abs(startOf(second)
                                  - (beforeUnits + 5 * unit)) < 1.0e-9;
    // Nothing is inserted for a length of nothing.
    const auto settled = startOf(second);
    project.insertGapBeforeNote(second, 0.0);
    const auto zeroIsInert = std::abs(startOf(second) - settled) < 1.0e-9;

    std::cout << "offered_in_every_utau_mode=" << (offeredEverywhere ? 1 : 0)
              << "|unit_is_a_128th_of_a_quarter=" << (unitsAreRight ? 1 : 0)
              << "|before_it_held=" << (beforeHeld ? 1 : 0)
              << "|from_there_on_moved=" << (fromHereMoved ? 1 : 0)
              << "|no_note_added_or_lost=" << (sameCount ? 1 : 0)
              << "|the_track_grew=" << (grew ? 1 : 0)
              << "|a_length_in_units_lands=" << (byUnits ? 1 : 0)
              << "|zero_does_nothing=" << (zeroIsInert ? 1 : 0)
              << "|unit=" << juce::String(unit, 6)
              << " quarter_bar=" << juce::String(quarterBar, 6)
              << " units_per_quarter_bar="
              << juce::String(unitsPerQuarterBar, 3)
              << std::endl;
    completeCommand(offeredEverywhere && unitsAreRight
                              && beforeHeld && fromHereMoved
                              && sameCount && grew && byUnits
                              && zeroIsInert ? 0 : 4);
}

static void commandRippleDelete(const juce::StringArray& arguments, Session&)
{
    // Deleting a note along with the time it took up: what followed
    // moves back to meet what came before, and the clip loses that
    // much length.  The inverse of pasting a phrase in, and what
    // undoes one.
    I18n cutStrings;
    ProjectModel cutProject;
    juce::String cutError;
    if (!cutProject.load(juce::File(arguments[1].unquoted()), cutError))
    {
        std::cout << "loaded=0|error=" << cutError << std::endl;
        completeCommand(3);
        return;
    }
    const auto firstClip = [&cutProject]
    {
        return cutProject.snapshot().tracks.front().clips.front();
    };
    const auto clip = firstClip();
    const auto clipDuration = clip.durationSeconds;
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
            if (note.id == id) return note.startSeconds;
        return -1.0;
    };
    const auto before = layout();
    // Notes are half a second each from zero.  Take the two at 1.5 and
    // 2.0, so the stretch removed is a whole second.
    juce::String cutA, cutB, ahead, behind;
    for (const auto& entry : before)
    {
        if (std::abs(entry.second - 1.5) < 1.0e-9) cutA = entry.first;
        if (std::abs(entry.second - 2.0) < 1.0e-9) cutB = entry.first;
        if (std::abs(entry.second - 2.5) < 1.0e-9) ahead = entry.first;
        if (std::abs(entry.second - 1.0) < 1.0e-9) behind = entry.first;
    }
    const auto behindStart = startOf(behind);
    cutProject.removeNotesRippling({ cutA, cutB });
    const auto after = layout();

    const auto span = 1.0;
    const auto gone = startOf(cutA) < 0.0 && startOf(cutB) < 0.0;
    const auto twoFewer = after.size() == before.size() - 2;
    // What followed has closed up against what came before.
    const auto closedUp = ahead.isNotEmpty()
        && std::abs(startOf(ahead) - (2.5 - span)) < 1.0e-9;
    const auto behindStayed = behind.isNotEmpty()
        && std::abs(startOf(behind) - behindStart) < 1.0e-9;
    // Everything after moved by the same amount, not just the first.
    auto allShifted = true;
    for (const auto& entry : before)
    {
        if (entry.first == cutA || entry.first == cutB) continue;
        const auto now = startOf(entry.first);
        const auto want = entry.second >= 2.5 - 1.0e-9
            ? entry.second - span : entry.second;
        allShifted = allShifted && std::abs(now - want) < 1.0e-9;
    }
    const auto shorter = firstClip().durationSeconds
        <= clipDuration - span + 1.0e-9;

    std::cout << "notes_before=" << before.size()
              << "|notes_after=" << after.size()
              << "|clip=" << juce::String(clipDuration, 3) << "->"
              << juce::String(firstClip().durationSeconds, 3)
              << "|deleted=" << (gone ? 1 : 0)
              << "|two_fewer=" << (twoFewer ? 1 : 0)
              << "|closed_up=" << (closedUp ? 1 : 0)
              << "|before_it_stayed=" << (behindStayed ? 1 : 0)
              << "|all_after_moved_alike=" << (allShifted ? 1 : 0)
              << "|clip_shorter=" << (shorter ? 1 : 0) << std::endl;
    completeCommand(
        gone && twoFewer && closedUp && behindStayed && allShifted
            && shorter && before.size() > 10 ? 0 : 4);
}

static void commandVerticalDrag(const juce::StringArray& arguments, Session&)
{
    // A note that does not sit on the grid -- because the piece was
    // played in, or the unit was changed afterwards -- must not be
    // pulled onto it just because its pitch was adjusted.
    I18n upStrings;
    ProjectModel upProject;
    juce::String upError;
    if (!upProject.load(juce::File(arguments[1].unquoted()), upError))
    {
        std::cout << "loaded=0|error=" << upError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent upRoll(upProject, upStrings);
    upRoll.setBounds(0, 0, 1600, 900);
    upRoll.resized();
    // The last note: the ones before it are hemmed in by their
    // neighbours, and a nudge that never lands leaves the test with
    // nothing to prove.
    const auto probe = upProject.snapshot()
        .tracks.front().clips.front().notes.size() - 1;
    const auto noteId = upProject.snapshot()
        .tracks.front().clips.front().notes[probe].id;
    const auto startedAt = upProject.snapshot()
        .tracks.front().clips.front().notes[probe].startSeconds;
    // Off the grid by a hair, which is the whole point of the test.
    constexpr auto nudge = 0.013;
    upProject.moveUtauNotes({ noteId }, nudge, 0);
    upRoll.diagnosticRefresh();
    const auto noteNow = [&]
    {
        const auto& note = upProject.snapshot()
            .tracks.front().clips.front().notes[probe];
        return std::pair<double, float> { note.startSeconds, note.midiNote };
    };
    const auto before = noteNow();
    const auto reallyOffGrid = std::abs(before.first - startedAt - nudge) < 1.0e-9;
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto block = upRoll.diagnosticHitBounds(probe);
    const auto at = block.getCentre();
    const auto press = [&](juce::Point<float> where)
    {
        return juce::MouseEvent(source, where,
            juce::ModifierKeys::leftButtonModifier,
            juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
            &upRoll, &upRoll, juce::Time::getCurrentTime(), at,
            juce::Time::getCurrentTime(), 1, true);
    };
    // Straight down, three rows or so.
    upRoll.mouseDown(press(at));
    upRoll.mouseDrag(press(at + juce::Point<float>(0.0f, 60.0f)));
    const auto verticalDelta = upRoll.diagnosticPreviewMoveDelta();
    upRoll.mouseUp(press(at + juce::Point<float>(0.0f, 60.0f)));
    const auto after = noteNow();

    // Sideways as well, where snapping is still wanted: checked on the
    // preview, since whether the move can be committed depends on the
    // neighbours rather than on the rule under test.
    const auto sideways = upRoll.diagnosticHitBounds(probe).getCentre();
    const auto press2 = [&](juce::Point<float> where)
    {
        return juce::MouseEvent(source, where,
            juce::ModifierKeys::leftButtonModifier,
            juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
            &upRoll, &upRoll, juce::Time::getCurrentTime(), sideways,
            juce::Time::getCurrentTime(), 1, true);
    };
    upRoll.mouseDown(press2(sideways));
    upRoll.mouseDrag(press2(sideways + juce::Point<float>(60.0f, 0.0f)));
    const auto sidewaysDelta = upRoll.diagnosticPreviewMoveDelta();
    upRoll.mouseUp(press2(sideways + juce::Point<float>(60.0f, 0.0f)));

    const auto stayedInTime = std::abs(after.first - before.first) < 1.0e-9
        && std::abs(verticalDelta) < 1.0e-12;
    const auto pitchChanged = after.second != before.second;
    const auto sidewaysStillSnaps = std::abs(sidewaysDelta) > 1.0e-6;
    std::cout << "start=" << before.first << "->" << after.first
              << "|midi=" << before.second << "->" << after.second
              << "|vertical_delta=" << verticalDelta
              << "|sideways_delta=" << sidewaysDelta
              << "|stayed_in_time=" << (stayedInTime ? 1 : 0)
              << "|pitch_changed=" << (pitchChanged ? 1 : 0)
              << "|sideways_still_snaps=" << (sidewaysStillSnaps ? 1 : 0)
              << "|really_off_grid=" << (reallyOffGrid ? 1 : 0)
              << std::endl;
    completeCommand(
        reallyOffGrid && stayedInTime && pitchChanged
            && sidewaysStillSnaps ? 0 : 4);
}

static void commandScrollSync(const juce::StringArray& arguments, Session&)
{
    // The ruler and the roll are scrolled together, and while playing
    // both are pointed at the playhead.  That only works if a place in
    // the piece means the same thing to both: they measure from
    // different origins -- the roll starts 58 pixels in, behind the
    // keyboard -- and one slider drives both scales, so the scales
    // have to move together too.
    I18n syncStrings;
    ProjectModel syncProject;
    juce::String syncError;
    if (!syncProject.load(juce::File(arguments[1].unquoted()), syncError))
    {
        std::cout << "loaded=0|error=" << syncError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent syncRoll(syncProject, syncStrings);
    TimelineComponent syncRuler(syncProject);
    syncRoll.setBounds(0, 0, 1600, 900);
    syncRuler.setBounds(0, 0, 1600, 200);
    auto scalesAgree = true;
    auto roundTrips = true;
    auto mirrorHolds = true;
    auto rawCopyWouldBeWrong = false;
    juce::String detail;
    for (const auto zoom : { 140.0f, 600.0f, 2000.0f, 8000.0f })
    {
        syncRoll.setPixelsPerSecond(zoom);
        syncRuler.setPixelsPerSecond(zoom);
        constexpr auto when = 10.0;
        // A second of piece has to be the same number of pixels wide
        // in both, or nothing can translate between them.  The ruler
        // used to stop at 600 while the roll went on to 8000.
        const auto rollSpan = syncRoll.pixelForSeconds(when + 1.0)
            - syncRoll.pixelForSeconds(when);
        const auto rulerSpan = syncRuler.pixelForSeconds(when + 1.0)
            - syncRuler.pixelForSeconds(when);
        if (rollSpan != rulerSpan)
        {
            scalesAgree = false;
            detail += "zoom " + juce::String(zoom) + ": "
                + juce::String(rollSpan) + " vs " + juce::String(rulerSpan) + "; ";
        }
        // And the same instant sits at a different pixel in each, so
        // handing one's scroll position to the other unconverted --
        // which is what used to happen -- cannot be right.
        if (syncRoll.pixelForSeconds(when) != syncRuler.pixelForSeconds(when))
            rawCopyWouldBeWrong = true;
        if (std::abs(syncRoll.secondsForPixel(
                syncRoll.pixelForSeconds(when)) - when) > 0.001
            || std::abs(syncRuler.secondsForPixel(
                syncRuler.pixelForSeconds(when)) - when) > 0.001)
            roundTrips = false;
        // Putting the ruler on the roll's instant and reading it back
        // has to land where it started.  Drifting a pixel each time
        // would have the two creeping apart while playing, with the
        // follow forever correcting them.
        for (const auto pixel : { 58, 500, 5000, 50000 })
        {
            const auto mirrored = syncRuler.pixelForSeconds(
                syncRoll.secondsForPixel(pixel));
            const auto back = syncRoll.pixelForSeconds(
                syncRuler.secondsForPixel(mirrored));
            if (std::abs(back - pixel) > 1) mirrorHolds = false;
        }
    }
    std::cout << "scales_agree=" << (scalesAgree ? 1 : 0)
              << "|round_trips=" << (roundTrips ? 1 : 0)
              << "|mirror_holds=" << (mirrorHolds ? 1 : 0)
              << "|raw_pixel_copy_would_be_wrong="
              << (rawCopyWouldBeWrong ? 1 : 0)
              << (detail.isEmpty() ? juce::String() : "|detail=" + detail)
              << std::endl;
    completeCommand(
        scalesAgree && roundTrips && mirrorHolds
            && rawCopyWouldBeWrong ? 0 : 4);
}

static void commandEditFollow(const juce::StringArray& arguments, Session&)
{
    // The playhead follows where an edit begins, so that it is always
    // worth looking at and a zoom has something real to hold still.
    // A right click is asking a question, not editing, and must leave
    // it where it was.
    I18n followStrings;
    ProjectModel followProject;
    juce::String followError;
    if (!followProject.load(juce::File(arguments[1].unquoted()), followError))
    {
        std::cout << "loaded=0|error=" << followError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent followRoll(followProject, followStrings);
    followRoll.setBounds(0, 0, 1600, 900);
    followRoll.resized();
    followRoll.diagnosticRefresh();
    auto reported = -1.0;
    auto calls = 0;
    followRoll.onEditPosition = [&](double seconds)
    {
        reported = seconds;
        ++calls;
    };
    const auto block = followRoll.diagnosticHitBounds(4);
    const auto at = block.getCentre();
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto press = [&](juce::ModifierKeys mods)
    {
        return juce::MouseEvent(source, at, mods,
            juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
            &followRoll, &followRoll, juce::Time::getCurrentTime(), at,
            juce::Time::getCurrentTime(), 1, false);
    };
    followRoll.mouseDown(press(juce::ModifierKeys::leftButtonModifier));
    const auto afterLeft = reported;
    const auto leftCalls = calls;
    followRoll.mouseUp(press(juce::ModifierKeys::leftButtonModifier));
    reported = -1.0;
    followRoll.mouseDown(press(juce::ModifierKeys::rightButtonModifier));
    const auto rightCalls = calls - leftCalls;
    followRoll.mouseUp(press(juce::ModifierKeys::rightButtonModifier));

    // Drawing a box round some notes chooses them, not a place.  The
    // playhead is put back where it stood, or the next paste lands at
    // the corner the box was started from.
    constexpr auto settled = 5.5;
    followRoll.setPlayheadSeconds(settled);
    const auto empty = juce::Point<float>(
        followRoll.diagnosticHitBounds(4).getX() - 40.0f, 860.0f);
    const auto sweep = [&](juce::Point<float> where, bool dragged)
    {
        return juce::MouseEvent(source, where,
            juce::ModifierKeys::leftButtonModifier,
            juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
            &followRoll, &followRoll, juce::Time::getCurrentTime(), empty,
            juce::Time::getCurrentTime(), 1, dragged);
    };
    reported = -1.0;
    followRoll.mouseDown(sweep(empty, false));
    const auto duringSweep = reported;
    followRoll.mouseDrag(sweep(empty + juce::Point<float>(320.0f, -120.0f), true));
    followRoll.mouseUp(sweep(empty + juce::Point<float>(320.0f, -120.0f), true));
    const auto afterSweep = reported;
    // A press that never became a box is still someone putting the
    // playhead down, and keeps where it was put.
    reported = -1.0;
    followRoll.mouseDown(sweep(empty, false));
    followRoll.mouseUp(sweep(empty, false));
    const auto afterTap = reported;

    const auto sweepMoved = std::abs(duringSweep - settled) > 0.01;
    const auto sweepGaveItBack = std::abs(afterSweep - settled) < 1.0e-9;
    const auto tapKeptIt = std::abs(afterTap - duringSweep) < 1.0e-9;
    // Where the roll itself says that pixel is, so the check does not
    // quietly repeat the conversion under test.
    const auto expected = followRoll.secondsForPixel(
        static_cast<int>(std::lround(at.x)));
    const auto followed = leftCalls == 1
        && std::abs(afterLeft - expected) < 0.002;
    std::cout << "pressed_at_px=" << at.x
              << "|expected_seconds=" << expected
              << "|reported_seconds=" << afterLeft
              << "|left_calls=" << leftCalls
              << "|right_calls=" << rightCalls
              << "|sweep_moved_it=" << (sweepMoved ? 1 : 0)
              << "|sweep_gave_it_back=" << (sweepGaveItBack ? 1 : 0)
              << "|tap_kept_it=" << (tapKeptIt ? 1 : 0)
              << "|followed_the_edit=" << (followed ? 1 : 0)
              << "|right_click_left_it=" << (rightCalls == 0 ? 1 : 0)
              << std::endl;
    completeCommand(
        followed && rightCalls == 0 && sweepMoved && sweepGaveItBack
            && tapKeptIt ? 0 : 4);
}

static void commandNoteDragThreshold(const juce::StringArray& arguments, Session&)
{
    // Placing a lyric means double clicking a note, and a press that
    // shifts by a pixel or two on the way must leave it alone.  A real
    // drag still has to move it, or the guard would just be a way of
    // breaking the editor.
    I18n gateStrings;
    ProjectModel gateProject;
    juce::String gateError;
    if (!gateProject.load(juce::File(arguments[1].unquoted()), gateError))
    {
        std::cout << "loaded=0|error=" << gateError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent gateRoll(gateProject, gateStrings);
    gateRoll.setBounds(0, 0, 1600, 900);
    gateRoll.resized();
    gateRoll.diagnosticRefresh();
    // Pressed one pixel inside the bottom edge of the block, which is
    // where the failure actually lives: rounding the cursor to a row
    // means a couple of pixels of hand shake lands on the next pitch.
    // The notes here abut, so sideways is not a fair test -- the model
    // refuses a move that would collide -- and the gate is the same
    // code either way.
    const auto block = gateRoll.diagnosticHitBounds(2);
    const auto centre = juce::Point<float>(block.getCentreX(),
                                           block.getBottom() - 1.0f);
    const auto startOf = [&gateProject]
    {
        const auto snapshot = gateProject.snapshot();
        return snapshot.tracks.front().clips.front().notes[2].startSeconds;
    };
    const auto midiOf = [&gateProject]
    {
        const auto snapshot = gateProject.snapshot();
        return snapshot.tracks.front().clips.front().notes[2].midiNote;
    };
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto press = [&](juce::Point<float> at, juce::Point<float> from,
                           int clicks, bool dragged)
    {
        return juce::MouseEvent(source, at, juce::ModifierKeys::leftButtonModifier,
            juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
            &gateRoll, &gateRoll, juce::Time::getCurrentTime(), from,
            juce::Time::getCurrentTime(), clicks, dragged);
    };
    const auto gesture = [&](juce::Point<float> travel)
    {
        gateRoll.mouseDown(press(centre, centre, 1, false));
        gateRoll.mouseDrag(press(centre + travel, centre, 1, true));
        gateRoll.mouseUp(press(centre + travel, centre, 1, true));
    };
    const auto beforeStart = startOf();
    const auto beforeMidi = midiOf();
    gesture({ 2.0f, 3.0f });
    const auto afterWobbleStart = startOf();
    const auto afterWobbleMidi = midiOf();
    gesture({ 0.0f, 60.0f });
    const auto afterDragMidi = midiOf();
    const auto held = std::abs(afterWobbleStart - beforeStart) < 1.0e-9
        && afterWobbleMidi == beforeMidi;
    const auto moved = afterDragMidi != beforeMidi;
    std::cout << "start=" << beforeStart
              << "|after_wobble_start=" << afterWobbleStart
              << "|midi=" << beforeMidi
              << "|after_wobble_midi=" << afterWobbleMidi
              << "|after_drag_midi=" << afterDragMidi
              << "|wobble_ignored=" << (held ? 1 : 0)
              << "|real_drag_moved=" << (moved ? 1 : 0) << std::endl;
    completeCommand(held && moved ? 0 : 4);
}

static void commandRollDrag(const juce::StringArray& arguments, Session&)
{
    // Two things a partial repaint can get wrong: leaving the old
    // drawing behind, and hit regions going stale now that they are no
    // longer rebuilt by every paint.  Both are checked here.
    I18n dragStrings;
    ProjectModel dragProject;
    juce::String dragError;
    if (!dragProject.load(juce::File(arguments[1].unquoted()), dragError))
    {
        std::cout << "loaded=0|error=" << dragError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent dragRoll(dragProject, dragStrings);
    dragRoll.setBounds(0, 0, 1600, 900);
    dragRoll.resized();
    dragRoll.setShowEnvelope(true);
    dragRoll.diagnosticRefresh();
    // Never painted at this point: if the hits were still built by the
    // paint these would be empty, and every click would miss.
    const auto notes = dragRoll.diagnosticNotes();
    const auto hitsBeforePaint = dragRoll.diagnosticHitCount();
    // The first note starts at zero, where every zoom puts it at the
    // same pixel; ask about one that has somewhere to move.
    const auto xAtDefaultZoom = dragRoll.diagnosticHitX(3);
    dragRoll.setPixelsPerSecond(600.0f);
    const auto xAtCloseZoom = dragRoll.diagnosticHitX(3);
    dragRoll.setPixelsPerSecond(140.0f);

    const auto paintClipped = [&dragRoll](juce::Image& target,
                                          juce::Rectangle<int> area)
    {
        juce::Graphics g(target);
        g.reduceClipRegion(area);
        dragRoll.paintEntireComponent(g, true);
    };
    juce::Image partial(juce::Image::ARGB, 1600, 900, true);
    juce::Image whole(juce::Image::ARGB, 1600, 900, true);
    const auto full = juce::Rectangle<int>(0, 0, 1600, 900);
    paintClipped(partial, full);
    paintClipped(whole, full);

    // Take hold of a note near its left edge and drag it to the right,
    // which is the case where the note ends up furthest from the
    // cursor and so the band has to reach furthest.
    const auto target = notes.size() > 2 ? notes[2].id : juce::String();
    const auto delta = 0.9;
    dragRoll.diagnosticBeginMoveDrag(target, delta);
    const auto cursor = 58.0f + static_cast<float>(
        (notes.size() > 2 ? notes[2].start : 0.0) + delta) * 140.0f;
    const auto area = dragRoll.diagnosticDragRepaintArea(cursor);
    { juce::Graphics g(whole); dragRoll.paintEntireComponent(g, true); }
    // Narrowing the clip nudges the rasteriser on its own, so the band
    // is measured against wider and wider versions of itself.  Noise
    // stays flat as the band grows; a band that was too small does not.
    auto worstApart = 0;
    const auto staleAgainst = [&](juce::Rectangle<int> clip, double baseDelta,
                                  int& minX, int& maxX)
    {
        juce::Image probe(juce::Image::ARGB, 1600, 900, true);
        { juce::Graphics g(probe); g.reduceClipRegion(full);
          dragRoll.diagnosticBeginMoveDrag(target, baseDelta);
          dragRoll.paintEntireComponent(g, true);
          dragRoll.diagnosticBeginMoveDrag(target, delta); }
        paintClipped(probe, clip);
        auto count = 0;
        minX = 1600; maxX = -1;
        for (int y = 0; y < 900; ++y)
            for (int x = 0; x < 1600; ++x)
            {
                const auto left = probe.getPixelAt(x, y);
                const auto right = whole.getPixelAt(x, y);
                // The pitch line is one path down the length of the
                // piece, so moving a note changes the path and the
                // painter can lay it down a step of antialiasing
                // differently at vertices far from the note -- three
                // pixels of it here, 9 of 255 in one channel, on a
                // hundred-note project.  Clipping alone was measured
                // to change nothing at all, so the floor is not the
                // clip; it is the path.  A band that really missed
                // something leaves a piece of a note behind, which is
                // nothing like this: it differs by whole colours.
                const auto apart = std::max({
                    std::abs(left.getRed() - right.getRed()),
                    std::abs(left.getGreen() - right.getGreen()),
                    std::abs(left.getBlue() - right.getBlue()),
                    std::abs(left.getAlpha() - right.getAlpha()) });
                worstApart = std::max(worstApart, static_cast<int>(apart));
                if (apart > 24)
                {
                    ++count;
                    minX = std::min(minX, x); maxX = std::max(maxX, x);
                }
            }
        return count;
    };
    auto minX = 0, maxX = 0;
    const auto trails = staleAgainst(area, 0.0, minX, maxX);
    auto wideMinX = 0, wideMaxX = 0;
    const auto trailsWider = staleAgainst(area.expanded(256, 0), 0.0,
                                          wideMinX, wideMaxX);
    const auto timeClipped = [&](juce::Rectangle<int> clip)
    {
        juce::Image probe(juce::Image::ARGB, 1600, 900, true);
        const auto started = juce::Time::getHighResolutionTicks();
        for (int index = 0; index < 5; ++index) paintClipped(probe, clip);
        return juce::Time::highResolutionTicksToSeconds(
            juce::Time::getHighResolutionTicks() - started) * 1000.0 / 5.0;
    };
    std::cout << "notes=" << notes.size()
              << "|paint_full_ms=" << timeClipped(full)
              << "|paint_band_ms=" << timeClipped(area)
              << "|hits_before_any_paint=" << hitsBeforePaint
              << "|hit_x_140=" << xAtDefaultZoom
              << "|hit_x_600=" << xAtCloseZoom
              << "|band=" << area.getX() << ".." << area.getRight()
              << "|trail_pixels=" << trails
              << "|worst_channel_apart=" << worstApart
              << "|trail_box=" << minX << ".." << maxX
              << "|trail_pixels_band_plus_256=" << trailsWider
              << std::endl;
    // The band is right when repainting only it leaves nothing behind
    // that a full repaint would have changed -- allowing for the clip
    // noise measured above, which is there whatever the band covers.
    completeCommand(
        hitsBeforePaint == notes.size() && trails == 0 ? 0 : 4);
}

static void commandPlayheadBand(const juce::StringArray& arguments, Session&)
{
    // The playhead is a one pixel line, and repainting the whole roll
    // for it thirty times a second is a full window repaint per tick.
    // It repaints its own strip instead -- which has to cover where the
    // line was as well as where it is going, or the old one stays.
    I18n bandStrings;
    ProjectModel bandProject;
    juce::String bandError;
    if (!bandProject.load(juce::File(arguments[1].unquoted()), bandError))
    {
        std::cout << "loaded=0|error=" << bandError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent bandRoll(bandProject, bandStrings);
    bandRoll.setBounds(0, 0, 1600, 900);
    bandRoll.resized();
    bandRoll.diagnosticRefresh();
    const auto full = juce::Rectangle<int>(0, 0, 1600, 900);
    const auto paintInto = [&bandRoll](juce::Image& target,
                                       juce::Rectangle<int> clip)
    {
        juce::Graphics g(target);
        g.reduceClipRegion(clip);
        bandRoll.paintEntireComponent(g, true);
    };
    // Both instants are on screen, so no edge mark is drawn in either
    // and the strip is the whole of what changes.
    bandRoll.setPlayheadSeconds(2.0);
    juce::Image partial(juce::Image::ARGB, 1600, 900, true);
    paintInto(partial, full);
    bandRoll.setPlayheadSeconds(3.0);
    const auto band = bandRoll.diagnosticPlayheadBand();
    paintInto(partial, band);
    juce::Image whole(juce::Image::ARGB, 1600, 900, true);
    paintInto(whole, full);
    auto stale = 0;
    for (int y = 0; y < 900; ++y)
        for (int x = 0; x < 1600; ++x)
            if (partial.getPixelAt(x, y) != whole.getPixelAt(x, y)) ++stale;
    // A strip, not the window: repainting everything would pass the
    // check above while being the thing that was wrong.
    const auto narrow = band.getWidth() < 400;
    std::cout << "band=" << band.getX() << ".." << band.getRight()
              << "|stale_pixels=" << stale
              << "|covers_the_move=" << (stale == 0 ? 1 : 0)
              << "|stays_a_strip=" << (narrow ? 1 : 0) << std::endl;
    completeCommand(stale == 0 && narrow ? 0 : 4);
}

static void commandRollCull(const juce::StringArray& arguments, Session&)
{
    // Skipping a note that is off screen must change nothing that is
    // on screen.  The same strip is painted twice: once with the clip
    // set to the window, which culls, and once with a clip wide enough
    // that nothing in the strip is culled at all.  The two have to
    // agree pixel for pixel.
    I18n cullStrings;
    ProjectModel cullProject;
    juce::String cullError;
    if (!cullProject.load(juce::File(arguments[1].unquoted()), cullError))
    {
        std::cout << "loaded=0|error=" << cullError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent cullRoll(cullProject, cullStrings);
    cullRoll.setBounds(0, 0, 1600, 900);
    cullRoll.resized();
    cullRoll.setShowEnvelope(true);
    // The canvas only grows to the length of the piece once the layout
    // has been built; without this both paints share one clip and the
    // comparison proves nothing.
    cullRoll.diagnosticRefresh();
    // Optional output directory, left edge in seconds, centre MIDI note and zoom.
    // A stale source-time projection often only reaches the viewport late in a song.
    const bool capture = arguments.size() >= 5;
    juce::Point<int> origin;
    if (capture)
    {
        const auto data = cullProject.readSnapshot();
        if (data->lastActiveTrackId.isNotEmpty()) cullRoll.setFocusedTrack(data->lastActiveTrackId);
        cullRoll.setPixelsPerSecond(arguments.size() > 5 ? arguments[5].getFloatValue() : 60.f);
        cullRoll.setRowHeight(40.f);
        cullRoll.diagnosticRefresh();
        origin.x = juce::roundToInt(cullRoll.diagnosticEdgeX(arguments[3].getDoubleValue()));
        origin.y = juce::roundToInt(cullRoll.diagnosticYForMidi(arguments[4].getFloatValue())) - 450;
    }
    const auto paintInto = [&cullRoll, origin, capture](int width)
    {
        juce::Image image(juce::Image::ARGB, width, 900, true);
        juce::Graphics g(image);
        if (capture)
        {
            g.fillAll(Palette::graphBackground);
            g.setOrigin(-origin.x, -origin.y);
        }
        cullRoll.paintEntireComponent(g, true);
        return image;
    };
    const auto compare = [](const juce::Image& left, const juce::Image& right)
    {
        auto differing = 0;
        for (int y = 0; y < 900; ++y)
            for (int x = 0; x < 1600; ++x)
                if (left.getPixelAt(x, y) != right.getPixelAt(x, y)) ++differing;
        return differing;
    };
    const auto culled = paintInto(1600);
    // The clip width itself nudges the rasteriser, so comparing a
    // narrow paint with a wide one cannot separate a skipped note from
    // an antialiased edge.  Same width, culling switched off, is the
    // only pair where the skip is the sole variable.
    const auto timePaint = [&paintInto]
    {
        const auto started = juce::Time::getHighResolutionTicks();
        for (int index = 0; index < 3; ++index) paintInto(1600);
        return juce::Time::highResolutionTicksToSeconds(
            juce::Time::getHighResolutionTicks() - started) * 1000.0 / 3.0;
    };
    const auto withCull = timePaint();
    cullRoll.diagnosticSetCulling(false);
    const auto uncelled = paintInto(1600);
    const auto withoutCull = timePaint();
    cullRoll.diagnosticSetCulling(true);
    const auto differing = compare(culled, uncelled);
    // A zero above proves nothing unless the switch does something, so
    // the cost with and without it is reported beside the difference.
    std::cout << "notes=" << cullRoll.diagnosticNotes().size()
              << "|canvas=" << cullRoll.getWidth()
              << "|same_width_control=" << compare(culled, paintInto(1600))
              << "|culled_vs_uncelled=" << differing
              << "|paint_culled_ms=" << withCull
              << "|paint_uncelled_ms=" << withoutCull
              << std::endl;
    if (capture)
    {
        const juce::File directory(arguments[2].unquoted());
        directory.createDirectory();
        const auto write = [&](const juce::Image& image, const char* name)
        {
            auto stream = directory.getChildFile(name).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed()) return false;
            return juce::PNGImageFormat().writeImageToStream(image, *stream);
        };
        if (!write(culled, "viewport.png") || !write(uncelled, "full-paint.png"))
        { completeCommand(5); return; }
    }
    completeCommand(differing == 0 ? 0 : 4);
}

static void commandRollTiming(const juce::StringArray& arguments, Session&)
{
    // What the editor costs per edit and per frame, off screen.  The
    // paint is clipped to a window-sized image so off-screen notes
    // count for as little here as they do on screen.
    I18n timingStrings;
    ProjectModel timingProject;
    juce::String timingError;
    if (!timingProject.load(juce::File(arguments[1].unquoted()), timingError))
    {
        std::cout << "loaded=0|error=" << timingError << std::endl;
        completeCommand(3);
        return;
    }
    const auto repeats = arguments.size() >= 3
        ? std::max(1, arguments[2].getIntValue()) : 5;
    PianoRollComponent timingRoll(timingProject, timingStrings);
    timingRoll.setBounds(0, 0, 1600, 900);
    timingRoll.resized();
    if (arguments.size() >= 4 && arguments[3].getIntValue() != 0)
        timingRoll.setShowEnvelope(true);
    const auto noteCount = timingRoll.diagnosticNotes().size();
    const auto elapsed = [](juce::int64 from)
    {
        return juce::Time::highResolutionTicksToSeconds(
            juce::Time::getHighResolutionTicks() - from) * 1000.0;
    };
    auto started = juce::Time::getHighResolutionTicks();
    for (int index = 0; index < repeats; ++index) timingRoll.diagnosticRefresh();
    const auto layoutMs = elapsed(started) / repeats;
    juce::Image canvas(juce::Image::ARGB, 1600, 900, true);
    started = juce::Time::getHighResolutionTicks();
    for (int index = 0; index < repeats; ++index)
    {
        juce::Graphics g(canvas);
        timingRoll.paintEntireComponent(g, true);
    }
    const auto paintMs = elapsed(started) / repeats;
    std::cout << "notes=" << noteCount
              << "|canvas=" << timingRoll.getWidth() << "x" << timingRoll.getHeight()
              << "|layout_ms=" << layoutMs
              << "|paint_ms=" << paintMs << std::endl;
    if (arguments.contains("--pan"))
    {
        juce::Viewport viewport;
        viewport.setSize(1280, 500);
        viewport.setViewedComponent(&timingRoll, false);
        timingRoll.setShowOriginalPitchLine(false);
        juce::Image window(juce::Image::ARGB, 1280, 500, true);
        for (double start : {22., 48., 545.})
        {
            std::vector<double> frames;
            for (int i = 0; i < 16; ++i)
            {
                const auto x = juce::roundToInt(timingRoll.diagnosticEdgeX(start + i * .18)) - 58;
                const auto y = timingRoll.viewPixelForMidi(76.);
                const auto begin = juce::Time::getHighResolutionTicks();
                viewport.setViewPosition(x, y);
                juce::Graphics g(window);
                g.setOrigin(-viewport.getViewPositionX(), -viewport.getViewPositionY());
                timingRoll.paintEntireComponent(g, true);
                frames.push_back(elapsed(begin));
            }
            std::sort(frames.begin(), frames.end());
            std::cout << "pan_seconds=" << start << "|p50_ms=" << frames[7]
                      << "|p95_ms=" << frames[15] << "|frames=" << frames.size() << std::endl;
        }
        viewport.setViewedComponent(nullptr);
    }
    scheduleCommandQuit();
}

static void commandPianoRoll(const juce::StringArray& arguments, Session&)
{
    // Builds the roll off screen for a saved project and reports what
    // each note ended up with.  Reaching it through a window needs a
    // mouse, which left this geometry unverifiable.
    I18n rollStrings;
    ProjectModel rollProject;
    juce::String rollError;
    if (!rollProject.load(juce::File(arguments[1].unquoted()), rollError))
    {
        std::cout << "loaded=0\nerror=" << rollError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent roll(rollProject, rollStrings);
    roll.setBounds(0, 0, 1600, 900);
    roll.resized();
    // Optional: apply an envelope preset to every note first, so the
    // shape the toolbar buttons write can be measured.
    if (arguments.size() >= 5)
    {
        roll.selectAllNotes();
        const auto applied = roll.applyEnvelopePreset(arguments[2].getDoubleValue() / 1000.0,
                                 arguments[3].getDoubleValue() / 1000.0,
                                 static_cast<float>(arguments[4].getDoubleValue()));
        // The model announces changes asynchronously and nothing is
        // pumping a message loop here, so bring the roll up to date.
        roll.diagnosticRefresh();
        std::cout << "preset_applied=" << applied << '\n';
    }
    std::cout << "loaded=1\n";
    for (const auto& note : roll.diagnosticNotes())
    {
        std::cout << "note=" << note.label
                  << " utau=" << (note.utau ? 1 : 0)
                  << " nominal=" << note.start << ".." << note.end
                  << " sounding=" << note.soundingStart << ".."
                  << note.soundingEnd
                  << " envelope=";
        for (const auto& point : note.envelope)
            std::cout << "(" << point.timeSeconds << "," << point.gainDb << ")";
        std::cout << '\n';
    }
    std::cout << std::flush;
    scheduleCommandQuit();
}

std::span<const Command> timelineCommands()
{
    static constexpr Command cases[] {
        { "--smoke-note-across-tracks", 0, commandNoteAcrossTracks },
        { "--smoke-clip-across-tracks", 0, commandClipAcrossTracks },
        { "--smoke-reference-track", 0, commandReferenceTrack },
        { "--smoke-deleted-notes-silent", 0, commandDeletedNotesSilent },
        { "--smoke-delete-clip", 0, commandDeleteClip },
        { "--smoke-dropdown-arrow", 0, commandDropdownArrow },
        { "--smoke-view-menu", 0, commandViewMenu },
        { "--smoke-melodyne-provider", 0, commandMelodyneProvider },
        { "--smoke-native-timing", 0, commandNativeTiming },
        { "--smoke-wheel", 0, commandWheel },
        { "--smoke-active-resampler", 0, commandActiveResampler },
        { "--smoke-bundled-resampler", 0, commandBundledResampler },
        { "--smoke-track-toggle-tips", 0, commandTrackToggleTips },
        { "--smoke-track-area-menu", 0, commandTrackAreaMenu },
        { "--smoke-gap-menu", 1, commandGapMenu },
        { "--smoke-insert-gap", 1, commandInsertGap },
        { "--smoke-ripple-delete", 1, commandRippleDelete },
        { "--smoke-vertical-drag", 1, commandVerticalDrag },
        { "--smoke-scroll-sync", 1, commandScrollSync },
        { "--smoke-edit-follow", 1, commandEditFollow },
        { "--smoke-note-drag-threshold", 1, commandNoteDragThreshold },
        { "--smoke-roll-drag", 1, commandRollDrag },
        { "--smoke-playhead-band", 1, commandPlayheadBand },
        { "--smoke-roll-cull", 1, commandRollCull },
        { "--smoke-roll-timing", 1, commandRollTiming },
        { "--smoke-piano-roll", 1, commandPianoRoll },
    };
    return cases;
}
}
