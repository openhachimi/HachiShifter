#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../Pinyin.h"
#include "../backend/McpServer.h"
#include "../backend/UtauRenderer.h"
#include "../backend/UstImporter.h"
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
#include "MidiImportTempoSmoke.h"

namespace hachi::cli
{
static void commandLoadTiming(const juce::StringArray& arguments, Session&)
{
    // Where the time goes when a project is opened, and a guard on
    // the one phase that was pathological.  read_bytes_ms is the same
    // parse read straight off the file, kept as the control: it is
    // measured on this machine in this run, so the check is a ratio
    // and does not care how fast the machine is.
    const auto ms = [](auto&& work)
    {
        const auto started = juce::Time::getMillisecondCounterHiRes();
        work();
        return juce::Time::getMillisecondCounterHiRes() - started;
    };
    I18n strings;
    ProjectModel project;
    juce::String loadError;
    auto loaded = false;
    // The two halves of the load, separately: reading the bytes, then
    // turning them into a project.
    const juce::File projectFile(arguments[1].unquoted());
    auto readMs = 0.0;
    {
        juce::ValueTree tree;
        if (auto stream = projectFile.createInputStream())
            readMs = ms([&] { tree = juce::ValueTree::readFromStream(*stream); });
    }
    // The same parse, from memory instead of straight off the file.
    auto memoryMs = 0.0;
    auto slurpMs = 0.0;
    {
        juce::MemoryBlock bytes;
        slurpMs = ms([&] { projectFile.loadFileAsData(bytes); });
        juce::ValueTree tree;
        memoryMs = ms([&]
        {
            juce::MemoryInputStream stream(bytes, false);
            tree = juce::ValueTree::readFromStream(stream);
        });
    }
    const auto loadMs = ms([&]
    {
        loaded = project.load(projectFile, loadError);
    });
    if (!loaded)
    {
        std::cout << "loaded=0|error=" << loadError << std::endl;
        completeCommand(3);
        return;
    }
    auto notes = 0, tracks = 0;
    juce::StringArray banks;
    for (const auto& track : project.snapshot().tracks)
    {
        ++tracks;
        if (track.voicebankDirectory.isDirectory())
            banks.addIfNotAlreadyThere(
                track.voicebankDirectory.getFullPathName());
        for (const auto& clip : track.clips) notes += clip.notes.size();
    }

    std::unique_ptr<PianoRollComponent> roll;
    const auto buildMs = ms([&]
    {
        roll = std::make_unique<PianoRollComponent>(project, strings);
        roll->setBounds(0, 0, 1600, 900);
        roll->resized();
    });
    // The first refresh pays for reading every voicebank the project
    // uses; the second is what an ordinary edit costs afterwards.
    const auto firstRefreshMs = ms([&] { roll->diagnosticRefresh(); });
    const auto secondRefreshMs = ms([&] { roll->diagnosticRefresh(); });
    const auto paintMs = ms([&]
    {
        juce::Image image(juce::Image::ARGB, 1600, 900, true);
        juce::Graphics g(image);
        roll->paintEntireComponent(g, true);
    });
    const auto scratch = juce::File::getSpecialLocation(
        juce::File::tempDirectory).getChildFile("hachi-load-timing.hjpx");
    scratch.deleteFile();
    juce::String saveError;
    const auto saveMs = ms([&] { project.save(scratch, saveError); });
    scratch.deleteFile();
    AudioEngine engine;
    const auto syncMs = ms([&] { engine.syncProject(project.snapshot()); });
    const auto resyncMs = ms([&] { engine.syncProject(project.snapshot()); });

    // Opening a project must not cost what reading it a field at a
    // time costs.  A quarter of that is a wide margin -- it was above
    // it, at 2610 ms against 2833 -- and well clear of the 44 ms the
    // whole load takes once the bytes are read in one go.
    const auto loadIsNotByField = loadMs < readMs / 4.0;
    std::cout << "notes=" << notes << "|tracks=" << tracks
              << "|voicebanks=" << banks.size()
              << "|load_is_not_read_field_by_field="
              << (loadIsNotByField ? 1 : 0)
              << "|read_bytes_ms=" << juce::String(readMs, 1)
              << "|slurp_ms=" << juce::String(slurpMs, 1)
              << "|parse_from_memory_ms=" << juce::String(memoryMs, 1)
              << "|load_ms=" << juce::String(loadMs, 1)
              << "|save_ms=" << juce::String(saveMs, 1)
              << "|build_roll_ms=" << juce::String(buildMs, 1)
              << "|first_refresh_ms=" << juce::String(firstRefreshMs, 1)
              << "|second_refresh_ms=" << juce::String(secondRefreshMs, 1)
              << "|paint_ms=" << juce::String(paintMs, 1)
              << "|sync_ms=" << juce::String(syncMs, 1)
              << "|resync_ms=" << juce::String(resyncMs, 1)
              << std::endl;
    completeCommand(loadIsNotByField ? 0 : 4);
}

static void commandNativeHjm(const juce::StringArray&, Session&)
{
    const auto audio = juce::File::createTempFile("hachi-native-hjm");
    const auto projectFile = juce::File::createTempFile("hachi-native-project")
        .withFileExtension("hjpx");
    SampleRegionSetting row;
    row.name = "-";
    row.role = NativeSegmentRole::unknown;
    row.provenance = "melodyne";
    row.confidence = 0.0f;
    row.regionStartSeconds = 0.0;
    row.regionEndSeconds = 0.6;
    row.alignmentSeconds = 0.1;
    row.overlapSeconds = 0.025;
    row.amplitudeEnvelope = { { 0.0, -60.0f }, { 0.08, -2.0f },
        { 0.5, -2.0f }, { 0.6, -18.0f } };
    row.segments = {
        { "s1", "_", NativeSegmentRole::transition, 0.0, 0.1,
          "estimated", 0.5f, 0.1, 0.025, false, 0.5 },
        { "s2", "-", NativeSegmentRole::unknown, 0.1, 0.3,
          "melodyne", 0.0f, 0.1, 0.025, true, 1.0 },
        { "s3", "-", NativeSegmentRole::unknown, 0.3, 0.6,
          "melodyne", 0.0f, 0.1, 0.025, true, 1.0 }
    };
    juce::String annotationError;
    const auto saved = SampleSettings::save(audio, { row }, annotationError);
    const auto loaded = SampleSettings::loadOrDerive(audio, ProjectData{});
    const auto parsed = loaded.size() == 1 && loaded.front().hjmVersion >= 2
        && loaded.front().segments.size() == 3
        && loaded.front().segments[0].alias == "_"
        && loaded.front().segments[2].role == NativeSegmentRole::unknown
        && loaded.front().amplitudeEnvelope.size() == 4;
    ProjectModel model;
    const auto clipId = model.addAudioFile(audio, 0.6, 0.0, {});
    const auto native = model.snapshot().tracks.front().clips.front().notes.front();
    const auto bound = clipId.isNotEmpty() && native.label == "-"
        && native.nativeSegments.size() == 3
        && native.utauOverlapOverrideEnabled
        && native.amplitudeEnvelope.size() == 4;
    const auto projectSaved = model.save(projectFile, annotationError);
    ProjectModel reopened;
    const auto projectLoaded = reopened.load(projectFile, annotationError);
    auto roundTrip = false;
    if (projectLoaded)
    {
        const auto data = reopened.snapshot();
        roundTrip = !data.tracks.empty() && !data.tracks.front().clips.empty()
            && !data.tracks.front().clips.front().notes.empty()
            && data.tracks.front().clips.front().notes.front().nativeSegments.size() == 3;
    }
    audio.deleteFile();
    SampleSettings::sidecarFor(audio).deleteFile();
    projectFile.deleteFile();
    std::cout << "saved=" << (saved ? 1 : 0)
              << "|parsed_v2=" << (parsed ? 1 : 0)
              << "|bound_to_native_note=" << (bound ? 1 : 0)
              << "|native_label=" << native.label
              << "|native_segments=" << native.nativeSegments.size()
              << "|native_overlap=" << (native.utauOverlapOverrideEnabled ? 1 : 0)
              << "|native_amplitude=" << native.amplitudeEnvelope.size()
              << "|project_saved=" << (projectSaved ? 1 : 0)
              << "|project_round_trip=" << (roundTrip ? 1 : 0)
              << "|error=" << annotationError << std::endl;
    completeCommand(saved && parsed && bound && projectSaved && roundTrip ? 0 : 4);
}

static void commandUstPitch(const juce::StringArray& arguments, Session&)
{
    // A UST note with no pitch bend is sung on its own pitch to its
    // edges -- that is what UTAU does -- but every pair of abutting
    // notes read from one was given the editor's own 40 ms S transition,
    // in the renderer and on the roll alike.  Notes with a bend had
    // the ends of it replaced by the same transition.
    //
    // Notes: a (bend up from 3 semitones below), i and u (no bend), e
    // (bend down from 2 above), a rest, o (no bend).  Read as the
    // renderer will be sent them, and as the roll draws their handles.
    // The same notes with the transition switched back on must still
    // glide, which is how notes made in the editor behave.
    [&arguments]
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-ust-pitch-" + juce::Uuid().toDashedString());
        folder.createDirectory();
        const auto ust = folder.getChildFile("pitch.ust");
        ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\nTempo=120.00\r\n"
                            "Tracks=1\r\nProjectName=pitch\r\nMode2=True\r\n"
                            "[#0000]\r\nLength=480\r\nLyric=a\r\nNoteNum=60\r\n"
                            "PBS=-40;-30\r\nPBW=80\r\nPBY=\r\n"
                            "[#0001]\r\nLength=480\r\nLyric=i\r\nNoteNum=67\r\n"
                            "[#0002]\r\nLength=480\r\nLyric=u\r\nNoteNum=64\r\n"
                            "[#0003]\r\nLength=480\r\nLyric=e\r\nNoteNum=62\r\n"
                            "PBS=-30;20\r\nPBW=60\r\nPBY=\r\n"
                            "[#0004]\r\nLength=480\r\nLyric=R\r\nNoteNum=60\r\n"
                            "[#0005]\r\nLength=480\r\nLyric=o\r\nNoteNum=65\r\n"
                            "[#TRACKEND]\r\n");
        auto project = std::make_unique<ProjectModel>();
        juce::String error;
        juce::StringArray warnings;
        const auto built = project->addUstFile(ust, error, warnings,
            ProjectModel::UstImportMode::addTrack, nullptr, 0, TrackType::utau);
        const auto data = project->snapshot();
        std::map<juce::String, NoteData> byLabel;
        juce::String clipId, trackId;
        if (built)
        {
            trackId = data.tracks.front().id;
            clipId = data.tracks.front().clips.front().id;
            for (const auto& note : data.tracks.front().clips.front().notes)
                byLabel[note.label] = note;
        }
        expect("imported_five_notes", built && byLabel.size() == 5);
        expect("ust_notes_take_no_transition", std::all_of(byLabel.begin(), byLabel.end(),
            [](const auto& item) { return !item.second.utauAutoPitchTransition; }));

        const auto centsAt = [](const backend::UtauNoteRenderSpec& note, double time)
        {
            if (note.pitchCurve.empty()) return 0.0f;
            const auto right = std::lower_bound(note.pitchCurve.begin(), note.pitchCurve.end(), time,
                [](const backend::UtauPitchPoint& point, double value) { return point.timeSeconds < value; });
            if (right == note.pitchCurve.begin()) return right->cents;
            if (right == note.pitchCurve.end()) return note.pitchCurve.back().cents;
            const auto& left = *std::prev(right);
            const auto amount = right->timeSeconds > left.timeSeconds
                ? static_cast<float>((time - left.timeSeconds) / (right->timeSeconds - left.timeSeconds)) : 0.0f;
            return left.cents + (right->cents - left.cents) * amount;
        };
        const auto sent = [&](const ProjectData& project, const juce::String& clip)
        {
            std::map<juce::String, backend::UtauNoteRenderSpec> byAlias;
            for (auto& note : AudioEngine::diagnosticUtauRequestNotes(project, clip))
                byAlias[note.alias] = std::move(note);
            return byAlias;
        };

        // ---- as imported
        auto asImported = sent(data, clipId);
        const auto flat = [&asImported](const juce::String& alias)
        {
            const auto found = asImported.find(alias);
            return found != asImported.end() && !found->second.pitchCurve.empty()
                && std::all_of(found->second.pitchCurve.begin(), found->second.pitchCurve.end(),
                       [](const backend::UtauPitchPoint& point) { return std::abs(point.cents) < 1.0e-3f; });
        };
        // i and o are reached into by no bend.  u is: e's bend starts
        // thirty milliseconds before e, over u's tail, so u sits on its
        // pitch up to where it turns towards that bend -- and from the
        // bend's first point on, both notes sing it.
        const auto flatUntil = [&asImported](const juce::String& alias, double until)
        {
            const auto found = asImported.find(alias);
            return found != asImported.end() && !found->second.pitchCurve.empty()
                && std::all_of(found->second.pitchCurve.begin(), found->second.pitchCurve.end(),
                       [until](const backend::UtauPitchPoint& point)
                       {
                           return point.timeSeconds >= until || std::abs(point.cents) < 1.0e-3f;
                       });
        };
        expect("unbent_notes_sit_on_their_pitch", flat("i") && flat("o")
               && flatUntil("u", byLabel["u"].durationSeconds - 0.030 - 0.001));
        expect("and_a_tail_under_the_next_bend_sings_it",
               std::abs((byLabel["u"].midiNote + centsAt(asImported["u"], byLabel["u"].durationSeconds) / 100.0f)
                        - (byLabel["e"].midiNote + centsAt(asImported["e"], 0.0) / 100.0f)) < 0.01f
               && std::abs((byLabel["u"].midiNote + centsAt(asImported["u"], byLabel["u"].durationSeconds - 0.010) / 100.0f)
                        - (byLabel["e"].midiNote + centsAt(asImported["e"], -0.010) / 100.0f)) < 0.01f);
        // Held to the edges: nothing leads into them from the note before.
        expect("unbent_notes_start_on_their_pitch",
               std::abs(centsAt(asImported["i"], -0.015)) < 1.0e-3f
               && std::abs(centsAt(asImported["i"], 0.001)) < 1.0e-3f
               && std::abs(centsAt(asImported["u"], 0.001)) < 1.0e-3f);
        // A bend is sung as written, its tail and its head alike.
        const auto asWritten = [&](const juce::String& alias)
        {
            const auto& note = byLabel[alias];
            const auto& spec = asImported[alias];
            auto worst = 0.0f;
            for (auto time = -0.030; time <= note.durationSeconds + 1.0e-9; time += 0.005)
            {
                const auto written = (evaluatePitchCurve(note.pitchControlPoints, time) - note.midiNote) * 100.0f;
                worst = std::max(worst, std::abs(centsAt(spec, time) - written));
            }
            return worst;
        };
        const auto aWorst = asWritten("a");
        const auto eWorst = asWritten("e");
        report.add("bend_deviation_cents=a:" + juce::String(aWorst, 2) + ",e:" + juce::String(eWorst, 2));
        expect("bends_sung_as_written", aWorst < 0.5f && eWorst < 0.5f
               && !byLabel["a"].pitchControlPoints.empty() && !byLabel["e"].pitchControlPoints.empty());
        expect("bend_head_starts_where_written", std::abs(centsAt(asImported["e"], -0.030) - 200.0f) < 1.0f
               && std::abs(centsAt(asImported["a"], -0.040) + 300.0f) < 1.0f);

