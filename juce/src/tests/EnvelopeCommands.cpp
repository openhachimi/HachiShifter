#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../Pinyin.h"
#include "../backend/UtauRenderer.h"
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"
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
static void commandSpliceEnvelope(const juce::StringArray& arguments, Session&)
{
    // Splicing crossfades the overlap, and the roll has to draw that:
    // the later note's rise has to reach the instant the earlier one
    // stops sounding, and the earlier one's fall has to start where the
    // later one begins.  A note carrying a stored envelope -- which is
    // every note that has had a lyric typed into it -- must be shaped
    // the same way, or the splice is invisible and looks broken.
    I18n spliceStrings;
    ProjectModel spliceProject;
    juce::String spliceError;
    if (!spliceProject.load(juce::File(arguments[1].unquoted()), spliceError))
    {
        std::cout << "loaded=0|error=" << spliceError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent spliceRoll(spliceProject, spliceStrings);
    spliceRoll.setBounds(0, 0, 1600, 900);
    spliceRoll.resized();
    spliceRoll.diagnosticRefresh();
    // Find a touching pair, which is all a splice can join.
    const auto notesOf = [&] { return spliceRoll.diagnosticNotes(); };
    auto pair = std::size_t(0);
    {
        const auto drawn = notesOf();
        for (std::size_t index = 1; index < drawn.size(); ++index)
            if (std::abs(drawn[index - 1].end - drawn[index].start) < 0.002
                && drawn[index].soundingStart < drawn[index - 1].soundingEnd)
            { pair = index; break; }
    }
    if (pair == 0)
    {
        std::cout << "no_touching_pair_with_overlap" << std::endl;
        completeCommand(3);
        return;
    }
    const auto laterId = notesOf()[pair].id;

    // The rise of the later note, and the fall of the earlier one.
    // Keep the snapshot alive: it comes back by value, and a reference
    // reaching into the temporary dangles.
    const auto riseEnd = [&](std::size_t index)
    {
        const auto drawn = notesOf();
        const auto& points = drawn[index].envelope;
        return points.size() >= 2 ? points[1].timeSeconds : -1.0;
    };
    const auto fallStart = [&](std::size_t index)
    {
        const auto drawn = notesOf();
        const auto& points = drawn[index].envelope;
        return points.size() >= 2
            ? points[points.size() - 2].timeSeconds : -1.0;
    };
    const auto measure = [&](bool stored)
    {
        // Either shape the notes carry their own envelope or they do
        // not; both have to answer to a splice.
        for (std::size_t index = pair - 1; index <= pair; ++index)
        {
            const auto id = notesOf()[index].id;
            if (stored)
                spliceProject.setNoteAmplitudeEnvelope(id,
                    { { 0.0, -60.0f }, { 0.015, 0.0f },
                      { 0.30, 0.0f }, { 0.35, -60.0f } });
            else
                spliceProject.setNoteAmplitudeEnvelope(id, {});
        }
        spliceProject.setNotesUtauSplice({ laterId }, false);
        spliceRoll.diagnosticRefresh();
        const auto beforeRise = riseEnd(pair);
        const auto beforeFall = fallStart(pair - 1);
        spliceProject.setNotesUtauSplice({ laterId }, true);
        spliceRoll.diagnosticRefresh();
        const auto afterRise = riseEnd(pair);
        const auto afterFall = fallStart(pair - 1);
        // Where they have to land: the two instants the overlap runs
        // between, each read against its own note's start.
        const auto drawn = notesOf();
        const auto wantRise = drawn[pair - 1].soundingEnd - drawn[pair].start;
        const auto wantFall = drawn[pair].soundingStart - drawn[pair - 1].start;
        const auto risen = std::abs(afterRise - wantRise) < 1.0e-6;
        const auto fell = std::abs(afterFall - wantFall) < 1.0e-6;
        std::cout << (stored ? "  stored " : "  default")
                  << " rise " << juce::String(beforeRise, 4)
                  << " -> " << juce::String(afterRise, 4)
                  << " (want " << juce::String(wantRise, 4) << ")"
                  << "   fall " << juce::String(beforeFall, 4)
                  << " -> " << juce::String(afterFall, 4)
                  << " (want " << juce::String(wantFall, 4) << ")"
                  << std::endl;
        return risen && fell
            && std::abs(afterRise - beforeRise) > 1.0e-6
            && std::abs(afterFall - beforeFall) > 1.0e-6;
    };

    const auto defaultShaped = measure(false);
    const auto storedShaped = measure(true);
    std::cout << "pair=" << pair
              << "|default_crossfades=" << (defaultShaped ? 1 : 0)
              << "|stored_crossfades=" << (storedShaped ? 1 : 0)
              << std::endl;
    completeCommand(defaultShaped && storedShaped ? 0 : 4);
}

static void commandLaneMarquee(const juce::StringArray& arguments, Session&)
{
    // A lane along the bottom still leaves the roll above it, and
    // notes are selected there the ordinary way.  The flag lane did
    // not start a marquee at all, so notes could not be picked while
    // it was open -- which is how a curve gets put on one.
    I18n marqueeStrings;
    ProjectModel marqueeProject;
    juce::String marqueeError;
    if (!marqueeProject.load(juce::File(arguments[1].unquoted()), marqueeError))
    {
        std::cout << "loaded=0|error=" << marqueeError << std::endl;
        completeCommand(3);
        return;
    }
    PianoRollComponent marqueeRoll(marqueeProject, marqueeStrings);
    marqueeRoll.setBounds(0, 0, 1600, 900);
    marqueeRoll.resized();
    marqueeRoll.diagnosticRefresh();

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto press = [&](juce::Point<float> at, juce::Point<float> from,
                           bool dragged)
    {
        return juce::MouseEvent(source, at, juce::ModifierKeys::leftButtonModifier,
            juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
            &marqueeRoll, &marqueeRoll, juce::Time::getCurrentTime(), from,
            juce::Time::getCurrentTime(), 1, dragged);
    };
    // A box over the first few notes, drawn well above the lane so it
    // is the roll being swept and not the lane being edited.
    const auto drawn = marqueeRoll.diagnosticNotes();
    const auto lane = marqueeRoll.flagLaneBounds();
    const auto sweep = [&](PianoRollComponent::Tool tool)
    {
        marqueeRoll.setTool(tool);
        marqueeRoll.clearNoteSelection();
        const juce::Point<float> from(60.0f, 8.0f);
        const juce::Point<float> to(
            marqueeRoll.diagnosticEdgeX(drawn[2].end) + 12.0f,
            std::max(20.0f, lane.getY() - 20.0f));
        marqueeRoll.mouseDown(press(from, from, false));
        marqueeRoll.mouseDrag(press(to, from, true));
        marqueeRoll.mouseUp(press(to, from, true));
        return static_cast<int>(marqueeRoll.selectedNoteIds().size());
    };

    // A band drawn wholly inside one note's own block picks that note
    // and nothing else.  noteHits carry the sounding stretch, which
    // reaches back over the note before, so going by that caught the
    // next note too -- every single-note band grabbed two.
    auto bandTakesOne = true;
    auto worstCaught = 0;
    auto worstAt = -1;
    {
        marqueeRoll.setTool(PianoRollComponent::Tool::note);
        for (int k = 0; k + 1 < static_cast<int>(drawn.size()) && k < 40; ++k)
        {
            marqueeRoll.clearNoteSelection();
            const auto left = marqueeRoll.diagnosticEdgeX(drawn[k].start) + 1.0f;
            // A whisker inside k, nowhere near k+1's own block.
            const auto right = std::max(left + 2.0f,
                marqueeRoll.diagnosticEdgeX(drawn[k].end) - 1.0f);
            const juce::Point<float> from(left, 8.0f);
            const juce::Point<float> to(right,
                std::max(20.0f, lane.getY() - 20.0f));
            marqueeRoll.mouseDown(press(from, from, false));
            marqueeRoll.mouseDrag(press(to, from, true));
            marqueeRoll.mouseUp(press(to, from, true));
            const auto here =
                static_cast<int>(marqueeRoll.selectedNoteIds().size());
            if (here > worstCaught) { worstCaught = here; worstAt = k; }
            bandTakesOne = bandTakesOne && here == 1;
        }
    }
    const auto withNote = sweep(PianoRollComponent::Tool::note);
    const auto withPoints = sweep(PianoRollComponent::Tool::points);
    const auto withAmplitude = sweep(PianoRollComponent::Tool::amplitude);
    const auto withFlag = sweep(PianoRollComponent::Tool::flagCurve);
    // The note tool is the reference: whatever it catches, the lane
    // tools have to catch as well.
    const auto caught = withNote > 0;
    const auto lanesAgree = withAmplitude == withNote && withFlag == withNote
        && withPoints == withNote;
    std::cout << "one_note_band_catches=" << worstCaught
              << "@note" << worstAt
              << "|a_band_inside_one_note_takes_one=" << (bandTakesOne ? 1 : 0)
              << "|notes=" << drawn.size()
              << "|note_tool=" << withNote
              << "|points=" << withPoints
              << "|amplitude=" << withAmplitude
              << "|flag_curve=" << withFlag
              << "|marquee_catches_notes=" << (caught ? 1 : 0)
              << "|every_lane_tool_agrees=" << (lanesAgree ? 1 : 0)
              << std::endl;
    completeCommand(caught && lanesAgree && bandTakesOne ? 0 : 4);
}

static void commandFlagLane(const juce::StringArray& arguments, Session&)
{
    // The lane maps g to a fixed -50..+50 scale, and a handle has to
    // land back on the value it was dropped at.  Then a picture, since
    // a round-trip says nothing about whether anything was drawn.
    I18n flagStrings;
    ProjectModel flagProject;
    juce::String flagError;
    if (!flagProject.load(juce::File(arguments[1].unquoted()), flagError))
    {
        std::cout << "loaded=0|error=" << flagError << std::endl;
        completeCommand(3);
        return;
    }
    HachiLookAndFeel flagLookAndFeel;
    juce::LookAndFeel::setDefaultLookAndFeel(&flagLookAndFeel);
    PianoRollComponent flagRoll(flagProject, flagStrings);
    flagRoll.setBounds(0, 0, 1100, 620);
    flagRoll.resized();
    flagRoll.setTool(PianoRollComponent::Tool::flagCurve);

    // Round trip through the lane's own mapping.
    auto worstRoundTrip = 0.0f;
    for (const auto value : { -50.0f, -37.5f, -12.0f, 0.0f, 8.0f, 25.0f, 50.0f })
        worstRoundTrip = std::max(worstRoundTrip, std::abs(
            flagRoll.flagValueFromLaneY(flagRoll.flagLaneY(value)) - value));
    // Out of range is pinned, not wrapped.
    const auto pinnedHigh = flagRoll.flagValueFromLaneY(
        flagRoll.flagLaneY(400.0f));
    const auto pinnedLow = flagRoll.flagValueFromLaneY(
        flagRoll.flagLaneY(-400.0f));
    // Higher g sits higher in the lane.
    const auto risesUpward = flagRoll.flagLaneY(40.0f) < flagRoll.flagLaneY(-40.0f);

    // Give a note a curve and photograph the strip.
    const auto trackId = flagProject.snapshot().tracks.front().id;
    flagProject.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
    flagProject.setTrackUtauMode(trackId, UtauMode::jie);
    const auto notes = flagProject.snapshot().tracks.front().clips.front().notes;
    std::vector<juce::String> ids;
    for (std::size_t index = 0; index < std::min<std::size_t>(3, notes.size()); ++index)
        ids.push_back(notes[index].id);
    flagProject.setNotesUtauFlagCurveEnabled(ids, true);
    // The stretch-algorithm picker belongs to the non-UTAU algorithms:
    // in any UTAU mode the stretching is the resampler's own, and the
    // control has nothing to say.  Every UTAU picker item hides it,
    // every other one shows it -- checked over the whole list, so a
    // mode added later cannot quietly leave it on screen.
    auto stretchHiddenInUtau = true;
    for (int item = 1; item <= 9; ++item)
    {
        const auto isUtau = utauModeForPickerItem(item).has_value();
        stretchHiddenInUtau = stretchHiddenInUtau
            && (isUtau == (item >= 7 && item <= 9));
    }
    // Turning the switch on writes nothing: the lane draws the
    // starting line itself, for whichever flag is on show.  Seeding a
    // curve here as well gave g -- alone among the seventeen -- two
    // handles at the note's own start and end, and made a note count
    // as carrying a curve before anything had been drawn.
    auto switchWritesNothing = !ids.empty();
    // Held in a local: snapshot() hands back a value, and .front() is a
    // call, so a range-for over the chain reads a temporary that has
    // already gone.
    const auto afterSwitch = flagProject.snapshot();
    for (const auto& note : afterSwitch.tracks.front().clips.front().notes)
        if (std::find(ids.begin(), ids.end(), note.id) != ids.end())
            switchWritesNothing = switchWritesNothing
                && note.utauFlagCurveEnabled
                && note.utauFlagCurves.empty();
    {
        // And every flag, g included, opens with the one handle.
        flagRoll.diagnosticRefresh();
        const auto note = flagProject.snapshot().tracks.front()
                              .clips.front().notes.front();
        for (const auto& kind : flagCurveKinds())
        {
            flagRoll.setFlagLaneFlag(kind.flag);
            switchWritesNothing = switchWritesNothing
                && flagRoll.flagLaneCurveFor(note).size() == 1;
        }
        flagRoll.setFlagLaneFlag("g");
        // What a note looks like the moment the switch goes on.
        const auto freshShot = flagRoll.createComponentSnapshot(
            flagRoll.flagLaneBounds().toNearestInt().withWidth(760),
            true, 2.0f);
        juce::File freshFile(juce::File(arguments[2].unquoted())
            .getSiblingFile(juce::File(arguments[2].unquoted())
                .getFileNameWithoutExtension() + "-fresh.png"));
        freshFile.deleteFile();
        juce::PNGImageFormat freshPng;
        std::unique_ptr<juce::FileOutputStream> freshStream(
            freshFile.createOutputStream());
        if (freshStream != nullptr)
            freshPng.writeImageToStream(freshShot, *freshStream);
    }
    if (!ids.empty())
        flagProject.setNoteUtauFlagCurve(ids.front(), "g",
            { { 0.0, -30.0f, PitchCurveShape::linear },
              { 0.12, -30.0f, PitchCurveShape::linear },
              { 0.30, 42.0f, PitchCurveShape::easeIn },
              { 0.45, 10.0f, PitchCurveShape::smooth } });
    flagRoll.diagnosticRefresh();
    // The switch sits at the top right of the lane, inside it, clear of
    // the heading that names the flag.  In the window the lane is the
    // visible area, so that is the right of the screen; here, with no
    // viewport, it is the right of the whole canvas.
    const auto laneBox = flagRoll.flagLaneBounds();
    const auto switchBox = flagRoll.flagLaneSwitchBounds();
    const auto switchPlaced = laneBox.contains(switchBox)
        && switchBox.getRight() > laneBox.getRight() - 12.0f
        && switchBox.getY() < laneBox.getY() + 28.0f
        && switchBox.getWidth() > 40.0f;
    // Two pictures: the curve at the left end, the switch at the right.
    const auto lane = laneBox.toNearestInt().withWidth(760);
    const auto shot = flagRoll.createComponentSnapshot(lane, true, 2.0f);
    {
        auto corner = laneBox.toNearestInt();
        corner = corner.withTrimmedLeft(corner.getWidth() - 420)
                       .withHeight(60);
        const auto cornerShot = flagRoll.createComponentSnapshot(
            corner, true, 2.0f);
        juce::File cornerFile(juce::File(arguments[2].unquoted())
            .getSiblingFile(juce::File(arguments[2].unquoted())
                .getFileNameWithoutExtension() + "-switch.png"));
        cornerFile.deleteFile();
        juce::PNGImageFormat cornerPng;
        std::unique_ptr<juce::FileOutputStream> cornerStream(
            cornerFile.createOutputStream());
        if (cornerStream != nullptr)
            cornerPng.writeImageToStream(cornerShot, *cornerStream);
    }
    juce::File out(arguments[2].unquoted());
    out.deleteFile();
    juce::PNGImageFormat png;
    std::unique_ptr<juce::FileOutputStream> stream(out.createOutputStream());
    const auto written = stream != nullptr && png.writeImageToStream(shot, *stream);
    stream.reset();
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);

    // What the handle's right-click menu offers, and what each item
    // does to the curve.  The menu itself needs a window; these are
    // the decisions and the results, which do not.
    const auto onlyOne = PianoRollComponent::flagPointMenuState(1, 12.0f);
    const auto several = PianoRollComponent::flagPointMenuState(4, 12.0f);
    const auto atDefault = PianoRollComponent::flagPointMenuState(4, 0.0f);
    const auto menuRule = !onlyOne.canDelete && several.canDelete
        && several.canReset && !atDefault.canReset && onlyOne.canReset;

    const auto curveOf = [&]
    {
        return flagCurvePointsFor(flagProject.snapshot().tracks.front()
                                      .clips.front().notes.front(), "g");
    };
    const auto noteId = flagProject.snapshot().tracks.front()
        .clips.front().notes.front().id;
    const auto edit = [&](std::function<void(std::vector<FlagCurvePoint>&)> change)
    {
        auto points = curveOf();
        change(points);
        flagProject.setNoteUtauFlagCurve(noteId, "g", std::move(points));
        return curveOf();
    };
    // Typed straight in, including a value past what the engine takes.
    const auto typed = edit([](auto& points) { points[1].value = 900.0f; });
    const auto clamped = typed.size() == 4
        && std::abs(typed[1].value - 50.0f) < 1.0e-3f;
    const auto reset = edit([](auto& points)
        { points[1].value = PianoRollComponent::flagCurveDefault; });
    const auto wentBack = reset.size() == 4 && std::abs(reset[1].value) < 1.0e-4f;
    const auto removed = edit([](auto& points)
        { points.erase(points.begin() + 1); });
    const auto deleted = removed.size() == 3
        && std::abs(removed[1].timeSeconds - 0.30) < 1.0e-6;


    const auto stored = flagCurvePointsFor(
        flagProject.snapshot().tracks.front().clips.front().notes.front(), "g");
    // stored is what the edits above left behind, not the drawn curve.
    const auto kept = stored.size() == 3;
    // Every flag the lane offers, its range, and the scale it draws
    // on.  The ranges are the engine's own clamps: if one drifts, a
    // handle can be dropped somewhere that will not be rendered.
    auto rangesHold = true;
    juce::StringArray offered;
    for (const auto& kind : flagCurveKinds())
    {
        offered.add(kind.flag);
        flagRoll.setFlagLaneFlag(kind.flag);
        if (flagRoll.flagLaneFlag() != juce::String(kind.flag))
        { rangesHold = false; continue; }
        // The scale has to map that flag's own ends, and pin beyond.
        const auto low = flagRoll.flagValueFromLaneY(
            flagRoll.flagLaneY(kind.minimum));
        const auto high = flagRoll.flagValueFromLaneY(
            flagRoll.flagLaneY(kind.maximum));
        const auto past = flagRoll.flagValueFromLaneY(
            flagRoll.flagLaneY(kind.maximum + 500.0f));
        rangesHold = rangesHold && std::abs(low - kind.minimum) < 0.05f
            && std::abs(high - kind.maximum) < 0.05f
            && std::abs(past - kind.maximum) < 0.05f
            && flagRoll.flagLaneY(kind.maximum) < flagRoll.flagLaneY(kind.minimum);
        // And the model must refuse to store a value outside it.
        if (!ids.empty())
        {
            flagProject.setNoteUtauFlagCurve(ids.front(), kind.flag,
                { { 0.0, kind.maximum + 900.0f }, { 0.2, kind.minimum - 900.0f } });
            const auto back = flagCurvePointsFor(
                flagProject.snapshot().tracks.front().clips.front().notes.front(),
                kind.flag);
            rangesHold = rangesHold && back.size() == 2
                && std::abs(back[0].value - kind.maximum) < 1.0e-3f
                && std::abs(back[1].value - kind.minimum) < 1.0e-3f;
            flagProject.setNoteUtauFlagCurve(ids.front(), kind.flag, {});
        }
    }
    // One flag's curve does not disturb another's.
    auto independent = false;
    if (!ids.empty())
    {
        flagProject.setNoteUtauFlagCurve(ids.front(), "g",
            { { 0.0, 10.0f }, { 0.3, -10.0f } });
        flagProject.setNoteUtauFlagCurve(ids.front(), "Mt",
            { { 0.0, 60.0f }, { 0.4, -60.0f }, { 0.5, 0.0f } });
        const auto note = flagProject.snapshot().tracks.front()
                              .clips.front().notes.front();
        const auto gPoints = flagCurvePointsFor(note, "g");
        const auto tension = flagCurvePointsFor(note, "Mt");
        flagProject.setNoteUtauFlagCurve(ids.front(), "Mt", {});
        const auto after = flagProject.snapshot().tracks.front()
                               .clips.front().notes.front();
        independent = gPoints.size() == 2 && tension.size() == 3
            && flagCurvePointsFor(after, "Mt").empty()
            && flagCurvePointsFor(after, "g").size() == 2;
    }
    // Switching to a flag that has no curve stored still gives every
    // enabled note a flat line to take hold of -- with only the seeded
    // one drawable, the lane looked empty for sixteen of seventeen
    // flags and said the switch was off when it was on.
    auto everyFlagDrawable = true;
    if (!ids.empty())
    {
        // A note with the switch on and nothing drawn yet: this is
        // what every flag but the seeded one looked like.
        auto note = flagProject.snapshot().tracks.front()
                        .clips.front().notes.front();
        note.utauFlagCurves.clear();
        for (const auto& kind : flagCurveKinds())
        {
            flagRoll.setFlagLaneFlag(kind.flag);
            const auto shown = flagRoll.flagLaneCurveFor(note);
            const auto resting = kind.minimum > 0.0f ? kind.minimum
                               : kind.maximum < 0.0f ? kind.maximum : 0.0f;
            // One handle, at the end of what the flag reaches, resting
            // where that flag does nothing.
            const auto [spanFrom, spanTo] = flagRoll.flagLaneSpanFor(note);
            juce::ignoreUnused(spanFrom);
            everyFlagDrawable = everyFlagDrawable && shown.size() == 1
                && std::abs(shown.front().value - resting) < 1.0e-3f
                && std::abs(shown.front().timeSeconds - spanTo) < 1.0e-9;
        }
        // And a note without the switch has nothing, whatever the flag.
        auto bare = note;
        bare.utauFlagCurveEnabled = false;
        everyFlagDrawable = everyFlagDrawable
            && flagRoll.flagLaneCurveFor(bare).empty();
    }
    // Every handle answers a click where it is drawn -- the last one
    // included.  A note in a phrase stops sounding a preutterance
    // minus an overlap before its written end, so its last handle is
    // drawn at that edge; the hit test used to look for it at the
    // written end instead, tens of pixels to the right, and it could
    // not be picked up or moved at all.
    auto lastHandleMoves = true;
    juce::String handleReport;
    if (ids.size() >= 2 && arguments.size() >= 5)
    {
        flagProject.setTrackVoicebankDirectory(trackId,
            juce::File(arguments[3].unquoted()));
        for (int index = 0; index < 2; ++index)
            flagProject.setNoteLabel(ids[static_cast<std::size_t>(index)],
                                     arguments[4].unquoted());
        // The gap is a span of time; it takes a working zoom to be a
        // number of pixels worth missing by.
        flagRoll.setPixelsPerSecond(600.0f);
        flagRoll.resized();
        flagRoll.setFlagLaneFlag("g");
        flagProject.setNoteUtauFlagCurve(ids.front(), "g", {});
        flagRoll.diagnosticRefresh();
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto press = [&](juce::Point<float> at, juce::Point<float> from,
                               bool dragged)
        {
            return juce::MouseEvent(source, at,
                juce::ModifierKeys::leftButtonModifier,
                juce::MouseInputSource::defaultPressure,
                0.0f, 0.0f, 0.0f, 0.0f, &flagRoll, &flagRoll,
                juce::Time::getCurrentTime(), from,
                juce::Time::getCurrentTime(), 1, dragged);
        };
        const auto drawnAtSeconds = flagRoll.flagLaneCurveFor(
            flagProject.snapshot().tracks.front().clips.front()
                .notes.front()).front().timeSeconds;
        const auto stored = [&](int index)
        {
            const auto points = flagCurvePointsFor(
                flagProject.snapshot().tracks.front().clips.front()
                    .notes.front(), "g");
            return index < static_cast<int>(points.size())
                ? points[static_cast<std::size_t>(index)].value : 0.0f;
        };
        // How far the drawn place is from where the hit test used to
        // look: the gap that made this unreachable.
        const auto drawnAt = flagRoll.diagnosticFlagHandleCentre(ids.front(), 0);
        auto writtenEndX = drawnAt.x;
        for (const auto& entry : flagRoll.diagnosticNotes())
            if (entry.id == ids.front())
                writtenEndX = flagRoll.diagnosticEdgeX(entry.end);
        // Where the old hit test looked, against where it is drawn.
        const auto handleGap = writtenEndX - drawnAt.x;
        // A note starts with the one handle, at its end.
        lastHandleMoves = lastHandleMoves
            && flagRoll.flagLaneCurveFor(
                   flagProject.snapshot().tracks.front().clips.front()
                       .notes.front()).size() == 1;
        for (const auto wanted : { 30.0f, -20.0f })
        {
            const auto from = flagRoll.diagnosticFlagHandleCentre(
                ids.front(), 0);
            // Sideways as well as up, to show the lone handle keeps its
            // place: on its own it is the note's level, and sliding it
            // along would say nothing while taking it off the end.
            const juce::Point<float> to(from.x - 60.0f,
                                        flagRoll.flagLaneY(wanted));
            flagRoll.mouseDown(press(from, from, false));
            flagRoll.mouseDrag(press(to, from, true));
            flagRoll.mouseUp(press(to, from, true));
            const auto after = flagCurvePointsFor(
                flagProject.snapshot().tracks.front().clips.front()
                    .notes.front(), "g");
            lastHandleMoves = lastHandleMoves && after.size() == 1
                && std::abs(after.front().value - wanted) < 1.5f
                && std::abs(after.front().timeSeconds
                            - drawnAtSeconds) < 1.0e-9
                // One point reads as that value the whole way along.
                && std::abs(flagCurveValueAt(after, 0.0) - wanted) < 1.5f
                && std::abs(flagCurveValueAt(after, 900.0) - wanted) < 1.5f;
            handleReport += " level=" + juce::String(stored(0), 1);
        }
        handleReport += " drawn_x=" + juce::String(drawnAt.x, 1)
            + " written_end_x=" + juce::String(writtenEndX, 1)
            + " gap_px=" + juce::String(handleGap, 1);

        // A handle beyond the sounding end -- a curve drawn before the
        // note's neighbour moved, say -- is drawn at the edge, and has
        // to answer a click there rather than at its own time.
        {
            const auto note = flagProject.snapshot().tracks.front()
                                  .clips.front().notes.front();
            flagProject.setNoteUtauFlagCurve(ids.front(), "g",
                { { note.durationSeconds + 0.20, 12.0f } });
            flagRoll.diagnosticRefresh();
            const auto strandedAt =
                flagRoll.diagnosticFlagHandleCentre(ids.front(), 0);
            const auto ownTimeX = flagRoll.diagnosticEdgeX(
                note.startSeconds + note.durationSeconds + 0.20);
            const juce::Point<float> to(strandedAt.x,
                                        flagRoll.flagLaneY(-40.0f));
            flagRoll.mouseDown(press(strandedAt, strandedAt, false));
            flagRoll.mouseDrag(press(to, strandedAt, true));
            flagRoll.mouseUp(press(to, strandedAt, true));
            const auto after = flagCurvePointsFor(
                flagProject.snapshot().tracks.front().clips.front()
                    .notes.front(), "g");
            lastHandleMoves = lastHandleMoves
                // and it really was drawn somewhere else, or this
                // would pass without the clamp
                && ownTimeX - strandedAt.x > 12.0f
                && after.size() == 1
                && std::abs(after.front().value + 40.0f) < 1.5f;
            handleReport += " stranded_gap_px="
                + juce::String(ownTimeX - strandedAt.x, 1)
                + " stranded=" + juce::String(
                    after.empty() ? 0.0f : after.front().value, 1);
        }

        // The consonant is drawn ahead of the note, at negative times.
        // A normal flag reaches it, so a click there has to land on it
        // -- measuring the editable stretch from the note's own start
        // left the whole consonant untouchable.
        {
            // The first note starts at zero, so nothing can sound
            // ahead of it and it has no consonant of its own.
            flagProject.setNoteUtauFlagCurve(ids.front(), "g", {});
            flagRoll.diagnosticRefresh();
            const auto second = flagProject.snapshot().tracks.front()
                                    .clips.front().notes[1];
            const auto [from, to] = flagRoll.flagLaneSpanFor(second);
            juce::ignoreUnused(to);
            // A quarter of the way in, well clear of the stretch the
            // note before still has a claim on.
            const auto at = from * 0.25;
            const auto plot = flagRoll.flagLanePlotBounds();
            const juce::Point<float> click(
                flagRoll.diagnosticEdgeX(second.startSeconds + at),
                plot.getCentreY());
            flagRoll.mouseDown(press(click, click, false));
            flagRoll.mouseUp(press(click, click, false));
            auto landed = false;
            for (const auto& point : flagCurvePointsFor(
                     flagProject.snapshot().tracks.front().clips.front()
                         .notes[1], "g"))
                if (std::abs(point.timeSeconds - at) < 0.005) landed = true;
            lastHandleMoves = lastHandleMoves && from < -0.05 && landed;
            handleReport += " consonant_from=" + juce::String(from, 4)
                + " added_at=" + juce::String(at, 4)
                + " landed=" + juce::String(landed ? 1 : 0);
            flagProject.setNoteUtauFlagCurve(
                flagProject.snapshot().tracks.front().clips.front()
                    .notes[1].id, "g", {});
        }
        flagProject.setNoteUtauFlagCurve(ids.front(), "g", {});
        flagRoll.setPixelsPerSecond(140.0f);
        flagRoll.resized();
        flagRoll.diagnosticRefresh();
    }
    // "Reset linear flags": offered when any chosen note has the
    // switch on and something drawn, and it drops the curves on those
    // notes only.  A note with the switch off keeps what it is holding
    // -- it is not showing a curve to reset, and turning the switch
    // back on has to bring it back.
    auto resetRule = true;
    juce::String resetReport;
    juce::String pointResetReport;
    auto laneResetRule = true;
    juce::String laneResetReport;
    if (ids.size() >= 3)
    {
        const auto curvesOn = [&](const juce::String& id)
        {
            // Same reason: keep the snapshot alive while it is read.
            const auto snap = flagProject.snapshot();
            for (const auto& note : snap.tracks.front().clips.front().notes)
                if (note.id == id) return note.utauFlagCurves.size();
            return std::size_t{};
        };
        const auto lay = [&](const juce::String& id)
        {
            flagProject.setNoteUtauFlagCurve(id, "g",
                { { 0.0, 12.0f }, { 0.2, -8.0f } });
            flagProject.setNoteUtauFlagCurve(id, "Mt",
                { { 0.0, 40.0f } });
        };
        for (int index = 0; index < 3; ++index)
            flagProject.setNotesUtauFlagCurveEnabled(
                { ids[static_cast<std::size_t>(index)] }, true);
        lay(ids[0]);
        lay(ids[1]);
        // ids[2] has the switch on and nothing drawn.
        flagProject.setNoteUtauFlagCurve(ids[2], "g", {});
        // The roll answers from its own copy of the project, which the
        // app refreshes on every change and a test has to ask for.
        flagRoll.diagnosticRefresh();

        // Nothing drawn anywhere -> nothing to reset.
        resetRule = resetRule && !flagRoll.flagResetAvailable({ ids[2] });
        // Something drawn -> offered.
        resetRule = resetRule && flagRoll.flagResetAvailable({ ids[0] });

        // Switch off on ids[1], curves kept: it is no longer showing
        // one, so on its own there is nothing to reset...
        flagProject.setNotesUtauFlagCurveEnabled({ ids[1] }, false);
        flagRoll.diagnosticRefresh();
        resetRule = resetRule && curvesOn(ids[1]) == 2
            && !flagRoll.flagResetAvailable({ ids[1] })
            // ...but mixed with a switched-on note it is still offered.
            && flagRoll.flagResetAvailable({ ids[0], ids[1], ids[2] });

        resetReport = " pre0=" + juce::String((int)curvesOn(ids[0]))
            + " pre1=" + juce::String((int)curvesOn(ids[1]))
            + " avail0=" + juce::String(
                flagRoll.flagResetAvailable({ ids[0] }) ? 1 : 0)
            + " avail1=" + juce::String(
                flagRoll.flagResetAvailable({ ids[1] }) ? 1 : 0)
            + " avail2=" + juce::String(
                flagRoll.flagResetAvailable({ ids[2] }) ? 1 : 0);
        flagProject.resetNotesUtauFlagCurves({ ids[0], ids[1], ids[2] });
        flagRoll.diagnosticRefresh();
        resetReport += " on=" + juce::String((int)curvesOn(ids[0]))
            + " off_kept=" + juce::String((int)curvesOn(ids[1]))
            + " bare=" + juce::String((int)curvesOn(ids[2]));
        resetRule = resetRule
            // the switched-on note is back to nothing drawn
            && curvesOn(ids[0]) == 0
            // the switched-off note kept every curve it held
            && curvesOn(ids[1]) == 2
            && curvesOn(ids[2]) == 0
            // and with nothing left drawn it stops being offered
            && !flagRoll.flagResetAvailable({ ids[0], ids[2] });
        // One undoable step: the curves come back whole.
        flagProject.undo();
        resetRule = resetRule && curvesOn(ids[0]) == 2;
        flagProject.redo();
        resetRule = resetRule && curvesOn(ids[0]) == 0;

        flagProject.setNotesUtauFlagCurveEnabled({ ids[1] }, true);
        flagProject.resetNotesUtauFlagCurves({ ids[1] });
        flagRoll.diagnosticRefresh();
        // "Reset this note's <flag>" from the handle menu: only the
        // flag on show, only this note.  The lane's other curves and
        // the other notes keep what they have.
        {
            lay(ids[0]);
            lay(ids[1]);
            flagRoll.setFlagLaneFlag("g");
            flagRoll.diagnosticRefresh();
            const auto countFor = [&](const juce::String& id,
                                      const juce::String& flag)
            {
                const auto snap = flagProject.snapshot();
                for (const auto& note : snap.tracks.front().clips.front().notes)
                    if (note.id == id)
                        return flagCurvePointsFor(note, flag).size();
                return std::size_t{};
            };
            resetRule = resetRule
                && flagRoll.flagResetAvailableForNote(ids[0])
                // nothing drawn on this flag -> nothing to reset
                && !flagRoll.flagResetAvailableForNote(ids[2]);
            // What the menu item does.
            flagProject.setNoteUtauFlagCurve(ids[0], "g", {});
            flagRoll.diagnosticRefresh();
            resetRule = resetRule
                // this note's g is back to the starting handle
                && countFor(ids[0], "g") == 0
                && flagRoll.flagLaneCurveFor(
                       flagProject.snapshot().tracks.front().clips.front()
                           .notes.front()).size() == 1
                // its other flag is untouched
                && countFor(ids[0], "Mt") == 1
                // and so is the same flag on the note beside it
                && countFor(ids[1], "g") == 2
                // with g gone the item stops being offered for it
                && !flagRoll.flagResetAvailableForNote(ids[0]);
            pointResetReport = " g=" + juce::String((int)countFor(ids[0], "g"))
                + " Mt=" + juce::String((int)countFor(ids[0], "Mt"))
                + " neighbour_g=" + juce::String((int)countFor(ids[1], "g"));
            flagProject.setNoteUtauFlagCurve(ids[0], "Mt", {});
            flagProject.setNoteUtauFlagCurve(ids[1], "g", {});
            flagProject.setNoteUtauFlagCurve(ids[1], "Mt", {});
            flagRoll.diagnosticRefresh();
        }
        // The switch button: left picks the flag, right opens the
        // flag's own menu, whose one item resets that flag across
        // every note on show.  Notes with the switch off are not
        // touched, and the other flags are not touched.
        {
            lay(ids[0]);
            lay(ids[1]);
            lay(ids[2]);
            flagProject.setNotesUtauFlagCurveEnabled({ ids[2] }, false);
            flagRoll.setFlagLaneFlag("g");
            flagRoll.diagnosticRefresh();
            const auto countFor = [&](const juce::String& id,
                                      const juce::String& flag)
            {
                const auto snap = flagProject.snapshot();
                for (const auto& note : snap.tracks.front().clips.front().notes)
                    if (note.id == id)
                        return flagCurvePointsFor(note, flag).size();
                return std::size_t{};
            };
            // Both buttons used to land on the flag picker; only the
            // left one does now.
            const auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto at = flagRoll.flagLaneSwitchBounds().getCentre();
            const auto rightClick = juce::MouseEvent(source, at,
                juce::ModifierKeys::rightButtonModifier,
                juce::MouseInputSource::defaultPressure,
                0.0f, 0.0f, 0.0f, 0.0f, &flagRoll, &flagRoll,
                juce::Time::getCurrentTime(), at,
                juce::Time::getCurrentTime(), 1, false);
            laneResetRule = flagRoll.flagResetAvailableForLane()
                // the lane knows about more than the handful given curves
                && flagRoll.laneNoteIds().size() >= 3;
            // A right click on the switch must not change the flag.
            flagRoll.mouseDown(rightClick);
            laneResetRule = laneResetRule
                && flagRoll.flagLaneFlag() == juce::String("g");
            juce::PopupMenu::dismissAllActiveMenus();

            // What that menu's item does.
            flagProject.resetNotesUtauFlagCurve(flagRoll.laneNoteIds(), "g");
            flagRoll.diagnosticRefresh();
            laneResetRule = laneResetRule
                // g is gone from every switched-on note on show
                && countFor(ids[0], "g") == 0 && countFor(ids[1], "g") == 0
                // their other flag is untouched
                && countFor(ids[0], "Mt") == 1 && countFor(ids[1], "Mt") == 1
                // and the switched-off note keeps everything
                && countFor(ids[2], "g") == 2 && countFor(ids[2], "Mt") == 1
                // with nothing left on g the item stops being offered
                && !flagRoll.flagResetAvailableForLane();
            laneResetReport = " g=" + juce::String((int)countFor(ids[0], "g"))
                + "," + juce::String((int)countFor(ids[1], "g"))
                + " Mt=" + juce::String((int)countFor(ids[0], "Mt"))
                + " off_kept=" + juce::String((int)countFor(ids[2], "g"))
                + " lane_notes=" + juce::String((int)flagRoll.laneNoteIds().size());
            // Another flag still has its curves, so the lane offers it.
            flagRoll.setFlagLaneFlag("Mt");
            laneResetRule = laneResetRule && flagRoll.flagResetAvailableForLane();
            flagRoll.setFlagLaneFlag("g");

            flagProject.setNotesUtauFlagCurveEnabled({ ids[2] }, true);
            for (const auto& id : { ids[0], ids[1], ids[2] })
                for (const auto* flag : { "g", "Mt" })
                    flagProject.setNoteUtauFlagCurve(id, flag, {});
            flagRoll.diagnosticRefresh();
        }


    }
    // b and bh act on the onset alone -- measured, not assumed: on
    // si-/shi-/ban they move the onset by 8-99% and leave the vowel
    // within 4% and 0.1%, while Mb moves the vowel by 10-18%.  So
    // their curves live between the lead-in and the note's start,
    // and every other flag still has the whole note.
    auto onsetOnlyHolds = true;
    juce::String firstBad;
    if (!ids.empty())
    {
        // A real lead-in, so the onset is a stretch and not the sliver
        // that stands in when nothing has been rendered yet.
        constexpr auto leadIn = 0.14;
        for (const auto& id : ids)
            flagProject.setNoteUtauTimingOverrides(id, true, leadIn, 0.04);
        flagRoll.diagnosticRefresh();
        auto note = flagProject.snapshot().tracks.front()
                        .clips.front().notes.front();
        onsetOnlyHolds = std::abs(note.utauPreutteranceSeconds - leadIn) < 1.0e-9;
        note.utauFlagCurves.clear();
        for (const auto& kind : flagCurveKinds())
        {
            flagRoll.setFlagLaneFlag(kind.flag);
            const auto [from, to] = flagRoll.flagLaneSpanFor(note);
            const auto drawn = flagRoll.flagLaneCurveFor(note);
            const auto before = onsetOnlyHolds;
            onsetOnlyHolds = onsetOnlyHolds && to > from
                && drawn.size() == 1
                && std::abs(drawn.front().timeSeconds - to) < 1.0e-9
                && (kind.onsetOnly
                        // starts before the note and stops well short
                        // of its end -- where con_out falls inside that
                        // is the next check's business
                        ? from < 0.0 && to < std::max(0.02, note.durationSeconds)
                        // the note itself, from its start onwards
                        // the sounding stretch, consonant included
                        : from <= 0.0 && to > 0.0);
            if (before && !onsetOnlyHolds && firstBad.isEmpty())
                firstBad = juce::String(kind.flag) + "["
                    + juce::String(from, 4) + ".." + juce::String(to, 4)
                    + " dur " + juce::String(note.durationSeconds, 4)
                    + " pts " + juce::String((int)drawn.size()) + "]";
        }
        // A normal flag starts where b does -- the sounding start,
        // a lead-in ahead of the note -- and carries on past where b
        // stops.  Same consonant, more of the note.
        const auto withLeadIn = flagProject.snapshot().tracks.front()
                                    .clips.front().notes[1];
        flagRoll.setFlagLaneFlag("b");
        const auto onsetSpan = flagRoll.flagLaneSpanFor(withLeadIn);
        flagRoll.setFlagLaneFlag("g");
        const auto wholeSpan = flagRoll.flagLaneSpanFor(withLeadIn);
        onsetOnlyHolds = onsetOnlyHolds
            && std::abs(wholeSpan.first - onsetSpan.first) < 1.0e-9
            && wholeSpan.first < 0.0
            && wholeSpan.second > onsetSpan.second;
        // Only these two, and both of them.
        juce::StringArray restricted;
        for (const auto& kind : flagCurveKinds())
            if (kind.onsetOnly) restricted.add(kind.flag);
        restricted.sort(false);
        onsetOnlyHolds = onsetOnlyHolds
            && restricted.joinIntoString(",") == "b,bh";
    }
    // With a real voicebank and no region plan, the onset ends where
    // the engine's con_out does -- the oto consonant scaled by
    // velocity, from the start of the rendered stretch -- which for
    // la- (129 ms consonant, 65 ms lead-in) is 64 ms past the note's
    // start, not at it.  Getting this wrong hides a stretch bh really
    // does reach.
    auto classicOnsetHolds = true;
    juce::String classicReport("skipped");
    if (arguments.size() >= 5 && !ids.empty())
    {
        const auto bank = juce::File(arguments[3].unquoted());
        flagProject.setTrackVoicebankDirectory(trackId, bank);
        flagProject.setNoteLabel(ids.front(), arguments[4].unquoted());
        for (const auto planned : { false, true })
        {
            flagProject.setTrackUtauMode(trackId, planned ? UtauMode::jie : UtauMode::classic);
            flagRoll.diagnosticRefresh();
            auto probe = flagProject.snapshot().tracks.front()
                             .clips.front().notes.front();
            probe.utauFlagCurves.clear();
            flagRoll.setFlagLaneFlag("bh");
            const auto [from, to] = flagRoll.flagLaneSpanFor(probe);
            classicReport += juce::String(planned ? " planned=" : " classic=")
                + juce::String(from, 4) + ".." + juce::String(to, 4);
            classicOnsetHolds = classicOnsetHolds && from < -0.001
                && (planned ? std::abs(to) < 1.0e-9 : to > 0.02);
        }
        classicReport = classicReport.replace("skipped", "");
        flagProject.setTrackUtauMode(trackId, UtauMode::jie);
        flagRoll.diagnosticRefresh();
    }
    // Vertical zoom: b runs -20..100, so a unit is a fraction of a
    // pixel at the full view.  Zooming in has to narrow the window,
    // sharpen the scale by that much, and still let a handle reach
    // any value the flag allows.
    flagRoll.setFlagLaneFlag("b");
    auto zoomSharpens = true;
    auto zoomReaches = true;
    const auto& bKind = flagCurveKindFor("b");
    const auto fullWindow = flagRoll.flagLaneWindow();
    const auto pixelsPerUnitAt = [&flagRoll]
    {
        return std::abs(flagRoll.flagLaneY(1.0f) - flagRoll.flagLaneY(0.0f));
    };
    const auto atFullView = pixelsPerUnitAt();
    zoomSharpens = zoomSharpens
        && std::abs(fullWindow.first - bKind.minimum) < 1.0e-3f
        && std::abs(fullWindow.second - bKind.maximum) < 1.0e-3f;
    // Zooming out at the full view stays there rather than wrapping.
    flagRoll.nudgeFlagLaneZoom(false);
    zoomSharpens = zoomSharpens && std::abs(flagRoll.flagLaneZoom() - 1.0f) < 1.0e-3f;
    auto previous = 1.0f;
    for (auto step = 0; step < 5; ++step)
    {
        flagRoll.nudgeFlagLaneZoom(true);
        const auto window = flagRoll.flagLaneWindow();
        const auto span = window.second - window.first;
        zoomSharpens = zoomSharpens
            && flagRoll.flagLaneZoom() > previous
            && span < (bKind.maximum - bKind.minimum) - 1.0e-3f
            && std::abs(span * flagRoll.flagLaneZoom()
                        - (bKind.maximum - bKind.minimum)) < 0.05f
            // The window never leaves the flag's own range.
            && window.first >= bKind.minimum - 1.0e-3f
            && window.second <= bKind.maximum + 1.0e-3f;
        previous = flagRoll.flagLaneZoom();
    }
    zoomSharpens = zoomSharpens && pixelsPerUnitAt() > atFullView * 3.0f;
    // Zoomed in, dragging a handle above the window carries the window
    // with it, so the top of the flag's range is still reachable.
    {
        const auto plot = flagRoll.flagLanePlotBounds();
        const auto reached = flagRoll.flagValueFromLaneY(plot.getY() - 4000.0f);
        zoomReaches = std::abs(reached - bKind.maximum) < 1.0e-3f
            && std::abs(flagRoll.flagValueFromLaneY(plot.getBottom() + 4000.0f)
                        - bKind.minimum) < 1.0e-3f;
    }
    // The buttons sit beside the switch, inside the lane, not on it.
    const auto zoomIn = flagRoll.flagLaneZoomButtonBounds(true);
    const auto zoomOut = flagRoll.flagLaneZoomButtonBounds(false);
    const auto zoomPlaced = flagRoll.flagLaneBounds().contains(zoomIn)
        && flagRoll.flagLaneBounds().contains(zoomOut)
        && !zoomIn.intersects(flagRoll.flagLaneSwitchBounds())
        && !zoomOut.intersects(zoomIn)
        && zoomIn.getRight() < flagRoll.flagLaneSwitchBounds().getX() + 1.0f;
    {
        // A fourth picture: b zoomed in, where the flat lines at zero
        // sat in the bottom eighth of the lane at the full view.
        flagRoll.diagnosticRefresh();
        const auto zoomShot = flagRoll.createComponentSnapshot(
            flagRoll.flagLaneBounds().toNearestInt().withWidth(760),
            true, 2.0f);
        juce::File zoomFile(juce::File(arguments[2].unquoted())
            .getSiblingFile(juce::File(arguments[2].unquoted())
                .getFileNameWithoutExtension() + "-zoom.png"));
        zoomFile.deleteFile();
        juce::PNGImageFormat zoomPng;
        std::unique_ptr<juce::FileOutputStream> zoomStream(
            zoomFile.createOutputStream());
        if (zoomStream != nullptr)
            zoomPng.writeImageToStream(zoomShot, *zoomStream);
    }
    for (auto step = 0; step < 6; ++step) flagRoll.nudgeFlagLaneZoom(false);
    zoomSharpens = zoomSharpens
        && std::abs(flagRoll.flagLaneZoom() - 1.0f) < 1.0e-3f
        && std::abs(pixelsPerUnitAt() - atFullView) < 1.0e-4f;
    flagRoll.setFlagLaneFlag("Mt");
    flagRoll.diagnosticRefresh();
    {
        // A third picture, on a flag nothing was ever drawn for: the
        // lane has to show its own range and a line per enabled note.
        const auto altShot = flagRoll.createComponentSnapshot(
            flagRoll.flagLaneBounds().toNearestInt().withWidth(760),
            true, 2.0f);
        juce::File altFile(juce::File(arguments[2].unquoted())
            .getSiblingFile(juce::File(arguments[2].unquoted())
                .getFileNameWithoutExtension() + "-other.png"));
        altFile.deleteFile();
        juce::PNGImageFormat altPng;
        std::unique_ptr<juce::FileOutputStream> altStream(
            altFile.createOutputStream());
        if (altStream != nullptr)
            altPng.writeImageToStream(altShot, *altStream);
    }
    std::cout << "utau_items_are_7_to_9=" << (stretchHiddenInUtau ? 1 : 0)
              << "|switch_writes_nothing=" << (switchWritesNothing ? 1 : 0)
              << "|flag_reset_rule=" << (resetRule ? 1 : 0)
              << "|reset" << resetReport
              << "|point_reset" << pointResetReport
              << "|lane_reset_rule=" << (laneResetRule ? 1 : 0)
              << "|lane_reset" << laneResetReport
              << "|round_trip_worst=" << juce::String(worstRoundTrip, 6)
              << "|pinned=" << juce::String(pinnedLow, 1)
              << ".." << juce::String(pinnedHigh, 1)
              << "|points_kept=" << stored.size()
              << "|maps_back=" << (worstRoundTrip < 0.05f ? 1 : 0)
              << "|pins_out_of_range=" << ((std::abs(pinnedHigh - 50.0f) < 0.05f
                    && std::abs(pinnedLow + 50.0f) < 0.05f) ? 1 : 0)
              << "|higher_is_higher=" << (risesUpward ? 1 : 0)
              << "|curve_stored=" << (kept ? 1 : 0)
              << "|menu_offers_the_right_items=" << (menuRule ? 1 : 0)
              << "|typed_value_clamped=" << (clamped ? 1 : 0)
              << "|reset_to_default=" << (wentBack ? 1 : 0)
              << "|point_deleted=" << (deleted ? 1 : 0)
              << "|flags_offered=" << offered.size()
              << "|ranges_match_the_engine=" << (rangesHold ? 1 : 0)
              << "|curves_are_independent=" << (independent ? 1 : 0)
              << "|switch_at_the_top_right=" << (switchPlaced ? 1 : 0)
              << "|every_flag_starts_drawable=" << (everyFlagDrawable ? 1 : 0)
              << "|last_handle_moves=" << (lastHandleMoves ? 1 : 0)
              << "|handles" << handleReport
              << "|b_and_bh_are_onset_only=" << (onsetOnlyHolds ? 1 : 0)
              << "|first_bad=" << (firstBad.isEmpty() ? juce::String("-") : firstBad)
              << "|onset_follows_con_out=" << (classicOnsetHolds ? 1 : 0)
              << "|spans" << classicReport
              << "|zoom_sharpens_the_scale=" << (zoomSharpens ? 1 : 0)
              << "|zoom_still_reaches_the_ends=" << (zoomReaches ? 1 : 0)
              << "|zoom_buttons_beside_the_switch=" << (zoomPlaced ? 1 : 0)
              << "|written=" << (written ? 1 : 0)
              << std::endl;
    completeCommand(
        worstRoundTrip < 0.05f && risesUpward && kept && written
            && menuRule && clamped && wentBack && deleted
            && rangesHold && independent && offered.size() >= 12 && switchPlaced
            && everyFlagDrawable && onsetOnlyHolds && classicOnsetHolds
            && switchWritesNothing && resetRule && laneResetRule
            && stretchHiddenInUtau
            && lastHandleMoves
            && zoomSharpens && zoomReaches && zoomPlaced
            && std::abs(pinnedHigh - 50.0f) < 0.05f
            && std::abs(pinnedLow + 50.0f) < 0.05f ? 0 : 4);
}

