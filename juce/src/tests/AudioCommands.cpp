#include "SmokeCommand.h"
#include "CompressedSourceSmoke.h"
#include "PlaybackRecoverySmoke.h"
#include "../MainComponent.h"
#include "../OttoMaterialMigration.h"
#include "../Pinyin.h"
#include "../backend/UtauRenderer.h"
#include "../backend/Llsm2Renderer.h"
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"
#include "../AssetManagerComponent.h"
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
static void commandExportTargets(const juce::StringArray&, Session&)
{
    // Which tracks an export writes, and where each one goes.  A track
    // that would not sound is left out rather than written as silence,
    // and every file has to be told apart from the others.
    const auto makeTrack = [](const char* id, const char* name, bool muted,
                              bool solo, bool hasClips)
    {
        TrackData track;
        track.id = id;
        track.name = name;
        track.muted = muted;
        track.solo = solo;
        if (hasClips) track.clips.push_back(ClipData {});
        return track;
    };
    ProjectData song;
    song.name = "song";
    song.tracks.push_back(makeTrack("t1", "Lead", false, false, true));
    song.tracks.push_back(makeTrack("t2", "Harmony", false, false, true));
    song.tracks.push_back(makeTrack("t3", "Scratch", true, false, true));
    song.tracks.push_back(makeTrack("t4", "", false, false, true));
    song.tracks.push_back(makeTrack("t5", "Empty", false, false, false));
    const auto testDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("export-" + juce::Uuid().toString());
    const auto destination = testDir.getChildFile("song.wav");

    // Where the chooser opens: last time's folder, or Documents.
    const auto documents =
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    const auto elsewhere =
        juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto firstTime = MainComponent::exportStartFile({}, "song");
    const auto comingBack = MainComponent::exportStartFile(elsewhere, "song");
    const auto goneAway = MainComponent::exportStartFile(
        elsewhere.getChildFile("no such folder here"), "song");
    const auto opensInDocuments =
        firstTime.getParentDirectory() == documents
        && firstTime.getFileName() == "song.wav";
    const auto opensWhereItLeftOff =
        comingBack.getParentDirectory() == elsewhere
        && comingBack.getFileName() == "song.wav";
    const auto fallsBack = goneAway.getParentDirectory() == documents;
    // A name the filesystem would refuse is made legal, not passed on.
    const auto awkward = MainComponent::exportStartFile(elsewhere, "a/b:c*d");
    const auto nameMadeLegal = !awkward.getFileName().containsAnyOf("/:*")
        && awkward.hasFileExtension("wav");

    const auto all = MainComponent::exportTargets(song, destination, {}, "Untitled");
    juce::StringArray names;
    for (const auto& target : all) names.add(target.file.getFileName());
    // Muted and clipless tracks are not written at all.
    const auto skipsSilent = all.size() == 3
        && std::none_of(all.begin(), all.end(), [](const auto& target)
           { return target.trackId == "t3" || target.trackId == "t5"; });
    // One file each, all different, all beside the chosen one.
    auto distinct = names;
    distinct.removeDuplicates(false);
    const auto oneEach = distinct.size() == names.size();
    const auto besideIt = std::all_of(all.begin(), all.end(),
        [&destination](const auto& target)
        { return target.file.getParentDirectory() == destination.getParentDirectory(); });
    const auto namesTheTrack = names.contains("song - Lead.wav")
        && names.contains("song - Harmony.wav");
    const auto namesTheUntitled = names.contains("song - Untitled.wav");

    auto repeated = song;
    repeated.tracks.push_back(makeTrack("t6", "Lead", false, false, true));
    repeated.tracks.push_back(makeTrack("t7", "lead", false, false, true));
    repeated.tracks.push_back(makeTrack("t8", "Le:ad", false, false, true));
    repeated.tracks.push_back(makeTrack("t9", "Lead (2)", false, false, true));
    repeated.tracks.push_back(makeTrack("t10", "", false, false, true));
    repeated.tracks.push_back(makeTrack("ref", "Lead", false, false, true));
    repeated.tracks.back().referenceOnly = true;
    repeated.tracks.push_back(makeTrack("silent", "Lead", false, false, true));
    repeated.tracks.back().clips.front().muted = true;
    const auto existing = testDir.getChildFile("song - Lead.wav");
    const auto prepared = testDir.createDirectory().wasOk() && existing.replaceWithText("keep");
    const auto batch = MainComponent::exportTargets(repeated, destination, {}, "Untitled");
    juce::StringArray leaves;
    for (const auto& target : batch) leaves.add(target.file.getFileName());
    leaves.removeDuplicates(true);
    const bool collisionSafe = prepared && batch.size() == 8 && leaves.size() == 8
        && !leaves.contains(existing.getFileName(), true) && leaves.contains("song - Lead (2).wav")
        && leaves.contains("song - Lead (3).wav") && leaves.contains("song - Untitled (2).wav")
        && existing.loadFileAsString() == "keep"
        && MainComponent::exportTargets(repeated, destination, {}, "Untitled", "ref").size() == 9;
    if (prepared) existing.deleteFile();
    testDir.deleteFile();

    // One track by name goes to the file that was named, unchanged.
    const auto single = MainComponent::exportTargets(song, destination, "t2", "Untitled");
    const auto singleFile = single.size() == 1 && single.front().file == destination
        && single.front().trackId == "t2";
    // Asking for a muted one yields nothing to write, rather than a
    // silent file.
    const auto mutedAsked = MainComponent::exportTargets(song, destination, "t3", "Untitled");

    // With something soloed, only that track is written.
    song.tracks[1].solo = true;
    const auto soloed = MainComponent::exportTargets(song, destination, {}, "Untitled");
    const auto soloWins = soloed.size() == 1 && soloed.front().trackId == "t2";

    std::cout << "opens_at=" << comingBack.getParentDirectory().getFullPathName()
              << "|opens_in_documents_first=" << (opensInDocuments ? 1 : 0)
              << "|opens_where_it_left_off=" << (opensWhereItLeftOff ? 1 : 0)
              << "|falls_back_if_gone=" << (fallsBack ? 1 : 0)
              << "|name_made_legal=" << (nameMadeLegal ? 1 : 0)
              << std::endl;
    std::cout << "tracks=" << song.tracks.size()
              << "|written=" << all.size()
              << "|files=" << names.joinIntoString(" , ")
              << "|skips_silent_and_empty=" << (skipsSilent ? 1 : 0)
              << "|one_file_each=" << (oneEach ? 1 : 0)
              << "|collision_safe=" << (collisionSafe ? 1 : 0)
              << "|beside_the_chosen_one=" << (besideIt ? 1 : 0)
              << "|named_after_the_track=" << (namesTheTrack ? 1 : 0)
              << "|untitled_still_named=" << (namesTheUntitled ? 1 : 0)
              << "|single_goes_where_asked=" << (singleFile ? 1 : 0)
              << "|muted_single_writes_nothing=" << (mutedAsked.empty() ? 1 : 0)
              << "|solo_wins=" << (soloWins ? 1 : 0)
              << std::endl;
    completeCommand(
        skipsSilent && oneEach && collisionSafe && besideIt && namesTheTrack && namesTheUntitled
            && singleFile && mutedAsked.empty() && soloWins
            && opensInDocuments && opensWhereItLeftOff && fallsBack
            && nameMadeLegal ? 0 : 4);
}

static void commandAuditionPosition(const juce::StringArray& arguments, Session&)
{
    // Auditioning a sample plays a file on its own timeline, starting
    // at zero.  The project's own position has to survive that: it did
    // not, so closing the sample editor sent the playhead to the very
    // beginning, and the next zoom -- which keeps the playhead centred
    // -- dragged the whole view after it.
    AudioEngine engine;
    const juce::File sample(arguments[1].unquoted());
    if (!sample.existsAsFile())
    {
        std::cout << "no_sample" << std::endl;
        completeCommand(3);
        return;
    }
    constexpr auto parked = 12.5;
    engine.setPosition(parked);
    const auto before = engine.position();
    const auto opened = engine.setAuditionFile(sample);
    const auto whileAuditioning = engine.position();
    // Swapping one sample for another must not overwrite what was
    // saved on the way in.
    engine.setPosition(3.0);
    engine.setAuditionFile(sample);
    engine.clearAuditionFile();
    const auto afterwards = engine.position();
    const auto parkedCorrectly = std::abs(before - parked) < 1.0e-6;
    const auto auditionStartsAtZero = std::abs(whileAuditioning) < 1.0e-9;
    const auto restored = std::abs(afterwards - parked) < 1.0e-6;
    std::cout << "opened=" << (opened ? 1 : 0)
              << "|before=" << before
              << "|while_auditioning=" << whileAuditioning
              << "|after_closing=" << afterwards
              << "|parked=" << (parkedCorrectly ? 1 : 0)
              << "|audition_from_zero=" << (auditionStartsAtZero ? 1 : 0)
              << "|position_restored=" << (restored ? 1 : 0) << std::endl;
    completeCommand(
        opened && parkedCorrectly && auditionStartsAtZero && restored ? 0 : 4);
}

