#include "NativeAutoMaterialPitchModes.h"
#include "AudioEngine.h"
#include "NativeVirtualRenderPlan.h"
#include "NativeTrimSource.h"
#include "NativeBodyPitchCalibration.h"
#include "NativeDatasetAnnotation.h"
#include "MaterialPronunciationCatalog.h"
#include "OttoMaterialIO.h"
#include "backend/UstExchange.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace hachi
{
namespace
{
using Modes = NativeAutoMaterialPitchModes;
constexpr size_t pointBudget = 4000000;
bool fail(juce::String& error, const juce::String& text) { error = text; return false; }
const TrackData* findTrack(const ProjectData& data, const juce::String& id)
{
    const TrackData* track = nullptr;
    for (const auto& t : data.tracks) if (t.id == id) { if (track) return nullptr; track = &t; }
    return track;
}
struct Located { const NoteData* note = nullptr; const ClipData* owner = nullptr; double origin = 0;
    std::vector<PitchCurveEditPoint> own, absoluteOwn; };
Located locate(const TrackData& track, const juce::String& id)
{
    Located out;
    for (const auto& parent : track.clips) for (const auto& note : parent.notes) if (note.id == id)
    {
        if (out.note) return {};
        out.note = &note; out.origin = parent.startSeconds + note.startSeconds;
        if (parent.parts.empty()) out.owner = &parent;
        else for (const auto& part : parent.parts) if (part.id == note.clipPartId) { if (out.owner) return {}; out.owner = &part; }
    }
    if (out.note)
    {
        out.own = ownPitchPoints(*out.note); out.absoluteOwn = out.own;
        // Do not invert a rounded global corner with (time-origin). Distinct
        // local guards can map to the same absolute double; preserve their
        // original order and let the existing kernel's LAST/right ownership win.
        for (auto& p : out.absoluteOwn) p.timeSeconds += out.origin;
    }
    return out;
}
bool barrier(const NoteData& note)
{
    const auto label = note.label.trim();
    return note.nativeUnpitched || note.pronunciationKind == PronunciationKind::breath || backend::isRestLyric(label)
        || label.equalsIgnoreCase("br") || label == "SP" || label == "AP" || label == "EP" || label == "GS" || label == "cl";
}
bool measured(const Located& n)
{
    return n.note && n.owner && n.note->sourcePitchMeasured && n.note->sourceMidiCenter >= 0
        && !n.owner->materialSourceAnalysisPending && !n.owner->nativeSourcePitchPending
        && n.note->contour.size() >= 2;
}
float ownAt(const Located& note, double absolute)
{
    return note.absoluteOwn.empty() ? note.note->midiNote : evaluatePitchCurve(note.absoluteOwn, absolute);
}
float finalAt(const Located& note, const SharedPitchLines& lines, double absolute)
{
    if (const auto* member = lines.memberFor(note.note->id); member && member->line) return member->line->midiAt(absolute)
        + (member->virtualSinglePitch ? 0.f : float(vibratoCentsAt(*note.note, std::clamp(absolute - note.origin, 0., note.note->durationSeconds)) / 100.));
    return ownAt(note, absolute) + float(vibratoCentsAt(*note.note, std::clamp(absolute - note.origin, 0., note.note->durationSeconds)) / 100.);
}
std::vector<ResolvedConnectionPitchCurve> curves(const ProjectData& data, const TrackData& track)
{
    auto result = resolvedConnectionPitchCurves(track, data.nativeConnections);
    auto virtuals = nativeVirtualPitchCurvesForTrack(track, data.nativeVirtualGroups);
    // Match the render overlay: a shared BASE is not a glide window. Counting
    // it would both fake a successful transition and exempt the entire group
    // from the crucial outside-local-window preservation check.
    std::erase_if(virtuals, [&](const auto& curve) {
        return std::any_of(data.nativeVirtualGroups.begin(), data.nativeVirtualGroups.end(), [&](const auto& group) {
            return group.trackId == track.id && group.sharedPitch && group.pitchCurve.empty() && curve.connectionId == group.id;
        });
    });
    result.insert(result.end(), virtuals.begin(), virtuals.end()); return result;
}
bool inGlide(const std::vector<ResolvedConnectionPitchCurve>& windows, const juce::String& id, double absolute)
{
    for (const auto& c : windows) if (c.active && (c.leftNoteId == id || c.rightNoteId == id
        || std::find(c.affectedNoteIds.begin(), c.affectedNoteIds.end(), id) != c.affectedNoteIds.end())
        && absolute >= c.fromSeconds - 1.e-8 && absolute <= c.toSeconds + 1.e-8) return true;
    return false;
}
// This shadow carries CURRENT TARGET references only, never persisted acoustic
// facts. Real voiced adjacency is copied/interpolated only within existing
// <=30ms voiced intervals. The canonical planner still chooses/validates anchors.
TrackData targetReferenceShadow(const TrackData& track)
{
    auto shadow = track;
    for (auto& parent : shadow.clips) for (auto& note : parent.notes)
    {
        const auto target = ownPitchPoints(note); const auto acoustic = note.contour;
        if (target.empty() || acoustic.empty()) continue;
        std::vector<double> times;
        for (const auto& p : acoustic) times.push_back(p.timeSeconds);
        for (const auto& p : target) if (p.timeSeconds >= acoustic.front().timeSeconds && p.timeSeconds <= acoustic.back().timeSeconds) times.push_back(p.timeSeconds);
        std::sort(times.begin(), times.end()); times.erase(std::unique(times.begin(), times.end()), times.end());
        note.contour.clear();
        for (const auto t : times)
        {
            PitchPoint p; p.timeSeconds = t;
            const auto exact = std::lower_bound(acoustic.begin(), acoustic.end(), t, [](const auto& a, double b) { return a.timeSeconds < b; });
            if (exact != acoustic.end() && std::abs(exact->timeSeconds - t) < 1.e-10) p.voiced = exact->voiced;
            else if (exact != acoustic.begin() && exact != acoustic.end())
            { const auto& a = *std::prev(exact); p.voiced = a.voiced && exact->voiced && exact->timeSeconds - a.timeSeconds <= .030; }
            p.relativeCents = p.withoutVibratoCents = (evaluatePitchCurve(target, t) - note.midiNote) * 100;
            p.hasManualTarget = false; note.contour.push_back(p);
        }
        note.pitchControlPoints.clear(); note.pitchSupportAuthored = false; note.nativePitchHandlesPlaced = false;
        note.nativeIndependentPitch = false; note.vibratoEnabled = false; note.drift = note.modulation = 1;
        // This is a CURRENT TARGET projection, not a natural-source contour.
        // Frozen V1 notes can retain sourceTrend=true under explicit controls;
        // clearing those controls above must not let the normal-app Mod100
        // auto-policy misclassify this shadow and discard the imported window.
        // The real Mod100 caller opts into reliable anchors explicitly.
        note.nativeSourceTrendTranspose = false;
    }
    return shadow;
}
bool importedWindow(const TrackData& track, const juce::String& leftId, const juce::String& rightId,
                    double from, double to, std::vector<PitchCurveEditPoint>& result, juce::String& error)
{
    const auto frozenLeft = locate(track, leftId), frozenRight = locate(track, rightId);
    if (!frozenLeft.note || !frozenRight.note || frozenLeft.note->pitchControlPoints.empty() || frozenRight.note->pitchControlPoints.empty())
        return fail(error, "Missing original frozen host trajectory at an imported-target connection");
    // Source replacement/analysis is a different input state. Do NOT send it
    // through the UTAU host projector again: prepare's explicit controls are the
    // original, already VBR-complete authority and must be read verbatim.
    std::vector<AudioEngine::ProjectedNotePitch> projected;
    for (const auto* frozen : {&frozenLeft, &frozenRight})
    {
        AudioEngine::ProjectedNotePitch p; p.noteId = frozen->note->id; p.absoluteStartSeconds = frozen->origin;
        p.durationSeconds = frozen->note->durationSeconds; p.midiNote = frozen->note->midiNote;
        p.supportStartSeconds = frozen->origin + std::min(0., frozen->own.front().timeSeconds);
        p.supportEndSeconds = frozen->origin + std::max(p.durationSeconds, frozen->own.back().timeSeconds);
        for (const auto& point : frozen->own) p.sampledLocalCents.push_back({point.timeSeconds, 0}); // times only
        projected.push_back(std::move(p));
    }
    const auto left = projected.begin(), right = std::next(projected.begin());
    const auto pitch = [&](const AudioEngine::ProjectedNotePitch& p, double t) {
        const auto& frozen = p.noteId == leftId ? frozenLeft.own : frozenRight.own;
        auto local = t - p.absoluteStartSeconds;
        // Adding a large origin can collapse local nextafter guards. Preserve
        // the kernel's right-continuous tie at the exact absolute corner by
        // using the LAST original local coordinate that maps to that timestamp.
        for (const auto& point : frozen) if (p.absoluteStartSeconds + point.timeSeconds == t) local = point.timeSeconds;
        return evaluatePitchCurve(frozen, local);
    };
    // These are ORIGINAL host-declared target supports, never the replacement
    // recording's added C/preutterance range. Score bodies are half-open; the
    // right note owns its start, so a shared endpoint is not a two-target clash.
    const auto overlapFrom = std::max({from, left->supportStartSeconds, right->supportStartSeconds});
    const auto overlapTo = std::min({to, left->supportEndSeconds, right->supportEndSeconds});
    if (overlapTo >= overlapFrom - 1.e-9)
    {
        const int checks = std::max(1, int(std::ceil(std::max(0., overlapTo - overlapFrom) / .001)));
        for (int i = 0; i <= checks; ++i)
        {
            const auto t = overlapFrom + std::max(0., overlapTo - overlapFrom) * i / checks;
            const bool leftOwns = t >= left->absoluteStartSeconds && t < left->absoluteStartSeconds + left->durationSeconds;
            const bool rightOwns = t >= right->absoluteStartSeconds && t < right->absoluteStartSeconds + right->durationSeconds;
            if (leftOwns != rightOwns) continue; // one unambiguous original nominal owner
            const auto l = pitch(*left, t), r = pitch(*right, t);
            if (std::abs(l - r) * 100 > .05f)
                return fail(error, "Imported host target conflict: " + leftId + " vs " + rightId + " at " + juce::String(t, 12)
                    + "s, MIDI=" + juce::String(l, 9) + "/" + juce::String(r, 9) + "; no averaging or replacement glide applied");
        }
    }
    std::vector<double> times {from, to}; const int steps = std::max(1, int(std::ceil((to - from) / .005)));
    for (int i = 0; i <= steps; ++i) times.push_back(from + (to - from) * i / steps);
    for (const auto* host : {&*left, &*right}) for (const auto& p : host->sampledLocalCents)
    { const auto t = host->absoluteStartSeconds + p.timeSeconds; if (t > from && t < to) times.push_back(t); }
    const auto addEvent = [&](double edge) {
        if (edge < from || edge > to) return;
        times.push_back(edge);
        const auto before = std::nextafter(edge, -std::numeric_limits<double>::infinity());
        const auto after = std::nextafter(edge, std::numeric_limits<double>::infinity());
        if (before >= from) times.push_back(before);
        if (after <= to) times.push_back(after);
    };
    for (const auto* frozen : {&frozenLeft, &frozenRight}) for (size_t i = 1; i < frozen->own.size(); ++i)
        if (frozen->own[i].timeSeconds - frozen->own[i - 1].timeSeconds <= 1.e-9
            && frozen->own[i].targetMidi != frozen->own[i - 1].targetMidi)
        {
            const auto edge = frozen->origin + frozen->own[i - 1].timeSeconds;
            // An endpoint can itself be a directed step. Its INWARD limit
            // still belongs to the original trajectory; excluding edge==to
            // would turn the preceding 3/5ms segment into an invented ramp.
            addEvent(edge);
        }
    if (right->absoluteStartSeconds > from && right->absoluteStartSeconds < to) times.push_back(right->absoluteStartSeconds);
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    // Same one-sided ownership guard used by the host projection: preserve an
    // original step if the source score actually has one, rather than creating
    // a new 5ms ramp into the next note. This is not a smoothing algorithm.
    const auto seam = right->absoluteStartSeconds;
    if (seam >= from && seam <= to && std::abs(pitch(*left, seam) - pitch(*right, seam)) > 1.e-7f) addEvent(seam);
    std::sort(times.begin(), times.end()); times.erase(std::unique(times.begin(), times.end()), times.end());
    result.clear();
    for (const auto t : times)
    {
        const auto& owner = t < right->absoluteStartSeconds ? *left : *right;
        result.push_back({t, pitch(owner, t), PitchCurveShape::linear});
    }
    return true;
}
bool composeSameSourceGlide(ProjectModel& staged, const juce::String& trackId, const juce::String& leftId,
                            const juce::String& rightId, double duration, bool followImported, double amplitude,
                            Modes::CurveProof& proof, juce::String& error,juce::StringArray* diagnostics=nullptr)
{
    const auto current = staged.snapshot(); const auto* track = findTrack(current, trackId);
    if (!track) return fail(error, "Missing same-source glide track");
    auto planning = current; planning.nativeConnections.clear(); planning.nativeVirtualGroups.clear();
    const auto left=locate(*track,leftId),right=locate(*track,rightId);
    if(!left.note||!right.note)return fail(error,"Same-source pitch planning lost an ordinary endpoint");
    // The portamento planner is pitch-only. A typed VC is a real carrier, not
    // a third independent note-pitch target. Keep all ordinary voices in this
    // shadow so a genuinely overlapping third voice is STILL a hard refusal.
    double approvedDuration=duration;juce::String limitingCarrier;
    for(const auto& parent:track->clips)for(const auto& note:parent.notes)if(note.pronunciationKind==PronunciationKind::transition)
    {
        NativeVirtualMember carrier;juce::String why;
        if(!resolveNativeVirtualMember(*track,note.id,carrier,why))return fail(error,"Cannot prove adjacent typed VC support: "+why);
        const auto leftEnd=left.origin+left.note->durationSeconds;
        if(carrier.from>right.origin+1.e-8&&carrier.from<right.origin+right.note->durationSeconds-1.e-8)
        {const auto cap=2*std::max(0.,carrier.from-right.origin);if(cap<approvedDuration){approvedDuration=cap;limitingCarrier=note.id+" ("+note.label+") from="+juce::String(carrier.from,12);}}
        if(carrier.to<leftEnd-1.e-8&&carrier.to>left.origin+1.e-8)
        {const auto cap=2*std::max(0.,leftEnd-carrier.to);if(cap<approvedDuration){approvedDuration=cap;limitingCarrier=note.id+" ("+note.label+") to="+juce::String(carrier.to,12);}}
    }
    if(approvedDuration<.002)return fail(error,"No optional >=2ms pitch window remains beside typed VC carrier "+limitingCarrier);
    for(auto& t:planning.tracks)if(t.id==trackId)for(auto& parent:t.clips)
        std::erase_if(parent.notes,[](const auto& n){return n.pronunciationKind==PronunciationKind::transition;});
    ProjectModel planner; planner.resetDocument(std::move(planning));
    (void)planner.setNotesPortamento({leftId, rightId}, true, error, approvedDuration);
    if (error.isNotEmpty()) return false;
    const auto planned = planner.snapshot(); const auto* planningTrack = findTrack(planned, trackId);
    if (!planningTrack) return fail(error, "Same-source planning track disappeared");
    const auto plannedCurves = resolvedConnectionPitchCurves(*planningTrack, planned.nativeConnections);
    const auto found = std::find_if(plannedCurves.begin(), plannedCurves.end(), [&](const auto& c) {
        return c.active && c.leftNoteId == leftId && c.rightNoteId == rightId && c.points.size() >= 2;
    });
    if (found == plannedCurves.end()) return fail(error, "Existing same-source portamento planner produced no active curve");
    if(diagnostics&&approvedDuration<duration-1.e-9)diagnostics->add("Rebudgeted OPTIONAL same-source pitch window "+leftId+" ("+left.note->label+") -> "+rightId+" ("+right.note->label+") to ["
        +juce::String(found->fromSeconds,12)+", "+juce::String(found->toSeconds,12)+"] before typed carrier "+limitingCarrier+"; real VC audio/score/route unchanged");
    if (followImported)
    {
        proof.id = "same-source/" + leftId + "/" + rightId; proof.leftNoteId = leftId; proof.rightNoteId = rightId;
        proof.fromSeconds = found->fromSeconds; proof.toSeconds = found->toSeconds; proof.active = true;
        return importedWindow(*track, leftId, rightId, found->fromSeconds, found->toSeconds, proof.points, error);
    }
    auto generated=found->points;
    const auto range=nativeVirtualPitchCurveRange(generated);
    if(!std::isfinite(range.first)||!std::isfinite(range.second)||range.first<0||range.second>127||range.second-range.first>7.+1.e-5)
        return fail(error,"Optional same-source glide exceeds the 7 semitone musical limit; original target retained");
    if(amplitude<1)
    {
        std::vector<PitchCurveEditPoint> baseline{{found->fromSeconds,ownAt(left,found->fromSeconds),PitchCurveShape::linear}};
        const auto seam=std::clamp(right.origin,found->fromSeconds,found->toSeconds);
        for(const auto& p:left.absoluteOwn)if(p.timeSeconds>found->fromSeconds&&p.timeSeconds<seam)baseline.push_back(p);
        if(seam>found->fromSeconds&&seam<found->toSeconds)
        {const auto before=std::nextafter(seam,-std::numeric_limits<double>::infinity());if(before>baseline.back().timeSeconds)baseline.push_back({before,ownAt(left,before),PitchCurveShape::linear});baseline.push_back({seam,ownAt(right,seam),PitchCurveShape::linear});}
        for(const auto& p:right.absoluteOwn)if(p.timeSeconds>seam&&p.timeSeconds<found->toSeconds)baseline.push_back(p);
        baseline.push_back({found->toSeconds,ownAt(right,found->toSeconds),PitchCurveShape::linear});
        if(!blendNativeVirtualAutomaticPitch(found->points,baseline,amplitude,generated,error))return false;
    }
    for (const auto& id : {leftId, rightId})
    {
        const auto live = locate(*track, id); if (!live.note || live.own.size() < 2) return fail(error, "Same-source glide lacks complete current target baseline");
        auto author = *live.note; author.pitchControlPoints.clear();
        // Canonicalise only redundant sub-nanosecond TARGET knots. Acoustic
        // contour tuples are never removed. A genuine pitch discontinuity is
        // refused rather than flattened to make the cubic crop pass.
        for (const auto& p : live.own)
        {
            if (!author.pitchControlPoints.empty() && p.timeSeconds - author.pitchControlPoints.back().timeSeconds <= 1.e-9)
            {
                if (std::abs(p.targetMidi - author.pitchControlPoints.back().targetMidi) > 1.e-6f)
                    return fail(error, "Sub-nanosecond target discontinuity cannot be cropped without changing pitch");
                author.pitchControlPoints.back() = p;
            }
            else author.pitchControlPoints.push_back(p);
        }
        const auto& baseline = author.pitchControlPoints;
        const auto snap = [&](double t) {
            const auto next = std::lower_bound(baseline.begin(), baseline.end(), t, [](const auto& p, double v) { return p.timeSeconds < v; });
            if (next != baseline.end() && std::abs(next->timeSeconds - t) <= 1.e-9) return next->timeSeconds;
            if (next != baseline.begin() && std::abs(std::prev(next)->timeSeconds - t) <= 1.e-9) return std::prev(next)->timeSeconds;
            return t;
        };
        const auto bodyFrom = std::min(0., baseline.front().timeSeconds), bodyTo = std::max(author.durationSeconds, baseline.back().timeSeconds);
        const auto localFrom = snap(std::max(found->fromSeconds - live.origin, bodyFrom));
        const auto localTo = snap(std::min(found->toSeconds - live.origin, bodyTo));
        const auto from = live.origin + localFrom, to = live.origin + localTo;
        if (to - from <= 1.e-8) continue;
        std::vector<PitchCurveEditPoint> local, composed;
        if (!sliceNativePitchCurve(generated, from, to, local)) return fail(error, "Cannot crop the canonical same-source glide");
        for (auto& p : local) p.timeSeconds += from - live.origin;
        // Avoid .45-.4 landing one ULP before the existing .05 knot. Such a
        // microscopic suffix is correctly rejected by the exact cubic kernel.
        local.front().timeSeconds = localFrom; local.back().timeSeconds = localTo;
        // The drawing-stroke API deliberately linearizes its controls and adds
        // 1ms guards. A generated cubic is not a pen stroke: splice exact slices
        // instead, keeping every original outside control and incoming handle.
        if (localFrom > bodyFrom)
        {
            std::vector<PitchCurveEditPoint> prefix;
            if (!sliceNativePitchCurve(baseline, bodyFrom, localFrom, prefix))
                return fail(error, "Cannot retain exact same-source target prefix");
            for (auto p : prefix) { p.timeSeconds += bodyFrom; composed.push_back(p); }
            composed.back().timeSeconds = localFrom;
        }
        if (composed.empty()) composed.push_back(local.front());
        composed.insert(composed.end(), std::next(local.begin()), local.end());
        if (localTo < bodyTo)
        {
            std::vector<PitchCurveEditPoint> suffix;
            if (!sliceNativePitchCurve(baseline, localTo, bodyTo, suffix))
                return fail(error, "Cannot retain exact same-source target suffix");
            for (auto p = std::next(suffix.begin()); p != suffix.end(); ++p)
            { auto point = *p; point.timeSeconds += localTo; composed.push_back(point); }
            composed.back().timeSeconds = bodyTo;
        }
        if (!staged.setNotePitchCurve(id, std::move(composed), true, true)) return fail(error, "Same-source local target edit was refused");
    }
    proof.id = "same-source/" + leftId + "/" + rightId; proof.leftNoteId = leftId; proof.rightNoteId = rightId;
    proof.fromSeconds = found->fromSeconds; proof.toSeconds = found->toSeconds;
    proof.active = true; proof.virtualConnection = false; proof.points = std::move(generated); return true;
}
bool refreshMeasuredDerived(NoteData& note, ClipData& parent, juce::String& error, juce::StringArray* diagnostics = nullptr)
{
    ClipData* owner = parent.parts.empty() ? &parent : nullptr;
    for (auto& part : parent.parts) if (part.id == note.clipPartId)
    { if (owner) return fail(error, "Ambiguous acoustic reference owner: " + note.id); owner = &part; }
    if (!owner) return fail(error, "Missing acoustic reference owner: " + note.id);
    if (!owner->nativeSourcePitch || owner->nativeSourcePitch->empty() || note.sourceMidiCenter < 0) return true;
    auto local = note; const auto offset = parent.parts.empty() ? 0. : owner->startSeconds; local.startSeconds -= offset;
    refreshNativeTrimPitch(local, *owner);
    if (diagnostics) for (size_t i = 0; i < note.contour.size(); ++i) if (note.contour[i].voiced != local.contour[i].voiced)
    {
        const auto source = owner->sourceOffsetSeconds + nativeSourceTimeAt(nativeClipClock(*owner), local.startSeconds + note.contour[i].timeSeconds);
        diagnostics->add("Derived target-knot voicing refreshed from raw reference: note=" + note.id
            + " absolute=" + juce::String(parent.startSeconds + note.startSeconds + note.contour[i].timeSeconds, 17)
            + " source=" + juce::String(source, 17) + " derived/raw=" + juce::String(note.contour[i].voiced ? 1 : 0)
            + "/" + juce::String(local.contour[i].voiced ? 1 : 0) + " manual=" + juce::String(note.contour[i].hasManualTarget ? 1 : 0));
        break;
    }
    // Existing helper changes derived acoustic fields only. Preserve the local
    // target/manual controls, immutable full-file vector, score and real clock.
    note.contour = std::move(local.contour); note.sourceMidiCenter = local.sourceMidiCenter; return true;
}
}

bool Modes::prepare(ProjectData& data, const juce::String& trackId, Mode mode, Report& report, juce::String& error,
    const PrepareOptions& prepareOptions)
{
    error.clear(); report = {};
    if (mode != Mode::importedUtauTarget && mode != Mode::sourceTrendMod100 && mode != Mode::sourceModulation100 && mode != Mode::sourceBodyCenteredTrend) return fail(error, "Unknown pitch preparation mode");
    const auto* source = findTrack(data, trackId);
    if (!source || !trackShowsAllNativeRegions(*source) || source->pitchAlgorithm == PitchAlgorithm::utau || trackIsDiffSinger(*source))
        return fail(error, "Pitch modes require one explicit native score track");
    auto candidate = data; auto* target = &*std::find_if(candidate.tracks.begin(), candidate.tracks.end(), [&](const auto& t) { return t.id == trackId; });
    std::map<juce::String, AudioEngine::ProjectedNotePitch> projected;
    if (mode == Mode::importedUtauTarget || mode == Mode::sourceBodyCenteredTrend)
        for (auto projection : AudioEngine::projectTrackNotePitch(*source, data.nativeConnections))
            if (!projected.emplace(projection.noteId, std::move(projection)).second) return fail(error, "Duplicate imported pitch projection identity");
    Report built; built.followImportedTarget = mode == Mode::importedUtauTarget; size_t used = 0;
    for (auto& parent : target->clips) for (auto& note : parent.notes)
    {
        if (barrier(note) || note.pronunciationKind == PronunciationKind::transition) continue;
        if (!std::isfinite(note.durationSeconds) || note.durationSeconds <= 0 || !std::isfinite(note.midiNote)) return fail(error, "Invalid score pitch geometry");
        ++built.preparedNotes;
        if (mode == Mode::importedUtauTarget)
        {
            const auto found = projected.find(note.id);
            if (found == projected.end() || !found->second.continuousLocalCents) return fail(error, "Missing complete imported host target projection: " + note.id);
            const auto& host = found->second;
            const auto from = host.supportStartSeconds - host.absoluteStartSeconds, to = host.supportEndSeconds - host.absoluteStartSeconds;
            if (!std::isfinite(from) || !std::isfinite(to) || to <= from || to - from > 3600) return fail(error, "Imported target support exceeds pitch freeze limits");
            // The host authority is already a <=5ms packet projection. Retain
            // EVERY host/authoring knot, without inserting dense 1ms target-only
            // knots into the later acoustic contour: those are not independent
            // >=1ms stable-voiced observations for the canonical glide planner.
            const auto steps = static_cast<size_t>(std::ceil((to - from) / .005));
            if (steps > pointBudget - used) return fail(error, "Imported pitch freeze point budget exceeded");
            std::vector<double> times {from, to, 0, note.durationSeconds};
            for (size_t i = 0; i <= steps; ++i) times.push_back(from + (to - from) * i / std::max(size_t(1), steps));
            for (const auto& p : host.sampledLocalCents) times.push_back(p.timeSeconds);
            for (const auto& p : note.pitchControlPoints) if (p.timeSeconds >= from && p.timeSeconds <= to) times.push_back(p.timeSeconds);
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end()), times.end());
            if (times.size() > pointBudget - used) return fail(error, "Imported pitch freeze point budget exceeded");
            FrozenTarget frozen; frozen.noteId = note.id; frozen.absoluteStartSeconds = parent.startSeconds + note.startSeconds;
            frozen.durationSeconds = note.durationSeconds; frozen.midiNote = note.midiNote;
            for (const auto t : times)
            {
                const auto midi = note.midiNote + host.continuousLocalCents(t) / 100.f;
                if (!std::isfinite(midi) || midi < 0 || midi > 127) return fail(error, "Imported target exceeds finite MIDI range");
                frozen.points.push_back({t, midi, PitchCurveShape::linear});
            }
            for (size_t i = 1; i < frozen.points.size(); ++i)
            {
                const auto t = (frozen.points[i - 1].timeSeconds + frozen.points[i].timeSeconds) * .5;
                if (!(t > frozen.points[i - 1].timeSeconds && t < frozen.points[i].timeSeconds)) continue; // no representable interior between adjacent guards
                const auto expected = note.midiNote + host.continuousLocalCents(t) / 100.f;
                built.maximumFrozenErrorCents = std::max(built.maximumFrozenErrorCents, double(std::abs(evaluatePitchCurve(frozen.points, t) - expected) * 100));
            }
            used += frozen.points.size(); note.pitchControlPoints = frozen.points;
            note.nativePitchHandlesPlaced = true; note.pitchSupportAuthored = true; note.nativeIndependentPitch = false;
            note.materialTargetPitchLocked = true; note.nativeSourceTrendTranspose = false;
            // This mode requests the complete imported pitch, not deviations
            // around nominal MIDI. The final render/display expression limiter
            // must not neutralize that explicitly chosen authored trajectory.
            note.pitchUserAuthored = true;
            built.frozenTargets.push_back(std::move(frozen)); ++built.frozenNotes;
        }
        else
        {
            // Character-preserving mode keeps the imported author bend as the
            // residual baseline: the limiter then trims only the expression the
            // chosen recording adds on top of it. Other modes deliberately drop
            // the imported bend, so they must not claim one.
            // The author bend is captured at IMPORT (applyUstPitchBend), which is
            // the only moment it certainly exists; preparation clears the editable
            // curve. Modes that deliberately drop the imported bend must not claim
            // one, so they clear the baseline.
            if (mode != Mode::sourceBodyCenteredTrend) note.nativeAuthorPitchBaseline.clear();
            note.pitchControlPoints.clear(); note.pitchSupportAuthored = false; note.nativePitchHandlesPlaced = false; note.nativeIndependentPitch = false;
            if (note.sourcePitchMeasured)
            {
                for (auto& p : note.contour) { p.hasManualTarget = false; p.manualTargetCents = 0; }
                if (mode != Mode::sourceBodyCenteredTrend && !refreshMeasuredDerived(note, parent, error)) return false;
                if (mode != Mode::sourceBodyCenteredTrend) built.warnings.addIfNotAlreadyThere("Mod100 derived contour refreshed from immutable full-file source pitch; legacy target-only knots are not raw facts");
                ++built.measuredContoursRetained;
            }
            else note.contour.clear(); // protocol target is not measured source F0
            note.nativeSourceTrendTranspose = true; note.materialTargetPitchLocked = true;
            note.utauModulationPercent = 100; // documentation/export only; native authority is the two factors below
        }
        // Drift and modulation are independent existing target controls. Full
        // source-trend mode deliberately keeps both; residual modulation100
        // must not transpose an unrelated recording portamento onto this score.
        // Drift and modulation are independent existing target controls. MLD5's
        // pitch cache keeps BOTH at 1 when nothing was edited (the identity is
        // algebraic, not a special case), which preserves the recording's own
        // slow shape. Only an explicit request flattens the slow band.
        note.drift = mode == Mode::sourceModulation100 && prepareOptions.flattenSlowDrift ? 0.f : 1.f;
        if (mode == Mode::sourceModulation100) built.appliedSlowDrift = note.drift;
        note.modulation = 1; note.vibratoEnabled = false; note.utauAutoPitchTransition = false;
        // Residual-slope limiting. In residual mode drift is zero, so the audible
        // deviation IS the measured residual; scaling that note's modulation by
        // (limit / measured residual slope) bounds how fast the pitch may move.
        // Source F0, UV, centres and the clock are untouched; only the existing
        // modulation factor changes, so the artist can still edit it.
        if (mode == Mode::sourceModulation100 && prepareOptions.modulationSlopeLimitSemitonesPerSecond > 0
            && note.sourcePitchMeasured && note.contour.size() >= 2)
        {
            double measured = 0;
            for (std::size_t k = 1; k < note.contour.size(); ++k)
            {
                const auto& a = note.contour[k - 1];
                const auto& b = note.contour[k];
                if (!a.voiced || !b.voiced) continue;
                const auto dt = b.timeSeconds - a.timeSeconds;
                if (!(dt >= .005)) continue; // near-duplicate anchors are not motion
                // Residual = full deviation minus its own slow baseline.
                const auto residualA = double(a.relativeCents) - double(a.withoutVibratoCents);
                const auto residualB = double(b.relativeCents) - double(b.withoutVibratoCents);
                measured = std::max(measured, std::abs(residualB - residualA) / 100. / dt);
            }
            if (measured > prepareOptions.modulationSlopeLimitSemitonesPerSecond + 1.e-9)
            {
                const auto ratio = prepareOptions.modulationSlopeLimitSemitonesPerSecond / measured;
                note.modulation = float(std::clamp(ratio, prepareOptions.minimumModulation, 1.));
                ++built.slopeLimitedNotes;
                built.maximumMeasuredResidualSlope = std::max(built.maximumMeasuredResidualSlope, measured);
                built.minimumAppliedModulation = std::min(built.minimumAppliedModulation, double(note.modulation));
            }
        }
        if (mode == Mode::sourceBodyCenteredTrend)
        {
            const ClipData* owner = parent.parts.empty() ? &parent : nullptr;
            for (const auto& part : parent.parts) if (part.id == note.clipPartId)
            { if (owner) return fail(error, "Ambiguous body calibration source owner: " + note.id); owner = &part; }
            BodyCalibration calibration; calibration.noteId = note.id;
            if (!owner) calibration.issue = "No bound source owner; calibration deferred";
            else
            {
                const auto localStart = note.startSeconds - (parent.parts.empty() ? 0. : owner->startSeconds);
                const auto policy = nativeBodyPitch::measure(note, *owner, localStart);
                calibration.calibrated = policy.calibrated; calibration.issue = policy.issue;
                calibration.correctionCents = policy.correctionCents; calibration.reliableVSeconds = policy.reliableSeconds;
                calibration.sourceBodyCenterMidi = policy.centre;
                if (note.sourcePitchMeasured && owner->nativeSourcePitchComplete && !owner->nativeSourcePitchPending
                    && !owner->materialSourceAnalysisPending)
                {
                    std::vector<PitchCurveEditPoint> target;
                    if (!nativeBodyPitch::projected(note, *owner, localStart, target, error)) return false;
                    if (target.size() > pointBudget - used) return fail(error, "Body-centred target point budget exceeded");
                    used += target.size();
                    for (auto& p : target)
                    {
                        const auto original = p.targetMidi;
                        p.targetMidi = float(double(original) + policy.correctionCents / 100.);
                        calibration.maximumTrendErrorCents = std::max(calibration.maximumTrendErrorCents,
                            std::abs((double(p.targetMidi) - original) * 100 - policy.correctionCents));
                    }
                    if (!target.empty())
                    { note.pitchControlPoints = std::move(target); note.nativePitchHandlesPlaced = note.pitchSupportAuthored = true; }
                }
            }
            if (calibration.calibrated) ++built.calibratedBodyNotes; else ++built.unavailableBodyNotes;
            if (calibration.issue.isNotEmpty()) built.warnings.add(note.id + ": " + calibration.issue);
            built.maximumTrendPreservationErrorCents = std::max(built.maximumTrendPreservationErrorCents, calibration.maximumTrendErrorCents);
            built.bodyCalibrations.push_back(std::move(calibration));
        }
    }
    if (built.maximumFrozenErrorCents > .02) return fail(error, "Complete host pitch freeze exceeded 0.02 cent error");
    data = std::move(candidate); report = std::move(built); return true;
}