static void commandLaneLabels(const juce::StringArray&, Session&)
{
    // The loudness lane's zoom-out button is a real minus sign, U+2212.
    // Handed to juce::String as bytes it was decoded as the local code
    // page and drew as a box; decoded as UTF-8 it is one character.
    const auto plus = PianoRollComponent::amplitudeZoomLabel(true);
    const auto minus = PianoRollComponent::amplitudeZoomLabel(false);
    const auto asBytes = juce::String("−");   // the old way: raw bytes
    const auto plusIsPlus = plus == "+";
    const auto oneCharacter = minus.length() == 1;
    const auto isMinusSign = oneCharacter && *minus.getCharPointer() == 0x2212;
    // And the bug is real: read as bytes it is not one character.
    const auto bytesWereWrong = asBytes.length() != 1;
    std::cout << "plus=" << plus
              << "|minus_length=" << minus.length()
              << "|minus_codepoint=" << (oneCharacter
                    ? static_cast<int>(*minus.getCharPointer()) : -1)
              << "|as_bytes_length=" << asBytes.length()
              << "|plus_is_plus=" << (plusIsPlus ? 1 : 0)
              << "|is_the_minus_sign=" << (isMinusSign ? 1 : 0)
              << "|raw_bytes_would_be_wrong=" << (bytesWereWrong ? 1 : 0)
              << std::endl;
    completeCommand(
        plusIsPlus && isMinusSign && bytesWereWrong ? 0 : 4);
}

