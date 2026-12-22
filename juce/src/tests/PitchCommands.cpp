#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../Pinyin.h"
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
#include "NativeBatchFlattenSmoke.h"
#include "TrackSourcePitchSmoke.h"

namespace hachi::cli
{
static void commandVibratoBake(const juce::StringArray& arguments, Session&)
{
    // Turning a vibrato into pitch points wrote eight of them a cycle,
    // which is a hundred points to drag by hand on an ordinary note.
    // A sine between one extreme and the next is a single curve, so
    // two a cycle carry the same shape -- and it has to be the same
    // shape, or fewer points would only mean a different vibrato.
    I18n vibStrings;
    ProjectModel vibProject;
    juce::String vibError;
    if (!vibProject.load(juce::File(arguments[1].unquoted()), vibError))
    {
        std::cout << "loaded=0|error=" << vibError << std::endl;
        completeCommand(3);
        return;
    }
    // A note apiece: baking writes the curve, and a second vibrato
    // on the same note would be laid on top of the first.  Passing an
    // empty curve does not clear it -- that call ignores an empty
    // list -- which is how the first attempt at this measured two
    // vibratos and blamed the arcs.
    // Held by value: the snapshot is returned by value, and front()
    // is a call, so a reference reaching through it into the temporary
    // is left dangling the moment the statement ends.
    const auto clipNotes = vibProject.snapshot()
        .tracks.front().clips.front().notes;
    const auto duration = clipNotes.front().durationSeconds;
    constexpr auto cycleMs = 180.0;
    constexpr auto depthCents = 50.0;
    const auto cycles = duration / (cycleMs / 1000.0);

    auto worst = 0.0;
    std::size_t mostPoints = 0;
    auto worstStraight = 0.0;
    const std::array<double, 2> phases { 0.0, 30.0 };
    for (std::size_t round = 0; round < phases.size(); ++round)
    {
        const auto phasePercent = phases[round];
        const auto noteId = clipNotes[round].id;
        const auto midi = clipNotes[round].midiNote;
        NoteData vibrato;
        vibrato.vibratoLengthPercent = 100.0;
        vibrato.vibratoCycleMs = cycleMs;
        vibrato.vibratoDepthCents = depthCents;
        vibrato.vibratoFadeInPercent = 0.0;
        vibrato.vibratoFadeOutPercent = 0.0;
        vibrato.vibratoPhasePercent = phasePercent;
        vibrato.vibratoOffsetPercent = 0.0;
        vibProject.setNotesVibrato({ noteId }, vibrato, true);
        if (!vibProject.bakeNoteVibratoIntoPitch(noteId))
        {
            std::cout << "bake_refused" << std::endl;
            completeCommand(3);
            return;
        }
        const auto baked = vibProject.snapshot()
            .tracks.front().clips.front().notes[round].pitchControlPoints;

        // What the vibrato says it is: the points have to reproduce
        // this however few of them there are.
        const auto wanted = [&](double time)
        {
            const auto turns = time / (cycleMs / 1000.0) + phasePercent / 100.0;
            return static_cast<double>(midi) + depthCents
                * std::sin(turns * 2.0 * juce::MathConstants<double>::pi) / 100.0;
        };
        // Measured over the swing itself, leaving out three quarters
        // of a turn at each end: with a phase shift the vibrato steps
        // at the moment the swing begins -- it is zero before and the
        // sine from there -- and no arrangement of points reproduces a
        // step.  What is being measured is the arc between extremes.
        const auto from = 0.75 * cycleMs / 1000.0;
        const auto to = duration - 0.75 * cycleMs / 1000.0;
        const auto against = [&](const std::vector<PitchCurveEditPoint>& points)
        {
            auto found = 0.0;
            for (auto index = 0; index <= 4000; ++index)
            {
                const auto time = from + (to - from) * index / 4000.0;
                found = std::max(found, std::abs(
                    static_cast<double>(evaluatePitchCurve(points, time))
                        - wanted(time)) * 100.0);
            }
            return found;
        };
        // The same points joined by straight lines.  If that were no
        // worse, the curves between them would be doing nothing.
        auto straightened = baked;
        for (auto& point : straightened) point.shape = PitchCurveShape::linear;

        worst = std::max(worst, against(baked));
        worstStraight = std::max(worstStraight, against(straightened));
        mostPoints = std::max(mostPoints, baked.size());
    }

    const auto sparse = static_cast<double>(mostPoints) <= cycles * 2.0 + 5.0;
    const auto faithful = worst < 1.0;
    const auto curvesEarnTheirPlace = worstStraight > worst * 10.0;
    std::cout << "cycles=" << juce::String(cycles, 2)
              << "|most_points=" << mostPoints
              << "|worst_cents=" << juce::String(worst, 3)
              << "|worst_cents_if_straight=" << juce::String(worstStraight, 3)
              << "|two_a_cycle=" << (sparse ? 1 : 0)
              << "|faithful=" << (faithful ? 1 : 0)
              << "|curves_earn_their_place=" << (curvesEarnTheirPlace ? 1 : 0)
              << std::endl;
    completeCommand(
        sparse && faithful && curvesEarnTheirPlace ? 0 : 4);
}

static void commandFlattenPitchLine(const juce::StringArray&, Session&)
{
    // 初始化音高线: the pitch line laid flat on the note's own pitch,
    // with nothing left but an anchor at each end.  Off a UTAU track
    // that line is what sounds -- setNotePitchCurve writes the curve
    // into the contour as manual targets in cents away from the
    // note's pitch -- so flat has to mean zero there too, not merely
    // a straight line on screen.
    I18n strings;

    // It belongs to the plain menu and only that one.  Vibrato is also
    // shared there now: it is a target-pitch layer, not a voicebank-only
    // command.
    const auto utau = PianoRollComponent::noteMenuItemsFor(true);
    const auto plain = PianoRollComponent::noteMenuItemsFor(false);
    const auto has = [](const std::vector<int>& items, int id)
    {
        return std::find(items.begin(), items.end(), id) != items.end();
    };
    const auto inThePlainMenu = has(plain, 18);
    const auto notInTheUtauMenu = !has(utau, 18);
    // And the split of everything else is undisturbed.  The shared
    // forced-connection (20) and envelope-base (23) items are on both,
    // so each menu is two longer than the original UTAU-only split.
    // Pinyin lead-in (24) is UTAU-only, so it lifts the UTAU count too.
    const auto plainStillShort = plain.size() == 15 && has(plain, 28) && has(plain, 29) && has(plain, 30);
    const auto utauStillWhole = utau.size() == 23;

    ProjectModel project;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-flat-" + juce::Uuid().toDashedString() + ".ust");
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

    // A line that goes somewhere, so flattening it is unmistakable.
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
    const auto before = noteNow();
    const auto startedBent = bentSet && before.pitchControlPoints.size() == 4;
    // The contour carries it too, which is what actually sounds.
    auto worstBefore = 0.0f;
    for (const auto& point : before.contour)
        if (point.hasManualTarget)
            worstBefore = std::max(worstBefore, std::abs(point.manualTargetCents));
    const auto contourWasBent = worstBefore > 100.0f;

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);
    roll.setFocusedClip(clipId);
    roll.diagnosticRefresh();
    roll.setTool(PianoRollComponent::Tool::note);
    const auto doubleAt = roll.diagnosticHitBounds(0).getCentre();
    const juce::MouseEvent doubleEvent(juce::Desktop::getInstance().getMainMouseSource(),doubleAt,
        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1.0f,0,0,0,0,
        &roll,&roll,juce::Time::getCurrentTime(),doubleAt,juce::Time::getCurrentTime(),2,false);
    roll.mouseDoubleClick(doubleEvent);

    const auto after = noteNow();
    const auto twoAnchorsLeft = after.pitchControlPoints.size() == 2;
    const auto bothOnTheNote = twoAnchorsLeft
        && std::abs(after.pitchControlPoints.front().targetMidi - after.midiNote) < 1.0e-4f
        && std::abs(after.pitchControlPoints.back().targetMidi - after.midiNote) < 1.0e-4f;
    const auto spansTheNote = twoAnchorsLeft
        && std::abs(after.pitchControlPoints.front().timeSeconds) < 1.0e-9
        && std::abs(after.pitchControlPoints.back().timeSeconds
                    - after.durationSeconds) < 1.0e-9;
    // And the line that sounds is flat: zero cents from the note's own
    // pitch at every frame that carries a target.
    auto worstAfter = 0.0f;
    auto targeted = 0;
    for (const auto& point : after.contour)
        if (point.hasManualTarget)
        {
            ++targeted;
            worstAfter = std::max(worstAfter, std::abs(point.manualTargetCents));
        }
    const auto contourIsFlat = targeted > 0 && worstAfter < 1.0e-3f;
    // The note itself did not move.
    const auto noteKeptItsPitch = std::abs(after.midiNote - before.midiNote) < 1.0e-6f
        && std::abs(after.durationSeconds - before.durationSeconds) < 1.0e-9;
    // One step back, since it is one action.
    project.undo();
    const auto undone = noteNow();
    const auto undoesInOneStep = undone.pitchControlPoints.size() == 4;

