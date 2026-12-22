#pragma once
#include "AudioEngine.h"
#include "NativeVirtualConnectionPlan.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace hachi::mcpnative
{
struct Field
{
    const char* name;
    float NoteData::*member;
    float low, high;
};
inline constexpr Field fields[] {
    { "gain", &NoteData::gain, 0, 4 },
    { "breath", &NoteData::breath, 0, 1 },
    { "tension", &NoteData::tension, -1, 1 },
    { "formant_semitones", &NoteData::formantSemitones, -12, 12 },
    { "modulation", &NoteData::modulation, 0, 2 },
    { "drift", &NoteData::drift, 0, 2 }
};

inline bool numeric(const juce::var& v)
{
    return (v.isInt() || v.isInt64() || v.isDouble()) && std::isfinite(double(v));
}

struct Target
{
    const TrackData* track;
    const ClipData* clip;
    const NoteData* note;

    bool editable() const
    {
        return trackShowsAllNativeRegions(*track) && !track->referenceOnly && !trackUsesVoicebankSynthesis(*track);
    }
    bool ordinary() const
    {
        return editable() && note->pronunciationKind == PronunciationKind::normal
            && note->materialBridgeLeft.isEmpty() && note->materialBridgeRight.isEmpty() && !note->nativeUnpitched;
    }
    bool hasManualPitch() const
    {
        return note->pitchSupportAuthored || note->nativePitchHandlesPlaced || !note->pitchControlPoints.empty()
            || std::any_of(note->contour.begin(), note->contour.end(), [](const auto& p){ return p.hasManualTarget; });
    }
    const ClipData* owner() const
    {
        if (clip->parts.empty()) return clip;
        for (const auto& part : clip->parts)
            if (part.id == note->clipPartId) return &part;
        return nullptr;
    }
    double start() const { return clip->startSeconds + note->startSeconds; }
};

using Targets = std::map<juce::String, Target>;
inline Targets selectedTargets(const ProjectData& data, const std::vector<juce::String>& sorted)
{
    Targets result;
    for (const auto& t : data.tracks)
        for (const auto& c : t.clips)
            for (const auto& n : c.notes)
                if (std::binary_search(sorted.begin(), sorted.end(), n.id)
                    && !result.emplace(n.id, Target{ &t, &c, &n }).second) return {};
    return result;
}

// Retain only the proposed edits. A preview must never keep a copy of an old
// project that could replace an intervening change to a different track.
struct Plan
{
    using Change = std::pair<float NoteData::*, float>;
    juce::String token, document, group;
    std::uint64_t revision = 0;
    std::vector<juce::String> selection;
    std::set<juce::String> touched;
    std::map<juce::String, std::vector<Change>> parameters;
    std::vector<ProjectModel::PointCurveEdit> curves;
    // Track-wide algorithm changes are separate from note edits. The selection
    // limits the audio comparison only, never the scope of this change.
    juce::String engineTrack;
    std::optional<PitchAlgorithm> engine;

    bool apply(ProjectModel& model, std::uint64_t expected, juce::String& error) const
    {
        if (expected != model.revisionNumber()) { error = "STALE_PREVIEW"; return false; }
        if (engine)
        {
            model.setTrackEditingType(engineTrack, TrackType::hachi, *engine);
            if (model.revisionNumber() != expected) return true;
            error = "No effective native engine change";
            return false;
        }
        if (!curves.empty()) return model.setPointCurves(curves, expected, &error);
        if (parameters.empty()) return false;
        std::map<juce::String, float> gains;
        for (const auto& [id, changes] : parameters)
            if (changes.size() == 1 && changes.front().first == &NoteData::gain)
                gains.emplace(id, changes.front().second);
        if (gains.size() == parameters.size()) return model.setNoteGains(gains, expected);

        auto draft = model.snapshot();
        std::size_t applied = 0;
        for (auto& t : draft.tracks)
            for (auto& c : t.clips)
                for (auto& n : c.notes)
                    if (const auto it = parameters.find(n.id); it != parameters.end())
                    {
                        for (const auto& [member, value] : it->second) n.*member = value;
                        ++applied;
                    }
        if (applied != parameters.size()) { error = "Tuning target changed"; return false; }
        model.replace(std::move(draft));
        return true;
    }
};

inline bool reject(juce::String& error, const juce::String& reason)
{
    error = reason;
    return false;
}

inline bool addStroke(Plan& plan, const NoteData& note, const juce::var& edit, int& total, juce::String& error)
{
    if (!edit.hasProperty("pitch") && !edit.hasProperty("amplitude_db")) return reject(error, "Empty curve edit");
    for (const auto* key : { "pitch", "amplitude_db" })
    {
        if (!edit.hasProperty(key)) continue;
        const auto points = edit[key];
        if (!points.isArray() || points.size() < 2 || points.size() > 256 || (total += points.size()) > 4096)
            return reject(error, "Expected 2..256 points per curve and at most 4096 in total");
        const bool pitch = juce::String(key) == "pitch";
        ProjectModel::PointCurveEdit command;
        command.noteId = note.id;
        command.kind = pitch ? ProjectModel::PointCurveEdit::pitch : ProjectModel::PointCurveEdit::amplitude;
        std::vector<PitchCurveEditPoint> stroke;
        double previous = -1.;
        for (const auto& pair : *points.getArray())
        {
            if (!pair.isArray() || pair.size() != 2 || !numeric(pair[0]) || !numeric(pair[1]))
                return reject(error, "Expected finite [seconds, value] pairs");
            const double seconds = pair[0], value = pair[1];
            if (seconds < 0. || seconds <= previous + 1.e-5 || seconds > note.durationSeconds + 1.e-9
                || value < (pitch ? 0. : -60.) || value > (pitch ? 127. : 12.))
                return reject(error, "Curve time, order or value out of range");
            previous = seconds;
            const auto time = std::min(seconds, note.durationSeconds);
            if (pitch) stroke.push_back({ time, float(value), PitchCurveShape::linear });
            else command.amplitudePoints.push_back({ time, float(value) });
        }
        if (pitch)
        {
            command.authorPitchSupport = true;
            if (!composeNativePitchStroke(note, stroke, command.pitchPoints, command.storePitchControlPoints, error))
                return false;
        }
        plan.curves.push_back(std::move(command));
    }
    return true;
}

// Unlike dev's group-specific curve storage, local 0.31 builds its shared
// virtual line from the individual notes. Splice each side of a join on the
// same project clock, retaining the unedited interior (including cubic bends).
inline bool addGlide(Plan& plan, const Targets& targets, double strength, bool replace, juce::String& error)
{
    if (!std::isfinite(strength) || strength <= 0. || strength > 1. || plan.group.isEmpty())
        return reject(error, "Supply group_id and amplitude in (0,1]");
    const auto& track = *targets.begin()->second.track;
    const auto found = std::find_if(track.nativeVirtualGroups.begin(), track.nativeVirtualGroups.end(),
        [&](const auto& group){ return group.enabled && group.id == plan.group; });
    if (found == track.nativeVirtualGroups.end()) return reject(error, "Unknown enabled virtual group");
    auto members = found->orderedNoteIds;
    std::sort(members.begin(), members.end());
    if (members != plan.selection) return reject(error, "Select exactly this group including all transitions");
    NativeVirtualConnectionPlan route;
    if (!planNativeVirtualConnection(track, found->orderedNoteIds, route, error, NativeVirtualResolveMode::retainedConnection))
        return false;

    struct Voice { double begin, end; NoteData note; };
    std::vector<Voice> voices;
    for (const auto& member : route.members)
    {
        const auto& target = targets.at(member.noteId);
        if (member.materialBridge || target.note->pronunciationKind == PronunciationKind::transition) continue;
        if (!target.ordinary() || target.track != &track) return reject(error, "Unpitched or invalid glide endpoint");
        if (!replace && target.hasManualPitch()) return reject(error, "Existing pitch controls need replace_controls approval");
        auto& voice = voices.emplace_back(Voice{ member.from, member.to, *target.note });
        voice.note.pitchControlPoints = ownPitchPoints(voice.note);
        if (voice.note.pitchControlPoints.empty())
            return reject(error, "An endpoint has no independent pitched support");
    }
    if (voices.size() < 2) return reject(error, "A glide needs at least two pitched notes");
    double previousEnd = -1.e100;
    for (std::size_t i = 1; i < voices.size(); ++i)
    {
        auto& left = voices[i-1];
        auto& right = voices[i];
        const auto start = std::min(left.end, right.begin);
        const auto end = std::max(left.end, right.begin);
        // Strength changes how far the transition reaches into both voices.
        const auto radius = std::min({ .080 * strength, (start - left.begin) * .40, (right.end - end) * .40 });
        const auto from = start - radius, to = end + radius;
        if (radius < .00001 || from <= previousEnd)
            return reject(error, "Reversed or overlapping glide windows need manual editing");
        previousEnd = to;
        const double a = evaluatePitchCurve(left.note.pitchControlPoints, from - left.begin);
        const double b = evaluatePitchCurve(right.note.pitchControlPoints, to - right.begin);
        const auto splice = [&](Voice& voice, bool outgoing)
        {
            const double lo = outgoing ? from - voice.begin : 0.;
            const double hi = outgoing ? voice.note.durationSeconds : to - voice.begin;
            std::vector<PitchCurveEditPoint> stroke, composed;
            for (int j = 0; j <= 16; ++j)
            {
                const auto local = lo + (hi-lo)*j/16.;
                const auto u = std::clamp((local + voice.begin - from) / (to - from), 0., 1.);
                stroke.push_back({local, float(a + (b-a)*u*u*(3.-2.*u)), PitchCurveShape::linear});
            }
            bool store = true;
            if (!composeNativePitchStroke(voice.note, stroke, composed, store, error, outgoing, !outgoing)) return false;
            voice.note.pitchControlPoints = std::move(composed);
            return true;
        };
        if (!splice(left, true) || !splice(right, false)) return false;
    }
    for (auto& voice : voices)
    {
        auto& curve = plan.curves.emplace_back();
        curve.noteId = voice.note.id;
        curve.kind = ProjectModel::PointCurveEdit::pitch;
        curve.authorPitchSupport = true;
        curve.pitchPoints = std::move(voice.note.pitchControlPoints);
        plan.touched.insert(curve.noteId);
    }
    return true;
}

struct Audition
{
    juce::String trackId;
    double from = 1.e100, to = 0.;
    juce::File dir, before, proposed;
    bool published = false, different = false;

    ~Audition()
    {
        // Delete only our two temporary files on failure, cancellation or staleness.
        if (!published && dir != juce::File{})
        {
            if (before != juce::File{}) before.deleteFile();
            if (proposed != juce::File{}) proposed.deleteFile();
            dir.deleteFile();
        }
    }

    bool range(const Plan& plan, const Targets& targets, double pad, juce::String& error)
    {
        if (!std::isfinite(pad) || pad < 0 || pad > 3) return reject(error, "context_seconds outside 0..3");
        if (plan.engine && plan.selection.empty()) return reject(error, "Select notes on the target track for an engine comparison");
        // Note edits fill touched explicitly. A track preview instead compares
        // every selected note without reporting any rewritten note data.
        const auto include = [&](const juce::String& id)
        {
            const auto& target = targets.at(id);
            const auto* owner = target.owner();
            if (!target.editable() || target.track->isEffectivelyMuted() || target.clip->muted
                || (trackId.isNotEmpty() && trackId != target.track->id))
                return reject(error, "Audition requires one unmuted native track");
            if (!owner || owner->muted || owner->nativeSourcePitchPending || owner->materialSourceAnalysisPending
                || !owner->sourceFile.existsAsFile() || owner->sourceFile.hasFileExtension("ust;ustx;mid;midi;mpd;hjpx;hspx"))
                return reject(error, "Audition requires an available, analysed source recording");
            trackId = target.track->id;
            from = std::min(from, target.start());
            to = std::max(to, target.start() + target.note->durationSeconds);
            return true;
        };
        if (plan.engine)
        {
            for (const auto& id : plan.selection) if (!include(id)) return false;
        }
        else for (const auto& id : plan.touched) if (!include(id)) return false;
        from = std::max(0., from - pad);
        to += pad;
        if (trackId.isEmpty() || to <= from || to-from > 30.)
            return reject(error, "Choose at most 30 seconds including context");
        return true;
    }

    bool render(const ProjectData& data, const Plan& plan, const juce::String& jobId, AudioEngine& settings,
                const std::atomic<bool>& cancel, juce::String& error)
    {
        if (cancel.load()) return reject(error, "Cancelled");
        const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("HachiTuning-" + jobId);
        if (root.exists() || root.createDirectory().failed()) return reject(error, "Cannot create audition directory");
        dir = root;
        before = dir.getChildFile("before.wav");
        proposed = dir.getChildFile("proposed.wav");

        // Copy this lane on the worker; retain its own groups and only complete edges.
        ProjectData stage;
        stage.bpm = data.bpm;
        stage.beatOriginSeconds = data.beatOriginSeconds;
        stage.tempoChanges = data.tempoChanges;
        stage.numerator = data.numerator;
        stage.denominator = data.denominator;
        stage.referencePitchHz = data.referencePitchHz;
        for (const auto& t : data.tracks) if (t.id == trackId) stage.tracks.push_back(t);
        if (stage.tracks.size() != 1) return reject(error, "Missing or ambiguous audition track");
        std::set<juce::String> kept;
        for (const auto& c : stage.tracks.front().clips) for (const auto& n : c.notes) kept.insert(n.id);
        for (const auto& edge : data.nativeConnections)
            if (kept.contains(edge.leftNoteId) && kept.contains(edge.rightNoteId)) stage.nativeConnections.push_back(edge);
        ProjectModel draft;
        draft.resetDocument(std::move(stage));
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 180000.;
        const auto stopped = [&] { return cancel.load() || juce::Time::getMillisecondCounterHiRes() >= deadline; };
        for (bool after : { false, true })
        {
            if (stopped()) return reject(error, "Audition cancelled or timed out");
            if (after && !plan.apply(draft, draft.revisionNumber(), error)) return false;
            auto engine = settings.createExportSession();
            engine->setAuditionTrack(trackId);
            engine->prepareToPlay(512, 48000);
            engine->syncProject(*draft.readSnapshot(), true);
            while (engine->renderProgress())
            {
                if (stopped()) return reject(error, "Audition cancelled or timed out");
                juce::Thread::sleep(20);
            }
            WavExportOptions options;
            options.sampleRate = 48000; options.channels = 2; options.bitDepth = 24;
            if (!engine->exportWav(after ? proposed : before, error, trackId, from, to, options)) return false;
        }
        different = juce::SHA256(before).toHexString() != juce::SHA256(proposed).toHexString();
        return true;
    }
};
}