bool Modes::connect(ProjectData& data, const juce::String& trackId, const ConnectionOptions& options, Report& report, juce::String& error)
{
    error.clear(); report = {};
    const auto* input = findTrack(data, trackId);
    if (!input || !trackShowsAllNativeRegions(*input) || input->pitchAlgorithm == PitchAlgorithm::utau)
        return fail(error, "Glide preparation requires one native physical track");
    if (!std::isfinite(options.glideSeconds) || options.glideSeconds < .002 || options.glideSeconds > 30
        || !std::isfinite(options.maximumScoreGapSeconds) || options.maximumScoreGapSeconds < 0 || options.maximumScoreGapSeconds > .080
        || !std::isfinite(options.glideAmplitude) || options.glideAmplitude < 0 || options.glideAmplitude > 1)
        return fail(error, "Invalid local glide window policy");
    auto stagedInput = data;
    if (options.followImportedTarget) for (auto& t : stagedInput.tracks) if (t.id == trackId)
        for (auto& parent : t.clips) for (auto& note : parent.notes)
            if (!barrier(note) && note.pronunciationKind != PronunciationKind::transition)
            {
                if (note.pitchControlPoints.empty() || note.vibratoEnabled) return fail(error, "Follow-imported mode requires the frozen complete host target");
                // Keep per-note host ownership; do not interleave another note's
                // negative PB support into this note's unchanged nominal body.
                note.nativeIndependentPitch = true;
            }
    ProjectModel staged; staged.resetDocument(std::move(stagedInput)); Report built; built.followImportedTarget = options.followImportedTarget;
    if(!options.followImportedTarget)built.maximumNewGlideSeconds=options.glideSeconds;
    // VC audio is retained verbatim. Do NOT author a nominal-MIDI ramp over its
    // full duration: source onset/duration is not a musical glide window and
    // nearest-onset lookup can select the wrong ordinary neighbour. The planner
    // below derives a bounded ordinary->ordinary target and applies it to every
    // route member through the same canonical render line.
    std::vector<Located> ordered;
    for (const auto& parent : input->clips) for (const auto& note : parent.notes)
        if (note.pronunciationKind != PronunciationKind::transition)
        {
            auto n = locate(*input, note.id);
            if (n.note && !barrier(note) && !n.own.empty())
                built.frozenTargets.push_back({note.id, n.origin, note.durationSeconds, note.midiNote, n.own});
            ordered.push_back(std::move(n));
        }
    std::stable_sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.origin < b.origin; });
    if (!options.followImportedTarget && options.glideAmplitude == 0)
    {
        built.warnings.add("Automatic glide amplitude is zero; original own/source targets and mandatory routes retained");
        report = std::move(built);
        if (options.requireChangingCurve) return fail(error, "Automatic glide amplitude is zero; no changing curve requested (disable requireChangingCurve for a no-op)");
        return true;
    }
    for (size_t i = 1; i < ordered.size(); ++i)
    {
        const auto& left = ordered[i - 1]; const auto& right = ordered[i];
        if (!left.note || !right.note || barrier(*left.note) || barrier(*right.note) || !measured(left) || !measured(right)) continue;
        // Explicit score release intent ends a phrase AFTER this vowel. It is
        // not a guessed source transition and does not suppress its incoming glide.
        const auto release=juce::StringArray::fromTokens(left.note->label.trim()," ","\"");
        if(release.size()==2&&release[1]=="R")continue;
        const auto gap = right.origin - (left.origin + left.note->durationSeconds);
        if (gap < -1.e-8 || gap > options.maximumScoreGapSeconds) continue;
        ++built.attemptedPairs; juce::String why; auto current = staged.snapshot();
        const auto* currentTrack = findTrack(current, trackId); NativeVirtualMember physicalLeft, physicalRight;
        const bool sameSource = currentTrack && resolveNativeVirtualMember(*currentTrack, left.note->id, physicalLeft, why)
            && resolveNativeVirtualMember(*currentTrack, right.note->id, physicalRight, why)
            && nativeVirtualMembersSourceContinuous(physicalLeft, physicalRight);
        why.clear();
        if (sameSource)
        {
            CurveProof local;
            if (composeSameSourceGlide(staged, trackId, left.note->id, right.note->id, options.glideSeconds, options.followImportedTarget, options.glideAmplitude, local, why,&built.warnings))
            { ++built.sameSourcePairs; built.curves.push_back(std::move(local)); }
            else
            {
                staged.resetDocument(current);
                built.warnings.add("Skipped OPTIONAL same-source pitch glide "+left.note->id+" ("+left.note->label+", "+juce::String(left.origin,12)+") -> "
                    +right.note->id+" ("+right.note->label+", "+juce::String(right.origin,12)+"): "+why+"; original target/audio/mandatory VC routes retained");
            }
            continue;
        }
        const auto group = std::find_if(current.nativeVirtualGroups.begin(), current.nativeVirtualGroups.end(), [&](const auto& g) {
            return g.trackId == trackId && std::find(g.orderedNoteIds.begin(), g.orderedNoteIds.end(), left.note->id) != g.orderedNoteIds.end()
                && std::find(g.orderedNoteIds.begin(), g.orderedNoteIds.end(), right.note->id) != g.orderedNoteIds.end();
        });
        if (group != current.nativeVirtualGroups.end())
        {
            // Mandatory source routes already exist. Do not arm runtime auto
            // pitch as a fallback before an optional local curve is certified.
            // Their IDs, typed members, routing flags and author controls stay.
            ++built.virtualPairs;
        }
        else
        {
            // A new pure-V relation starts with its unchanged shared target,
            // never an unguarded automatic Hermite if local certification fails.
            (void)staged.setNativeVirtualConnectionForNotes({left.note->id, right.note->id}, true, false, why,
                options.glideSeconds, true, nullptr, true);
            if (why.isEmpty()) ++built.virtualPairs;
        }
        if (why.isNotEmpty()) built.warnings.add(left.note->id + " -> " + right.note->id + ": " + why);
    }
    // sharedPitch groups (including real VC/e_g routes) need actual LOCAL curves;
    // automaticPitch=true alone otherwise selects their unchanged shared base.
    const auto connected = staged.snapshot(); const auto* track = findTrack(connected, trackId);
    if (!track) return fail(error, "Connected target track disappeared");
    const auto shadow = targetReferenceShadow(*track);
    for (const auto& saved : connected.nativeVirtualGroups) if (saved.trackId == trackId && saved.enabled)
    {
        if (!saved.pitchCurve.empty() || !saved.hopPitchCurves.empty())
        { built.warnings.add("Retained existing explicit local virtual controls: " + saved.id); continue; }
        NativeVirtualConnectionPlan geometry; juce::String why;
        if (!resolveNativeVirtualGroup(*track, saved, geometry, why)) { built.warnings.add(saved.id + ": " + why); continue; }
        auto automatic = saved; automatic.automaticPitch = true; automatic.sharedPitch = false;automatic.pitchDurationSeconds=options.glideSeconds;
        const auto planned = planNativeVirtualPitch(shadow, automatic, geometry,
            -std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), !options.followImportedTarget,
            options.followImportedTarget ? nullptr : &nativeVirtualDefaultAutomaticBodyPolicy(),
            options.followImportedTarget ? 1.0 : options.glideAmplitude);
        const auto applyCurve = [&](const NativeVirtualPitchPlan& curve) {
            if (!curve.active || curve.points.size() < 2) return;
            juce::String issue; auto points = curve.points;
            if (options.followImportedTarget && (curve.noteIds.size() < 2 || !importedWindow(*track,
                curve.noteIds.front(), curve.noteIds.back(), curve.points.front().timeSeconds, curve.points.back().timeSeconds, points, issue)))
            { built.warnings.add("Skipped OPTIONAL imported-target virtual pitch window "+curve.groupId+": "+issue+"; original PB/VBR and mandatory source route retained"); return; }
            (void)staged.setNativeVirtualPitchCurve(curve.groupId, points, issue);
            if (issue.isNotEmpty())
            { built.warnings.add("Skipped OPTIONAL virtual pitch control "+curve.groupId+": "+issue+"; original target/audio/route retained"); }
            else if(!options.followImportedTarget)built.boundedAutomaticCurveIds.push_back(curve.groupId);
        };
        if (planned.segments.empty()) applyCurve(planned); else for (const auto& segment : planned.segments) applyCurve(segment);
        if (planned.issue.isNotEmpty()) built.warnings.add(saved.id + ": " + planned.issue);
    }
    auto candidate = staged.snapshot(); Report proof;
    // setNotePitchCurve unions target-only knots into derived contours. Their
    // interpolated voiced flags need not equal a near-exact raw-reference knot;
    // refresh those derived fields after all edits, without touching targets.
    if (!options.followImportedTarget) for (auto& t : candidate.tracks) if (t.id == trackId)
        for (auto& parent : t.clips) for (auto& note : parent.notes)
            if (note.sourcePitchMeasured && !barrier(note) && note.pronunciationKind != PronunciationKind::transition)
                if (!refreshMeasuredDerived(note, parent, error, &built.warnings)) return false;
    if (!inspect(candidate, trackId, proof, error, &built)) return false;
    built.curves = std::move(proof.curves); built.activeCurves = proof.activeCurves; built.changingCurves = proof.changingCurves;
    built.sameSourceCurves = proof.sameSourceCurves; built.virtualCurves = proof.virtualCurves;
    built.warnings.addArray(proof.warnings);
    if (options.requireChangingCurve && built.changingCurves == 0)
    { report = std::move(built); return fail(error, "No actual varying resolved glide curve; source/voicing/geometry may be unsupported"); }
    data = std::move(candidate); report = std::move(built); return true;
}