static void commandWaveformToggle(const juce::StringArray&, Session&)
{
    // The switch, on pixels.  Everything else about this feature has
    // been checked as data; what nobody has seen is whether anything
    // is actually painted, and whether the switch really stops it.
    // So: paint the roll into an image and compare.
    I18n strings;
    ProjectModel project;
    // A UTAU track with a real note, built the way one actually
    // arrives: the model has no way to hand a clip in directly.
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-toggle-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=toggle\r\n"
                        "[#0000]\r\nLength=480\r\nLyric=R\r\nNoteNum=60\r\n"
                        "[#0001]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
                        "[#TRACKEND]\r\n");
    juce::String ustError;
    juce::StringArray ustWarnings;
    if (!project.addUstFile(ust, ustError, ustWarnings,
                            ProjectModel::UstImportMode::addTrack, nullptr, 0, TrackType::utau))
    {
        std::cout << "built=0|error=" << ustError << std::endl;
        completeCommand(3);
        return;
    }
    ust.deleteFile();
    const auto trackId = project.snapshot().tracks.front().id;
    const auto note = project.snapshot().tracks.front().clips.front().notes.front();

    // A waveform for it, loud enough to be unmistakable on screen.
    auto waveforms = std::make_shared<std::vector<UtauNoteWaveform>>();
    UtauNoteWaveform drawn;
    drawn.noteId = note.id;
    // Both hashes and both layers, as the engine hands every waveform
    // over: the row draws the piece before the envelope, shaped by the
    // envelope on screen, and knows it by the audio hash.
    drawn.renderHash = AudioEngine::utauNoteRenderHash(note);
    drawn.audioHash = AudioEngine::utauNoteAudioHash(note);
    drawn.startSeconds = note.startSeconds;
    drawn.durationSeconds = note.durationSeconds;
    for (int bucket = 0; bucket < 1000; ++bucket)
    {
        const auto value = 0.9f * std::sin(static_cast<float>(bucket) * 0.3f);
        drawn.minima.push_back(-std::abs(value));
        drawn.maxima.push_back(std::abs(value));
        drawn.unshapedMinima.push_back(-std::abs(value));
        drawn.unshapedMaxima.push_back(std::abs(value));
    }
    waveforms->push_back(std::move(drawn));

    PianoRollComponent roll(project, strings);
    // Keep the tested MIDI row inside the captured viewport at every row height.
    roll.setBounds(0, 0, 900, std::max(500, int(roll.diagnosticYForMidi(note.midiNote)) + 100));
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);
    roll.setUtauNoteWaveforms(waveforms);

    const auto paint = [&roll]
    {
        juce::Image image(juce::Image::RGB, roll.getWidth(), roll.getHeight(), true);
        juce::Graphics graphics(image);
        roll.paintEntireComponent(graphics, true);
        return image;
    };
    const auto same = [](const juce::Image& left, const juce::Image& right)
    {
        for (int y = 0; y < left.getHeight(); ++y)
            for (int x = 0; x < left.getWidth(); ++x)
                if (left.getPixelAt(x, y) != right.getPixelAt(x, y)) return false;
        return true;
    };

    // Off is the state it starts in, and nothing may be drawn there.
    const auto startsOff = !roll.showsUtauWaveforms();
    const auto offImage = paint();

    roll.setShowUtauWaveforms(true);
    const auto onImage = paint();
    const auto drawsSomething = !same(offImage, onImage);

    roll.setShowUtauWaveforms(false);
    const auto offAgain = paint();
    const auto switchesBackOff = same(offImage, offAgain);

    // Edited since: the waveform no longer belongs to the note under
    // it, so the switch must make no difference at all.  Compared
    // against the same edit with the switch off, not against the
    // untouched picture -- transposing the note moves the note itself,
    // which would differ for reasons that have nothing to do with this.
    project.transposeNote(note.id, 2.0f);
    // The roll takes its copy of the project from a change broadcast,
    // delivered on the message thread; offline there is nothing to
    // deliver it, so the refresh is asked for directly.
    roll.diagnosticRefresh();
    roll.setShowUtauWaveforms(false);
    const auto editedOff = paint();
    roll.setShowUtauWaveforms(true);
    const auto editedOn = paint();
    const auto editHidesIt = same(editedOff, editedOn);

    const auto ok = startsOff && drawsSomething && switchesBackOff && editHidesIt;
    std::cout << "starts_off=" << (startsOff ? 1 : 0)
              << "|on_draws_something=" << (drawsSomething ? 1 : 0)
              << "|off_again_is_blank=" << (switchesBackOff ? 1 : 0)
              << "|edited_note_draws_nothing=" << (editHidesIt ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandAmplitudeWaveform(const juce::StringArray&, Session&)
{
    // The loudness lane draws the audio the envelope is being drawn
    // over.  Without it the lane is a curve against an empty grid:
    // where the consonant ends, where the tail dies away, whether a
    // point sits on sound or on silence -- none of it can be seen, and
    // those are the moments an envelope is placed by.
    //
    // The waveform is handed in rather than rendered: a shape chosen
    // here says exactly which buckets the lane reads and where they
    // land, which no recording could.
    []
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        I18n strings;
        ProjectData data;
        TrackData track;
        track.id = "track";
        track.name = "utau";
        track.compose = true;
        track.pitchAlgorithm = PitchAlgorithm::utau;
        ClipData clip;
        clip.id = "clip";
        clip.startSeconds = 0.0;
        clip.durationSeconds = 4.0;
        NoteData note;
        note.id = "note0";
        note.label = "a";
        note.startSeconds = 1.0;
        note.durationSeconds = 1.0;
        note.midiNote = 60.0f;
        note.sourceMidiCenter = note.midiNote;
        note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
        note.contour.push_back({ note.durationSeconds, 0.0f, 0.0f, true });
        // An envelope that silences the note's second half.  The lane
        // has to go on showing the audio there: that is what the point
        // being dragged is acting on.
        note.amplitudeEnvelope = { { -0.05, 0.0f }, { 0.45, 0.0f },
                                   { 0.50, -60.0f }, { 1.00, -60.0f } };
        clip.notes.push_back(std::move(note));
        track.clips.push_back(std::move(clip));
        data.tracks.push_back(std::move(track));

        auto model = std::make_unique<ProjectModel>();
        model->replace(data);
        // By value: the snapshot comes back by value, and a reference
        // reaching into it dangles the moment the call returns.
        const auto placedData = model->snapshot();
        const auto placed = placedData.tracks.front().clips.front().notes.front();

        // Loud for the first half of the piece, silent for the second.
        // The shaped buckets -- what the note's own row draws -- are
        // left empty on purpose: if the lane read those it would draw
        // nothing at all, and this check would say so.
        auto waveforms = std::make_shared<std::vector<UtauNoteWaveform>>();
        UtauNoteWaveform made;
        made.noteId = placed.id;
        made.renderHash = AudioEngine::utauNoteRenderHash(placed);
        made.audioHash = AudioEngine::utauNoteAudioHash(placed);
        made.startSeconds = 1.0;
        made.leadInSeconds = 0.0;
        made.durationSeconds = 1.0;
        for (int bucket = 0; bucket < 1000; ++bucket)
        {
            const auto loud = bucket < 500;
            made.unshapedMaxima.push_back(loud ? 0.8f : 0.0f);
            made.unshapedMinima.push_back(loud ? -0.8f : 0.0f);
            made.maxima.push_back(0.0f);
            made.minima.push_back(0.0f);
        }
        waveforms->push_back(std::move(made));

        auto roll = std::make_unique<PianoRollComponent>(*model, strings);
        roll->setBounds(0, 0, 900, 520);
        roll->setPixelsPerSecond(200.0f);
        roll->setFocusedTrack("track");
        roll->setTool(PianoRollComponent::Tool::amplitude);
        roll->setUtauNoteWaveforms(waveforms);
        roll->diagnosticRefresh();

        const auto paint = [&roll]
        {
            juce::Image image(juce::Image::RGB, roll->getWidth(), roll->getHeight(), true);
            juce::Graphics graphics(image);
            roll->paintEntireComponent(graphics, true);
            return image;
        };
        // The lane sits at the bottom of the roll.  Only its lower part
        // is looked at, which is where a level drawn up from silence is
        // and where nothing else reaches.
        // What the switch puts there, rather than what is there: the
        // lane has a panel of its own behind it, so every pixel inside
        // it differs from the roll's background whether or not any
        // audio is drawn.
        const auto laneDifference = [&roll](const juce::Image& left,
                                            const juce::Image& right,
                                            double fromSeconds, double toSeconds)
        {
            const auto from = static_cast<int>(roll->diagnosticEdgeX(fromSeconds));
            const auto to = static_cast<int>(roll->diagnosticEdgeX(toSeconds));
            auto count = 0;
            for (auto y = left.getHeight() - 60; y < left.getHeight() - 20; ++y)
                for (auto x = std::max(0, from); x < to && x < left.getWidth(); ++x)
                    if (left.getPixelAt(x, y) != right.getPixelAt(x, y)) ++count;
            return count;
        };

        roll->setShowUtauWaveforms(true);
        const auto shown = paint();
        roll->setShowUtauWaveforms(false);
        const auto hidden = paint();

        const auto loudShown = laneDifference(shown, hidden, 1.05, 1.45);
        const auto quietShown = laneDifference(shown, hidden, 1.55, 1.95);
        report.add("loud=" + juce::String(loudShown)
                   + ",quiet=" + juce::String(quietShown));
        // Drawn where the audio is loud, and nowhere else.
        expect("the_audio_is_in_the_lane", loudShown > 200);
        expect("and_only_where_there_is_audio", quietShown == 0);
        // The shaped buckets are empty, so anything drawn came from the
        // unshaped ones -- the audio as it is before the envelope, which
        // is what the envelope is being drawn over.
        expect("it_is_the_audio_the_envelope_acts_on",
               loudShown > 200 && placed.amplitudeEnvelope.size() >= 4);

        // A note that has been edited since it was rendered draws
        // nothing, exactly as in its own row: a waveform that outlives
        // its note is a picture of a sound that will not be heard.
        auto edited = data;
        edited.tracks.front().clips.front().notes.front().midiNote = 64.0f;
        auto editedModel = std::make_unique<ProjectModel>();
        editedModel->replace(edited);
        auto editedRoll = std::make_unique<PianoRollComponent>(*editedModel, strings);
        editedRoll->setBounds(0, 0, 900, 520);
        editedRoll->setPixelsPerSecond(200.0f);
        editedRoll->setFocusedTrack("track");
        editedRoll->setTool(PianoRollComponent::Tool::amplitude);
        editedRoll->setShowUtauWaveforms(true);
        editedRoll->setUtauNoteWaveforms(waveforms);
        editedRoll->diagnosticRefresh();
        juce::Image editedImage(juce::Image::RGB, editedRoll->getWidth(),
                                editedRoll->getHeight(), true);
        {
            juce::Graphics graphics(editedImage);
            editedRoll->paintEntireComponent(graphics, true);
        }
        editedRoll->setShowUtauWaveforms(false);
        juce::Image editedHidden(juce::Image::RGB, editedRoll->getWidth(),
                                 editedRoll->getHeight(), true);
        {
            juce::Graphics graphics(editedHidden);
            editedRoll->paintEntireComponent(graphics, true);
        }
        auto editedInk = 0;
        for (auto y = editedImage.getHeight() - 60; y < editedImage.getHeight() - 20; ++y)
            for (auto x = static_cast<int>(editedRoll->diagnosticEdgeX(1.05));
                 x < static_cast<int>(editedRoll->diagnosticEdgeX(1.45))
                     && x < editedImage.getWidth(); ++x)
                if (editedImage.getPixelAt(x, y) != editedHidden.getPixelAt(x, y))
                    ++editedInk;
        report.add("after_an_edit=" + juce::String(editedInk));
        expect("an_edited_note_draws_nothing", editedInk == 0);

        // ---- an envelope edit reshapes the audio already rendered
        //
        // An envelope decides how loud the audio is and nothing else
        // about it, so a note whose envelope alone has changed still
        // has its piece: the picture is reshaped from it at once,
        // rather than blinking out until a render catches up.  Its own
        // fixture, because the one above leaves the shaped buckets
        // empty on purpose and a row drawn from those shows nothing.
        auto loudModel = std::make_unique<ProjectModel>();
        {
            // Starting with no envelope, so the one applied below is a
            // change rather than the shape the fixture already had.
            auto bare = data;
            bare.tracks.front().clips.front().notes.front().amplitudeEnvelope.clear();
            loudModel->replace(bare);
        }
        const auto loudData = loudModel->snapshot();
        const auto loudNote = loudData.tracks.front().clips.front().notes.front();
        auto loudWaves = std::make_shared<std::vector<UtauNoteWaveform>>();
        UtauNoteWaveform loud;
        loud.noteId = loudNote.id;
        loud.renderHash = AudioEngine::utauNoteRenderHash(loudNote);
        loud.audioHash = AudioEngine::utauNoteAudioHash(loudNote);
        loud.startSeconds = 1.0;
        loud.leadInSeconds = 0.0;
        loud.durationSeconds = 1.0;
        for (int bucket = 0; bucket < 1000; ++bucket)
        {
            loud.unshapedMaxima.push_back(0.8f);
            loud.unshapedMinima.push_back(-0.8f);
            loud.maxima.push_back(0.8f);
            loud.minima.push_back(-0.8f);
        }
        loudWaves->push_back(std::move(loud));

        auto rowRoll = std::make_unique<PianoRollComponent>(*loudModel, strings);
        rowRoll->setBounds(0, 0, 900, 520);
        rowRoll->setPixelsPerSecond(200.0f);
        rowRoll->setFocusedTrack("track");
        rowRoll->setUtauNoteWaveforms(loudWaves);
        rowRoll->diagnosticRefresh();
        const auto rowPaint = [&rowRoll](bool waveformsShown)
        {
            rowRoll->setShowUtauWaveforms(waveformsShown);
            rowRoll->diagnosticRefresh();
            juce::Image image(juce::Image::RGB, rowRoll->getWidth(),
                              rowRoll->getHeight(), true);
            juce::Graphics graphics(image);
            rowRoll->paintEntireComponent(graphics, true);
            return image;
        };
        // The note's own row, where its waveform is drawn.
        const auto rowDifference = [&rowRoll](const juce::Image& left,
                                              const juce::Image& right,
                                              double fromSeconds, double toSeconds)
        {
            const auto centre = static_cast<int>(rowRoll->diagnosticNoteY(0));
            const auto from = static_cast<int>(rowRoll->diagnosticEdgeX(fromSeconds));
            const auto to = static_cast<int>(rowRoll->diagnosticEdgeX(toSeconds));
            auto count = 0;
            for (auto y = std::max(0, centre - 40);
                 y < centre + 40 && y < left.getHeight(); ++y)
                for (auto x = std::max(0, from); x < to && x < left.getWidth(); ++x)
                    if (left.getPixelAt(x, y) != right.getPixelAt(x, y)) ++count;
            return count;
        };
        const auto rowOn = rowPaint(true);
        const auto rowOff = rowPaint(false);
        const auto firstHalfBefore = rowDifference(rowOn, rowOff, 1.05, 1.45);
        const auto secondHalfBefore = rowDifference(rowOn, rowOff, 1.55, 1.95);

        // Silence the second half, which is an envelope edit and
        // nothing else.
        loudModel->setNoteAmplitudeEnvelope(loudNote.id,
            { { -0.05, 0.0f }, { 0.45, 0.0f }, { 0.50, -60.0f }, { 1.00, -60.0f } });
        rowRoll->diagnosticRefresh();
        const auto editedOn = rowPaint(true);
        const auto editedOff = rowPaint(false);
        const auto firstHalfAfter = rowDifference(editedOn, editedOff, 1.05, 1.45);
        const auto secondHalfAfter = rowDifference(editedOn, editedOff, 1.55, 1.95);
        report.add("row_before=" + juce::String(firstHalfBefore) + "/"
                   + juce::String(secondHalfBefore)
                   + ",row_after=" + juce::String(firstHalfAfter) + "/"
                   + juce::String(secondHalfAfter));
        expect("the_picture_survives_an_envelope_edit", firstHalfAfter > 100);
        // Silenced, not gone: every column keeps a hairline a pixel
        // tall, which is what says the piece is there and quiet rather
        // than not there at all.  Eighty columns, eighty pixels.
        expect("and_is_reshaped_by_it",
               secondHalfBefore > 1000 && secondHalfAfter * 10 < secondHalfBefore
               && firstHalfBefore > 1000 && firstHalfAfter > 1000);

        // The lane goes on showing the same audio: what it draws is
        // what the envelope acts on, which an envelope cannot change.
        auto laneModel = std::make_unique<ProjectModel>();
        laneModel->replace(data);
        auto laneRoll = std::make_unique<PianoRollComponent>(*laneModel, strings);
        laneRoll->setBounds(0, 0, 900, 520);
        laneRoll->setPixelsPerSecond(200.0f);
        laneRoll->setFocusedTrack("track");
        laneRoll->setTool(PianoRollComponent::Tool::amplitude);
        laneRoll->setUtauNoteWaveforms(waveforms);
        laneRoll->setShowUtauWaveforms(true);
        laneRoll->diagnosticRefresh();
        const auto lanePaint = [&laneRoll]
        {
            juce::Image image(juce::Image::RGB, laneRoll->getWidth(),
                              laneRoll->getHeight(), true);
            juce::Graphics graphics(image);
            laneRoll->paintEntireComponent(graphics, true);
            return image;
        };
        const auto laneWithWaveform = [&laneRoll, &lanePaint](bool shown)
        {
            laneRoll->setShowUtauWaveforms(shown);
            laneRoll->diagnosticRefresh();
            return lanePaint();
        };
        const auto beforeOn = laneWithWaveform(true);
        const auto beforeOff = laneWithWaveform(false);
        laneModel->setNoteAmplitudeEnvelope(placed.id,
            { { -0.05, 0.0f }, { 0.20, -60.0f }, { 1.00, -60.0f } });
        const auto afterOn = laneWithWaveform(true);
        const auto afterOff = laneWithWaveform(false);
        // Only the waveform's own ink is looked at: the envelope's line
        // moves with the envelope, which is what it is there for, and
        // it is drawn in both pictures so it is not waveform ink.
        //
        // Two things have to hold at once.  The audio follows the
        // envelope -- where a stretch has been pulled to silence the
        // solid level goes with it -- and the piece it acts on is still
        // there behind it, faintly, or the lane would say nothing about
        // what was silenced.
        auto laneFollows = 0;
        auto ghostRemains = 0;
        for (auto y = beforeOn.getHeight() - 60; y < beforeOn.getHeight() - 20; ++y)
            for (auto x = static_cast<int>(laneRoll->diagnosticEdgeX(1.05));
                 x < static_cast<int>(laneRoll->diagnosticEdgeX(1.45))
                     && x < beforeOn.getWidth(); ++x)
            {
                const auto had = beforeOn.getPixelAt(x, y) != beforeOff.getPixelAt(x, y);
                const auto has = afterOn.getPixelAt(x, y) != afterOff.getPixelAt(x, y);
                if (has) ++ghostRemains;
                // Where both pictures hold audio, the audio itself has
                // to look different: that is the envelope reaching it.
                if (had && has && beforeOn.getPixelAt(x, y) != afterOn.getPixelAt(x, y))
                    ++laneFollows;
            }
        report.add("lane_follows=" + juce::String(laneFollows)
                   + ",ghost=" + juce::String(ghostRemains));
        expect("the_lane_follows_the_envelope", laneFollows > 200);
        expect("and_still_shows_what_it_acts_on", ghostRemains > 200);

        // ---- and it follows the point while it is still held
        //
        // Mid-drag the project still holds the old envelope: what is on
        // screen is the stroke under the pointer, and the audio has to
        // follow that or the preview only arrives once the drag is let
        // go, which is exactly when it stops being a preview.
        auto dragModel = std::make_unique<ProjectModel>();
        {
            auto flat = data;
            flat.tracks.front().clips.front().notes.front().amplitudeEnvelope =
                { { -0.05, 0.0f }, { 0.95, 0.0f } };
            dragModel->replace(flat);
        }
        const auto dragData = dragModel->snapshot();
        const auto dragNote = dragData.tracks.front().clips.front().notes.front();
        auto dragWaves = std::make_shared<std::vector<UtauNoteWaveform>>();
        UtauNoteWaveform forDrag;
        forDrag.noteId = dragNote.id;
        forDrag.renderHash = AudioEngine::utauNoteRenderHash(dragNote);
        forDrag.audioHash = AudioEngine::utauNoteAudioHash(dragNote);
        forDrag.startSeconds = 1.0;
        forDrag.leadInSeconds = 0.0;
        forDrag.durationSeconds = 1.0;
        for (int bucket = 0; bucket < 1000; ++bucket)
        {
            forDrag.unshapedMaxima.push_back(0.8f);
            forDrag.unshapedMinima.push_back(-0.8f);
            forDrag.maxima.push_back(0.8f);
            forDrag.minima.push_back(-0.8f);
        }
        dragWaves->push_back(std::move(forDrag));

        auto dragRoll = std::make_unique<PianoRollComponent>(*dragModel, strings);
        dragRoll->setBounds(0, 0, 900, 520);
        dragRoll->setPixelsPerSecond(200.0f);
        dragRoll->setFocusedTrack("track");
        dragRoll->setTool(PianoRollComponent::Tool::amplitude);
        dragRoll->setUtauNoteWaveforms(dragWaves);
        dragRoll->diagnosticRefresh();
        const auto dragInk = [&dragRoll](double fromSeconds, double toSeconds)
        {
            const auto shot = [&dragRoll](bool shown)
            {
                dragRoll->setShowUtauWaveforms(shown);
                juce::Image image(juce::Image::RGB, dragRoll->getWidth(),
                                  dragRoll->getHeight(), true);
                juce::Graphics graphics(image);
                dragRoll->paintEntireComponent(graphics, true);
                return image;
            };
            const auto on = shot(true);
            const auto off = shot(false);
            const auto centre = static_cast<int>(dragRoll->diagnosticNoteY(0));
            const auto from = static_cast<int>(dragRoll->diagnosticEdgeX(fromSeconds));
            const auto to = static_cast<int>(dragRoll->diagnosticEdgeX(toSeconds));
            auto count = 0;
            for (auto y = std::max(0, centre - 40); y < centre + 40 && y < on.getHeight(); ++y)
                for (auto x = std::max(0, from); x < to && x < on.getWidth(); ++x)
                    if (on.getPixelAt(x, y) != off.getPixelAt(x, y)) ++count;
            return count;
        };
        const auto beforeTheDrag = dragInk(1.70, 1.94);
        // The lane is where the point is being dragged, so it is the
        // one being watched: its audio has to follow the stroke too.
        const auto laneShot = [&dragRoll](bool shown)
        {
            dragRoll->setShowUtauWaveforms(shown);
            juce::Image image(juce::Image::RGB, dragRoll->getWidth(),
                              dragRoll->getHeight(), true);
            juce::Graphics graphics(image);
            dragRoll->paintEntireComponent(graphics, true);
            return image;
        };
        const auto laneHeldOnBefore = laneShot(true);
        const auto laneHeldOffBefore = laneShot(false);

        // Take hold of the last envelope point, in the lane, and pull
        // it down to silence without letting go.
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto eventAt = [&](juce::Point<float> where)
        {
            return juce::MouseEvent(source, where,
                juce::ModifierKeys::leftButtonModifier,
                juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                dragRoll.get(), dragRoll.get(), juce::Time::getCurrentTime(), where,
                juce::Time::getCurrentTime(), 1, false);
        };
        const juce::Point<float> handle(dragRoll->diagnosticEdgeX(1.95),
            dragRoll->diagnosticAmplitudeLaneY(0.0f));
        const juce::Point<float> pulled(handle.x,
            dragRoll->diagnosticAmplitudeLaneY(-60.0f));
        dragRoll->mouseDown(eventAt(handle));
        dragRoll->mouseDrag(eventAt(pulled));
        const auto duringTheDrag = dragInk(1.70, 1.94);
        const auto laneHeldOnDuring = laneShot(true);
        const auto laneHeldOffDuring = laneShot(false);
        auto laneHeldFollows = 0;
        for (auto y = laneHeldOnBefore.getHeight() - 60;
             y < laneHeldOnBefore.getHeight() - 20; ++y)
            for (auto x = static_cast<int>(dragRoll->diagnosticEdgeX(1.70));
                 x < static_cast<int>(dragRoll->diagnosticEdgeX(1.94))
                     && x < laneHeldOnBefore.getWidth(); ++x)
            {
                const auto had = laneHeldOnBefore.getPixelAt(x, y)
                    != laneHeldOffBefore.getPixelAt(x, y);
                const auto has = laneHeldOnDuring.getPixelAt(x, y)
                    != laneHeldOffDuring.getPixelAt(x, y);
                if (had && has && laneHeldOnBefore.getPixelAt(x, y)
                        != laneHeldOnDuring.getPixelAt(x, y))
                    ++laneHeldFollows;
            }
        dragRoll->mouseUp(eventAt(pulled));
        report.add("lane_while_held=" + juce::String(laneHeldFollows));
        expect("and_the_lane_follows_it_while_held", laneHeldFollows > 200);
        report.add("dragging=" + juce::String(beforeTheDrag) + "->"
                   + juce::String(duringTheDrag));
        expect("the_picture_follows_the_point_being_held",
               beforeTheDrag > 1000 && duringTheDrag * 3 < beforeTheDrag);

        // A change that really does change the sound still hides it:
        // the preview is for loudness, and only for loudness.
        loudModel->setNotesMidi({ loudNote.id }, 67.0f);
        rowRoll->diagnosticRefresh();
        const auto movedOn = rowPaint(true);
        const auto movedOff = rowPaint(false);
        const auto afterTheMove = rowDifference(movedOn, movedOff, 1.05, 1.45)
            + rowDifference(movedOn, movedOff, 1.55, 1.95);
        report.add("after_a_real_edit=" + juce::String(afterTheMove));
        expect("a_changed_sound_still_hides_it", afterTheMove == 0);

        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandWaveformAlignment(const juce::StringArray& arguments, Session&)
{
    // Where a note's waveform is drawn against where its envelope is.
    // A phrase sung straight through, so every note hands over to the
    // next one, and the envelope on screen ends where the note stops
    // being heard in the song.  Nothing may be drawn past it.
    //
    // Two ways it was.  The piece runs on past the hand-over, and was
    // drawn at full height there -- two hundred milliseconds past the
    // line on a note handing over early.  And a render is only ever of
    // the notes selected: the last of them is rendered with no note
    // after it, sings on to its own end, and was drawn doing so while
    // the envelope on screen, which knows the next note is there,
    // had already ended.  So a selection is rendered here as well.
    const juce::File bank(arguments[1].unquoted());
    const juce::File resampler(arguments[2].unquoted());
    [bank, resampler]
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        constexpr int noteCount = 8;
        // Milliseconds drawn where the envelope on screen is silent --
        // before its first point, after its last, or pulled to nothing
        // between them -- for the picture in the note's row and the
        // faint layer in the envelope lane.  -1 where a note that was
        // rendered has no picture at all.
        // And the same for the audio itself as the engine measured it
        // -- as heard, and before the envelope -- which, when the whole
        // phrase is rendered, has to end at the line on its own.
        struct Outside
        {
            int picture = -1;
            int ghost = -1;
            bool sounds = false;
            int heard = -1;
            int piece = -1;
        };
        const auto measure = [&bank, &resampler](bool withEnvelopes, int selected)
        {
            ProjectData data;
            TrackData track;
            track.id = "track";
            track.name = "utau";
            track.compose = true;
            track.pitchAlgorithm = PitchAlgorithm::utau;
            track.voicebankDirectory = bank;
            ClipData clip;
            clip.id = "clip";
            clip.startSeconds = 0.0;
            clip.durationSeconds = 8.0;
            // Leads-in from 8 to 215 ms and overlaps from -6 to 69:
            // hand-overs early and late, and one silent gap.
            const juce::StringArray lyrics { "shi", "qu", "ba", "si",
                                             "xiang", "wo", "de", "ni" };
            std::vector<juce::String> chosen;
            for (int index = 0; index < noteCount; ++index)
            {
                NoteData note;
                note.id = "note" + juce::String(index);
                note.label = lyrics[index];
                note.startSeconds = 2.0 + 0.4 * index;
                note.durationSeconds = 0.4;
                note.midiNote = 60.0f + static_cast<float>(index % 3);
                note.sourceMidiCenter = note.midiNote;
                note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
                note.contour.push_back({ note.durationSeconds, 0.0f, 0.0f, true });
                // What a UST brings: every note with an envelope of its
                // own, which both ends follow to where it really sounds.
                if (withEnvelopes)
                    note.amplitudeEnvelope = { { -0.30, -60.0f }, { -0.28, 0.0f },
                                               { 0.365, 0.0f }, { 0.40, -60.0f } };
                if (index < selected) chosen.push_back(note.id);
                clip.notes.push_back(std::move(note));
            }
            track.clips.push_back(std::move(clip));
            data.tracks.push_back(std::move(track));

            auto engine = std::make_unique<AudioEngine>();
            engine->setUtauResamplerFile(resampler);
            engine->prepareToPlay(512, 48'000.0);
            engine->setUtauRenderNoteSelection(chosen);
            engine->syncProject(data);
            for (int tries = 0; tries < 900 && engine->renderProgress(); ++tries)
                juce::Thread::sleep(100);
            juce::Thread::sleep(200);
            engine->refreshUtauWaveforms();
            const auto waveforms = engine->utauNoteWaveforms();

            I18n strings;
            auto model = std::make_unique<ProjectModel>();
            model->replace(data);
            auto roll = std::make_unique<PianoRollComponent>(*model, strings);
            roll->setBounds(0, 0, 1200, 600);
            roll->setPixelsPerSecond(300.0f);
            roll->setFocusedTrack("track");
            roll->setUtauNoteWaveforms(waveforms);
            roll->diagnosticRefresh();

            std::vector<Outside> outside(static_cast<std::size_t>(selected));
            for (int index = 0; index < selected; ++index)
            {
                const auto id = "note" + juce::String(index);
                const auto drawn = roll->diagnosticDrawnNoteWaveform(id);
                const auto envelope = roll->diagnosticDisplayEnvelope(id);
                if (!drawn || drawn->picture.empty() || envelope.size() < 2) continue;
                auto peak = 0.0f;
                for (const auto level : drawn->ghost) peak = std::max(peak, level);
                const UtauNoteWaveform* measured = nullptr;
                for (const auto& candidate : *waveforms)
                    if (candidate.noteId == id) measured = &candidate;
                if (measured == nullptr
                    || measured->maxima.size() != drawn->picture.size())
                    continue;
                auto& here = outside[static_cast<std::size_t>(index)];
                here = { 0, 0, false, 0, 0 };
                for (std::size_t bucket = 0; bucket < drawn->picture.size(); ++bucket)
                {
                    if (drawn->picture[bucket] > 0.1f * peak) here.sounds = true;
                    const auto seconds = (static_cast<double>(bucket) + 0.5) / 1000.0
                        - drawn->leadInSeconds;
                    const auto silent = seconds < envelope.front().timeSeconds
                        || seconds > envelope.back().timeSeconds
                        || PianoRollComponent::diagnosticAmplitudeDbAt(
                               envelope, seconds) <= -59.9f;
                    if (!silent) continue;
                    if (drawn->picture[bucket] > 0.03f * peak) ++here.picture;
                    if (drawn->ghost[bucket] > 0.03f * peak) ++here.ghost;
                    if (std::max(measured->maxima[bucket], -measured->minima[bucket])
                            > 0.03f * peak)
                        ++here.heard;
                    if (std::max(measured->unshapedMaxima[bucket],
                                 -measured->unshapedMinima[bucket]) > 0.03f * peak)
                        ++here.piece;
                }
            }
            return outside;
        };
        const auto describe = [](const std::vector<Outside>& outside)
        {
            juce::String text;
            for (const auto& note : outside)
                text << (text.isEmpty() ? "" : " ") << note.picture << "/" << note.ghost
                     << "/" << note.heard << "/" << note.piece;
            return text;
        };
        const auto agree = [](const std::vector<Outside>& outside)
        {
            auto all = !outside.empty();
            for (const auto& note : outside)
                // Two milliseconds: a bucket straddling the last point,
                // either side of it.
                all = all && note.picture >= 0 && note.picture <= 2
                    && note.ghost >= 0 && note.ghost <= 2;
            return all;
        };
        // The audio as measured: every note but the last, which has
        // nothing to hand over to and rings on to the end of its piece
        // when it carries no envelope of its own to end it.
        const auto heardAgrees = [](const std::vector<Outside>& outside, bool lastToo)
        {
            auto all = !outside.empty();
            for (std::size_t index = 0; index < outside.size(); ++index)
                if (lastToo || index + 1 < outside.size())
                    all = all && outside[index].heard >= 0 && outside[index].heard <= 2
                        && outside[index].piece >= 0 && outside[index].piece <= 2;
            return all;
        };
        const auto sounding = [](const std::vector<Outside>& outside)
        {
            auto all = !outside.empty();
            for (const auto& note : outside) all = all && note.sounds;
            return all;
        };

        const auto whole = measure(false, noteCount);
        const auto enveloped = measure(true, noteCount);
        // Four of the eight: the fourth is rendered with nothing after
        // it, and the fifth is on screen, taking over from it.
        const auto selection = measure(true, 4);
        report.add("whole_picture/ghost/heard/piece_ms=" + describe(whole));
        report.add("enveloped=" + describe(enveloped));
        report.add("selection_of_four=" + describe(selection));
        expect("every_rendered_note_is_drawn",
               sounding(whole) && sounding(enveloped) && sounding(selection));
        expect("nothing_is_drawn_past_the_line", agree(whole) && agree(enveloped));
        expect("not_even_at_the_end_of_a_selection", agree(selection));
        expect("and_the_audio_itself_ends_at_the_hand_over",
               heardAgrees(whole, false) && heardAgrees(enveloped, true));
        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

// Read a two-note prefix fixture. Preserve the two independent pieces
// while checking the additional shared peaks from the completed mix.
static void commandPrefixWaveform(const juce::StringArray& arguments, Session&)
{
    ProjectModel model;
    juce::String error;
    if (!model.load(juce::File(arguments[1].unquoted()), error))
    { std::cout << error << std::endl; completeCommand(2); return; }
    const auto data = model.snapshot();
    if (data.tracks.empty() || data.tracks[0].clips.empty() || data.tracks[0].clips[0].notes.size()!=2)
    { completeCommand(2); return; }
    const auto& track = data.tracks.front();
    const auto& clip = track.clips.front();
    const auto& left = clip.notes[0];
    const auto& right = clip.notes[1];
    const auto automatic = !left.amplitudeEnvelope.empty() && !right.amplitudeEnvelope.empty()
        && left.amplitudeEnvelope.back().autoFade == backend::AutoFadeSide::tail
        && right.amplitudeEnvelope.front().autoFade == backend::AutoFadeSide::head;
    const juce::File folder(arguments[3].unquoted());
    folder.createDirectory();
    auto engine = std::make_unique<AudioEngine>();
    engine->setUtauResamplerFile(juce::File(arguments[2].unquoted()));
    engine->prepareToPlay(512,48000.);
    engine->selectEveryUtauNote(data);
    engine->syncProject(data);
    for (int i=0;i<600 && engine->renderProgress();++i) juce::Thread::sleep(100);
    engine->refreshUtauWaveforms();
    const auto waves = engine->utauNoteWaveforms();
    bool ok = waves && waves->size()==2;
    if (ok)
    {
        const auto& a=waves->at(0);
        const auto& b=waves->at(1);
        const auto& mix=a.prefixMix;
        ok = !a.unshapedMaxima.empty() && !b.unshapedMaxima.empty()
            && (automatic ? mix && mix==b.prefixMix : !mix && !b.prefixMix);
        if (automatic && ok)
        {
            const auto at=right.amplitudeEnvelope.front().timeSeconds;
            const auto end=left.amplitudeEnvelope.back().timeSeconds;
            ok=std::abs(mix->from-at)<.0001 && std::abs(mix->duration-(end-at))<.0001
                && !mix->maxima.empty() && mix->maxima.size()==mix->minima.size()
                && *std::max_element(mix->maxima.begin(),mix->maxima.end())>.001f;
            juce::String peaks="min,max\n";
            for(size_t i=0;i<mix->maxima.size();++i)
                peaks+=juce::String(mix->minima[i],8)+","+juce::String(mix->maxima[i],8)+"\n";
            folder.getChildFile("seam.csv").replaceWithText(peaks);
        }
        I18n strings;
        auto roll=std::make_unique<PianoRollComponent>(model,strings);
        roll->setSize(1900,1100);
        roll->setPixelsPerSecond(1800.f);
        roll->setFocusedTrack(track.id);
        roll->setFocusedClip(clip.id);
        roll->setShowUtauWaveforms(true);
        roll->setUtauNoteWaveforms(waves);
        roll->diagnosticRefresh();
        auto image=roll->createComponentSnapshot({int(roll->diagnosticEdgeX(clip.startSeconds+right.startSeconds))-170,
            int(roll->diagnosticYForMidi(right.midiNote))-120,700,240});
        auto out=folder.getChildFile("wave.png").createOutputStream();
        if(out){out->setPosition(0);out->truncate();juce::PNGImageFormat{}.writeImageToStream(image,*out);}

        // Exercise the real scrolling coordinate system with the two overlapped notes.
        juce::Viewport viewport;
        viewport.setSize(700, 240);
        viewport.setViewedComponent(roll.get(), false);
        viewport.setViewPosition(int(roll->diagnosticEdgeX(clip.startSeconds + right.startSeconds)) - 170,
                                 int(roll->diagnosticYForMidi(right.midiNote)) - 120);
        const auto badge = roll->diagnosticPrefixBadgeBounds(left.id);
        const auto pos = badge.getCentre();
        const auto time = juce::Time::getCurrentTime();
        const auto revision = model.revisionNumber();
        roll->setSelectedNoteIds({right.id});
        juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(), pos,
            juce::ModifierKeys::leftButtonModifier, 1.f, 0.f, 0.f, 0.f, 0.f,
            roll.get(), roll.get(), time, pos, time, 2, false);
        roll->mouseDown(click);
        roll->mouseUp(click);
        const auto picked = !badge.isEmpty() && viewport.getViewArea().toFloat().contains(badge)
            && roll->selectedNoteIds() == std::vector<juce::String>{left.id};
        roll->mouseDoubleClick(click);
        const auto editsPrefix = roll->diagnosticAliasEditorNoteId() == left.id
            && roll->diagnosticAliasEditorText() == left.label;
        roll->diagnosticCancelAliasEdit();
        std::cout << "badge_selected=" << picked << " badge_lyric=" << editsPrefix << std::endl;
        ok &= picked && editsPrefix && model.revisionNumber() == revision;
    }
    std::cout<<"auto="<<automatic<<" waves="<<(waves?waves->size():0)<<" ok="<<ok<<std::endl;
    completeCommand(ok?0:4);
}

static void commandNoteWaveform(const juce::StringArray& arguments, Session&)
{
    // What a note's waveform is of.  It used to be the note's share of
    // the finished mix, sliced from where the note starts to where it
    // ends -- and a UTAU note does not sound between those two moments.
    // Its consonant is sung ahead of the beat, so it fell in the slice
    // belonging to the note before it and was drawn in that note's row:
    // the q of qu appeared under the note before qu.  Wherever two
    // notes overlap the slice held both of them summed as well.
    //
    // A note's waveform is now its own audio, as the engine made it and
    // before any of it is mixed.  The two things that says are measured
    // here: it begins a lead-in before the note, and it is the same
    // whether or not the note beside it is even there.
    const juce::File bank(arguments[1].unquoted());
    const juce::File resampler(arguments[2].unquoted());
    const auto alias = arguments.size() >= 4 ? arguments[3].unquoted()
                                             : juce::String("si");
    // A second syllable, for the neighbour to sing instead.
    const auto other = arguments.size() >= 5 ? arguments[4].unquoted()
                                             : juce::String("a");
    [bank, resampler, alias, other]
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };

        // Two notes back to back, so the second one's consonant reaches
        // into the first -- which is the case that was drawn wrongly.
        // pinned fixes where the second note takes over from the
        // first -- its preutterance and overlap -- whatever it sings.
        // A note's picture now fades where the mix fades it, which is
        // where the next note takes over; with that moment held still,
        // whatever still differs between two renders is sound.
        const auto phrase = [](const juce::String& firstLyric,
                               const juce::String& secondLyric,
                               bool pinned = false)
        {
            ProjectData data;
            TrackData track;
            track.id = "track";
            track.name = "utau";
            track.compose = true;
            track.pitchAlgorithm = PitchAlgorithm::utau;
            ClipData clip;
            clip.id = "clip";
            clip.startSeconds = 0.0;
            clip.durationSeconds = 5.0;
            for (int index = 0; index < 2; ++index)
            {
                NoteData note;
                note.id = "note" + juce::String(index);
                note.label = index == 0 ? firstLyric : secondLyric;
                note.startSeconds = 2.0 + 0.5 * index;
                note.durationSeconds = 0.5;
                note.midiNote = 60.0f + 2.0f * index;
                note.sourceMidiCenter = note.midiNote;
                note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
                note.contour.push_back({ note.durationSeconds, 0.0f, 0.0f, true });
                if (pinned && index == 1)
                {
                    note.utauPreutteranceOverrideEnabled = true;
                    note.utauPreutteranceSeconds = 0.12;
                    note.utauOverlapOverrideEnabled = true;
                    note.utauOverlapSeconds = 0.04;
                }
                clip.notes.push_back(std::move(note));
            }
            track.clips.push_back(std::move(clip));
            data.tracks.push_back(std::move(track));
            return data;
        };
        std::shared_ptr<const std::vector<UtauNoteWaveform>> lastDrawn;
        const auto render = [&bank, &resampler, &lastDrawn](ProjectData data)
        {
            data.tracks.front().voicebankDirectory = bank;
            auto engine = std::make_unique<AudioEngine>();
            engine->setUtauResamplerFile(resampler);
            engine->prepareToPlay(512, 48'000.0);
            engine->selectEveryUtauNote(data);
            engine->syncProject(data);
            for (int tries = 0; tries < 900 && engine->renderProgress(); ++tries)
                juce::Thread::sleep(100);
            juce::Thread::sleep(200);
            engine->refreshUtauWaveforms();
            const auto waveforms = engine->utauNoteWaveforms();
            lastDrawn = waveforms;
            std::map<juce::String, UtauNoteWaveform> byId;
            if (waveforms != nullptr)
                for (const auto& waveform : *waveforms)
                    byId[waveform.noteId] = waveform;
            return byId;
        };

        // The same phrase three ways: as it is, with the second note
        // singing something else, and with the first note singing
        // something else.  A note's own audio cannot depend on which
        // syllable its neighbour sings -- the two notes are rendered
        // apart and only meet in the mix.
        const auto differenceBetween = [](const UtauNoteWaveform& left,
                                          const UtauNoteWaveform& right)
        {
            // Different lengths are a difference of their own, and a
            // number no real difference can reach says so.
            if (left.maxima.size() != right.maxima.size()
                || std::abs(left.leadInSeconds - right.leadInSeconds) > 1.0e-6
                || std::abs(left.durationSeconds - right.durationSeconds) > 1.0e-6)
                return 9.0f;
            auto worst = 0.0f;
            for (std::size_t index = 0; index < left.maxima.size(); ++index)
            {
                worst = std::max(worst, std::abs(left.maxima[index] - right.maxima[index]));
                worst = std::max(worst, std::abs(left.minima[index] - right.minima[index]));
            }
            return worst;
        };
        const auto together = render(phrase(alias, alias));
        // Retain this exact render for the roll: another resampler call
        // can pad the output by a different number of samples.
        const auto togetherDrawn = lastDrawn;
        const auto again = render(phrase(alias, alias, true));
        const auto pinnedTogether = render(phrase(alias, alias, true));
        const auto secondChanged = render(phrase(alias, other, true));
        const auto firstChanged = render(phrase(other, alias, true));
        const auto has = [](const std::map<juce::String, UtauNoteWaveform>& drawn,
                            const char* id)
        {
            return drawn.find(id) != drawn.end();
        };
        expect("both_notes_are_drawn",
               has(together, "note0") && has(together, "note1")
               && has(pinnedTogether, "note0") && has(pinnedTogether, "note1")
               && has(secondChanged, "note0") && has(firstChanged, "note1"));
        if (!has(together, "note1") || !has(secondChanged, "note0")
            || !has(firstChanged, "note1") || !has(pinnedTogether, "note0")
            || !has(pinnedTogether, "note1"))
        {
            std::cout << report.joinIntoString("|") << "|ok=0" << std::endl;
            completeCommand(4);
            return;
        }
        const auto& second = together.at("note1");

        // The oto says how far ahead of the beat this alias is sung;
        // that is where the piece starts.
        const auto timing = backend::UtauRenderer::sampleTiming(
            bank, alias, 62.0f, 100, false, false);
        const auto preutterance = timing ? timing->preutteranceSeconds : 0.0;
        report.add("lead_in=" + juce::String(second.leadInSeconds, 4)
                   + ",oto_preutterance=" + juce::String(preutterance, 4)
                   + ",piece=" + juce::String(second.durationSeconds, 3)
                   + ",note=0.500");
        expect("it_begins_before_its_note", second.leadInSeconds > 0.02);
        expect("as_far_before_as_the_oto_says",
               preutterance > 0.02
               && std::abs(second.leadInSeconds - preutterance) < 0.005);
        // And it covers more than the note: the lead-in at the front,
        // and whatever the engine made past the note's end.
        expect("and_covers_the_whole_piece", second.durationSeconds > 0.5);

        // The consonant is in this note's own waveform.  Before, it was
        // in the row of the note before it, and this half of the piece
        // was not drawn at all.
        const auto loudestIn = [](const UtauNoteWaveform& waveform,
                                  double fromSeconds, double toSeconds)
        {
            const auto buckets = static_cast<double>(waveform.maxima.size());
            if (buckets <= 0.0 || waveform.durationSeconds <= 0.0) return 0.0f;
            const auto first = static_cast<std::size_t>(std::max(0.0,
                std::floor(fromSeconds / waveform.durationSeconds * buckets)));
            const auto last = static_cast<std::size_t>(std::min(buckets,
                std::ceil(toSeconds / waveform.durationSeconds * buckets)));
            auto loudest = 0.0f;
            for (auto index = first; index < last && index < waveform.maxima.size(); ++index)
            {
                loudest = std::max(loudest, waveform.maxima[index]);
                loudest = std::max(loudest, -waveform.minima[index]);
            }
            return loudest;
        };
        const auto inTheLeadIn = loudestIn(second, 0.0, second.leadInSeconds);
        const auto inTheNote = loudestIn(second, second.leadInSeconds,
                                         second.durationSeconds);
        report.add("lead_in_peak=" + juce::String(inTheLeadIn, 3)
                   + ",note_peak=" + juce::String(inTheNote, 3));
        expect("the_consonant_is_in_this_note", inTheLeadIn > 0.01f && inTheNote > 0.01f);

        // The whole of it: the same note, rendered with its neighbour
        // and rendered without one, has to be the same waveform.  From
        // the mix it could not be -- where the two overlap, the mix
        // holds both of them added together.
        // How much two renders of the very same phrase differ at all:
        // the engine's own repeatability, and the floor under every
        // comparison below.
        if (again.find("note1") != again.end())
            report.add("same_phrase_twice="
                       + juce::String(differenceBetween(pinnedTogether.at("note1"),
                                                        again.at("note1")), 5));
        // The whole of it.  The first note's waveform must not move
        // when the second note sings something else: the second note's
        // consonant is sung during the first note, and from the mix it
        // was drawn in the first note's row -- the q of qu under the
        // note before qu.  The same in the other direction, since the
        // first note's tail crosses into the second note's stretch.
        //
        // What a note's picture must never hold is its neighbour's
        // sound.  Where it fades is a different matter: it fades as the
        // mix fades it, where the next note takes over, and that moment
        // is the next note's preutterance and overlap.  These renders
        // pin both, so the fade stands still while the syllable
        // changes -- and the stretch where the neighbour's consonant is
        // sung, which is where its sound used to leak in, is still
        // compared in full.
        const auto& first = pinnedTogether.at("note0");
        const auto& pinnedSecond = pinnedTogether.at("note1");
        const auto neighbourChanged = differenceBetween(
            first, secondChanged.at("note0"));
        const auto ownChanged = differenceBetween(
            first, firstChanged.at("note0"));
        const auto secondKept = differenceBetween(
            pinnedSecond, firstChanged.at("note1"));
        const auto secondMoved = differenceBetween(
            pinnedSecond, secondChanged.at("note1"));
        report.add("first_when_the_second_changes=" + juce::String(neighbourChanged, 5)
                   + ",first_when_itself_changes=" + juce::String(ownChanged, 5)
                   + ",second_when_the_first_changes=" + juce::String(secondKept, 5)
                   + ",second_when_itself_changes=" + juce::String(secondMoved, 5));
        expect("a_note_holds_none_of_its_neighbour",
               neighbourChanged < 1.0e-6f && secondKept < 1.0e-6f);
        // And the measurement can tell a changed note apart at all,
        // which is what says the comparison above means anything.
        expect("but_does_hold_itself",
               ownChanged > 0.01f && secondMoved > 0.01f);

        // The note's own envelope is in the picture.  A shape with a
        // silent stretch in the middle has to be drawn with a silent
        // stretch in the middle -- and the same note without the
        // envelope is loud there, so it is the envelope doing it and
        // not the recording.
        auto shaped = phrase(alias, alias);
        // Anchor the two ramps to this bank's OTO and score duration.
        // A hard-coded 200 ms lead-in shifts the second point into the
        // intended silence when the actual consonant is shorter.
        auto& shapedNote = shaped.tracks.front().clips.front().notes[1];
        shapedNote.amplitudeEnvelope = {
            { -second.leadInSeconds, 0.0f }, { 0.14, 0.0f }, { 0.15, -60.0f },
            { 0.30, -60.0f }, { 0.31, 0.0f }, { shapedNote.durationSeconds, 0.0f } };
        const auto shapedDrawn = render(shaped);
        if (shapedDrawn.find("note1") != shapedDrawn.end())
        {
            const auto& drawnShape = shapedDrawn.at("note1");
            const auto lead = drawnShape.leadInSeconds;
            const auto inTheHole = loudestIn(drawnShape, lead + 0.17, lead + 0.28);
            const auto beforeIt = loudestIn(drawnShape, lead + 0.02, lead + 0.12);
            const auto afterIt = loudestIn(drawnShape, lead + 0.33, lead + 0.45);
            const auto withoutIt = loudestIn(second, second.leadInSeconds + 0.17,
                                             second.leadInSeconds + 0.28);
            report.add("hole=" + juce::String(inTheHole, 4)
                       + ",before=" + juce::String(beforeIt, 3)
                       + ",after=" + juce::String(afterIt, 3)
                       + ",without_the_envelope=" + juce::String(withoutIt, 3));
            expect("the_envelope_is_in_the_picture",
                   inTheHole < 0.01f && beforeIt > 0.05f && afterIt > 0.05f
                   && withoutIt > 0.05f);
        }
        else expect("the_envelope_is_in_the_picture", false);

        // Where the roll actually draws them.  The measurements
        // above are of the audio; this is the half the eye sees, and
        // it is read from the roll rather than worked out again here.
        auto model = std::make_unique<ProjectModel>();
        model->replace(phrase(alias, alias));
        I18n strings;
        auto roll = std::make_unique<PianoRollComponent>(*model, strings);
        roll->setBounds(0, 0, 1200, 600);
        roll->setPixelsPerSecond(200.0f);
        roll->setShowUtauWaveforms(true);
        roll->setUtauNoteWaveforms(togetherDrawn);
        roll->diagnosticRefresh();
        const auto drawnFirst = roll->diagnosticWaveformSpan("note0");
        const auto drawnSecond = roll->diagnosticWaveformSpan("note1");
        expect("the_roll_draws_both", drawnFirst.has_value() && drawnSecond.has_value());
        if (drawnSecond)
        {
            report.add("drawn_from=" + juce::String(drawnSecond->first, 4)
                       + ",note_starts=2.5000,drawn_for="
                       + juce::String(drawnSecond->second, 4));
            // Drawn from where the piece starts, which is a lead-in
            // before the note, and for as long as the piece lasts.
            expect("drawn_where_the_piece_starts",
                   std::abs(drawnSecond->first - (2.5 - second.leadInSeconds)) < 1.0e-9);
            expect("and_drawn_for_the_whole_piece",
                   std::abs(drawnSecond->second - second.durationSeconds) < 1.0e-9);
            // Which is before the note: the thing that was wrong.
            expect("which_is_before_the_note_itself", drawnSecond->first < 2.5 - 0.02);
        }
        if (drawnFirst)
            expect("and_the_first_is_drawn_from_its_own_start",
                   std::abs(drawnFirst->first
                            - (2.0 - together.at("note0").leadInSeconds)) < 1.0e-9);

        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandUtauWaveform(const juce::StringArray& arguments, Session&)
{
    // A UTAU note has no source file to draw a thumbnail of, so what
    // is shown is the audio that came back from the resampler -- and
    // only while the note is still the one that produced it.  Both
    // halves of that matter: audio that never appears is a feature
    // that does nothing, and audio that stays after an edit is a
    // waveform that lies about what will be heard.
    const juce::File bank(arguments[1].unquoted());
    const juce::File resampler(arguments[2].unquoted());
    const auto alias = arguments.size() >= 4 ? arguments[3].unquoted()
                                             : juce::String("a");
    ProjectModel project;
    const auto trackId = project.addTrack("utau", true);
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    project.setTrackVoicebankDirectory(trackId, bank);

    // Two notes, so "this one changed and that one did not" is a
    // question the answer can distinguish.
    ProjectData built = project.snapshot();
    ClipData clip;
    clip.id = "clip";
    clip.startSeconds = 0.0;
    clip.durationSeconds = 5.0;
    for (int index = 0; index < 2; ++index)
    {
        NoteData note;
        note.id = "note" + juce::String(index);
        note.label = alias;
        // Well into the song on purpose.  A UTAU render trims the
        // buffer to the selection and shifts the notes it sends back
        // to zero, and a fixture that starts in the first second never
        // exercises that shift -- which is where the note the engine
        // hashes stops being the note the roll hashes.
        note.startSeconds = 2.0 + 0.7 * index;
        note.durationSeconds = 0.5;
        note.midiNote = 60.0f + 2.0f * index;
        note.sourceMidiCenter = note.midiNote;
        note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
        note.contour.push_back({ note.durationSeconds, 0.0f, 0.0f, true });
        clip.notes.push_back(std::move(note));
    }
    built.tracks.front().clips.push_back(std::move(clip));

    AudioEngine engine;
    engine.setUtauResamplerFile(resampler);
    engine.prepareToPlay(512, 48'000.0);
    engine.selectEveryUtauNote(built);
    engine.syncProject(built);
    // The render runs on a pool thread; wait for it the way the window
    // does, by asking whether anything is still in flight.
    for (int tries = 0; tries < 600 && engine.renderProgress(); ++tries)
        juce::Thread::sleep(100);
    engine.refreshUtauWaveforms();
    const auto waveforms = engine.utauNoteWaveforms();

    const auto findFor = [&waveforms](const juce::String& id)
        -> const UtauNoteWaveform*
    {
        if (waveforms == nullptr) return nullptr;
        for (const auto& waveform : *waveforms)
            if (waveform.noteId == id) return &waveform;
        return nullptr;
    };
    const auto& notes = built.tracks.front().clips.front().notes;
    const auto* first = findFor(notes[0].id);
    const auto* second = findFor(notes[1].id);
    const auto bothRendered = first != nullptr && second != nullptr;

    // Peaks, and not a flat line: a note that rendered silence has
    // nothing worth drawing and the point is to show what is there.
    auto audible = 0;
    for (const auto* found : { first, second })
        if (found != nullptr)
        {
            auto loudest = 0.0f;
            for (const auto value : found->maxima) loudest = std::max(loudest, value);
            for (const auto value : found->minima) loudest = std::max(loudest, -value);
            if (loudest > 0.01f) ++audible;
        }

    // Unedited, each waveform belongs to the note it is drawn under.
    const auto matchesBefore = bothRendered
        && first->renderHash == AudioEngine::utauNoteRenderHash(notes[0])
        && second->renderHash == AudioEngine::utauNoteRenderHash(notes[1]);

    // Edit the first note.  Its waveform must stop matching, and the
    // other note's must not: an edit hides its own note, not the song.
    auto edited = built;
    edited.tracks.front().clips.front().notes[0].midiNote += 3.0f;
    const auto& changed = edited.tracks.front().clips.front().notes;
    const auto hidesTheEdited = bothRendered
        && first->renderHash != AudioEngine::utauNoteRenderHash(changed[0]);
    const auto keepsTheOther = bothRendered
        && second->renderHash == AudioEngine::utauNoteRenderHash(changed[1]);

    // Every field the renderer reads has to count as an edit, or a
    // waveform outlives the sound it stood for.  These are the ones a
    // UTAU note is actually worked on through.
    const auto hashOf = [](NoteData note) { return AudioEngine::utauNoteRenderHash(note); };
    const auto base = hashOf(notes[0]);
    auto everyEditCounts = true;
    {
        auto note = notes[0]; note.label = alias + "x";
        everyEditCounts = everyEditCounts && hashOf(note) != base;
    }
    {
        auto note = notes[0]; note.durationSeconds += 0.05;
        everyEditCounts = everyEditCounts && hashOf(note) != base;
    }
    {
        auto note = notes[0]; note.utauFlags = "g5";
        everyEditCounts = everyEditCounts && hashOf(note) != base;
    }
    {
        auto note = notes[0]; note.utauConsonantVelocity = 150;
        everyEditCounts = everyEditCounts && hashOf(note) != base;
    }
    {
        // STP reads a different part of the recording, so the note
        // sounds different and the waveform drawn for it is stale.
        auto note = notes[0]; note.utauStpSeconds = 0.05;
        everyEditCounts = everyEditCounts && hashOf(note) != base;
    }
    {
        // Whether a stretch of the envelope runs straight in amplitude
        // changes what is heard just as its points do.
        auto note = notes[0];
        note.amplitudeEnvelope = { { -0.05, -60.0f }, { 0.05, 0.0f }, { 0.2, -60.0f } };
        const auto inDb = hashOf(note);
        note.amplitudeEnvelope[1].linearToNext = true;
        everyEditCounts = everyEditCounts && hashOf(note) != inDb;
    }
    {
        // So does a note's own oto, and a number changed inside it.
        auto note = notes[0]; note.utauOto.enabled = true;
        const auto ownOto = hashOf(note);
        everyEditCounts = everyEditCounts && ownOto != base;
        note.utauOto.preutteranceMs += 10.0;
        everyEditCounts = everyEditCounts && hashOf(note) != ownOto;
    }
    {
        auto note = notes[0]; note.gain = 0.5f;
        everyEditCounts = everyEditCounts && hashOf(note) != base;
    }
    {
        auto note = notes[0]; note.vibratoEnabled = true;
        everyEditCounts = everyEditCounts && hashOf(note) != base;
    }
    {
        auto note = notes[0];
        note.pitchControlPoints.push_back({ 0.1, 62.0f });
        everyEditCounts = everyEditCounts && hashOf(note) != base;
    }
    // And an untouched copy still hashes the same, or nothing would
    // ever be drawn at all.
    const auto stableWhenUntouched = hashOf(notes[0]) == base;

    const auto ok = bothRendered && audible == 2 && matchesBefore
        && hidesTheEdited && keepsTheOther && everyEditCounts
        && stableWhenUntouched;
    std::cout << "notes_with_waveforms=" << (bothRendered ? 2 : 0)
              << "|audible=" << audible
              << "|match_before_editing=" << (matchesBefore ? 1 : 0)
              << "|an_edit_hides_its_note=" << (hidesTheEdited ? 1 : 0)
              << "|and_leaves_the_others=" << (keepsTheOther ? 1 : 0)
              << "|every_edit_counts=" << (everyEditCounts ? 1 : 0)
              << "|untouched_stays_the_same=" << (stableWhenUntouched ? 1 : 0)
              << "|buckets=" << (first != nullptr ? first->maxima.size() : 0u)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandHfPrewarm(const juce::StringArray& arguments, Session&)
{
    // The first HF note of a session waited 10-20 s for the vocoder
    // daemon to load.  The window now starts it when it opens.
    //
    // A stand-in daemon is started rather than the real one: it
    // listens on a free port, writes down each time it is started and
    // whether it was handed this process's handles, and leaves when
    // told.  The interpreter is named on the command line.
    [&arguments]
    {
        using Renderer = backend::UtauRenderer;
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        const juce::String python = arguments[1].unquoted();
        const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-hf-prewarm-" + juce::Uuid().toDashedString());

        // ---- the interpreter, read as the engine reads python.txt
        const auto engineWith = [&root](const juce::String& name, const juce::String* pythonTxt)
        {
            const auto folder = root.getChildFile(name);
            folder.getChildFile("hf_backend").createDirectory();
            folder.getChildFile("WCSNDM.exe").replaceWithText("stand-in");
            if (pythonTxt != nullptr)
                folder.getChildFile("hf_backend").getChildFile("python.txt")
                    .replaceWithText(*pythonTxt, false, false, nullptr);
            return folder;
        };
        const juce::String absolute = "D:\\tools\\pythonw.exe\r\n";
        const juce::String relative = "  \tpython\\pythonw.exe \r\n";
        const juce::String unc = "\\\\server\\share\\pythonw.exe";
        const juce::String blank = "   \r\n";
        const juce::String cjk = juce::String::fromUTF8(u8"E:\\\u58f0\u97f3\\pythonw.exe");
        const auto none = engineWith("none", nullptr);
        expect("no_python_txt_means_pythonw", Renderer::hfDaemonInterpreter(none) == "pythonw");
        expect("absolute_as_written",
               Renderer::hfDaemonInterpreter(engineWith("abs", &absolute)) == "D:\\tools\\pythonw.exe");
        const auto rel = engineWith("rel", &relative);
        expect("relative_from_the_engine_folder",
               Renderer::hfDaemonInterpreter(rel) == rel.getFullPathName() + "\\python\\pythonw.exe");
        expect("unc_as_written",
               Renderer::hfDaemonInterpreter(engineWith("unc", &unc)) == "\\\\server\\share\\pythonw.exe");
        const auto blankFolder = engineWith("blank", &blank);
        expect("blank_line_like_the_engine",
               Renderer::hfDaemonInterpreter(blankFolder) == blankFolder.getFullPathName() + "\\pythonw");
        expect("utf8_path", Renderer::hfDaemonInterpreter(engineWith("cjk", &cjk)) == cjk);

        // ---- starting it
        auto port = 0;
        {
            juce::StreamingSocket listener;
            if (listener.createListener(0, "127.0.0.1")) port = listener.getBoundPort();
        }
        const auto engine = engineWith("engine", &python);
        const auto backend = engine.getChildFile("hf_backend");
        backend.getChildFile("port.txt").replaceWithText(juce::String(port));
        backend.getChildFile("hf_daemon.py").replaceWithText(
            "import os, socket, sys, time\n"
            "here = os.path.dirname(os.path.abspath(__file__))\n"
            "port = int(open(os.path.join(here, 'port.txt')).read())\n"
            "with open(os.path.join(here, 'launches.txt'), 'a') as log:\n"
            "    log.write('%d %d %d %s\\n' % (os.getpid(), sys.stdout is None, sys.stderr is None, os.getcwd()))\n"
            "s = socket.socket(); s.bind(('127.0.0.1', port)); s.listen(5); s.settimeout(0.3)\n"
            "end = time.time() + 40\n"
            "while time.time() < end and not os.path.exists(os.path.join(here, 'quit.txt')):\n"
            "    try:\n"
            "        c, _ = s.accept(); c.close()\n"
            "    except OSError:\n"
            "        pass\n", false, false, "\n");
        const auto listening = [port]
        {
            juce::StreamingSocket probe;
            return probe.connect("127.0.0.1", port, 200);
        };
        const auto launches = [&backend]
        {
            return juce::StringArray::fromLines(
                backend.getChildFile("launches.txt").loadFileAsString().trim());
        };
        const auto waitFor = [](std::function<bool()> condition, int ms)
        {
            const auto until = juce::Time::getMillisecondCounterHiRes() + ms;
            while (!condition() && juce::Time::getMillisecondCounterHiRes() < until)
                juce::Thread::sleep(50);
            return condition();
        };
        expect("premise_port_free", port > 0 && !listening());

        // An engine whose hf_backend has no daemon in it -- a working
        // interpreter named, and nothing for it to run.
        const auto bare = engineWith("bare", &python);
        expect("no_daemon_script_nothing_started",
               !Renderer::startHfDaemonIfNeeded(bare.getChildFile("WCSNDM.exe"), port));

        const auto started = Renderer::startHfDaemonIfNeeded(engine.getChildFile("WCSNDM.exe"), port);
        const auto up = waitFor(listening, 15000);
        expect("started_and_listening", started && up);
        const auto first = launches();
        const auto fields = juce::StringArray::fromTokens(first.isEmpty() ? juce::String() : first[0], " ", "");
        expect("started_once", first.size() == 1);
        expect("no_handles_handed_on", fields.size() >= 3 && fields[1] == "1" && fields[2] == "1");
        expect("runs_in_its_own_folder", first.size() == 1
               && juce::File(first[0].fromFirstOccurrenceOf(" ", false, false)
                                 .fromFirstOccurrenceOf(" ", false, false)
                                 .fromFirstOccurrenceOf(" ", false, false)) == backend);

        // Asked again while it listens -- now and from the background --
        // nothing more is started.
        const auto again = Renderer::startHfDaemonIfNeeded(engine.getChildFile("WCSNDM.exe"), port);
        juce::Thread::sleep(1500);
        expect("not_started_twice", !again && launches().size() == 1);

        const auto stopStarted = juce::Time::getMillisecondCounterHiRes();
        Renderer::shutdownHfDaemon();
        expect("owned_daemon_stopped_on_shutdown", waitFor([&listening] { return !listening(); }, 3000));
        expect("shutdown_is_prompt", juce::Time::getMillisecondCounterHiRes() - stopStarted < 3000);
        expect("shutdown_prevents_daemon_restart", !Renderer::startHfDaemonIfNeeded(engine.getChildFile("WCSNDM.exe"), port));
        juce::Thread::sleep(300);
        root.deleteRecursively();

        std::cout << "port=" << port << "|" << report.joinIntoString("|")
                  << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandAnchorFrequency(const juce::StringArray&, Session&)
{
    // 输入音高: a pitch anchor put where a typed frequency says,
    // rather than dragged to it.  The roll's vertical axis is MIDI, so
    // the number has to be turned into one -- and then reach the
    // contour, which is what actually sounds off a UTAU track.
    I18n strings;
    using Roll = PianoRollComponent;

    const auto midiOf = [](double hertz)
    {
        return Roll::anchorMidiForFrequency(hertz);
    };
    const auto near = [](std::optional<float> got, double wanted)
    {
        return got.has_value() && std::abs(static_cast<double>(*got) - wanted)
            < 0.01;
    };
    const auto readsTheStandardPitches = near(midiOf(440.0), 69.0)
        && near(midiOf(220.0), 57.0) && near(midiOf(880.0), 81.0)
        && near(midiOf(261.6255653), 60.0) && near(midiOf(27.5), 21.0);
    // The ends of the MIDI range are in.  Outside it there is no row
    // for the point to sit on, and a slip of the keyboard would throw
    // it somewhere the line cannot be seen or dragged back from.
    const auto keepsToTheKeyboard = midiOf(8.18).has_value()
        && midiOf(12543.0).has_value()
        && !midiOf(8.0).has_value() && !midiOf(13000.0).has_value();
    // And nothing that is not a frequency at all.
    const auto refusesNonsense = !midiOf(0.0).has_value()
        && !midiOf(-440.0).has_value()
        && !midiOf(std::numeric_limits<double>::quiet_NaN()).has_value()
        && !midiOf(std::numeric_limits<double>::infinity()).has_value();
    // Back the other way, so the box opens on the pitch the point has.
    auto worstRoundTrip = 0.0;
    for (const auto hertz : { 55.0, 110.0, 261.6255653, 440.0, 1000.0, 3520.0 })
    {
        const auto midi = midiOf(hertz);
        if (!midi) { worstRoundTrip = 1.0e9; break; }
        worstRoundTrip = std::max(worstRoundTrip,
            std::abs(Roll::anchorFrequencyForMidi(*midi) - hertz) / hertz);
    }
    const auto roundTrips = worstRoundTrip < 1.0e-5;

    // A note with a line that goes somewhere, so a point moving is
    // visible against the ones that do not.
    ProjectModel project;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-hz-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=f\r\n"
                        "[#0000]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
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
    const auto noteId = project.snapshot().tracks.front()
        .clips.front().notes.front().id;
    std::vector<PitchCurveEditPoint> bent;
    bent.push_back({ 0.0, 60.0f });
    bent.push_back({ 0.4, 67.0f });
    bent.push_back({ 0.8, 55.0f });
    bent.push_back({ 1.0, 60.0f });
    const auto bentSet = project.setNotePitchCurve(noteId, bent, true);
    const auto noteNow = [&project]
    {
        return project.snapshot().tracks.front().clips.front().notes.front();
    };
    const auto anchors = noteNow().pitchControlPoints;
    const auto startedBent = bentSet && anchors.size() == 4;

    // One point moves and nothing else does -- not its time, not the
    // shape of the segment into it, not its neighbours.
    const auto moved = Roll::anchorsWithFrequency(anchors, 1, 880.0);
    const auto onlyThatPointMoved = startedBent
        && moved.size() == anchors.size()
        && std::abs(moved[1].targetMidi - 81.0f) < 0.01f
        && std::abs(moved[0].targetMidi - anchors[0].targetMidi) < 1.0e-6f
        && std::abs(moved[2].targetMidi - anchors[2].targetMidi) < 1.0e-6f
        && std::abs(moved[3].targetMidi - anchors[3].targetMidi) < 1.0e-6f
        && std::abs(moved[1].timeSeconds - anchors[1].timeSeconds) < 1.0e-12
        && moved[1].shape == anchors[1].shape
        && std::abs(moved[1].bezierX1 - anchors[1].bezierX1) < 1.0e-6f;
    // A number that is not a pitch writes nothing at all, rather than
    // moving the point somewhere it cannot be found.
    const auto writesNothingOnNonsense =
        Roll::anchorsWithFrequency(anchors, 1, 0.0).empty()
        && Roll::anchorsWithFrequency(anchors, 1, -5.0).empty()
        && Roll::anchorsWithFrequency(anchors, -1, 440.0).empty()
        && Roll::anchorsWithFrequency(anchors, 99, 440.0).empty();

    // It is on the menu that is actually built, and usable on the
    // first point too: this is about the point, not the segment
    // leading into it, and the first point has no segment.
    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);
    roll.setFocusedClip(clipId);
    roll.diagnosticRefresh();
    const auto has = [](const std::vector<int>& items, int id)
    {
        return std::find(items.begin(), items.end(), id) != items.end();
    };
    const auto onTheMenu = has(roll.diagnosticAnchorMenuIds(noteId, 1), 9)
        && has(roll.diagnosticEnabledAnchorMenuIds(noteId, 1), 9);
    const auto onTheFirstPointToo =
        has(roll.diagnosticAnchorMenuIds(noteId, 0), 9)
        && has(roll.diagnosticEnabledAnchorMenuIds(noteId, 0), 9);
    // And greyed where there is no point to move.
    const auto greyWithoutAPoint =
        !has(roll.diagnosticEnabledAnchorMenuIds(noteId, 99), 9);
    // The rest of the menu is as it was: the segment shapes are for a
    // segment, so the first point still does not offer them.
    const auto interiorIds = roll.diagnosticAnchorMenuIds(noteId, 1);
    const auto firstIds = roll.diagnosticAnchorMenuIds(noteId, 0);
    const auto menuOtherwiseUnchanged = has(interiorIds, 2)
        && has(interiorIds, 6) && has(interiorIds, 7) && has(interiorIds, 8)
        && !has(firstIds, 2) && !has(firstIds, 6)
        && has(firstIds, 7) && has(firstIds, 8);

    // Through the model, which is what will be heard: the curve is
    // written into the contour as cents away from the note's pitch, so
    // a typed 880 has to arrive there as +2100 and not merely as a dot
    // drawn higher up.
    project.setNotePitchCurve(noteId, moved, true);
    const auto after = noteNow();
    const auto anchorKept = after.pitchControlPoints.size() == moved.size()
        && std::abs(after.pitchControlPoints[1].targetMidi - 81.0f) < 0.01f;
    auto atTheAnchor = 0.0f;
    auto foundAFrame = false;
    for (const auto& point : after.contour)
        if (point.hasManualTarget
            && std::abs(point.timeSeconds - 0.4) < 0.01)
        {
            atTheAnchor = point.manualTargetCents;
            foundAFrame = true;
        }
    const auto wanted = (81.0f - after.midiNote) * 100.0f;
    const auto reachesTheSound = anchorKept && foundAFrame
        && std::abs(atTheAnchor - wanted) < 30.0f;

    // Every id the menu offers has to be one the handler acts on, or
    // an item is there to be clicked and nothing happens.
    auto everyItemIsHandled = !interiorIds.empty() && !firstIds.empty();
    for (const auto ids : { interiorIds, firstIds })
        for (const auto id : ids)
            if (!Roll::anchorMenuChoiceHandled(id)) everyItemIsHandled = false;

    const auto ok = everyItemIsHandled && readsTheStandardPitches
        && keepsToTheKeyboard
        && refusesNonsense && roundTrips && startedBent
        && onlyThatPointMoved && writesNothingOnNonsense && onTheMenu
        && onTheFirstPointToo && greyWithoutAPoint
        && menuOtherwiseUnchanged && reachesTheSound;
    std::cout << "every_item_is_handled=" << (everyItemIsHandled ? 1 : 0)
              << "|reads_the_standard_pitches=" << (readsTheStandardPitches ? 1 : 0)
              << "|keeps_to_the_keyboard=" << (keepsToTheKeyboard ? 1 : 0)
              << "|refuses_nonsense=" << (refusesNonsense ? 1 : 0)
              << "|round_trips=" << (roundTrips ? 1 : 0)
              << "|started_bent=" << (startedBent ? 1 : 0)
              << "|only_that_point_moved=" << (onlyThatPointMoved ? 1 : 0)
              << "|writes_nothing_on_nonsense=" << (writesNothingOnNonsense ? 1 : 0)
              << "|on_the_menu=" << (onTheMenu ? 1 : 0)
              << "|on_the_first_point_too=" << (onTheFirstPointToo ? 1 : 0)
              << "|grey_without_a_point=" << (greyWithoutAPoint ? 1 : 0)
              << "|menu_otherwise_unchanged=" << (menuOtherwiseUnchanged ? 1 : 0)
              << "|reaches_the_sound=" << (reachesTheSound ? 1 : 0)
              << "|cents=" << juce::String(atTheAnchor, 1)
              << "/" << juce::String(wanted, 1)
              << "|worst_round_trip=" << juce::String(worstRoundTrip, 9)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandStretchItems(const juce::StringArray&, Session&)
{
    // The stretch picker configures the Signalsmith stretcher's
    // analysis clock, and NSF-HiFiGAN reads the same value as a splice
    // order.  Nobody else receives it: mld5, mld3, WORLD and llsm2
    // stretch from the time map inside their own renderers, and their
    // request structs have no such field, so every item there rendered
    // byte-identical audio while the diagnostic label moved.  Offer it
    // only where it lands.
    const auto items = [](int pitchItem)
    {
        return MainComponent::stretchAlgorithmItemsFor(pitchItem);
    };
    // Pitch picker ids: 1 mld5, 2 nsf-hifigan, 3 WORLD,
    //                   4 vslib, 5 mld3, 6 llsm2.
    const auto neural = items(2) == std::vector<int> { 1, 2, 5, 6, 7 };
    const auto signalsmith = items(4) == std::vector<int> { 1, 3, 4 };
    const auto ownStretchers = items(1) == std::vector<int>{1}
        && items(3) == std::vector<int>{1}
        && items(5) == std::vector<int>{1} && items(6) == std::vector<int>{1};
    // A UTAU item id, which is none of the above.
    const auto utau = items(7) == std::vector<int>{1} && items(0) == std::vector<int>{1};

    // The two orders NSF names are its own; the three Signalsmith
    // clocks are vslib's.  Neither list may carry the other's, or the
    // picker is once again offering a setting the backend drops.
    const auto neuralOrders = items(2);
    const auto stretcherClocks = items(4);
    const auto lacks = [](const std::vector<int>& list, int item)
    {
        return std::find(list.begin(), list.end(), item) == list.end();
    };
    const auto keepsThemApart = lacks(neuralOrders, 3) && lacks(neuralOrders, 4)
        && lacks(stretcherClocks, 2) && lacks(stretcherClocks, 5) && lacks(stretcherClocks, 6);
    // Melodyne Hybrid is the shared default and heads every list that
    // exists, so a picker losing its selection can fall back to id 1.
    const auto sharedDefault = neuralOrders.front() == 1 && stretcherClocks.front() == 1;

    const auto ok = neural && signalsmith && ownStretchers && utau
        && keepsThemApart && sharedDefault;
    std::cout << "nsf_offers_distinct_mel_stretches=" << (neural ? 1 : 0)
              << "|vslib_offers_its_three_clocks=" << (signalsmith ? 1 : 0)
              << "|other_backends_offer_native_stretch="
              << (ownStretchers ? 1 : 0)
              << "|utau_offers_native_stretch=" << (utau ? 1 : 0)
              << "|the_two_lists_stay_apart=" << (keepsThemApart ? 1 : 0)
              << "|melodyne_hybrid_heads_both=" << (sharedDefault ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandRenderOrder(const juce::StringArray&, Session&)
{
    MainComponent window;
    const auto pickerWorks = window.diagnosticRenderOrderPicker();
    // stretchSpliceThenPitch: clips joined by a Melodyne pitch join are
    // decoded as one phrase and cut up afterwards, instead of being
    // decoded apart and spliced.  Two things carry that -- which clips
    // are grouped, and that the one pitch line glides across the seam
    // rather than stepping the way two independent renders would.
    const auto recording = juce::File::getSpecialLocation(
        juce::File::tempDirectory).getChildFile("hachi-order-smoke.wav");
    const auto clipAt = [&recording](double start, double sourceOffset,
                                     double length, float midi,
                                     bool joinsNext, bool joinsPrevious)
    {
        ClipData clip;
        clip.id = juce::Uuid().toDashedString();
        clip.sourceFile = recording;
        clip.startSeconds = start;
        clip.sourceOffsetSeconds = sourceOffset;
        clip.sourceDurationSeconds = length;
        clip.durationSeconds = length;
        clip.glideConnectedToNext = joinsNext;
        clip.glideConnectedFromPrevious = joinsPrevious;
        NoteData note;
        note.id = juce::Uuid().toDashedString();
        note.startSeconds = 0.0;
        note.durationSeconds = length;
        note.midiNote = midi;
        note.sourceMidiCenter = midi;
        clip.notes.push_back(note);
        return clip;
    };
    // A recording for the clips to point at: glideChains asks whether
    // the file is really there, so a made-up path would group nothing.
    {
        constexpr auto rate = 44100.0;
        juce::AudioBuffer<float> tone(1, static_cast<int>(rate * 2.0));
        for (int sample = 0; sample < tone.getNumSamples(); ++sample)
            tone.setSample(0, sample, static_cast<float>(
                0.3 * std::sin(2.0 * juce::MathConstants<double>::pi
                               * 220.0 * sample / rate)));
        recording.deleteFile();
        juce::WavAudioFormat wav;
        if (auto stream = recording.createOutputStream())
            if (auto writer = std::unique_ptr<juce::AudioFormatWriter>(
                    wav.createWriterFor(stream.release(), rate, 1, 16, {}, 0)))
                writer->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples());
    }

    const auto first = clipAt(0.0, 0.0, 0.5, 60.0f, true, false);
    const auto second = clipAt(0.5, 0.5, 0.5, 72.0f, false, true);
    std::vector<const ClipData*> pair { &first, &second };
    const auto chains = AudioEngine::glideChains(pair);
    const auto groupsThePair = chains.size() == 1 && chains.front().size() == 2
        && chains.front()[0] == &first && chains.front()[1] == &second;

    // Marked, but its source range does not continue the first clip's:
    // a different take, not a split of one continuous one.
    const auto elsewhere = clipAt(0.5, 1.4, 0.5, 72.0f, false, true);
    std::vector<const ClipData*> apart { &first, &elsewhere };
    const auto leavesADifferentTake = AudioEngine::glideChains(apart).empty();

    // A join with nothing on the other side of it is not a phrase.
    std::vector<const ClipData*> lonely { &first };
    const auto leavesALoneClip = AudioEngine::glideChains(lonely).empty();

    // Neither is a pair with no join marked between them.
    const auto plainFirst = clipAt(0.0, 0.0, 0.5, 60.0f, false, false);
    const auto plainSecond = clipAt(0.5, 0.5, 0.5, 72.0f, false, false);
    std::vector<const ClipData*> unmarked { &plainFirst, &plainSecond };
    const auto leavesUnmarkedClips = AudioEngine::glideChains(unmarked).empty();

    // The one request over the pair: it spans both, and its pitch line
    // leaves the seam at the first clip's note and arrives at the
    // second's, instead of stepping between them in one frame.
    TrackData track;
    track.pitchAlgorithm = PitchAlgorithm::nsfHifigan;
    track.renderOrder = RenderOrder::stretchSpliceThenPitch;
    const auto request = AudioEngine::mergedRequestFor(pair, track, {}, {});
    const auto coversBoth = std::abs(request.targetDurationSeconds - 1.0) < 1.0e-6
        && std::abs(request.sourceDurationSeconds - 1.0) < 1.0e-6;
    // A legacy recording need not specify sourceDurationSeconds. Check the
    // shifted second knot as well as the overall span of the joined phrase.
    auto legacyFirst = first, legacySecond = second;
    legacyFirst.sourceDurationSeconds = legacySecond.sourceDurationSeconds = 0.0;
    legacyFirst.sourceTimeMap = { {0.,0.}, {.3,.15,true}, {.5,.5} };
    legacySecond.sourceTimeMap = { {0.,0.}, {.2,.35,true}, {.5,.5} };
    const std::vector<const ClipData*> legacyPair { &legacyFirst, &legacySecond };
    const auto warped = AudioEngine::mergedRequestFor(legacyPair, track, {}, {});
    const auto hasKnot = [&](double target, double source)
    {
        return std::any_of(warped.timeMap.begin(), warped.timeMap.end(), [&](const auto& point)
        {
            return std::abs(point.targetSeconds - target) < 1.0e-7
                && std::abs(point.sourceSeconds - source) < 1.0e-7;
        });
    };
    const auto retainsTimeHandles = AudioEngine::glideChains(legacyPair).size() == 1
        && std::abs(warped.sourceDurationSeconds - 1.0) < 1.0e-7
        && hasKnot(.3,.15) && hasKnot(.5,.5) && hasKnot(.7,.85) && hasKnot(1.,1.);
    auto monotonic = !request.timeMap.empty();
    for (std::size_t index = 1; index < request.timeMap.size(); ++index)
        if (request.timeMap[index].targetSeconds < request.timeMap[index - 1].targetSeconds
            || request.timeMap[index].sourceSeconds < request.timeMap[index - 1].sourceSeconds)
            monotonic = false;
    constexpr auto seamFrame = static_cast<std::size_t>(100);  // 0.5 s at 5 ms
    const auto atSeam = seamFrame < request.targetMidi.size()
        ? request.targetMidi[seamFrame] : 0.0f;
    const auto afterSeam = seamFrame + 40 < request.targetMidi.size()
        ? request.targetMidi[seamFrame + 40] : 0.0f;
    const auto glidesTheSeam = std::abs(atSeam - 60.0f) < 0.5f
        && std::abs(afterSeam - 72.0f) < 0.5f;

    // End to end: the engine decides to decode one phrase under this
    // order, and none at all under the one that splices.
    ProjectData project;
    TrackData composed;
    composed.id = juce::Uuid().toDashedString();
    composed.compose = true;
    composed.pitchAlgorithm = PitchAlgorithm::nsfHifigan;
    composed.renderOrder = RenderOrder::stretchSpliceThenPitch;
    composed.clips = { first, second };
    project.tracks.push_back(composed);
    AudioEngine engine;
    engine.prepareToPlay(512, 48'000.0);
    engine.syncProject(project);
    const auto mergedPhrases = engine.diagnosticMergedPhraseCount();
    project.tracks.front().renderOrder = RenderOrder::processThenSplice;
    engine.syncProject(project);
    const auto splicedPhrases = engine.diagnosticMergedPhraseCount();
    recording.deleteFile();

    const auto ok = pickerWorks && groupsThePair && leavesADifferentTake && leavesALoneClip
        && leavesUnmarkedClips && coversBoth && monotonic && glidesTheSeam && retainsTimeHandles
        && mergedPhrases == 1 && splicedPhrases == 0;
    std::cout << "ui_picker_visible_and_wired=" << (pickerWorks ? 1 : 0)
              << "|groups_a_joined_pair=" << (groupsThePair ? 1 : 0)
              << "|leaves_a_different_take=" << (leavesADifferentTake ? 1 : 0)
              << "|leaves_a_lone_clip=" << (leavesALoneClip ? 1 : 0)
              << "|leaves_unmarked_clips=" << (leavesUnmarkedClips ? 1 : 0)
              << "|one_request_covers_both=" << (coversBoth && monotonic ? 1 : 0)
              << "|legacy_time_handles=" << (retainsTimeHandles ? 1 : 0)
              << "|pitch_glides_the_seam=" << (glidesTheSeam ? 1 : 0)
              << " (" << atSeam << " -> " << afterSeam << ")"
              << "|phrases_merged=" << mergedPhrases
              << "|phrases_spliced=" << splicedPhrases
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandLlsm2Length(const juce::StringArray&, Session&)
{
    // RenderService reports a failed LLSM2 render without substituting
    // another backend. Exercise both acceptance and refusal directly.
    constexpr auto sampleRate = 44100.0;
    constexpr auto framePeriodMs = 5.0;
    const auto sung = [](double seconds)
    {
        // A voiced tone: a sawtooth has the harmonics LLSM2's layer-1
        // analysis needs to find an F0 and fit a glottal source to.
        const auto count = static_cast<int>(seconds * sampleRate);
        juce::AudioBuffer<float> buffer(1, count);
        for (int sample = 0; sample < count; ++sample)
        {
            const auto phase = std::fmod(220.0 * sample / sampleRate, 1.0);
            buffer.setSample(0, sample, static_cast<float>(0.4 * (2.0 * phase - 1.0)));
        }
        return buffer;
    };
    const auto renderSeconds = [&](double seconds)
    {
        const auto source = sung(seconds);
        const auto frames = static_cast<std::size_t>(seconds * 1000.0 / framePeriodMs) + 2;
        const std::vector<float> from(frames, 57.0f);
        const std::vector<float> to(frames, 60.0f);
        const std::vector<float> flat(frames, 0.0f);
        return backend::Llsm2Renderer::render(
            source, source.getNumSamples(), sampleRate, framePeriodMs,
            from, to, flat, flat, {});
    };
    const auto sounds = [](const juce::AudioBuffer<float>& buffer)
    {
        return buffer.getNumSamples() > 0 && buffer.getMagnitude(0, buffer.getNumSamples()) > 0.005f;
    };
    // Ten seconds: past the old bound, well inside the new one.
    const auto heldNote = renderSeconds(10.0);
    const auto rendersAHeldNote = sounds(heldNote);
    // And past the new one it still refuses, so the bound is a bound
    // and not just a larger number nothing enforces.
    const auto absurd = renderSeconds(130.0);
    const auto stillBounded = absurd.getNumSamples() == 0;

    // Source frames 14 and 84 map to target frames 20.16 and 104.64.
    // Interpolating MIDI across either 0/57 boundary invents a sub-40 Hz F0.
    auto source = sung(0.5);
    juce::Random rng(0x1512);
    for (int i = 0; i < source.getNumSamples(); ++i)
        if (i < 3200 || i >= 18522)
            source.setSample(0, i, 0.1f * (2.f * rng.nextFloat() - 1.f));
    constexpr int count = 26460; // 600 ms
    const std::vector<backend::TimeMapPoint> map{{0., 0.}, {.36, .25}, {.6, .5}};
    std::vector<float> from(121, 0.f);
    std::fill(from.begin() + 21, from.begin() + 105, 57.f);
    auto to = from;
    std::fill(to.begin() + 32, to.begin() + 93, 60.f);
    juce::AudioBuffer<float> noise;
    const auto warped = backend::Llsm2Renderer::render(
        source, count, sampleRate, framePeriodMs, from, to, {}, {}, map, &noise);
    const auto exact = warped.getNumSamples() == count && warped.getNumChannels() == 1;
    const auto breath = noise.getNumSamples() == count && noise.getNumChannels() == 1
        && noise.getRMSLevel(0, 882, 2205) > 1.e-4f && noise.getRMSLevel(0, 24255, 1323) > 1.e-4f;

    // Estimate the voiced centre independently of the requested pitch.
    double best = 0., measuredHz = 0.;
    if (exact)
    {
        const auto* pcm = warped.getReadPointer(0);
        for (int lag = 140; lag <= 220; ++lag)
        {
            double xx = 0., yy = 0., xy = 0.;
            for (int i = 8820; i < 17640; ++i)
            {
                const double x = pcm[i], y = pcm[i + lag];
                xx += x * x; yy += y * y; xy += x * y;
            }
            const auto correlation = xy / std::sqrt(std::max(1.e-30, xx * yy));
            if (correlation > best) { best = correlation; measuredHz = sampleRate / lag; }
        }
    }
    const auto raised = best > .35 && std::abs(measuredHz - 261.626) < 6.;
    to[60] = 21.f; // Explicit 27.5 Hz, not a voicing transition.
    const auto rejectsLow = backend::Llsm2Renderer::render(
        source, count, sampleRate, framePeriodMs, from, to, {}, {}, map).getNumSamples() == 0;

    std::cout << "a_ten_second_note_renders=" << (rendersAHeldNote ? 1 : 0)
              << "|samples=" << heldNote.getNumSamples()
              << "|past_the_cap_is_refused=" << (stillBounded ? 1 : 0)
              << "|warped_samples=" << warped.getNumSamples() << "|noise_edges=" << breath
              << "|raised_hz=" << measuredHz << "|correlation=" << best << "|rejects_low_f0=" << rejectsLow
              << std::endl;
    completeCommand(rendersAHeldNote && stillBounded && exact && breath && raised && rejectsLow ? 0 : 4);
}

static void commandGlideSeam(const juce::StringArray&, Session&)
{
    // Melodyne joins two elements with followingJoin.joinsPitches; the
    // importer reads that into the notes on either side.  A seam like
    // that is crossfaded by the mixer, so the neural decoder must not
    // fade its own 3 ms edge into it as well -- two fades over one
    // seam is a dip at every join.  What decides it is one rule, used
    // by the fade and by the guard alike.
    const auto clipAt = [](double start, double length, bool joinsNext,
                           bool joinsPrevious)
    {
        ClipData clip;
        clip.startSeconds = start;
        clip.durationSeconds = length;
        NoteData note;
        note.connectedToPrevious = joinsPrevious;
        note.connectedToNext = joinsNext;
        clip.notes.push_back(note);
        return clip;
    };
    // Back to back, and both sides say they are joined.
    const auto left = clipAt(0.0, 1.0, true, false);
    const auto right = clipAt(1.0, 1.0, false, true);
    const auto joined = AudioEngine::clipsJoinAt(left, right, true)
        && AudioEngine::clipsJoinAt(right, left, false);

    // Touching but not marked: an ordinary abutment, which still wants
    // the decoder's own edge fade.
    const auto plainLeft = clipAt(0.0, 1.0, false, false);
    const auto plainRight = clipAt(1.0, 1.0, false, false);
    const auto unmarked = !AudioEngine::clipsJoinAt(plainLeft, plainRight, true)
        && !AudioEngine::clipsJoinAt(plainRight, plainLeft, false);

    // Marked but a long way apart: Melodyne places the two elements of
    // a join exactly back to back, so a gap means it is not one.
    const auto farLeft = clipAt(0.0, 1.0, true, false);
    const auto farRight = clipAt(1.5, 1.0, false, true);
    const auto apart = !AudioEngine::clipsJoinAt(farLeft, farRight, true)
        && !AudioEngine::clipsJoinAt(farRight, farLeft, false);

    // Within the two-millisecond tolerance either way.
    const auto nudged = clipAt(1.0015, 1.0, false, true);
    const auto tolerant = AudioEngine::clipsJoinAt(left, nudged, true);
    const auto wide = clipAt(1.004, 1.0, false, true);
    const auto bounded = !AudioEngine::clipsJoinAt(left, wide, true);

    // A clip with no notes says nothing about its seams.
    ClipData bare;
    bare.startSeconds = 1.0;
    bare.durationSeconds = 1.0;
    const auto silentOnBare = !AudioEngine::clipsJoinAt(bare, left, false);

    std::cout << "a_marked_touching_seam_is_a_join=" << (joined ? 1 : 0)
              << "|an_unmarked_one_is_not=" << (unmarked ? 1 : 0)
              << "|a_marked_gap_is_not=" << (apart ? 1 : 0)
              << "|the_tolerance_is_two_ms="
              << (tolerant && bounded ? 1 : 0)
              << "|a_clip_with_no_notes_is_not=" << (silentOnBare ? 1 : 0)
              << std::endl;
    completeCommand(joined && unmarked && apart && tolerant
                              && bounded && silentOnBare ? 0 : 4);
}

static void commandNativeEnvelopeBase(const juce::StringArray&, Session&)
{
    // 包络基础值: scales the whole amplitude envelope without reshaping
    // it, on any track type, persists through save/load, and undoes in
    // one step.  A shared amplitude concept, not a UTAU-only command.
    I18n strings;
    const auto onBothMenus = []
    {
        const auto utau = PianoRollComponent::noteMenuItemsFor(true);
        const auto plain = PianoRollComponent::noteMenuItemsFor(false);
        const auto has = [](const std::vector<int>& v, int id)
        { return std::find(v.begin(), v.end(), id) != v.end(); };
        return has(utau, 23) && has(plain, 23);
    }();

    ProjectModel project;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-envbase-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=e\r\n"
                        "[#0000]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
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
    const auto noteId = project.snapshot().tracks.front()
        .clips.front().notes.front().id;
    const auto baseOf = [&project]
    {
        return project.snapshot().tracks.front().clips.front()
            .notes.front().amplitudeEnvelopeBasePercent;
    };
    const auto startedAt100 = std::abs(baseOf() - 100.0f) < 1.0e-6f;
    project.setNotesAmplitudeEnvelopeBase({ noteId }, 150.0f);
    const auto setTo150 = std::abs(baseOf() - 150.0f) < 1.0e-4f;

    // The scale is applied in the dB domain: 150% is +3.52 dB.
    const std::vector<AmplitudeEnvelopePoint> flat { { 0.0, 0.0f }, { 0.5, 0.0f } };
    const auto scaled = scaledAmplitudeEnvelope(flat, 150.0f);
    const auto scaledUp = scaled.size() == 2
        && std::abs(scaled[0].gainDb - static_cast<float>(20.0 * std::log10(1.5))) < 0.01f;
    const auto roundTrip = unscaledAmplitudeEnvelope(scaled, 150.0f);
    const auto backToZero = roundTrip.size() == 2
        && std::abs(roundTrip[0].gainDb) < 0.01f;

    // Save and reload: the base survives.
    const auto hjpx = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-envbase-" + juce::Uuid().toDashedString() + ".hjpx");
    juce::String saveError;
    const auto saved = project.save(hjpx, saveError);
    ProjectModel reloaded;
    juce::String loadError;
    const auto loadedOk = saved && reloaded.load(hjpx, loadError);
    hjpx.deleteFile();
    const auto persisted = loadedOk
        && std::abs(reloaded.snapshot().tracks.front().clips.front()
            .notes.front().amplitudeEnvelopeBasePercent - 150.0f) < 1.0e-4f;

    // One undo step returns it.
    project.undo();
    const auto undoes = std::abs(baseOf() - 100.0f) < 1.0e-6f;

    const auto ok = onBothMenus && startedAt100 && setTo150 && scaledUp
        && backToZero && persisted && undoes;
    std::cout << "on_both_menus=" << (onBothMenus ? 1 : 0)
              << "|started_at_100=" << (startedAt100 ? 1 : 0)
              << "|set_to_150=" << (setTo150 ? 1 : 0)
              << "|scaled_up_in_db=" << (scaledUp ? 1 : 0)
              << "|round_trip_back=" << (backToZero ? 1 : 0)
              << "|persisted=" << (persisted ? 1 : 0)
              << "|undoes=" << (undoes ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNsfUtauPhrase(const juce::StringArray&, Session&)
{
    // The whole-phrase entry point on the one NSF-HiFiGAN renderer:
    // resolve samples, plan, synthesise, overlap-mix.  Without the ONNX
    // model it must warn gracefully (never crash or fall back), and it
    // must be the shared UtauRenderRequest the editor already builds.
    backend::UtauRenderRequest request;
    request.voicebankDirectory = juce::File::getSpecialLocation(
        juce::File::tempDirectory).getChildFile(
            "hachi-novb-" + juce::Uuid().toDashedString());
    request.targetDurationSeconds = 1.0;
    backend::UtauNoteRenderSpec n1;
    n1.alias = "a"; n1.startSeconds = 0.0; n1.durationSeconds = 0.5; n1.midiNote = 60.0f;
    backend::UtauNoteRenderSpec rest;
    rest.alias = "R"; rest.startSeconds = 0.5; rest.durationSeconds = 0.2; rest.midiNote = 60.0f;
    request.notes = { n1, rest };
    backend::OrtExecutionConfig exec;
    const auto out = backend::renderNsfUtauPhrase(request, juce::File{}, exec);
    const auto warnsNoModel = out.warning.containsIgnoreCase("model")
        && out.buffer.getNumSamples() == 0;
    const auto namedNativeBackend = out.backend.containsIgnoreCase("nsf-hifigan")
        && out.backend.containsIgnoreCase("native");

    const auto ok = warnsNoModel && namedNativeBackend;
    std::cout << "warns_when_model_absent=" << (warnsNoModel ? 1 : 0)
              << "|native_backend_named=" << (namedNativeBackend ? 1 : 0)
              << "|backend=" << out.backend << "|warning=" << out.warning
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNsfUtauSynth(const juce::StringArray&, Session&)
{
    // The synthesis entry point composes plan + F0 + neural decode.
    // Without the ONNX model pack it must report a clear error, never
    // fail silently or fall back to another engine.
    using hachi::backend::NsfUtauSampleTiming;
    using hachi::backend::buildNsfUtauNotePlan;
    using hachi::backend::synthesizeNsfUtauNote;
    const auto media = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-nsfutau-" + juce::Uuid().toDashedString() + ".wav");
    {
        constexpr auto rate = 44100.0;
        juce::AudioBuffer<float> tone(1, static_cast<int>(rate * 1.0));
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample(0, i, static_cast<float>(
                0.2 * std::sin(2.0 * juce::MathConstants<double>::pi
                               * 220.0 * i / rate)));
        media.deleteFile();
        juce::WavAudioFormat wav;
        if (auto stream = media.createOutputStream())
            if (auto writer = std::unique_ptr<juce::AudioFormatWriter>(
                    wav.createWriterFor(stream.release(), rate, 1, 16, {}, 0)))
                writer->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples());
    }
    NsfUtauSampleTiming timing;
    timing.offsetSeconds = 0.1; timing.endSeconds = 0.9;
    timing.consonantSeconds = 0.08; timing.preutteranceSeconds = 0.05;
    timing.overlapSeconds = 0.03; timing.fileSeconds = 1.0;
    const auto plan = buildNsfUtauNotePlan(timing, 1.0, 0.5, 1.0, 0.1);
    backend::OrtExecutionConfig exec;
    // No model directory configured -> unavailable, must be reported.
    const auto synth = synthesizeNsfUtauNote(media, plan, 60.0f, {},
        juce::File{}, exec);
    media.deleteFile();
    const auto reportedNotSilent = !synth.usedModel
        && synth.audio.getNumSamples() == 0
        && synth.error.isNotEmpty();
    const auto namesTheModel = synth.error.containsIgnoreCase("model");

    const auto ok = reportedNotSilent && namesTheModel;
    std::cout << "graceful_when_model_absent=" << (reportedNotSilent ? 1 : 0)
              << "|error_names_model=" << (namesTheModel ? 1 : 0)
              << "|error=" << synth.error
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNsfUtauF0(const juce::StringArray&, Session&)
{
    // The note's pitch is the NSF model's F0 input, so the pitch line
    // and vibrato land here as per-frame target MIDI, never a resample.
    // The lead-in before the beat holds the head pitch.
    using hachi::backend::NsfUtauPitchPoint;
    using hachi::backend::buildNsfUtauTargetMidi;
    // A note at MIDI 60 that bends up to +200 cents (one whole tone) by
    // its middle and back.  Output starts 0.05 s before the beat.
    std::vector<NsfUtauPitchPoint> curve {
        { 0.0, 0.0f }, { 0.25, 200.0f }, { 0.5, 0.0f } };
    const auto frames = buildNsfUtauTargetMidi(60.0f, curve, 5.0, 0.55, -0.05);
    const auto frameAt = [&](double outputTime)
    {
        const auto idx = juce::jlimit(0, static_cast<int>(frames.size()) - 1,
            static_cast<int>(std::lround(outputTime / 0.005)));
        return frames[static_cast<std::size_t>(idx)];
    };
    // Output t=0 is note-local -0.05 (lead-in): holds head pitch 60.
    const auto leadInHoldsHead = std::abs(frameAt(0.0) - 60.0f) < 1.0e-3f;
    // Output t=0.05 is note-local 0.0: pitch 60.
    const auto startAtNote = std::abs(frameAt(0.05) - 60.0f) < 0.02f;
    // Output t=0.30 is note-local 0.25: peak +200 cents = MIDI 62.
    const auto peakBend = std::abs(frameAt(0.30) - 62.0f) < 0.05f;
    // Output t=0.55 is note-local 0.50: back to 60.
    const auto returns = std::abs(frameAt(0.55) - 60.0f) < 0.05f;
    // A note with no pitch curve is flat at its own MIDI.
    const auto flat = buildNsfUtauTargetMidi(67.0f, {}, 5.0, 0.3, 0.0);
    const auto flatHolds = !flat.empty()
        && std::abs(flat.front() - 67.0f) < 1.0e-6f
        && std::abs(flat.back() - 67.0f) < 1.0e-6f;

    const auto ok = leadInHoldsHead && startAtNote && peakBend && returns
        && flatHolds;
    std::cout << "lead_in_holds_head=" << (leadInHoldsHead ? 1 : 0)
              << "|start_at_note=" << (startAtNote ? 1 : 0)
              << "|peak_bend_2st=" << (peakBend ? 1 : 0)
              << "|returns=" << (returns ? 1 : 0)
              << "|no_curve_flat=" << (flatHolds ? 1 : 0)
              << "|peak=" << frameAt(0.30)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNsfUtauMix(const juce::StringArray&, Session&)
{
    // Native overlap crossfade mixing (the wavtool equivalent, done
    // directly rather than through the UTAU path): two touching notes
    // cross over the second note's head overlap, and a rest holds its
    // place without adding audio.
    using hachi::backend::NsfUtauMixNote;
    using hachi::backend::mixNsfUtauNotes;
    constexpr auto rate = 48000.0;
    const auto flat = [](double seconds, float value)
    {
        juce::AudioBuffer<float> b(1, static_cast<int>(rate * seconds));
        for (int i = 0; i < b.getNumSamples(); ++i) b.setSample(0, i, value);
        return b;
    };
    std::vector<NsfUtauMixNote> notes;
    notes.push_back({ flat(0.50, 1.0f), 0.0, 0.0, false });   // 0.00..0.50
    notes.push_back({ flat(0.50, 1.0f), 0.45, 0.10, false }); // fades in 0.45..0.55
    const auto mix = mixNsfUtauNotes(notes, 1.0, rate, 1);
    const auto sampleAt = [&](double t)
    {
        return mix.getSample(0, juce::jlimit(0, mix.getNumSamples() - 1,
            static_cast<int>(std::lround(t * rate))));
    };
    // The mix is peak-normalised (as UTAU's wavtool is), so test the
    // shape relatively: the two single-note plateaus sit at the same
    // level, and the equal-power crossover stays near that level (no
    // 2x sum bump) rather than at an absolute value.
    const auto steady1 = sampleAt(0.20);   // note 1 only
    const auto steady2 = sampleAt(0.80);   // note 2 only
    // Inside the shared sounding region (note 1's 0.45..0.50 tail under
    // note 2's fade-in), where both notes really overlap.
    const auto mid = sampleAt(0.475);
    const auto beforeOverlap = steady1 > 0.05f;
    const auto afterOverlap = std::abs(steady2 - steady1) < 0.05f * steady1;
    const auto midOverlap = mid > 0.8f * steady1 && mid < 1.5f * steady1;
    const auto noClip = mix.getMagnitude(0, 0, mix.getNumSamples()) <= 0.99f;

    // A rest between two notes contributes no audio but the mix still
    // covers the timeline.
    std::vector<NsfUtauMixNote> withRest;
    withRest.push_back({ flat(0.30, 0.5f), 0.0, 0.0, false });
    withRest.push_back({ {}, 0.30, 0.0, true });
    withRest.push_back({ flat(0.30, 0.5f), 0.60, 0.0, false });
    const auto restMix = mixNsfUtauNotes(withRest, 1.0, rate, 1);
    const auto restSilent = std::abs(restMix.getSample(0,
        static_cast<int>(0.45 * rate))) < 1.0e-4f;
    const auto restCovers = restMix.getNumSamples()
        == static_cast<int>(std::ceil(1.0 * rate));

    // A same-beat prefix starts 100 ms before its vowel. The voicebank
    // renderer already applied both editable ramps before the phrase mix.
    constexpr int handoff = int(rate * .20), lead = int(rate * .10), overlap = int(rate * .05);
    std::vector<NsfUtauMixNote> pair {
        { flat(.30, .2f), .10, 0., false }, { flat(.30, .2f), .20, .05, false }
    };
    for (int i = 0; i < overlap; ++i)
    {
        const auto u = static_cast<float>(i) / overlap;
        pair[0].audio.setSample(0, lead + i, .2f * (1.f - u));
        pair[1].audio.setSample(0, i, .2f * u);
    }
    // Without auto-fade markers the regular equal-power mix still applies.
    const auto manual = mixNsfUtauNotes(pair, .5, rate, 1);
    const auto manualPreserved = std::abs(manual.getSample(0, handoff + overlap / 2)
                                          - std::sqrt(.02f)) < 1.e-5f;
    using hachi::backend::AutoFadeSide;
    using hachi::backend::utauAutoFadeCoverage;
    pair[0].autoFadeCoverage = utauAutoFadeCoverage({
        {0., 0.f, true, {}, AutoFadeSide::tail}, {.05, -60.f, true, {}, AutoFadeSide::tail}}, -.10);
    pair[1].autoFadeCoverage = utauAutoFadeCoverage({
        {0., -60.f, true, {}, AutoFadeSide::head}, {.05, 0.f, true, {}, AutoFadeSide::head}}, 0.);
    const auto automatic = mixNsfUtauNotes(pair, .5, rate, 1);
    bool singleFade = true;
    for (int i = 0; i < overlap; ++i)
        singleFade &= std::abs(automatic.getSample(0, handoff + i) - .2f) < 1.e-6f;
    // Deliberately leave non-zero buffer padding after the outgoing ramp.
    const auto tailStopped = std::abs(automatic.getSample(0, handoff + overlap) - .2f) < 1.e-6f
        && std::abs(automatic.getSample(0, handoff + 2 * overlap) - .2f) < 1.e-6f;

    const auto ok = beforeOverlap && midOverlap && afterOverlap && noClip
        && restSilent && restCovers && manualPreserved && singleFade && tailStopped;
    std::cout << "before_overlap_note1=" << (beforeOverlap ? 1 : 0)
              << "|mid_overlap_crossfades=" << (midOverlap ? 1 : 0)
              << "|after_overlap_note2=" << (afterOverlap ? 1 : 0)
              << "|no_clip=" << (noClip ? 1 : 0)
              << "|rest_silent=" << (restSilent ? 1 : 0)
              << "|rest_covers_timeline=" << (restCovers ? 1 : 0)
              << "|manual_equal_power_preserved=" << (manualPreserved ? 1 : 0)
              << "|prefix_automatic_fade_once=" << (singleFade ? 1 : 0)
              << "|prefix_tail_stays_silent=" << (tailStopped ? 1 : 0)
              << "|steady1=" << steady1 << "|mid=" << mid
              << "|steady2=" << steady2 << "|mid475=" << sampleAt(0.475)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNsfUtauPlan(const juce::StringArray&, Session&)
{
    // Native NSF-HiFiGAN UTAU note planning: the OTO timing becomes a
    // pure time warp (pitch is the model's F0 input, never baked into
    // the map), the consonant stretches by velocity, the vowel fills
    // the note, and the lead-in sits before the beat.  No model needed.
    using hachi::backend::NsfUtauSampleTiming;
    using hachi::backend::buildNsfUtauNotePlan;
    NsfUtauSampleTiming timing;
    timing.offsetSeconds = 0.10;     // region starts 100 ms in
    timing.endSeconds = 0.90;        // region ends at 900 ms
    timing.consonantSeconds = 0.08;  // 80 ms consonant
    timing.preutteranceSeconds = 0.05;
    timing.overlapSeconds = 0.03;
    timing.fileSeconds = 1.20;

    // A 0.5 s note starting at 1.0 s, neutral velocity (scale 1.0),
    // 0.1 s tail for the next note's overlap.
    const auto plan = buildNsfUtauNotePlan(timing, 1.0, 0.5, 1.0, 0.1);
    const auto valid = plan.valid;
    const auto leadInBeforeBeat = std::abs(
        plan.soundStartOffsetSeconds + 0.05) < 1.0e-6;
    const auto sourceRegion = std::abs(plan.sourceStartSeconds - 0.10) < 1.0e-6
        && std::abs(plan.sourceEndSeconds - 0.90) < 1.0e-6;
    const auto output = std::abs(plan.outputSeconds - (0.05 + 0.5 + 0.1)) < 1.0e-6;
    // Map is monotonic in both axes and never resamples for pitch: the
    // last anchor reaches the region end.
    auto monotonic = plan.timeMap.size() >= 2;
    for (std::size_t i = 1; i < plan.timeMap.size(); ++i)
        monotonic = monotonic
            && plan.timeMap[i].targetSeconds > plan.timeMap[i-1].targetSeconds
            && plan.timeMap[i].sourceSeconds >= plan.timeMap[i-1].sourceSeconds;
    const auto vowelReachesEnd = !plan.timeMap.empty()
        && std::abs(plan.timeMap.back().sourceSeconds - 0.90) < 1.0e-6
        && std::abs(plan.timeMap.front().sourceSeconds - 0.10) < 1.0e-6;

    // A faster velocity (scale < 1) shortens the consonant's output
    // span, reaching the vowel sooner.
    const auto fast = buildNsfUtauNotePlan(timing, 1.0, 0.5, 0.5, 0.1);
    auto consonantShorter = fast.valid && fast.timeMap.size() >= 3
        && plan.timeMap.size() >= 3
        && fast.timeMap[1].targetSeconds < plan.timeMap[1].targetSeconds + 1.0e-9;

    const auto ok = valid && leadInBeforeBeat && sourceRegion && output
        && monotonic && vowelReachesEnd && consonantShorter;
    std::cout << "valid=" << (valid ? 1 : 0)
              << "|lead_in_before_beat=" << (leadInBeforeBeat ? 1 : 0)
              << "|source_region=" << (sourceRegion ? 1 : 0)
              << "|output_len=" << (output ? 1 : 0)
              << "|map_monotonic_no_pitch_resample=" << (monotonic ? 1 : 0)
              << "|vowel_reaches_end=" << (vowelReachesEnd ? 1 : 0)
              << "|velocity_shortens_consonant=" << (consonantShorter ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandRenderCapability(const juce::StringArray&, Session&)
{
    // Editing never hides a feature; the difference shows only at
    // render, as a warning naming the edit the backend cannot honour.
    // A UTAU track warns about nothing (its backend honours all of it);
    // the same edits on a non-UTAU track are named, one per feature.
    ProjectModel project;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-cap-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=c\r\n"
                        "[#0000]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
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
    // A UTAU flag on the note: an edit only the UTAU backend renders.
    project.setNoteUtauFlags(noteId, "g-5");

    // On a UTAU track, nothing is unrenderable.
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    const auto onUtau = AudioEngine::renderCapabilityWarnings(project.snapshot());
    const auto utauSilent = onUtau.isEmpty();

    // The identical edit on an NSF track is named as unrenderable.
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::nsfHifigan);
    const auto onNsf = AudioEngine::renderCapabilityWarnings(project.snapshot());
    const auto nsfWarns = onNsf.size() == 1
        && onNsf[0].contains("flags");

    const auto ok = utauSilent && nsfWarns;
    std::cout << "utau_backend_silent=" << (utauSilent ? 1 : 0)
              << "|nsf_names_the_flag=" << (nsfWarns ? 1 : 0)
              << "|utau_count=" << onUtau.size()
              << "|nsf_count=" << onNsf.size()
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandAssetRegisterDir(const juce::StringArray& arguments, Session&)
{
    // Register an existing on-disk folder as a material folder (the
    // "register into <name>" path, e.g. a "tt" folder), list its
    // members, and confirm reading bare audio derives timing in memory
    // without writing any oto.ini or HJM sidecar into the folder.
    I18n strings;
    const juce::File folder(arguments[1].unquoted());
    const auto propsFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-tt-" + juce::Uuid().toDashedString() + ".settings");
    juce::PropertiesFile::Options options;
    options.applicationName = "hachi-asset-tt-smoke";
    options.filenameSuffix = "settings";
    options.folderName = propsFile.getParentDirectory().getFullPathName();
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile properties(propsFile, options);

    // Snapshot which sidecars/oto exist before registering, so we can
    // prove registration + reading created none.
    juce::Array<juce::File> before;
    folder.findChildFiles(before, juce::File::findFiles, false, "*.hjm");
    const auto otoBefore = folder.getChildFile("oto.ini").existsAsFile();

    AssetManagerComponent manager(strings, properties);
    const auto index = manager.diagnosticRegisterFolder(folder);
    const auto members = manager.diagnosticMembersOf(index);

    juce::Array<juce::File> after;
    folder.findChildFiles(after, juce::File::findFiles, false, "*.hjm");
    const auto otoAfter = folder.getChildFile("oto.ini").existsAsFile();
    const auto wroteNothing = after.size() == before.size()
        && otoAfter == otoBefore;

    const auto ok = index >= 0 && members.size() > 0 && wroteNothing;
    std::cout << "registered=" << (index >= 0 ? 1 : 0)
              << "|members=" << members.size()
              << "|wrote_no_sidecar=" << (wroteNothing ? 1 : 0)
              << "|folder=" << folder.getFileName()
              << std::endl;
    propsFile.deleteFile();
    completeCommand(ok ? 0 : 4);
}

static void commandAssetManager(const juce::StringArray&, Session&)
{
    // The material manager: a folder is registered, audio added to it
    // gets its parameters detected at once, and lyrics assemble into an
    // ordered material sequence by pinyin -- the from-scratch workflow.
    I18n strings;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-assets-" + juce::Uuid().toDashedString());
    root.createDirectory();
    const auto writeTone = [](const juce::File& file, double seconds)
    {
        constexpr auto rate = 44100.0;
        juce::AudioBuffer<float> tone(1, static_cast<int>(rate * seconds));
        for (int sample = 0; sample < tone.getNumSamples(); ++sample)
            tone.setSample(0, sample, static_cast<float>(
                0.2 * std::sin(2.0 * juce::MathConstants<double>::pi
                               * 200.0 * sample / rate)));
        file.deleteFile();
        juce::WavAudioFormat wav;
        if (auto stream = file.createOutputStream())
            if (auto writer = std::unique_ptr<juce::AudioFormatWriter>(
                    wav.createWriterFor(stream.release(), rate, 1, 16, {}, 0)))
                writer->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples());
    };
    // A source "voicebank" folder named in pinyin, and a loose file.
    const auto bank = root.getChildFile("bank");
    bank.createDirectory();
    for (const auto* stem : { "wo", "xiang", "yao" })
        writeTone(bank.getChildFile(juce::String(stem) + ".wav"), 0.4);
    const auto loose = root.getChildFile("loose.wav");
    writeTone(loose, 0.4);
    const auto scratch = root.getChildFile("scratch");
    scratch.createDirectory();

    const auto propsFile = root.getChildFile("props.settings");
    juce::PropertiesFile::Options options;
    options.applicationName = "hachi-asset-smoke";
    options.filenameSuffix = "settings";
    options.folderName = propsFile.getParentDirectory().getFullPathName();
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile properties(propsFile, options);

    AssetManagerComponent manager(strings, properties);
    // Register the bank folder and read its members.
    const auto bankIndex = manager.diagnosticRegisterFolder(bank);
    const auto bankMembers = manager.diagnosticMembersOf(bankIndex);
    const auto registeredBank = bankIndex >= 0 && bankMembers.size() == 3;

    // Bare audio registration creates a native manifest, not guessed aliases.
    const auto scratchIndex = manager.diagnosticRegisterFolder(scratch);
    const auto added = manager.diagnosticAddAudioToFolder(scratchIndex,
        { loose.getFullPathName() });
    const auto scratchMember = scratch.getChildFile("loose.wav");
    const auto nativeFolderReady = added == 1
        && scratch.getChildFile("otto.ini").existsAsFile()
        && !SampleSettings::hasNativeAnnotation(scratchMember)
        && !SampleSettings::sidecarFor(scratchMember).existsAsFile();

    // 活字印刷: assemble "我想要" from the bank folder.
    int matched = 0, missing = 0;
    juce::String assembleError;
    const auto assembled = manager.diagnosticAssembleLyrics(bankIndex,
        juce::String::fromUTF8("\xe6\x88\x91\xe6\x83\xb3\xe8\xa6\x81"),
        "song", matched, missing, assembleError);
    juce::Array<juce::File> ordered;
    if (assembled != juce::File{})
        assembled.findChildFiles(ordered, juce::File::findFiles, false, "*.wav");
    const auto assembledInOrder = assembled != juce::File{}
        && matched == 3 && missing == 0 && ordered.size() == 3;
    auto firstIsWo = false;
    if (!ordered.isEmpty())
    {
        ordered.sort();
        firstIsWo = ordered[0].getFileName().startsWith("001_")
            && ordered[0].getFileName().contains("wo");
    }
    // The assembled sequence is itself registered for reuse next time.
    if (assembled != juce::File{}) manager.diagnosticRegisterFolder(assembled);
    const auto reusable = manager.diagnosticFolderCount() >= 3;

    // 另存为 OTO: the bank folder's native parameters export to one
    // oto.ini, and reading OTO earlier wrote no HJM sidecar (OTO stays
    // authoritative, converted to native annotation only in memory).
    const auto otoOut = root.getChildFile("exported-oto.ini");
    juce::String otoError;
    OttoMaterialMigration::Report migrationReport;
    const auto migratedForExport = OttoMaterialMigration::migrateFolder(bank,
        UtauMode::classic, true, migrationReport, otoError);
    const auto otoRows = migratedForExport ? manager.diagnosticExportFolderAsOto(bankIndex,
        otoOut, otoError) : -1;
    const auto exportedOto = otoRows == 3 && otoOut.existsAsFile();
    auto bankHasNoHjm = true;
    for (const auto& stem : { "wo", "xiang", "yao" })
        if (SampleSettings::sidecarFor(
                bank.getChildFile(juce::String(stem) + ".wav")).existsAsFile())
            bankHasNoHjm = false;

    // Native parameter editing publishes the folder's otto.ini, never
    // a legacy CSV or standard oto.ini, and the source timing round-trips.
    juce::String nativeError;
    const auto nativeSaved = AssetManagerComponent::diagnosticWriteNativeTiming(
        scratchMember, 20.0, 30.0, 40.0, 25.0, 15.0, nativeError);
    const auto reread = SampleSettings::loadOrDerive(scratchMember, ProjectData{});
    const auto nativeRoundTrips = nativeSaved && !reread.empty()
        && std::abs(reread.front().regionStartSeconds - 0.02) < 1.0e-4
        && !scratch.getChildFile("oto.ini").existsAsFile();

    root.deleteRecursively();
    const auto ok = registeredBank && nativeFolderReady && assembledInOrder
        && firstIsWo && reusable && exportedOto && bankHasNoHjm
        && nativeRoundTrips;
    std::cout << "registered_bank=" << (registeredBank ? 1 : 0)
              << "|native_folder_ready_without_guessed_alias=" << (nativeFolderReady ? 1 : 0)
              << "|assembled_in_order=" << (assembledInOrder ? 1 : 0)
              << "|first_is_wo=" << (firstIsWo ? 1 : 0)
              << "|assembly_reusable=" << (reusable ? 1 : 0)
              << "|exported_oto=" << (exportedOto ? 1 : 0)
              << "|read_wrote_no_hjm=" << (bankHasNoHjm ? 1 : 0)
              << "|native_edit_round_trips=" << (nativeRoundTrips ? 1 : 0)
              << "|matched=" << matched << "|missing=" << missing
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandPlayUntil(const juce::StringArray& arguments, Session&)
{
    // Playing a selection has to finish with the selection: the
    // transport used to carry on through the rest of the piece, and
    // the view went with it.
    I18n untilStrings;
    ProjectModel untilProject;
    juce::String untilError;
    if (!untilProject.load(juce::File(arguments[1].unquoted()), untilError))
    {
        std::cout << "loaded=0|error=" << untilError << std::endl;
        completeCommand(3);
        return;
    }
    AudioEngine engine;
    engine.syncProject(untilProject.snapshot());
    constexpr auto rate = 48'000.0;
    constexpr auto block = 512;
    engine.prepareToPlay(block, rate);
    juce::AudioBuffer<float> scratch(2, block);
    // Five seconds of blocks against a stop point two seconds in, so
    // a transport that ignores it has room to show that it has rather
    // than merely running out of loop.
    const auto runFrom = [&](double from, double until)
    {
        engine.setPosition(from);
        engine.setPlayUntil(until);
        engine.play();
        for (int index = 0; index < 470 && engine.isPlaying(); ++index)
        {
            scratch.clear();
            juce::AudioSourceChannelInfo info(&scratch, 0, block);
            engine.getNextAudioBlock(info);
        }
        const auto stoppedAt = engine.position();
        engine.stop();
        return stoppedAt;
    };
    const auto blockSeconds = static_cast<double>(block) / rate;
    const auto limited = runFrom(10.0, 12.0);
    const auto free = runFrom(10.0, 0.0);
    // Stopped where it was told, within the block it was told in.
    const auto stoppedOnTime = limited >= 12.0 - 0.01
        && limited <= 12.0 + blockSeconds + 0.01;
    // And without the limit the same run goes well past there, so the
    // first result is the limit working rather than the piece ending
    // or the loop running out.
    const auto ranOnWithout = free > 12.0 + 1.0;
    std::cout << "block_seconds=" << blockSeconds
              << "|stopped_at=" << limited
              << "|without_limit_reached=" << free
              << "|stopped_on_time=" << (stoppedOnTime ? 1 : 0)
              << "|ran_on_without_limit=" << (ranOnWithout ? 1 : 0)
              << std::endl;
    completeCommand(stoppedOnTime && ranOnWithout ? 0 : 4);
}

static void commandExport(const juce::StringArray& arguments, Session& session)
{
    session.audio = std::make_unique<AudioEngine>();
    const auto input = juce::File(arguments[1]);
    const auto duration = session.audio->probeDuration(input);
    if (!duration)
    {
        std::cerr << "error=audio_read" << std::endl;
        setCommandExitCode(2);
    }
    else
    {
        ProjectModel model;
        (void) model.addAudioFile(input, *duration);
        auto data = model.snapshot();
        if (!data.tracks.empty()) data.tracks.front().compose = false;
        session.audio->syncProject(data, true);
        juce::String error;
        if (session.audio->exportWav(juce::File(arguments[2]), error))
            std::cout << "duration=" << *duration << '\n'
                      << "output=" << arguments[2] << std::endl;
        else
        {
            std::cerr << "error=" << error << std::endl;
            setCommandExitCode(3);
        }
    }
    scheduleCommandQuit();
}

static void commandMld5(const juce::StringArray& arguments, Session& session)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto reader = std::unique_ptr<juce::AudioFormatReader>(
        formats.createReaderFor(juce::File(arguments[1])));
    if (reader == nullptr)
    {
        std::cerr << "error=audio_read" << std::endl;
        completeCommand(2);
        return;
    }
    const auto sourceDuration = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
    const auto shift = arguments[2].getFloatValue();
    const auto stretch = juce::jlimit(0.25, 4.0, arguments[3].getDoubleValue());
    backend::Mld5FileRenderRequest request;
    request.sourceFile = juce::File(arguments[1]);
    request.sourceDurationSeconds = sourceDuration;
    request.targetDurationSeconds = sourceDuration * stretch;
    const auto frames = std::max(2, static_cast<int>(std::ceil(
        request.targetDurationSeconds / 0.005)) + 1);
    request.sourceMidi.assign(static_cast<std::size_t>(frames), 60.0f);
    request.targetMidi.assign(static_cast<std::size_t>(frames), 60.0f + shift);
    const auto outputFile = arguments.size() >= 5 ? juce::File(arguments[4]) : juce::File();
    const auto formant = arguments.size() >= 6 ? arguments[5].getFloatValue() : 0.0f;
    const auto gain = arguments.size() >= 7 ? arguments[6].getFloatValue() : 1.0f;
    const auto breath = arguments.size() >= 8 ? arguments[7].getFloatValue() : 0.0f;
    request.formantSemitones.assign(static_cast<std::size_t>(frames), formant);
    request.noteGain.assign(static_cast<std::size_t>(frames), gain);
    request.breath.assign(static_cast<std::size_t>(frames), breath);
    if (arguments.size() >= 9)
    {
        const auto backendName = arguments[8].toLowerCase();
        request.pitchBackend = backendName.contains("nsf")
            ? backend::PitchRenderBackend::nsfHifigan
            : backendName == "world" ? backend::PitchRenderBackend::world
            : backendName.contains("vslib") ? backend::PitchRenderBackend::vslib
             : backendName == "mld3-smooth" ? backend::PitchRenderBackend::mld3Smooth
             : (backendName == "mld3" || backendName == "mld3-crisp") ? backend::PitchRenderBackend::mld3
             : backendName == "mld5" ? backend::PitchRenderBackend::mld5
             : backendName == "psola" ? backend::PitchRenderBackend::psola
             : backendName == "llsm2" ? backend::PitchRenderBackend::llsm2
             : backend::PitchRenderBackend::llsm2;
    }
    const auto tension = arguments.size() >= 10 ? arguments[9].getFloatValue() : 0.0f;
    request.tension.assign(static_cast<std::size_t>(frames), tension);
    if (arguments.size() >= 11)
        request.stretchAlgorithm = juce::jlimit(0, 3, arguments[10].getIntValue());
    session.renderer = std::make_unique<backend::RenderService>();
    session.renderer->renderMld5File(std::move(request), [outputFile](backend::RenderedAudio result)
    {
        if (result.buffer.getNumSamples() <= 0)
        {
            std::cerr << "error=render_empty" << std::endl;
            setCommandExitCode(3);
        }
        else
        {
            double squareSum = 0.0;
            for (int channel = 0; channel < result.buffer.getNumChannels(); ++channel)
                for (int sample = 0; sample < result.buffer.getNumSamples(); ++sample)
                {
                    const auto value = result.buffer.getSample(channel, sample);
                    squareSum += static_cast<double>(value) * value;
                }
            const auto count = std::max(1, result.buffer.getNumChannels()
                                          * result.buffer.getNumSamples());
            std::cout << "sample_rate=" << result.sampleRate << '\n'
                      << "backend=" << result.backend << '\n'
                      << "channels=" << result.buffer.getNumChannels() << '\n'
                      << "samples=" << result.buffer.getNumSamples() << '\n'
                      << "rms=" << std::sqrt(squareSum / static_cast<double>(count)) << std::endl;
            if (outputFile != juce::File())
            {
                outputFile.deleteFile();
                auto stream = outputFile.createOutputStream();
                juce::WavAudioFormat wav;
                auto writer = std::unique_ptr<juce::AudioFormatWriter>(wav.createWriterFor(
                    stream.release(), result.sampleRate,
                    static_cast<unsigned int>(result.buffer.getNumChannels()), 24, {}, 0));
                if (writer == nullptr
                    || !writer->writeFromAudioSampleBuffer(result.buffer, 0,
                                                           result.buffer.getNumSamples()))
                {
                    std::cerr << "error=audio_write" << std::endl;
                    setCommandExitCode(4);
                }
                else std::cout << "output=" << outputFile.getFullPathName() << std::endl;
            }
        }
        juce::JUCEApplicationBase::quit();
    });
}

static void commandUtauSelection(const juce::StringArray& arguments, Session& session)
{
    ProjectModel model;
    juce::String loadError;
    if (!model.load(juce::File(arguments[1].unquoted()), loadError))
    {
        std::cerr << "error=project_load\nmessage=" << loadError << std::endl;
        completeCommand(2);
        return;
    }

    auto data = model.snapshot();
    TrackData selectedTrack;
    ClipData selectedClip;
    NoteData selectedNote;
    auto found = false;
    for (const auto& track : data.tracks)
    {
        if (track.pitchAlgorithm != PitchAlgorithm::utau) continue;
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
                if (note.label.trim().isNotEmpty())
                {
                    selectedTrack = track;
                    selectedClip = clip;
                    selectedNote = note;
                    found = true;
                    break;
                }
        if (found) break;
    }
    if (!found)
    {
        std::cerr << "error=no_labeled_utau_note" << std::endl;
        completeCommand(3);
        return;
    }

    // Keep the original note timing so this exercises the same local
    // timeline-offset path used by marquee rendering, while bounding
    // the offline verification file to the selected phrase.
    selectedClip.durationSeconds = std::min(selectedClip.durationSeconds,
        selectedNote.startSeconds + selectedNote.durationSeconds + 0.3);
    selectedTrack.clips = { selectedClip };
    data.tracks = { selectedTrack };
    session.audio = std::make_unique<AudioEngine>();
    if (arguments.size() >= 3)
        session.audio->setUtauResamplerFile(juce::File(arguments[2].unquoted()));
    session.audio->setUtauRenderNoteSelection({ selectedNote.id });
    session.audio->syncProject(data, true);

    auto sawProgress = false;
    auto lastProgress = -1.0;
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 15'000.0;
    while (juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        if (const auto progress = session.audio->renderProgress())
        {
            sawProgress = true;
            lastProgress = *progress;
        }
        else break;
        juce::Thread::sleep(10);
    }

    const auto ready = session.audio->hasPlayableRenderedAudio();
    auto rms = 0.0;
    auto outputSamples = juce::int64(0);
    auto output = juce::File::createTempFile("hachi-utau-selection.wav");
    juce::String exportError;
    if (ready && session.audio->exportWav(output, exportError))
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        if (auto reader = std::unique_ptr<juce::AudioFormatReader>(
                formats.createReaderFor(output)))
        {
            outputSamples = reader->lengthInSamples;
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
            const auto count = std::max(1, buffer.getNumChannels()
                                           * buffer.getNumSamples());
            rms = std::sqrt(squareSum / static_cast<double>(count));
        }
    }
    output.deleteFile();
    std::cout << "track=" << selectedTrack.name << '\n'
              << "compose=" << (selectedTrack.compose ? 1 : 0) << '\n'
              << "voicebank=" << selectedTrack.voicebankDirectory.getFullPathName() << '\n'
              << "note_id=" << selectedNote.id << '\n'
              << "alias=" << selectedNote.label << '\n'
              << "note_start=" << selectedNote.startSeconds << '\n'
              << "saw_progress=" << (sawProgress ? 1 : 0) << '\n'
              << "last_progress=" << lastProgress << '\n'
              << "ready=" << (ready ? 1 : 0) << '\n'
              << "backend=" << session.audio->activeRenderBackends() << '\n'
              << "samples=" << outputSamples << '\n'
              << "rms=" << rms << '\n'
              << "export_error=" << exportError << std::endl;
    completeCommand((!ready || rms <= 1.0e-5) ? 4 : 0);
}

std::span<const Command> audioCommands()
{
    static constexpr Command cases[] {
        { "--smoke-export-targets", 0, commandExportTargets },
        { "--smoke-compressed-source", 2, twoFileCheck<compressedSourceSmoke>, true },
        { "--smoke-audition-position", 1, commandAuditionPosition },
        { "--smoke-waveform-toggle", 0, commandWaveformToggle },
        { "--smoke-amplitude-waveform", 0, commandAmplitudeWaveform },
        { "--smoke-waveform-alignment", 2, commandWaveformAlignment },
        { "--smoke-prefix-waveform", 3, commandPrefixWaveform },
        { "--smoke-note-waveform", 2, commandNoteWaveform },
        { "--smoke-utau-waveform", 2, commandUtauWaveform },
        { "--smoke-hf-prewarm", 1, commandHfPrewarm },
        { "--smoke-anchor-frequency", 0, commandAnchorFrequency },
        { "--smoke-stretch-items", 0, commandStretchItems },
        { "--smoke-render-order", 0, commandRenderOrder },
        { "--smoke-llsm2-length", 0, commandLlsm2Length },
        { "--smoke-glide-seam", 0, commandGlideSeam },
        { "--smoke-native-envelope-base", 0, commandNativeEnvelopeBase },
        { "--smoke-nsf-utau-phrase", 0, commandNsfUtauPhrase },
        { "--smoke-nsf-utau-synth", 0, commandNsfUtauSynth },
        { "--smoke-nsf-utau-f0", 0, commandNsfUtauF0 },
        { "--smoke-nsf-utau-mix", 0, commandNsfUtauMix },
        { "--smoke-nsf-utau-plan", 0, commandNsfUtauPlan },
        { "--smoke-render-capability", 0, commandRenderCapability },
        { "--smoke-asset-register-dir", 1, commandAssetRegisterDir },
        { "--smoke-asset-manager", 0, commandAssetManager },
        { "--smoke-playback-recovery", 2, twoFileCheck<playbackRecoverySmoke>, true },
        { "--smoke-play-until", 1, commandPlayUntil },
        { "--smoke-export", 2, commandExport },
        { "--smoke-mld5", 3, commandMld5 },
        { "--smoke-utau-selection", 1, commandUtauSelection },
    };
    return cases;
}
}
