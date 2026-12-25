#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <vector>
#include "NativeMusicalSourceCapability.h"
#include "NativeAutomaticMaterialQuality.h"
#include "NativeMaterialAudibility.h"
#include "JapaneseDevoicing.h"
#include "NativeScoreLyric.h"

namespace hachi::native_auto_material
{
// Pure operation-local decision layer. The caller owns the immutable Catalog
// entries addressed below. This does NOT resolve sources, infer phones, analyse
// audio, schedule clocks, or commit a project. All proof booleans default false.
// The caller must re-resolve exact entries and use the native clock/Model atomic
// transaction, including a real bridge source when incomingBridge is present.
enum class Kind { CV, Start, VCV, VV, Chain };
struct ScoreNote
{
    juce::String id, label, previousVowel, currentConsonant, currentVowel;
    double startSeconds = 0, durationSeconds = 0, midi = 60; // fractional MIDI
    bool barrier = false;
    bool extend = false, breakAfter = false; // explicit + / vowel-release score intent
    MusicalSourceIntent musicalIntent=MusicalSourceIntent::unspecified;
    juce::String unavailableReason; // diagnostic only; never makes a candidate/edge eligible
    // Japanese vowel devocalisation context of THIS mora: 0 none, 1 weak
    // (phrase-final after a voiceless consonant), 2 strong (between two
    // voiceless consonants). Selection prefers source material whose measured
    // vowel voicing matches it, so です/ます/すき are not sung as a full /u/.
    int devoicingStrength = 0;
};
struct Metrics
{
    std::optional<double> toneMidi, stableSeconds, quality;
    double durationSeconds = 0;
    std::vector<juce::String> riskFlags;
    bool unsafe = false; // hard exclusion, never revived as fallback
    // Source-domain V-body evidence, never a request to flatten its residual.
    // Missing measured facts keep the old annotation-only path/provenance.
    std::optional<double> annotatedPitchSpanSemitones, measuredPitchSpreadSemitones;
    // The recording's own fast pitch component. A steady note sung from a
    // recording with a steep residual inherits that aggressiveness even when its
    // total spread looks small, so smooth-material selection needs both.
    std::optional<double> measuredResidualSpreadSemitones, measuredResidualSlopeSemitonesPerSecond;
    bool unknownMeasuredPitch = true, sourcePitchCompatibility = false;
    // Only explicit phonetic review/acoustic evidence may populate clarity.
    // Annotation confidence is not a pronunciation-clarity measurement.
    std::optional<double> phoneticClarity;
    // Candidate-specific budgets derived from the EXISTING protected/elastic
    // source clock, not whole-WAV duration or a second timing formula.
    std::optional<double> sourceElasticSeconds, targetElasticSeconds;
    MusicalCapabilityAssessment musicalCapability; // conditional intent feasibility, never phonetic clarity or unsafe audio
    std::optional<double> targetElasticTailSeconds; // actual/estimated V target support AFTER score centre
    bool targetElasticTailEstimated=false;
    NativePitchSupportEvidence pitchSupport; // measured F0/UV/baseline evidence, never phoneticClarity
    NativeMaterialBodyEvidence audibleBody; // verified source PCM, NOT F0 or articulation clarity
    std::optional<double> usableSourceSeconds; // audible part of existing elastic source domain, rank only
    NativeArticulationBudget articulation; // actual per-note clock receipt; no voiced-F0 requirement
};
struct RecommendationCost
{
    double clarity=0, duration=0, suitability=0;
    double fit=0; // ordering projection ONLY: pitch + actual elastic fit + convex stretch; never added to total()
    // Sum of per-note devocalisation affinity; ordering tie-break only.
    double devoice=0;
    double materialSupport=0; // source audibility tier precedes fit; never a claimed clarity score
    double articulationShortfall=0; // count of independently usable notes lacking the policy V budget
    RecommendationCost& operator+=(const RecommendationCost& b)
    {clarity+=b.clarity;duration+=b.duration;suitability+=b.suitability;fit+=b.fit;devoice+=b.devoice;materialSupport+=b.materialSupport;articulationShortfall+=b.articulationShortfall;return *this;}
    double total() const {return clarity+duration+suitability;}
};
inline bool recommendationLess(const RecommendationCost& a,const RecommendationCost& b,bool combinedQuality=false)
{
    if(a.articulationShortfall!=b.articulationShortfall)return a.articulationShortfall<b.articulationShortfall;
    if(a.materialSupport!=b.materialSupport)return a.materialSupport<b.materialSupport;
    if(combinedQuality)
    {if(a.fit!=b.fit)return a.fit<b.fit;const auto x=a.clarity+a.duration,y=b.clarity+b.duration;if(x!=y)return x<y;}
    else if(a.clarity!=b.clarity)return a.clarity<b.clarity;
    if(a.duration!=b.duration)return a.duration<b.duration;
    return a.suitability<b.suitability;
}
inline bool recommendationEqual(const RecommendationCost& a,const RecommendationCost& b,bool combinedQuality=false)
{return !recommendationLess(a,b,combinedQuality)&&!recommendationLess(b,a,combinedQuality);}

struct Candidate
{
    juce::String id;
    std::size_t firstNote = 0, noteCount = 1;
    Kind kind = Kind::CV;
    std::vector<std::size_t> entryIndices;
    std::vector<Metrics> perNote;
    // Exact physical recording + annotation variant, NOT alias or filename stem.
    juce::String sourceIdentity, previousVowel, leadingConsonant, nucleusVowel, trailingVowel;
    bool sourceContextKnown = false, contextVerified = false, chainVerified = false;
    // Ordinary full-CV never accepts an extra consonant. A proved vowel-only
    // view may require a real bridge that owns the COMPLETE preceding consonant.
    bool requiresIncomingBridge = false, acceptsIncomingBridge = false;
    // Geometry is a fact from native pure clocks, not a 10-tick/UTAU formula.
    bool geometryVerified = false;
    double leadSeconds = 0, approvedMaxLead = 0;
    std::optional<double> previousToneMidi;
    // Explicit catalog continuity proofs; never populate from filename similarity.
    std::vector<juce::String> continuousPredecessorIds;
    int incomingReachability=0; // 0=legal incoming, 1=raw full-C/policy-budget blocked, 2=no independent raw witness
    bool incomingOverrunRequired=false; // observational route lane: prefer a fully bounded legal bridge before local cost
    bool sameVowelBridgeFallback=false; // target C is score-declared; original source C is outside proved V playback domain
};
struct BridgeCandidate
{
    juce::String id;
    std::size_t firstNote = 0, entryIndex = 0; // right CV; consumes NO score note
    juce::String sourceIdentity, previousVowel, currentConsonant;
    juce::String previousCandidateId, currentCandidateId; // proof scope
    std::vector<juce::String> compatibleRightCandidateIds; // nonempty restricts further
    Metrics metrics;
    bool contextVerified = false, geometryVerified = false, noDuplicateRelease = false;
    double sourceBeginSeconds = 0, sourceEndSeconds = 0, fixedSeconds = 0, approvedMaxLead = 0;
    bool prefixBudgetEstimated=false,zeroPrefix=false,compressedC=false;
    double targetPrefixSeconds=0;
    double prefixBudgetOverrunSeconds=0,baseLeadCapSeconds=0,naturalConsonantTargetSeconds=0;
    bool completeSyllableCvvc=false;
};
struct Options
{
    double pitchWeight = 1.5, previousPitchWeight = .35, logDurationWeight = 2.5;
    double stableWindowSeconds = .180, qualityWeight = 3, riskWeight = .25, riskCap = 1;
    double unknownPitchPenalty = 3, unknownQualityPenalty = 1.5, unknownStablePenalty = 1;
    double continuityBonus = 2, sourceSwitchPenalty = .6, seamPenalty = 1;
    // Explicit UI/producer preference: proved continuity breaks ties AFTER
    // coverage, per-note legitimacy, support and fit. It cannot purchase a much
    // worse fit. OFF retains original independent OTO selection in the adapter.
    bool automaticContinuity = false;
    // User policy: never leave a scored note silent for a pronunciation/budget
    // reason. Every rejection that only concerns articulation quality or a
    // timing budget becomes an accepted, explicitly disclosed compromise. Source
    // identity/SHA, monotonic clocks and physical sample presence stay verified:
    // those prevent corrupt audio, they are not coverage taste.
    bool coverEveryScoredNote = false;
    // A proved physical join or real VC covers a consonant junction. Prefer
    // either over an unbridged fallback before comparing fit among valid paths.
    bool preferCoveredConsonantJunctions = false;
    double unbridgedConsonantPenalty = 3, bridgePenalty = .15;
    double realContextMinimumQuality = .45, realContextMinimumStable = .010;
    double realContextMaximumPitchDistance = 12, realContextMaximumDurationRatio = 8;
    double touchToleranceSeconds = 1.e-8;
    bool allOrNone = true;
    bool clarityDurationFirst = true; // User policy: continuity/pitch cannot buy worse articulation or elastic fit.
    // Small problems are exact. topK=0 disables pruning for all sizes. Top-K
    // uses local costs, so pruning is APPROXIMATE, not global optimality.
    std::size_t topKPerPositionAndKind = 8, exactCandidateThreshold = 512;
    // Extra capacity for each incoming-reachability lane in the complete-syllable
    // CVVC mode. The ordering pass there is deliberately cheap, so several
    // pair-valid candidates may still fail the authoritative clock solve later;
    // a wider lane keeps the truly reachable ones from being pruned away.
    std::size_t reachabilityLaneCapacity = 0;
    std::size_t maxNotes = 4096, maxCandidates = 65536, maxBridges = 65536;
    std::size_t maxMetrics = 262144, maxEdges = 2000000, maxTieBreakWork = 8000000;
    std::size_t maxDiagnostics = 8192, maxStringLength = 16384;
    // SOFT compatibility only: a real large source slide remains intact, but is
    // less suitable than a measured stable source for one score-note body.
    double annotatedSpanWeight = .25, measuredSpreadWeight = 1.5, allowedMeasuredSpread = 2.0;
    // Smooth-material policy (opt-in). Penalise recorded fast movement so a
    // steady note prefers a steady recording instead of inheriting aggression.
    bool preferSmoothMaterial = false;
    double allowedResidualSpread = 1.2, residualSpreadWeight = 2.0;
    double allowedResidualSlope = 8.0, residualSlopeWeight = .06;
    double unknownCompatibilityPenalty = 1; // only an explicitly enabled metric policy
    bool preferCapabilityTiers = true; // legal context/chain > real VC+body > independent CV
    // New automatic operations opt in by epoch. Empty explicitly preserves the
    // build13 policy/clock behavior; no saved project controls are rewritten.
    juce::String qualityEpoch{nativeAutomaticMaterialQualityEpoch};
    double maximumElasticStretchRatio=2.5,elasticStretchPenaltyWeight=8;
    // Coverage-first ceiling (UTAU-style): the preferred ratio above only costs
    // rank; a normal note is never silenced for being longer than its samples.
    double hardMaximumElasticStretchRatio=16;
    // Fit差在一个带宽内视为"匹配相当"，此时优先同录音连续（自然协同发音）；
    // 超过一个带宽则明显更差的匹配优先，不强行连续。
    double continuityFitTolerance=.75;
    // Producer experiment: soft cost only, never a coverage veto.
    bool penaliseCompressedVowels=false;
    bool preferMatchedChains=false;
    bool localFitBands=false;
    bool rankDecayingVowels=false;
    double maximumPrefixTailFraction=.25,maximumLeadTailFraction=.5,minimumTargetPrefixSeconds=.001;
    double minimumConsonantTargetSeconds=.030,defaultEstimatedTailSeconds=.060;
    double minimumNaturalConsonantFraction=1,maximumPrefixLeadOverrunSeconds=.045;
    // Compatibility opt-in only; actual per-note shared-clock V is authoritative.
    double maximumIncomingLeadFraction=0;
    double minimumArticulationTargetSeconds=.030,minimumArticulationNoteFraction=.20;
    double pitchSupportWeight=6,unvoicedRunWeight=20,detrendedResidualWeight=.025,slowDriftWeight=.01;
    double unknownPitchSupportPenalty=1;
};
inline NativeAutomaticMaterialQualityPolicy qualityPolicy(const Options& o)
{return {o.qualityEpoch,o.maximumElasticStretchRatio,o.hardMaximumElasticStretchRatio,o.maximumPrefixTailFraction,o.maximumLeadTailFraction,o.minimumTargetPrefixSeconds,o.minimumConsonantTargetSeconds,o.defaultEstimatedTailSeconds,o.minimumNaturalConsonantFraction,o.maximumPrefixLeadOverrunSeconds,o.coverEveryScoredNote,o.maximumIncomingLeadFraction,o.minimumArticulationTargetSeconds,o.minimumArticulationNoteFraction};}
inline NativeElasticClockBudget elasticBudget(const Metrics& m)
{return {m.sourceElasticSeconds.value_or(0),m.targetElasticSeconds.value_or(0),m.targetElasticTailSeconds.value_or(0),bool(m.sourceElasticSeconds&&m.targetElasticSeconds),m.targetElasticTailEstimated};}
inline bool qualityEligible(const Metrics& m,const Options& o)
{
    const auto policy=qualityPolicy(o);juce::String error;if(!validateNativeAutomaticQualityPolicy(policy,error))return false;
    const auto budget=elasticBudget(m);return !nativeAutomaticQualityActive(policy)||!budget.known||validateNativeElasticBudget(budget,policy,error);
}
inline double measuredSupportRisk(const Metrics& m,const Options& o)
{
    if(o.qualityEpoch.isEmpty())return 0;
    const auto& p=m.pitchSupport;
    if(p.status==NativePitchSupportStatus::unknown||p.status==NativePitchSupportStatus::insufficient)
        return elasticBudget(m).known||p.status==NativePitchSupportStatus::insufficient?o.unknownPitchSupportPenalty:0;
    double risk=(1-p.voicedFraction.value_or(0))*o.pitchSupportWeight;
    if(p.longestUnvoicedSeconds)risk+=*p.longestUnvoicedSeconds*o.unvoicedRunWeight;
    if(p.detrendedResidualCents)risk+=std::min(400.,*p.detrendedResidualCents)*o.detrendedResidualWeight;
    if(p.slowDriftCents)risk+=std::min(1200.,*p.slowDriftCents)*o.slowDriftWeight;
    return risk;
}
inline double stretchRisk(const Metrics& m,const Options& o)
{return o.qualityEpoch.isEmpty()?0:nativeElasticStretchPenalty(elasticBudget(m),o.elasticStretchPenaltyWeight);}
struct BridgeUse
{
    std::size_t bridgeIndex = 0, entryIndex = 0;
    juce::String bridgeId;
    double cost = 0;
    bool completeSyllableCvvc = false;
};
struct Step
{
    std::size_t start = 0, count = 0, candidateIndex = 0;
    juce::String candidateId;
    std::vector<std::size_t> entryIndices;
    double cost = 0; // node + incoming seam + actual optional bridge
    std::optional<BridgeUse> incomingBridge;
};
struct Uncovered
{
    std::size_t noteIndex = 0;
    juce::String noteId, reason;
    bool barrier = false; // intentional non-sung barrier, not missing material
};
struct Diagnostic { juce::String id, reason; bool bridge = false; };
struct Plan
{
    std::vector<Step> steps;
    std::vector<Uncovered> uncovered;
    std::vector<Diagnostic> diagnostics;
    double totalCost = 0;
    bool optimalWithinRetainedCandidates = false, approximate = false;
    bool ready = false, cancelled = false, tooComplex = false, malformed = false;
    bool diagnosticsTruncated = false;
    std::size_t retainedCandidateCount = 0, evaluatedEdges = 0;
    juce::String error;
    juce::String qualityEpoch;
};
using Cancel = std::function<bool()>;

inline bool isBarrier(const ScoreNote& note)
{
    const auto special = [](const juce::String& value)
    {
        const auto text = value.trim();
        return text.equalsIgnoreCase("rest") || text.equalsIgnoreCase("SP") || text.equalsIgnoreCase("AP")
            || text.equalsIgnoreCase("EP") || text.equalsIgnoreCase("GS") || text.equalsIgnoreCase("cl")
            || text.equalsIgnoreCase("sil") || text.equalsIgnoreCase("br");
    };
    return note.barrier || special(note.label) || special(note.currentConsonant) || special(note.currentVowel);
}

namespace detail
{
inline bool finiteOptional(const std::optional<double>& value)
{ return !value || std::isfinite(*value); }
inline bool validMetrics(const Metrics& m, const Options& o)
{
    if (!std::isfinite(m.durationSeconds) || m.durationSeconds <= 0
        || !finiteOptional(m.toneMidi) || !finiteOptional(m.quality) || !finiteOptional(m.stableSeconds)
        || !finiteOptional(m.phoneticClarity) || (m.phoneticClarity&&(*m.phoneticClarity<0||*m.phoneticClarity>1))
        || !finiteOptional(m.sourceElasticSeconds) || (m.sourceElasticSeconds&&*m.sourceElasticSeconds<0)
        || !finiteOptional(m.targetElasticSeconds) || (m.targetElasticSeconds&&*m.targetElasticSeconds<0)
        || !finiteOptional(m.annotatedPitchSpanSemitones) || !finiteOptional(m.measuredPitchSpreadSemitones)
        || (m.annotatedPitchSpanSemitones && (*m.annotatedPitchSpanSemitones < 0 || *m.annotatedPitchSpanSemitones > 127))
        || (m.measuredPitchSpreadSemitones && (*m.measuredPitchSpreadSemitones < 0 || *m.measuredPitchSpreadSemitones > 127))
        || (m.toneMidi && (*m.toneMidi < 0 || *m.toneMidi > 127))
        || (m.quality && (*m.quality < 0 || *m.quality > 1))
        || (m.stableSeconds && *m.stableSeconds < 0) || m.riskFlags.size() > o.maxMetrics
        ||int(m.musicalCapability.capability)<0||int(m.musicalCapability.capability)>int(MusicalSourceCapability::incompatible)
        ||int(m.musicalCapability.reason)<0||int(m.musicalCapability.reason)>int(MusicalCapabilityReason::supportedHeldBody)
        ||!finiteOptional(m.musicalCapability.slowBaselineExcursionSemitones)||!finiteOptional(m.musicalCapability.substantiveSourcePitchSpanSemitones)) return false;
    if(!finiteOptional(m.usableSourceSeconds)||(m.usableSourceSeconds&&*m.usableSourceSeconds<0))return false;
    const auto& body=m.audibleBody;
    if(body.known&&(!std::isfinite(body.domainSeconds)||body.domainSeconds<=0
        ||!std::isfinite(body.activeSeconds)||body.activeSeconds<0||body.activeSeconds>body.domainSeconds+1.e-6
        ||!std::isfinite(body.stableSeconds)||body.stableSeconds<0||body.stableSeconds>body.domainSeconds+1.e-6
        ||!std::isfinite(body.activeFraction)||body.activeFraction<0||body.activeFraction>1.000001))return false;
    const auto& support=m.pitchSupport;
    if(!finiteOptional(m.targetElasticTailSeconds)||(m.targetElasticTailSeconds&&*m.targetElasticTailSeconds<0)
        ||int(support.status)<0||int(support.status)>int(NativePitchSupportStatus::insufficient)
        ||!finiteOptional(support.voicedFraction)||!finiteOptional(support.unvoicedFraction)||!finiteOptional(support.longestUnvoicedSeconds)
        ||!finiteOptional(support.detrendedResidualCents)||!finiteOptional(support.slowDriftCents)
        ||!std::isfinite(support.coveredSeconds)||support.coveredSeconds<0
        ||(support.voicedFraction&&(*support.voicedFraction<0||*support.voicedFraction>1))
        ||(support.unvoicedFraction&&(*support.unvoicedFraction<0||*support.unvoicedFraction>1))
        ||(support.longestUnvoicedSeconds&&*support.longestUnvoicedSeconds<0)
        ||(support.detrendedResidualCents&&*support.detrendedResidualCents<0)||(support.slowDriftCents&&*support.slowDriftCents<0))return false;
    const bool measured=support.status==NativePitchSupportStatus::measured,uv=support.status==NativePitchSupportStatus::fullUV;
    if((measured||uv)&&(!support.voicedFraction||!support.unvoicedFraction||!support.longestUnvoicedSeconds))return false;
    if(measured&&(!support.detrendedResidualCents||!support.slowDriftCents))return false;
    if(uv&&(*support.voicedFraction!=0||*support.unvoicedFraction!=1||support.detrendedResidualCents||support.slowDriftCents))return false;
    if(!measured&&!uv&&(support.voicedFraction||support.unvoicedFraction||support.longestUnvoicedSeconds||support.detrendedResidualCents||support.slowDriftCents))return false;
    if(m.articulation.known)
    {
        const auto& a=m.articulation;
        for(const auto value:{a.targetVSeconds,a.longestTargetVSeconds,a.targetSupportSeconds,a.longestTargetSupportSeconds,
            a.targetKernelSeconds,a.longestTargetKernelSeconds,a.requiredTargetVSeconds,a.shortfallSeconds})
            if(!std::isfinite(value)||value<0)return false;
        if(a.longestTargetVSeconds>a.targetVSeconds+1.e-9||a.longestTargetSupportSeconds>a.targetSupportSeconds+1.e-9
            ||a.longestTargetKernelSeconds>a.targetKernelSeconds+1.e-9)return false;
    }
    for (const auto& flag : m.riskFlags) if (static_cast<std::size_t>(flag.length()) > o.maxStringLength) return false;
    return true;
}
inline bool unreliableContext(const Metrics& m)
{
    for (const auto& flag : m.riskFlags)
        if (flag == "prefix_weak_periodicity" || flag == "stable_region_missing" || flag == "pitch_missing") return true;
    return false;
}
inline double score(const Metrics& m, double midi, double duration, const Options& o)
{
    double cost = m.toneMidi ? std::abs(*m.toneMidi - midi) * o.pitchWeight : o.unknownPitchPenalty;
    cost += std::abs(std::log(std::max(.005,m.sourceElasticSeconds.value_or(m.durationSeconds))) - std::log(std::max(.005,m.targetElasticSeconds.value_or(duration)))) * o.logDurationWeight;
    cost += m.stableSeconds ? std::max(0.0, std::min(duration, o.stableWindowSeconds) - *m.stableSeconds) / o.stableWindowSeconds : o.unknownStablePenalty;
    const auto clarity=m.phoneticClarity?m.phoneticClarity:m.quality;
    cost += clarity?(1-*clarity)*o.qualityWeight:o.unknownQualityPenalty;
    if(m.sourcePitchCompatibility)
    {
        if(m.annotatedPitchSpanSemitones)cost+=std::max(0.,*m.annotatedPitchSpanSemitones-o.allowedMeasuredSpread)*o.annotatedSpanWeight;
        if(m.measuredPitchSpreadSemitones)cost+=std::max(0.,*m.measuredPitchSpreadSemitones-o.allowedMeasuredSpread)*o.measuredSpreadWeight;
        // Smooth-material preference: penalise a recording whose own fast pitch
        // movement is steep. Weighted only when explicitly requested so every
        // existing policy keeps its exact ranking.
        if(o.preferSmoothMaterial)
        {
            if(m.measuredResidualSpreadSemitones)cost+=std::max(0.,*m.measuredResidualSpreadSemitones-o.allowedResidualSpread)*o.residualSpreadWeight;
            if(m.measuredResidualSlopeSemitonesPerSecond)cost+=std::max(0.,*m.measuredResidualSlopeSemitonesPerSecond-o.allowedResidualSlope)*o.residualSlopeWeight;
        }
        if(m.unknownMeasuredPitch)cost+=o.unknownCompatibilityPenalty;
    }
    return cost+stretchRisk(m,o)+measuredSupportRisk(m,o)+std::min(o.riskCap,static_cast<double>(m.riskFlags.size())*o.riskWeight);
}
inline bool real(Kind kind) { return kind == Kind::VCV || kind == Kind::VV; }
}

// Shared metric authority for bounded candidate generation; the adapter must
// disclose any pre-pruning, because local cost does not prove global optimality.
inline RecommendationCost metricRecommendation(const Metrics& m,double midi,double duration,const Options& o={})
{
    const auto known=m.phoneticClarity?m.phoneticClarity:m.quality;
    // Ordering risk is NOT a phonetic-clarity measurement. Convex stretch and
    // measured F0/UV support share this leading risk dimension so a short but
    // flat source cannot buy extreme stretching via a later lexicographic tier.
    const auto clarity=(known?(1-*known)*o.qualityWeight:o.unknownQualityPenalty)+stretchRisk(m,o)+measuredSupportRisk(m,o);
    const auto elastic=m.usableSourceSeconds
        ?nativeMaterialEffectiveLengthCost(*m.usableSourceSeconds,m.targetElasticSeconds.value_or(duration),o.logDurationWeight)
        :std::abs(std::log(std::max(.005,m.sourceElasticSeconds.value_or(m.durationSeconds)))
            -std::log(std::max(.005,m.targetElasticSeconds.value_or(duration))))*o.logDurationWeight;
    const auto scalar=detail::score(m,midi,duration,o);
    const bool unknownPitch=!m.toneMidi||!m.sourcePitchCompatibility||m.unknownMeasuredPitch;
    const auto pitch=m.toneMidi?std::abs(*m.toneMidi-midi)*o.pitchWeight:0.;
    // Missing measured pitch is uncertainty, never a fabricated near-unison.
    // A conservative octave-equivalent prior avoids the old 3-cost ~=2st trap.
    const auto uncertainty=unknownPitch?std::max(o.unknownPitchPenalty,12.*o.pitchWeight):0.;
    double fit=pitch+uncertainty+elastic+stretchRisk(m,o);
    if(o.penaliseCompressedVowels&&m.articulation.known&&m.targetElasticSeconds&&m.sourceElasticSeconds
        &&*m.targetElasticSeconds>0.&&*m.sourceElasticSeconds>0.)
    {
        // Use the selected clock, not recording duration. At 6:1 charge
        // eight fit units; retain the existing ranking up through 3:1.
        const double excess=std::clamp(std::log2(*m.sourceElasticSeconds / *m.targetElasticSeconds / 3.),0.,1.5);
        fit+=8.*excess*excess;
    }
    RecommendationCost result{clarity,elastic,scalar-clarity-elastic,fit};
    if(o.qualityEpoch.isNotEmpty()&&m.articulation.known&&!m.articulation.usable())result.articulationShortfall=1;
    if(m.audibleBody.known)
    {
        const auto& body=m.audibleBody;
        // A measured mostly-quiet or <30 ms usable body cannot win solely by
        // pitch/duration fit. These soft tiers are not a neural clarity claim.
        result.materialSupport=body.activeFraction<.70?2.:body.stableSeconds<.030?1.:0.;
    }
    return result;
}
// Fixed-endpoint bridge reduction must use exactly the increment that the final
// state ranking consumes; neither a scalar proxy nor different overrun priority
// can safely discard alternative donor recordings.
inline RecommendationCost bridgeSelectionRank(const Metrics& bridge,const Metrics& right,
    double leftMidi,double rightMidi,double fixed,double rightDuration,const Options& o)
{
    auto rank=metricRecommendation(bridge,leftMidi,fixed,o);
    rank.clarity=std::max(0.,rank.clarity-metricRecommendation(right,rightMidi,rightDuration,o).clarity);
    rank.duration=bridge.usableSourceSeconds?rank.duration:0.;
    rank.fit=rank.duration; // final state adds effective donor-V length, not double pitch charge
    return rank;
}
inline bool bridgeSelectionLess(const RecommendationCost& a,bool overrunA,double scalarA,const juce::String& idA,
    const RecommendationCost& b,bool overrunB,double scalarB,const juce::String& idB,const Options& o)
{
    if(a.materialSupport!=b.materialSupport)return a.materialSupport<b.materialSupport;
    if(o.qualityEpoch.isNotEmpty())
    {
        if(a.fit!=b.fit)return a.fit<b.fit;
        if(a.clarity+a.duration!=b.clarity+b.duration)return a.clarity+a.duration<b.clarity+b.duration;
        if(overrunA!=overrunB)return !overrunA;
    }
    if(o.clarityDurationFirst&&a.clarity!=b.clarity)return a.clarity<b.clarity;
    if(scalarA!=scalarB)return scalarA<scalarB;return idA<idB;
}
// Explicit manual replacement key: no automatic quality, capability or convex
// stretch policy; only source pitch distance and actual-or-annotated V length.
inline RecommendationCost pitchDurationRecommendation(const Metrics& m,double midi,double duration,const Options& o={})
{
    const auto pitch=m.toneMidi?std::abs(*m.toneMidi-midi)*o.pitchWeight:std::max(o.unknownPitchPenalty,12.*o.pitchWeight);
    const auto length=std::abs(std::log(std::max(.005,m.sourceElasticSeconds.value_or(m.durationSeconds)))
        -std::log(std::max(.005,m.targetElasticSeconds.value_or(duration))))*o.logDurationWeight;
    return {0,length,pitch,pitch+length};
}
inline double metricCost(const Metrics& metrics,double midi,double duration,const Options& options={})
{ return detail::score(metrics,midi,duration,options); }

// Coverage is the primary objective (fewest uncovered sung notes), then total
// weighted cost; thus a very high pitch cost cannot silently manufacture holes.
// The DAG state is (next score position, LAST CANDIDATE), not a scalar dp[i].
// A hole/barrier has its own reset state; context cannot cross it. Future costs
// depend only on this last state, so merging paths ending at the SAME candidate
// is valid. All retained candidates and admitted bridge alternatives are searched.
inline Plan plan(const std::vector<ScoreNote>& notes, const std::vector<Candidate>& candidates,
                 const std::vector<BridgeCandidate>& bridges, std::size_t catalogueSize,
                 const Options& options = {}, Cancel cancel = {})
{
    const auto& o = options;
    Plan out;out.qualityEpoch=o.qualityEpoch;
    const auto stopped = [&]()
    {
        if (cancel && cancel())
        {
            out.cancelled = true; out.ready = false; out.optimalWithinRetainedCandidates = false;
            out.steps.clear(); out.uncovered.clear(); out.totalCost = 0; out.error = "Planning cancelled"; return true;
        }
        return false;
    };
    const auto complex = [&](const char* reason) { out.tooComplex = true; out.error = reason; };
    const auto diag = [&](const juce::String& id, const juce::String& reason, bool bridge = false)
    {
        if (out.diagnostics.size() < o.maxDiagnostics) out.diagnostics.push_back({id, reason, bridge});
        else out.diagnosticsTruncated = true;
    };
    const auto bad = [&](const char* reason) { out.malformed = true; out.error = reason; };
    if (stopped()) return out;
    if (notes.size() > o.maxNotes || candidates.size() > o.maxCandidates || bridges.size() > o.maxBridges)
    { complex("Input size cap exceeded; reduce the score/material range"); return out; }
    for (const double value : {o.pitchWeight, o.previousPitchWeight, o.logDurationWeight, o.stableWindowSeconds,
         o.qualityWeight, o.riskWeight, o.riskCap, o.unknownPitchPenalty, o.unknownQualityPenalty, o.unknownStablePenalty,
         o.continuityBonus, o.sourceSwitchPenalty, o.seamPenalty, o.unbridgedConsonantPenalty, o.bridgePenalty,
         o.realContextMinimumQuality, o.realContextMinimumStable, o.realContextMaximumPitchDistance,
         o.realContextMaximumDurationRatio, o.touchToleranceSeconds,
         o.annotatedSpanWeight,o.measuredSpreadWeight,o.allowedMeasuredSpread,o.unknownCompatibilityPenalty,
         o.continuityFitTolerance})
        if (!std::isfinite(value) || value < 0) { bad("Non-finite or negative planner option"); return out; }
    if (o.unknownPitchPenalty <= 0 || o.unknownQualityPenalty <= 0 || o.unknownStablePenalty <= 0
        || o.stableWindowSeconds <= 0 || o.realContextMinimumQuality > 1 || o.realContextMaximumDurationRatio < 1)
    { bad("Invalid unknown-metric penalties or real-context thresholds"); return out; }
    juce::String policyError;if(!validateNativeAutomaticQualityPolicy(qualityPolicy(o),policyError)){bad(policyError.toRawUTF8());return out;}
    if(o.qualityEpoch.isNotEmpty())for(const double value:{o.elasticStretchPenaltyWeight,o.pitchSupportWeight,o.unvoicedRunWeight,o.detrendedResidualWeight,o.slowDriftWeight,o.unknownPitchSupportPenalty})
        if(!std::isfinite(value)||value<0){bad("Invalid measured-support/stretch penalty weight");return out;}
    const auto stringOk = [&](const juce::String& s) { return static_cast<std::size_t>(s.length()) <= o.maxStringLength; };
    std::set<juce::String> noteIds;
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        if (stopped()) return out;
        const auto& n = notes[i];
        if (n.id.isEmpty() || !noteIds.insert(n.id).second || !stringOk(n.id) || !stringOk(n.label)
            || !stringOk(n.previousVowel) || !stringOk(n.currentConsonant) || !stringOk(n.currentVowel)||!stringOk(n.unavailableReason)
            ||int(n.musicalIntent)<0||int(n.musicalIntent)>int(MusicalSourceIntent::vowelRelease)
            || !std::isfinite(n.startSeconds) || !std::isfinite(n.durationSeconds) || n.durationSeconds <= 0
            || !std::isfinite(n.startSeconds + n.durationSeconds) || !std::isfinite(n.midi) || (!isBarrier(n) && (n.midi < 0 || n.midi > 127))
            || (i && n.startSeconds < notes[i - 1].startSeconds))
        { bad("Invalid/non-finite/duplicate or unordered score note"); return out; }
    }
    if (notes.empty()) { out.optimalWithinRetainedCandidates = true; out.error = "No score notes"; return out; }
    std::size_t budget = 0;
    const auto charge = [&](std::size_t amount)
    { if (amount > o.maxMetrics - budget) { complex("Candidate metadata cap exceeded"); return false; } budget += amount; return true; };
    std::map<juce::String, std::size_t> idCounts, bridgeIdCounts;
    for (const auto& c : candidates)
    {
        if (stopped()) return out;
        if (!stringOk(c.id)) { bad("Oversized candidate ID"); return out; }
        if (!charge(c.perNote.size()) || !charge(c.entryIndices.size()) || !charge(c.continuousPredecessorIds.size())) return out;
        for (const auto& m : c.perNote) if (!charge(m.riskFlags.size())) return out;
        ++idCounts[c.id];
    }
    for (const auto& b : bridges)
    {
        if (stopped()) return out;
        if (!stringOk(b.id)) { bad("Oversized bridge ID"); return out; }
        if (!charge(b.metrics.riskFlags.size()) || !charge(b.compatibleRightCandidateIds.size())) return out;
        ++bridgeIdCounts[b.id];
    }
    struct Retained { std::size_t original; double cost; RecommendationCost rank; };
    std::vector<Retained> retained;
    std::vector<juce::String> missingReason(notes.size(), "No matching material candidate");
    std::vector<bool> stretchRejected(notes.size(),false),canCover(notes.size(),false);
    for(std::size_t i=0;i<notes.size();++i)if(!notes[i].unavailableReason.isEmpty())missingReason[i]=notes[i].unavailableReason;
    const auto touching = [&](std::size_t a, std::size_t b)
    { return !notes[a].breakAfter && std::abs(notes[a].startSeconds + notes[a].durationSeconds - notes[b].startSeconds) <= o.touchToleranceSeconds; };
    for (std::size_t ci = 0; ci < candidates.size(); ++ci)
    {
        if (stopped()) return out;
        const auto& c = candidates[ci];
        juce::String why;
        const int kind = static_cast<int>(c.kind);
        if (c.id.isEmpty() || idCounts[c.id] != 1 || kind < 0 || kind > static_cast<int>(Kind::Chain)
            || c.sourceIdentity.isEmpty() || !stringOk(c.sourceIdentity) || !stringOk(c.previousVowel)
            || !stringOk(c.leadingConsonant) || !stringOk(c.nucleusVowel) || !stringOk(c.trailingVowel)
            || c.firstNote >= notes.size() || !c.noteCount || c.noteCount > notes.size() - c.firstNote
            || c.entryIndices.size() != c.noteCount || c.perNote.size() != c.noteCount
            || (c.kind == Kind::Chain ? c.noteCount < 2 : c.noteCount != 1)
            || (c.requiresIncomingBridge && !c.acceptsIncomingBridge)
            || (c.acceptsIncomingBridge && c.kind != Kind::CV && c.kind != Kind::Chain)
            || !std::isfinite(c.leadSeconds) || c.leadSeconds < 0 || !std::isfinite(c.approvedMaxLead) || c.approvedMaxLead < 0
            || !detail::finiteOptional(c.previousToneMidi) || (c.previousToneMidi && (*c.previousToneMidi < 0 || *c.previousToneMidi > 127)))
            why = "Invalid candidate structure/identity/non-finite metadata";
        if (why.isEmpty())
        {
            if (!c.geometryVerified) why = "Candidate lacks approved native source-clock geometry";
            else if (c.kind == Kind::Chain && !c.chainVerified) why = "Chain lacks Catalog.matchSequences proof";
            else if (!detail::real(c.kind) && c.previousVowel.isNotEmpty()) why = "Non-context kind carries a preceding vowel";
            else if (detail::real(c.kind) && (c.previousVowel.isEmpty() || c.nucleusVowel.isEmpty() || c.trailingVowel.isEmpty()
                     || (c.kind == Kind::VCV && c.leadingConsonant.isEmpty()) || (c.kind == Kind::VV && c.leadingConsonant.isNotEmpty())
                     || !c.sourceContextKnown || !c.contextVerified
                     || !c.geometryVerified || c.leadSeconds <= 0 || c.leadSeconds > c.approvedMaxLead + o.touchToleranceSeconds))
                why = "Real context lacks reliable source/lead/geometry proof";
            for (const auto& id : c.continuousPredecessorIds) if (!stringOk(id)) why = "Oversized continuity identity";
        }
        double cost = 0;RecommendationCost rank;
        if (why.isEmpty()) for (std::size_t j = 0; j < c.noteCount; ++j)
        {
            const auto ni = c.firstNote + j;
            const auto& m = c.perNote[j];
            if (c.entryIndices[j] >= catalogueSize || !detail::validMetrics(m, o)) { why = "Invalid entry index/non-finite metrics"; break; }
            if(!qualityEligible(m,o)){why="stretchLimit";stretchRejected[ni]=true;break;}
            if(o.qualityEpoch.isNotEmpty()&&c.kind==Kind::Chain&&m.articulation.known&&!m.articulation.usable())
            {why="articulationBudget: shared source leaves insufficient contiguous V/support for member "+notes[ni].id+"; independent candidates retained";break;}
            if (m.unsafe) { why = "Hard unsafe material excluded (no fallback)"; break; }
            if(!musicalSourceEligible(notes[ni].musicalIntent,m.musicalCapability))
            {why="Known retained-held musical-intent mismatch (source remains available for explicit expressive review): "+juce::String(musicalCapabilityReasonName(m.musicalCapability.reason));break;}
            if (isBarrier(notes[ni]) || (j && !touching(ni - 1, ni))) { why = "Candidate crosses score barrier/gap/release"; break; }
            if (notes[ni].extend && (c.kind != Kind::CV || c.noteCount != 1 || !c.sourceContextKnown
                || c.leadingConsonant.isNotEmpty() || c.nucleusVowel.isEmpty() || c.requiresIncomingBridge || c.acceptsIncomingBridge))
            { why = "Extender requires a known pure-vowel source without a new consonant or bridge"; break; }
            if (detail::real(c.kind))
            {
                const auto ratio = std::max(m.durationSeconds / notes[ni].durationSeconds, notes[ni].durationSeconds / m.durationSeconds);
                // Physical context/lead proof above is mandatory. Missing
                // acoustic review stays UNKNOWN in cost, never fabricated good
                // and never a DS-only prerequisite for ordinary annotated banks.
                if (detail::unreliableContext(m)
                    || (m.quality && *m.quality < o.realContextMinimumQuality)
                    || (m.stableSeconds && *m.stableSeconds < o.realContextMinimumStable)
                    || (m.toneMidi && std::abs(*m.toneMidi - notes[ni].midi) > o.realContextMaximumPitchDistance)
                    || ratio > o.realContextMaximumDurationRatio)
                { why = "Real context fails known pitch/quality/stability/duration safety gates"; break; }
            }
            cost += detail::score(m, notes[ni].midi, notes[ni].durationSeconds, o);
            rank+=metricRecommendation(m,notes[ni].midi,notes[ni].durationSeconds,o);
            // A long sustain with neither periodic support nor a stable energy
            // floor is not interchangeable with a sustained vowel. Preserve
            // intentional devoicing, unmeasured material and last-resort coverage.
            if(o.rankDecayingVowels&&notes[ni].devoicingStrength==0&&m.audibleBody.known
                &&m.pitchSupport.voicedFraction&&*m.pitchSupport.voicedFraction<.1
                &&m.targetElasticSeconds&&*m.targetElasticSeconds>=.12
                &&m.audibleBody.trailingQuietSeconds>=.015
                &&m.audibleBody.stableSeconds<*m.targetElasticSeconds*.5)
                rank.materialSupport+=1.;
            // Japanese devocalisation affinity: prefer material whose MEASURED
            // vowel voicing matches the phrase context (です/ます/すき).
            rank.devoice+=nativeDevoicingAffinity(static_cast<JapaneseDevoicingStrength>(notes[ni].devoicingStrength),
                                                  m.pitchSupport.voicedFraction);
        }
        if (why.isEmpty())
        {
            const auto bonus=o.continuityBonus*static_cast<double>(c.noteCount-1);
            cost-=bonus;rank.suitability-=bonus;
            // Only credit an actual internal edge with supported vowels on
            // both sides. Never promote a chain across a gap or a hard gate.
            if(o.preferMatchedChains&&o.automaticContinuity&&c.chainVerified&&c.kind==Kind::Chain)
            {
                const auto fits=[&](std::size_t j){
                    const auto& m=c.perNote[j];
                    const auto ratio=nativeElasticStretchRatio(elasticBudget(m));
                    return ratio&&*ratio>=1./3.&&*ratio<=2.&&m.articulation.known&&m.articulation.usable()
                        &&m.toneMidi&&std::abs(*m.toneMidi-notes[c.firstNote+j].midi)<=6.;
                };
                for(std::size_t j=1;j<c.noteCount;++j)
                    if(fits(j-1)&&fits(j))rank.fit-=o.continuityBonus;
            }
            if (!std::isfinite(cost)) why = "Non-finite aggregate candidate cost";
            else if(o.qualityEpoch.isNotEmpty()&&!std::isfinite(rank.fit))why="Non-finite fit ordering projection";
        }
        if (why.isNotEmpty())
        {
            diag(c.id, why);
            if (c.firstNote < notes.size())
            {
                const auto span = c.noteCount && c.perNote.size() == c.noteCount && c.noteCount <= notes.size() - c.firstNote ? c.noteCount : std::size_t{1};
                for (std::size_t j = 0; j < span; ++j) missingReason[c.firstNote + j] = "Matching candidate rejected: " + why;
            }
        }
        else retained.push_back({ci,cost,rank});
    }
    if (o.topKPerPositionAndKind && retained.size() > o.exactCandidateThreshold)
    {
        std::sort(retained.begin(), retained.end(), [&](const auto& a, const auto& b)
        { if(o.qualityEpoch.isNotEmpty()&&candidates[a.original].incomingReachability!=candidates[b.original].incomingReachability)
                return candidates[a.original].incomingReachability<candidates[b.original].incomingReachability;
              if(a.rank.articulationShortfall!=b.rank.articulationShortfall)return a.rank.articulationShortfall<b.rank.articulationShortfall;
              if(a.rank.materialSupport!=b.rank.materialSupport)return a.rank.materialSupport<b.rank.materialSupport;
               if(o.qualityEpoch.isNotEmpty()&&a.rank.fit!=b.rank.fit)return a.rank.fit<b.rank.fit;
               if(o.qualityEpoch.isNotEmpty()&&candidates[a.original].incomingOverrunRequired!=candidates[b.original].incomingOverrunRequired&&(a.rank.clarity+a.rank.duration)==(b.rank.clarity+b.rank.duration))
                  return !candidates[a.original].incomingOverrunRequired;
              if(o.clarityDurationFirst&&!recommendationEqual(a.rank,b.rank,o.qualityEpoch.isNotEmpty()))return recommendationLess(a.rank,b.rank,o.qualityEpoch.isNotEmpty());
          return a.cost!=b.cost?a.cost<b.cost:candidates[a.original].id<candidates[b.original].id; });
        // Full CV and bridge-required vowel bodies are different reachability
        // classes even though both are Kind::CV. Keep a Top-K lane for each, and
        // keep a lane for every incoming-reachability class so a cheap ordering
        // pass can never let a bridge-blocked candidate evict a reachable one.
        // Chain-length pruning remains explicitly approximate (no exact claim).
        std::map<std::tuple<std::size_t, int, std::size_t, bool, int>, std::size_t> counts;
        std::vector<Retained> keep;
        const auto laneCapacity = o.reachabilityLaneCapacity ? o.reachabilityLaneCapacity : o.topKPerPositionAndKind;
        for (const auto& r : retained)
        {
            if (stopped()) return out;
            const auto& c = candidates[r.original];
            if (counts[{c.firstNote, static_cast<int>(c.kind), c.noteCount, c.requiresIncomingBridge,
                        o.qualityEpoch.isNotEmpty() ? c.incomingReachability : 0}]++ < laneCapacity) keep.push_back(r);
            else { out.approximate = true; diag(c.id, "Top-K local-cost pruning: approximate, not absolute global optimum"); }
        }
        retained = std::move(keep);
    }
    std::sort(retained.begin(), retained.end(), [&](const auto& a, const auto& b) { return candidates[a.original].id < candidates[b.original].id; });
    out.retainedCandidateCount = retained.size();
    for(const auto& item:retained){const auto& c=candidates[item.original];for(std::size_t j=0;j<c.noteCount;++j)canCover[c.firstNote+j]=true;}
    // Geometry approval is scoped to an EXACT endpoint candidate pair. Do not
    // rescan every bridge at a note position for every unrelated DP pair.
    std::map<std::pair<juce::String, juce::String>, std::vector<std::size_t>> bridgesForPair;
    for (std::size_t bi = 0; bi < bridges.size(); ++bi)
    {
        if (stopped()) return out;
        const auto& b = bridges[bi];
        juce::String why;
        if (b.id.isEmpty() || bridgeIdCounts[b.id] != 1 || !stringOk(b.sourceIdentity) || b.sourceIdentity.isEmpty()
            || !stringOk(b.previousVowel) || !stringOk(b.currentConsonant) || !stringOk(b.previousCandidateId) || !stringOk(b.currentCandidateId)
            || b.firstNote == 0 || b.firstNote >= notes.size() || b.entryIndex >= catalogueSize
            || b.previousVowel.isEmpty() || b.currentConsonant.isEmpty() || b.previousCandidateId.isEmpty() || b.currentCandidateId.isEmpty()
            || !std::isfinite(b.sourceBeginSeconds) || !std::isfinite(b.sourceEndSeconds) || b.sourceBeginSeconds < 0 || b.sourceEndSeconds <= b.sourceBeginSeconds
            || !std::isfinite(b.fixedSeconds) || b.fixedSeconds <= 0 || !std::isfinite(b.approvedMaxLead) || b.approvedMaxLead < 0
            || !detail::validMetrics(b.metrics, o)) why = "Invalid bridge structure/source identity/non-finite metrics";
        else if (b.metrics.unsafe) why = "Hard unsafe bridge excluded (no fallback)";
        else if (!b.contextVerified || !b.geometryVerified || !b.noDuplicateRelease || b.fixedSeconds > b.approvedMaxLead + o.touchToleranceSeconds)
            why = "Bridge available for review only: source context/geometry/single-release not proved";
        else if (idCounts[b.previousCandidateId] != 1 || idCounts[b.currentCandidateId] != 1)
            why = "Bridge geometry references missing/ambiguous candidate IDs";
        for (const auto& id : b.compatibleRightCandidateIds) if (!stringOk(id)) why = "Oversized bridge compatibility identity";
        if (why.isNotEmpty()) diag(b.id, why, true);
        else bridgesForPair[{b.previousCandidateId, b.currentCandidateId}].push_back(bi);
    }
    for (auto& [pair, group] : bridgesForPair)
    { juce::ignoreUnused(pair); std::sort(group.begin(), group.end(), [&](auto a, auto b) { return bridges[a].id < bridges[b].id; }); }
    constexpr auto none = std::numeric_limits<std::size_t>::max();
    struct State
    {
        bool reached = false;
        std::size_t holes = 0, parent = std::numeric_limits<std::size_t>::max(),
                    retained = std::numeric_limits<std::size_t>::max(), gapNote = std::numeric_limits<std::size_t>::max(),
                    bridge = std::numeric_limits<std::size_t>::max();
        double cost = 0, increment = 0, bridgeCost = 0;RecommendationCost rank;
        std::size_t nonContext = 0, cvOnly = 0; // capability deficits, after coverage/eligibility
        std::size_t uncoveredJunctions=0;
        std::size_t continuousEdges=0; // only already-proved physical non-full-cut source joins
        std::size_t prefixOverruns=0; // prefer a fully budgeted route before a bounded-overrun alternative
    };
    // ONE authority for both DP relaxation and final-state selection. Coverage
    // remains first; active policy uses fit (including pitch) before ALL source
    // continuity/capability rewards. Empty epoch preserves the legacy ordering.
    const auto stateLess=[&](const State& a,const State& b)
    {
        if(a.holes!=b.holes)return a.holes<b.holes;
        if(a.rank.articulationShortfall!=b.rank.articulationShortfall)return a.rank.articulationShortfall<b.rank.articulationShortfall;
        if(o.preferCoveredConsonantJunctions&&a.uncoveredJunctions!=b.uncoveredJunctions)
            return a.uncoveredJunctions<b.uncoveredJunctions;
        if(a.rank.materialSupport!=b.rank.materialSupport)return a.rank.materialSupport<b.rank.materialSupport;
        if(o.qualityEpoch.isNotEmpty())
        {
            // Same-recording continuity keeps a consonant and its vowel naturally
            // coarticulated (the UTAU CV/VC strength). Prefer it whenever the fit
            // is CLOSE, not only identical, but never when the match is clearly
            // worse: a whole tolerance band must separate the two fits first.
            const auto bandFor=[&](double fit)
            {return std::floor(fit/std::max(1.e-9,o.continuityFitTolerance));};
            const auto bandA=bandFor(a.rank.fit),bandB=bandFor(b.rank.fit);
            if(bandA!=bandB)return bandA<bandB;
            // Known Japanese UV affinity is local pronunciation evidence, not
            // absent audio. Continuity cannot override the appropriate mora.
            if(a.rank.devoice!=b.rank.devoice)return a.rank.devoice>b.rank.devoice;
            if((o.automaticContinuity||o.preferCapabilityTiers)&&a.continuousEdges!=b.continuousEdges)return a.continuousEdges>b.continuousEdges;
            if(a.rank.fit!=b.rank.fit)return a.rank.fit<b.rank.fit;
            const auto qualityA=a.rank.clarity+a.rank.duration,qualityB=b.rank.clarity+b.rank.duration;
            if(qualityA!=qualityB)return qualityA<qualityB;
            if(a.prefixOverruns!=b.prefixOverruns)return a.prefixOverruns<b.prefixOverruns;
        }
        const auto tierA=std::make_pair(a.nonContext,a.cvOnly),tierB=std::make_pair(b.nonContext,b.cvOnly);
        if(o.preferCapabilityTiers&&tierA!=tierB)return tierA<tierB;
        return o.clarityDurationFirst?recommendationLess(a.rank,b.rank,o.qualityEpoch.isNotEmpty()):a.cost<b.cost;
    };
    // One state for every candidate, one context-reset state at every position.
    std::vector<State> states(retained.size() + notes.size() + 1);
    const auto reset = [&](std::size_t position) { return retained.size() + position; };
    states[reset(0)].reached = true;
    std::vector<std::vector<std::size_t>> starts(notes.size()), ends(notes.size() + 1);
    ends[0].push_back(reset(0));
    for (std::size_t r = 0; r < retained.size(); ++r)
    {
        const auto& c = candidates[retained[r].original];
        starts[c.firstNote].push_back(r); ends[c.firstNote + c.noteCount].push_back(r);
        states[r].retained = r;
    }
    for (std::size_t i = 1; i <= notes.size(); ++i) ends[i].push_back(reset(i));
    std::size_t tieWork = 0;
    const auto pathKey = [&](std::size_t parent, const juce::String& action, const juce::String& bridge)
    {
        std::vector<std::pair<juce::String, juce::String>> key;
        key.push_back({action, bridge});
        while (parent != none && states[parent].parent != none)
        {
            if (++tieWork > o.maxTieBreakWork) { complex("Deterministic tie-break work cap exceeded"); break; }
            const auto& s = states[parent];
            key.push_back({s.retained != none ? candidates[retained[s.retained].original].id : juce::String("~hole:") + notes[s.gapNote].id,
                           s.bridge != none ? bridges[s.bridge].id : juce::String()});
            parent = s.parent;
        }
        std::reverse(key.begin(), key.end()); return key;
    };
    const auto update = [&](std::size_t target, std::size_t parent, std::size_t holes, double increment,
                            std::size_t bridge, double bridgeCost, std::size_t gapNote,RecommendationCost rankIncrement={},
                            std::size_t nonContextIncrement=0,std::size_t cvOnlyIncrement=0,std::size_t continuousIncrement=0,std::size_t overrunIncrement=0,std::size_t uncoveredJunctionIncrement=0)
    {
        auto& dest = states[target];
        auto cost = states[parent].cost + increment;auto rank=states[parent].rank;rank+=rankIncrement;
        if (!std::isfinite(cost))
        {
            // A disqualified/discontinuous route carries an infinite sentinel from
            // the material or bridge stage. Under the explicit coverage policy that
            // sentinel means "strongly dispreferred", never "mathematically
            // impossible": replace it with a large FINITE penalty so the DP stays
            // well-defined and the mora is still sung. Always disclosed, never
            // silently treated as a good route.
            if (!o.coverEveryScoredNote) { bad("Non-finite accumulated path cost"); return; }
            const auto finiteParent = std::isfinite(states[parent].cost) ? states[parent].cost : 0.;
            const auto finiteIncrement = std::isfinite(increment) ? increment : 0.;
            cost = finiteParent + finiteIncrement + 1.0e6;
            if (out.diagnostics.size() < o.maxDiagnostics)
                diag(notes[std::min(gapNote, notes.size() - 1)].id,
                    "Coverage policy accepted a route whose material/bridge cost was infinite; sung with a large finite penalty", false);
        }
        const auto nonContext=states[parent].nonContext+nonContextIncrement,cvOnly=states[parent].cvOnly+cvOnlyIncrement;
        const auto continuousEdges=states[parent].continuousEdges+continuousIncrement,prefixOverruns=states[parent].prefixOverruns+overrunIncrement;
        auto proposed=states[parent];proposed.holes=holes;proposed.cost=cost;proposed.rank=rank;
        proposed.nonContext=nonContext;proposed.cvOnly=cvOnly;proposed.continuousEdges=continuousEdges;proposed.prefixOverruns=prefixOverruns;
        proposed.uncoveredJunctions=states[parent].uncoveredJunctions+uncoveredJunctionIncrement;
        const auto lower=stateLess(proposed,dest),equal=!lower&&!stateLess(dest,proposed);
        bool better = !dest.reached || lower;
        if (!better && dest.reached && holes == dest.holes && equal)
        {
            const auto action = dest.retained != none ? candidates[retained[dest.retained].original].id : juce::String("~hole:") + notes[gapNote].id;
            better = pathKey(parent, action, bridge != none ? bridges[bridge].id : juce::String())
                   < pathKey(dest.parent, action, dest.bridge != none ? bridges[dest.bridge].id : juce::String());
        }
        if (better) { dest.reached = true; dest.holes = holes; dest.parent = parent; dest.cost = cost;dest.rank=rank;
            dest.increment = increment; dest.bridge = bridge; dest.bridgeCost = bridgeCost; dest.gapNote = gapNote;
            dest.nonContext=nonContext;dest.cvOnly=cvOnly;dest.continuousEdges=continuousEdges;dest.prefixOverruns=prefixOverruns;dest.uncoveredJunctions=proposed.uncoveredJunctions; }
    };
    const auto edge = [&]()
    {
        if (stopped()) return false;
        if (out.evaluatedEdges >= o.maxEdges) { complex("DP edge cap exceeded; reduce range or explicitly allow approximate Top-K"); return false; }
        ++out.evaluatedEdges; return true;
    };
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        if (stopped()) return out;
        for (const auto previousState : ends[i])
        {
            const auto prev = states[previousState]; // targets may reallocate no input or state references
            if (!prev.reached) continue;
            if (!edge()) return out;
            update(reset(i + 1), previousState, prev.holes + (isBarrier(notes[i]) ? 0 : 1), 0, none, 0, i);
            if (out.tooComplex || out.malformed) return out;
            if (isBarrier(notes[i])) continue;
            const Candidate* left = prev.retained != none ? &candidates[retained[prev.retained].original] : nullptr;
            const bool adjacent = left && i > 0 && touching(i - 1, i);
            const bool context = adjacent && left->sourceContextKnown && left->trailingVowel.isNotEmpty();
            for (const auto r : starts[i])
            {
                if (!edge()) return out;
                const auto& c = candidates[retained[r].original];
                if (notes[i].extend && (!context || left->trailingVowel != c.nucleusVowel
                    || (notes[i].currentVowel.isNotEmpty() && notes[i].currentVowel != c.nucleusVowel))) continue;
                if (c.kind == Kind::Start && context) continue;
                if (detail::real(c.kind) && (!context || left->trailingVowel != c.previousVowel
                    || (notes[i].previousVowel.isNotEmpty() && notes[i].previousVowel != c.previousVowel))) continue;
                const bool continuous = adjacent && !c.sameVowelBridgeFallback && left->sourceIdentity == c.sourceIdentity
                    && std::find(c.continuousPredecessorIds.begin(), c.continuousPredecessorIds.end(), left->id) != c.continuousPredecessorIds.end();
                // Unknown phones reset linguistic context, not the real audio
                // seam: do not reward missing metadata with a free source switch.
                double transition = adjacent ? (left->sourceIdentity == c.sourceIdentity ? 0 : o.sourceSwitchPenalty) + o.seamPenalty : 0;
                double bridgeCost = 0,bridgeClarityIncrement=0,bridgeSupportIncrement=0,bridgeEffectiveLengthIncrement=0;
                std::size_t bridge = none;
                if (context)
                {
                    const auto switchCost = left->sourceIdentity == c.sourceIdentity ? 0.0 : o.sourceSwitchPenalty;
                    transition = continuous ? -o.continuityBonus : switchCost + (detail::real(c.kind) ? 0 : o.seamPenalty);
                    if (detail::real(c.kind))
                    {
                        if (c.previousToneMidi) transition += std::abs(*c.previousToneMidi - notes[i - 1].midi) * o.previousPitchWeight;
                    }
                    else if (!continuous && (c.kind == Kind::CV || c.kind == Kind::Chain) && c.leadingConsonant.isNotEmpty())
                    {
                        transition += o.unbridgedConsonantPenalty;
                        // A bridge is an actual additional source, NOT a renamed
                        // VCV and NOT a discounted penalty without a bridge ref.
                        if (c.acceptsIncomingBridge) transition = std::numeric_limits<double>::infinity();
                        const auto pairBridges = c.acceptsIncomingBridge && c.sourceContextKnown
                            ? bridgesForPair.find({left->id, c.id}) : bridgesForPair.end();
                        if (pairBridges != bridgesForPair.end()) for (const auto bi : pairBridges->second)
                        {
                            if (!edge()) return out;
                            const auto& b = bridges[bi];
                            if (b.firstNote != i || b.previousCandidateId != left->id || b.currentCandidateId != c.id
                                || (!b.compatibleRightCandidateIds.empty() && std::find(b.compatibleRightCandidateIds.begin(), b.compatibleRightCandidateIds.end(), c.id) == b.compatibleRightCandidateIds.end())
                                || b.previousVowel != left->trailingVowel || b.currentConsonant != c.leadingConsonant
                                || (notes[i].currentConsonant.isNotEmpty() && b.currentConsonant != notes[i].currentConsonant)) continue;
                            const auto own = detail::score(b.metrics, notes[i - 1].midi, b.fixedSeconds, o) + o.bridgePenalty;
                            const auto seams = (left->sourceIdentity == b.sourceIdentity ? 0 : o.sourceSwitchPenalty)
                                             + (b.sourceIdentity == c.sourceIdentity ? 0 : o.sourceSwitchPenalty);
                            // A proved V->C bridge also preserves a real phonetic
                            // context, even though it switches physical recordings.
                            const auto proposed = own + seams - o.continuityBonus;
                            // Bridge and right body cover one score pronunciation:
                            // unknown clarity is not charged twice merely because
                            // its C and V come from two legitimate recordings.
                            const auto materialRank=bridgeSelectionRank(b.metrics,c.perNote.front(),notes[i-1].midi,notes[i].midi,b.fixedSeconds,notes[i].durationSeconds,o);
                            RecommendationCost previousRank;previousRank.clarity=bridgeClarityIncrement;previousRank.duration=previousRank.fit=bridgeEffectiveLengthIncrement;previousRank.materialSupport=bridgeSupportIncrement;
                            if(bridge==none||bridgeSelectionLess(materialRank,b.prefixBudgetOverrunSeconds>1.e-8,proposed,b.id,
                                previousRank,bridges[bridge].prefixBudgetOverrunSeconds>1.e-8,transition,bridges[bridge].id,o))
                            {transition=proposed;bridge=bi;bridgeCost=own;bridgeClarityIncrement=materialRank.clarity;bridgeSupportIncrement=materialRank.materialSupport;bridgeEffectiveLengthIncrement=materialRank.duration;}
                        }
                    }
                }
                // Automatic selection never buys a discontinuous CV seam with
                // a finite penalty. VCV/VV labels are not a substitute for the
                // selected real VC source and its Model virtual route either.
                // Only declared pure-V/+/release bodies have no new C to bridge.
                const bool pureVowel = c.kind == Kind::CV && c.sourceContextKnown
                    && c.leadingConsonant.isEmpty() && c.nucleusVowel.isNotEmpty()
                    && notes[i].currentConsonant.isEmpty();
                // A real VC bridge is required only when the junction genuinely
                // lacks C. A complete CV whose OWN pre-P lead already spans the
                // whole preceding score note carries that consonant itself, so
                // adding a VC would duplicate an attack that is already audible.
                // Scoped to the explicit coverage policy: the strict contract
                // (uncovered + prefixBudget diagnostic) is unchanged for callers
                // that do not opt in.
                const bool disclosedFullCvFallback = o.coverEveryScoredNote
                    && (c.kind==Kind::CV||c.kind==Kind::Chain)&&c.sourceContextKnown&&c.contextVerified
                    && !c.requiresIncomingBridge&&!c.sameVowelBridgeFallback
                    && c.leadingConsonant.isNotEmpty()&&c.leadingConsonant==notes[i].currentConsonant
                    && c.nucleusVowel.isNotEmpty()&&c.nucleusVowel==notes[i].currentVowel;
                const bool selfConsonantCoversJunction = disclosedFullCvFallback && adjacent && i > 0
                    && c.kind == Kind::CV && c.noteCount == 1
                    && std::isfinite(c.leadSeconds) && c.leadSeconds > 0
                    && std::isfinite(notes[i - 1].durationSeconds)
                    && c.leadSeconds + 1.e-9 >= notes[i - 1].durationSeconds;
                if (adjacent && !continuous && !pureVowel && !selfConsonantCoversJunction && bridge == none)
                {
                    if (!disclosedFullCvFallback)
                    {
                        const auto why = juce::String("Missing/unreachable real VC bridge for non-continuous boundary: ")
                            + left->id + " -> " + c.id + "; no CV/VCV/VV fallback";
                        if (missingReason[i] != why && out.diagnostics.size() < o.maxDiagnostics) diag(c.id, why, true);
                        missingReason[i] = why;
                        continue;
                    }
                    // Coverage policy: sing the complete CV without its redundant
                    // VC attack rather than leave the mora silent. Disclosed.
                    // The infinity above is the "prefer a real bridge" sentinel,
                    // not an impossibility; under this policy it becomes a large
                    // FINITE penalty so the DP stays well-defined.
                    if (!std::isfinite(transition))
                        transition = o.unbridgedConsonantPenalty + o.seamPenalty + o.sourceSwitchPenalty;
                    const auto why = juce::String("Covered without real VC bridge (coverage policy): ")
                        + left->id + " -> " + c.id + "; complete right CV carries the consonant";
                    if (out.diagnostics.size() < o.maxDiagnostics) diag(c.id, why, false);
                }
                if (c.requiresIncomingBridge && bridge == none) continue;
                if (selfConsonantCoversJunction && bridge == none && !continuous)
                {
                    const auto note=juce::String("Self-C junction [")+left->id+" -> "+c.id+"]: the complete right CV's own pre-P lead "
                        +juce::String(c.leadSeconds,6)+"s already spans the whole preceding score note ("
                        +juce::String(notes[i-1].durationSeconds,6)+"s); no redundant VC attack added";
                    if (out.diagnostics.size() < o.maxDiagnostics) diag(c.id, note, false);
                }
                auto incrementRank=retained[r].rank;incrementRank+={bridgeClarityIncrement,0,transition-bridgeClarityIncrement};
                 incrementRank.materialSupport+=bridgeSupportIncrement;
                 incrementRank.duration+=bridgeEffectiveLengthIncrement;incrementRank.fit+=bridgeEffectiveLengthIncrement;
                const bool contextTier=c.kind==Kind::Chain||detail::real(c.kind)||continuous;
                const auto nonContext=contextTier?std::size_t{0}:c.noteCount;
                const auto cvOnly=contextTier||bridge!=none?std::size_t{0}:c.noteCount;
                update(r,previousState,prev.holes,retained[r].cost+transition,bridge,bridgeCost,none,incrementRank,nonContext,cvOnly,
                    (c.kind==Kind::Chain?c.noteCount-1:0)+(continuous?1:0),bridge!=none&&bridges[bridge].prefixBudgetOverrunSeconds>1.e-8?1:0,
                    adjacent&&!continuous&&!pureVowel&&bridge==none&&notes[i].currentConsonant.isNotEmpty()?1:0);
                if (out.tooComplex || out.malformed) return out;
            }
        }
        // All reachable paths now share one predecessor. Reset only the
        // comparison coordinate, not totalCost, holes or the backtrace. Otherwise
        // floor((prefix + fit)/tolerance) lets a prior phrase move later ties.
        if(o.localFitBands&&isBarrier(notes[i]))states[reset(i+1)].rank.fit=0.;
    }
    const auto& pathLess=stateLess;
    std::size_t best = none;
    for (const auto s : ends[notes.size()]) if (states[s].reached)
    {
        if (best==none||pathLess(states[s],states[best]))best=s;
        else if(!pathLess(states[s],states[best])&&!pathLess(states[best],states[s]))
        {
            if (pathKey(s, {}, {}) < pathKey(best, {}, {})) best = s;
            if (out.tooComplex) return out;
        }
    }
    if (stopped()) return out;
    if (best == none) { out.error = "No reachable planning state"; return out; }
    out.totalCost = states[best].cost;
    const auto missing = states[best].holes;
    for (auto s = best; states[s].parent != none; s = states[s].parent)
    {
        if (stopped()) return out;
        const auto& state = states[s];
        if (state.retained != none)
        {
            const auto original = retained[state.retained].original;
            const auto& c = candidates[original];
            Step step; step.start = c.firstNote; step.count = c.noteCount; step.candidateIndex = original;
            step.candidateId = c.id; step.entryIndices = c.entryIndices; step.cost = state.increment;
            if (state.bridge != none) step.incomingBridge = BridgeUse{state.bridge, bridges[state.bridge].entryIndex, bridges[state.bridge].id, state.bridgeCost, bridges[state.bridge].completeSyllableCvvc};
            out.steps.push_back(std::move(step));
        }
        else
        {
            const auto ni = state.gapNote;
            const auto barrier = isBarrier(notes[ni]);
            auto why = barrier ? juce::String("Score rest/special barrier; context reset") : missingReason[ni];
            if(!barrier&&!canCover[ni]&&(stretchRejected[ni]||notes[ni].unavailableReason=="stretchLimit"))why="stretchLimit";
            else if(!barrier&&notes[ni].unavailableReason=="prefixBudget"&&canCover[ni])why="prefixBudget";
            else if (!barrier && !starts[ni].empty() && !why.startsWith("Missing/unreachable real VC"))
                why = "No context-feasible retained path covers this note; context reset";
            out.uncovered.push_back({ni, notes[ni].id, why, barrier});
        }
    }
    std::reverse(out.steps.begin(), out.steps.end()); std::reverse(out.uncovered.begin(), out.uncovered.end());
    for(std::size_t i=1;i<out.steps.size();++i)
    {
        const auto& previous=out.steps[i-1];const auto& current=out.steps[i];
        if(previous.start+previous.count!=current.start||!touching(current.start-1,current.start)||current.incomingBridge)continue;
        const auto& left=candidates[previous.candidateIndex];const auto& right=candidates[current.candidateIndex];
        const bool continuous=left.sourceIdentity==right.sourceIdentity
            &&std::find(right.continuousPredecessorIds.begin(),right.continuousPredecessorIds.end(),left.id)!=right.continuousPredecessorIds.end();
        if(!continuous)
        {
            const bool pureV=right.leadingConsonant.isEmpty()&&notes[current.start].currentConsonant.isEmpty();
            diag(right.id,pureV?"Explicit pure-V/extension/release exception: no new C and no guessed VC"
                :"Selected complete CV fallback without a proved VC junction; ordinary note is retained");
        }
    }
    out.optimalWithinRetainedCandidates = true;
    out.ready = !notes.empty() && (!o.allOrNone || missing == 0);
    if (missing) out.error = o.allOrNone ? "Uncovered score notes; all-or-none plan must not be committed" : "Partial coverage; uncovered sung notes require explicit empty-source application";
    return out;
}
}