bool Modes::connect(ProjectModel& model, const juce::String& trackId, const ConnectionOptions& options, Report& report, juce::String& error)
{
    const auto revision = model.revisionNumber(); auto candidate = model.snapshot();
    if (model.revisionNumber() != revision) return fail(error, "Producer model changed before pitch connection staging");
    if (!connect(candidate, trackId, options, report, error)) return false;
    if (model.revisionNumber() != revision) return fail(error, "Producer model changed during pitch connection staging");
    if (!options.followImportedTarget && options.glideAmplitude == 0) return true; // exact no-op: no revision/undo
    model.replace(std::move(candidate)); return true;
}

bool Modes::inspect(const ProjectData& data, const juce::String& trackId, Report& report, juce::String& error, const Report* localCompositionProof)
{
    error.clear(); report = {}; const auto* track = findTrack(data, trackId);
    if (!track) return fail(error, "Missing unique pitch inspection track");
    ProjectData renderProjection; std::vector<NativeVirtualRenderGroup> renderGroups;
    if (!prepareNativeVirtualRender(data, renderProjection, renderGroups, error)) return false;
    const auto lines = overlayNativeVirtualSingleLine(*track, sharedPitchLines(*track, data.nativeConnections), data.nativeVirtualGroups);
    Report built; built.followImportedTarget = localCompositionProof && localCompositionProof->followImportedTarget; auto allCurves = curves(data, *track);
    std::map<juce::String, std::vector<PitchCurveEditPoint>> absoluteReferences;
    if (localCompositionProof) for (const auto& reference : localCompositionProof->frozenTargets)
    { auto points = reference.points; for (auto& p : points) p.timeSeconds += reference.absoluteStartSeconds;
      absoluteReferences.emplace(reference.noteId, std::move(points)); }
    if (localCompositionProof) for (const auto& p : localCompositionProof->curves)
        if (!p.virtualConnection && p.points.size() >= 2 && std::none_of(allCurves.begin(), allCurves.end(), [&](const auto& c) { return c.connectionId == p.id; }))
        {
            ResolvedConnectionPitchCurve c; c.connectionId = p.id; c.leftNoteId = p.leftNoteId; c.rightNoteId = p.rightNoteId;
            c.active = p.active; c.points = p.points; c.fromSeconds = p.fromSeconds; c.toSeconds = p.toSeconds; allCurves.push_back(std::move(c));
        }
    for (const auto& curve : allCurves)
    {
        CurveProof proof; proof.id = curve.connectionId; proof.leftNoteId = curve.leftNoteId; proof.rightNoteId = curve.rightNoteId;
        proof.active = curve.active; proof.issue = curve.issue; proof.fromSeconds = curve.fromSeconds; proof.toSeconds = curve.toSeconds; proof.points = curve.points;
        proof.virtualConnection = std::any_of(data.nativeVirtualGroups.begin(), data.nativeVirtualGroups.end(), [&](const auto& group) {
            return group.trackId == trackId && (curve.connectionId == group.id || curve.connectionId.startsWith(group.id + "/"));
        });
        const auto left = locate(*track, curve.leftNoteId), right = locate(*track, curve.rightNoteId);
        if (curve.active && left.note && right.note && curve.toSeconds > curve.fromSeconds && curve.points.size() >= 2)
        {
            double low = std::numeric_limits<double>::infinity(), high = -low;
            const auto steps = std::clamp(int(std::ceil((curve.toSeconds - curve.fromSeconds) / .001)), 2, 100000);
            for (int i = 0; i <= steps; ++i)
            {
                const auto t = curve.fromSeconds + (curve.toSeconds - curve.fromSeconds) * i / steps;
                const auto& owner = t < right.origin ? left : right;
                const auto pitch = finalAt(owner, lines, t); auto base = ownAt(owner, t);
                if (const auto reference = absoluteReferences.find(owner.note->id); reference != absoluteReferences.end() && !reference->second.empty())
                    base = evaluatePitchCurve(reference->second, t);
                if (!std::isfinite(pitch)) return fail(error, "Nonfinite final resolved glide sample");
                low = std::min(low, double(pitch)); high = std::max(high, double(pitch));
                proof.maximumOverlayDeltaCents = std::max(proof.maximumOverlayDeltaCents, double(std::abs(pitch - base) * 100)); ++proof.sampledPoints;
            }
            proof.pitchRangeCents = (high - low) * 100; ++built.activeCurves;
            if (proof.virtualConnection) ++built.virtualCurves; else ++built.sameSourceCurves;
            if (proof.pitchRangeCents > .01 && proof.sampledPoints >= 3) ++built.changingCurves;
        }
        else if (curve.active) { proof.active = false; proof.issue = "Active flag has no resolved endpoint/sample support"; }
        built.curves.push_back(std::move(proof));
    }
    for (const auto& group : data.nativeVirtualGroups) if (group.trackId == trackId && group.enabled)
    {
        NativeVirtualConnectionPlan geometry; juce::String issue;
        if (!resolveNativeVirtualGroup(*track, group, geometry, issue)) built.warnings.add(group.id + ": " + issue);
        else
        {
            for (const auto& source : geometry.members)
            {
                const auto n = locate(*track, source.noteId); const auto* member = lines.memberFor(source.noteId);
                if (n.note && !n.note->nativeUnpitched && n.note->pronunciationKind != PronunciationKind::transition
                    && (!member || !member->line || !member->virtualSinglePitch))
                    return fail(error, "Final single-target sampler refused this virtual group (invalid corners or point/work budget): " + group.id);
            }
            const auto p = planNativeVirtualPitch(*track, group, geometry); if (!p.active || p.conflictingWindows) built.warnings.add(group.id + ": " + p.issue);
        }
    }
    report = std::move(built); return true;
}