    auto snapsAndFlattens = true, snapUndo = true, snapKeepsTimingAndSource = true;
    for (const auto centre : { 60.31f, 60.75f, 60.5f })
    {
        project.setNotesMidi({noteId}, centre);
        project.dispatchPendingMessages();roll.diagnosticRefresh();
        const auto freeNote = noteNow();const auto fingerprint = project.contentFingerprint();
        roll.setTool(PianoRollComponent::Tool::note);
        const auto at = roll.diagnosticHitBounds(0).getCentre();
        const juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(),at,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1.0f,0,0,0,0,
            &roll,&roll,juce::Time::getCurrentTime(),at,juce::Time::getCurrentTime(),2,false);
        roll.mouseDoubleClick(click);const auto snapped = noteNow();
        snapsAndFlattens &= snapped.midiNote==std::round(centre)
            && snapped.pitchControlPoints.size()==2
            && std::all_of(snapped.pitchControlPoints.begin(),snapped.pitchControlPoints.end(),[&](const auto& p){return p.targetMidi==snapped.midiNote;})
            && std::all_of(snapped.contour.begin(),snapped.contour.end(),[](const auto& p){return p.hasManualTarget&&p.manualTargetCents==0;});
        snapKeepsTimingAndSource &= snapped.startSeconds==freeNote.startSeconds
            && snapped.durationSeconds==freeNote.durationSeconds&&snapped.sourceMidiCenter==freeNote.sourceMidiCenter;
        snapUndo &= project.undo()&&project.contentFingerprint()==fingerprint;
    }
    std::cout << "native_double_click_snaps_nearest_semitone=" << snapsAndFlattens << std::endl
              << "snap_and_flatten_undo_in_one_step=" << snapUndo << std::endl
              << "snap_preserves_timing_and_source_reference=" << snapKeepsTimingAndSource << std::endl;
    const auto batchOk = runNativeBatchFlattenSmoke();
    const auto ok = batchOk && inThePlainMenu && notInTheUtauMenu && plainStillShort
        && utauStillWhole && startedBent && contourWasBent && twoAnchorsLeft
        && bothOnTheNote && spansTheNote && contourIsFlat && noteKeptItsPitch
        && undoesInOneStep && snapsAndFlattens && snapUndo && snapKeepsTimingAndSource;
    std::cout << "in_the_plain_menu=" << (inThePlainMenu ? 1 : 0)
              << "|not_in_the_utau_menu=" << (notInTheUtauMenu ? 1 : 0)
              << "|plain_menu_still_short=" << (plainStillShort ? 1 : 0)
              << "|utau_menu_still_whole=" << (utauStillWhole ? 1 : 0)
              << "|started_bent=" << (startedBent ? 1 : 0)
              << "|contour_was_bent=" << (contourWasBent ? 1 : 0)
              << "|two_anchors_left=" << (twoAnchorsLeft ? 1 : 0)
              << "|both_on_the_notes_pitch=" << (bothOnTheNote ? 1 : 0)
              << "|spans_the_note=" << (spansTheNote ? 1 : 0)
              << "|contour_is_flat=" << (contourIsFlat ? 1 : 0)
              << "|note_kept_its_pitch=" << (noteKeptItsPitch ? 1 : 0)
              << "|undoes_in_one_step=" << (undoesInOneStep ? 1 : 0)
              << "|cents=" << worstBefore << "->" << worstAfter
              << "|targeted=" << targeted
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNativePitchSeam(const juce::StringArray&, Session&)
{
    // Two adjacent native (mld5) notes an octave apart: the per-frame
    // target MIDI must cross the boundary with a short smoothstep S
    // transition, not a one-frame jump, and must never fabricate pitch
    // over an unvoiced gap.  Tests makeRenderRequest's native timeline
    // pitch continuity without the ONNX model.
    ProjectModel project;
    const auto wav = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-seam-" + juce::Uuid().toDashedString() + ".wav");
    constexpr auto rate = 44100.0;
    {
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 1.2));
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            buffer.setSample(0, i, static_cast<float>(0.3
                * std::sin(2.0 * juce::MathConstants<double>::pi
                           * 200.0 * i / rate)));
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(wav.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
        if (writer != nullptr) { stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples()); }
    }
    const auto clipId = project.addAudioFile(wav, 1.0, 0.0, {});
    const auto trackId = project.snapshot().tracks.front().id;
    project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::mld5);
    // Two abutting notes: 0.0..0.5 at C4 (60), 0.5..1.0 at C5 (72).
    project.addNote(clipId, 0.0, 0.5, 60.0f);
    project.addNote(clipId, 0.5, 0.5, 72.0f);
    wav.deleteFile();

    const auto target = AudioEngine::diagnosticNativeTargetMidi(
        project.snapshot(), 0, 0);
    // Boundary frame index at 0.5s, 5ms frames.
    const auto boundary = static_cast<int>(std::lround(0.5 / 0.005));
    auto maxStep = 0.0f;
    auto voicedFrames = 0;
    for (std::size_t i = 1; i < target.size(); ++i)
        if (target[i] > 0.0f && target[i - 1] > 0.0f)
        {
            maxStep = std::max(maxStep, std::abs(target[i] - target[i - 1]));
            ++voicedFrames;
        }
    // Pitches present at both ends.
    const auto headVoiced = boundary > 10 && target[static_cast<std::size_t>(10)] > 55.0f
        && target[static_cast<std::size_t>(10)] < 65.0f;
    const auto tailIdx = std::min<int>(static_cast<int>(target.size()) - 5, boundary + 30);
    const auto tailVoiced = tailIdx > 0 && target[static_cast<std::size_t>(tailIdx)] > 67.0f;
    // The seam is smoothed: no single 5ms frame jumps the whole octave.
    // A hard step would be ~12 semitones in one frame; the S transition
    // spreads it over several frames so each step is well under that.
    const auto smoothed = maxStep < 4.0f && voicedFrames > 0;
    // Monotone rise across the boundary (60 -> 72), sampled a few frames
    // either side.
    const auto before = target[static_cast<std::size_t>(std::max(0, boundary - 6))];
    const auto after = target[static_cast<std::size_t>(std::min(
        static_cast<int>(target.size()) - 1, boundary + 6))];
    const auto risesAcross = after > before + 3.0f;

    const auto ok = headVoiced && tailVoiced && smoothed && risesAcross;
    std::cout << "head_voiced=" << (headVoiced ? 1 : 0)
              << "|tail_voiced=" << (tailVoiced ? 1 : 0)
              << "|seam_smoothed=" << (smoothed ? 1 : 0)
              << "|rises_across=" << (risesAcross ? 1 : 0)
              << "|max_frame_step_st=" << maxStep
              << "|frames=" << target.size()
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNativePitchPoints(const juce::StringArray&, Session&)
{
    // The pitch-point tool was UTAU-only: the button was hidden, the
    // anchors were not grabbable, and -- the part that matters -- the
    // native renderer never read note.pitchControlPoints at all.  Only
    // makeUtauRequest did.  So the points had to start meaning
    // something off a UTAU track before the tool could be offered
    // there, or it would have been one more control that does nothing.
    I18n strings;

    const auto wav = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-pts-" + juce::Uuid().toDashedString() + ".wav");
    constexpr auto rate = 44100.0;
    {
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 1.2));
        for (int index = 0; index < buffer.getNumSamples(); ++index)
        {
            const auto phase = 2.0 * juce::MathConstants<double>::pi
                * 220.0 * static_cast<double>(index) / rate;
            buffer.setSample(0, index, static_cast<float>(0.3
                * (std::sin(phase) + 0.5 * std::sin(2.0 * phase))));
        }
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(wav.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
        }
    }

    // The rendered samples, so the two runs can be compared directly.
    const auto renderWith = [&wav](bool withPoints) -> std::vector<float>
    {
        ProjectModel project;
        const auto clipId = project.addAudioFile(wav, 1.2, 0.0, {});
        const auto trackId = project.snapshot().tracks.front().id;
        project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::mld5);
        const auto noteId = project.addNote(clipId, 0.0, 1.0, 57.0f);
        if (noteId.isEmpty()) return std::vector<float>{};
        if (withPoints)
        {
            // A rise of an octave across the note, which no contour of
            // a steady tone would ever produce on its own.
            std::vector<PitchCurveEditPoint> points;
            points.push_back({ 0.0, 57.0f });
            points.push_back({ 1.0, 69.0f });
            if (!project.setNotePitchCurve(noteId, points, true))
                return std::vector<float>{};
        }
        AudioEngine engine;
        engine.syncProject(project.snapshot());
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 20'000.0;
        while (juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            if (!engine.renderProgress()) break;
            juce::Thread::sleep(10);
        }
        auto output = juce::File::createTempFile("hachi-pts-out.wav");
        juce::String error;
        std::vector<float> samples;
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
                samples.reserve(static_cast<std::size_t>(buffer.getNumSamples()));
                for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
                    samples.push_back(buffer.getSample(0, sample));
            }
        }
        output.deleteFile();
        return samples;
    };

    const auto plain = renderWith(false);
    const auto pointed = renderWith(true);
    wav.deleteFile();

    const auto loudness = [](const std::vector<float>& samples)
    {
        auto squareSum = 0.0;
        for (const auto value : samples)
            squareSum += static_cast<double>(value) * value;
        return std::sqrt(squareSum
            / static_cast<double>(std::max<std::size_t>(1, samples.size())));
    };
    const auto plainRms = loudness(plain);
    const auto pointedRms = loudness(pointed);
    const auto bothRendered = plainRms > 1.0e-4 && pointedRms > 1.0e-4
        && plain.size() == pointed.size();

    // The heart of it: the points reach the audio.  Identical samples
    // would mean the renderer was handed them and did nothing, which
    // is exactly what it used to do.
    auto moved = 0;
    auto worst = 0.0f;
    if (bothRendered)
        for (std::size_t index = 0; index < plain.size(); ++index)
        {
            const auto difference = std::abs(plain[index] - pointed[index]);
            if (difference > 1.0e-4f) ++moved;
            worst = std::max(worst, difference);
        }
    const auto pointsChangeTheAudio = bothRendered && moved > 0;
    // An octave of it: a handful of samples nudged would be a rounding
    // difference, not a note that was re-pitched.
    const auto changedThroughout = bothRendered
        && moved > static_cast<int>(plain.size() / 4);

    // And the tool can take hold of them, which is the other half:
    // the anchors used to be tested for on UTAU notes only, so on a
    // native one there was nothing to grab even with the button shown.
    ProjectModel project;
    const auto grabWav = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-grab-" + juce::Uuid().toDashedString() + ".wav");
    {
        juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 1.2));
        for (int index = 0; index < buffer.getNumSamples(); ++index)
            buffer.setSample(0, index, 0.3f
                * std::sin(static_cast<float>(index) * 0.03f));
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(grabWav.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
        if (writer != nullptr)
        {
            stream.release();
            writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
        }
    }
    const auto grabClip = project.addAudioFile(grabWav, 1.2, 0.0, {});
    const auto grabTrack = project.snapshot().tracks.front().id;
    project.setTrackPitchAlgorithm(grabTrack, PitchAlgorithm::mld5);
    const auto grabNote = project.addNote(grabClip, 0.2, 0.6, 60.0f);

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1400, 700);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(grabTrack);
    roll.setFocusedClip(grabClip);
    roll.setTool(PianoRollComponent::Tool::points);
    roll.diagnosticRefresh();
    const auto pressAt = [&roll](double seconds, float midi)
    {
        const juce::Point<float> where(
            58.0f + static_cast<float>(seconds) * 200.0f,
            roll.diagnosticYForMidi(midi));
        roll.mouseDown(juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(), where,
            juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
            &roll, &roll, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 1, false));
    };
    // The note's first anchor sits at its start, at its own pitch.
    pressAt(0.2, 60.0f);
    const auto tookHold = roll.diagnosticDraggingAnchor();
    roll.mouseUp(juce::MouseEvent(
        juce::Desktop::getInstance().getMainMouseSource(), { 0.0f, 0.0f },
        juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &roll, &roll,
        juce::Time::getCurrentTime(), { 0.0f, 0.0f },
        juce::Time::getCurrentTime(), 1, false));
    // Far from any anchor it takes hold of nothing, or the check above
    // would pass wherever it clicked.
    roll.diagnosticRefresh();
    pressAt(0.2, 84.0f);
    const auto ignoredEmptySpace = !roll.diagnosticDraggingAnchor();
    grabWav.deleteFile();
    const auto grabbable = grabNote.isNotEmpty() && tookHold && ignoredEmptySpace;

    // And the tool stays in hand.  The button is offered in every
    // mode, but the layout pass took it straight back: pressing it
    // chose the point tool, and the next time the window laid itself
    // out -- which is what selecting a note ends up doing -- it was
    // swapped for the draw tool.  So the tool worked until the first
    // click on an anchor and then vanished.
    MainComponent window;
    window.setBounds(0, 0, 1280, 760);
    window.diagnosticPressTool(PianoRollComponent::Tool::points);
    const auto toolTakenUp =
        window.diagnosticTool() == PianoRollComponent::Tool::points;
    // A plain layout pass: a resize, a zoom, a panel folding away.
    window.setBounds(0, 0, 1200, 720);
    const auto survivesLayout =
        window.diagnosticTool() == PianoRollComponent::Tool::points;
    // And the path a click on an anchor actually takes: the selection
    // reaches refreshProjectControls, which lays the window out again.
    window.diagnosticRefreshControls();
    const auto survivesSelection =
        window.diagnosticTool() == PianoRollComponent::Tool::points;
    // The tools that were never disturbed stay undisturbed.
    window.diagnosticPressTool(PianoRollComponent::Tool::draw);
    window.diagnosticRefreshControls();
    const auto othersUnchanged =
        window.diagnosticTool() == PianoRollComponent::Tool::draw;
    const auto staysInHand = toolTakenUp && survivesLayout
        && survivesSelection && othersUnchanged;

    const auto ok = bothRendered && pointsChangeTheAudio && changedThroughout
        && grabbable && staysInHand;
    std::cout << "both_rendered=" << (bothRendered ? 1 : 0)
              << "|points_change_the_audio=" << (pointsChangeTheAudio ? 1 : 0)
              << "|changed_throughout=" << (changedThroughout ? 1 : 0)
              << "|rms=" << plainRms << "/" << pointedRms
              << "|samples_moved=" << moved << "/" << plain.size()
              << "|worst=" << worst
              << "|anchor_grabbable_natively=" << (grabbable ? 1 : 0)
              << "|tool_taken_up=" << (toolTakenUp ? 1 : 0)
              << "|survives_layout=" << (survivesLayout ? 1 : 0)
              << "|survives_selection=" << (survivesSelection ? 1 : 0)
              << "|other_tools_unchanged=" << (othersUnchanged ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandPitchLine(const juce::StringArray&, Session&)
{
    // On pixels, like the waveform switch: the settings and the menu
    // are checked as data elsewhere, and what none of that can see is
    // whether the flag reaches the paint path at all.
    //
    // The second thing this has to catch is gating too much.  A switch
    // wired one block too high would blank the notes as well, and a
    // bare "the picture changed" check would call that a pass.  So the
    // notes are checked to still be there with the line hidden.
    I18n strings;
    ProjectModel project;
    const auto ust = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-pitch-" + juce::Uuid().toDashedString() + ".ust");
    ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                        "Tempo=120.00\r\nTracks=1\r\nProjectName=pitch\r\n"
                        "[#0000]\r\nLength=480\r\nLyric=R\r\nNoteNum=60\r\n"
                        "[#0001]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
                        "[#TRACKEND]\r\n");
    juce::String ustError;
    juce::StringArray ustWarnings;
    if (!project.addUstFile(ust, ustError, ustWarnings))
    {
        std::cout << "built=0|error=" << ustError << std::endl;
        completeCommand(3);
        return;
    }
    ust.deleteFile();
    const auto trackId = project.snapshot().tracks.front().id;
    const auto note = project.snapshot().tracks.front().clips.front().notes.front();

    // A line that visibly goes somewhere, so hiding it is unmissable:
    // a fifth up across the note and back down.
    std::vector<PitchCurveEditPoint> anchors;
    for (const auto [when, midi] : { std::pair<double, float>{ 0.0, 60.0f },
                                     { 0.5, 67.0f },
                                     { 1.0, 60.0f } })
    {
        PitchCurveEditPoint point;
        point.timeSeconds = note.durationSeconds * when;
        point.targetMidi = midi;
        anchors.push_back(point);
    }
    const auto curveSet = project.setNotePitchCurve(note.id, anchors, true);

    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 900, 500);
    roll.setPixelsPerSecond(200.0f);
    roll.setFocusedTrack(trackId);

    const auto paint = [&roll]
    {
        juce::Image image(juce::Image::RGB, roll.getWidth(), roll.getHeight(), true);
        juce::Graphics graphics(image);
        roll.paintEntireComponent(graphics, true);
        return image;
    };
    const auto differing = [](const juce::Image& left, const juce::Image& right)
    {
        auto count = 0;
        for (int y = 0; y < left.getHeight(); ++y)
            for (int x = 0; x < left.getWidth(); ++x)
                if (left.getPixelAt(x, y) != right.getPixelAt(x, y)) ++count;
        return count;
    };
    // How much of the picture is not just the backdrop.  The corner is
    // the backdrop by construction -- no note or line reaches it.
    const auto inked = [](const juce::Image& image)
    {
        const auto background = image.getPixelAt(0, 0);
        auto count = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                if (image.getPixelAt(x, y) != background) ++count;
        return count;
    };

    // On is the state it starts in.
    const auto startsOn = roll.showsPitchLine();
    const auto onImage = paint();

    roll.setShowPitchLine(false);
    const auto offImage = paint();
    const auto hidesSomething = differing(onImage, offImage) > 0;

    roll.setShowPitchLine(true);
    const auto onAgain = paint();
    const auto comesBack = differing(onImage, onAgain) == 0;

    // The reference: the same project, same note, no pitch curve on
    // it.  Hiding the line should give back exactly that picture --
    // everything else still drawn, the line gone.
    //
    // Two weaker references were tried and both let a real break
    // through.  "The same roll with nothing focused" paints the notes
    // anyway.  "An empty project" only asks whether two pictures
    // differ, which a blank one satisfies as readily as a correct one:
    // an early return at the top of paint scored a pass against it.
    ProjectModel plainProject;
    const auto plainUst = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("hachi-plain-" + juce::Uuid().toDashedString() + ".ust");
    plainUst.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\n"
                             "Tempo=120.00\r\nTracks=1\r\nProjectName=pitch\r\n"
                             "[#0000]\r\nLength=480\r\nLyric=R\r\nNoteNum=60\r\n"
                             "[#0001]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
                             "[#TRACKEND]\r\n");
    juce::String plainError;
    juce::StringArray plainWarnings;
    const auto plainBuilt = plainProject.addUstFile(plainUst, plainError, plainWarnings);
    plainUst.deleteFile();
    PianoRollComponent plain(plainProject, strings);
    plain.setBounds(0, 0, 900, 500);
    plain.setPixelsPerSecond(200.0f);
    plain.setFocusedTrack(plainProject.snapshot().tracks.front().id);
    const auto paintPlain = [&plain]
    {
        juce::Image image(juce::Image::RGB, plain.getWidth(), plain.getHeight(), true);
        juce::Graphics graphics(image);
        plain.paintEntireComponent(graphics, true);
        return image;
    };
    const auto plainImage = paintPlain();
    plain.setShowPitchLine(false);
    const auto plainOffImage = paintPlain();

    const auto lineCost = differing(onImage, offImage);
    // The curve has to be doing something, or the whole fixture is
    // vacuous and every assertion below passes for free.
    const auto curveCost = differing(onImage, plainImage);
    const auto fixtureIsReal = plainBuilt && curveCost > 0;
    // With the line hidden, the swept note and the flat one are the
    // same picture: the curve's only effect is the line itself.
    //
    // The reference has to be the plain roll with the line hidden too,
    // not with it shown.  A note with no stored curve still draws a
    // flat line -- measured, exactly 400 pixels: two pixels thick
    // across the 200 the note is wide -- so comparing against that
    // picture would demand the switch leave a line behind.
    const auto offMatchesNoCurve = differing(offImage, plainOffImage);
    const auto hidesOnlyTheLine = offMatchesNoCurve == 0;
    // And the roll is still a roll.  Everything above compares two
    // pictures for difference, which two blank pictures satisfy
    // perfectly: an early return at the top of paint passed the whole
    // check until this line was added.
    const auto stillPaintsTheRoll = inked(offImage) > 0;

    // ---- the rest of the pitch line: the joins between notes, and
    //      the vibrato.  The fixture above has one sounding note and no
    //      vibrato, so neither was ever drawn in it -- and both were
    //      drawn whatever the switch said, which is the residue left on
    //      a track after the line was turned off.
    const auto twoNotes = [](bool withVibrato)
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
        clip.durationSeconds = 4.0;
        for (int index = 0; index < 2; ++index)
        {
            NoteData made;
            made.id = "note" + juce::String(index);
            made.label = "a";
            made.startSeconds = 0.5 + 0.6 * index;
            made.durationSeconds = 0.6;
            // A seventh apart, so the rows between them are wide enough
            // to look at on their own.
            made.midiNote = 60.0f + 11.0f * index;
            made.sourceMidiCenter = made.midiNote;
            made.contour.push_back({ 0.0, 0.0f, 0.0f, true });
            made.contour.push_back({ made.durationSeconds, 0.0f, 0.0f, true });
            if (withVibrato && index == 1)
            {
                made.vibratoEnabled = true;
                made.vibratoLengthPercent = 100.0;
                made.vibratoCycleMs = 150.0;
                made.vibratoDepthCents = 80.0;
            }
            clip.notes.push_back(std::move(made));
        }
        track.clips.push_back(std::move(clip));
        data.tracks.push_back(std::move(track));
        return data;
    };
    const auto pictureOf = [&strings](const ProjectData& data, bool lineShown,
                                      std::unique_ptr<ProjectModel>& keptModel,
                                      std::unique_ptr<PianoRollComponent>& keptRoll)
    {
        keptModel = std::make_unique<ProjectModel>();
        keptModel->replace(data);
        keptRoll = std::make_unique<PianoRollComponent>(*keptModel, strings);
        keptRoll->setBounds(0, 0, 900, 500);
        keptRoll->setPixelsPerSecond(200.0f);
        keptRoll->setFocusedTrack(data.tracks.front().id);
        keptRoll->setShowPitchLine(lineShown);
        keptRoll->diagnosticRefresh();
        juce::Image image(juce::Image::RGB, keptRoll->getWidth(),
                          keptRoll->getHeight(), true);
        juce::Graphics graphics(image);
        keptRoll->paintEntireComponent(graphics, true);
        return image;
    };
    // The join is compared the way the vibrato is below: against the
    // same two notes with the automatic transition turned off, which
    // is the one thing that decides whether a join is drawn at all.
    // Counting ink between the rows instead counts the grid there too,
    // and the grid is the same in both pictures.
    const auto withoutTheJoin = [&twoNotes](bool withVibrato)
    {
        auto data = twoNotes(withVibrato);
        for (auto& note : data.tracks.front().clips.front().notes)
            note.utauAutoPitchTransition = false;
        return data;
    };
    std::unique_ptr<ProjectModel> joinedModel, brokenModel;
    std::unique_ptr<PianoRollComponent> joinedRoll, brokenRoll;
    const auto joinedOn = pictureOf(twoNotes(false), true, joinedModel, joinedRoll);
    const auto brokenOn = pictureOf(withoutTheJoin(false), true, brokenModel, brokenRoll);
    std::unique_ptr<ProjectModel> joinedOffModel, brokenOffModel;
    std::unique_ptr<PianoRollComponent> joinedOffRoll, brokenOffRoll;
    const auto joinedOff = pictureOf(twoNotes(false), false, joinedOffModel, joinedOffRoll);
    const auto brokenOff = pictureOf(withoutTheJoin(false), false, brokenOffModel,
                                     brokenOffRoll);
    const auto joinInk = differing(joinedOn, brokenOn);
    const auto joinInkOff = differing(joinedOff, brokenOff);
    const auto joinIsDrawn = joinInk > 20;
    const auto joinGoesWithTheLine = joinInkOff == 0;

    // And the notes themselves survive the switch.  Everything else
    // here compares two pictures that both lose whatever a break takes
    // away -- gate the note loop on the switch and every comparison
    // above still holds, because the reference loses its notes too.
    const auto noNotes = [&twoNotes]
    {
        auto data = twoNotes(false);
        data.tracks.front().clips.front().notes.clear();
        return data;
    };
    std::unique_ptr<ProjectModel> emptyModel;
    std::unique_ptr<PianoRollComponent> emptyRoll;
    const auto emptyOff = pictureOf(noNotes(), false, emptyModel, emptyRoll);
    const auto notesSurvive = differing(joinedOff, emptyOff) > 100;

    // The vibrato: with the line hidden, a note carrying one has to
    // look exactly like the same note without one.
    std::unique_ptr<ProjectModel> swungModel, straightModel;
    std::unique_ptr<PianoRollComponent> swungRoll, straightRoll;
    const auto swungOff = pictureOf(twoNotes(true), false, swungModel, swungRoll);
    const auto straightOff = pictureOf(twoNotes(false), false, straightModel, straightRoll);
    const auto vibratoGoesWithTheLine = differing(swungOff, straightOff) == 0;
    // And it really is drawn while the line is shown, or the comparison
    // above is satisfied by a vibrato nothing ever draws.
    std::unique_ptr<ProjectModel> swungOnModel, straightOnModel;
    std::unique_ptr<PianoRollComponent> swungOnRoll, straightOnRoll;
    const auto swungOn = pictureOf(twoNotes(true), true, swungOnModel, swungOnRoll);
    const auto straightOn = pictureOf(twoNotes(false), true, straightOnModel,
                                      straightOnRoll);
    const auto vibratoIsDrawn = differing(swungOn, straightOn) > 0;

    const auto ok = curveSet && startsOn && hidesSomething && comesBack
        && fixtureIsReal && hidesOnlyTheLine && stillPaintsTheRoll
        && joinIsDrawn && joinGoesWithTheLine && notesSurvive
        && vibratoIsDrawn && vibratoGoesWithTheLine;
    std::cout << "curve_set=" << (curveSet ? 1 : 0)
              << "|starts_on=" << (startsOn ? 1 : 0)
              << "|hiding_changes_the_picture=" << (hidesSomething ? 1 : 0)
              << "|comes_back_identical=" << (comesBack ? 1 : 0)
              << "|fixture_is_real=" << (fixtureIsReal ? 1 : 0)
              << "|hides_only_the_line=" << (hidesOnlyTheLine ? 1 : 0)
              << "|join_between_notes_is_drawn=" << (joinIsDrawn ? 1 : 0)
              << "|join_goes_with_the_line=" << (joinGoesWithTheLine ? 1 : 0)
              << "|notes_survive_the_switch=" << (notesSurvive ? 1 : 0)
              << "|vibrato_is_drawn=" << (vibratoIsDrawn ? 1 : 0)
              << "|vibrato_goes_with_the_line=" << (vibratoGoesWithTheLine ? 1 : 0)
              << "|join_ink=" << joinInk << "/" << joinInkOff
              << "|still_paints_the_roll=" << (stillPaintsTheRoll ? 1 : 0)
              << "|line_pixels=" << lineCost
              << "|curve_pixels=" << curveCost
              << "|off_vs_no_curve_off=" << offMatchesNoCurve
              << "|inked_with_line_off=" << inked(offImage)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandVibratoEnd(const juce::StringArray&, Session&)
{
    // Where a vibrato stops, movable.  UTAU's always stops at the note's
    // end -- the VBR length is measured back from there -- so that is
    // where it starts out, and a handle at the end of the swing moves
    // it: the end alone, the start staying where it is.
    []
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        ProjectData data;
        {
            TrackData track;
            track.id = "track";
            track.name = "utau";
            track.compose = true;
            track.pitchAlgorithm = PitchAlgorithm::utau;
            ClipData clip;
            clip.id = "clip";
            clip.durationSeconds = 4.0;
            NoteData note;
            note.id = "a";
            note.label = "a";
            note.startSeconds = 1.0;
            note.durationSeconds = 1.0;
            note.midiNote = 60.0f;
            note.sourceMidiCenter = 60.0f;
            note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
            note.contour.push_back({ 1.0, 0.0f, 0.0f, true });
            note.vibratoEnabled = true;
            note.vibratoLengthPercent = 50.0;
            note.vibratoCycleMs = 200.0;
            note.vibratoDepthCents = 50.0;
            note.vibratoFadeInPercent = 20.0;
            note.vibratoFadeOutPercent = 20.0;
            clip.notes.push_back(std::move(note));
            track.clips.push_back(std::move(clip));
            data.tracks.push_back(std::move(track));
        }
        auto model = std::make_unique<ProjectModel>();
        model->replace(data);
        const auto noteNow = [&model]
        {
            const auto held = model->snapshot();
            return held.tracks.front().clips.front().notes.front();
        };
        const auto loudest = [](const NoteData& note, double from, double to)
        {
            auto most = 0.0;
            for (auto time = from; time <= to + 1.0e-9; time += 0.002)
                most = std::max(most, std::abs(vibratoCentsAt(note, time)));
            return most;
        };

        // ---- by default it stops where UTAU stops it
        {
            const auto note = noteNow();
            const auto span = vibratoSpanOf(note);
            report.add("default=" + juce::String(span.start, 3) + ".." + juce::String(span.end, 3));
            expect("it_stops_at_the_note_end_by_default",
                   std::abs(note.vibratoEndPercent - 100.0) < 1.0e-9
                   && std::abs(span.start - 0.5) < 1.0e-9 && std::abs(span.end - 1.0) < 1.0e-9
                   && loudest(note, 0.6, 0.9) > 20.0);
        }

        // ---- moved to 80%: nothing of it past there, heard or drawn
        {
            auto parameters = noteNow();
            parameters.vibratoEndPercent = 80.0;
            model->setNotesVibrato({ "a" }, parameters, true);
            const auto note = noteNow();
            const auto span = vibratoSpanOf(note);
            const auto sent = AudioEngine::diagnosticUtauRequestNotes(model->snapshot(), "clip");
            auto sungAfter = 0.0f, sungWithin = 0.0f;
            if (!sent.empty())
                for (const auto& point : sent.front().pitchCurve)
                {
                    if (point.timeSeconds > 0.805 && point.timeSeconds <= 1.0)
                        sungAfter = std::max(sungAfter, std::abs(point.cents));
                    if (point.timeSeconds > 0.35 && point.timeSeconds < 0.75)
                        sungWithin = std::max(sungWithin, std::abs(point.cents));
                }
            report.add("moved=" + juce::String(span.start, 3) + ".." + juce::String(span.end, 3)
                       + ",sung_after=" + juce::String(sungAfter, 2)
                       + ",sung_within=" + juce::String(sungWithin, 2));
            expect("moved_its_length_counts_back_from_the_new_end",
                   std::abs(span.start - 0.3) < 1.0e-9 && std::abs(span.end - 0.8) < 1.0e-9);
            expect("and_past_it_the_note_is_on_its_own_pitch",
                   loudest(note, 0.801, 1.0) < 1.0e-9 && loudest(note, 0.35, 0.75) > 20.0
                   && sent.size() == 1 && sungAfter < 1.0e-3f && sungWithin > 20.0f);
            // Without a fade-out nothing brings the swing down to zero
            // at the end, so only the end itself can stop it there.
            auto abrupt = note;
            abrupt.vibratoFadeOutPercent = 0.0;
            report.add("abrupt_after=" + juce::String(loudest(abrupt, 0.801, 1.0), 2)
                       + ",abrupt_before=" + juce::String(loudest(abrupt, 0.6, 0.799), 2));
            expect("and_it_stops_there_even_with_no_fade_out",
                   loudest(abrupt, 0.801, 1.0) < 1.0e-9 && loudest(abrupt, 0.6, 0.799) > 20.0);
        }

        // ---- the handles, dragged the way a person drags them
        I18n strings;
        auto roll = std::make_unique<PianoRollComponent>(*model, strings);
        roll->setBounds(0, 0, 1400, 600);
        roll->setPixelsPerSecond(400.0f);
        roll->setFocusedTrack("track");
        roll->setTool(PianoRollComponent::Tool::note);
        roll->diagnosticRefresh();
        roll->selectAllNotes();
        const auto event = [&roll](juce::Point<float> where, juce::Point<float> from)
        {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                where, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                1.0f, 0.0f, 0.0f, 0.0f, 0.0f, roll.get(), roll.get(),
                juce::Time::getCurrentTime(), from, juce::Time::getCurrentTime(), 1, false);
        };
        const auto drag = [&](juce::Point<float> from, juce::Point<float> to)
        {
            roll->mouseDown(event(from, from));
            roll->mouseDrag(event({ (from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f }, from));
            roll->mouseDrag(event(to, from));
            roll->mouseUp(event(to, from));
            roll->diagnosticRefresh();
        };
        const auto endHandle = roll->diagnosticVibratoHandle("a", "end");
        const auto lineY = roll->diagnosticYForMidi(60.0f);
        report.add("end_handle_x=" + (endHandle ? juce::String(endHandle->x, 1) : juce::String("-"))
                   + ",expected=" + juce::String(roll->diagnosticEdgeX(1.8), 1));
        expect("a_handle_sits_where_it_stops",
               endHandle && std::abs(endHandle->x - roll->diagnosticEdgeX(1.8)) < 0.5f
               && std::abs(endHandle->y - lineY) < 0.5f);
        if (endHandle)
            drag(*endHandle, { roll->diagnosticEdgeX(1.7), endHandle->y });
        {
            const auto span = vibratoSpanOf(noteNow());
            report.add("end_dragged=" + juce::String(span.start, 3) + ".." + juce::String(span.end, 3));
            expect("dragging_it_moves_the_end",
                   std::abs(span.end - 0.7) < 0.004 && std::abs(noteNow().vibratoEndPercent - 70.0) < 0.4);
            expect("and_leaves_the_start_where_it_was", std::abs(span.start - 0.3) < 0.004);
        }
        if (const auto startHandle = roll->diagnosticVibratoHandle("a", "length"))
            drag(*startHandle, { roll->diagnosticEdgeX(1.2), startHandle->y });
        {
            const auto span = vibratoSpanOf(noteNow());
            report.add("start_dragged=" + juce::String(span.start, 3) + ".." + juce::String(span.end, 3));
            expect("moving_the_start_leaves_the_end",
                   std::abs(span.start - 0.2) < 0.004 && std::abs(span.end - 0.7) < 0.004);
        }
        // The fade-out is measured back from the end it now has.
        {
            const auto fade = roll->diagnosticVibratoHandle("a", "fadeOut");
            expect("the_fade_out_counts_back_from_the_end",
                   fade && std::abs(fade->x - roll->diagnosticEdgeX(1.0 + 0.7 - 0.5 * 0.2)) < 0.6f);
        }
        // No fade-out: that handle sits right on the end, and both must
        // still be there to take hold of.
        {
            auto parameters = noteNow();
            parameters.vibratoFadeOutPercent = 0.0;
            model->setNotesVibrato({ "a" }, parameters, true);
            roll->diagnosticRefresh();
            const auto fade = roll->diagnosticVibratoHandle("a", "fadeOut");
            const auto end = roll->diagnosticVibratoHandle("a", "end");
            expect("with_no_fade_out_the_two_are_apart",
                   fade && end && fade->getDistanceFrom(*end) >= 8.0f);
            if (fade)
                drag(*fade, { roll->diagnosticEdgeX(1.6), fade->y });
            const auto afterFade = noteNow();
            if (const auto endNow = roll->diagnosticVibratoHandle("a", "end"))
                drag(*endNow, { roll->diagnosticEdgeX(1.75), endNow->y });
            const auto afterEnd = noteNow();
            report.add("fade_out_now=" + juce::String(afterFade.vibratoFadeOutPercent, 1)
                       + ",end_now=" + juce::String(afterEnd.vibratoEndPercent, 1));
            expect("and_each_takes_its_own_drag",
                   afterFade.vibratoFadeOutPercent > 10.0
                   && std::abs(afterFade.vibratoEndPercent - 70.0) < 0.4
                   && std::abs(afterEnd.vibratoEndPercent - 75.0) < 0.4);
        }

        // ---- a change to the end is a change to what is sung
        {
            auto moved = noteNow();
            moved.vibratoEndPercent = 60.0;
            expect("the_render_hears_it",
                   AudioEngine::utauNoteRenderHash(noteNow()) != AudioEngine::utauNoteRenderHash(moved));
        }

        // ---- baked into points, it stops where it stops -- with no
        // fade-out, so the stop is a step the points have to keep
        {
            auto abrupt = noteNow();
            abrupt.vibratoFadeOutPercent = 0.0;
            model->setNotesVibrato({ "a" }, abrupt, true);
            const auto before = noteNow();
            const auto end = vibratoSpanOf(before).end;
            model->bakeNoteVibratoIntoPitch("a");
            const auto baked = noteNow();
            auto after = 0.0f, within = 0.0f;
            for (auto time = end + 0.003; time <= baked.durationSeconds; time += 0.005)
                after = std::max(after, std::abs(evaluatePitchCurve(baked.pitchControlPoints, time) - 60.0f));
            for (auto time = vibratoSpanOf(before).start + 0.05; time < end - 0.05; time += 0.005)
                within = std::max(within, std::abs(evaluatePitchCurve(baked.pitchControlPoints, time) - 60.0f));
            report.add("baked_after=" + juce::String(after, 4) + ",baked_within=" + juce::String(within, 3));
            expect("baked_it_stops_there_too",
                   !baked.pitchControlPoints.empty() && after < 0.005f && within > 0.2f);
            model->undo();
            model->undo();
        }

        // ---- saved, and read back; a project from before reads as UTAU's
        {
            const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                .getChildFile("hachi-vibrato-end-" + juce::Uuid().toDashedString());
            folder.createDirectory();
            const auto saved = folder.getChildFile("end.hjpx");
            juce::String error;
            const auto wrote = model->save(saved, error);
            auto reread = std::make_unique<ProjectModel>();
            const auto read = reread->load(saved, error);
            const auto readBack = reread->snapshot();
            const auto kept = wrote && read
                && std::abs(readBack.tracks.front().clips.front().notes.front().vibratoEndPercent
                            - noteNow().vibratoEndPercent) < 1.0e-6;
            // Without the property, as every project saved before it.
            juce::MemoryBlock bytes;
            saved.loadFileAsData(bytes);
            juce::MemoryInputStream stream(bytes, false);
            auto tree = juce::ValueTree::readFromStream(stream);
            std::function<void(juce::ValueTree)> strip = [&strip](juce::ValueTree node)
            {
                node.removeProperty("vibratoEndPercent", nullptr);
                for (auto child : node) strip(child);
            };
            strip(tree);
            const auto older = folder.getChildFile("older.hjpx");
            {
                juce::FileOutputStream out(older);
                tree.writeToStream(out);
            }
            auto olderModel = std::make_unique<ProjectModel>();
            const auto readOlder = olderModel->load(older, error);
            const auto olderData = olderModel->snapshot();
            expect("it_survives_saving", kept);
            expect("and_an_older_project_stops_at_the_note_end",
                   readOlder && std::abs(olderData.tracks.front().clips.front().notes.front()
                                             .vibratoEndPercent - 100.0) < 1.0e-9);
            folder.deleteRecursively();
        }

        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandSharedPitchLine(const juce::StringArray&, Session&)
{
    // A pitch point moves the pitch at its own moment, whichever note
    // it was placed on.  The first point of a UST bend sits before its
    // note, over the tail of the note before; dragging it used to
    // reshape only its own note's consonant while the tail it lay on
    // sang on unchanged -- "I dragged it for ages and nothing moved".
    //
    // Checked on what is sent to the resampler and on the line drawn,
    // with the drag done the way a person does it: press on the point,
    // move, release.  And on what must not change: a note's body, the
    // next note's own bend, notes that only touch, notes apart.
    []
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
            std::cout << name << '=' << value << std::endl;
        };
        ProjectData data;
        {
            TrackData track;
            track.id = "track";
            track.name = "utau";
            track.compose = true;
            track.pitchAlgorithm = PitchAlgorithm::utau;
            ClipData clip;
            clip.id = "clip";
            clip.startSeconds = 0.0;
            clip.durationSeconds = 8.0;
            const auto add = [&clip](const char* label, double start, float midi,
                                     std::vector<PitchCurveEditPoint> points,
                                     bool automatic)
            {
                NoteData note;
                note.id = label;
                note.label = label;
                note.startSeconds = start;
                note.durationSeconds = 0.5;
                note.midiNote = midi;
                note.sourceMidiCenter = midi;
                note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
                note.contour.push_back({ note.durationSeconds, 0.0f, 0.0f, true });
                note.pitchControlPoints = std::move(points);
                note.utauAutoPitchTransition = automatic;
                clip.notes.push_back(std::move(note));
            };
            const auto point = [](double time, float midi, PitchCurveShape shape)
            {
                PitchCurveEditPoint made { time, midi };
                made.shape = shape;
                return made;
            };
            // As real USTs write them, over and over: ya's bend runs
            // on two hundred milliseconds past its own end, into yu,
            // and yu's bend starts back inside ya.
            add("ya", 0.0, 60.0f, { point(0.0, 60.0f, PitchCurveShape::natural),
                                    point(0.1, 60.0f, PitchCurveShape::smooth),
                                    point(0.7, 61.0f, PitchCurveShape::smooth) }, false);
            add("yu", 0.5, 64.0f, { point(-0.06, 60.0f, PitchCurveShape::natural),
                                    point(0.06, 64.0f, PitchCurveShape::smooth) }, false);
            // A as a UST writes a note with no bend; B's bend starts
            // inside A, at A's pitch, the way three in four do.
            add("a", 2.0, 60.0f, {}, false);
            add("ka", 2.5, 62.0f, { point(-0.08, 60.0f, PitchCurveShape::natural),
                                    point(0.04, 62.0f, PitchCurveShape::smooth) }, false);
            // Apart: its bend starts in the silence before it.
            add("sa", 3.5, 64.0f, { point(-0.05, 62.0f, PitchCurveShape::natural),
                                    point(0.05, 64.0f, PitchCurveShape::smooth) }, false);
            // Only touching, neither reaching into the other.
            add("ta", 4.5, 60.0f, {}, false);
            add("na", 5.0, 65.0f, {}, false);
            // Two of the editor's own, which take its automatic bridge.
            // Their line runs straight from ha's last point to ma's
            // first: a transition laid there is an S, and shows.
            add("ha", 6.0, 60.0f, { point(0.0, 60.0f, PitchCurveShape::natural),
                                    point(0.35, 58.0f, PitchCurveShape::natural) }, true);
            add("ma", 6.5, 64.0f, { point(-0.1, 60.0f, PitchCurveShape::linear),
                                    point(0.05, 64.0f, PitchCurveShape::smooth) }, true);
            // Across a real gap, independent lines stay independent
            // even when la's far point lies past ra's first. Adjacent
            // unedited receivers are now covered by timeline-pit.
            add("la", 8.0, 60.0f, { point(0.0, 60.0f, PitchCurveShape::natural),
                                    point(0.7, 62.0f, PitchCurveShape::smooth) }, false);
            add("ra", 8.6, 65.0f, {}, false);
            // Over a rest short enough to be an articulation -- 46 ms,
            // as a UST's rest comes in, a gap -- a bend reaching back
            // into the note before joins them as if they touched.
            // Over a tenth of a second it does not, and nothing
            // carries a curve over a rest into a note with no points.
            add("ki", 9.5, 60.0f, { point(0.0, 60.0f, PitchCurveShape::natural),
                                    point(0.3, 60.0f, PitchCurveShape::natural) }, false);
            add("ku", 10.046, 67.0f, { point(-0.06, 64.0f, PitchCurveShape::natural),
                                       point(0.05, 67.0f, PitchCurveShape::smooth) }, false);
            add("ke", 11.0, 60.0f, { point(0.0, 60.0f, PitchCurveShape::natural),
                                     point(0.3, 60.0f, PitchCurveShape::natural) }, false);
            add("ko", 11.6, 67.0f, { point(-0.12, 64.0f, PitchCurveShape::natural),
                                     point(0.05, 67.0f, PitchCurveShape::smooth) }, false);
            add("hi", 12.5, 60.0f, { point(0.0, 60.0f, PitchCurveShape::natural),
                                     point(0.3, 60.0f, PitchCurveShape::natural),
                                     point(0.6, 62.0f, PitchCurveShape::smooth) }, false);
            add("hu", 13.05, 65.0f, {}, false);
            track.clips.push_back(std::move(clip));
            data.tracks.push_back(std::move(track));
        }
        auto model = std::make_unique<ProjectModel>();
        model->replace(data);

        // What the resampler is asked to sing, by lyric, in MIDI.
        std::map<juce::String, backend::UtauNoteRenderSpec> sent;
        const auto send = [&model, &sent]
        {
            sent.clear();
            for (auto& note : AudioEngine::diagnosticUtauRequestNotes(model->snapshot(), "clip"))
                sent[note.alias] = std::move(note);
        };
        const auto sung = [&sent](const char* lyric, double time)
        {
            const auto& note = sent.at(lyric);
            const auto& curve = note.pitchCurve;
            if (curve.empty()) return note.midiNote;
            auto cents = curve.back().cents;
            if (time <= curve.front().timeSeconds) cents = curve.front().cents;
            else
                for (std::size_t index = 1; index < curve.size(); ++index)
                    if (time <= curve[index].timeSeconds)
                    {
                        const auto& left = curve[index - 1];
                        const auto& right = curve[index];
                        const auto width = right.timeSeconds - left.timeSeconds;
                        const auto amount = width > 1.0e-9
                            ? static_cast<float>((time - left.timeSeconds) / width) : 0.0f;
                        cents = left.cents + (right.cents - left.cents) * amount;
                        break;
                    }
            return note.midiNote + cents / 100.0f;
        };
        const auto ownOf = [&model](const char* id)
        {
            // A copy first: a range-for straight over snapshot()'s
            // members reads a temporary that is already gone.
            const auto held = model->snapshot();
            for (const auto& note : held.tracks.front().clips.front().notes)
                if (note.id == id) return note.pitchControlPoints;
            return std::vector<PitchCurveEditPoint>();
        };
        const auto near = [](float left, float right, float within = 0.01f)
        {
            return std::abs(left - right) < within;
        };

        send();
        const auto kaOwn = ownOf("ka");
        const auto maOwn = ownOf("ma");
        report.add("a_tail=" + juce::String(sung("a", 0.47), 3)
                   + ",ka_there=" + juce::String(sung("ka", -0.03), 3)
                   + ",ka_head=" + juce::String(sung("ka", 0.0), 3)
                   + ",na_consonant=" + juce::String(sung("na", -0.1), 3));
        // The stretch of a's tail that ka's bend lies on is sung along
        // that bend, by both notes alike.
        expect("the_tail_follows_the_next_notes_bend",
               sung("a", 0.47) > 60.1f && near(sung("a", 0.47), sung("ka", -0.03)));
        expect("the_next_bend_is_sung_as_before",
               near(sung("ka", 0.0), evaluatePitchCurve(kaOwn, 0.0))
               && near(sung("ka", 0.02), evaluatePitchCurve(kaOwn, 0.02))
               && near(sung("ka", -0.2), 60.0f));
        expect("the_body_is_untouched",
               near(sung("a", 0.2), 60.0f) && near(sung("a", 0.36), 60.0f));
        // sa's bend starts in the silence before it and reaches into no
        // note: sampled over its own points as it always was.
        expect("notes_apart_keep_their_own",
               !sent.at("sa").pitchCurve.empty()
               && sent.at("sa").pitchCurve.front().timeSeconds > -0.06
               && near(sung("sa", -0.3), 62.0f));
        // na's consonant stays at na's pitch, as UTAU sings it.
        expect("touching_notes_keep_their_own",
               near(sung("na", -0.1), 65.0f) && near(sung("ta", 0.55), 60.0f));
        // The bridge the editor lays between its own notes -- twenty
        // milliseconds either side of the boundary -- would sing
        // something else over the very point being shaped.
        // ya's bend past its end is its own tail's in UTAU; here, from
        // yu's first point on, yu decides -- the two lines do not zig-zag
        // through each other's points -- and ya up to there is sung
        // exactly as its own curve says, far point and all.
        const auto yaOwn = ownOf("ya");
        const auto yuOwn = ownOf("yu");
        report.add("ya_at_0.3=" + juce::String(sung("ya", 0.3), 3)
                   + ",yu_at_0.1=" + juce::String(sung("yu", 0.1), 3)
                   + ",ya_under_yu=" + juce::String(sung("ya", 0.6), 3));
        expect("a_bend_past_its_note_gives_way_to_the_next",
               near(sung("yu", 0.1), evaluatePitchCurve(yuOwn, 0.1))
               && near(sung("yu", 0.0), evaluatePitchCurve(yuOwn, 0.0))
               && near(sung("ya", 0.6), sung("yu", 0.1)));
        // ya is sung as it stands up to its last point before yu's
        // first -- 0.1 -- and from there runs smoothly into it.
        expect("and_up_to_there_is_sung_as_it_stands",
               near(sung("ya", 0.05), evaluatePitchCurve(yaOwn, 0.05))
               && near(sung("ya", 0.1), evaluatePitchCurve(yaOwn, 0.1))
               && near(sung("ya", 0.3), 60.0f) && near(sung("ya", 0.44), 60.0f));
        expect("no_bridge_over_a_shared_line",
               near(sung("ma", 0.0), evaluatePitchCurve(maOwn, 0.0))
               && near(sung("ma", -0.01), evaluatePitchCurve(maOwn, -0.01))
               && near(sung("ha", 0.5), sung("ma", 0.0))
               && near(sung("ha", 0.49), sung("ma", -0.01)));
        // Nor over the stretch between their points, where the
        // editor's transition between two notes now runs.
        auto joinAsDrawn = true;
        for (const auto time : { 6.36, 6.37, 6.38 })
        {
            const auto wanted = 58.0f + 2.0f * static_cast<float>((time - 6.35) / 0.05);
            joinAsDrawn = joinAsDrawn && near(sung("ha", time - 6.0), wanted)
                          && near(sung("ma", time - 6.5), wanted);
        }
        report.add("ha_at_6.36=" + juce::String(sung("ha", 0.36), 3));
        expect("nor_between_their_points", joinAsDrawn);
        report.add("ki_tail=" + juce::String(sung("ki", 0.49), 3)
                   + ",ke_tail=" + juce::String(sung("ke", 0.49), 3)
                   + ",hu_head=" + juce::String(sung("hu", 0.0), 3));
        expect("a_bend_reaches_over_a_short_rest",
               sung("ki", 0.49) > 63.0f && near(sung("ki", 0.49), sung("ku", -0.056)));
        expect("but_not_over_a_real_gap",
               near(sung("ke", 0.49), 60.0f) && near(sung("ke", 0.45), 60.0f));
        expect("nor_carries_a_curve_over_a_rest_into_a_note_without_points",
               near(sung("hu", 0.0), 65.0f) && near(sung("hu", 0.03), 65.0f));

        // ---- the roll: the line drawn, the handles, and the drag
        I18n strings;
        auto roll = std::make_unique<PianoRollComponent>(*model, strings);
        roll->setBounds(0, 0, 1600, 700);
        roll->setPixelsPerSecond(300.0f);
        roll->setFocusedTrack("track");
        roll->setTool(PianoRollComponent::Tool::points);
        roll->diagnosticRefresh();
        auto drawnAsSung = true;
        for (const auto time : { 2.30, 2.40, 2.42, 2.45 })
        {
            const auto drawn = roll->diagnosticPitchLineAt("a", time);
            drawnAsSung = drawnAsSung && drawn && near(*drawn, sung("a", time - 2.0));
        }
        for (const auto time : { 2.45, 2.52, 2.60 })
        {
            const auto drawn = roll->diagnosticPitchLineAt("ka", time);
            drawnAsSung = drawnAsSung && drawn && near(*drawn, sung("ka", time - 2.5));
        }
        expect("the_line_drawn_is_the_line_sung", drawnAsSung);
        const auto aSpan = roll->diagnosticPitchLineSpan("a");
        const auto kaSpan = roll->diagnosticPitchLineSpan("ka");
        report.add("a_drawn=" + (aSpan ? juce::String(aSpan->first, 3) + ".."
                                         + juce::String(aSpan->second, 3) : juce::String("-"))
                   + ",ka_drawn=" + (kaSpan ? juce::String(kaSpan->first, 3) + ".."
                                           + juce::String(kaSpan->second, 3) : juce::String("-")));
        expect("drawn_end_to_end",
               aSpan && kaSpan && std::abs(aSpan->second - kaSpan->first) < 1.0e-6
               && std::abs(kaSpan->first - 2.42) < 1.0e-6);
        // a has no points of its own: the handles derived from its
        // contour stop where ka's bend begins.  One past it would sit
        // on the line and move nothing.
        auto noDeadHandle = true;
        const auto aHandles = roll->diagnosticOfferedPitchAnchors("a");
        for (const auto& handle : aHandles)
            noDeadHandle = noDeadHandle && 2.0 + handle.timeSeconds < 2.42 - 1.0e-6;
        // ya's far point sits where yu decides: not offered either.
        const auto yaHandles = roll->diagnosticOfferedPitchAnchors("ya");
        for (const auto& handle : yaHandles)
            noDeadHandle = noDeadHandle && handle.timeSeconds < 0.44 - 1.0e-6;
        report.add("offered=a:" + juce::String(static_cast<int>(aHandles.size()))
                   + ",ya:" + juce::String(static_cast<int>(yaHandles.size())));
        expect("no_handle_that_moves_nothing",
               !aHandles.empty() && yaHandles.size() == 2 && noDeadHandle);

        const auto event = [&roll](juce::Point<float> where, juce::Point<float> from)
        {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                where, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                1.0f, 0.0f, 0.0f, 0.0f, 0.0f, roll.get(), roll.get(),
                juce::Time::getCurrentTime(), from, juce::Time::getCurrentTime(), 1, false);
        };
        // Where a handle is not drawn, nothing is taken hold of: a's
        // own end at 2.5 and ya's far point at 0.7 both lie where a
        // later bend decides.
        auto nothingHidden = true;
        for (const auto& [seconds, midi] : { std::pair { 2.5, 60.0f }, std::pair { 0.7, 61.0f } })
        {
            const juce::Point<float> at(roll->diagnosticEdgeX(seconds), roll->diagnosticYForMidi(midi));
            roll->mouseDown(event(at, at));
            nothingHidden = nothingHidden && !roll->diagnosticDraggingAnchor();
            roll->mouseUp(event(at, at));
            roll->diagnosticRefresh();
        }
        expect("a_hidden_handle_cannot_be_taken_hold_of", nothingHidden);

        // A point added over a's tail, where ka's bend is sung, is ka's
        // -- even clicked at a's own pitch, a line a no longer sings
        // there.  Added to a, it would decide nothing.
        const auto kaBefore = ownOf("ka").size();
        {
            const juce::Point<float> on(roll->diagnosticEdgeX(2.47),
                                        roll->diagnosticYForMidi(60.0f));
            roll->mouseDoubleClick(event(on, on));
            roll->diagnosticRefresh();
        }
        const auto kaAfter = ownOf("ka").size();
        report.add("ka_points=" + juce::String(static_cast<int>(kaBefore)) + "->"
                   + juce::String(static_cast<int>(kaAfter))
                   + ",a_points=" + juce::String(static_cast<int>(ownOf("a").size())));
        expect("a_point_added_there_goes_to_the_owner",
               kaAfter == kaBefore + 1 && ownOf("a").empty());
        // Put back, so the drag below starts from the file's bend.
        model->undo();
        roll->diagnosticRefresh();
        send();

        // a's own handle, dragged right, goes as far as ka's first
        // point -- onto the same vertical line -- and no further, where
        // it would decide nothing and vanish from under the pointer.
        // There it is still a's, and still shown, and so is ka's.
        {
            const juce::Point<float> from(roll->diagnosticEdgeX(2.0), roll->diagnosticYForMidi(60.0f));
            const juce::Point<float> to(roll->diagnosticEdgeX(2.48), from.y);
            roll->mouseDown(event(from, from));
            roll->mouseDrag(event({ (from.x + to.x) * 0.5f, from.y }, from));
            roll->mouseDrag(event(to, from));
            roll->mouseUp(event(to, from));
            roll->diagnosticRefresh();
        }
        const auto aMoved = ownOf("a");
        const auto aOffered = roll->diagnosticOfferedPitchAnchors("a");
        report.add("a_dragged_to=" + (aMoved.empty() ? juce::String("-")
                                                     : juce::String(aMoved.front().timeSeconds, 3))
                   + ",offered=" + juce::String(static_cast<int>(aOffered.size())));
        const auto kaOfferedThen = roll->diagnosticOfferedPitchAnchors("ka");
        expect("a_handle_stops_where_the_next_takes_over",
               !aMoved.empty() && std::abs(aMoved.front().timeSeconds - 0.42) < 1.0e-6
               && aOffered.size() == 1 && std::abs(aOffered.front().timeSeconds - 0.42) < 1.0e-6
               && !kaOfferedThen.empty()
               && std::abs(kaOfferedThen.front().timeSeconds + 0.08) < 1.0e-6);
        model->undo();
        roll->diagnosticRefresh();
        send();

        // ---- one vertical line at most
        //
        // A note's first point, dragged back over the note before, goes
        // as far as that note's last point on screen and no further:
        // past it, that point would be overruled and vanish.  The two
        // may stand on one vertical line, and both stay there.
        {
            struct Head { const char* note; const char* before; double seconds; float midi;
                          double stopsAt; };
            auto stopped = true, keptShown = true;
            juce::String where;
            for (const auto& head : { Head { "ka", "a", 2.42, 60.0f, 2.0 },
                                      Head { "yu", "ya", 0.44, 60.0f, 0.1 } })
            {
                const auto beforeShown = roll->diagnosticOfferedPitchAnchors(head.before);
                const juce::Point<float> from(roll->diagnosticEdgeX(head.seconds),
                                              roll->diagnosticYForMidi(head.midi));
                const juce::Point<float> to(roll->diagnosticEdgeX(head.seconds - 0.8), from.y);
                roll->mouseDown(event(from, from));
                const auto took = roll->diagnosticDraggingAnchor();
                roll->mouseDrag(event({ (from.x + to.x) * 0.5f, from.y }, from));
                roll->mouseDrag(event(to, from));
                const auto whileHeld = roll->diagnosticOfferedPitchAnchors(head.before);
                roll->mouseUp(event(to, from));
                roll->diagnosticRefresh();
                const auto afterShown = roll->diagnosticOfferedPitchAnchors(head.before);
                const auto moved = ownOf(head.note);
                const auto held = model->snapshot();
                double noteStart = 0.0;
                for (const auto& note : held.tracks.front().clips.front().notes)
                    if (note.id == head.note) noteStart = note.startSeconds;
                const auto at = moved.empty() ? -1.0 : noteStart + moved.front().timeSeconds;
                where << " " << head.note << "=" << juce::String(at, 3);
                stopped = stopped && took && std::abs(at - head.stopsAt) < 1.0e-6;
                // Every point the note before showed, it shows still --
                // the one on the line included -- while held and after.
                keptShown = keptShown && whileHeld.size() == beforeShown.size()
                    && afterShown.size() == beforeShown.size();
                model->undo();
                roll->diagnosticRefresh();
            }
            // A head a file already put further back than the note
            // before's last point -- ra's, before la's far one -- is
            // left where it is on being taken, not pulled forward.
            {
                const juce::Point<float> from(roll->diagnosticEdgeX(8.6),
                                              roll->diagnosticYForMidi(65.0f));
                const juce::Point<float> to(from.x + 6.0f, from.y);
                roll->mouseDown(event(from, from));
                const auto took = roll->diagnosticDraggingAnchor();
                roll->mouseDrag(event({ from.x + 3.0f, from.y }, from));
                roll->mouseDrag(event(to, from));
                roll->mouseUp(event(to, from));
                roll->diagnosticRefresh();
                const auto raNow = ownOf("ra");
                const auto expected = (to.x - from.x) / 300.0;
                const auto at = raNow.empty() ? -1.0 : raNow.front().timeSeconds;
                where << " ra=" << juce::String(8.6 + at, 3);
                stopped = stopped && took && std::abs(at - expected) < 0.002;
                if (!raNow.empty()) model->undo();
                roll->diagnosticRefresh();
            }
            report.add("heads_stopped_at=" + where.trim());
            expect("a_head_stops_at_the_previous_notes_last_point", stopped);
            expect("and_that_point_stays_shown", keptShown);
        }
        // The note before's last point, dragged forward, the mirror:
        // ya's point at 0.1 goes as far as yu's first, at 0.44.
        {
            const juce::Point<float> from(roll->diagnosticEdgeX(0.1), roll->diagnosticYForMidi(60.0f));
            const juce::Point<float> to(roll->diagnosticEdgeX(0.9), from.y);
            roll->mouseDown(event(from, from));
            roll->mouseDrag(event({ (from.x + to.x) * 0.5f, from.y }, from));
            roll->mouseDrag(event(to, from));
            roll->mouseUp(event(to, from));
            roll->diagnosticRefresh();
            const auto yaNow = ownOf("ya");
            const auto yaShown = roll->diagnosticOfferedPitchAnchors("ya");
            const auto yuShown = roll->diagnosticOfferedPitchAnchors("yu");
            report.add("ya_tail_stopped_at=" + (yaNow.size() > 1 ? juce::String(yaNow[1].timeSeconds, 3)
                                                                 : juce::String("-")));
            expect("a_tail_stops_at_the_next_notes_first_point",
                   yaNow.size() == 3 && std::abs(yaNow[1].timeSeconds - 0.44) < 1.0e-6
                   && yaShown.size() == 2 && !yuShown.empty()
                   && std::abs(yuShown.front().timeSeconds + 0.06) < 1.0e-6);
            model->undo();
            roll->diagnosticRefresh();
            send();
        }

        // Drag ka's first point, over a's tail, down to 58.
        const juce::Point<float> grab(roll->diagnosticEdgeX(2.42), roll->diagnosticYForMidi(60.0f));
        const juce::Point<float> drop(grab.x, roll->diagnosticYForMidi(58.0f));
        roll->mouseDown(event(grab, grab));
        const auto held = roll->diagnosticDraggingAnchor();
        roll->mouseDrag(event({ grab.x, (grab.y + drop.y) * 0.5f }, grab));
        roll->mouseDrag(event(drop, grab));
        const auto whileHeld = roll->diagnosticPitchLineAt("a", 2.42);
        roll->mouseUp(event(drop, grab));
        roll->diagnosticRefresh();
        send();
        const auto afterwards = roll->diagnosticPitchLineAt("a", 2.42);
        report.add("held=" + juce::String(held ? 1 : 0)
                   + ",drawn_while_held=" + (whileHeld ? juce::String(*whileHeld, 3) : juce::String("-"))
                   + ",a_sung_at_the_point=" + juce::String(sung("a", 0.42), 3)
                   + ",a_turning=" + juce::String(sung("a", 0.395), 3)
                   + ",ka_first=" + juce::String(ownOf("ka").empty() ? 0.0f
                                                 : ownOf("ka").front().targetMidi, 3));
        expect("the_point_is_taken_hold_of", held);
        // a's only point of its own is at its start: from there the
        // line runs smoothly down into ka's point -- no flat stretch
        // and then a drop straight down at the hand-over, and nothing
        // placed in between.
        expect("dragging_it_moves_the_tail", near(sung("a", 0.42), 58.0f, 0.05f));
        auto falling = true;
        auto previousMidi = sung("a", 0.0);
        for (auto time = 0.01; time <= 0.42 + 1.0e-9; time += 0.01)
        {
            const auto now = sung("a", time);
            falling = falling && now <= previousMidi + 1.0e-3f && now >= 58.0f - 1.0e-3f;
            previousMidi = now;
        }
        report.add("a_joining=" + juce::String(sung("a", 0.1), 3) + ","
                   + juce::String(sung("a", 0.21), 3) + "," + juce::String(sung("a", 0.35), 3));
        expect("and_joins_it_smoothly",
               falling && near(sung("a", 0.0), 60.0f) && near(sung("a", 0.21), 59.0f, 0.05f)
               && std::abs(sung("a", 0.415) - sung("a", 0.42)) < 0.02f);
        expect("the_line_follows_while_it_is_held",
               whileHeld && near(*whileHeld, 58.0f, 0.05f));
        // Nowhere does the line stand still and then drop straight
        // down where one note hands over: drawn a millisecond either
        // side of each hand-over, it has barely moved.
        auto noStep = true;
        for (const auto& [id, at] : { std::pair { "a", 2.42 }, std::pair { "ya", 0.44 } })
        {
            const auto before = roll->diagnosticPitchLineAt(id, at - 0.001);
            const auto after = roll->diagnosticPitchLineAt(id, at);
            noStep = noStep && before && after && std::abs(*before - *after) < 0.05f;
        }
        expect("no_step_where_one_note_hands_over", noStep);
        expect("and_after_it_is_let_go",
               afterwards && near(*afterwards, 58.0f, 0.05f));

        // ---- every point on its own
        //
        // Dragging one point moves that point.  Nothing else on screen
        // moves, appears or disappears -- not while it is held, and
        // not once it is let go -- and no point is added anywhere.
        // Which handles are shown is settled before a drag begins: a
        // point dragged across another note's reach does not make that
        // note's points come and go under it.
        struct Shown { juce::String note; juce::Point<float> at; };
        const auto shownHandles = [&model, &roll]
        {
            std::vector<Shown> list;
            const auto held = model->snapshot();
            for (const auto& note : held.tracks.front().clips.front().notes)
                for (const auto& anchor : roll->diagnosticOfferedPitchAnchors(note.id))
                    list.push_back({ note.id,
                        { roll->diagnosticEdgeX(note.startSeconds + anchor.timeSeconds),
                          roll->diagnosticYForMidi(anchor.targetMidi) } });
            return list;
        };
        const auto storedCounts = [&model]
        {
            std::map<juce::String, std::size_t> counts;
            const auto held = model->snapshot();
            for (const auto& note : held.tracks.front().clips.front().notes)
                counts[note.id] = note.pitchControlPoints.size();
            return counts;
        };
        const auto sameExcept = [](const std::vector<Shown>& before,
                                   const std::vector<Shown>& now,
                                   const juce::String& draggedNote,
                                   juce::Point<float> grabbed, bool draggedToo)
        {
            // Every handle still where it was; for the note being
            // dragged, every one but the one taken hold of.
            auto matched = 0;
            auto expected = 0;
            for (const auto& handle : before)
            {
                if (handle.note == draggedNote
                    && (!draggedToo || handle.at.getDistanceFrom(grabbed) < 0.5f))
                    continue;
                ++expected;
                for (const auto& other : now)
                    if (other.note == handle.note && other.at.getDistanceFrom(handle.at) < 0.5f)
                    {
                        ++matched;
                        break;
                    }
            }
            auto count = [](const std::vector<Shown>& list, const juce::String& note, bool mine)
            {
                auto n = 0;
                for (const auto& handle : list) n += (handle.note == note) == mine ? 1 : 0;
                return n;
            };
            // No more and no fewer of them either.
            const auto othersKept = count(before, draggedNote, false) == count(now, draggedNote, false);
            const auto mineKept = !draggedToo
                || count(before, draggedNote, true) == count(now, draggedNote, true);
            return matched == expected && othersKept && mineKept;
        };
        struct Drag { const char* note; double seconds; float midi; float dx; float dy; };
        const std::vector<Drag> drags {
            { "ka", 2.42, 58.0f, 15.0f, 0.0f },     // the point that reaches back, later
            { "ka", 2.42, 58.0f, -15.0f, 0.0f },    // and earlier
            { "ka", 2.42, 58.0f, 0.0f, 20.0f },     // and lower
            { "a", 2.0, 60.0f, 15.0f, 0.0f },       // the note it reaches into
            { "ya", 0.1, 60.0f, 0.0f, -20.0f },     // a note whose bend runs past its end
            { "yu", 0.44, 60.0f, -10.0f, 0.0f },    // the point reaching back into that one
        };
        auto heldStill = true, afterStill = true, nothingAdded = true;
        juce::String moved;
        for (const auto& drag : drags)
        {
            const juce::Point<float> from(roll->diagnosticEdgeX(drag.seconds),
                                          roll->diagnosticYForMidi(drag.midi));
            const juce::Point<float> to(from.x + drag.dx, from.y + drag.dy);
            const auto before = shownHandles();
            const auto countsBefore = storedCounts();
            roll->mouseDown(event(from, from));
            const auto took = roll->diagnosticDraggingAnchor();
            roll->mouseDrag(event({ from.x + drag.dx * 0.5f, from.y + drag.dy * 0.5f }, from));
            roll->mouseDrag(event(to, from));
            const auto during = shownHandles();
            roll->mouseUp(event(to, from));
            roll->diagnosticRefresh();
            const auto after = shownHandles();
            auto countsAfter = storedCounts();
            // A note with no points of its own gets the ones it was
            // showing, and no more.
            auto added = false;
            for (const auto& [id, n] : countsAfter)
            {
                auto shownBefore = 0;
                for (const auto& handle : before) shownBefore += handle.note == id ? 1 : 0;
                const auto found = countsBefore.find(id);
                const auto was = found != countsBefore.end() ? found->second : std::size_t { 0 };
                if (n != was && !(was == 0 && id == drag.note
                                  && n <= static_cast<std::size_t>(std::max(shownBefore, 2))))
                    added = true;
            }
            const auto heldOk = took && sameExcept(before, during, drag.note, from, false);
            const auto afterOk = took && sameExcept(before, after, drag.note, from, true);
            heldStill = heldStill && heldOk;
            afterStill = afterStill && afterOk;
            nothingAdded = nothingAdded && !added;
            if (!heldOk || !afterOk || added)
                moved << " " << drag.note << "(" << drag.dx << "," << drag.dy << ")"
                      << (took ? "" : ":not-taken") << (heldOk ? "" : ":held")
                      << (afterOk ? "" : ":after") << (added ? ":added" : "");
            model->undo();
            roll->diagnosticRefresh();
        }
        // Far enough that ka's point passes a's own end, which ka had
        // been overruling: shown the moment the lines were recomputed
        // under the drag, it popped up under the pointer.  Nothing
        // comes or goes while a point is held.
        {
            const juce::Point<float> from(roll->diagnosticEdgeX(2.42), roll->diagnosticYForMidi(58.0f));
            const juce::Point<float> to(from.x + 30.0f, from.y);
            const auto before = shownHandles();
            roll->mouseDown(event(from, from));
            roll->mouseDrag(event({ from.x + 15.0f, from.y }, from));
            roll->mouseDrag(event(to, from));
            const auto during = shownHandles();
            roll->mouseUp(event(to, from));
            roll->diagnosticRefresh();
            const auto after = shownHandles();
            const auto still = sameExcept(before, during, "ka", from, false);
            auto aBefore = 0, aAfter = 0;
            for (const auto& handle : before) aBefore += handle.note == "a" ? 1 : 0;
            for (const auto& handle : after) aAfter += handle.note == "a" ? 1 : 0;
            report.add("far_drag_a_handles=" + juce::String(aBefore) + "->" + juce::String(aAfter)
                       + "_after_release");
            expect("nothing_comes_or_goes_while_a_point_is_held", still);
            model->undo();
            roll->diagnosticRefresh();
        }
        report.add("drags=" + juce::String(static_cast<int>(drags.size()))
                   + (moved.isEmpty() ? juce::String(",all_independent") : ",moved:" + moved));
        expect("dragging_one_point_moves_no_other_while_held", heldStill);
        expect("nor_once_it_is_let_go", afterStill);
        expect("and_no_point_is_added_anywhere", nothingAdded);

        // A bend that runs on past its note's end keeps its far points
        // where they are when one of its near points is moved: they
        // used to be pulled back to the note's end, reshaping its tail.
        {
            const juce::Point<float> from(roll->diagnosticEdgeX(0.1), roll->diagnosticYForMidi(60.0f));
            roll->mouseDown(event(from, from));
            roll->mouseDrag(event({ from.x, from.y - 10.0f }, from));
            roll->mouseDrag(event({ from.x, from.y - 20.0f }, from));
            roll->mouseUp(event({ from.x, from.y - 20.0f }, from));
            roll->diagnosticRefresh();
            const auto yaAfter = ownOf("ya");
            auto farKept = false;
            for (const auto& kept : yaAfter)
                farKept = farKept || (std::abs(kept.timeSeconds - 0.7) < 1.0e-9
                                      && near(kept.targetMidi, 61.0f, 1.0e-4f));
            report.add("ya_points_after=" + juce::String(static_cast<int>(yaAfter.size())));
            expect("a_point_past_the_note_end_stays_put", yaAfter.size() == 3 && farKept);
            model->undo();
            roll->diagnosticRefresh();
        }

        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandVibratoPresets(const juce::StringArray&, Session&)
{
    // The dropdown reads a preset line into the seven fields and
    // writes them back out again, and the saved list has to survive
    // that round trip -- including saving twice under one name, which
    // is asking to overwrite rather than to collect two.
    // Every shipped preset, so a typo in the list is caught here
    // rather than by someone choosing it and getting nothing.
    auto readsSeven = !PianoRollComponent::vibratoBuiltInPresets().isEmpty();
    for (const auto& entry : PianoRollComponent::vibratoBuiltInPresets())
    {
        const auto numbers = PianoRollComponent::vibratoPresetValues(entry);
        readsSeven = readsSeven && numbers.size() == 7;
        for (const auto& number : numbers)
            readsSeven = readsSeven && number.isNotEmpty()
                && number.containsOnly("-0123456789.");
    }
    const auto values = PianoRollComponent::vibratoPresetValues(
        PianoRollComponent::vibratoBuiltInPresets()[0]);
    readsSeven = readsSeven && values[0] == "65" && values[1] == "180"
        && values[2] == "35" && values[6] == "0";
    // The one asked for by name, which has to arrive intact.
    const auto mineShipped = PianoRollComponent::vibratoPresetValues(
        PianoRollComponent::vibratoBuiltInPresets()[3]);
    const auto shippedMine = mineShipped.size() == 7
        && mineShipped[0] == "77" && mineShipped[1] == "153"
        && mineShipped[2] == "35" && mineShipped[3] == "20"
        && mineShipped[4] == "7" && mineShipped[5] == "153"
        && mineShipped[6] == "13.7";

    const auto mine = juce::String::fromUTF8("我的颤音");
    const juce::StringArray first { "70", "150", "40", "10", "15", "0", "0" };
    const juce::StringArray second { "80", "140", "45", "10", "15", "0", "0" };
    const auto afterOne = PianoRollComponent::vibratoPresetsWith({}, mine, first);
    const auto afterTwo = PianoRollComponent::vibratoPresetsWith(
        afterOne, mine, second);
    const auto other = juce::String::fromUTF8("另一个");
    const auto afterOther = PianoRollComponent::vibratoPresetsWith(
        afterTwo, other, first);

    const auto count = [](const juce::String& saved)
    {
        auto lines = juce::StringArray::fromLines(saved);
        lines.removeEmptyStrings();
        return lines.size();
    };
    const auto roundTrip = PianoRollComponent::vibratoPresetValues(
        juce::StringArray::fromLines(afterTwo)[0]);
    const auto keptOne = count(afterOne) == 1;
    const auto replaced = count(afterTwo) == 1
        && roundTrip.size() == 7 && roundTrip[0] == "80" && roundTrip[2] == "45";
    const auto added = count(afterOther) == 2;
    // A name with no comma in it is not a preset, and must not be read
    // as one -- that is what an empty box looks like.
    const auto ignoresRubbish =
        PianoRollComponent::vibratoPresetValues("just a name").isEmpty();

    std::cout << "reads_seven=" << (readsSeven ? 1 : 0)
              << "|kept_one=" << (keptOne ? 1 : 0)
              << "|same_name_replaces=" << (replaced ? 1 : 0)
              << "|other_name_adds=" << (added ? 1 : 0)
              << "|ignores_a_bare_name=" << (ignoresRubbish ? 1 : 0)
              << "|ships_the_custom_one=" << (shippedMine ? 1 : 0)
              << std::endl;
    completeCommand(
        readsSeven && keptOne && replaced && added && ignoresRubbish
            && shippedMine ? 0 : 4);
}