        const auto& u = byLabel["u"];
        const auto& e = byLabel["e"];
        auto leadMatches = true, gapPreserved = true, selectedMatches = true, velocityMatches = true;
        for (const auto mode : {UtauMode::classic,UtauMode::jie,UtauMode::mou})
        {
            auto split = data;
            auto& track = split.tracks.front();
            track.utauMode = mode;
            auto& first = track.clips.front();
            auto second = first;
            first.notes = {u};
            first.durationSeconds = e.startSeconds;
            second.id = "next-clip";
            second.startSeconds = e.startSeconds;
            second.notes = {e};
            second.notes.front().startSeconds = 0;
            track.clips.push_back(second);
            const auto left = AudioEngine::diagnosticUtauRequestNotes(split, clipId, {u.id});
            const auto right = AudioEngine::diagnosticUtauRequestNotes(split, second.id, {e.id});
            if (left.size()!=1 || right.size()!=1 || !left[0].timelinePitchCents || !right[0].timelinePitchCents)
            { selectedMatches = false; continue; }
            for (int ms = -30; ms <= 30; ++ms)
            {
                const auto t = ms*.001;
                const auto desired = evaluatePitchCurve(e.pitchControlPoints,t);
                const auto matches = [&](const auto& spec,double local)
                {return spec.timelinePitchCents && std::abs((desired-spec.midiNote)*100.f-spec.timelinePitchCents(local)) < .5f;};
                leadMatches &= matches(asImported["u"],u.durationSeconds+t) && matches(asImported["e"],t);
                selectedMatches &= matches(left.front(),u.durationSeconds+t) && matches(right.front(),t);
            }
            const juce::String alphabet("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/");
            for (const auto velocity : {60,100,200})
            {
                track.clips.back().notes.front().utauConsonantVelocity = velocity;
                const auto request = AudioEngine::diagnosticUtauRequestNotes(split,second.id);
                if (request.size()!=1 || request.front().consonantVelocity!=velocity)
                { velocityMatches = false; continue; }
                const auto lead = backend::scaledUtauPreutterance(.12,.18,.5,velocity);
                const auto wire = backend::UtauRenderer::diagnosticPitchbend(request.front(),120,lead,.5+lead);
                int samples = 0;
                for (int k=0; k+1<wire.length(); k+=2)
                {
                    const auto t = (k/2)*60./(120*96)-lead;
                    if (t<-.030 || t>.030) continue;
                    const auto code=alphabet.indexOfChar(wire[k])*64+alphabet.indexOfChar(wire[k+1]);
                    const auto cents=code>=2048 ? code-4096 : code;
                    velocityMatches &= std::abs(cents-(evaluatePitchCurve(e.pitchControlPoints,t)-e.midiNote)*100.f)<.61f;
                    ++samples;
                }
                velocityMatches &= samples>=10;
            }
            track.clips.back().startSeconds += .005;
            const auto gap = AudioEngine::diagnosticUtauRequestNotes(split,clipId);
            gapPreserved &= gap.size()==1 && std::abs(centsAt(gap.front(),u.durationSeconds-.01)) < .001f;
        }
        expect("ust_both_oto_sides_read_same_bend",leadMatches);
        expect("ust_selected_across_clips_three_modes",selectedMatches);
        expect("ust_pitchbend_wire_at_three_velocities",velocityMatches);
        expect("ust_no_transfer_over_gap",gapPreserved);

        // A bend can begin before a short intervening note. Editing
        // the next clip must release the earlier body and its cache.
        auto shortNote = data;
        auto& clips = shortNote.tracks.front().clips;
        auto nextClip = clips.front();
        auto tiny = u;
        tiny.id = "short";
        tiny.startSeconds = e.startSeconds-.012;
        tiny.durationSeconds = .012;
        clips.front().notes = {u,tiny};
        clips.front().notes.front().durationSeconds -= .012;
        clips.front().durationSeconds = e.startSeconds;
        nextClip.id = "edited";
        nextClip.startSeconds = e.startSeconds;
        nextClip.notes = {e};
        nextClip.notes.front().startSeconds = 0;
        clips.push_back(nextClip);
        const auto beforeEdit = AudioEngine::diagnosticUtauRenderKey(shortNote,clipId);
        const auto underLead = AudioEngine::diagnosticUtauRequestNotes(shortNote,clipId,{u.id});
        clips.back().notes.front().pitchControlPoints.front().timeSeconds = -.008;
        const auto released = AudioEngine::diagnosticUtauRequestNotes(shortNote,clipId,{u.id});
        expect("ust_long_lead_and_edit_across_short_note",underLead.size()==1 && released.size()==1
            && std::abs(centsAt(underLead.front(),u.durationSeconds-.020)
                -(evaluatePitchCurve(e.pitchControlPoints,-.020)-u.midiNote)*100.f)<.5f
            && std::abs(centsAt(released.front(),u.durationSeconds-.020))<.001f
            && beforeEdit!=AudioEngine::diagnosticUtauRenderKey(shortNote,clipId));
        clips.back().notes.front().pitchControlPoints = e.pitchControlPoints;
        clips.front().notes.back().label = "RR";
        const auto overRest = AudioEngine::diagnosticUtauRequestNotes(shortNote,clipId,{u.id});
        expect("ust_no_transfer_over_explicit_rest",overRest.size()==1
            && std::abs(centsAt(overRest.front(),u.durationSeconds-.020))<.001f);

        // ---- the same notes with the editor's transition on
        auto withTransition = data;
        for (auto& track : withTransition.tracks)
            for (auto& clip : track.clips)
                for (auto& note : clip.notes)
                    note.utauAutoPitchTransition = true;
        auto glided = sent(withTransition, clipId);
        // The transition runs from where one note's own line ends to
        // where the next one's begins, so it is read across the
        // boundary rather than at one instant of it: by the note's own
        // start it may already have arrived, which is what the roll
        // draws once the points either side have been dragged apart.
        const auto glideReach = [&centsAt](const backend::UtauNoteRenderSpec& note)
        {
            auto reach = 0.0f;
            for (auto time = -0.15; time <= 0.05 + 1.0e-9; time += 0.001)
                reach = std::max(reach, std::abs(centsAt(note, time)));
            return reach;
        };
        report.add("glide_reach=" + juce::String(glideReach(glided["i"]), 1)
                   + "," + juce::String(glideReach(glided["u"]), 1)
                   + ",at_start=" + juce::String(centsAt(glided["i"], 0.0), 1)
                   + "," + juce::String(centsAt(glided["u"], 0.0), 1)
                   + ",heads=" + juce::String(glided["i"].pitchCurve.empty() ? 0.0
                         : glided["i"].pitchCurve.front().timeSeconds, 3)
                   + "," + juce::String(glided["u"].pitchCurve.empty() ? 0.0
                         : glided["u"].pitchCurve.front().timeSeconds, 3));
        expect("editor_notes_still_glide", glideReach(glided["i"]) > 50.0f
               && glideReach(glided["u"]) > 50.0f);
        expect("render_hash_follows_the_switch",
               AudioEngine::utauNoteRenderHash(byLabel["i"])
                   != AudioEngine::utauNoteRenderHash(withTransition.tracks.front().clips.front().notes[1]));

        // ---- the roll draws what is sung
        {
            I18n strings;
            auto roll = std::make_unique<PianoRollComponent>(*project, strings);
            roll->setBounds(0, 0, 1200, 600);
            roll->setFocusedTrack(trackId);
            roll->diagnosticRefresh();
            // i: reached into by nothing, its handles at its two edges.
            const auto anchors = roll->diagnosticPitchAnchors(byLabel["i"].id);
            expect("roll_unbent_handles_at_the_edges", anchors.size() >= 2
                && std::abs(anchors.front().timeSeconds) < 1.0e-9
                && std::abs(anchors.back().timeSeconds - byLabel["i"].durationSeconds) < 1.0e-9
                && std::all_of(anchors.begin(), anchors.end(), [&](const auto& point)
                       { return std::abs(point.targetMidi - byLabel["i"].midiNote) < 1.0e-4f; }));
            // u: e's bend owns the end of it, so u offers no handle
            // there -- one would sit on e's bend and move nothing.
            const auto ceded = roll->diagnosticOfferedPitchAnchors(byLabel["u"].id);
            expect("roll_cedes_what_the_next_bend_owns", !ceded.empty()
                && std::abs(ceded.front().timeSeconds) < 1.0e-9
                && std::all_of(ceded.begin(), ceded.end(), [&](const auto& point)
                       { return point.timeSeconds < byLabel["u"].durationSeconds - 0.030 - 1.0e-6
                             && std::abs(point.targetMidi - byLabel["u"].midiNote) < 1.0e-4f; }));

            const auto displayed = roll->diagnosticPitchLineAt(e.id,e.startSeconds-.01);
            expect("roll_shows_imported_lead", displayed &&
                std::abs(*displayed-evaluatePitchCurve(e.pitchControlPoints,-.01)) < .005f);
            auto transitionProject = std::make_unique<ProjectModel>();
            transitionProject->replace(withTransition);
            auto transitionRoll = std::make_unique<PianoRollComponent>(*transitionProject, strings);
            transitionRoll->setBounds(0, 0, 1200, 600);
            transitionRoll->setFocusedTrack(trackId);
            transitionRoll->diagnosticRefresh();
            const auto inset = transitionRoll->diagnosticPitchAnchors(byLabel["i"].id);
            expect("roll_editor_handles_inset", inset.size() >= 2 && inset.front().timeSeconds > 0.005
                && inset.back().timeSeconds < byLabel["i"].durationSeconds - 0.005);
        }

        // ---- saved and read back; and a project saved before the switch existed
        const auto saved = folder.getChildFile("pitch.hjpx");
        juce::String saveError;
        auto roundTrip = false;
        if (project->save(saved, saveError))
        {
            ProjectModel reread;
            juce::String loadError;
            if (reread.load(saved, loadError))
            {
                // A copy: a range-for over snapshot() reads what the
                // temporary has already freed.
                const auto readBack = reread.snapshot();
                const auto& notes = readBack.tracks.front().clips.front().notes;
                roundTrip = notes.size() == 5;
                for (const auto& note : notes)
                    roundTrip = roundTrip && !note.utauAutoPitchTransition;
                const auto restored = sent(readBack,readBack.tracks.front().clips.front().id);
                roundTrip = roundTrip && restored.contains("u") && restored.at("u").timelinePitchCents
                    && std::abs(restored.at("u").timelinePitchCents(u.durationSeconds-.01)
                        -(evaluatePitchCurve(e.pitchControlPoints,-.01)-u.midiNote)*100.f)<.5f;
            }
        }
        expect("switch_survives_saving", roundTrip);
        auto olderGlides = false;
        {
            juce::MemoryBlock bytes;
            saved.loadFileAsData(bytes);
            juce::MemoryInputStream stream(bytes, false);
            auto tree = juce::ValueTree::readFromStream(stream);
            std::function<void(juce::ValueTree)> strip = [&strip](juce::ValueTree node)
            {
                node.removeProperty("utauAutoPitchTransition", nullptr);
                for (auto child : node) strip(child);
            };
            strip(tree);
            const auto older = folder.getChildFile("older.hjpx");
            {
                juce::FileOutputStream out(older);
                if (out.openedOk()) { out.setPosition(0); out.truncate(); tree.writeToStream(out); }
            }
            ProjectModel reread;
            juce::String loadError;
            if (reread.load(older, loadError))
            {
                const auto readBack = reread.snapshot();
                const auto& notes = readBack.tracks.front().clips.front().notes;
                olderGlides = notes.size() == 5;
                for (const auto& note : notes)
                    olderGlides = olderGlides && note.utauAutoPitchTransition;
            }
        }
        expect("older_projects_keep_gliding", olderGlides);

        // ---- real songs named on the command line, note by note
        auto leadSamples = 0, realNotes = 0, realBent = 0, realFlat = 0, realVibrato = 0;
        auto realWorst = 0.0f, realVibratoWorst = 0.0f, realUnderWorst = 0.0f;
        auto realOk = true;
        for (int index = 1; index < arguments.size(); ++index)
        {
            const juce::File real(arguments[index].unquoted());
            ProjectModel song;
            juce::String songError;
            juce::StringArray songWarnings;
            if (!song.addUstFile(real, songError, songWarnings,
                    ProjectModel::UstImportMode::addTrack, nullptr, 0, TrackType::utau)) { realOk = false; continue; }
            const auto songData = song.snapshot();
            const auto& songClip = songData.tracks.front().clips.front();
            const auto specs = AudioEngine::diagnosticUtauRequestNotes(songData, songClip.id);
            if (specs.size() != songClip.notes.size()) { realOk = false; continue; }
            const auto& notes = songClip.notes;
            // Compare actual requested pitch with the imported control points
            // on an independent 1 ms grid. A rest ends a run. Only an
            // explicit lead can replace earlier music before a note starts.
            for (std::size_t k = 0; k < notes.size(); ++k)
            {
                const auto& note = notes[k];
                const auto& spec = specs[k];
                ++realNotes;
                if (note.pitchControlPoints.empty()) ++realFlat; else ++realBent;
                if (note.vibratoEnabled) ++realVibrato;
                if (!spec.timelinePitchCents) { realOk = false; continue; }
                std::vector<std::size_t> leads;
                for (auto j = k+1; j < notes.size(); ++j)
                {
                    const auto& n = notes[j];
                    if (std::abs(n.startSeconds-notes[j-1].startSeconds-notes[j-1].durationSeconds) >= .002) break;
                    if (n.pitchControlPoints.size() >= 2 && n.ustBaseline.contains("\"PBS\"")
                        && n.pitchControlPoints.front().timeSeconds<0
                        && n.startSeconds + n.pitchControlPoints.front().timeSeconds < note.startSeconds + note.durationSeconds)
                        leads.push_back(j);
                }
                for (int ms = 0; ms*.001 < note.durationSeconds-1.e-8; ++ms)
                {
                    const auto at = note.startSeconds + ms*.001;
                    const auto* owner = &note;
                    for (auto j : leads)
                        if (at >= notes[j].startSeconds + notes[j].pitchControlPoints.front().timeSeconds)
                            owner = &notes[j];
                    const auto time = at - owner->startSeconds;
                    const auto target = owner->pitchControlPoints.empty() ? owner->midiNote
                        : evaluatePitchCurve(owner->pitchControlPoints, time);
                    const auto expected = (target-note.midiNote)*100.f +
                        static_cast<float>(vibratoCentsAt(*owner,juce::jlimit(0.,owner->durationSeconds,time)));
                    const auto missed = std::max(std::abs(spec.timelinePitchCents(ms*.001)-expected),
                        std::abs(centsAt(spec,at-note.startSeconds)-expected));
                    if (!std::isfinite(missed)) realOk = false;
                    if (owner == &note) realWorst = std::max(realWorst, missed);
                    else { ++leadSamples; realUnderWorst = std::max(realUnderWorst, missed); }
                    if (owner->vibratoEnabled) realVibratoWorst = std::max(realVibratoWorst, missed);
                }
            }
        }
        if (arguments.size() > 1)
        {
            report.add("real_notes=" + juce::String(realNotes) + ",bent=" + juce::String(realBent)
                       + ",flat=" + juce::String(realFlat)
                       + ",with_vibrato=" + juce::String(realVibrato)
                       + ",worst_cents=" + juce::String(realWorst, 2)
                       + ",worst_cents_with_vibrato=" + juce::String(realVibratoWorst, 2)
                       + ",lead_samples=" + juce::String(leadSamples)
                       + ",worst_cents_under_the_next_bend=" + juce::String(realUnderWorst, 2));
            expect("real_songs_sung_as_written", realOk && realNotes > 0 && realWorst < 0.5f);
            expect("and_every_tail_under_a_bend_sings_it", realUnderWorst < 0.5f);
        }