static void commandRegionGuides(const juce::StringArray& arguments, Session&)
{
    // The four regions are worth seeing while placing pitch points --
    // where the consonant gives way to the vowel is where a pitch move
    // usually wants to be -- but they must not be editable there, and
    // must read as marks rather than as something to grab.
    I18n guideStrings;
    ProjectModel guideProject;
    juce::String guideError;
    if (!guideProject.load(juce::File(arguments[1].unquoted()), guideError))
    {
        std::cout << "loaded=0|error=" << guideError << std::endl;
        completeCommand(3);
        return;
    }
    const auto trackId = guideProject.snapshot().tracks.front().id;
    PianoRollComponent guideRoll(guideProject, guideStrings);
    guideRoll.setReadsVoicebankInBackground(false);
    guideRoll.setFocusedTrack(trackId);
    guideRoll.setBounds(0, 0, 1600, 900);
    guideRoll.resized();
    const auto shot = [&](bool fourRegion, PianoRollComponent::Tool tool)
    {
        guideProject.setTrackUtauMode(trackId, fourRegion ? UtauMode::jie : UtauMode::classic);
        guideRoll.setTool(tool);
        guideRoll.diagnosticRefresh();
        juce::Image image(juce::Image::ARGB, 1600, 900, true);
        juce::Graphics g(image);
        guideRoll.paintEntireComponent(g, true);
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
    const auto editing = shot(true, PianoRollComponent::Tool::note);
    const auto guiding = shot(true, PianoRollComponent::Tool::points);
    const auto without = shot(false, PianoRollComponent::Tool::points);
    const auto controlNote = shot(false, PianoRollComponent::Tool::note);

    // Drawn in point mode: turning the regions off changes the picture.
    const auto shownWhilePointing = compare(guiding, without) > 200;
    // And drawn in note mode too, as before.
    const auto shownWhileEditing = compare(editing, controlNote) > 200;
    // Fainter there than under the tool that can move them.
    const auto quieter = compare(editing, guiding) > 200;
    // Not grabbable: the handles answer only to the note tool.
    guideProject.setTrackUtauMode(trackId, UtauMode::jie);
    guideRoll.setTool(PianoRollComponent::Tool::points);
    guideRoll.diagnosticRefresh();
    // The first boundary is fixed by the consonant velocity. The second
    // boundary is the first one the note tool can actually drag.
    const auto edges = guideRoll.diagnosticRegionEdges(2);
    const auto grabbable = guideRoll.diagnosticJieHandleAt(
        juce::Point<float>(guideRoll.diagnosticEdgeX(edges[1]),
                           guideRoll.diagnosticNoteY(2)));
    guideRoll.setTool(PianoRollComponent::Tool::note);
    const auto grabbableEditing = guideRoll.diagnosticJieHandleAt(
        juce::Point<float>(guideRoll.diagnosticEdgeX(edges[1]),
                           guideRoll.diagnosticNoteY(2)));

    std::cout << "shown_while_pointing=" << (shownWhilePointing ? 1 : 0)
              << "|shown_while_editing=" << (shownWhileEditing ? 1 : 0)
              << "|fainter_while_pointing=" << (quieter ? 1 : 0)
              << "|grabbable_pointing=" << (grabbable ? 1 : 0)
              << "|grabbable_editing=" << (grabbableEditing ? 1 : 0)
              << std::endl;
    completeCommand(
        shownWhilePointing && shownWhileEditing && quieter
            && !grabbable && grabbableEditing ? 0 : 4);
}

static void commandFlagCurveMode(const juce::StringArray& arguments, Session&)
{
    // Ordinary UTAU and both region modes must pass the same WCSNDM
    // curve data, preserving edits while modes or switches change.
    const auto passed = [&]
    {
        I18n strings;
        const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-flag-mode-" + juce::Uuid().toDashedString());
        const auto folder = work.getChildFile("bank");
        folder.createDirectory();
        constexpr auto rate = 44100.0;
        {
            juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 2.0));
            for (int index = 0; index < buffer.getNumSamples(); ++index)
                buffer.setSample(0, index, 0.5f * static_cast<float>(std::sin(
                    2.0 * juce::MathConstants<double>::pi * 220.0
                        * static_cast<double>(index) / rate)));
            juce::WavAudioFormat format;
            std::unique_ptr<juce::FileOutputStream> stream(
                folder.getChildFile("tone.wav").createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> writer(
                format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
            if (writer != nullptr)
            {
                stream.release();
                writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
            }
        }
        folder.getChildFile("oto.ini").replaceWithText("tone.wav=aa,0,100,1500,80,40\n");
        backend::UtauRenderer::invalidateVoicebankCache();

        ProjectModel project;
        const auto clipId = project.addAudioFile(folder.getChildFile("tone.wav"),
                                                 2.0, 0.0, {});
        const auto trackId = project.snapshot().tracks.front().id;
        project.setTrackCompose(trackId, true);
        project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
        project.setTrackVoicebankDirectory(trackId, folder);
        const auto noteId = project.addNote(clipId, 0.5, 0.5, 60.0f);
        const auto besideId = project.addNote(clipId, 1.2, 0.5, 60.0f);
        project.setNoteLabel(noteId, "aa");
        project.setNoteLabel(besideId, "aa");
        const auto trackNow = [&project, &trackId]
        {
            const auto data = project.snapshot();
            for (const auto& track : data.tracks)
                if (track.id == trackId) return track;
            return TrackData {};
        };
        const auto noteNow = [&project](const juce::String& id)
        {
            const auto data = project.snapshot();
            for (const auto& track : data.tracks)
                for (const auto& clip : track.clips)
                    for (const auto& note : clip.notes)
                        if (note.id == id) return note;
            return NoteData {};
        };
        const auto curveSize = [&noteNow](const juce::String& id)
        {
            return flagCurvePointsFor(noteNow(id), "g").size();
        };
        const std::vector<FlagCurvePoint> swing { { 0.0, -50.0f }, { 0.4, 50.0f } };

        // The rule itself, at both ends: what a track takes, and what
        // the renderer writes its 16th argument by.
        const auto ruleHolds = utauModeUsesFlagCurves(UtauMode::classic)
            && utauModeUsesFlagCurves(UtauMode::jie)
            && utauModeUsesFlagCurves(UtauMode::mou)
            && !backend::UtauRenderer::sendsFlagCurves(false)
            && backend::UtauRenderer::sendsFlagCurves(true);

        // Plain UTAU: both enabling and editing must work.
        project.setNotesUtauFlagCurveEnabled({ noteId }, true);
        const auto acceptedSwitch = noteNow(noteId).utauFlagCurveEnabled
            && trackTakesFlagCurves(trackNow());
        const auto acceptedPoints = project.setNoteUtauFlagCurve(noteId, "g", swing)
            && curveSize(noteId) == swing.size();

        // 界 takes both; 谋 takes the switch on the note beside it.
        project.setTrackUtauMode(trackId, UtauMode::jie);
        project.setNotesUtauFlagCurveEnabled({ noteId }, true);
        project.setNoteUtauFlagCurve(noteId, "g", {});
        const auto drawn = project.setNoteUtauFlagCurve(noteId, "g", swing);
        const auto takesInJie = trackTakesFlagCurves(trackNow()) && drawn
            && noteNow(noteId).utauFlagCurveEnabled
            && curveSize(noteId) == swing.size();
        project.setTrackUtauMode(trackId, UtauMode::mou);
        project.setNotesUtauFlagCurveEnabled({ besideId }, true);
        const auto takesInMou = trackTakesFlagCurves(trackNow())
            && noteNow(besideId).utauFlagCurveEnabled;

        // 重置线性flag follows the same rule.
        const auto roll = std::make_unique<PianoRollComponent>(project, strings);
        roll->setBounds(0, 0, 1400, 700);
        roll->setPixelsPerSecond(200.0f);
        roll->setFocusedTrack(trackId);
        roll->setFocusedClip(clipId);
        roll->diagnosticRefresh();
        const auto resetOffered = [&roll](const juce::String& id)
        {
            const auto ids = roll->diagnosticEnabledNoteMenuIds(id);
            return std::find(ids.begin(), ids.end(), 14) != ids.end();
        };
        const auto resetOfferedInMou = resetOffered(noteId);
        project.setTrackUtauMode(trackId, UtauMode::classic);
        roll->diagnosticRefresh();
        const auto resetOfferedInPlain = resetOffered(noteId);

        // Moved to plain UTAU the note keeps what it drew, the switch
        // can still be put away there, and moving back brings the curve
        // along with it.
        const auto keptThroughTheMove = noteNow(noteId).utauFlagCurveEnabled
            && curveSize(noteId) == swing.size();
        project.setNotesUtauFlagCurveEnabled({ noteId }, false);
        const auto switchedOffInPlain = !noteNow(noteId).utauFlagCurveEnabled;
        project.setTrackUtauMode(trackId, UtauMode::jie);
        project.setNotesUtauFlagCurveEnabled({ noteId }, true);
        const auto backInJie = noteNow(noteId).utauFlagCurveEnabled
            && curveSize(noteId) == swing.size();

        // Both modes must audibly apply the curve with a real engine.
        auto heardInJie = true, heardInPlain = true;
        juce::String renderedSizes;
        if (arguments.size() >= 2)
        {
            const juce::File resampler(arguments[1].unquoted());
            const auto rendered = [&](const juce::String& only)
            {
                AudioEngine engine;
                engine.setUtauResamplerFile(resampler);
                engine.setUtauRenderNoteSelection({ only });
                engine.syncProject(project.snapshot());
                for (int spin = 0; spin < 600 && !engine.renderProgress(); ++spin)
                    juce::Thread::sleep(5);
                for (int spin = 0; spin < 1200 && engine.renderProgress(); ++spin)
                    juce::Thread::sleep(50);
                juce::Thread::sleep(200);
                const auto output = work.getChildFile("out.wav");
                output.deleteFile();
                juce::String error;
                juce::MemoryBlock bytes;
                if (engine.exportWav(output, error)) output.loadFileAsData(bytes);
                output.deleteFile();
                return bytes;
            };
            const auto jieWithCurve = rendered(noteId);
            project.setNotesUtauFlagCurveEnabled({ noteId }, false);
            const auto jieWithout = rendered(noteId);
            project.setNotesUtauFlagCurveEnabled({ noteId }, true);
            project.setTrackUtauMode(trackId, UtauMode::classic);
            const auto plainWithCurve = rendered(noteId);
            project.setNotesUtauFlagCurveEnabled({ noteId }, false);
            const auto plainWithout = rendered(noteId);
            heardInJie = jieWithCurve.getSize() > 0 && jieWithCurve != jieWithout;
            heardInPlain = plainWithCurve.getSize() > 0
                && plainWithCurve != plainWithout;
            renderedSizes = "|jie_bytes=" + juce::String(jieWithCurve.getSize())
                + "|plain_bytes=" + juce::String(plainWithCurve.getSize());
        }

        work.deleteRecursively();
        std::cout << "rule_holds=" << (ruleHolds ? 1 : 0)
                  << "|accepted_switch=" << (acceptedSwitch ? 1 : 0)
                  << "|accepted_points=" << (acceptedPoints ? 1 : 0)
                  << "|takes_in_jie=" << (takesInJie ? 1 : 0)
                  << "|takes_in_mou=" << (takesInMou ? 1 : 0)
                  << "|reset_offered_in_mou=" << (resetOfferedInMou ? 1 : 0)
                  << "|reset_offered_in_plain=" << (resetOfferedInPlain ? 1 : 0)
                  << "|kept_through_the_move=" << (keptThroughTheMove ? 1 : 0)
                  << "|switched_off_in_plain=" << (switchedOffInPlain ? 1 : 0)
                  << "|back_in_jie=" << (backInJie ? 1 : 0)
                  << "|heard_in_jie=" << (heardInJie ? 1 : 0)
                  << "|heard_in_plain=" << (heardInPlain ? 1 : 0)
                  << renderedSizes << std::endl;
        return ruleHolds && acceptedSwitch && acceptedPoints && takesInJie
            && takesInMou && resetOfferedInMou && resetOfferedInPlain
            && keptThroughTheMove && switchedOffInPlain && backInJie
            && heardInJie && heardInPlain;
    }();
    completeCommand(passed ? 0 : 4);
}

static void commandFlagPointValue(const juce::StringArray& arguments, Session&)
{
    // Right-clicking a handle offers to type its value, and what the
    // box opens with has to be the number that handle is carrying --
    // the one drawn in the lane.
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
    // 线性flag is a 界/谋 feature, and this check draws one.
    project.setTrackUtauMode(trackId, UtauMode::jie);
    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1600, 900);
    roll.resized();
    roll.setTool(PianoRollComponent::Tool::flagCurve);

    const auto notesOf = [&project]
    {
        return project.snapshot().tracks.front().clips.front().notes;
    };
    constexpr std::size_t probe = 3;
    const auto noteId = notesOf()[probe].id;
    project.setNotesUtauFlagCurveEnabled({ noteId }, true);
    roll.diagnosticRefresh();

    // A note with nothing stored still shows a handle -- the one the
    // lane starts every flag from -- and the menu offers to type its
    // value.  The box has to open on that handle's number.
    const auto shownFresh = roll.flagLaneCurveFor(notesOf()[probe]);
    const auto freshText = roll.diagnosticFlagPointValueText(noteId, 0);
    const auto freshOpens = !shownFresh.empty() && freshText.isNotEmpty()
        && std::abs(freshText.getFloatValue() - shownFresh.front().value) < 0.001f;

    // And with a curve stored, every handle reads back its own value
    // rather than a neighbour's.
    project.setNoteUtauFlagCurve(noteId, "g",
        { { 0.05, -12.5 }, { 0.20, 31.25 }, { 0.40, 4.0 } });
    roll.diagnosticRefresh();
    const auto shown = roll.flagLaneCurveFor(notesOf()[probe]);
    auto everyHandleReadsItself = shown.size() == 3;
    juce::String report;
    for (int index = 0; index < static_cast<int>(shown.size()); ++index)
    {
        const auto text = roll.diagnosticFlagPointValueText(noteId, index);
        const auto want = shown[static_cast<std::size_t>(index)].value;
        everyHandleReadsItself = everyHandleReadsItself
            && text.isNotEmpty()
            && std::abs(text.getFloatValue() - want) < 0.001f;
        report += " " + juce::String(index) + ":[" + text + "]/"
            + juce::String(want, 3);
    }

    // And it describes the flag the lane is on, not g.  Mt reaches
    // +/-100 where g reaches +/-50, so a value read against the wrong
    // range is exactly what looks wrong.
    roll.setFlagLaneFlag("Mt");
    roll.diagnosticRefresh();
    const auto blurb = roll.diagnosticFlagPointValueBlurb(noteId, 0);
    const auto namesTheFlag = blurb.startsWith("Mt")
        && blurb.contains("100") && !blurb.contains("50 ")
        && !blurb.contains(juce::String::fromUTF8("共振峰平移"));
    roll.setFlagLaneFlag("g");
    roll.diagnosticRefresh();
    const auto gBlurb = roll.diagnosticFlagPointValueBlurb(noteId, 0);
    const auto stillRightForG = gBlurb.startsWith("g")
        && gBlurb.contains(juce::String::fromUTF8("共振峰平移"));

    std::cout << "a_fresh_handle_opens_its_value=" << (freshOpens ? 1 : 0)
              << "|it_describes_the_flag_on_show="
              << (namesTheFlag && stillRightForG ? 1 : 0)
              << "|mt_blurb=[" << blurb.removeCharacters(juce::newLine) << "]"
              << "|every_handle_reads_itself="
              << (everyHandleReadsItself ? 1 : 0)
              << "|fresh=[" << freshText << "]/"
              << (shownFresh.empty() ? juce::String("-")
                                     : juce::String(shownFresh.front().value, 3))
              << report << std::endl;
    completeCommand(freshOpens && everyHandleReadsItself
                              && namesTheFlag && stillRightForG ? 0 : 4);
}

