#pragma once
#include "SampleSettings.h"
#include "PronunciationTiming.h"
#include <optional>
#include <vector>

namespace hachi
{
// CVVC position authority, ported from the reviewed CVVC OTO generator
// (gen_oto_v7.py, v6 conventions) that produced the accepted bank.
//
// The annotations themselves are NEVER changed here: this module only decides
// where a CV's fixed region ends and where a VC transition's cut lands, using
// the same formulas the accepted OTO used. Native rows keep their authoritative
// C/V boundaries; nothing is guessed from filenames or aliases.
//
// Ported rules (identical numbers to the accepted generator):
//   CV fixed region  = vowelStart + max(vowelDuration * 0.20, 40ms)
//   CV offset        = consonant start; overlap = consonant start + 50%
//   CV overlap (soft)= offset + min(consonant length / 3, 30ms)
//   plosive CV offset= max(consonantStart, burst - 45ms), overlap at burst mid
//   VC offset        = vowelStart + vowelDuration * 0.40
//   VC overlap       = vowelStart + vowelDuration * 0.90
//   VC preutterance  = consonant start
//   VC cut, plosive  = burst - 5ms (silent closure only, never a second burst)
//   VC cut, other    = nextVowelStart - 10ms
struct CvvcPosition
{
    double offsetSeconds = 0, overlapSeconds = 0, preutteranceSeconds = 0;
    double consonantEndSeconds = 0, cutoffSeconds = 0; // `cutoff` is the oto right edge
    bool plosive = false, burstResolved = false;
};
struct CvvcPositionConfig
{
    double minimumCvFixedSeconds = 0.040;
    double cvFixedVowelFraction = 0.20;
    double cvFixedVowelFractionEnd = 0.25; // calc_cv_end
    double softCvOverlapMaxSeconds = 0.030;
    double plosiveCvBurstLeadSeconds = 0.045;
    double vcOffsetVowelFraction = 0.40;
    double vcOverlapVowelFraction = 0.90;
    double vcPlosiveBurstGuardSeconds = 0.005;
    double vcSoftVowelGuardSeconds = 0.010;
};
// Absolute positions for one CV region. `burst` may be absent when the analysed
// consonant has no measurable burst; the caller then keeps the plain formula.
CvvcPosition planCvvcCv(double consonantStart,double consonantEnd,double vowelStart,double vowelEnd,
    std::optional<double> burst,const CvvcPositionConfig& = {});
// Absolute positions for one VC region between a vowel and the following
// consonant (the vowel's own end, the next consonant and the next vowel start).
CvvcPosition planCvvcVc(double vowelStart,double vowelEnd,double consonantStart,double consonantEnd,
    double nextVowelStart,std::optional<double> burst,const CvvcPositionConfig& = {});
// A CV source region must remain inside its own recording. Any result that is
// not ordered and positive inside [0, limit] is rejected rather than clamped
// silently; the caller then keeps the annotation exactly as imported.
bool cvvcPositionValid(const CvvcPosition&,double limitSeconds,juce::String& error);

// Splits an already-imported single vowel-bearing row into the CVVC two-part
// shape the accepted bank used: a protected consonant segment ending at the
// annotation's own C/V boundary and a stretchable vowel body. The row's outer
// source bounds and P are untouched, so musical timing and the source clock do
// not move. Returns false (leaving `row` unchanged) if the row is not a plain
// C+V syllable or the resulting segments would not validate.
bool applyCvvcCvSegments(SampleRegionSetting& row,juce::String& error);

// Builds the VC transition region between two consecutive kept rows of ONE
// recording, using the same absolute cut as the accepted OTO. The transition is
// an independent typed region with its own interior boundary; it never replaces
// or shortens either neighbouring pronunciation.
struct CvvcTransitionBuild
{
    SampleRegionSetting row;
    bool ready = false;
    juce::String reason;
};
// Display spelling from exact, already validated PHONE symbols (not syllables).
// Annotation de=[d,e], su=[s,u] supplies e and s -> e_s. No romaji guessing.
juce::String cvvcTransitionAlias(const juce::String& vowelPhone,
                                 const juce::String& consonantPhones);
// Recheck an imported CVVC row against the original phone timeline/inventories;
// a descriptive label or physicalContext=true alone is never source proof.
bool validateCvvcTransitionEvidence(const SampleRegionSetting&, const juce::var& descriptor,
    const juce::var& sourceAnnotation, const juce::var& provenance, juce::String& error);
// The two row names passed to this geometry factory are already validated phone
// symbols (V and C-cluster); the importer retains the original syllable rows and
// supplies phone-labelled copies. This function never parses a full CV alias.
CvvcTransitionBuild buildCvvcTransition(const SampleRegionSetting& vowelRow,double vowelStart,
    double vowelEnd,const SampleRegionSetting& consonantRow,double consonantStart,double consonantEnd,
    double nextVowelStart,std::optional<double> burst,const juce::String& audioId,
    const juce::String& transitionRegionId,const CvvcPositionConfig& = {});
}