        folder.deleteRecursively();
        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandUstVibrato(const juce::StringArray& arguments, Session&)
{
    // A UST writes a vibrato as VBR: how much of the note's end it
    // covers, one swing, its depth, the fade in and out, the phase it
    // starts at, and how far its centre is moved.  None of it was read
    // -- every imported note came in without a vibrato.
    //
    // Read here out of the curves the renderer is sent, which is where
    // a vibrato ends up: the swing's size, how many swings, where it
    // begins, that the phase turns it over, that the centre moves, and
    // that it rides on a note's bend rather than replacing it.
    [&arguments]
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-ust-vibrato-" + juce::Uuid().toDashedString());
        folder.createDirectory();
        const auto ust = folder.getChildFile("vibrato.ust");
        // A second at 120 bpm is 960 ticks, which is several swings.
        ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\nTempo=120.00\r\n"
                            "Tracks=1\r\nProjectName=vibrato\r\nMode2=True\r\n"
                            "[#0000]\r\nLength=960\r\nLyric=a\r\nNoteNum=60\r\n"
                            "VBR=100,180,50,0,0,0,0,0\r\n"
                            "[#0001]\r\nLength=960\r\nLyric=i\r\nNoteNum=62\r\n"
                            "VBR=50,200,30,20,20,0,0,0\r\n"
                            "[#0002]\r\nLength=960\r\nLyric=u\r\nNoteNum=64\r\n"
                            "VBR=100,180,50,0,0,50,0,0\r\n"
                            "[#0003]\r\nLength=960\r\nLyric=e\r\nNoteNum=65\r\n"
                            "VBR=100,180,50,0,0,0,50,0\r\n"
                            "[#0004]\r\nLength=960\r\nLyric=o\r\nNoteNum=67\r\n"
                            "VBR=0,180,50,20,20,0,0,0\r\n"
                            "[#0005]\r\nLength=960\r\nLyric=ka\r\nNoteNum=69\r\n"
                            "[#0006]\r\nLength=960\r\nLyric=ki\r\nNoteNum=71\r\n"
                            "PBS=-40;-20\r\nPBW=80\r\nPBY=\r\n"
                            "VBR=100,180,40,0,0,0,0,0\r\n"
                            "[#TRACKEND]\r\n");
        auto project = std::make_unique<ProjectModel>();
        juce::String error;
        juce::StringArray warnings;
        const auto built = project->addUstFile(ust, error, warnings);
        const auto data = project->snapshot();
        std::map<juce::String, NoteData> byLabel;
        juce::String clipId;
        if (built)
        {
            clipId = data.tracks.front().clips.front().id;
            for (const auto& note : data.tracks.front().clips.front().notes)
                byLabel[note.label] = note;
        }
        expect("imported_seven_notes", built && byLabel.size() == 7);

        const auto& a = byLabel["a"];
        expect("numbers_as_written", a.vibratoEnabled
            && std::abs(a.vibratoLengthPercent - 100.0) < 1.0e-9
            && std::abs(a.vibratoCycleMs - 180.0) < 1.0e-9
            && std::abs(a.vibratoDepthCents - 50.0) < 1.0e-9
            && std::abs(byLabel["i"].vibratoFadeInPercent - 20.0) < 1.0e-9
            && std::abs(byLabel["i"].vibratoFadeOutPercent - 20.0) < 1.0e-9
            && std::abs(byLabel["u"].vibratoPhasePercent - 50.0) < 1.0e-9
            && std::abs(byLabel["e"].vibratoOffsetPercent - 50.0) < 1.0e-9);
        expect("no_vibrato_stays_off", !byLabel["o"].vibratoEnabled
                                       && !byLabel["ka"].vibratoEnabled);

        std::map<juce::String, backend::UtauNoteRenderSpec> sent;
        for (auto& note : AudioEngine::diagnosticUtauRequestNotes(data, clipId))
            sent[note.alias] = std::move(note);
        const auto curveOf = [&sent](const juce::String& alias, double from, double to)
        {
            std::vector<std::pair<double, float>> points;
            const auto found = sent.find(alias);
            if (found == sent.end()) return points;
            for (const auto& point : found->second.pitchCurve)
                if (point.timeSeconds >= from - 1.0e-9 && point.timeSeconds <= to + 1.0e-9)
                    points.push_back({ point.timeSeconds, point.cents });
            return points;
        };
        const auto extremes = [](const std::vector<std::pair<double, float>>& points)
        {
            auto low = 1.0e9f, high = -1.0e9f;
            for (const auto& [time, cents] : points)
            { low = std::min(low, cents); high = std::max(high, cents); }
            return std::pair { low, high };
        };
        const auto crossings = [](const std::vector<std::pair<double, float>>& points, float about)
        {
            auto count = 0;
            for (std::size_t index = 1; index < points.size(); ++index)
                if ((points[index - 1].second - about) * (points[index].second - about) < 0.0f)
                    ++count;
            return count;
        };

        // The swing itself: its size, and one swing every 180 ms.
        const auto whole = curveOf("a", 0.0, 1.0);
        const auto [low, high] = extremes(whole);
        report.add("a_swing=" + juce::String(low, 1) + ".." + juce::String(high, 1));
        expect("swing_reaches_its_depth", std::abs(high - 50.0f) < 0.6f
                                          && std::abs(low + 50.0f) < 0.6f);
        report.add("a_crossings=" + juce::String(crossings(whole, 0.0f)));
        expect("one_swing_every_cycle", std::abs(crossings(whole, 0.0f) - 11) <= 1);

        // Measured back from the end of the note, and nothing before.
        const auto early = curveOf("i", 0.0, 0.48);
        const auto late = curveOf("i", 0.55, 1.0);
        expect("covers_the_end_of_the_note",
               std::abs(extremes(early).first) < 1.0e-3f && std::abs(extremes(early).second) < 1.0e-3f
               && extremes(late).second > 25.0f);
        // The fade: the swing is 20% of the way in after a fifth of
        // the fade, and all of it by the middle.  (The vibrato covers
        // the last half second; its fade-in is a fifth of that.)
        const auto entering = extremes(curveOf("i", 0.50, 0.52)).second;
        const auto middle = extremes(curveOf("i", 0.70, 0.80)).second;
        report.add("i_fade=" + juce::String(entering, 1) + "->" + juce::String(middle, 1));
        expect("fades_in", entering < 0.25f * 30.0f && middle > 25.0f);

        // Half a swing on: the same curve, turned over.
        const auto turned = curveOf("u", 0.0, 1.0);
        auto worstOpposite = 0.0f;
        for (std::size_t index = 0; index < whole.size() && index < turned.size(); ++index)
            worstOpposite = std::max(worstOpposite,
                std::abs(whole[index].second + turned[index].second));
        report.add("phase_mirror_cents=" + juce::String(worstOpposite, 2));
        expect("phase_turns_it_over", worstOpposite < 0.5f);

        // The centre moved half a depth up.
        const auto moved = extremes(curveOf("e", 0.0, 1.0));
        report.add("e_swing=" + juce::String(moved.first, 1) + ".." + juce::String(moved.second, 1));
        expect("centre_moves", std::abs(moved.second - 75.0f) < 0.6f
                               && std::abs(moved.first + 25.0f) < 0.6f);

        // Nothing where the file says none.
        // Up to where a note turns towards the next one's bend: ki's
        // starts forty milliseconds before ki, over ka's tail, and
        // from there ka sings it -- a bend, not a vibrato.
        const auto silent = [&](const juce::String& alias, double until = 2.0)
        {
            const auto points = curveOf(alias, -1.0, until);
            return !points.empty() && std::abs(extremes(points).first) < 1.0e-3f
                && std::abs(extremes(points).second) < 1.0e-3f;
        };
        expect("length_zero_is_no_vibrato", silent("o"));
        expect("no_vbr_is_no_vibrato",
               silent("ka", byLabel["ka"].durationSeconds - 0.040 - 0.002));

        // On top of the note's bend, not instead of it.
        const auto& bent = byLabel["ki"];
        auto worstOnTop = 0.0f;
        auto lowOnTop = 1.0e9f, highOnTop = -1.0e9f;
        for (const auto& [time, cents] : curveOf("ki", 0.0, 1.0))
        {
            const auto written = (evaluatePitchCurve(bent.pitchControlPoints, time)
                                  - bent.midiNote) * 100.0f;
            const auto swing = cents - written;
            lowOnTop = std::min(lowOnTop, swing);
            highOnTop = std::max(highOnTop, swing);
            worstOnTop = std::max(worstOnTop, std::abs(swing));
        }
        report.add("ki_on_top=" + juce::String(lowOnTop, 1) + ".." + juce::String(highOnTop, 1));
        expect("rides_on_the_bend", std::abs(highOnTop - 40.0f) < 0.6f
                                    && std::abs(lowOnTop + 40.0f) < 0.6f
                                    && !bent.pitchControlPoints.empty());

        // ---- real songs: every VBR the file has is a note that swings
        auto realFiles = 0, realVibratos = 0;
        auto realOk = true;
        for (int index = 1; index < arguments.size(); ++index)
        {
            const juce::File real(arguments[index].unquoted());
            if (!real.existsAsFile()) continue;
            ++realFiles;
            // What the file itself says, counted off its own lines.
            juce::MemoryBlock bytes;
            real.loadFileAsData(bytes);
            juce::String encoding;
            const auto text = backend::UstImporter::decode(bytes, encoding);
            auto written = 0;
            for (const auto& line : juce::StringArray::fromLines(text))
            {
                if (!line.trim().startsWithIgnoreCase("VBR=")) continue;
                auto fields = juce::StringArray::fromTokens(line.fromFirstOccurrenceOf("=", false, false), ",", "");
                if (fields.size() >= 3 && fields[0].getDoubleValue() > 0.0
                    && fields[2].getDoubleValue() != 0.0 && fields[1].getDoubleValue() > 0.0)
                    ++written;
            }
            ProjectModel song;
            juce::String songError;
            juce::StringArray songWarnings;
            if (!song.addUstFile(real, songError, songWarnings)) { realOk = false; continue; }
            const auto songData = song.snapshot();
            const auto& songClip = songData.tracks.front().clips.front();
            auto imported = 0;
            for (const auto& note : songClip.notes)
                if (note.vibratoEnabled) ++imported;
            realVibratos += imported;
            if (imported != written) realOk = false;
            report.add(real.getFileNameWithoutExtension() + "=" + juce::String(imported)
                       + "/" + juce::String(written));
            // And they really swing once rendered.
            const auto specs = AudioEngine::diagnosticUtauRequestNotes(songData, songClip.id);
            for (std::size_t noteIndex = 0; noteIndex < specs.size()
                                            && noteIndex < songClip.notes.size(); ++noteIndex)
            {
                const auto& note = songClip.notes[noteIndex];
                if (!note.vibratoEnabled) continue;
                auto lowest = 1.0e9f, highest = -1.0e9f;
                for (const auto& point : specs[noteIndex].pitchCurve)
                {
                    const auto written = note.pitchControlPoints.empty() ? 0.0f
                        : (evaluatePitchCurve(note.pitchControlPoints, point.timeSeconds)
                           - note.midiNote) * 100.0f;
                    lowest = std::min(lowest, point.cents - written);
                    highest = std::max(highest, point.cents - written);
                }
                // A vibrato with room for a couple of swings reaches
                // most of its depth; a short one -- a fifth of a second
                // of a 180 ms swing, fading in and out -- only has to
                // move at all, or it was not carried over.
                const auto span = note.durationSeconds * note.vibratoLengthPercent / 100.0;
                const auto swings = span / std::max(0.001, note.vibratoCycleMs / 1000.0);
                const auto reach = static_cast<double>(highest - lowest);
                const auto depth = std::abs(note.vibratoDepthCents);
                if (swings >= 2.0 ? reach < 1.2 * depth : reach < 0.02 * depth)
                    realOk = false;
            }
        }
        if (arguments.size() > 1)
        {
            report.add("real_files=" + juce::String(realFiles)
                       + ",vibratos=" + juce::String(realVibratos));
            expect("real_songs_keep_every_vibrato", realOk && realFiles > 0 && realVibratos > 0);
        }

