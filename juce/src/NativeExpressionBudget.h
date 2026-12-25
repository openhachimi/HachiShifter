#pragma once
#include "ProjectModel.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <vector>
namespace hachi
{
// 242: bounded expression on the FINAL render target.
// The same-source glide composition (composeSameSourceGlide) is a splice of a
// deterministically synthesised curve and Modes::verify recovers it as ONE
// scalar amplitude in [0,1]; any per-sample non-linear shaping applied to the
// note target would break that contract. So the musical budget lives here,
// after every curve and every virtual stage has been resolved into the actual
// request. It changes no source F0/UV/clock, no note control point and no saved
// curve. The piano roll draws its line through this same function, so the
// shown line matches the rendered target; the edited data stays as authored.
//
// Policy (deterministic, one authority). Following Melodyne's own division of
// the two phenomena: the SLOW component is drift (unintentional, "symptomatic
// of poor technique") and is trimmed to within a few tens of cents; the FAST
// component is modulation (vibrato, trills) and is preserved almost intact.
// Note edges widen the slow knee so a real scoop or fall-off survives at up to
// two semitones instead of being flattened.
struct NativeExpressionBudget
{
    double bodySlowIdentity = .25, bodySlowLimit = .60;
    double edgeSlowIdentity = .60, edgeSlowLimit = 1.20;
    double fastIdentity = 1.5, fastLimit = 2.5;
    bool diagnosticScoreAnchor = false;
    juce::StringArray diagnosticHalfResidualNotes;
    juce::StringArray diagnosticOnsetOffsetNotes; // isolated causal test only; never saved
    bool characterScoreCentre = false;
};
// Below ~0.6 s the slow estimate stops describing drift and starts describing
// the sweep of the source across the note, so the body allowance narrows to this
// value at 0.2 s and interpolates back to bodySlowLimit at 0.6 s.
inline constexpr double shortNoteBodySlowLimit = .30;
// Explicit causal ablation, for A/B of the ACTUAL rendered audio only:
//   HACHI_EXPRESSION_BUDGET=off  -> identity budget (retains the whole source
//                                   trend, i.e. the pre-242 behaviour)
// Default is on. Same convention as the other HACHI_* diagnostics; it never
// changes saved data or source facts. The piano roll applies the SAME function
// to the line it draws, so what is shown is what is rendered.
inline NativeExpressionBudget nativeExpressionBudgetFromEnvironment()
{
    NativeExpressionBudget budget;
    const auto flag = juce::SystemStats::getEnvironmentVariable("HACHI_EXPRESSION_BUDGET", {}).trim().toLowerCase();
    if (flag == "off" || flag == "0" || flag == "none")
    {
        constexpr double identity = 1.0e9;
        budget = {identity, identity, identity, identity, identity, identity};
    }
    // Causal control, not a tuning policy: remove automatic residual while
    // keeping the authored reference, actual UV mask, and source clock.
    budget.diagnosticScoreAnchor = flag == "score-anchor";
    // A/B only: change the reference, not the knee, modulation or saved bend.
    budget.characterScoreCentre = flag == "character-score-centre";
    if (flag == "onset-down-one")
        budget.diagnosticOnsetOffsetNotes.addTokens(juce::SystemStats::getEnvironmentVariable("HACHI_EXPRESSION_NOTE_IDS", {}), ",", {});
    if (flag == "half-residual")
    {
        budget.diagnosticHalfResidualNotes.addTokens(juce::SystemStats::getEnvironmentVariable("HACHI_EXPRESSION_NOTE_IDS", {}), ",", {});
        budget.diagnosticHalfResidualNotes.trim();
        budget.diagnosticHalfResidualNotes.removeEmptyStrings();
    }
    return budget;
}
inline double nativeSoftKnee(double value, double identity, double limit)
{
    const auto magnitude = std::abs(value);
    if (magnitude <= identity || limit <= identity) return value;
    const auto span = limit - identity;
    return std::copysign(identity + span * std::tanh((magnitude - identity) / span), value);
}
// Per-frame musical owner, so the SAME budget authority serves a single-clip
// request and a merged (multi-clip stitched) request.
struct NativeOwnedFrame
{
    const NoteData* note = nullptr;
    double local = 0;   // note-local seconds (may be outside [0,duration] for a clamped edge)
    double edge = 0;    // min(120ms, 25% of the note)
    float referenceMidi = -1.f; // explicit author target on this grid; absent uses score MIDI