static void commandFlagOverlap(const juce::StringArray& arguments, Session&)
{
    // Two notes overlap wherever one's lead-in reaches back into the
    // one before it, and in that stretch the lane draws two curves.
    // A click there used to go to whichever note came first, so the
    // one in front could not be given a handle in the overlap at all.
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
    // 线性flag is a 界/谋 feature, and this check draws one.
    project.setTrackUtauMode(trackId, UtauMode::jie);
    // A real voicebank, so the lead-in is a real one: the stretch two
    // notes share is as wide as the oto says, rather than the sliver a
    // bankless project leaves -- and a sliver is narrower than the
    // radius a handle answers a click in, so there would be nowhere in
    // it to click that was not already grabbing something.
    project.setTrackVoicebankDirectory(trackId,
                                       juce::File(arguments[2].unquoted()));
    PianoRollComponent roll(project, strings);
    roll.setBounds(0, 0, 1600, 900);
    roll.resized();
    roll.setTool(PianoRollComponent::Tool::flagCurve);

    const auto notesOf = [&project]
    {
        return project.snapshot().tracks.front().clips.front().notes;
    };
    // Two neighbours, each with its own level so the two curves sit at
    // different heights -- which is what tells them apart.
    constexpr std::size_t left = 2, right = 3;
    const auto leftId = notesOf()[left].id;
    const auto rightId = notesOf()[right].id;
    project.setNoteLabel(leftId, "a");
    project.setNoteLabel(rightId, "a");
    // The stretch two notes share is as wide as the following note's
    // overlap, and this bank's is four milliseconds -- narrower than
    // the radius a handle answers a click in, so there would be
    // nowhere in it to click that was not already grabbing one.  Pin a
    // wide one, which is what a note in a real phrase tends to have.
    project.setNoteUtauTimingOverrides(rightId, true, 0.30, 0.25);
    project.setNotesUtauFlagCurveEnabled({ leftId, rightId }, true);
    project.setNoteUtauFlagCurve(leftId, "g", { { 0.0, -20.0 } });
    project.setNoteUtauFlagCurve(rightId, "g", { { 0.0, 30.0 } });
    roll.diagnosticRefresh();

    // Where the two spans really overlap, measured rather than assumed.
    const auto leftNote = notesOf()[left];
    const auto rightNote = notesOf()[right];
    const auto leftSpan = roll.flagLaneSpanFor(leftNote);
    const auto rightSpan = roll.flagLaneSpanFor(rightNote);
    const auto overlapFrom = std::max(leftNote.startSeconds + leftSpan.first,
                                      rightNote.startSeconds + rightSpan.first);
    const auto overlapTo = std::min(leftNote.startSeconds + leftSpan.second,
                                    rightNote.startSeconds + rightSpan.second);
    // Wide enough that its middle is clear of both notes' handles,
    // which answer a click within eleven pixels of themselves.
    const auto reallyOverlaps = overlapTo > overlapFrom + 0.12;
    const auto at = (overlapFrom + overlapTo) / 2.0;

    const auto countOf = [&](const juce::String& id)
    {
        for (const auto& note : notesOf())
            if (note.id == id)
                for (const auto& [flag, points] : note.utauFlagCurves)
                    if (flag == "g") return static_cast<int>(points.size());
        return 0;
    };
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto press = [&](juce::Point<float> where)
    {
        return juce::MouseEvent(source, where,
            juce::ModifierKeys::leftButtonModifier,
            juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
            &roll, &roll, juce::Time::getCurrentTime(), where,
            juce::Time::getCurrentTime(), 1, false);
    };
    const auto clickAt = [&](double value)
    {
        const juce::Point<float> where(roll.diagnosticEdgeX(at),
                                       roll.flagLaneY(static_cast<float>(value)));
        roll.mouseDown(press(where));
        roll.mouseUp(press(where));
        roll.diagnosticRefresh();
    };

    const auto leftBefore = countOf(leftId), rightBefore = countOf(rightId);
    clickAt(30.0);                       // aimed at the note in front
    const auto rightGrew = countOf(rightId) == rightBefore + 1
        && countOf(leftId) == leftBefore;
    const auto afterFirst = countOf(rightId);
    clickAt(-20.0);                      // aimed at the one behind
    const auto leftGrew = countOf(leftId) == leftBefore + 1
        && countOf(rightId) == afterFirst;

    std::cout << "the_spans_really_overlap=" << (reallyOverlaps ? 1 : 0)
              << "|aiming_high_edits_the_note_in_front=" << (rightGrew ? 1 : 0)
              << "|aiming_low_edits_the_one_behind=" << (leftGrew ? 1 : 0)
              << "|overlap " << juce::String(overlapFrom, 4) << ".."
              << juce::String(overlapTo, 4) << " at " << juce::String(at, 4)
              << " counts " << countOf(leftId) << "/" << countOf(rightId)
              << std::endl;
    completeCommand(reallyOverlaps && rightGrew && leftGrew
                              ? 0 : 4);
}