        folder.deleteRecursively();
        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandMcpRoots(const juce::StringArray&, Session&)
{
    // What read_file and list_directory may see.  They used to see
    // everything: any path on the machine, a megabyte at a time, to
    // whatever the MCP server was connected to.  Now they see only
    // where the session's own work is -- and "inside a folder" is the
    // whole rule, so it is worth knowing it means folders and not
    // names that merely begin alike.
    //
    // The refusal being reached from a real call is measured by
    // tools/check_mcp_roots.py, which drives a server over stdio.
    []
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-mcp-roots-" + juce::Uuid().toDashedString());
        const auto song = work.getChildFile("song");
        const auto elsewhere = work.getChildFile("elsewhere");
        // A folder whose name begins with the allowed one's.
        const auto sibling = work.getChildFile("song-private");
        const auto deep = song.getChildFile("parts").getChildFile("more");
        for (const auto& folder : { song, elsewhere, sibling, deep })
            folder.createDirectory();
        const auto inside = song.getChildFile("notes.txt");
        inside.replaceWithText("work");
        sibling.getChildFile("secret.txt").replaceWithText("not this");

        const std::vector<juce::File> roots { song };
        const auto within = [&roots](const juce::File& file)
        {
            return backend::McpServer::pathWithinRoots(roots, file);
        };
        expect("the_folder_itself", within(song));
        expect("a_file_in_it", within(inside));
        expect("a_file_deeper_in_it", within(deep.getChildFile("piece.wav")));
        expect("not_the_folder_above", !within(work));
        expect("not_another_folder", !within(elsewhere.getChildFile("secret.txt")));
        // The one that looks right until it is read: "song" is not a
        // parent of "song-private", however much of the name they share.
        expect("not_a_name_that_merely_begins_alike",
               !within(sibling.getChildFile("secret.txt")));
        // A path that walks out of the folder again.
        expect("not_a_path_that_climbs_back_out",
               !within(juce::File(song.getFullPathName() + "/../song-private/secret.txt")));
        expect("nothing_when_nothing_is_allowed",
               !backend::McpServer::pathWithinRoots({}, inside));
        expect("an_empty_root_allows_nothing",
               !backend::McpServer::pathWithinRoots({ juce::File() }, inside));
        expect("an_empty_path_is_not_inside_anything",
               !within(juce::File()));
       #if JUCE_WINDOWS
        // Callers write paths however they please, and this filesystem
        // does not care which case they are in.
        expect("case_is_not_what_keeps_a_file_out",
               within(juce::File(inside.getFullPathName().toUpperCase())));
       #endif

        // Where a project's own work lives: the voicebanks its tracks
        // sing from and the folders its recordings sit in, which is
        // what a session may read without being told to.
        ProjectData data;
        TrackData track;
        track.id = "t";
        track.voicebankDirectory = elsewhere;
        ClipData clip;
        clip.id = "c";
        clip.sourceFile = deep.getChildFile("piece.wav");
        track.clips.push_back(clip);
        TrackData second;
        second.id = "t2";
        // A voicebank that is not on this machine names nothing to read.
        second.voicebankDirectory = work.getChildFile("gone");
        ClipData another;
        another.id = "c2";
        another.sourceFile = deep.getChildFile("piece2.wav");
        second.clips.push_back(another);
        data.tracks.push_back(track);
        data.tracks.push_back(second);
        const auto found = backend::McpServer::projectRoots(data);
        juce::StringArray foundNames;
        for (const auto& folder : found) foundNames.add(folder.getFullPathName());
        report.add("project_roots=" + juce::String(static_cast<int>(found.size())));
        expect("a_project_names_its_voicebank_and_its_media",
               found.size() == 2
               && foundNames.contains(elsewhere.getFullPathName())
               && foundNames.contains(deep.getFullPathName()));
        expect("and_names_each_folder_once",
               !foundNames.contains(work.getChildFile("gone").getFullPathName()));
        expect("and_what_it_names_is_what_may_be_read",
               backend::McpServer::pathWithinRoots(found,
                   deep.getChildFile("piece2.wav"))
               && !backend::McpServer::pathWithinRoots(found,
                   sibling.getChildFile("secret.txt")));

        work.deleteRecursively();
        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandMcpSchema(const juce::StringArray&, Session&)
{
    // What a client is told each MCP tool takes.  A client shows the
    // model it drives only the schema, so a tool whose schema names no
    // properties is one whose parameter names have to be guessed --
    // and every one of these shared a single empty object, which is
    // forty-eight tools and a hundred and forty-four parameters no
    // caller could know the names of.
    //
    // The names themselves are held to the dispatcher that reads them
    // by tools/check_mcp_schemas.py, which reads both sides.  What is
    // measured here is the shape: that each tool has a schema of its
    // own, that everything it names is typed and described, and that
    // the ones which really take nothing are only the ones that do.
    []
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        const auto tools = backend::McpServer::diagnosticTools();
        const auto* listed = tools.getArray();
        expect("there_are_tools", listed != nullptr && listed->size() >= 40);
        if (listed == nullptr)
        {
            std::cout << report.joinIntoString("|") << "|ok=0" << std::endl;
            completeCommand(4);
            return;
        }

        // The seven that really take nothing.  Everything else has to
        // name what it takes; before this they all named nothing, and
        // a list of names is the only thing that told them apart.
        const juce::StringArray takeNothing {
            "project_new", "project_snapshot", "undo", "redo",
            "render_status", "transport_status", "transport_stop" };
        juce::StringArray names;
        auto described = true, typed = true, requiredIsNamed = true;
        auto namedNothing = juce::StringArray();
        auto parameters = 0, withChoices = 0, withShapes = 0;
        for (const auto& tool : *listed)
        {
            const auto name = tool.getProperty("name", {}).toString();
            names.add(name);
            described = described
                && tool.getProperty("description", {}).toString().isNotEmpty();
            const auto schema = tool.getProperty("inputSchema", {});
            if (schema.getProperty("type", {}).toString() != "object") typed = false;
            const auto properties = schema.getProperty("properties", {});
            const auto* fields = properties.getDynamicObject();
            if (fields == nullptr || fields->getProperties().size() == 0)
            {
                namedNothing.add(name);
                continue;
            }
            for (const auto& field : fields->getProperties())
            {
                ++parameters;
                const auto entry = field.value;
                const auto type = entry.getProperty("type", {}).toString();
                if (type != "string" && type != "number" && type != "integer"
                    && type != "boolean" && type != "array" && type != "object")
                    typed = false;
                if (entry.getProperty("description", {}).toString().isEmpty())
                    described = false;
                if (entry.getProperty("enum", {}).isArray()) ++withChoices;
                if (entry.getProperty("items", {}).isObject()
                    || entry.getProperty("properties", {}).isObject()) ++withShapes;
            }
            // Anything required has to be something the tool takes.
            if (const auto* required = schema.getProperty("required", {}).getArray())
                for (const auto& entry : *required)
                    if (!fields->hasProperty(juce::Identifier(entry.toString())))
                        requiredIsNamed = false;
        }
        report.add("tools=" + juce::String(listed->size())
                   + ",parameters=" + juce::String(parameters)
                   + ",choices=" + juce::String(withChoices)
                   + ",shapes=" + juce::String(withShapes));
        names.sort(true);
        auto unique = names;
        unique.removeDuplicates(true);
        expect("each_is_named_once", unique.size() == names.size());
        expect("each_is_an_object_schema", typed);
        expect("everything_is_described", described);
        expect("what_is_required_is_named", requiredIsNamed);
        namedNothing.sort(true);
        auto expected = takeNothing;
        expected.sort(true);
        report.add("named_nothing=" + namedNothing.joinIntoString(","));
        expect("only_the_ones_that_take_nothing_name_nothing",
               namedNothing == expected);
        expect("enough_is_named", parameters >= 120 && withChoices >= 5
               && withShapes >= 2);

        // Two tools read closely: the one every caller starts with,
        // and the one with the most to say.
        const auto schemaOf = [&listed](const char* wanted)
        {
            for (const auto& tool : *listed)
                if (tool.getProperty("name", {}).toString() == wanted)
                    return tool.getProperty("inputSchema", {});
            return juce::var();
        };
        const auto names_of = [](const juce::var& schema)
        {
            juce::StringArray found;
            if (const auto* fields
                    = schema.getProperty("properties", {}).getDynamicObject())
                for (const auto& field : fields->getProperties())
                    found.add(field.name.toString());
            found.sort(true);
            return found;
        };
        const auto addNote = schemaOf("add_note");
        juce::StringArray wantedAddNote { "clip_id", "duration_seconds", "midi",
                                          "start_seconds" };
        juce::StringArray requiredAddNote;
        if (const auto* required = addNote.getProperty("required", {}).getArray())
            for (const auto& entry : *required) requiredAddNote.add(entry.toString());
        requiredAddNote.sort(true);
        expect("add_note_says_what_it_takes",
               names_of(addNote) == wantedAddNote
               && requiredAddNote == juce::StringArray { "clip_id", "start_seconds" });
        const auto setNote = schemaOf("set_note");
        expect("set_note_says_all_of_it", names_of(setNote).size() >= 20
               && names_of(setNote).contains("robust_pitch_curve")
               && names_of(setNote).contains("utau_consonant_velocity"));
        // The words a value may be, where there are only a few.
        const auto choicesOf = [](const juce::var& schema, const char* field)
        {
            juce::StringArray found;
            if (const auto* values = schema.getProperty("properties", {})
                    .getProperty(field, {}).getProperty("enum", {}).getArray())
                for (const auto& value : *values) found.add(value.toString());
            return found;
        };
        const auto setTrack = schemaOf("set_track");
        expect("the_few_words_a_value_may_be_are_listed",
               choicesOf(setTrack, "pitch_algorithm").contains("utau")
               && choicesOf(setTrack, "pitch_algorithm").contains("mld5")
               && choicesOf(setTrack, "render_order").size() == 2
               && choicesOf(schemaOf("edit_notes_pitch"), "action").contains("quantize"));
        // A list of points is a list of something: the shape of an
        // element, not a bare "array".
        const auto curve = schemaOf("set_pitch_curve")
            .getProperty("properties", {}).getProperty("points", {});
        const auto point = curve.getProperty("items", {});
        expect("a_list_says_what_is_in_it",
               point.getProperty("type", {}).toString() == "object"
               && point.getProperty("properties", {})
                      .getProperty("time_seconds", {}).isObject()
               && point.getProperty("properties", {})
                      .getProperty("midi", {}).isObject());

        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandDraggedTransition(const juce::StringArray&, Session&)
{
    // The automatic transition between two touching notes is sung over
    // the stretch it is drawn over: from where one note's own line
    // ends to where the next one's begins.  Drag those points apart
    // and the transition follows -- it used to be a fixed twenty
    // milliseconds either side of the boundary however far they moved,
    // so the whole stretch between them carried no pitch at all.
    const auto passed = []
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        const auto point = [](double time, float midi)
        {
            PitchCurveEditPoint made { time, midi };
            made.shape = PitchCurveShape::natural;
            return made;
        };
        // Two notes that touch, both taking the editor's automatic
        // transition: "a" keeps its default end point, "ka" has had
        // its start point dragged 127 ms into itself.  "sa" and "ta"
        // keep the points the editor derives, and stand for every note
        // nobody has touched.
        const auto build = [&point](double headOfKa)
        {
            ProjectData data;
            TrackData track;
            track.id = "track";
            track.name = "track";
            track.compose = true;
            track.pitchAlgorithm = PitchAlgorithm::utau;
            ClipData clip;
            clip.id = "clip";
            clip.durationSeconds = 4.0;
            const auto add = [&clip](const char* label, double start, float midi,
                                     std::vector<PitchCurveEditPoint> points)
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
                note.utauAutoPitchTransition = true;
                clip.notes.push_back(std::move(note));
            };
            add("a", 0.5, 60.0f, { point(0.02, 60.0f), point(0.5, 60.0f) });
            add("ka", 1.0, 67.0f, { point(headOfKa, 67.0f), point(0.48, 67.0f) });
            add("sa", 2.0, 60.0f, {});
            add("ta", 2.5, 64.0f, {});
            track.clips.push_back(std::move(clip));
            data.tracks.push_back(std::move(track));
            return data;
        };

        const auto sentFor = [](ProjectModel& model)
        {
            std::map<juce::String, backend::UtauNoteRenderSpec> sent;
            for (auto& note : AudioEngine::diagnosticUtauRequestNotes(model.snapshot(), "clip"))
                sent[note.alias] = std::move(note);
            return sent;
        };
        const auto sungIn = [](const std::map<juce::String, backend::UtauNoteRenderSpec>& sent,
                               const char* lyric, double localSeconds)
        {
            const auto& note = sent.at(lyric);
            const auto& curve = note.pitchCurve;
            if (curve.empty()) return note.midiNote;
            auto cents = curve.back().cents;
            if (localSeconds <= curve.front().timeSeconds) cents = curve.front().cents;
            else
                for (std::size_t index = 1; index < curve.size(); ++index)
                    if (localSeconds <= curve[index].timeSeconds)
                    {
                        const auto& left = curve[index - 1];
                        const auto& right = curve[index];
                        const auto width = right.timeSeconds - left.timeSeconds;
                        const auto amount = width > 1.0e-9
                            ? static_cast<float>((localSeconds - left.timeSeconds) / width) : 0.0f;
                        cents = left.cents + (right.cents - left.cents) * amount;
                        break;
                    }
            return note.midiNote + cents / 100.0f;
        };

        auto model = std::make_unique<ProjectModel>();
        model->replace(build(0.127));
        auto sent = sentFor(*model);

        I18n strings;
        auto roll = std::make_unique<PianoRollComponent>(*model, strings);
        roll->setBounds(0, 0, 1600, 700);
        roll->setPixelsPerSecond(300.0f);
        roll->setFocusedTrack("track");
        roll->setTool(PianoRollComponent::Tool::points);
        roll->diagnosticRefresh();

        // What the roll draws between them.
        const auto drawn = roll->diagnosticTransitionBridge("a");
        report.add("drawn=" + (drawn ? juce::String(drawn->startSeconds, 3) + ".."
                                           + juce::String(drawn->endSeconds, 3)
                                           + " " + juce::String(drawn->startMidi, 2) + "->"
                                           + juce::String(drawn->endMidi, 2)
                                     : juce::String("-")));
        expect("the_transition_is_drawn_between_the_two_points",
               drawn && std::abs(drawn->startSeconds - 1.0) < 1.0e-6
               && std::abs(drawn->endSeconds - 1.127) < 1.0e-6
               && std::abs(drawn->startMidi - 60.0f) < 0.01f
               && std::abs(drawn->endMidi - 67.0f) < 0.01f);

        // And sung over exactly that stretch, by both notes, in the
        // shape it is drawn in.
        auto worstA = 0.0f, worstKa = 0.0f;
        if (drawn)
            for (auto time = drawn->startSeconds; time <= drawn->endSeconds + 1.0e-9;
                 time += 0.005)
            {
                const auto u = static_cast<float>((time - drawn->startSeconds)
                    / (drawn->endSeconds - drawn->startSeconds));
                const auto shaped = u * u * (3.0f - 2.0f * u);
                const auto wanted = drawn->startMidi
                    + (drawn->endMidi - drawn->startMidi) * shaped;
                worstA = std::max(worstA, std::abs(sungIn(sent, "a", time - 0.5) - wanted));
                worstKa = std::max(worstKa, std::abs(sungIn(sent, "ka", time - 1.0) - wanted));
            }
        report.add("worst_a=" + juce::String(worstA, 3)
                   + ",worst_ka=" + juce::String(worstKa, 3));
        expect("and_sung_over_it_by_both_notes", worstA < 0.05f && worstKa < 0.05f);
        // Half way along it is half way up: the old fixed bridge was
        // already at the top here.
        const auto middle = sungIn(sent, "ka", 1.0635 - 1.0);
        report.add("middle=" + juce::String(middle, 2));
        expect("the_whole_stretch_carries_the_change",
               middle > 62.0f && middle < 65.0f);

        // Dragging that point further in moves the transition with it.
        auto wider = std::make_unique<ProjectModel>();
        wider->replace(build(0.30));
        const auto widerSent = sentFor(*wider);
        const auto atSame = sungIn(widerSent, "ka", 1.127 - 1.0);
        report.add("wider_at_1.127=" + juce::String(atSame, 2));
        expect("dragging_the_point_moves_the_transition",
               atSame < 66.0f && atSame > 60.0f
               && sungIn(widerSent, "ka", 1.30 - 1.0) > 66.9f);

        // A pair nobody has touched still hands over an inset in from
        // each end, as it is drawn.
        const auto derived = roll->diagnosticTransitionBridge("sa");
        report.add("derived=" + (derived ? juce::String(derived->startSeconds, 3) + ".."
                                               + juce::String(derived->endSeconds, 3)
                                         : juce::String("-")));
        auto worstDerived = 0.0f;
        if (derived)
            for (auto time = derived->startSeconds; time <= derived->endSeconds + 1.0e-9;
                 time += 0.002)
            {
                const auto u = static_cast<float>((time - derived->startSeconds)
                    / (derived->endSeconds - derived->startSeconds));
                const auto shaped = u * u * (3.0f - 2.0f * u);
                const auto wanted = derived->startMidi
                    + (derived->endMidi - derived->startMidi) * shaped;
                worstDerived = std::max(worstDerived,
                    std::abs(sungIn(sent, "sa", time - 2.0) - wanted));
                worstDerived = std::max(worstDerived,
                    std::abs(sungIn(sent, "ta", time - 2.5) - wanted));
            }
        report.add("worst_derived=" + juce::String(worstDerived, 3));
        expect("an_untouched_pair_is_unchanged",
               derived && std::abs(derived->startSeconds - 2.48) < 1.0e-6
               && std::abs(derived->endSeconds - 2.52) < 1.0e-6
               && worstDerived < 0.05f);

        // Sung the same when rendered on its own.  A render holds only
        // the notes selected, and a note selected alone had no
        // transition into it or out of it at all: "ka" was sung at its
        // first point from its very start, and "a" never left its own.
        // Compared as the engine is handed it, the encoded PIT.
        const auto pitchSent = [](const backend::UtauNoteRenderSpec& note)
        {
            return backend::UtauRenderer::diagnosticPitchbend(note, 120.0, 0.1,
                0.1 + note.durationSeconds + 0.2);
        };
        juce::StringArray differsAlone;
        for (const auto* lyric : { "a", "ka", "sa", "ta" })
        {
            const auto alone = AudioEngine::diagnosticUtauRequestNotes(
                model->snapshot(), "clip", { juce::String(lyric) });
            if (alone.size() != 1 || pitchSent(alone.front()) != pitchSent(sent.at(lyric)))
                differsAlone.add(lyric);
        }
        report.add("differs_alone=" + (differsAlone.isEmpty()
            ? juce::String("-") : differsAlone.joinIntoString(",")));
        expect("a_note_rendered_alone_is_sung_the_same", differsAlone.isEmpty());
        {
            std::map<juce::String, backend::UtauNoteRenderSpec> kaAlone;
            for (auto& note : AudioEngine::diagnosticUtauRequestNotes(
                     model->snapshot(), "clip", { juce::String("ka") }))
                kaAlone[note.alias] = std::move(note);
            const auto aloneMiddle = kaAlone.contains("ka")
                ? sungIn(kaAlone, "ka", 1.0635 - 1.0) : 0.0f;
            report.add("ka_alone_middle=" + juce::String(aloneMiddle, 2));
            expect("rendered_alone_it_still_rises_into_the_note",
                   aloneMiddle > 62.0f && aloneMiddle < 65.0f
                   && sungIn(kaAlone, "ka", 0.0) < 60.5f);
        }

        std::cout << report.joinIntoString("|");
        return ok;
    }();
    std::cout << "|ok=" << (passed ? 1 : 0) << std::endl;
    completeCommand(passed ? 0 : 4);
}

static void commandForwardBend(const juce::StringArray&, Session&)
{
    // A point dragged past its note's end shapes the way that note
    // gives over to the next one, so the stretch between it and the
    // next note's first point is an ordinary stretch of one line: both
    // notes are sent it, each in its own request, and what is drawn
    // there is what is sung.  It used to be drawn and never sung --
    // the request stopped at the note's end, and the next note held
    // its own first point's pitch until it was reached.
    const auto passed = []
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
            track.name = "track";
            track.compose = true;
            track.pitchAlgorithm = PitchAlgorithm::utau;
            ClipData clip;
            clip.id = "clip";
            clip.startSeconds = 0.0;
            clip.durationSeconds = 4.0;
            const auto point = [](double time, float midi, PitchCurveShape shape)
            {
                PitchCurveEditPoint made { time, midi };
                made.shape = shape;
                return made;
            };
            const auto add = [&clip](const char* label, double start, float midi,
                                     std::vector<PitchCurveEditPoint> points)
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
                note.utauAutoPitchTransition = false;
                clip.notes.push_back(std::move(note));
            };
            // a's own bend runs 120 ms past its end, into ka, whose own
            // first point comes 250 ms after ka starts: between the two
            // lies the stretch that carried no pitch.
            add("a", 0.5, 60.0f, { point(0.0, 60.0f, PitchCurveShape::natural),
                                   point(0.62, 67.0f, PitchCurveShape::smooth) });
            add("ka", 1.0, 67.0f, { point(0.25, 67.0f, PitchCurveShape::natural),
                                    point(0.45, 67.0f, PitchCurveShape::smooth) });
            // sa's bend runs past its end too, but ta starts a real
            // gap after it, so nothing joins them: sa must still be
            // sent the points it has out there.  (Touching, a bend now
            // carries on into a note with no points of its own.)
            add("sa", 2.0, 60.0f, { point(0.0, 60.0f, PitchCurveShape::natural),
                                    point(0.70, 64.0f, PitchCurveShape::smooth) });
            add("ta", 2.6, 64.0f, {});
            track.clips.push_back(std::move(clip));
            data.tracks.push_back(std::move(track));
        }
        auto model = std::make_unique<ProjectModel>();
        model->replace(data);

        std::map<juce::String, backend::UtauNoteRenderSpec> sent;
        for (auto& note : AudioEngine::diagnosticUtauRequestNotes(model->snapshot(), "clip"))
            sent[note.alias] = std::move(note);
        const auto sung = [&sent](const char* lyric, double localSeconds)
        {
            const auto& note = sent.at(lyric);
            // As the renderer reads it: the evaluator where there is
            // one, the samples beside it only a view of it.
            if (note.timelinePitchCents)
                return note.midiNote + note.timelinePitchCents(localSeconds) / 100.0f;
            const auto& curve = note.pitchCurve;
            if (curve.empty()) return note.midiNote;
            auto cents = curve.back().cents;
            if (localSeconds <= curve.front().timeSeconds) cents = curve.front().cents;
            else
                for (std::size_t index = 1; index < curve.size(); ++index)
                    if (localSeconds <= curve[index].timeSeconds)
                    {
                        const auto& left = curve[index - 1];
                        const auto& right = curve[index];
                        const auto width = right.timeSeconds - left.timeSeconds;
                        const auto amount = width > 1.0e-9
                            ? static_cast<float>((localSeconds - left.timeSeconds) / width) : 0.0f;
                        cents = left.cents + (right.cents - left.cents) * amount;
                        break;
                    }
            return note.midiNote + cents / 100.0f;
        };
        const auto reaches = [&sent](const char* lyric, double localSeconds)
        {
            const auto& curve = sent.at(lyric).pitchCurve;
            return !curve.empty() && curve.back().timeSeconds >= localSeconds - 1.0e-6;
        };

        I18n strings;
        auto roll = std::make_unique<PianoRollComponent>(*model, strings);
        roll->setBounds(0, 0, 1600, 700);
        roll->setPixelsPerSecond(300.0f);
        roll->setFocusedTrack("track");
        roll->setTool(PianoRollComponent::Tool::points);
        roll->diagnosticRefresh();

        // The fixture is real: the drawn line climbs across the
        // boundary rather than stepping at it.
        const auto drawnA = roll->diagnosticPitchLineAt("a", 1.05);
        const auto drawnKa = roll->diagnosticPitchLineAt("ka", 1.05);
        report.add("drawn_at_1.05=" + (drawnA ? juce::String(*drawnA, 3) : juce::String("-"))
                   + "/" + (drawnKa ? juce::String(*drawnKa, 3) : juce::String("-")));
        expect("one_line_across_the_boundary",
               drawnA && drawnKa && std::abs(*drawnA - *drawnKa) < 0.01f
               && *drawnA > 60.5f && *drawnA < 67.0f);

        // Every ten milliseconds from a's start to ka's end: what each
        // note is sent is what is drawn, over the whole stretch its own
        // request covers.
        auto worstA = 0.0f, worstKa = 0.0f;
        double worstAt = 0.0;
        auto covered = true;
        for (auto absolute = 0.5; absolute <= 1.45 + 1.0e-9; absolute += 0.01)
        {
            const auto drawn = roll->diagnosticPitchLineAt("ka", absolute);
            if (!drawn) { covered = false; continue; }
            if (absolute <= 1.30 + 1.0e-9)
            {
                covered = covered && reaches("a", absolute - 0.5);
                const auto apart = std::abs(sung("a", absolute - 0.5) - *drawn);
                if (apart > worstA) { worstA = apart; worstAt = absolute; }
            }
            const auto apartKa = std::abs(sung("ka", absolute - 1.0) - *drawn);
            worstKa = std::max(worstKa, apartKa);
        }
        report.add("worst_a=" + juce::String(worstA, 3) + "@" + juce::String(worstAt, 2)
                   + ",worst_ka=" + juce::String(worstKa, 3));
        expect("the_note_sings_its_bend_past_its_end", covered && worstA < 0.05f);
        expect("and_the_next_note_sings_the_same_line", worstKa < 0.05f);

        // The points out there are still the note's own to drag.
        const auto offeredA = roll->diagnosticOfferedPitchAnchors("a");
        const auto offeredKa = roll->diagnosticOfferedPitchAnchors("ka");
        report.add("offered=a:" + juce::String(static_cast<int>(offeredA.size()))
                   + ",ka:" + juce::String(static_cast<int>(offeredKa.size())));
        expect("its_own_points_stay_its_own",
               offeredA.size() == 2 && std::abs(offeredA.back().timeSeconds - 0.62) < 1.0e-6
               && offeredKa.size() == 2
               && std::abs(offeredKa.front().timeSeconds - 0.25) < 1.0e-6);

        // With nothing to join, the note is still sent its own points.
        const auto beyond = sung("sa", 0.68);
        report.add("sa_at_0.68=" + juce::String(beyond, 3)
                   + ",reaches=" + juce::String(reaches("sa", 0.70) ? 1 : 0));
        expect("a_bend_with_no_note_to_join_is_sent_too",
               reaches("sa", 0.70) && beyond > 63.0f && beyond < 64.1f);

        std::cout << report.joinIntoString("|");
        return ok;
    }();
    std::cout << "|ok=" << (passed ? 1 : 0) << std::endl;
    completeCommand(passed ? 0 : 4);
}