bool Modes::verify(const ProjectData& data, const juce::String& trackId, Mode mode, const Report& preparation, Report& report, juce::String& error)
{
    Report built; if (!inspect(data, trackId, built, error, &preparation)) return false;
    const auto* track = findTrack(data, trackId); auto windows = curves(data, *track);
    for (const auto& p : preparation.curves) if (mode != Mode::sourceBodyCenteredTrend && !p.virtualConnection && p.active && p.points.size() >= 2)
    { ResolvedConnectionPitchCurve c; c.active = true; c.leftNoteId = p.leftNoteId; c.rightNoteId = p.rightNoteId;
      c.fromSeconds = p.fromSeconds; c.toSeconds = p.toSeconds; windows.push_back(std::move(c)); }
    if (mode == Mode::sourceBodyCenteredTrend)
    {
        // Same-source compositions live in the saved note PCs, not a graph
        // edge. Re-derive their maximum legal seam budget on cold reads instead
        // of trusting report-only exemptions. No source expression outside this
        // ordinary 20%/requested half-window can be excused as a glide.
        // Recompute from the caller's policy, never infer the allowed duration
        // from edited controls. Legacy reports without a policy use 100 ms.
        const auto requestedSeconds=preparation.maximumNewGlideSeconds==0.0?.1:preparation.maximumNewGlideSeconds;
        if(!std::isfinite(requestedSeconds)||requestedSeconds<.002||requestedSeconds>30.)
            return fail(error,"Invalid same-source verification window");
        auto rawBaseline = data; Report baselinePolicy; juce::String baselineError;
        if (!prepare(rawBaseline, trackId, mode, baselinePolicy, baselineError)) return fail(error, "Cold source baseline: " + baselineError);
        const auto* baselineTrack = findTrack(rawBaseline, trackId);
        ProjectModel canonical; canonical.resetDocument(rawBaseline);
        std::vector<Located> ordinary;
        for (const auto& parent : track->clips) for (const auto& n : parent.notes)
            if (n.pronunciationKind != PronunciationKind::transition) ordinary.push_back(locate(*track,n.id));
        std::sort(ordinary.begin(),ordinary.end(),[](const auto& a,const auto& b){return a.origin<b.origin;});
        for (size_t i=1;i<ordinary.size();++i)
        {
            const auto& a=ordinary[i-1];const auto& b=ordinary[i];
            if (!a.note || !b.note || barrier(*a.note) || barrier(*b.note)
                || std::abs(a.origin+a.note->durationSeconds-b.origin)>1.e-8) continue;
            NativeVirtualMember left,right;juce::String why;
            if (!resolveNativeVirtualMember(*track,a.note->id,left,why)||!resolveNativeVirtualMember(*track,b.note->id,right,why)
                ||!nativeVirtualMembersSourceContinuous(left,right)) continue;
            // Reuse the actual canonical composer, not a second glide
            // algorithm. A legal time window alone never excuses a bad target.
            CurveProof full; juce::String whyGlide;
            if (!composeSameSourceGlide(canonical,trackId,a.note->id,b.note->id,requestedSeconds,false,1.,full,whyGlide)) continue;
            const auto baseA=locate(*baselineTrack,a.note->id),baseB=locate(*baselineTrack,b.note->id);
            std::vector<double> times {full.fromSeconds,full.toSeconds};
            const auto count=std::max(1,int(std::ceil((full.toSeconds-full.fromSeconds)/.001)));
            for(int k=0;k<=count;++k)times.push_back(full.fromSeconds+(full.toSeconds-full.fromSeconds)*k/count);
            for(const auto* n:{&a,&b,&baseA,&baseB})for(const auto& p:n->absoluteOwn)
                if(p.timeSeconds>=full.fromSeconds&&p.timeSeconds<=full.toSeconds)times.push_back(p.timeSeconds);
            for(const auto& p:full.points)times.push_back(p.timeSeconds);
            double strongest=0,observed=0;
            for(const auto t:times)
            {
                const auto baseline=ownAt(t<b.origin?baseA:baseB,t);
                const auto deviation=double(evaluatePitchCurve(full.points,t))-baseline;
                if(std::abs(deviation)>std::abs(strongest))
                {strongest=deviation;observed=double(ownAt(t<b.origin?a:b,t))-baseline;}
            }
            if(std::abs(strongest)<1.e-6)continue;
            // A saved amplitude is recoverable from the measured target itself;
            // verify the SAME scalar over every corner and dense window sample.
            const auto amplitude=observed/strongest;
            if(amplitude < -1.e-4 || amplitude > 1.0001)
                return fail(error,"Saved centred same-source glide has unsupported amplitude: "+a.note->id);
            for(const auto t:times)
            {
                const auto baseline=ownAt(t<b.origin?baseA:baseB,t);
                const auto expected=baseline+std::clamp(amplitude,0.,1.)*(evaluatePitchCurve(full.points,t)-baseline);
                if(std::abs(ownAt(t<b.origin?a:b,t)-expected)*100>.05)
                    return fail(error,"Saved centred same-source glide differs from independently recomputed bounded policy: "+a.note->id);
            }
            ResolvedConnectionPitchCurve c;c.active=true;c.leftNoteId=a.note->id;c.rightNoteId=b.note->id;
            c.fromSeconds=full.fromSeconds;c.toSeconds=full.toSeconds;windows.push_back(std::move(c));
        }
    }
    const auto lines = overlayNativeVirtualSingleLine(*track, sharedPitchLines(*track, data.nativeConnections), data.nativeVirtualGroups);
    const bool beforeConnection = preparation.curves.empty() && preparation.attemptedPairs == 0
        && (mode != Mode::sourceBodyCenteredTrend || curves(data,*track).empty());
    juce::String worstTarget, firstVoicingMismatch;
    const auto ownership = [&](const Located& n) {
        auto next = std::numeric_limits<double>::infinity();
        for (const auto& parent : track->clips) for (const auto& note : parent.notes)
            if (note.id != n.note->id && note.pronunciationKind != PronunciationKind::transition)
            { const auto origin = parent.startSeconds + note.startSeconds; if (origin > n.origin && origin < next) next = origin; }
        return " currentOrigin=" + juce::String(n.origin, 17) + " currentEnd=" + juce::String(n.origin + n.note->durationSeconds, 17)
            + (std::isfinite(next) ? " rightOrigin=" + juce::String(next, 17) : juce::String());
    };
    if (beforeConnection) built.warnings.add("Pre-connection comparison checks per-note target authority; resolved-render proof is required after connect");
    if (mode == Mode::importedUtauTarget)
    {
        for (const auto& frozen : preparation.frozenTargets)
        {
            const auto note = locate(*track, frozen.noteId); if (!note.note) return fail(error, "Frozen UTAU score identity disappeared");
            auto absoluteFrozen = frozen.points;
            for (auto& p : absoluteFrozen) p.timeSeconds += frozen.absoluteStartSeconds; // retain duplicate absolute corner values/order
            if (note.note->vibratoEnabled || note.note->pitchControlPoints.empty() || !note.note->nativePitchHandlesPlaced)
                return fail(error, "Frozen UTAU target is missing or vibrato would be applied twice");
            std::vector<double> sampleTimes;
            for (size_t i = 0; i < frozen.points.size(); ++i)
            {
                sampleTimes.push_back(frozen.points[i].timeSeconds);
                if (i) sampleTimes.push_back((frozen.points[i - 1].timeSeconds + frozen.points[i].timeSeconds) * .5);
            }
            for (const auto local : sampleTimes)
            {
                // Nominal ownership is half-open. At a common endpoint the
                // right note owns its start, not both original note callbacks.
                if (local < 0 || local >= frozen.durationSeconds) continue;
                const auto t = frozen.absoluteStartSeconds + local;
                if (t >= frozen.absoluteStartSeconds + frozen.durationSeconds) continue;
                if (!preparation.followImportedTarget && inGlide(windows, frozen.noteId, t)) continue;
                // A sample one ULP before the exact seam is not the note's own
                // target: the continuity overlay there already reads the next
                // note's edge value, so comparing it to this note's frozen curve
                // reports a phantom change that cannot be rendered.
                if (t >= frozen.absoluteStartSeconds + frozen.durationSeconds - 1.0e-3) continue;
                const auto expected = evaluatePitchCurve(absoluteFrozen, t);
                const auto actual = beforeConnection ? ownAt(note, t) : finalAt(note, lines, t);
                const auto delta = double(std::abs(actual - expected) * 100);
                if (delta > built.maximumOutsideGlideErrorCents)
                { built.maximumOutsideGlideErrorCents = delta; worstTarget = frozen.noteId + " at " + juce::String(t, 17)
                    + "s expected/actual=" + juce::String(expected, 9) + "/" + juce::String(actual, 9)
                    + ownership(note) + " frozenEnd=" + juce::String(frozen.absoluteStartSeconds + frozen.durationSeconds, 17); }
                ++built.checkedFrozenPoints;
            }
        }
    }
    else
    {
        // A glide window is not an exemption from pitch correctness. In
        // particular, the old ka->ge +8st persisted hop passed every outside-
        // window test while the actual WAV followed that erroneous target.
        for (const auto& c : windows) if (c.active && c.points.size() >= 2
            && std::any_of(data.nativeVirtualGroups.begin(), data.nativeVirtualGroups.end(), [&](const auto& g) {
                return g.trackId == trackId && (c.connectionId == g.id || c.connectionId.startsWith(g.id + "/")); }))
        {
            const auto left = locate(*track, c.leftNoteId), right = locate(*track, c.rightNoteId);
            if (!left.note || !right.note) return fail(error, "Mod100 glide has missing ordinary endpoints: " + c.connectionId);
            if(preparation.maximumNewGlideSeconds>0&&std::find(preparation.boundedAutomaticCurveIds.begin(),preparation.boundedAutomaticCurveIds.end(),c.connectionId)!=preparation.boundedAutomaticCurveIds.end())
            {
                const auto half=preparation.maximumNewGlideSeconds*.5;
                auto earliest=right.origin-std::min(half,left.note->durationSeconds*.20);
                const auto latest=right.origin+std::min(half,right.note->durationSeconds*.20);
                NativeVirtualMember a,b;juce::String why;
                if(resolveNativeVirtualMember(*track,left.note->id,a,why)&&resolveNativeVirtualMember(*track,right.note->id,b,why)
                    &&std::min(a.to,b.to)>std::max(a.from,b.from)+1.e-7)
                    earliest=std::max(earliest,std::max(a.from,b.from));
                if(c.fromSeconds<earliest-1.e-7||c.toSeconds>latest+1.e-7||c.toSeconds-c.fromSeconds>preparation.maximumNewGlideSeconds+1.e-7)
                    return fail(error,"New automatic glide starts too early or exceeds its ordinary musical time budget: "+c.connectionId);
            }
            const auto l = nativeVirtualReliableTargetRange(*left.note), r = nativeVirtualReliableTargetRange(*right.note);
            if (!l || !r) return fail(error, "Mod100 glide lacks measured ordinary current-target body support: " + c.connectionId);
            const auto low = std::min(l->first, r->first), high = std::max(l->second, r->second);
            const auto range = nativeVirtualPitchCurveRange(c.points);
            if (!std::isfinite(range.first) || !std::isfinite(range.second))
                return fail(error, "Mod100 glide has nonfinite cubic geometry: " + c.connectionId);
            const auto excess = std::max({0., double(low) - range.first, range.second - double(high)});
            built.maximumGlideBodyOvershootCents = std::max(built.maximumGlideBodyOvershootCents, excess * 100);
            built.checkedGlidePoints += int(c.points.size());
            built.maximumGlideEndpointErrorCents = std::max({built.maximumGlideEndpointErrorCents,
                double(std::abs(c.points.front().targetMidi - ownAt(left, c.fromSeconds)) * 100),
                double(std::abs(c.points.back().targetMidi - ownAt(right, c.toSeconds)) * 100)});
            if (built.maximumGlideBodyOvershootCents > .05 || built.maximumGlideEndpointErrorCents > .05)
            { report = std::move(built); return fail(error, "Mod100 automatic glide is not supported by current ordinary endpoint targets: "
                + c.connectionId + " bodyOvershootCents=" + juce::String(report.maximumGlideBodyOvershootCents, 9)
                + " endpointErrorCents=" + juce::String(report.maximumGlideEndpointErrorCents, 9)); }
        }
        for (const auto& parent : track->clips)
        {
        // Ownership at an ordinary/ordinary boundary is decided by ordered
        // absolute timestamps, not by this note's pitch policy. Two independent
        // double domains (score origin+duration vs. the clock inversion) can
        // place a terminal sample nanoseconds on either side of a neighbour's
        // origin, and the canonical half-open line then legitimately answers
        // with the neighbour's target. Those instants are covered by the
        // neighbour's own verification; do not treat them as this note's trend.
        // One microsecond is a numerical-attribution band, NOT a pitch
        // tolerance: every representable interior sample is still checked, so a
        // forged or flattened curve cannot hide inside it.
        std::vector<double> ordinaryBoundaries;
        ordinaryBoundaries.reserve(parent.notes.size()*2);
        for (const auto& other : parent.notes)
            if (!barrier(other) && other.pronunciationKind != PronunciationKind::transition)
            {
                ordinaryBoundaries.push_back(parent.startSeconds + other.startSeconds);
                ordinaryBoundaries.push_back(parent.startSeconds + other.startSeconds + other.durationSeconds);
            }
        std::sort(ordinaryBoundaries.begin(), ordinaryBoundaries.end());
        const auto nearOrdinaryBoundary = [&](double absolute)
        {
            constexpr double band = 1.e-6;
            auto it = std::lower_bound(ordinaryBoundaries.begin(), ordinaryBoundaries.end(), absolute - band);
            return it != ordinaryBoundaries.end() && *it <= absolute + band;
        };
        for (const auto& n : parent.notes)
        {
            if (barrier(n) || n.pronunciationKind == PronunciationKind::transition || !n.sourcePitchMeasured) continue;
            const auto note = locate(*track, n.id);
            if (!note.owner || !note.owner->nativeSourcePitch || note.owner->nativeSourcePitch->empty()) return fail(error, "Source trend lacks complete raw F0 reference: "+n.id+" label="+n.label+" scoreTime="+juce::String(parent.startSeconds+n.startSeconds,9)+" centre="+juce::String(n.sourceMidiCenter,9)+" owner="+juce::String(note.owner?1:0)+" reference="+juce::String(note.owner&&note.owner->nativeSourcePitch?1:0));
            if (mode == Mode::sourceBodyCenteredTrend && (!note.owner->nativeSourcePitchComplete
                || note.owner->nativeSourcePitchPending || note.owner->materialSourceAnalysisPending))
                return fail(error, "Body-centred verification requires complete measured source analysis: " + n.id);
            // modulation may be lowered by the explicit residual-slope policy;
            // anything outside (0,1] is still an unexplained factor change.
            if (n.vibratoEnabled || n.drift != (mode == Mode::sourceModulation100 ? preparation.appliedSlowDrift : 1.f)
                || !(n.modulation > 0.f && n.modulation <= 1.f) || !n.nativeSourceTrendTranspose
                || (mode == Mode::sourceBodyCenteredTrend && n.modulation != 1.f))
                return fail(error, "Mod100 source mode still has an imported VBR or altered modulation factors");
            const auto clock = nativeClipClock(*note.owner); const auto ownerOffset = parent.parts.empty() ? 0. : note.owner->startSeconds;
            if (n.sourceMidiCenter < 0)
            {
                // A measured natural release can be wholly UV: no pitch centre
                // is estimable, but that is not a missing source reference. Prove
                // the ENTIRE current source domain instead of trusting a label,
                // an empty contour, or only the sparse contour's voiced flags.
                const auto localFrom = n.startSeconds - ownerOffset, localTo = localFrom + n.durationSeconds;
                const auto sourceFrom = note.owner->sourceOffsetSeconds + nativeSourceTimeAt(clock, localFrom);
                const auto sourceTo = note.owner->sourceOffsetSeconds + nativeSourceTimeAt(clock, localTo);
                const auto& reference = *note.owner->nativeSourcePitch;
                const auto first = nativeReferencePitchAt(*note.owner, sourceFrom), last = nativeReferencePitchAt(*note.owner, sourceTo);
                bool supported = note.owner->nativeSourcePitchComplete && !note.owner->materialSourceAnalysisPending
                    && !note.owner->nativeSourcePitchPending && clock.size() >= 2 && std::isfinite(n.durationSeconds) && n.durationSeconds > 0
                    && std::isfinite(sourceFrom) && std::isfinite(sourceTo) && sourceTo > sourceFrom
                    && localFrom >= note.owner->audioStartSeconds - 1.e-8
                    && localTo <= note.owner->audioStartSeconds + note.owner->audioLength() + 1.e-8
                    && note.owner->sourceDurationSeconds > 0 && sourceFrom >= note.owner->sourceOffsetSeconds - 1.e-8
                    && sourceTo <= note.owner->sourceOffsetSeconds + note.owner->sourceDurationSeconds + 1.e-8
                    && sourceFrom >= reference.front().sourceSeconds && sourceTo <= reference.back().sourceSeconds
                    && first && last && !first->voiced && !last->voiced && n.contour.size() >= 2
                    && n.contour.front().timeSeconds <= 1.e-8 && n.contour.back().timeSeconds >= n.durationSeconds - 1.e-8;
                int sourceSamples = 0;
                for (const auto& raw : reference) if (raw.sourceSeconds >= sourceFrom - 1.e-8 && raw.sourceSeconds <= sourceTo + 1.e-8)
                { ++sourceSamples; supported &= !raw.voiced; }
                for (const auto& p : n.contour) supported &= std::isfinite(p.timeSeconds) && !p.voiced;
                if (!supported || sourceSamples < 2)
                    return fail(error, "Source trend has no centre without a verified fully unvoiced source domain: " + n.id
                        + " source=" + juce::String(sourceFrom, 17) + "," + juce::String(sourceTo, 17)
                        + " rawSamples=" + juce::String(sourceSamples));
                built.warnings.add("Verified fully unvoiced source domain has no estimable pitch centre: " + n.id
                    + " rawSamples=" + juce::String(sourceSamples));
                // Still run the original per-contour raw voicing checks below.
                // UV contributes no pitched sample; the mode must also retain
                // independent pitched samples elsewhere to pass its final gate.
            }
            nativeBodyPitch::Policy body;
            if (mode == Mode::sourceBodyCenteredTrend)
            {
                body = nativeBodyPitch::measure(n, *note.owner, n.startSeconds - ownerOffset);
                BodyCalibration calibration; calibration.noteId = n.id; calibration.issue = body.issue;
                calibration.calibrated = body.calibrated; calibration.correctionCents = body.correctionCents;
                calibration.reliableVSeconds = body.reliableSeconds; calibration.sourceBodyCenterMidi = body.centre;
                if (body.calibrated) ++built.calibratedBodyNotes; else ++built.unavailableBodyNotes;
                if (body.issue.isNotEmpty()) built.warnings.add(n.id + ": " + body.issue);
                built.bodyCalibrations.push_back(std::move(calibration));
                // Reconstruct from raw+clock, never from the saved target or the
                // preparation report. Check corners AND interval midpoints, so
                // a forged sparse/flat saved curve cannot pass a contour-only test.
                auto rawNote = n; rawNote.pitchControlPoints.clear();
                rawNote.drift = rawNote.modulation = 1; rawNote.vibratoEnabled = false;
                for (auto& p : rawNote.contour) { p.hasManualTarget = false; p.manualTargetCents = 0; }
                std::vector<PitchCurveEditPoint> expectedPoints;
                if (!nativeBodyPitch::projected(rawNote, *note.owner, n.startSeconds - ownerOffset, expectedPoints, error)) return false;
                auto expectedAbsolute = expectedPoints;
                for (auto& p : expectedAbsolute) { p.timeSeconds += note.origin; p.targetMidi = float(double(p.targetMidi)+body.correctionCents/100.); }
                for (size_t k = 0; k < expectedPoints.size(); ++k)
                {
                    for (int half = 0; half < (k ? 2 : 1); ++half)
                    {
                        const auto local = half ? (expectedPoints[k-1].timeSeconds + expectedPoints[k].timeSeconds)*.5 : expectedPoints[k].timeSeconds;
                        if (local < 0 || local >= n.durationSeconds) continue;
                        const auto absolute = note.origin + local;
                        // local<duration can round to the EXACT absolute right
                        // endpoint after adding a large origin. The canonical
                        // render line is half-open and the right ordinary note
                        // owns that timestamp; it is not a left-source sample.
                        // Do not exempt any representable interior (no 1ms band).
                        if (absolute >= note.origin + n.durationSeconds) continue;
                        if (nearOrdinaryBoundary(absolute)) continue;
                        if (inGlide(windows, n.id, absolute)) continue;
                        const auto source = note.owner->sourceOffsetSeconds + nativeSourceTimeAt(clock, n.startSeconds-ownerOffset+local);
                        const auto raw = nativeReferencePitchAt(*note.owner, source);
                        if (!raw || !raw->voiced) continue;
                        // Absolute-time arithmetic may collapse local ULPs;
                        // use the same ordered absolute representation as render.
                        const auto expected = evaluatePitchCurve(expectedAbsolute, absolute);
                        const auto actual = beforeConnection ? ownAt(note, absolute) : finalAt(note, lines, absolute);
                        const auto delta = double(std::abs(actual-expected)*100);
                        if (delta > built.maximumSourceTargetErrorCents)
                        {
                            built.maximumSourceTargetErrorCents = delta;
                            const auto* member = lines.memberFor(n.id);
                            worstTarget = n.id + " (" + n.label + ") centred raw trend at " + juce::String(absolute,17)
                                + " local=" + juce::String(local,17) + " inverseLocal=" + juce::String(absolute-note.origin,17)
                                + " source=" + juce::String(source,17) + " rawMidi=" + juce::String(raw->midi,9)
                                + " expected/own/actual=" + juce::String(expected,9) + "/" + juce::String(ownAt(note,absolute),9) + "/" + juce::String(actual,9)
                                + " correctionCents=" + juce::String(body.correctionCents,9) + " sourceCentre=" + juce::String(n.sourceMidiCenter,9)
                                + " virtualSingle=" + juce::String(member&&member->virtualSinglePitch?1:0)
                                + ownership(note);
                        }
                        built.maximumTrendPreservationErrorCents = std::max(built.maximumTrendPreservationErrorCents, delta);
                        built.bodyCalibrations.back().maximumTrendErrorCents = std::max(built.bodyCalibrations.back().maximumTrendErrorCents, delta);
                        ++built.checkedSourcePoints;
                    }
                }
            }
            // Rebuild the clean-mode oracle from the canonical full-file F0 and
            // actual source clock. Never verify a saved target against itself.
            std::vector<float> cleanExpected;
            if (n.nativeMaterialPitchVersion == 1 && mode != Mode::sourceBodyCenteredTrend && n.sourceMidiCenter >= 0.f)
            {
                NoteData measured; measured.midiNote=n.midiNote; measured.sourceMidiCenter=n.sourceMidiCenter;
                measured.nativeMaterialPitchVersion=1; measured.nativeSourceTrendTranspose=true; measured.sourcePitchMeasured=true;
                measured.modulation=n.modulation; measured.drift=n.drift; measured.contour.reserve(n.contour.size());
                for (const auto& saved:n.contour)
                {
                    const auto source=note.owner->sourceOffsetSeconds+nativeSourceTimeAt(clock,n.startSeconds-ownerOffset+saved.timeSeconds);
                    const auto raw=nativeReferencePitchAt(*note.owner,source);
                    PitchPoint p; p.timeSeconds=saved.timeSeconds; p.voiced=raw&&raw->voiced;
                    if(p.voiced) p.relativeCents=(raw->midi-n.sourceMidiCenter)*100.f;
                    measured.contour.push_back(p);
                }
                cleanExpected=renderedContourCents(measured);
            }
            for (std::size_t pi=0; pi<n.contour.size(); ++pi)
            {
                const auto& p=n.contour[pi];
                const auto source = note.owner->sourceOffsetSeconds + nativeSourceTimeAt(clock, n.startSeconds - ownerOffset + p.timeSeconds);
                const auto raw = nativeReferencePitchAt(*note.owner, source);
                if (p.voiced != bool(raw && raw->voiced))
                {
                    ++built.voicingMismatches;
                    if (firstVoicingMismatch.isEmpty())
                    {
                        bool newTargetKnot = true;
                        for (const auto& baseline : preparation.frozenTargets) if (baseline.noteId == n.id)
                            for (const auto& point : baseline.points) if (point.timeSeconds == p.timeSeconds) newTargetKnot = false;
                        firstVoicingMismatch = " note=" + n.id + " absolute=" + juce::String(note.origin + p.timeSeconds, 17)
                            + " local=" + juce::String(p.timeSeconds, 17) + " source=" + juce::String(source, 17)
                            + " contour/raw=" + juce::String(p.voiced ? 1 : 0) + "/" + juce::String(raw && raw->voiced ? 1 : 0)
                            + " newTargetKnot=" + juce::String(newTargetKnot ? 1 : 0) + " manual=" + juce::String(p.hasManualTarget ? 1 : 0);
                    }
                }
                if (!p.voiced || !raw || !raw->voiced || p.timeSeconds < 0 || p.timeSeconds >= n.durationSeconds) continue;
                const auto t = note.origin + p.timeSeconds;
                if (t >= note.origin + n.durationSeconds || inGlide(windows, n.id, t)) continue;
                if (mode == Mode::sourceBodyCenteredTrend) continue; // dense independent policy checked above
                // Same authority as renderedPitchCents: the slow band scales by
                // modulation x drift (MLD5 §3.7), never by one of them alone.
                const auto expected = cleanExpected.empty() ? n.midiNote + n.modulation
                    * (n.drift * (raw->withoutVibratoMidi - n.sourceMidiCenter)
                        + (raw->midi - raw->withoutVibratoMidi)) : n.midiNote + cleanExpected[pi]/100.f;
                const auto actual = beforeConnection ? ownAt(note, t) : finalAt(note, lines, t);
                const auto delta = double(std::abs(actual - expected) * 100);
                if (delta > built.maximumSourceTargetErrorCents)
                { built.maximumSourceTargetErrorCents = delta; worstTarget = n.id + " at " + juce::String(t, 17)
                    + "s expected/actual=" + juce::String(expected, 9) + "/" + juce::String(actual, 9) + ownership(note); }
                ++built.checkedSourcePoints;
            }
        }
        }
    }
    report = std::move(built);
    if ((mode == Mode::importedUtauTarget && report.checkedFrozenPoints == 0)
        || (mode != Mode::importedUtauTarget && report.checkedSourcePoints == 0))
        return fail(error, "No outside-glide pitched samples were available to verify this mode");
    if (report.voicingMismatches) return fail(error, "Source voicing changed in Mod100 mode:" + firstVoicingMismatch);
    if (report.maximumOutsideGlideErrorCents > .05 || report.maximumSourceTargetErrorCents > .05)
        return fail(error, (preparation.followImportedTarget ? juce::String("Imported host target changed (connection windows included): ")
            : juce::String("Pitch mode changed the target/source detail outside local glide windows: ")) + worstTarget);
    return true;
}