static void commandFollowRule(const juce::StringArray&, Session&)
{
    // Repeating a phrase to tune it: the view must keep the whole
    // phrase in front of you.  Paging on the playhead alone threw the
    // start of it off the left-hand edge, and it had to be dragged
    // back to before the phrase could be heard a second time.
    constexpr auto viewWidth = 1600;
    constexpr auto margin = 58;
    // A phrase ending near the right edge -- the case that pages.
    const std::optional<juce::Range<int>> phrase(juce::Range<int>(944, 1544));
    const auto at = [&](int viewLeft, int playheadX,
                        std::optional<juce::Range<int>> run)
    {
        return MainComponent::followViewPosition(viewLeft, viewWidth,
                                                 playheadX, margin, run);
    };
    const auto wholePhraseVisible = [&](int viewLeft)
    {
        return phrase->getStart() >= viewLeft
            && phrase->getEnd() <= viewLeft + viewWidth;
    };

    // What the old rule did here, and still does with nothing
    // selected: page on the playhead, wherever that leaves the phrase.
    const auto unbounded = at(0, 1550, std::nullopt);
    const auto oldLosesTheStart = unbounded.has_value()
        && !wholePhraseVisible(*unbounded);

    // What it does now: whatever it decides, the phrase stays whole
    // in front of you.  Here it decides to do nothing at all, the
    // phrase already being in view -- which is the point.
    const auto bounded = at(0, 1550, phrase);
    const auto after = bounded ? *bounded : 0;
    const auto keepsPhrase = wholePhraseVisible(after);

    // And then nothing more, at any point in the phrase, however many
    // times it is played.
    auto settled = keepsPhrase;
    for (auto playhead = phrase->getStart();
         playhead <= phrase->getEnd() && settled; playhead += 25)
        settled = !at(after, playhead, phrase).has_value();

    // Scrolled away from it, it is fetched back -- once -- and then
    // left alone, so the holding still above is not simply never
    // moving.
    const auto fetched = at(2400, 1550, phrase);
    const auto fetchesItBack = fetched.has_value()
        && wholePhraseVisible(*fetched)
        && !at(*fetched, phrase->getEnd(), phrase).has_value();

    // Longer than the window: paged, or it could not be followed.
    const std::optional<juce::Range<int>> longRun(juce::Range<int>(0, 5000));
    const auto pagesWhenLong = at(0, viewWidth - 20, longRun).has_value();
    // Control: mid-window with nothing selected nothing moves, so the
    // paging above is the edge rather than a rule that always fires.
    const auto quietInTheMiddle = !at(0, viewWidth / 2, std::nullopt).has_value();

    std::cout << "old_rule_gives=" << (unbounded ? *unbounded : -1)
              << "|new_rule_gives=" << (bounded ? *bounded : -1)
              << "|old_loses_the_start=" << (oldLosesTheStart ? 1 : 0)
              << "|new_keeps_the_phrase=" << (keepsPhrase ? 1 : 0)
              << "|then_holds_still=" << (settled ? 1 : 0)
              << "|fetches_it_back=" << (fetchesItBack ? 1 : 0)
              << "|pages_when_longer=" << (pagesWhenLong ? 1 : 0)
              << "|quiet_in_the_middle=" << (quietInTheMiddle ? 1 : 0)
              << std::endl;
    completeCommand(
        oldLosesTheStart && keepsPhrase && settled && fetchesItBack
            && pagesWhenLong && quietInTheMiddle ? 0 : 4);
}

static void commandTrackSourcePitch(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_shared<MainComponent>();
    juce::Timer::callAfterDelay(100, [component, folder = juce::File(arguments[1].unquoted())]
    {
        component->diagnosticTrackSourcePitch(folder, [component](bool ok) { completeCommand(ok ? 0 : 4); });
    });
}

std::span<const Command> pitchCommands()
{
    static constexpr Command cases[] {
        { "--smoke-track-source-pitch", 1, commandTrackSourcePitch },
        { "--smoke-vibrato-bake", 1, commandVibratoBake },
        { "--smoke-flatten-pitch-line", 0, commandFlattenPitchLine },
        { "--smoke-native-pitch-seam", 0, commandNativePitchSeam },
        { "--smoke-native-pitch-points", 0, commandNativePitchPoints },
        { "--smoke-pitch-line", 0, commandPitchLine },
        { "--smoke-vibrato-end", 0, commandVibratoEnd },
        { "--smoke-shared-pitch-line", 0, commandSharedPitchLine },
        { "--smoke-vibrato-presets", 0, commandVibratoPresets },
        { "--smoke-follow-rule", 0, commandFollowRule },
    };
    return cases;
}
}