static void commandMidiTrackImport(const juce::StringArray& arguments, Session&)
{
    // 导入 MIDI 轨道, on the track area's menu: one track of a MIDI
    // file as a new track, with its name and lyrics, on the project's
    // beats -- asked which when the file has more than one track with
    // notes on it, and not asked when it has one.  The dialog is the
    // real one, answered on the message loop the way a click answers it.
    struct Check
    {
        juce::StringArray report;
        bool ok = true;
        bool stopped = false;
        int hops = 0;
        juce::File folder, twoParts, single;
        bool keepFixture = false;
        std::unique_ptr<MainComponent> window;
        void expect(const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        }
        // The dialog's answer is handled on the message loop: wait
        // there until no dialog is up, then go on.
        static void whenNoDialog(std::shared_ptr<Check> check, std::function<void()> next)
        {
            juce::MessageManager::callAsync([check, next]
            {
                if (juce::Component::getCurrentlyModalComponent() != nullptr && ++check->hops < 400)
                    whenNoDialog(check, next);
                else
                    next();
            });
        }
    };
    auto check = std::make_shared<Check>();
    check->keepFixture = arguments.size() >= 2;
    const auto parent = check->keepFixture ? juce::File(arguments[1].unquoted())
        : juce::File::getSpecialLocation(juce::File::tempDirectory);
    check->folder = parent.getChildFile("hachi-midi-track-" + juce::Uuid().toDashedString());
    const std::function<void()> finish = [check]
    {
        check->window.reset();
        if (!check->keepFixture) check->folder.deleteRecursively();
        std::cout << check->report.joinIntoString("|") << "|ok=" << (check->ok ? 1 : 0) << std::endl;
        completeCommand(check->ok ? 0 : 4);
    };
    const auto utf8 = [](const char* text) { return juce::String::fromUTF8(text); };
    [check, utf8]
    {
        auto& c = *check;
        c.folder.createDirectory();

        // ---- the files
        // Two parts and a conductor track, as this editor writes a song:
        // three to the bar, a change of speed partway, lyrics in kana
        // and in hanzi on the lead and none on the bass.
        ProjectData song;
        song.name = "two";
        song.bpm = 150.0;
        song.numerator = 3;
        song.denominator = 4;
        song.tempoChanges = { { 4.0, 100.0 } };
        const auto note = [&song](double quarter, double quarters, float midi,
                                  const juce::String& lyric)
        {
            NoteData made;
            made.id = "n" + juce::String(quarter) + "-" + juce::String(midi);
            made.startSeconds = song.secondsForQuarterPosition(quarter);
            made.durationSeconds = song.secondsForQuarterPosition(quarter + quarters)
                - made.startSeconds;
            made.midiNote = midi;
            made.sourceMidiCenter = midi;
            made.label = lyric;
            return made;
        };
        const auto part = [](const char* name, std::vector<NoteData> notes)
        {
            TrackData track;
            track.id = name;
            track.name = name;
            track.compose = true;
            ClipData clip;
            clip.id = juce::String(name) + "-clip";
            clip.notes = std::move(notes);
            track.clips.push_back(std::move(clip));
            return track;
        };
        song.tracks.push_back(part("Lead", { note(0.0, 1.0, 60.0f, utf8("さ")),
                                             note(1.0, 1.0, 62.0f, utf8("く")),
                                             note(2.0, 1.0, 64.0f, utf8("ら")),
                                             note(5.0, 1.0, 65.0f, utf8("你")) }));
        song.tracks.push_back(part("Bass", { note(0.0, 2.0, 40.0f, {}),
                                             note(2.0, 2.0, 43.0f, {}) }));
        c.twoParts = c.folder.getChildFile("two.mid");
        juce::String error;
        const auto written = ProjectModel::writeMidiFile(song, c.twoParts, error);

        // One track and nothing else, its name and lyrics in Shift-JIS,
        // the way a Japanese tool writes them: "うた", and "さ" "く" "ら".
        {
            juce::MidiFile raw;
            raw.setTicksPerQuarterNote(480);
            juce::MidiMessageSequence only;
            const auto meta = [](std::vector<int> bytes, double tick)
            {
                std::vector<juce::uint8> data;
                for (const auto byte : bytes) data.push_back(static_cast<juce::uint8>(byte));
                return juce::MidiMessage(data.data(), static_cast<int>(data.size()), tick);
            };
            only.addEvent(meta({ 0xFF, 0x03, 0x04, 0x82, 0xA4, 0x82, 0xBD }, 0.0));
            only.addEvent(juce::MidiMessage::tempoMetaEvent(500000), 0.0);
            const std::vector<std::pair<int, int>> kana { { 0x82, 0xB3 }, { 0x82, 0xAD },
                                                          { 0x82, 0xE7 } };
            for (std::size_t index = 0; index < kana.size(); ++index)
            {
                const auto tick = 480.0 * static_cast<double>(index);
                const auto number = 67 + 2 * static_cast<int>(index);
                only.addEvent(meta({ 0xFF, 0x05, 0x02, kana[index].first, kana[index].second }, tick));
                only.addEvent(juce::MidiMessage::noteOn(1, number, static_cast<juce::uint8>(100)), tick);
                only.addEvent(juce::MidiMessage::noteOff(1, number), tick + 480.0);
            }
            only.updateMatchedPairs();
            raw.addTrack(only);
            c.single = c.folder.getChildFile("single.mid");
            juce::FileOutputStream out(c.single);
            raw.writeTo(out);
        }

        // ---- what is offered
        const auto choices = ProjectModel::midiTrackChoices(c.twoParts, error);
        juce::String offered;
        for (const auto& choice : choices)
            offered << " " << choice.index << ":" << choice.name << ":" << choice.noteCount;
        c.report.add("offered=" + offered.trim());
        c.expect("each_track_with_notes_is_offered",
                 written && choices.size() == 2
                 && choices[0].index == 1 && choices[0].name == "Lead" && choices[0].noteCount == 4
                 && choices[1].index == 2 && choices[1].name == "Bass" && choices[1].noteCount == 2);
        const auto singleChoices = ProjectModel::midiTrackChoices(c.single, error);
        c.expect("a_file_with_one_part_offers_one",
                 singleChoices.size() == 1 && singleChoices[0].index == 0
                 && singleChoices[0].name == utf8("うた") && singleChoices[0].noteCount == 3);

        const auto trackOf = [](const ProjectData& data, const juce::String& id) -> const TrackData*
        {
            for (const auto& track : data.tracks)
                if (track.id == id) return &track;
            return nullptr;
        };
        const auto notesOf = [](const TrackData* track)
        {
            std::vector<NoteData> notes;
            if (track != nullptr)
                for (const auto& clip : track->clips)
                    for (const auto& each : clip.notes) notes.push_back(each);
            return notes;
        };
        const auto near = [](double left, double right) { return std::abs(left - right) < 1.0e-6; };

        checkMidiImportTempo(c.twoParts, c.single, c.folder,
            [&c](const char* name, bool value) { c.expect(name, value); });

        // ---- into an empty project: the song's own tempo map and meter
        {
            auto model = std::make_unique<ProjectModel>();
            const auto before = model->snapshot();
            const auto id = model->addMidiTrack(c.twoParts, 1, error);
            const auto after = model->snapshot();
            const auto* track = trackOf(after, id);
            const auto notes = notesOf(track);
            juce::String lyrics, starts;
            for (const auto& each : notes)
            {
                lyrics << each.label << "/";
                starts << juce::String(each.startSeconds, 3) << "/";
            }
            c.report.add("lead=" + lyrics + ",starts=" + starts);
            c.expect("the_chosen_track_comes_in_with_its_lyrics",
                     track != nullptr && track->name == "Lead" && notes.size() == 4
                     && lyrics == utf8("さ/く/ら/你/")
                     && notes[0].midiNote == 60.0f && notes[3].midiNote == 65.0f);
            c.expect("an_empty_project_takes_the_songs_tempo",
                     near(after.bpm, 150.0) && after.tempoChanges.size() == 1
                     && near(after.tempoChanges[0].quarterPosition, 4.0)
                     && near(after.tempoChanges[0].bpm, 100.0)
                     && after.numerator == 3 && after.denominator == 4);
            c.expect("on_the_songs_beats",
                     notes.size() == 4 && near(notes[0].startSeconds, 0.0)
                     && near(notes[1].startSeconds, 0.4) && near(notes[2].startSeconds, 0.8)
                     && near(notes[3].startSeconds, song.secondsForQuarterPosition(5.0))
                     && near(notes[3].durationSeconds, 0.6));
            model->undo();
            const auto undone = model->snapshot();
            c.expect("one_undo_takes_it_away",
                     undone.tracks.empty() && near(undone.bpm, before.bpm)
                     && undone.tempoChanges.empty() && undone.numerator == before.numerator);
        }

        // ---- beside a track already there: the project's beats, its
        // tempo and its way of working
        {
            auto model = std::make_unique<ProjectModel>();
            ProjectData existing;
            existing.bpm = 120.0;
            TrackData first;
            first.id = "first";
            first.name = "first";
            first.compose = true;
            first.pitchAlgorithm = PitchAlgorithm::utau;
            first.clips = { part("Existing", { note(0, 1, 60, "a") }).clips.front() };
            existing.tracks.push_back(first);
            model->replace(existing);
            const auto id = model->addMidiTrack(c.twoParts, 2, error);
            const auto after = model->snapshot();
            const auto* track = trackOf(after, id);
            const auto notes = notesOf(track);
            c.report.add("bass_beside=" + (notes.size() == 2
                ? juce::String(notes[1].startSeconds, 3) + "+" + juce::String(notes[1].durationSeconds, 3)
                : juce::String("-")));
            c.expect("beside_others_it_lands_on_the_projects_beats",
                     notes.size() == 2 && near(notes[0].startSeconds, 0.0)
                     && near(notes[1].startSeconds, 1.0) && near(notes[1].durationSeconds, 1.0)
                     && notes[0].label.isEmpty());
            c.expect("and_keeps_the_projects_tempo",
                     near(after.bpm, 120.0) && after.tempoChanges.empty() && after.numerator == 4);
            c.expect("and_is_made_the_way_a_new_track_is",
                     track != nullptr && track->compose && track->trackType == TrackType::hachi
                     && track->pitchAlgorithm == PitchAlgorithm::nsfHifigan
                     && track->renderOrder == RenderOrder::stretchSpliceThenPitch
                     && after.tracks.size() == 2 && after.tracks.back().id == id);
            juce::String refused;
            const auto none = model->addMidiTrack(c.twoParts, 0, refused);
            c.expect("a_track_with_no_notes_is_refused",
                     none.isEmpty() && refused.isNotEmpty() && model->snapshot().tracks.size() == 2);
        }

        // ---- insert into an existing track across a project tempo change.
        for (auto type : { TrackType::hachi, TrackType::utau, TrackType::diffSinger })
        {
            ProjectModel model;
            ProjectData existing; existing.name = "Keep project"; existing.bpm = 120;
            existing.tempoChanges = {{4, 60}};
            TrackData destination; destination.id = "destination"; destination.name = "Keep track";
            destination.trackType = type; destination.compose = true;
            destination.pitchAlgorithm = type == TrackType::hachi ? PitchAlgorithm::nsfHifigan : PitchAlgorithm::utau;
            destination.outputEngine = UtauOutputEngine::resampler;
            destination.voicebankDirectory = c.folder;
            ClipData old; old.id = "keep-region"; old.startSeconds = 8; old.durationSeconds = 2;
            NoteData oldNote; oldNote.id = "keep-note"; oldNote.startSeconds = .25; oldNote.durationSeconds = .5;
            old.notes = {oldNote}; destination.clips = {old};
            TrackData other = destination; other.id = "other"; other.clips.clear();
            existing.tracks = {destination, other}; model.resetDocument(existing);
            const auto before = model.contentFingerprint();
            const auto revision = model.revisionNumber();
            const auto id = model.addMidiTrack(c.twoParts, 2, error, destination.id, 1.75);
            const auto after = model.snapshot();
            c.expect("existing_track_receives_region_without_new_track", id == destination.id
                && after.tracks.size() == 2 && after.tracks[0].clips.size() == 2 && after.tracks[1].clips.empty());
            if (after.tracks[0].clips.size() != 2) continue;
            const auto& imported = after.tracks[0].clips.back();
            c.expect("insert_at_red_line_uses_local_project_tempo", near(imported.startSeconds, 1.75)
                && imported.notes.size() == 2 && near(imported.notes[0].startSeconds, 0)
                && near(imported.notes[0].durationSeconds, 1.75)
                && near(imported.notes[1].startSeconds, 1.75) && near(imported.notes[1].durationSeconds, 2));
            c.expect("existing_track_settings_and_old_region_unchanged", after.name == "Keep project"
                && after.tracks[0].name == destination.name && after.tracks[0].trackType == type
                && after.tracks[0].pitchAlgorithm == destination.pitchAlgorithm
                && after.tracks[0].outputEngine == destination.outputEngine
                && after.tracks[0].voicebankDirectory == destination.voicebankDirectory
                && near(after.bpm, 120) && after.tempoChanges.size() == 1 && near(after.tempoChanges[0].bpm, 60)
                && after.tracks[0].clips[0].id == old.id && near(after.tracks[0].clips[0].startSeconds, 8)
                && after.tracks[0].clips[0].notes[0].id == oldNote.id
                && near(after.tracks[0].clips[0].notes[0].durationSeconds, .5));
            const auto applied = model.contentFingerprint();
            c.expect("existing_track_import_single_undo_and_redo", model.revisionNumber() == revision + 1
                && model.undo() && model.contentFingerprint() == before
                && model.redo() && model.contentFingerprint() == applied);
            const auto saved = c.folder.getChildFile("inserted.hjpx"); ProjectModel reopened;
            c.expect("inserted_region_survives_save_and_load", model.save(saved, error) && reopened.load(saved, error)
                && reopened.snapshot().tracks.size() == 2 && reopened.snapshot().tracks[0].clips.size() == 2
                && near(reopened.snapshot().tracks[0].clips.back().startSeconds, 1.75));
            c.expect("missing_target_never_falls_back_to_new_track",
                model.addMidiTrack(c.twoParts, 1, error, "deleted", 2).isEmpty()
                && model.contentFingerprint() == applied);
            c.expect("invalid_position_rejected_without_edit",
                model.addMidiTrack(c.twoParts, 1, error, destination.id, -1).isEmpty()
                && model.contentFingerprint() == applied);
            existing.tracks[0].accompaniment = true; model.resetDocument(existing);
            const auto ineligible = model.contentFingerprint();
            c.expect("accompaniment_rejected_without_edit",
                model.addMidiTrack(c.twoParts, 1, error, destination.id, 2).isEmpty()
                && model.contentFingerprint() == ineligible);
        }

        // ---- text that is not UTF-8: read as the kana it is
        {
            auto model = std::make_unique<ProjectModel>();
            const auto id = model->addMidiTrack(c.single, 0, error);
            const auto after = model->snapshot();
            const auto* track = trackOf(after, id);
            juce::String lyrics;
            for (const auto& each : notesOf(track)) lyrics << each.label << "/";
            c.report.add("single=" + (track != nullptr ? track->name : juce::String("-")) + ":" + lyrics);
            c.expect("shift_jis_is_read_as_kana",
                     track != nullptr && track->name == utf8("うた") && lyrics == utf8("さ/く/ら/"));
        }
        {
            const auto notMidi = c.folder.getChildFile("not.mid");
            notMidi.replaceWithText("hello");
            juce::String refused;
            c.expect("a_file_that_is_not_midi_is_refused",
                     ProjectModel::midiTrackChoices(notMidi, refused).empty() && refused.isNotEmpty());
        }

        // ---- in the window
        c.window = std::make_unique<MainComponent>();
        c.window->setBounds(0, 0, 1280, 760);
        c.window->diagnosticProject().replace(ProjectData{});
        const auto items = c.window->diagnosticTrackAreaMenu();
        int at = -1, reference = -1, deletion = -1;
        for (std::size_t index = 0; index < items.size(); ++index)
        {
            if (items[index].id == MainComponent::importMidiTrackMenuItem) at = static_cast<int>(index);
            if (items[index].id == 3) reference = static_cast<int>(index);
            if (items[index].id == 2) deletion = static_cast<int>(index);
        }
        c.expect("the_track_area_menu_offers_it",
                 at >= 0 && items[static_cast<std::size_t>(at)].enabled
                 && items[static_cast<std::size_t>(at)].text.contains("MIDI")
                 && reference < at && at < deletion);

        // One part: in it comes, and nothing is asked.
        c.window->importMidiTrackFrom(c.single);
        const auto askedForOne = juce::Component::getCurrentlyModalComponent() != nullptr;
        const auto afterOne = c.window->diagnosticProject().snapshot();
        c.expect("one_part_is_imported_without_asking",
                 !askedForOne && afterOne.tracks.size() == 1
                 && afterOne.tracks.front().name == utf8("うた")
                 && c.window->diagnosticSelectedTrack() == afterOne.tracks.front().id
                 && c.window->diagnosticStatusText().contains(utf8("うた")));

        // Two: asked which, and the second one taken.
        c.window->importMidiTrackFrom(c.twoParts);
        auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        auto* box = dialog != nullptr ? dialog->getComboBoxComponent("track") : nullptr;
        c.report.add("asked=" + (box != nullptr ? box->getItemText(0) + " / " + box->getItemText(1)
                                                : juce::String("-")));
        c.expect("two_parts_ask_which",
                 box != nullptr && box->getNumItems() == 2
                 && box->getItemText(0).startsWith("Lead") && box->getItemText(0).contains("4")
                 && box->getItemText(1).contains("Bass"));
        if (box == nullptr)
        {
            c.stopped = true;
            return;
        }
        box->setSelectedItemIndex(1);
        dialog->exitModalState(1);
    }();
    if (check->stopped)
    {
        finish();
        return;
    }
    Check::whenNoDialog(check, [check, finish]
    {
        auto& c = *check;
        const auto afterTwo = c.window->diagnosticProject().snapshot();
        const auto& added = afterTwo.tracks.back();
        auto notes = 0;
        for (const auto& clip : added.clips) notes += static_cast<int>(clip.notes.size());
        c.report.add("picked=" + added.name + ":" + juce::String(notes));
        c.expect("the_one_picked_comes_in",
                 afterTwo.tracks.size() == 2 && added.name == "Bass" && notes == 2
                 && c.window->diagnosticSelectedTrack() == added.id);

        // Asked again, and cancelled: nothing comes in.
        c.window->importMidiTrackFrom(c.twoParts);
        auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if (dialog == nullptr)
        {
            c.expect("cancelling_imports_nothing", false);
            finish();
            return;
        }
        dialog->exitModalState(0);
        Check::whenNoDialog(check, [check, finish]
        {
            check->expect("cancelling_imports_nothing",
                          check->window->diagnosticProject().snapshot().tracks.size() == 2);
            const auto target = check->window->diagnosticProject().snapshot().tracks.front().id;
            check->window->importMidiTrackFrom(check->twoParts, target, 4.25);
            auto* choice = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
            auto* tracks = choice != nullptr ? choice->getComboBoxComponent("track") : nullptr;
            check->expect("existing_track_also_offers_midi_part_choice", tracks && tracks->getNumItems() == 2);
            if (!tracks) { finish(); return; }
            tracks->setSelectedItemIndex(1); choice->exitModalState(1);
            Check::whenNoDialog(check, [check, finish, target]
            {
                const auto imported = check->window->diagnosticProject().snapshot();
                check->expect("dialog_imports_to_captured_target_and_position", imported.tracks.size() == 2
                    && imported.tracks.front().id == target && imported.tracks.front().clips.size() == 2
                    && std::abs(imported.tracks.front().clips.back().startSeconds - 4.25) < 1.e-8
                    && imported.tracks.front().clips.back().notes.size() == 2
                    && check->window->diagnosticSelectedTrack() == target);
                check->window->importMidiTrackFrom(check->single, target, 9);
                auto* single = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
                check->expect("existing_track_single_part_still_confirms", single != nullptr);
                if (!single) { finish(); return; }
                single->exitModalState(0);
                Check::whenNoDialog(check, [check, finish]
                {
                    check->expect("cancel_existing_import_keeps_regions",
                        check->window->diagnosticProject().snapshot().tracks.front().clips.size() == 2);
                    finish();
                });
            });
        });
    });
}