bool Modes::replayFile(const juce::File& stageHJpx, Mode mode, const juce::File& outputHJpx, Report& report, juce::String& error)
{
    error.clear(); report = {};
    if (stageHJpx == outputHJpx || !outputHJpx.hasFileExtension("hjpx")) return fail(error, "Replay output must be a separate owned HJPX file");
    if (mode != Mode::importedUtauTarget && mode != Mode::sourceTrendMod100 && mode != Mode::sourceModulation100 && mode != Mode::sourceBodyCenteredTrend) return fail(error, "Unknown replay pitch mode");
    if (!stageHJpx.existsAsFile()) return fail(error, "Replay source stage does not exist");
    const auto sourceSHA = juce::SHA256(stageHJpx).toHexString();
    ProjectModel stage; if (!stage.load(stageHJpx, error)) return false;
    auto data = stage.snapshot(); const TrackData* voice = nullptr;
    for (const auto& t : data.tracks) if (trackShowsAllNativeRegions(t) && t.pitchAlgorithm != PitchAlgorithm::utau && !trackIsDiffSinger(t))
    {
        bool any = false; for (const auto& c : t.clips) any |= !c.notes.empty(); if (!any) continue;
        if (voice) return fail(error, "Replay stage must contain exactly one isolated native voice"); voice = &t;
    }
    if (!voice) return fail(error, "Replay stage has no isolated native voice");
    const auto trackId = voice->id;
    // Replay consumes the already selected/measured stage, never a new library
    // search. Recheck each physical WAV once and resolve its exact bound rows
    // through Catalog; keep the session's final full-SHA guard until publication.
    MaterialPronunciationCatalog::ResolutionSession sourceResolution;
    std::map<juce::String,juce::String> checkedFiles;std::set<juce::String> checkedManifests;
    for(const auto& parent:voice->clips)for(const auto& n:parent.notes)
    {
        const ClipData* owner=parent.parts.empty()?&parent:nullptr;for(const auto& p:parent.parts)if(p.id==n.clipPartId)owner=&p;
        if(!owner||owner->sourceFile==juce::File{}||owner->sourceFile.hasFileExtension("ust;ustx;mid;midi"))continue;
        const auto fileKey=owner->sourceFile.getFullPathName();
        const auto [file,first]=checkedFiles.emplace(fileKey,owner->materialSourceFingerprint);
        if(!first&&file->second!=owner->materialSourceFingerprint)return fail(error,"Replay owners disagree on physical source bytes");
        if(first&&!sourceResolution.expectAudioSHA(owner->sourceFile,owner->materialSourceFingerprint,error))return false;
        if(n.materialAudioId.isEmpty()||n.materialRegionId.isEmpty())
        {if(n.pronunciationKind==PronunciationKind::transition)return fail(error,"Replay typed VC lost its exact bound source identity");continue;}
        const auto manifest=OttoMaterialIO::findManifest(owner->sourceFile);if(manifest==juce::File{})return fail(error,"Replay bound source lost its authoritative Catalog manifest");
        if(checkedManifests.insert(manifest.getFullPathName()).second)
        {const auto document=OttoMaterialIO::sharedDocument(manifest,error);if(!document||!sourceResolution.expectManifest(manifest,document->fingerprint,error))return false;}
        MaterialPronunciationCatalog::Entry selected,current;selected.audio=owner->sourceFile;selected.root=manifest.getParentDirectory();selected.manifest=manifest;
        selected.audioId=n.materialAudioId;selected.regionId=n.materialRegionId;selected.alias=n.materialBoundAlias;
        if(!sourceResolution.resolve(selected,current,error))return false;
        if(std::abs(current.row.regionStartSeconds-n.materialSourceStartSeconds)>1.e-8||std::abs(current.row.regionEndSeconds-n.materialSourceEndSeconds)>1.e-8
            ||current.row.pronunciationKind!=n.pronunciationKind)return fail(error,"Replay source annotation differs from its original bound support: "+n.id);
    }
    Report policy;
    if (mode != Mode::importedUtauTarget)
    {
        // Replay isolates the glide timing change on the already selected source
        // stage. Do not silently add an unrelated modulation policy to its base.
        PrepareOptions replayOptions;replayOptions.modulationSlopeLimitSemitonesPerSecond=0;
        if (!prepare(data, trackId, mode, policy, error,replayOptions)) return false;
    }
    else
    {
        policy.followImportedTarget = true;
        for (const auto& parent : voice->clips) for (const auto& n : parent.notes)
        {
            if (barrier(n) || n.pronunciationKind == PronunciationKind::transition) continue;
            if (n.pitchControlPoints.empty() || n.vibratoEnabled || !n.nativePitchHandlesPlaced)
                return fail(error, "V1 replay needs the existing complete frozen host target: " + n.id);
            policy.frozenTargets.push_back({n.id, parent.startSeconds + n.startSeconds, n.durationSeconds, n.midiNote, n.pitchControlPoints});
            ++policy.preparedNotes; ++policy.frozenNotes;
        }
        policy.warnings.add("V1 replay reuses the verified frozen source stage; no second host projection");
    }
    Report before; if (!verify(data, trackId, mode, policy, before, error))
    { report = std::move(before); error = "Replay before-glide verification: " + error; return false; }
    ConnectionOptions options; options.followImportedTarget = mode == Mode::importedUtauTarget;options.requireChangingCurve=false;
    Report connection;
    if (!connect(data, trackId, options, connection, error))
    { report = std::move(connection); error = "Replay transition planning: " + error; return false; }
    if (outputHJpx.getParentDirectory().createDirectory().failed()) return fail(error, "Cannot create owned replay diagnostic directory");
    const auto diagnosticFile = outputHJpx.getSiblingFile(outputHJpx.getFileNameWithoutExtension() + ".diagnostic-before-verification.hjpx");
    if (diagnosticFile == stageHJpx) return fail(error, "Replay diagnostic path must not replace the input stage; choose another output name");
    ProjectModel diagnostic; diagnostic.resetDocument(data);
    if (!diagnostic.save(diagnosticFile, error)) return false;
    connection.warnings.add("DIAGNOSTIC ONLY, not a validated final delivery: " + diagnosticFile.getFullPathName());
    Report verified;
    if (!verify(data, trackId, mode, connection, verified, error))
    { report = std::move(connection); report.maximumOutsideGlideErrorCents = verified.maximumOutsideGlideErrorCents;
      report.maximumSourceTargetErrorCents = verified.maximumSourceTargetErrorCents; error = "Replay after-glide verification: " + error; return false; }
    if (outputHJpx.getParentDirectory().createDirectory().failed()) return fail(error, "Cannot create owned replay output directory");
    // The temp shares the final parent, so relative media paths stay identical
    // after promotion. Invalid live/cold targets never appear at the final path.
    juce::TemporaryFile temporary(outputHJpx);
    ProjectModel staged; staged.resetDocument(std::move(data));
    if (!staged.save(temporary.getFile(), error)) return false;
    ProjectModel cold; if (!cold.load(temporary.getFile(), error)) return false;
    Report coldInspection, coldVerified;
    if (!inspect(cold.snapshot(), trackId, coldInspection, error, &connection)
        || !verify(cold.snapshot(), trackId, mode, connection, coldVerified, error))
    { report = std::move(connection); error = "Replay cold verification: " + error; return false; }
    if(!sourceResolution.finish(error))return false;
    if (!stageHJpx.existsAsFile() || juce::SHA256(stageHJpx).toHexString() != sourceSHA)
        return fail(error, "Replay input stage changed; no final file published");
    if (!temporary.overwriteTargetFileWithTemporary()) return fail(error, "Cannot atomically publish validated replay HJPX");
    report = std::move(connection); report.maximumFrozenErrorCents = policy.maximumFrozenErrorCents;
    report.maximumOutsideGlideErrorCents = coldVerified.maximumOutsideGlideErrorCents;
    report.maximumSourceTargetErrorCents = coldVerified.maximumSourceTargetErrorCents;
    report.checkedFrozenPoints = coldVerified.checkedFrozenPoints; report.checkedSourcePoints = coldVerified.checkedSourcePoints;
    report.voicingMismatches = coldVerified.voicingMismatches;
    report.checkedGlidePoints = coldVerified.checkedGlidePoints;
    report.maximumGlideBodyOvershootCents = coldVerified.maximumGlideBodyOvershootCents;
    report.maximumGlideEndpointErrorCents = coldVerified.maximumGlideEndpointErrorCents;
    report.warnings.addArray(policy.warnings);
    report.warnings.add("Replay live/cold pitch checks passed; input stage SHA unchanged; no material reselection or acoustic reanalysis");
    return true;
}