    [[nodiscard]] float centreMidi() const
    {
        if (referenceMidi >= 0.f && referenceMidi <= 127.f) return referenceMidi;
        if (!note->nativeAuthorPitchBaseline.empty())
            return std::clamp(note->midiNote + evaluatePitchCurve(note->nativeAuthorPitchBaseline, local), 0.f, 127.f);
        return note->midiNote;
    }
};
// Core on a 5 ms target grid (0 = unvoiced, left untouched). Used by the render
// request AND the piano-roll display: one authority.
inline void boundNativeExpressionFrames(std::vector<float>& targetMidi,
    const std::vector<NativeOwnedFrame>& frames, const NativeExpressionBudget& budget = nativeExpressionBudgetFromEnvironment())
{
    if (frames.size() != targetMidi.size()) return;
    if (budget.diagnosticScoreAnchor)
    {
        for (std::size_t i = 0; i < frames.size(); ++i)
            if (targetMidi[i] > 0.f && frames[i].note && !frames[i].note->pitchUserAuthored)
                targetMidi[i] = frames[i].centreMidi();
        return;
    }
    const auto reference=[&](const NativeOwnedFrame& f)->float
    {
        if(budget.characterScoreCentre && f.note->nativeSourceTrendTranspose
            && f.note->materialTargetPitchLocked && !f.note->pitchUserAuthored
            && f.note->pronunciationKind==PronunciationKind::normal && !f.note->nativeUnpitched
            && !f.note->nativeAuthorPitchBaseline.empty() && f.referenceMidi<0.f)
            return f.note->midiNote;
        return f.centreMidi();
    };
    std::vector<double> deviation(targetMidi.size(), 0.);
    for (std::size_t frame = 0; frame < targetMidi.size(); ++frame)
    {
        if (!(targetMidi[frame] > 0) || !frames[frame].note) continue; // UV stays UV
        deviation[frame] = double(targetMidi[frame]) - double(reference(frames[frame]));
    }
    for (std::size_t frame = 0; frame < targetMidi.size(); ++frame)
    {
        if (!(targetMidi[frame] > 0) || !frames[frame].note) continue;
        const auto& owner = frames[frame];
        if (owner.note->pitchUserAuthored || (owner.note->joinedVibratoClock&&owner.note->vibratoEnabled)) continue;
        // On a short syllable, resolve the local trend over a shorter window
        // so a rapid source sweep leaves less residual in the fast band.
        // Clamp in floating point before converting to an integer frame count.
        const auto duration = owner.note->durationSeconds;
        const auto radius = std::isfinite(duration)
            ? static_cast<std::size_t>(std::clamp(std::floor(std::ceil(duration / .005) / 6.), 2., 15.))
            : std::size_t(15);

        double weighted = 0, weights = 0;
        for (std::size_t offset = 0; offset <= radius * 2; ++offset)
        {
            const auto probe = frame + offset >= radius ? frame + offset - radius : 0;
            if (probe >= targetMidi.size() || frames[probe].note != owner.note) continue;
            const auto weight = 1.0 - std::abs(double(long(probe) - long(frame))) / double(radius + 1);
            if (weight <= 0) continue;
            weighted += weight * deviation[probe]; weights += weight;
        }
        const auto slow = weights > 1.0e-9 ? weighted / weights : deviation[frame];
        const auto fast = deviation[frame] - slow;
        const auto inside = std::min(owner.local, owner.note->durationSeconds - owner.local);
        const auto closeness = std::clamp(inside / owner.edge, 0., 1.);
        const auto identity = budget.edgeSlowIdentity
            + (budget.bodySlowIdentity - budget.edgeSlowIdentity) * closeness;
        // A short syllable cannot carry a slow drift: on a 0.17 s note the
        // measured "slow" component is mostly the source sweep crossing that
        // short window, and allowing the full 60 cents there left body errors of
        // up to a semitone on every such note. Narrowing it for short notes only
        // fixes those without touching real expression: a 1.7 s note keeps the
        // full allowance (measured correlation with its own source trend stays
        // 0.99; forcing 0.30 globally dropped it to 0.95 and cut the output
        // movement by a third).
        const auto bodyLimit = budget.bodySlowLimit
            + (shortNoteBodySlowLimit - budget.bodySlowLimit)
                * std::clamp((.60 - owner.note->durationSeconds) / .40, 0., 1.);
        const auto limit = budget.edgeSlowLimit
            + (bodyLimit - budget.edgeSlowLimit) * closeness;
        const auto bounded = nativeSoftKnee(slow, identity, limit)
            + nativeSoftKnee(fast, budget.fastIdentity, budget.fastLimit);
        // A limiter may only ever REDUCE the deviation. The slow/fast split is a
        // numerical decomposition, so on a note whose deviation is already inside
        // every knee it can reconstruct a slightly larger value; that would make
        // an in-tune note worse. Clamp the magnitude against the measured
        // deviation itself, keeping its sign.
        const auto measured = deviation[frame];
        auto limitMagnitude = std::min(std::abs(bounded), std::abs(measured));
        // When the smoothed pitch itself is substantially off-centre inside
        // the body, a same-direction fragment in the fast residual should not
        // undo the slow correction. Leave isolated fast modulation and real
        // onset/release scoops on the existing budget. Fade both gates rather
        // than introducing another discontinuity in the display/render curve.
        if (budget.bodySlowLimit < 1. && slow * measured > 0.)
        {
            const auto drift = std::clamp((std::abs(slow) - 1.) / .75, 0., 1.);
            const auto interior = std::clamp((closeness - .55) / .45, 0., 1.);
            // Reuse the note-length-aware body allowance instead of imposing
            // the same remaining deviation on short and sustained syllables.
            const auto corrected = nativeSoftKnee(limitMagnitude, budget.bodySlowIdentity, bodyLimit);
            limitMagnitude += drift * interior * (corrected - limitMagnitude);
        }
        // Attenuate only the final automatic residual. The historical diagnostic
        // is a process-local override, not a second multiplicative correction.
        const double bodyScale = budget.diagnosticHalfResidualNotes.contains(owner.note->id)
            ? .5 : owner.note->bodyResidualScale;
        if (bodyScale != 1. && NoteData::validBodyResidualScale(bodyScale)
            && owner.note->pronunciationKind == PronunciationKind::normal && !owner.note->nativeUnpitched)
        {
            const auto x=std::clamp(inside/.025,0.,1.);
            limitMagnitude*=1.-(1.-bodyScale)*x*x*(3.-2.*x);
        }
        targetMidi[frame] = float(double(reference(owner))
            + std::copysign(limitMagnitude, measured));
        if (!budget.diagnosticOnsetOffsetNotes.isEmpty() && budget.diagnosticOnsetOffsetNotes.contains(owner.note->id)
            && owner.note->pronunciationKind==PronunciationKind::normal && !owner.note->nativeUnpitched)
        {
            const auto smooth=[](double u){u=std::clamp(u,0.,1.);return u*u*(3.-2.*u);};
            // Diagnostic A/B: restore during the gap after the first voiced island,
            // rather than interpolating the offset across its last voiced frames.
            const auto end=std::min(.095,duration);
            targetMidi[frame]-=float(smooth(owner.local/.005)*smooth((end-owner.local)/.020));
        }
    }
}
}