static void commandMidiExport(const juce::StringArray&, Session&)
{
    // The project written back out as a MIDI file.  Read two ways: by
    // the editor's own MIDI reader, which has to land the notes back
    // on the same seconds, and event by event, because what a reader
    // agrees with it about says nothing of the tempo map, the lyrics
    // or a note left hanging with no note-off to end it.
    []
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-midi-export-" + juce::Uuid().toDashedString());
        folder.createDirectory();

        // A song that changes speed partway: a file written in seconds
        // rather than in beats is still right up to the change and
        // wrong after it, which nothing but a tempo change can show.
        const auto ust = folder.getChildFile("song.ust");
        ust.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\nTempo=90.00\r\n"
                            "Tracks=1\r\nProjectName=song\r\nMode2=True\r\n"
                            "[#0000]\r\nLength=480\r\nLyric=a\r\nNoteNum=60\r\n"
                            "[#0001]\r\nLength=480\r\nLyric=i\r\nNoteNum=62\r\nIntensity=80\r\n"
                            "[#0002]\r\nLength=240\r\nLyric=R\r\nNoteNum=62\r\n"
                            "[#0003]\r\nLength=480\r\nLyric=u\r\nNoteNum=64\r\nTempo=150.00\r\n"
                            "[#0004]\r\nLength=480\r\nLyric=e\r\nNoteNum=65\r\n"
                            "[#TRACKEND]\r\n");
        auto project = std::make_unique<ProjectModel>();
        juce::String error;
        juce::StringArray warnings;
        project->addUstFile(ust, error, warnings,
                            ProjectModel::UstImportMode::replaceProject);
        // A second track, because a file with one says nothing about
        // whether each track goes to its own.
        project->addUstFile(ust, error, warnings,
                            ProjectModel::UstImportMode::addTrack);
        const auto data = project->snapshot();
        const auto target = folder.getChildFile("song.mid");
        expect("a_file_is_written",
               ProjectModel::writeMidiFile(data, target, error)
               && target.existsAsFile() && target.getSize() > 0);

        juce::MidiFile midi;
        {
            std::unique_ptr<juce::FileInputStream> stream(target.createInputStream());
            if (stream != nullptr) midi.readFrom(*stream);
        }
        expect("in_ticks_of_a_quarter", midi.getTimeFormat() == 480);
        expect("a_track_each_behind_the_conductor", midi.getNumTracks() == 3);

        // ---- the conductor track: the speed, and where it changes
        std::vector<std::pair<double, double>> tempi;   // tick, bpm
        auto signatures = 0, names = 0;
        if (midi.getNumTracks() > 0)
            if (const auto* conductor = midi.getTrack(0))
                for (int index = 0; index < conductor->getNumEvents(); ++index)
                {
                    const auto& message = conductor->getEventPointer(index)->message;
                    if (message.isTempoMetaEvent())
                    {
                        const auto perQuarter = message.getTempoSecondsPerQuarterNote();
                        tempi.emplace_back(message.getTimeStamp(),
                                           perQuarter > 1.0e-9 ? 60.0 / perQuarter : 0.0);
                    }
                    if (message.isTimeSignatureMetaEvent()) ++signatures;
                    if (message.isTrackNameEvent()
                        && message.getTextFromTextMetaEvent() == data.name) ++names;
                }
        for (const auto& [tick, bpm] : tempi)
            report.add("tempo@" + juce::String(tick, 0) + "=" + juce::String(bpm, 2));
        // 90 from the start, 150 from the fourth note -- two quarters
        // and a half-quarter rest in, which is tick 1200.
        expect("the_speed_and_its_change_are_written",
               tempi.size() == 2
               && std::abs(tempi[0].first) < 1.0e-9
               && std::abs(tempi[0].second - 90.0) < 0.01
               && std::abs(tempi[1].first - 1200.0) < 1.0
               && std::abs(tempi[1].second - 150.0) < 0.01);
        expect("counted_and_named", signatures == 1 && names == 1);

        // ---- a track: its name, its notes, its lyrics, nothing left on
        auto lyrics = juce::StringArray();
        auto trackNamed = false, everyNoteEnds = true, lyricsOnTheirNotes = true;
        auto notesOn = 0;
        std::map<int, int> sounding;
        auto velocityOfTheQuietNote = 0;
        if (midi.getNumTracks() > 1)
            if (const auto* first = midi.getTrack(1))
                for (int index = 0; index < first->getNumEvents(); ++index)
                {
                    const auto& message = first->getEventPointer(index)->message;
                    if (message.isTrackNameEvent())
                        trackNamed = trackNamed
                            || message.getTextFromTextMetaEvent() == data.tracks.front().name;
                    if (message.isTextMetaEvent() && message.getMetaEventType() == 5)
                    {
                        lyrics.add(message.getTextFromTextMetaEvent());
                        // The lyric belongs to the note it is sung on,
                        // so a note has to start where it is written.
                        auto onHere = false;
                        for (int other = 0; other < first->getNumEvents(); ++other)
                        {
                            const auto* candidate = first->getEventPointer(other);
                            onHere = onHere || (candidate->message.isNoteOn()
                                && std::abs(candidate->message.getTimeStamp()
                                            - message.getTimeStamp()) < 1.0e-9);
                        }
                        lyricsOnTheirNotes = lyricsOnTheirNotes && onHere;
                    }
                    if (message.isNoteOn())
                    {
                        ++notesOn;
                        // Two of the same pitch at once is a note that
                        // never ends: the second off ends the first.
                        everyNoteEnds = everyNoteEnds
                            && sounding[message.getNoteNumber()] == 0;
                        ++sounding[message.getNoteNumber()];
                        if (message.getNoteNumber() == 62)
                            velocityOfTheQuietNote = message.getVelocity();
                    }
                    if (message.isNoteOff()) --sounding[message.getNoteNumber()];
                }
        for (const auto& [number, count] : sounding)
        {
            juce::ignoreUnused(number);
            everyNoteEnds = everyNoteEnds && count == 0;
        }
        report.add("notes=" + juce::String(notesOn) + ",lyrics="
                   + lyrics.joinIntoString(""));
        expect("the_notes_and_their_words",
               trackNamed && notesOn == 4 && lyrics.joinIntoString("") == "aiue"
               && lyricsOnTheirNotes);
        expect("nothing_is_left_sounding", everyNoteEnds);
        // Intensity 80 came in as a note at 80% of its own level.
        expect("how_loud_each_note_is",
               velocityOfTheQuietNote == 80);

        // ---- read back into the editor: the same song, same seconds
        auto reopened = std::make_unique<ProjectModel>();
        const auto opens = reopened->addMidiFile(target, error);
        const auto back = reopened->snapshot();
        auto sameTiming = opens && back.tracks.size() == data.tracks.size();
        auto worstSeconds = 0.0;
        for (std::size_t index = 0; index < back.tracks.size() && sameTiming; ++index)
        {
            const auto& was = data.tracks[index].clips.front().notes;
            const auto& now = back.tracks[index].clips.front().notes;
            if (was.size() != now.size()) { sameTiming = false; break; }
            for (std::size_t note = 0; note < was.size(); ++note)
            {
                worstSeconds = std::max(worstSeconds,
                    std::abs(was[note].startSeconds - now[note].startSeconds));
                worstSeconds = std::max(worstSeconds,
                    std::abs(was[note].durationSeconds - now[note].durationSeconds));
                sameTiming = sameTiming
                    && std::abs(was[note].midiNote - now[note].midiNote) < 0.01f;
            }
        }
        report.add("worst_seconds=" + juce::String(worstSeconds, 4));
        // Half a tick at the slower of the two speeds.
        expect("it_opens_again_where_it_was",
               sameTiming && worstSeconds < 60.0 / 90.0 / 480.0);

        // ---- a speed written at the very start is the song's speed,
        //      not a second answer beside the one it replaces
        ProjectData restarted;
        restarted.bpm = 400.0;
        restarted.tempoChanges.push_back({ 0.0, 125.0 });
        restarted.tempoChanges.push_back({ 2.0, 90.0 });
        restarted.tracks = data.tracks;
        const auto restartedFile = folder.getChildFile("restarted.mid");
        juce::MidiFile third;
        if (ProjectModel::writeMidiFile(restarted, restartedFile, error))
        {
            std::unique_ptr<juce::FileInputStream> stream(
                restartedFile.createInputStream());
            if (stream != nullptr) third.readFrom(*stream);
        }
        std::vector<std::pair<double, double>> restartedTempi;
        if (third.getNumTracks() > 0)
            if (const auto* conductor = third.getTrack(0))
                for (int index = 0; index < conductor->getNumEvents(); ++index)
                {
                    const auto& message = conductor->getEventPointer(index)->message;
                    if (!message.isTempoMetaEvent()) continue;
                    const auto perQuarter = message.getTempoSecondsPerQuarterNote();
                    restartedTempi.emplace_back(message.getTimeStamp(),
                        perQuarter > 1.0e-9 ? 60.0 / perQuarter : 0.0);
                }
        for (const auto& [tick, bpm] : restartedTempi)
            report.add("restarted@" + juce::String(tick, 0) + "=" + juce::String(bpm, 2));
        expect("one_speed_at_a_time",
               restartedTempi.size() == 2
               && std::abs(restartedTempi[0].first) < 1.0e-9
               && std::abs(restartedTempi[0].second - 125.0) < 0.01
               && std::abs(restartedTempi[1].first - 960.0) < 1.0
               && std::abs(restartedTempi[1].second - 90.0) < 0.01);

        // ---- projects a song does not make, held to the writer alone
        ProjectData made;
        made.bpm = 120.0;
        made.name = "made";
        TrackData track;
        track.id = "t";
        track.name = "made track";
        track.compose = true;
        ClipData clip;
        clip.id = "c";
        clip.startSeconds = 0.0;
        const auto note = [](const juce::String& id, double start, double length,
                             float midiNote)
        {
            NoteData made;
            made.id = id;
            made.startSeconds = start;
            made.durationSeconds = length;
            made.midiNote = midiNote;
            return made;
        };
        // Two of one pitch, overlapping, and one before the timeline
        // starts -- neither of which a MIDI file has any way to say.
        clip.notes.push_back(note("n1", 0.0, 2.0, 60.0f));
        clip.notes.push_back(note("n2", 1.0, 1.0, 60.0f));
        clip.notes.push_back(note("n3", -1.0, 0.5, 67.0f));
        track.clips.push_back(clip);
        made.tracks.push_back(track);
        const auto awkward = folder.getChildFile("awkward.mid");
        expect("an_awkward_project_still_writes",
               ProjectModel::writeMidiFile(made, awkward, error));
        juce::MidiFile second;
        {
            std::unique_ptr<juce::FileInputStream> stream(awkward.createInputStream());
            if (stream != nullptr) second.readFrom(*stream);
        }
        auto overlapEnded = false, startsAtZero = false;
        auto stillSounding = 0;
        if (second.getNumTracks() > 1)
            if (const auto* only = second.getTrack(1))
                for (int index = 0; index < only->getNumEvents(); ++index)
                {
                    const auto& message = only->getEventPointer(index)->message;
                    if (message.isNoteOn())
                    {
                        ++stillSounding;
                        // The one that starts before the timeline is
                        // pulled to its start rather than to a
                        // negative tick, which no file can hold.
                        if (message.getNoteNumber() == 67)
                            startsAtZero = std::abs(message.getTimeStamp()) < 1.0e-9;
                    }
                    if (message.isNoteOff())
                    {
                        --stillSounding;
                        // The first of the pair gives way where the
                        // second begins: a second at 120 is two
                        // quarters, so tick 960.
                        if (message.getNoteNumber() == 60)
                        {
                            report.add("first_off@"
                                       + juce::String(message.getTimeStamp(), 0));
                            overlapEnded = overlapEnded
                                || std::abs(message.getTimeStamp() - 960.0) < 1.0;
                        }
                    }
                    // Never two of the same pitch at once.
                    if (stillSounding < 0) stillSounding = 99;
                }
        expect("the_earlier_of_two_gives_way", overlapEnded);
        expect("and_nothing_starts_before_the_song", startsAtZero);
        expect("and_none_of_it_hangs", stillSounding == 0);

        // ---- a project with nothing in it is refused, and the file
        //      that was there is left alone
        const auto kept = folder.getChildFile("kept.mid");
        kept.replaceWithText("not a MIDI file");
        juce::String emptyError;
        const auto refused = !ProjectModel::writeMidiFile(ProjectData{}, kept, emptyError);
        expect("an_empty_project_is_refused",
               refused && emptyError.isNotEmpty()
               && kept.loadFileAsString() == "not a MIDI file");

        folder.deleteRecursively();
        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandUstImport(const juce::StringArray&, Session&)
{
    // Importing a second UST.  It used to be added behind the first:
    // its track went to the bottom, the roll kept showing the song
    // already open, and -- because a UST only owns the tempo when it
    // is the first thing in the project -- the new song was bent to
    // the old one's speed.  Nothing of it was visible, so the file
    // looked unread.
    //
    // Two songs in one project is still worth having, so both ways are
    // measured here: opening one, which leaves nothing of the old
    // project, and adding one, which leaves all of it.
    []
    {
        juce::StringArray report;
        auto ok = true;
        const auto expect = [&report, &ok](const char* name, bool value)
        {
            report.add(juce::String(name) + "=" + (value ? "1" : "0"));
            ok = ok && value;
        };
        const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("hachi-ust-import-" + juce::Uuid().toDashedString());
        folder.createDirectory();
        // Two songs that agree about nothing: a different tempo, a
        // different length, a different name, and one of them with a
        // tempo change partway through.
        const auto first = folder.getChildFile("first.ust");
        first.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\nTempo=90.00\r\n"
                              "Tracks=1\r\nProjectName=first\r\nMode2=True\r\n"
                              "[#0000]\r\nLength=480\r\nLyric=a\r\nNoteNum=60\r\n"
                              "[#0001]\r\nLength=480\r\nLyric=i\r\nNoteNum=62\r\n"
                              "[#0002]\r\nLength=480\r\nLyric=u\r\nNoteNum=64\r\n"
                              "[#TRACKEND]\r\n");
        const auto second = folder.getChildFile("second.ust");
        second.replaceWithText("[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\nTempo=140.00\r\n"
                               "Tracks=1\r\nProjectName=second\r\nMode2=True\r\n"
                               "[#0000]\r\nLength=480\r\nLyric=ka\r\nNoteNum=65\r\n"
                               "[#0001]\r\nLength=480\r\nLyric=ki\r\nNoteNum=67\r\n"
                               "[#0002]\r\nLength=480\r\nLyric=ku\r\nNoteNum=69\r\nTempo=100.00\r\n"
                               "[#0003]\r\nLength=480\r\nLyric=ke\r\nNoteNum=71\r\n"
                               "[#0004]\r\nLength=480\r\nLyric=ko\r\nNoteNum=72\r\n"
                               "[#TRACKEND]\r\n");

        auto project = std::make_unique<ProjectModel>();
        juce::String error;
        juce::StringArray warnings;
        juce::String firstTrack, secondTrack;
        const auto opened = project->addUstFile(first, error, warnings,
            ProjectModel::UstImportMode::replaceProject, &firstTrack);
        auto data = project->snapshot();
        const auto lyricsOf = [](const ProjectData& song, std::size_t track)
        {
            juce::StringArray lyrics;
            if (track < song.tracks.size() && !song.tracks[track].clips.empty())
                for (const auto& note : song.tracks[track].clips.front().notes)
                    lyrics.add(note.label);
            return lyrics.joinIntoString("");
        };
        expect("a_song_opens", opened && data.tracks.size() == 1
               && lyricsOf(data, 0) == "aiu"
               && std::abs(data.bpm - 90.0) < 1.0e-9);
        expect("the_track_is_named", firstTrack.isNotEmpty()
               && data.tracks.front().id == firstTrack);
        // Nothing open, nothing to ask about; with a song open the
        // choice between the two ways is the user's to make.
        expect("no_question_on_an_empty_project",
               !MainComponent::ustImportNeedsChoice(ProjectData{}));
        expect("a_question_once_a_song_is_open",
               MainComponent::ustImportNeedsChoice(data));

        // ---- opening the second one: nothing of the first is left
        const auto replaced = project->addUstFile(second, error, warnings,
            ProjectModel::UstImportMode::replaceProject, &secondTrack);
        data = project->snapshot();
        expect("the_second_song_replaces_the_first",
               replaced && data.tracks.size() == 1
               && lyricsOf(data, 0) == "kakikukeko");
        expect("and_is_the_track_shown", data.tracks.front().id == secondTrack
               && secondTrack != firstTrack);
        // The tempo is the reason a second import sounded wrong even
        // when the track was found: a song that is not the first thing
        // in the project does not own it.
        expect("and_brings_its_own_tempo", std::abs(data.bpm - 140.0) < 1.0e-9
               && data.tempoChanges.size() == 1
               && std::abs(data.tempoChanges.front().bpm - 100.0) < 1.0e-9);
        report.add("bpm=" + juce::String(data.bpm, 2) + ",changes="
                   + juce::String(static_cast<int>(data.tempoChanges.size())));
        // Note lengths follow that tempo: a quarter note at 140.
        const auto quarter = 60.0 / 140.0;
        const auto& opening = data.tracks.front().clips.front().notes.front();
        expect("and_the_notes_are_that_long",
               std::abs(opening.durationSeconds - quarter) < 1.0e-6);

        // Replacing a song must never restore a different document via Undo.
        const auto undone = project->undo();
        data = project->snapshot();
        expect("replace_song_starts_new_undo_history",
               !undone && !project->canRedo() && data.tracks.size() == 1
               && lyricsOf(data, 0) == "kakikukeko");

        // ---- a file that cannot be read takes nothing with it
        const auto broken = folder.getChildFile("broken.ust");
        broken.replaceWithText("this is not a UST at all\r\n");
        juce::String brokenError;
        const auto refused = !project->addUstFile(broken, brokenError, warnings,
            ProjectModel::UstImportMode::replaceProject);
        data = project->snapshot();
        expect("an_unreadable_file_keeps_the_project",
               refused && brokenError.isNotEmpty() && data.tracks.size() == 1
               && lyricsOf(data, 0) == "kakikukeko");

        // ---- adding: the song already open is left exactly as it was
        auto both = std::make_unique<ProjectModel>();
        juce::String addedFirst, addedSecond;
        both->addUstFile(first, error, warnings,
                         ProjectModel::UstImportMode::addTrack, &addedFirst);
        const auto before = both->snapshot();
        const auto added = both->addUstFile(second, error, warnings,
            ProjectModel::UstImportMode::addTrack, &addedSecond);
        const auto after = both->snapshot();
        expect("adding_keeps_both", added && after.tracks.size() == 2
               && lyricsOf(after, 0) == "aiu" && lyricsOf(after, 1) == "kakikukeko");
        expect("and_shows_the_one_just_added",
               after.tracks.back().id == addedSecond && addedSecond != addedFirst);
        // The first song still owns the project, which is why the
        // choice is worth putting to the user rather than guessing.
        expect("and_leaves_the_tempo_to_the_song_that_was_first",
               std::abs(after.bpm - before.bpm) < 1.0e-9
               && std::abs(after.bpm - 90.0) < 1.0e-9);
        expect("and_does_not_move_it",
               after.tracks.front().clips.front().notes.front().startSeconds
                   == before.tracks.front().clips.front().notes.front().startSeconds);

        folder.deleteRecursively();
        std::cout << report.joinIntoString("|") << "|ok=" << (ok ? 1 : 0) << std::endl;
        completeCommand(ok ? 0 : 4);
    }();
}