bool Modes::diagnose(const juce::File& hjpx, double absoluteTime, const juce::File& jsonOut, juce::String& error)
{
    using V = juce::var;
    error.clear();
    if (!std::isfinite(absoluteTime) || hjpx == jsonOut) return fail(error, "Invalid read-only pitch audit input/output");
    ProjectModel model; if (!model.load(hjpx, error)) return false; const auto data = model.snapshot();
    const auto numeric = [](double value) -> V { return std::isfinite(value) ? V(value) : V(); };
    const auto put = [](V& o, const char* key, const V& value) { o.getDynamicObject()->setProperty(key, value); };
    const auto make = [] { return V(new juce::DynamicObject()); };
    const auto windowValues = [&](const SharedPitchLineMember* member) {
        juce::Array<V> windows;
        if (member) for (const auto& w : member->connectionPitchWindows)
        { auto v = make(); put(v, "from", w.getStart()); put(v, "to", w.getEnd()); put(v, "containsExact", absoluteTime >= w.getStart() && absoluteTime < w.getEnd()); windows.add(v); }
        return V(windows);
    };
    const auto targetPoints = [&](const std::vector<PitchCurveEditPoint>& points, double origin, bool all = false) {
        juce::Array<V> values;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const auto& p = points[i]; const auto t = origin + p.timeSeconds;
            if (!all && i && i + 1 < points.size() && (t < absoluteTime - .15 || t > absoluteTime + .15)) continue;
            auto v = make(); put(v, "local", p.timeSeconds); put(v, "absolute", t); put(v, "midi", p.targetMidi);
            put(v, "shape", int(p.shape)); put(v, "x1", p.bezierX1); put(v, "y1", p.bezierY1); put(v, "x2", p.bezierX2); put(v, "y2", p.bezierY2); values.add(v);
        }
        return V(values);
    };
    const std::vector<double> probeTimes {absoluteTime - 1.e-6, std::nextafter(absoluteTime, -std::numeric_limits<double>::infinity()),
        absoluteTime, std::nextafter(absoluteTime, std::numeric_limits<double>::infinity()), absoluteTime + 1.e-6};
    const char* probeNames[] {"minus1us", "leftULP", "exact", "rightULP", "plus1us"};
    auto root = make(); put(root, "schema", "hachi.native-pitch-stage-audit.v1"); put(root, "checkpoint", hjpx.getFullPathName());
    put(root, "time", absoluteTime); put(root, "radius", .15); juce::Array<V> tracks;
    for (const auto& track : data.tracks)
    {
        auto outTrack = make(); put(outTrack, "trackId", track.id); put(outTrack, "trackName", track.name);
        auto base = sharedPitchLines(track, data.nativeConnections); auto shared = base;
        overlayNativeVirtualSharedPitchLines(shared, track, data.nativeVirtualGroups);
        auto localCurves = nativeVirtualPitchCurvesForTrack(track, data.nativeVirtualGroups);
        std::erase_if(localCurves, [&](const auto& c) { return std::any_of(data.nativeVirtualGroups.begin(), data.nativeVirtualGroups.end(), [&](const auto& g) {
            return g.trackId == track.id && g.sharedPitch && g.pitchCurve.empty() && c.connectionId == g.id;
        }); });
        const auto explicitLines = overlayResolvedConnectionPitchCurves(track, shared, localCurves);
        const auto finalLines = overlayNativeVirtualSingleLine(track, base, data.nativeVirtualGroups);
        juce::Array<V> notes; std::set<juce::String> nearIds;
        for (const auto& parent : track.clips) for (const auto& n : parent.notes)
        {
            const auto at = locate(track, n.id); NativeVirtualMember physical; juce::String issue;
            const auto physicalKnown = resolveNativeVirtualMember(track, n.id, physical, issue, false);
            const bool nominalNear = at.origin <= absoluteTime + .15 && at.origin + n.durationSeconds >= absoluteTime - .15;
            const bool sourceNear = physicalKnown && physical.from <= absoluteTime + .15 && physical.to >= absoluteTime - .15;
            if (!nominalNear && !sourceNear) continue; nearIds.insert(n.id);
            auto v = make(); put(v, "id", n.id); put(v, "label", n.label); put(v, "parentId", parent.id); put(v, "ownerId", n.clipPartId);
            put(v, "nominalFrom", at.origin); put(v, "nominalTo", at.origin + n.durationSeconds); put(v, "nominalOwnerAtExact", absoluteTime >= at.origin && absoluteTime < at.origin + n.durationSeconds);
            put(v, "scoreMidi", n.midiNote); put(v, "sourceCentre", n.sourceMidiCenter); put(v, "measured", n.sourcePitchMeasured);
            put(v, "independent", n.nativeIndependentPitch); put(v, "handlesPlaced", n.nativePitchHandlesPlaced); put(v, "supportAuthored", n.pitchSupportAuthored);
            put(v, "targetLocked", n.materialTargetPitchLocked); put(v, "sourceTrend", n.nativeSourceTrendTranspose); put(v, "nativeUnpitched", n.nativeUnpitched);
            put(v, "kind", pronunciationKindName(n.pronunciationKind)); put(v, "vibratoEnabled", n.vibratoEnabled); put(v, "drift", n.drift); put(v, "modulation", n.modulation);
            put(v, "materialAudioId", n.materialAudioId); put(v, "materialRegionId", n.materialRegionId); put(v, "physicalKnown", physicalKnown); put(v, "physicalIssue", issue);
            if (physicalKnown) { put(v, "physicalFrom", physical.from); put(v, "physicalTo", physical.to); put(v, "sourceFrom", physical.sourceFromSeconds); put(v, "sourceTo", physical.sourceToSeconds); }
            if (at.owner) { put(v, "sourceFile", at.owner->sourceFile.getFullPathName()); put(v, "sourcePending", at.owner->materialSourceAnalysisPending); }
            put(v, "controlCount", int(n.pitchControlPoints.size())); put(v, "controls", targetPoints(n.pitchControlPoints, at.origin));
            put(v, "ownCount", int(at.own.size())); put(v, "ownPoints", targetPoints(at.own, at.origin));
            juce::Array<V> coincident;
            for (const auto& p : at.own) if (at.origin + p.timeSeconds == absoluteTime)
            { auto q = make(); put(q, "local", p.timeSeconds); put(q, "storedMidi", p.targetMidi);
              put(q, "kernelAtLocal", evaluatePitchCurve(at.own, p.timeSeconds)); coincident.add(q); }
            put(v, "allKnotsAtExactAbsoluteTime", coincident);
            juce::Array<V> contour;
            for (size_t i = 0; i < n.contour.size(); ++i)
            {
                const auto& p = n.contour[i]; const auto t = at.origin + p.timeSeconds;
                if (i && i + 1 < n.contour.size() && (t < absoluteTime - .15 || t > absoluteTime + .15)) continue;
                auto q = make(); put(q, "local", p.timeSeconds); put(q, "absolute", t); put(q, "relativeCents", p.relativeCents);
                put(q, "withoutVibratoCents", p.withoutVibratoCents); put(q, "voiced", p.voiced); put(q, "manual", p.hasManualTarget); put(q, "manualCents", p.manualTargetCents); contour.add(q);
            }
            // Pitch preservation is not pitch correctness: expose the actual
            // score-relative source excursions as well as resolved target probes.
            // Only voiced nominal samples contribute; typed VC has a separate
            // kind above and must not be counted as an ordinary target centre.
            const auto sampleSummary = [&](bool attack, bool residualOnly) {
                std::vector<double> values;
                for (const auto& p : n.contour)
                {
                    if (!p.voiced || p.timeSeconds < 0 || p.timeSeconds >= n.durationSeconds) continue;
                    if (attack ? p.timeSeconds > std::min(.05, n.durationSeconds * .3)
                        : p.timeSeconds < n.durationSeconds * .2 || p.timeSeconds > n.durationSeconds * .8) continue;
                    values.push_back(residualOnly ? p.relativeCents - p.withoutVibratoCents : p.relativeCents);
                }
                auto summary = make(); put(summary, "voicedSamples", int(values.size()));
                if (!values.empty())
                {
                    std::sort(values.begin(), values.end()); const auto middle = values.size() / 2;
                    const auto median = values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) * .5;
                    put(summary, "medianCents", median);
                    put(summary, "minimumCents", values.front()); put(summary, "maximumCents", values.back());
                }
                return summary;
            };
            put(v, "sourceAttackRawResidual", sampleSummary(true, false));
            put(v, "sourceAttackModulationResidual", sampleSummary(true, true));
            put(v, "sourceBodyRawResidual", sampleSummary(false, false));
            put(v, "sourceBodyModulationResidual", sampleSummary(false, true));
            put(v, "contourCount", int(n.contour.size())); put(v, "contour", contour); juce::Array<V> probes;
            for (size_t pi = 0; pi < probeTimes.size(); ++pi)
            {
                const auto t = probeTimes[pi]; auto q = make(); put(q, "probe", probeNames[pi]); put(q, "time", t); put(q, "localFromAbsolute", t - at.origin);
                put(q, "nominalOwnerAtProbe", t >= at.origin && t < at.origin + n.durationSeconds);
                put(q, "own", numeric(ownAt(at, t)));
                auto snappedLocal = t - at.origin;
                for (const auto& p : at.own) if (at.origin + p.timeSeconds == t) snappedLocal = p.timeSeconds;
                put(q, "lastCoincidentLocal", snappedLocal); put(q, "ownAtLastCoincidentLocal", numeric(evaluatePitchCurve(at.own, snappedLocal)));
                put(q, "nativeShared", numeric(finalAt(at, base, t))); put(q, "virtualSharedBase", numeric(finalAt(at, shared, t)));
                put(q, "afterExplicitHop", numeric(finalAt(at, explicitLines, t))); put(q, "finalSingle", numeric(finalAt(at, finalLines, t))); probes.add(q);
            }
            put(v, "probes", probes); put(v, "baseWindows", windowValues(base.memberFor(n.id))); put(v, "explicitWindows", windowValues(explicitLines.memberFor(n.id)));
            notes.add(v);
        }
        put(outTrack, "notes", notes); juce::Array<V> groups;
        for (const auto& g : data.nativeVirtualGroups) if (g.trackId == track.id)
        {
            NativeVirtualConnectionPlan geometry; juce::String issue; const auto valid = resolveNativeVirtualGroup(track, g, geometry, issue);
            bool relevant = std::any_of(g.orderedNoteIds.begin(), g.orderedNoteIds.end(), [&](const auto& id) { return nearIds.count(id) != 0; });
            if (valid) for (const auto& m : geometry.members) relevant |= m.from <= absoluteTime + .15 && m.to >= absoluteTime - .15;
            if (!relevant) continue;
            auto v = make(); put(v, "id", g.id); put(v, "enabled", g.enabled); put(v, "automaticPitch", g.automaticPitch); put(v, "sharedPitch", g.sharedPitch);
            put(v, "geometryValid", valid); put(v, "issue", issue); put(v, "pitchControls", targetPoints(g.pitchCurve, 0, true)); put(v, "glideSeconds", g.pitchDurationSeconds);
            juce::Array<V> members;
            if (valid) for (size_t i = 0; i < geometry.members.size(); ++i)
            {
                const auto& m = geometry.members[i]; const auto at = locate(track, m.noteId); auto q = make();
                put(q, "index", int(i)); put(q, "id", m.noteId); put(q, "transition", m.transition); put(q, "from", m.from); put(q, "to", m.to); put(q, "middle", m.middle);
                if (at.note) { put(q, "label", at.note->label); put(q, "nominalFrom", at.origin); put(q, "nominalTo", at.origin + at.note->durationSeconds); }
                juce::Array<V> weights;
                for (size_t pi = 0; pi < probeTimes.size(); ++pi)
                {
                    const auto t = probeTimes[pi]; auto w = make(); put(w, "probe", probeNames[pi]); put(w, "time", t);
                    put(w, "contribution", nativeVirtualMemberContribution(geometry, i, t));
                    if (at.note) put(w, "nominalOwnerAtProbe", t >= at.origin && t < at.origin + at.note->durationSeconds);
                    if (const auto* line = explicitLines.memberFor(m.noteId); line && line->line)
                    { put(w, "explicitLineAtProbe", numeric(line->line->midiAt(t)));
                      put(w, "overridesAtProbe", std::any_of(line->connectionPitchWindows.begin(), line->connectionPitchWindows.end(), [&](const auto& window) { return t >= window.getStart() && t < window.getEnd(); })); }
                    weights.add(w);
                }
                put(q, "weights", weights); const auto* line = explicitLines.memberFor(m.noteId); put(q, "overrideWindows", windowValues(line));
                if (line && line->line) put(q, "explicitLineAtExact", numeric(line->line->midiAt(absoluteTime))); members.add(q);
            }
            put(v, "members", members); juce::Array<V> hops;
            if (valid) for (const auto& h : nativeVirtualPitchHops(g, geometry))
            {
                const auto p = planNativeVirtualPitch(track, h.group, h.geometry); auto q = make(); put(q, "id", h.group.id);
                put(q, "active", p.active); put(q, "manual", p.manual); put(q, "issue", p.issue); put(q, "points", targetPoints(p.points, 0));
                put(q, "encoding", h.group.pitchCurveEncoding); put(q, "fromOffset", h.group.pitchFromOffsetSeconds); put(q, "toOffset", h.group.pitchToOffsetSeconds);
                put(q, "encodedControls", targetPoints(h.group.pitchCurve, 0, true));
                juce::Array<V> anchors;
                for (const auto& id : {h.group.orderedNoteIds.front(), h.group.orderedNoteIds.back()})
                {
                    const auto at = locate(track, id); auto a = make(); put(a, "noteId", id);
                    if (at.note)
                    {
                        put(a, "label", at.note->label); put(a, "scoreMidi", at.note->midiNote); put(a, "sourceCentre", at.note->sourceMidiCenter);
                        const auto range = nativeVirtualReliableTargetRange(*at.note);
                        if (range) { put(a, "reliableBodyLow", range->first); put(a, "reliableBodyHigh", range->second); }
                        if (!p.points.empty())
                        {
                            const auto time = id == h.group.orderedNoteIds.front() ? p.points.front().timeSeconds : p.points.back().timeSeconds;
                            put(a, "time", time); put(a, "currentOwn", ownAt(at, time)); put(a, "currentSharedBase", finalAt(at, shared, time));
                        }
                    }
                    anchors.add(a);
                }
                put(q, "ordinaryAnchors", anchors);
                auto automatic = h.group; automatic.pitchCurve.clear(); automatic.automaticPitch = true; automatic.sharedPitch = false;
                const auto guarded = planNativeVirtualPitch(track, automatic, h.geometry,
                    -std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), true);
                put(q, "guardedAutomaticActive", guarded.active); put(q, "guardedAutomaticIssue", guarded.issue);
                put(q, "guardedAutomaticPoints", targetPoints(guarded.points, 0)); hops.add(q);
            }
            put(v, "hops", hops); juce::Array<V> resolved;
            for (const auto& c : localCurves) if (c.connectionId == g.id || c.connectionId.startsWith(g.id + "/"))
            { auto q = make(); put(q, "id", c.connectionId); put(q, "active", c.active); put(q, "from", c.fromSeconds); put(q, "to", c.toSeconds);
              put(q, "atExact", numeric(evaluatePitchCurve(c.points, absoluteTime))); put(q, "points", targetPoints(c.points, 0)); resolved.add(q); }
            put(v, "resolved", resolved);
            if (valid)
            {
                const auto continuity = nativeVirtualContinuityCurves(track, g.id, geometry, explicitLines); juce::Array<V> final;
                for (const auto& c : continuity) { auto q = make(); put(q, "id", c.connectionId); put(q, "active", c.active); put(q, "issue", c.issue);
                    put(q, "atExact", numeric(evaluatePitchCurve(c.points, absoluteTime))); put(q, "points", targetPoints(c.points, 0)); final.add(q); }
                put(v, "singleTarget", final);
            }
            groups.add(v);
        }
        put(outTrack, "groups", groups); tracks.add(outTrack);
    }
    put(root, "tracks", tracks); juce::String encoded;
    if (!NativeDatasetAnnotation::serialize(root, encoded, error)) return false;
    if (jsonOut.getParentDirectory().createDirectory().failed() || !jsonOut.replaceWithText(encoded + "\n", false, false, nullptr)) return fail(error, "Cannot write owned pitch audit JSON");
    return true;
}
}