static void commandEnvelopeLanes(const juce::StringArray&, Session&)
{
    // The loudness envelope and the flag envelope share one strip at
    // the bottom of the roll, and used to be able to believe they were
    // both open: nothing cleared the other one's button, so a drag
    // went to whichever the roll's tool happened to be while the
    // buttons showed something else.  Only one may be open at a time.
    using Lane = MainComponent::EnvelopeLane;
    const auto next = [](Lane open, Lane clicked)
    {
        return MainComponent::nextEnvelopeLane(open, clicked);
    };

    // Opening one from nothing.
    const auto opensAmplitude = next(Lane::none, Lane::amplitude) == Lane::amplitude;
    const auto opensFlag = next(Lane::none, Lane::flagCurve) == Lane::flagCurve;

    // Clicking the open one again closes it.
    const auto amplitudeCloses = next(Lane::amplitude, Lane::amplitude) == Lane::none;
    const auto flagCloses = next(Lane::flagCurve, Lane::flagCurve) == Lane::none;

    // The reported bug: opening one while the other is open must leave
    // exactly one open, and it must be the one just clicked.
    const auto flagReplacesAmplitude =
        next(Lane::amplitude, Lane::flagCurve) == Lane::flagCurve;
    const auto amplitudeReplacesFlag =
        next(Lane::flagCurve, Lane::amplitude) == Lane::amplitude;

    // Whatever is open, no click can produce a state that is both.
    // The enum cannot represent that -- which is the point of it being
    // an enum rather than two booleans that could disagree.
    auto onlyEverOne = true;
    for (const auto open : { Lane::none, Lane::amplitude, Lane::flagCurve })
        for (const auto clicked : { Lane::none, Lane::amplitude, Lane::flagCurve })
        {
            const auto result = next(open, clicked);
            if (result != Lane::none && result != Lane::amplitude
                && result != Lane::flagCurve)
                onlyEverOne = false;
            // Clicking nothing changes nothing into nothing; every
            // other click lands on the clicked lane or closes it.
            if (clicked != Lane::none && result != Lane::none && result != clicked)
                onlyEverOne = false;
        }

    const auto ok = opensAmplitude && opensFlag && amplitudeCloses && flagCloses
        && flagReplacesAmplitude && amplitudeReplacesFlag && onlyEverOne;
    std::cout << "opens_from_nothing="
              << (opensAmplitude && opensFlag ? 1 : 0)
              << "|clicking_the_open_one_closes_it="
              << (amplitudeCloses && flagCloses ? 1 : 0)
              << "|flag_replaces_loudness=" << (flagReplacesAmplitude ? 1 : 0)
              << "|loudness_replaces_flag=" << (amplitudeReplacesFlag ? 1 : 0)
              << "|never_both=" << (onlyEverOne ? 1 : 0)
              << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandEnvelopeBase(const juce::StringArray&, Session&)
{
    // 包络基础值: the envelope's height as a whole, in UTAU's own linear
    // percent.  200 is twice as loud, not twice the dB -- the two are
    // 6 dB apart, and a note raised by 12 dB where 6 was asked for is
    // the mistake this exists to keep out.  Silence has to stay silence
    // whatever it is multiplied by, or the two ends of every UST
    // envelope would start to sound.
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

        // ---- the scaling itself, in percent and not in decibels
        const auto db = [](float value) { return scaledEnvelopeGainDb(0.0f, value); };
        report.add("0dB_at_200=" + juce::String(db(2.0f), 2)
                   + ",at_110=" + juce::String(db(1.1f), 2)
                   + ",silence_at_200=" + juce::String(scaledEnvelopeGainDb(-60.0f, 2.0), 1));
        expect("twice_as_loud_is_six_decibels",
               std::abs(db(2.0f) - 6.0206f) < 0.01f
               && std::abs(db(1.1f) - 0.8279f) < 0.01f);
        expect("silence_stays_silence",
               std::abs(scaledEnvelopeGainDb(-60.0f, 2.0) + 60.0f) < 0.01f
               && std::abs(scaledEnvelopeGainDb(0.0f, 0.0) + 60.0f) < 0.01f);
        // Half of a doubling is the shape as drawn again.
        const std::vector<AmplitudeEnvelopePoint> drawn {
            { -0.05, -60.0f }, { 0.05, 0.0f }, { 0.40, -6.0f }, { 0.50, -60.0f } };
        const auto up = scaledAmplitudeEnvelope(drawn, 200.0f);
        const auto back = unscaledAmplitudeEnvelope(up, 200.0f);
        auto sameAgain = back.size() == drawn.size();
        for (std::size_t index = 0; index < drawn.size() && sameAgain; ++index)
            sameAgain = std::abs(back[index].gainDb - drawn[index].gainDb) < 0.01f;
        expect("and_it_goes_back", sameAgain);

        // ---- the menu offers it on a UTAU track and nowhere else
        const auto utauMenu = PianoRollComponent::noteMenuItemsFor(true);
        const auto plainMenu = PianoRollComponent::noteMenuItemsFor(false);
        expect("in_the_utau_menu",
               std::find(utauMenu.begin(), utauMenu.end(), 23) != utauMenu.end());
        expect("also_in_the_plain_menu",
               std::find(plainMenu.begin(), plainMenu.end(), 23) != plainMenu.end());

        // ---- a project to set it on
        ProjectData data;
        TrackData track;
        track.id = "track";
        track.compose = true;
        track.pitchAlgorithm = PitchAlgorithm::utau;
        ClipData clip;
        clip.id = "clip";
        clip.startSeconds = 0.0;
        clip.durationSeconds = 4.0;
        for (int index = 0; index < 2; ++index)
        {
            NoteData note;
            note.id = "note" + juce::String(index);
            note.label = "a";
            note.startSeconds = 1.0 + index;
            note.durationSeconds = 1.0;
            note.midiNote = 60.0f;
            note.sourceMidiCenter = note.midiNote;
            note.contour.push_back({ 0.0, 0.0f, 0.0f, true });
            note.contour.push_back({ note.durationSeconds, 0.0f, 0.0f, true });
            // The first note carries a drawn envelope; the second has
            // none, which is the case a base value has to reach too.
            if (index == 0)
                note.amplitudeEnvelope = { { -0.05, -60.0f }, { 0.05, 0.0f },
                                           { 0.90, 0.0f }, { 1.00, -60.0f } };
            clip.notes.push_back(std::move(note));
        }
        track.clips.push_back(std::move(clip));
        data.tracks.push_back(std::move(track));

        auto model = std::make_unique<ProjectModel>();
        model->replace(data);
        expect("it_starts_at_a_hundred",
               std::abs(model->snapshot().tracks.front().clips.front()
                            .notes.front().amplitudeEnvelopeBasePercent - 100.0f) < 1.0e-6f);
        model->setNotesAmplitudeEnvelopeBase({ "note0", "note1" }, 200.0f);

        // ---- what the engine is sent
        const auto after = model->snapshot();
        const auto specs = AudioEngine::diagnosticUtauRequestNotes(after, "clip");
        auto plateau = -99.0f, flat = -99.0f, ends = 0.0f;
        if (specs.size() == 2)
        {
            for (const auto& point : specs[0].amplitudeEnvelope)
            {
                if (std::abs(point.timeSeconds - 0.90) < 0.06)
                    plateau = std::max(plateau, point.gainDb);
                if (point.gainDb <= -59.9f) ends += 1.0f;
            }
            // The note with no envelope gets the flat 100% one it has
            // implicitly, raised by the base.
            for (const auto& point : specs[1].amplitudeEnvelope) flat = point.gainDb;
        }
        report.add("sent_plateau=" + juce::String(plateau, 2)
                   + ",sent_flat=" + juce::String(flat, 2)
                   + ",silent_ends=" + juce::String(ends, 0));
        expect("the_engine_gets_the_raised_envelope",
               specs.size() == 2 && std::abs(plateau - 6.0206f) < 0.05f);
        expect("and_a_note_without_one_gets_a_raised_flat_line",
               std::abs(flat - 6.0206f) < 0.05f);
        expect("with_its_ends_still_silent", ends >= 2.0f);

        // ---- and what the lane shows
        auto roll = std::make_unique<PianoRollComponent>(*model, strings);
        roll->setBounds(0, 0, 900, 520);
        roll->setPixelsPerSecond(200.0f);
        roll->setFocusedTrack("track");
        roll->setTool(PianoRollComponent::Tool::amplitude);
        roll->diagnosticRefresh();
        const auto shown = roll->diagnosticDisplayEnvelope("note0");
        auto shownPlateau = -99.0f, shownEnds = 0.0f;
        for (const auto& point : shown)
        {
            if (std::abs(point.timeSeconds - 0.90) < 0.06)
                shownPlateau = std::max(shownPlateau, point.gainDb);
            if (point.gainDb <= -59.9f) shownEnds += 1.0f;
        }
        report.add("shown_plateau=" + juce::String(shownPlateau, 2));
        expect("the_lane_shows_what_will_be_heard",
               std::abs(shownPlateau - 6.0206f) < 0.05f && shownEnds >= 2.0f);

        // ---- dragging a point with a base on: the line follows the
        //      pointer, and the note keeps the shape without the base.
        //      Stored scaled as well, the base would go in twice.
        model->setNotesAmplitudeEnvelopeBase({ "note0" }, 200.0f);
        roll->diagnosticRefresh();
        {
            const auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto eventAt = [&](juce::Point<float> where)
            {
                return juce::MouseEvent(source, where,
                    juce::ModifierKeys::leftButtonModifier,
                    juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                    roll.get(), roll.get(), juce::Time::getCurrentTime(), where,
                    juce::Time::getCurrentTime(), 1, false);
            };
            const juce::Point<float> handle(roll->diagnosticEdgeX(1.0 + 0.90),
                roll->diagnosticAmplitudeLaneY(6.0206f));
            const juce::Point<float> target(handle.x,
                roll->diagnosticAmplitudeLaneY(0.0f));
            roll->mouseDown(eventAt(handle));
            roll->mouseDrag(eventAt(target));
            roll->mouseUp(eventAt(target));
            roll->diagnosticRefresh();
            auto shownNow = -99.0f, storedNow = -99.0f;
            for (const auto& point : roll->diagnosticDisplayEnvelope("note0"))
                if (std::abs(point.timeSeconds - 0.90) < 0.06)
                    shownNow = std::max(shownNow, point.gainDb);
            // The loudest stored point: a drag re-times the shape as
            // well as moving it, so the plateau is found by level
            // rather than by the time it used to sit at.
            juce::StringArray storedPoints;
            // By value: a range-for over a member of the temporary the
            // snapshot returns is reading freed memory.
            const auto storedData = model->snapshot();
            for (const auto& note : storedData.tracks.front().clips.front().notes)
                if (note.id == "note0")
                    for (const auto& point : note.amplitudeEnvelope)
                    {
                        // The point that was dragged, not the loudest:
                        // the other plateau point was left alone and is
                        // still the louder of the two.
                        if (std::abs(point.timeSeconds - 0.90) < 0.06)
                            storedNow = std::max(storedNow, point.gainDb);
                        storedPoints.add(juce::String(point.timeSeconds, 2) + ":"
                                         + juce::String(point.gainDb, 1));
                    }
            report.add("stored_points=" + storedPoints.joinIntoString(" "));
            report.add("dragged_to=0.00,shown=" + juce::String(shownNow, 2)
                       + ",stored=" + juce::String(storedNow, 2));
            expect("a_drag_lands_where_the_pointer_did",
                   std::abs(shownNow) < 0.6f);
            expect("and_the_note_keeps_the_shape_without_the_base",
                   std::abs(storedNow + 6.0206f) < 0.6f);
        }

        // ---- the number at the note's top left corner
        //
        // It belongs to the envelope display, so it comes and goes with
        // it, and it says nothing at 100 -- a number on every note
        // would cover the roll and tell no one anything.
        //
        // Its own one-note project, off the beat: a bar line is the
        // same orange as the number, and one sitting under the band
        // would be counted as well -- worse, the envelope shape moves
        // with the base and covers a different part of it each time.
        ProjectData alone;
        {
            TrackData one;
            one.id = "track";
            one.compose = true;
            one.pitchAlgorithm = PitchAlgorithm::utau;
            ClipData oneClip;
            oneClip.id = "clip";
            oneClip.startSeconds = 0.0;
            oneClip.durationSeconds = 4.0;
            NoteData only;
            only.id = "note0";
            only.label = "a";
            only.startSeconds = 1.13;
            only.durationSeconds = 0.8;
            only.midiNote = 72.0f;
            only.sourceMidiCenter = only.midiNote;
            only.contour.push_back({ 0.0, 0.0f, 0.0f, true });
            only.contour.push_back({ only.durationSeconds, 0.0f, 0.0f, true });
            oneClip.notes.push_back(std::move(only));
            one.clips.push_back(std::move(oneClip));
            alone.tracks.push_back(std::move(one));
        }
        auto labelModel = std::make_unique<ProjectModel>();
        labelModel->replace(alone);
        auto labelRoll = std::make_unique<PianoRollComponent>(*labelModel, strings);
        labelRoll->setBounds(0, 0, 900, 520);
        labelRoll->setPixelsPerSecond(200.0f);
        labelRoll->setFocusedTrack("track");
        labelRoll->diagnosticRefresh();
        const auto labelShot = [&labelRoll]
        {
            labelRoll->diagnosticRefresh();
            juce::Image image(juce::Image::RGB, labelRoll->getWidth(),
                              labelRoll->getHeight(), true);
            juce::Graphics graphics(image);
            labelRoll->paintEntireComponent(graphics, true);
            return image;
        };
        // The number's own colour, in the band above the note: how
        // many pixels of it there are, and how high the topmost sits.
        // diagnosticNoteY is the row's middle, and the note's block is
        // this same orange, so the band has to stay above its top edge
        // -- half a row up, at the default rowHeight of 22.
        const auto numberInk = [&labelRoll](const juce::Image& image)
        {
            const auto y = static_cast<int>(labelRoll->diagnosticNoteY(0)) - 11;
            const auto x = static_cast<int>(labelRoll->diagnosticEdgeX(1.13));
            auto count = 0;
            auto highest = 9999;
            for (auto row = std::max(0, y - 44); row < y; ++row)
                for (auto column = std::max(0, x); column < x + 44
                     && column < image.getWidth(); ++column)
                {
                    const auto pixel = image.getPixelAt(column, row);
                    if (pixel.getRed() > 150 && pixel.getRed() > pixel.getGreen() + 30
                        && pixel.getGreen() > pixel.getBlue())
                    {
                        ++count;
                        highest = std::min(highest, y - row);
                    }
                }
            return std::make_pair(count, highest);
        };
        labelRoll->setShowEnvelope(true);
        const auto inkAtHundred = numberInk(labelShot()).first;
        labelModel->setNotesAmplitudeEnvelopeBase({ "note0" }, 150.0f);
        const auto inkAtOneFifty = numberInk(labelShot()).first;
        labelRoll->setShowEnvelope(false);
        const auto inkWithEnvelopeOff = numberInk(labelShot()).first;
        report.add("label_ink=" + juce::String(inkAtOneFifty)
                   + ",at_100=" + juce::String(inkAtHundred)
                   + ",envelope_off=" + juce::String(inkWithEnvelopeOff));
        // Nothing of that colour is up there until the number is.
        expect("the_base_is_written_by_the_note", inkAtOneFifty > 20);
        expect("nothing_is_written_at_a_hundred", inkAtHundred == 0);
        expect("and_only_while_the_envelope_is_shown", inkWithEnvelopeOff == 0);
        // The shape grows upward out of the note as the base rises, so
        // the number has to climb with it rather than sit where the
        // line now runs: at 200 the shape stands a whole block above
        // the note, at 110 barely off its top edge.
        labelRoll->setShowEnvelope(true);
        labelModel->setNotesAmplitudeEnvelopeBase({ "note0" }, 110.0f);
        const auto lowRise = numberInk(labelShot()).second;
        labelModel->setNotesAmplitudeEnvelopeBase({ "note0" }, 200.0f);
        const auto highRise = numberInk(labelShot()).second;
        report.add("above_the_note_at_110=" + juce::String(lowRise)
                   + ",at_200=" + juce::String(highRise));
        expect("and_it_climbs_with_the_shape", highRise > lowRise + 8);

        // ---- 0 is silence, and the range is held to 0..200
        model->setNotesAmplitudeEnvelopeBase({ "note0" }, 0.0f);
        const auto silenced = AudioEngine::diagnosticUtauRequestNotes(
            model->snapshot(), "clip");
        auto allSilent = !silenced.empty();
        for (const auto& point : silenced.front().amplitudeEnvelope)
            allSilent = allSilent && point.gainDb <= -59.9f;
        expect("zero_is_silence", allSilent);
        model->setNotesAmplitudeEnvelopeBase({ "note0" }, 500.0f);
        expect("and_the_range_is_held",
               std::abs(model->snapshot().tracks.front().clips.front()
                            .notes.front().amplitudeEnvelopeBasePercent - 200.0f) < 1.0e-6f);

        // ---- it survives saving, and an older project reads as 100
        const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-base-" + juce::Uuid().toDashedString());
        folder.createDirectory();
        const auto saved = folder.getChildFile("base.hjpx");
        juce::String error;
        model->setNotesAmplitudeEnvelopeBase({ "note0" }, 150.0f);
        const auto wrote = model->save(saved, error);
        auto reopened = std::make_unique<ProjectModel>();
        const auto read = reopened->load(saved, error);
        const auto reopenedData = reopened->snapshot();
        expect("it_survives_saving",
               wrote && read && !reopenedData.tracks.empty()
               && std::abs(reopenedData.tracks.front().clips.front().notes.front()
                               .amplitudeEnvelopeBasePercent - 150.0f) < 1.0e-4f);
        folder.deleteRecursively();

        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandRegionSplit(const juce::StringArray& arguments, Session&)
{
    // The onset is a consonant.  It is pronounced at its own pace, so
    // making the note longer must lengthen what follows it and leave
    // it alone.
    const juce::File bank(arguments[1].unquoted());
    const auto alias = arguments[2].unquoted();
    const auto timing = backend::UtauRenderer::sampleTiming(
        bank, alias, 62.0f, 100, true);
    if (!timing || !timing->hasRegions)
    {
        std::cout << "no_regions" << std::endl;
        completeCommand(3);
        return;
    }
    const std::array<double, 3> byHand { 0.2, 0.5, 0.8 };
    const auto report = [&](double seconds, const std::array<double, 3>* manual,
                            int velocity = 100)
    {
        const auto at = backend::UtauRenderer::sampleTiming(
            bank, alias, 62.0f, velocity, true);
        const auto leadIn = at ? at->preutteranceSeconds : 0.0;
        const auto split = backend::UtauRenderer::regionSplit(
            timing->regionSeconds, seconds, velocity, leadIn, manual);
        std::cout << (manual ? "manual" : "auto") << " " << seconds << "s v"
                  << velocity << " ->";
        for (const auto value : split.seconds)
            std::cout << " " << juce::String(value, 4);
        std::cout << "   (lead-in " << juce::String(leadIn, 4) << ")"
                  << std::endl;
        return std::pair<double, double> { split.seconds[0], leadIn };
    };
    std::cout << "source =";
    for (const auto value : timing->regionSeconds)
        std::cout << " " << juce::String(value, 4);
    std::cout << std::endl;
    const auto autoShort = report(0.40, nullptr).first;
    const auto autoLong = report(1.60, nullptr).first;
    const auto handShort = report(0.40, &byHand).first;
    const auto handLong = report(1.60, &byHand).first;
    // The end of the onset is the note start, so its length is the
    // lead-in -- at any consonant velocity.  Velocity decides where
    // the consonant begins, never where it finishes.
    const auto slow = report(0.80, nullptr, 50);
    const auto quick = report(0.80, nullptr, 200);
    const auto endsAtTheNote =
        std::abs(slow.first - slow.second) < 1.0e-9
        && std::abs(quick.first - quick.second) < 1.0e-9
        && std::abs(slow.second - quick.second) > 0.005;
    // Moving the boundaries of the other three regions must leave
    // the consonant exactly where it was -- including the very first
    // move, which is what turns a note from planned to hand-placed.
    auto worstByHand = 0.0;
    const auto planned = report(0.80, nullptr).first;
    const std::array<std::array<double, 3>, 4> placements {{
        {{ 0.10, 0.40, 0.70 }}, {{ 0.30, 0.50, 0.60 }},
        {{ 0.05, 0.80, 0.90 }}, {{ 0.20, 0.25, 0.95 }} }};
    for (const auto& placement : placements)
    {
        const auto byHand = report(0.80, &placement).first;
        worstByHand = std::max(worstByHand, std::abs(byHand - planned));
    }
    const auto handsOffTheConsonant = worstByHand < 1.0e-9;

    const auto autoFixed = std::abs(autoShort - autoLong) < 1.0e-9;
    const auto handFixed = std::abs(handShort - handLong) < 1.0e-9;
    // And it is really the lead-in, not merely equal to itself:
    // pinning it to nothing would pass the test above while losing the
    // consonant altogether.
    const auto leadIn = timing->preutteranceSeconds;
    const auto isNatural = std::abs(autoShort - leadIn) < 1.0e-4
        && std::abs(handShort - leadIn) < 1.0e-4;
    // And the rest really does grow, or nothing was being stretched.
    const auto restGrows = std::abs((1.60 - handLong) - (0.40 - handShort))
        > 1.0;
    std::cout << "planned_onset=" << juce::String(planned, 4)
              << "|worst_by_hand=" << juce::String(worstByHand, 6)
              << "|hands_off_the_consonant=" << (handsOffTheConsonant ? 1 : 0)
              << "|auto_onset_fixed=" << (autoFixed ? 1 : 0)
              << "|manual_onset_fixed=" << (handFixed ? 1 : 0)
              << "|onset_is_the_lead_in=" << (isNatural ? 1 : 0)
              << "|ends_at_the_note_at_any_velocity="
              << (endsAtTheNote ? 1 : 0)
              << "|rest_absorbs_the_stretch=" << (restGrows ? 1 : 0)
              << std::endl;
    completeCommand(
        handsOffTheConsonant && autoFixed && handFixed && isNatural
            && endsAtTheNote && restGrows ? 0 : 4);
}

static void commandFlagsField(const juce::StringArray& arguments, Session&)
{
    // A long global Flags value did not fit the field it lives in, and
    // a value you cannot see all of is one you cannot check.  Clicking
    // into it opens it out; leaving folds it back.
    I18n flagStrings;
    ProjectModel flagProject;
    juce::String flagError;
    if (!flagProject.load(juce::File(arguments[1].unquoted()), flagError))
    {
        std::cout << "loaded=0|error=" << flagError << std::endl;
        completeCommand(3);
        return;
    }
    const auto flags = arguments[2].unquoted();
    const auto trackId = flagProject.snapshot().tracks.front().id;
    flagProject.setTrackUtauGlobalFlags(trackId, flags);
    TrackListComponent panel(flagProject, flagStrings);
    panel.setBounds(0, 0, 280, 600);
    panel.setSelectedTrack(trackId);
    panel.resized();

    const auto folded = panel.diagnosticFlagsFieldBounds();
    const auto textWidth = panel.diagnosticFlagsTextWidth();
    panel.diagnosticOpenFlagsField(true);
    const auto opened = panel.diagnosticFlagsFieldBounds();
    const auto openTextHeight = panel.diagnosticFlagsTextHeight();
    panel.diagnosticOpenFlagsField(false);
    const auto refolded = panel.diagnosticFlagsFieldBounds();

    // And once through the path a click really takes, which needs the
    // panel on the desktop for focus to be grantable at all.
    panel.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    panel.setVisible(true);
    panel.diagnosticFocusFlagsField();
    const auto focused = panel.diagnosticFlagsFieldHasFocus();
    const auto byFocus = panel.diagnosticFlagsFieldBounds();
    panel.removeFromDesktop();

    // The premise: this value really is too long for the folded field,
    // or opening it out would be proving nothing.
    const auto didNotFit = textWidth > folded.getWidth();
    const auto grew = opened.getWidth() > folded.getWidth();
    // Every line of it on screen at once.
    const auto showsAll = openTextHeight <= opened.getHeight();
    const auto foldsBack = refolded == folded;
    std::cout << "text_width=" << textWidth
              << "|folded=" << folded.getWidth() << "x" << folded.getHeight()
              << "|opened=" << opened.getWidth() << "x" << opened.getHeight()
              << "|open_text_height=" << openTextHeight
              << "|did_not_fit_folded=" << (didNotFit ? 1 : 0)
              << "|opened_wider=" << (grew ? 1 : 0)
              << "|shows_every_line=" << (showsAll ? 1 : 0)
              << "|folds_back=" << (foldsBack ? 1 : 0)
              << "|focus_taken=" << (focused ? 1 : 0)
              << "|by_focus=" << byFocus.getWidth() << "x" << byFocus.getHeight()
              << "|focus_opens_it="
              << (focused && byFocus == opened ? 1 : 0) << std::endl;
    completeCommand(
        didNotFit && grew && showsAll && foldsBack
            && focused && byFocus == opened ? 0 : 4);
}

static void commandEnvelopeShapes(const juce::StringArray& arguments, Session&)
{
    // In a frame of its own.  Every check is a branch of this one function,
    // and its stack frame holds the locals of all of them at once; this
    // one's -- a whole main window among them -- left so little stack that
    // painting the preset buttons overflowed it (0xC00000FD) and the picture
    // check exited without a word.  Inside a lambda they take stack only
    // while this check runs.
    const auto ok = [&]
    {
        // The loudness presets.  标准 and 柔起 must write exactly the points
        // they always have.  The others ramp straight in amplitude, which
        // only means anything if every place an envelope is read -- the
        // mixer, the roll, a saved project, a split, a paste, a point added
        // by hand -- reads it that way too.
        I18n strings;
        const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-envelope-" + juce::Uuid().toDashedString());
        // "bank" cannot be read as a note name; a uuid can.
        const auto folder = work.getChildFile("bank");
        folder.createDirectory();
        constexpr auto rate = 44100.0;
        {
            // A steady tone, so whatever changes in loudness is the envelope.
            juce::AudioBuffer<float> buffer(1, static_cast<int>(rate * 2.0));
            for (int index = 0; index < buffer.getNumSamples(); ++index)
                buffer.setSample(0, index, 0.5f * std::sin(static_cast<float>(
                    2.0 * juce::MathConstants<double>::pi * 220.0 * index / rate)));
            juce::WavAudioFormat format;
            std::unique_ptr<juce::FileOutputStream> stream(
                folder.getChildFile("tone.wav").createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> writer(
                format.createWriterFor(stream.get(), rate, 1, 16, {}, 0));
            if (writer != nullptr)
            {
                stream.release();
                writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
            }
        }
        folder.getChildFile("oto.ini").replaceWithText("tone.wav=aa,100,100,-1500,80,40\n");
        backend::UtauRenderer::invalidateVoicebankCache();

        ProjectModel project;
        const auto clipId = project.addAudioFile(folder.getChildFile("tone.wav"), 2.0, 0.0, {});
        const auto trackId = project.snapshot().tracks.front().id;
        project.setTrackCompose(trackId, true);
        project.setTrackPitchAlgorithm(trackId, PitchAlgorithm::utau);
        project.setTrackVoicebankDirectory(trackId, folder);
        constexpr auto noteStart = 0.5;
        const auto sung = project.addNote(clipId, noteStart, 0.6, 60.0f);
        // A second note well after it, to carry an envelope to.
        const auto other = project.addNote(clipId, 1.5, 0.3, 60.0f);
        project.setNoteLabel(sung, "aa");
        project.setNoteLabel(other, "aa");
        // Test envelope gain using the deterministic external K2 backend.
        project.setNotesUtauFlags({sung,other}, "K2");

        PianoRollComponent roll(project, strings);
        roll.setBounds(0, 0, 1400, 700);
        roll.setPixelsPerSecond(200.0f);
        roll.setFocusedTrack(trackId);
        roll.setFocusedClip(clipId);
        roll.diagnosticRefresh();

        const auto& presets = PianoRollComponent::envelopePresets();
        const auto presetNamed = [&presets](const char* name)
            -> const PianoRollComponent::EnvelopePreset*
        {
            for (const auto& preset : presets)
                if (preset.name == juce::String::fromUTF8(name)) return &preset;
            return nullptr;
        };
        const auto envelopeOf = [&project](const juce::String& id)
        {
            const auto current = project.snapshot();
            for (const auto& track : current.tracks)
                for (const auto& clip : track.clips)
                    for (const auto& note : clip.notes)
                        if (note.id == id) return note.amplitudeEnvelope;
            return std::vector<AmplitudeEnvelopePoint> {};
        };
        // Chosen from the list the toolbar is built from, applied the way a
        // click applies it.
        const auto applied = [&](const juce::String& id, const char* name)
        {
            roll.setSelectedNoteIds({ id });
            const auto* preset = presetNamed(name);
            const auto count = preset != nullptr ? roll.applyEnvelopePreset(*preset) : 0;
            roll.diagnosticRefresh();
            return count == 1 ? envelopeOf(id) : std::vector<AmplitudeEnvelopePoint> {};
        };
        // Where the note sounds, in seconds from its beat.
        const auto span = roll.diagnosticSoundingSpan(sung);
        const auto first = std::min(0.0, span.first - noteStart);
        const auto last = std::max(first + 0.02, span.second - noteStart);
        struct Expected { double time; float db; bool linear; };
        const auto matches = [](const std::vector<AmplitudeEnvelopePoint>& got,
                                const std::vector<Expected>& wanted)
        {
            if (got.size() != wanted.size()) return false;
            for (std::size_t index = 0; index < got.size(); ++index)
                if (std::abs(got[index].timeSeconds - wanted[index].time) > 1.0e-6
                    || std::abs(got[index].gainDb - wanted[index].db) > 1.0e-3f
                    || got[index].linearToNext != wanted[index].linear)
                    return false;
            return true;
        };
        const auto db = [](double percent)
        {
            return static_cast<float>(20.0 * std::log10(percent / 100.0));
        };

        // Offered in this order: onsets, then endings.
        juce::StringArray names;
        for (const auto& preset : presets) names.add(preset.name);
        const auto offeredInOrder = names.joinIntoString(",")
            == juce::String::fromUTF8("标准,柔起,缓起,渐弱,句尾,短收");

        // Standard uses the same linear-amplitude trapezoid as new CVVC phonemes.
        const auto keptAsTheyWere = first < -0.05
            && matches(applied(sung, "标准"), { { first, -60.0f, true },
                { first + 0.005, 0.0f, true }, { last - 0.035, 0.0f, true },
                { last, -60.0f, true } })
            && matches(applied(sung, "柔起"), { { first, -60.0f, false },
                { first + 0.015, 0.0f, false }, { last - 0.035, 0.0f, false },
                { last, -60.0f, false } });

        // The new ones, point by point.  缓起 reaches full level 50 ms after
        // the beat, not after the consonant starts.
        const auto newShapesAsDesigned =
            matches(applied(sung, "缓起"), { { first, -60.0f, true },
                { first + 0.005, db(60.0), true }, { 0.05, 0.0f, true },
                { last - 0.035, 0.0f, true }, { last, -60.0f, false } })
            && matches(applied(sung, "渐弱"), { { first, -60.0f, true },
                { first + 0.005, 0.0f, true }, { last - 0.035, db(80.0), true },
                { last, -60.0f, false } })
            && matches(applied(sung, "短收"), { { first, -60.0f, true },
                { first + 0.005, 0.0f, true }, { last - 0.010, 0.0f, true },
                { last, -60.0f, false } })
            && matches(applied(sung, "句尾"), { { first, -60.0f, true },
                { first + 0.005, 0.0f, true }, { last - 0.150, 0.0f, true },
                { last - 0.060, db(50.0), true }, { last, -60.0f, false } });
        // 句尾 stays on the note for everything below.
        const auto phraseEnd = envelopeOf(sung);

        // A note too short for a shape gets thirds, never crossed points.
        const auto* ending = presetNamed("句尾");
        const auto thirds = ending != nullptr
            ? PianoRollComponent::envelopePresetPoints(*ending, -0.03, 0.09)
            : std::vector<AmplitudeEnvelopePoint> {};
        const auto shortNoteGetsThirds = matches(thirds, { { -0.03, -60.0f, true },
            { 0.01, 0.0f, true }, { 0.05, db(50.0), true }, { 0.09, -60.0f, false } });

        // Heard straight in amplitude.  Halfway through the final 60 ms the
        // fade from half level is at a quarter; straight in dB it would be
        // at 2%.
        const auto rendered = [&]() -> std::pair<double, double>
        {
            AudioEngine engine;
            if (arguments.size() >= 2)
                engine.setUtauResamplerFile(juce::File(arguments[1].unquoted()));
            engine.setUtauRenderNoteSelection({ sung });
            engine.syncProject(project.snapshot());
            for (int spin = 0; spin < 600 && !engine.renderProgress(); ++spin)
                juce::Thread::sleep(5);
            for (int spin = 0; spin < 1200 && engine.renderProgress(); ++spin)
                juce::Thread::sleep(50);
            juce::Thread::sleep(200);
            auto output = work.getChildFile("out.wav");
            output.deleteFile();
            juce::String error;
            if (!engine.exportWav(output, error)) return { -1.0, -1.0 };
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            auto reader = std::unique_ptr<juce::AudioFormatReader>(
                formats.createReaderFor(output));
            if (reader == nullptr) return { -1.0, -1.0 };
            juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels),
                                            static_cast<int>(reader->lengthInSamples));
            reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
            const auto outputRate = reader->sampleRate;
            reader.reset();
            output.deleteFile();
            const auto rms = [&](double centreSeconds)
            {
                const auto half = static_cast<int>(outputRate * 0.01);
                const auto centre = static_cast<int>(outputRate * centreSeconds);
                auto sum = 0.0;
                auto count = 0;
                for (int index = centre - half; index < centre + half; ++index)
                    if (index >= 0 && index < buffer.getNumSamples())
                    {
                        const auto value = buffer.getSample(0, index);
                        sum += static_cast<double>(value) * value;
                        ++count;
                    }
                return count > 0 ? std::sqrt(sum / count) : 0.0;
            };
            // The held level mid-note, and halfway through the final fade.
            return { rms(noteStart + 0.25), rms(noteStart + last - 0.030) };
        };
        const auto [held, fading] = rendered();
        const auto fadeRatio = held > 1.0e-4 ? fading / held : 0.0;
        const auto heardStraightInAmplitude = fadeRatio > 0.17 && fadeRatio < 0.33;

        // Drawn as it is heard: the roll reads the same quarter there.
        const auto drawnDb = PianoRollComponent::diagnosticAmplitudeDbAt(
            roll.diagnosticDrawnEnvelope(sung), last - 0.030);
        const auto drawnAsHeard = std::abs(drawnDb - db(25.0)) < 0.05f;

        // The same points asking for dB are a different envelope, and one
        // step of undo takes it back.
        auto inDb = phraseEnd;
        for (auto& point : inDb) point.linearToNext = false;
        const auto flagAloneIsAChange = project.setNotesAmplitudeEnvelopes({ { sung, inDb } })
            && envelopeOf(sung).size() == phraseEnd.size()
            && !envelopeOf(sung)[1].linearToNext;
        project.undo();
        const auto backToTheCurve = envelopeOf(sung).size() == phraseEnd.size()
            && envelopeOf(sung)[1].linearToNext;

        // Saved and opened again.
        const auto sameFlags = [&phraseEnd](const std::vector<AmplitudeEnvelopePoint>& points)
        {
            if (points.size() != phraseEnd.size()) return false;
            for (std::size_t index = 0; index < points.size(); ++index)
                if (points[index].linearToNext != phraseEnd[index].linearToNext) return false;
            return true;
        };
        const auto saved = work.getChildFile("envelope.hjpx");
        juce::String saveError, loadError;
        auto survivesSaving = false;
        if (project.save(saved, saveError))
        {
            ProjectModel reopened;
            if (reopened.load(saved, loadError))
            {
                const auto reloaded = reopened.snapshot();
                for (const auto& track : reloaded.tracks)
                    for (const auto& clip : track.clips)
                        for (const auto& note : clip.notes)
                            if (note.id == sung)
                                survivesSaving = sameFlags(note.amplitudeEnvelope);
            }
        }

        // Carried to another note, as a drag in the lane carries it to the
        // selection: its ramps stay straight in amplitude.
        const auto pasteKeepsTheCurve = sameFlags(
            roll.diagnosticMapAmplitudeEnvelope(phraseEnd, sung, other));

        // A point added by hand inside a ramp: on the curve, and both halves
        // of the ramp still straight in amplitude.
        const auto added = PianoRollComponent::envelopeWithPointAt(phraseEnd, last - 0.030);
        const auto insertedPointKeepsTheCurve = added.size() == phraseEnd.size() + 1
            && std::abs(added[4].timeSeconds - (last - 0.030)) < 1.0e-9
            && std::abs(added[4].gainDb - db(25.0)) < 0.05f
            && added[3].linearToNext && added[4].linearToNext;

        // Split inside a ramp -- halfway down from full level to half -- the
        // cut is on the curve, and the half after it carries on the same way.
        const auto rightHalf = project.splitNote(sung, last - 0.105);
        const auto leftHalf = envelopeOf(sung);
        const auto afterCut = envelopeOf(rightHalf);
        const auto splitGainOnTheCurve = !leftHalf.empty()
            && std::abs(leftHalf.back().gainDb - db(75.0)) < 0.05f;
        const auto splitFlagKept = !afterCut.empty() && afterCut.front().linearToNext;

        // Refreshing texts must keep exactly one picker with all six
        // entries, in the authoritative preset order.
        MainComponent window;
        window.setBounds(0, 0, 1280, 760);
        window.diagnosticRefreshTexts();
        const auto layout = window.diagnosticEnvelopePresetLayout();
        auto toolbarOffersEvery = layout.items.size() == static_cast<int>(presets.size());
        for(std::size_t index=0;toolbarOffersEvery && index<presets.size();++index)
            toolbarOffersEvery=layout.items[static_cast<int>(index)]==presets[index].name;
        const auto toolbarFits=toolbarOffersEvery && layout.picker.getWidth()==110
            && layout.picker.getRight()<=layout.rightControlsStart
            && layout.viewMenu.isEmpty() && window.diagnosticHasEditorViewItems();
        work.deleteRecursively();

        const auto passed = offeredInOrder && keptAsTheyWere && newShapesAsDesigned
            && shortNoteGetsThirds && heardStraightInAmplitude && drawnAsHeard
            && flagAloneIsAChange && backToTheCurve && survivesSaving
            && pasteKeepsTheCurve && insertedPointKeepsTheCurve
            && splitGainOnTheCurve && splitFlagKept && toolbarOffersEvery && toolbarFits;
        std::cout << "offered_in_order=" << (offeredInOrder ? 1 : 0)
                  << "|kept_as_they_were=" << (keptAsTheyWere ? 1 : 0)
                  << "|new_shapes_as_designed=" << (newShapesAsDesigned ? 1 : 0)
                  << "|short_note_gets_thirds=" << (shortNoteGetsThirds ? 1 : 0)
                  << "|heard_straight_in_amplitude=" << (heardStraightInAmplitude ? 1 : 0)
                  << "|drawn_as_heard=" << (drawnAsHeard ? 1 : 0)
                  << "|flag_alone_is_a_change=" << (flagAloneIsAChange ? 1 : 0)
                  << "|back_to_the_curve=" << (backToTheCurve ? 1 : 0)
                  << "|survives_saving=" << (survivesSaving ? 1 : 0)
                  << "|paste_keeps_the_curve=" << (pasteKeepsTheCurve ? 1 : 0)
                  << "|inserted_point_keeps_the_curve=" << (insertedPointKeepsTheCurve ? 1 : 0)
                  << "|split_gain_on_the_curve=" << (splitGainOnTheCurve ? 1 : 0)
                  << "|split_flag_kept=" << (splitFlagKept ? 1 : 0)
                  << "|toolbar_offers_every=" << (toolbarOffersEvery ? 1 : 0)
                  << "|toolbar_fits=" << (toolbarFits ? 1 : 0)
                  << "|fade_ratio=" << juce::String(fadeRatio, 3)
                  << "|drawn_db=" << juce::String(drawnDb, 2)
                  << "|split_db=" << juce::String(leftHalf.empty() ? 0.0f
                                                                    : leftHalf.back().gainDb, 3)
                  << "|span=" << juce::String(first, 3) << ".." << juce::String(last, 3)
                  << "|view=" << layout.viewMenu.getX() << ".." << layout.viewMenu.getRight()
                  << "|right_controls=" << layout.rightControlsStart
                  << "|resampler=" << (arguments.size() >= 2 ? 1 : 0)
                  << std::endl;
        return passed;
    }();
    completeCommand(ok ? 0 : 4);
}

std::span<const Command> envelopeCommands()
{
    static constexpr Command cases[] {
        { "--smoke-splice-envelope", 1, commandSpliceEnvelope },
        { "--smoke-lane-marquee", 1, commandLaneMarquee },
        { "--smoke-flag-lane", 2, commandFlagLane },
        { "--smoke-lane-labels", 0, commandLaneLabels },
        { "--smoke-region-guides", 1, commandRegionGuides },
        { "--smoke-flag-curve-mode", 0, commandFlagCurveMode },
        { "--smoke-flag-point-value", 1, commandFlagPointValue },
        { "--smoke-flag-overlap", 2, commandFlagOverlap },
        { "--smoke-envelope-lanes", 0, commandEnvelopeLanes },
        { "--smoke-envelope-base", 0, commandEnvelopeBase },
        { "--smoke-region-split", 2, commandRegionSplit },
        { "--smoke-flags-field", 2, commandFlagsField },
        { "--smoke-envelope-shapes", 0, commandEnvelopeShapes },
    };
    return cases;
}
}