static void commandUstEncoding(const juce::StringArray& arguments, Session&)
{
    // A UST from a Japanese machine opened here came out garbled: it
    // is Shift-JIS, and anything not UTF-8 was read in the local code
    // page, which on a Chinese machine is GBK.  Every kana became a
    // rare hanzi.  But the USTs on this machine are GBK, kana lyrics
    // and all, and must keep reading as they did.
    //
    // The fixtures are encoded by Python's codecs (see
    // make_ust_encoding_fixtures.py), so the Windows decoding is held
    // to a second implementation.  Each is named for the encoding it
    // was written in and has the text it must come back as beside it.
    //
    // Every fixture is read as five machines would read it: this one,
    // and Chinese, Japanese, Korean and Taiwanese ones.  Shift-JIS and
    // UTF-8 must come back right on all of them, GBK on the Chinese and
    // Japanese ones, and Big5 and Korean files on their own machines,
    // where they read correctly before and must go on doing so.  Kana
    // are what decide, so a Shift-JIS or GBK file with none is held
    // only to the machine it was written on.  On
    // this machine the e2e fixtures -- a real song carried to
    // Shift-JIS and every real UST on the disk -- are also imported
    // through ProjectModel and compared lyric by lyric.
    [&arguments]
    {
        const juce::File directory(arguments[1].unquoted());
        auto fixtures = directory.findChildFiles(juce::File::findFiles, false, "*.ust");
        fixtures.sort();

        // 0 is this machine, through the overload the importer uses.
        const std::vector<int> machines { 0, 936, 932, 949, 950 };
        const auto expectation = [](const juce::String& name, bool hasKana, int machine)
        {
            const auto kind = name.upToFirstOccurrenceOf("-", false, false);
            const auto local = machine == 0 ? 936 : machine;
            // Kana decide the reading.  Without any, the local code
            // page settles it as it always did, so such a file can
            // only be held to the machine it was written on.
            if (!hasKana && (kind == "sjis" || kind == "gbk"))
            {
                if (kind == "sjis" && local == 932) return juce::String("Shift-JIS");
                if (kind == "gbk" && local == 936) return juce::String("GBK");
                return juce::String();
            }
            if (kind == "sjis") return juce::String("Shift-JIS");
            if (kind == "utf8") return juce::String("UTF-8");
            if (kind == "gbk" && (local == 936 || local == 932)) return juce::String("GBK");
            if (kind == "big5" && local == 950) return juce::String("code page 950");
            if (kind == "euckr" && local == 949) return juce::String("code page 949");
            return juce::String();
        };

        auto failures = 0;
        auto endToEnd = 0;
        auto lyricsCompared = 0;
        std::map<int, int> asserted;
        for (const auto& file : fixtures)
        {
            const auto name = file.getFileNameWithoutExtension();
            const auto kind = name.upToFirstOccurrenceOf("-", false, false);
            juce::MemoryBlock bytes, referenceBytes;
            if (!file.loadFileAsData(bytes)
                || !file.withFileExtension("utf8").loadFileAsData(referenceBytes))
            {
                std::cout << name << "=unreadable|";
                ++failures;
                continue;
            }
            const auto reference = juce::String::fromUTF8(
                static_cast<const char*>(referenceBytes.getData()),
                static_cast<int>(referenceBytes.getSize()));
            auto hasKana = false;
            for (const auto character : reference)
                hasKana = hasKana || (character >= 0x3041 && character <= 0x3096)
                    || (character >= 0x30A1 && character <= 0x30FA);

            for (const auto machine : machines)
            {
                const auto expected = expectation(name, hasKana, machine);
                if (expected.isEmpty()) continue;
                juce::String used;
                const auto text = machine == 0
                    ? backend::UstImporter::decode(bytes, used)
                    : backend::UstImporter::decode(bytes, used, machine);
                ++asserted[machine];
                if (text == reference && used == expected) continue;
                ++failures;
                // Where it went wrong, as line number and code points,
                // so a failure reads without a console that shows CJK.
                juce::StringArray gotLines, wantLines;
                gotLines.addLines(text);
                wantLines.addLines(reference);
                auto line = 0;
                while (line < gotLines.size() && line < wantLines.size()
                       && gotLines[line] == wantLines[line])
                    ++line;
                juce::String codes;
                for (const auto character : gotLines[line])
                    if (character > 0x7f)
                        codes << juce::String::toHexString(static_cast<int>(character)) << " ";
                std::cout << name << "@" << (machine == 0 ? juce::String("here")
                                                          : juce::String(machine))
                          << "=FAIL(read_as=" << used << " first_bad_line=" << line
                          << " codes=" << codes.trim() << ")|";
            }

            if (!name.contains("-e2e-")) continue;
            ++endToEnd;
            auto project = std::make_unique<ProjectModel>();
            juce::String error;
            juce::StringArray warnings, parseWarnings;
            std::vector<juce::String> want, got;
            const auto parsed = backend::UstImporter::parse(reference, parseWarnings);
            for (const auto& note : parsed.notes)
                if (!note.isRest() && note.lengthTicks > 0)
                    want.push_back(note.lyric.trim());
            if (project->addUstFile(file, error, warnings))
            {
                const auto data = project->snapshot();
                for (const auto& track : data.tracks)
                    for (const auto& clip : track.clips)
                        for (const auto& note : clip.notes)
                            got.push_back(note.label);
            }
            // A file holding only a rest has no lyrics on either side;
            // the total below is what keeps that honest.
            lyricsCompared += static_cast<int>(got.size());
            if (got != want)
            {
                ++failures;
                std::cout << name << "=LYRICS_FAIL(got=" << got.size()
                          << " want=" << want.size() << ")|";
            }
        }

        // A directory short of fixtures must not pass for having
        // nothing in it to fail.
        const auto enough = asserted[0] >= 22 && asserted[936] >= 22
            && asserted[932] >= 19 && asserted[949] >= 10 && asserted[950] >= 10
            && endToEnd >= 12 && lyricsCompared >= 3000;
        std::cout << "read_here=" << asserted[0] << "|as_936=" << asserted[936]
                  << "|as_932=" << asserted[932] << "|as_949=" << asserted[949]
                  << "|as_950=" << asserted[950]
                  << "|through_project=" << endToEnd
                  << "|lyrics_compared=" << lyricsCompared
                  << "|failures=" << failures
                  << "|enough_fixtures=" << (enough ? 1 : 0) << std::endl;
        completeCommand(failures == 0 && enough ? 0 : 4);
    }();
}

static void commandUst(const juce::StringArray& arguments, Session&)
{
    // Opening a UST.  Two things are easy to get wrong and impossible
    // to see afterwards: the tick-to-time conversion, which scales the
    // whole song and reads as a tempo bug, and the pitch bends, whose
    // values are tenths of a semitone measured from each note's own
    // pitch -- read as cents or as absolute pitch, the song is still
    // in tune at every note and wrong everywhere between them.
    const juce::File file(arguments[1].unquoted());
    ProjectModel project;
    juce::String error;
    juce::StringArray warnings;
    if (!project.addUstFile(file, error, warnings))
    {
        std::cout << "opened=0|error=" << error << std::endl;
        completeCommand(3);
        return;
    }
    const auto data = project.snapshot();
    const auto& track = data.tracks.front();
    const auto& clip = track.clips.front();

    // A plain UTAU track, which is what a UST describes.
    const auto asUtau = track.pitchAlgorithm == PitchAlgorithm::utau
        && track.utauMode == UtauMode::classic && track.compose;

    // Timing: every note starts where the one before it ended, or
    // later where the UST had a rest, and never earlier.
    auto ordered = true;
    auto sounding = 0.0;
    for (std::size_t index = 0; index < clip.notes.size(); ++index)
    {
        const auto& note = clip.notes[index];
        sounding += note.durationSeconds;
        if (index > 0)
        {
            const auto& previous = clip.notes[index - 1];
            if (note.startSeconds < previous.startSeconds
                                    + previous.durationSeconds - 1.0e-6)
                ordered = false;
        }
    }
    // A quarter note at this project's tempo, against a note whose
    // length the UST wrote in ticks.  480 ticks is one quarter.
    const auto quarter = 60.0 / data.bpm;
    auto lengthsMatch = true;
    for (const auto& note : clip.notes)
    {
        const auto quarters = note.durationSeconds / quarter;
        // Every length in a UST is a whole number of ticks, so every
        // duration must land on a multiple of 1/480 of a quarter.
        const auto ticks = quarters * 480.0;
        if (std::abs(ticks - std::round(ticks)) > 0.05) lengthsMatch = false;
    }

    // The pitch bends.  Their first point sits before the note starts
    // -- that is what a portamento out of the previous note is -- and
    // its pitch should be near the previous note's, because that is
    // where the singer is coming from.
    auto bent = 0, reachesBack = 0, landsOnTheNeighbour = 0;
    for (std::size_t index = 0; index < clip.notes.size(); ++index)
    {
        const auto& note = clip.notes[index];
        if (note.pitchControlPoints.size() < 2) continue;
        ++bent;
        const auto& first = note.pitchControlPoints.front();
        if (first.timeSeconds < 0.0) ++reachesBack;
        if (index > 0 && first.timeSeconds < 0.0)
        {
            const auto previous = clip.notes[index - 1].midiNote;
            if (std::abs(first.targetMidi - previous) < 0.51f)
                ++landsOnTheNeighbour;
        }
    }
    // Not every bend starts on the previous note -- plenty are scoops
    // from nowhere -- but the great majority do, and the scaling is
    // what decides it.  On the reference song 138 of 152 land there
    // when the values are read as tenths of a semitone and 53 of 152
    // when they are read as cents, so two thirds separates the two
    // without being tight enough to fail on a differently sung file.
    const auto scaledRight = reachesBack > 0
        && landsOnTheNeighbour * 3 >= reachesBack * 2;

    // The per-note UTAU parameters.  These reach the resampler as
    // argv, so a value dropped on the way in is silently a different
    // performance rather than an error.
    auto withFlags = 0, withVelocity = 0, withPreutterance = 0, quiet = 0;
    for (const auto& note : clip.notes)
    {
        if (note.utauFlags.isNotEmpty()) ++withFlags;
        if (note.utauConsonantVelocity != inheritedUtauConsonantVelocity)
            ++withVelocity;
        if (note.utauPreutteranceOverrideEnabled) ++withPreutterance;
        if (std::abs(note.gain - 1.0f) > 1.0e-4f) ++quiet;
    }
    // The envelopes, checked against the values they were read from
    // rather than against themselves.  Three things have to hold, and
    // each fails silently: the shape is anchored one preutterance
    // before the note, its end is the note's end, and the closing ramp
    // starts p3 before that.  Volumes are percentages of the note's
    // own level, so 100 has to arrive as unity and not as +40 dB.
    juce::StringArray parseWarnings;
    const auto sourceProject = backend::UstImporter::read(file, error,
                                                          parseWarnings);
    std::vector<const backend::UstNote*> sourceNotes;
    if (sourceProject)
        for (const auto& source : sourceProject->notes)
            if (!source.isRest()
                && backend::UstImporter::quarterNotes(source.lengthTicks) > 0.0)
                sourceNotes.push_back(&source);

    auto enveloped = 0, silentEnds = 0, monotonic = 0;
    auto anchoredAtLeadIn = 0, endsAtTheNote = 0, releaseAtP3 = 0, unityIsUnity = 0;
    auto comparable = 0, endsComparable = 0;
    const auto paired = sourceNotes.size() == clip.notes.size();
    for (std::size_t index = 0; index < clip.notes.size() && paired; ++index)
    {
        const auto& note = clip.notes[index];
        const auto& source = *sourceNotes[index];
        const auto& envelope = note.amplitudeEnvelope;
        if (!source.hasEnvelope || envelope.size() < 3) continue;
        ++enveloped;
        if (envelope.front().gainDb <= -59.9f
            && envelope.back().gainDb <= -59.9f) ++silentEnds;
        auto ordered = true;
        for (std::size_t step = 1; step < envelope.size(); ++step)
            if (envelope[step].timeSeconds < envelope[step - 1].timeSeconds - 1.0e-9)
                ordered = false;
        if (ordered) ++monotonic;

        const auto lead = note.utauPreutteranceOverrideEnabled
            ? note.utauPreutteranceSeconds : 0.0;
        if (std::abs(envelope.front().timeSeconds + lead) < 1.0e-6)
            ++anchoredAtLeadIn;
        // On a note too short to hold its opening ramps the points
        // are pushed forward rather than dropped, and the last of them
        // then sits past the note's end.  That is the squeeze, not a
        // misread envelope, so only the ones with room are compared.
        if (envelope[envelope.size() - 2].timeSeconds
                <= note.durationSeconds + 1.0e-9)
        {
            ++endsComparable;
            if (std::abs(envelope.back().timeSeconds - note.durationSeconds) < 1.0e-6)
                ++endsAtTheNote;
        }
        // The closing ramp begins p3 before the end.  On a note too
        // short to hold both ramps the points are squeezed together,
        // so only the ones with room are compared.
        const auto release = note.durationSeconds - source.envelopeP3 / 1000.0;
        if (release > envelope[envelope.size() - 3].timeSeconds)
        {
            ++comparable;
            if (std::abs(envelope[envelope.size() - 2].timeSeconds - release) < 1.0e-6)
                ++releaseAtP3;
        }
        // v2 is the level the note is actually sung at, and it is 100
        // almost everywhere in a UST, which must mean unity gain.
        if (std::abs(source.envelopeV2 - 100.0) < 1.0e-9)
            if (std::abs(envelope[2].gainDb) < 1.0e-4f) ++unityIsUnity;
    }
    const auto envelopesRead = paired && enveloped > 0
        && silentEnds == enveloped && monotonic == enveloped
        && anchoredAtLeadIn == enveloped
        && endsComparable > 0 && endsAtTheNote == endsComparable
        && comparable > 0 && releaseAtP3 == comparable
        && unityIsUnity > 0;

    std::cout << "envelopes=" << enveloped
              << "|notes_pair_up=" << (paired ? 1 : 0)
              << "|both_ends_silent=" << silentEnds
              << "|times_in_order=" << monotonic
              << "|anchored_one_preutterance_early=" << anchoredAtLeadIn
              << "|ends_at_the_note_end=" << endsAtTheNote
              << "/" << endsComparable
              << "|release_starts_at_p3=" << releaseAtP3 << "/" << comparable
              << "|full_volume_is_unity=" << unityIsUnity
              << "|envelopes_read=" << (envelopesRead ? 1 : 0)
              << std::endl;
                std::cout << "global_flags=" << track.utauGlobalFlags
              << "|notes_with_flags=" << withFlags
              << "|notes_with_velocity=" << withVelocity
              << "|notes_with_preutterance=" << withPreutterance
              << "|notes_off_unity_gain=" << quiet
              << std::endl;
    std::cout << "opened=1|notes=" << clip.notes.size()
              << "|bpm=" << data.bpm
              << "|plain_utau_track=" << (asUtau ? 1 : 0)
              << "|notes_in_order=" << (ordered ? 1 : 0)
              << "|durations_land_on_ticks=" << (lengthsMatch ? 1 : 0)
              << "|bent=" << bent << "|reach_back=" << reachesBack
              << "|start_on_the_previous_note=" << landsOnTheNeighbour
              << "|bend_scaling=" << (scaledRight ? 1 : 0)
              << "|sounding_seconds=" << sounding
              << "|first_lyric=" << clip.notes.front().label
              << "|warnings=" << warnings.size()
              << std::endl;
    for (const auto& warning : warnings)
        std::cout << "  warning: " << warning << std::endl;
    completeCommand(asUtau && ordered && lengthsMatch
                              && scaledRight && bent > 0
                              && envelopesRead ? 0 : 4);
}

std::span<const Command> interchangeCommands()
{
    static constexpr Command cases[] {
        { "--smoke-load-timing", 1, commandLoadTiming },
        { "--smoke-native-hjm", 0, commandNativeHjm },
        { "--smoke-ust-pitch", 0, commandUstPitch },
        { "--smoke-ust-vibrato", 0, commandUstVibrato },
        { "--smoke-mcp-roots", 0, commandMcpRoots },
        { "--smoke-mcp-schema", 0, commandMcpSchema },
        { "--smoke-dragged-transition", 0, commandDraggedTransition },
        { "--smoke-forward-bend", 0, commandForwardBend },
        { "--smoke-midi-track-import", 0, commandMidiTrackImport },
        { "--smoke-midi-export", 0, commandMidiExport },
        { "--smoke-ust-import", 0, commandUstImport },
        { "--smoke-ust-encoding", 1, commandUstEncoding },
        { "--smoke-ust", 1, commandUst },
    };
    return cases;
}
}
