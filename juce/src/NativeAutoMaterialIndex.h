#pragma once
#include "MaterialPronunciationCatalog.h"
#include "NativeAutoMaterialPlan.h"
#include "ProjectModel.h"
#include <map>

namespace hachi
{
namespace backend { struct AnalysisResult; }
// Worker-owned preparation adapter. Catalog/OTTO remain source authorities;
// native_auto_material::plan is the sole decision layer; ProjectModel commits.
class NativeAutoMaterialIndex final
{
    struct Inventory;
public:
    using Cancel = MaterialPronunciationCatalog::Cancel;
    struct VerifiedSourcePitch
    {
        // Caller supplies ONLY full-file facts already verified through the
        // Model analysis ticket/receipt. A bare ClipData pointer is not proof.
        juce::File sourceFile;
        juce::String expectedSHA256;
        std::shared_ptr<const std::vector<NativeSourcePitchPoint>> reference;
    };
    struct Options
    {
        native_auto_material::Options policy;
        std::size_t maximumChainNotes = 4;
        bool automaticContinuity = true; // false: no multi-score-note candidates, no continuity rewards
        // Cover every scored note: pronunciation/budget rejections become disclosed compromises.
        bool coverEveryScoredNote = false;
        bool honourAuthoredPreutterance = false; // keep explicit note P instead of an old bank/source override
        bool recoverAvailablePronunciations = false; // explicit native recovery; never claim strict UTAU identity
        std::set<juce::String> recoveryNoteIds; // operation-local second-pass scope
        // Fast source movement at 100%, no imported slow pitch trajectory.
        bool modulationOnlySourcePitch = false;
        // Opt-in nonlinear owner clock: protected attack/release keep natural
        // duration; only the stretchable vowel body absorbs the score change.
        bool nonlinearSegmentStretch = true;
        juce::File utauReferenceOto; // OFF mode uses this immutable original OTO; no native-rank approximation
        bool useSourcePitchCompatibility = false; // legacy/no-evidence path unchanged
        std::vector<VerifiedSourcePitch> verifiedSourcePitch;
        bool restrictToVerifiedSourceFiles = false; // explicit bounded file pool, not a voiced-pitch gate
        native_auto_material::MusicalSourceIntent musicalIntent=native_auto_material::MusicalSourceIntent::unspecified;
        native_auto_material::MusicalCapabilityConfig musicalCapabilityPolicy;
        bool skipDecisionGraph = false; // rank-only: retain singles/proved chains; skip pairwise edges and DP
        // New user-facing automatic producer mode: complete CV -> VC -> complete CV.
        // False retains the legacy full-C bridge + V-body protocol for old callers.
        bool completeSyllableCvvc = false;
        // One current complete-model/config signature per worker operation, NOT
        // per entry. Empty explicitly reads stored facts without claiming current
        // model-byte equivalence (e.g. app-only); epoch/source/payload still prove.
        juce::String registeredAnalysisSignature;
        juce::String registeredGameModel; // empty = no requested variant restriction
        unsigned preparationWorkers=0; // 0=bounded auto (<=6, reserves UI core), 1=serial oracle
        bool diagnosticQualityOverride=false; // set only by explicit diagnostic env overrides
        // Explicit MANUAL replacement ranking only. Requires skipDecisionGraph.
        // No incident-bridge/automatic quality/held/stretch filtering or opaque
        // GAME/FCPE payload decode; source tuples/format still must parse.
        bool pitchDurationOnly=false;
        // Manual bridge completion pins the artist's actual endpoint tuples
        // BEFORE candidate/pair enumeration. This is a filter, never source proof.
        std::vector<ProjectModel::MaterialSourceChoice> fixedSources;
        // New automatic UI/producer opt-in. Measures source PCM once per full
        // SHA; no renderer/F0 change and no new restriction on manual lists.
        bool useAudibleMaterialQualification=false;
    };
    struct EntryFacts
    {
        // identity includes the REAL catalog alias (resolve cache must not merge
        // alias choices). Planner states separately deduplicate row+canonical phone.
        juce::String identity, sourceIdentity, alias, consonant, vowel, previousVowel, kind, audioSHA;
        juce::String pcmSourceSHA; // immutable PCM qualification witness; independently rechecked at resolve
        bool sourceTruthKnown = false, startsAfterBarrier = false;
        bool verifiedSourceFileMatched = false;
        std::optional<NativeSustainEvidence> sustainEvidence; // complete reference/file proof; all-UV remains a valid file
        native_auto_material::Metrics metrics;
        std::shared_ptr<const std::vector<SampleRegionSetting>> rows;
        std::optional<double> annotatedToneMidi; // retained even when trusted measured V median is used for cost
        bool pronunciationKnown = false; // declared known CV alias, not DS/acoustic/context-cut evidence
        bool fullConsonantBridgeVerified = false; // cached signed/raw proof result for UI; Model independently rechecks source bytes/facts
        bool registeredSourcePitchMatched = false; // derived measured facts, never sourceTruthKnown
    };
    struct QueryDiagnostics
    {
        // exactPronunciationMatches counts catalogue entries whose canonical
        // pronunciation exactly matches this query's notes; rendererEligible is
        // the number usable by the current track/automatic source-row mode.
        // rejectedBy* are mutually exclusive FIRST rejection reasons per entry
        // (no duplicate counting); soft unknown/F0 risk is never a rejection.
        std::size_t exactPronunciationMatches=0,rendererEligible=0,rejectedByQuality=0,rejectedByStretch=0,
            rejectedByPrefixBudget=0,rejectedByCapability=0;
        juce::String queryStatus="noExactPronunciation";
        bool prefixBudgetEvaluated=false;
        bool operator==(const QueryDiagnostics&) const=default;
    };
    struct Prepared
    {
        juce::String trackId;
        // Effective policy of this graph, for read-only exact decision replay
        // (not permission to skip source resolution or the Model writer).
        native_auto_material::Options decisionPolicy;
        juce::File utauReferenceOto;juce::String utauReferenceOtoSHA;
        juce::StringArray utauSelectionWitnesses;
        std::vector<native_auto_material::ScoreNote> notes;
        QueryDiagnostics query;
        std::vector<QueryDiagnostics> noteQueries; // same order as notes; diagnostics only, never used for eligibility/cost
        MaterialPronunciationCatalog::Result catalogue;
        std::vector<EntryFacts> facts;
        std::vector<native_auto_material::Candidate> candidates;
        std::vector<native_auto_material::BridgeCandidate> bridges;
        native_auto_material::Plan plan;
        std::map<juce::String,std::shared_ptr<const juce::MemoryBlock>> observedManifests;
        std::map<juce::String,juce::String> observedManifestSHA256; // same complete captured bytes, once per operation
        std::vector<ProjectModel::MaterialSourceChoice> choices;
        std::vector<ProjectModel::MaterialBridgeChoice> bridgeChoices;
        juce::StringArray warnings;
        bool resolved = false;
        bool pitchDurationOnly=false; // manual rank inventory, never an automatic-plan eligibility receipt
        std::vector<juce::String> missingNoteIds; // non-barrier uncovered score notes; explicit clear scope
        struct RegisteredAnalysisStatistics
        {
            std::size_t files=0, hits=0, usableFiles=0, misses=0, invalid=0, variantMismatches=0;
            std::size_t sourceFileHashes=0; // shared with caller-supplied verified facts
        } registeredAnalysis;
        NativeAutomaticMaterialQualityPolicy automaticQuality;
        bool modulationOnlySourcePitch = false; // fast source movement only; no imported slow melody
        bool honourAuthoredPreutterance = false;
        bool nonlinearSegmentStretch = true; // protected attack/release 1:1, body absorbs duration
        std::map<juce::String,double> closestRejectedStretchRatio; // minimum real rejected clock ratio per score note
        struct ChainDiagnostic
        {
            juce::String id,reason;std::size_t firstNote=0,noteCount=0;
            double sourceElasticSeconds=0,targetElasticSeconds=0,maximumMemberRatio=0;
            std::vector<NativeArticulationBudget> perNoteArticulation; // same member order, including declined candidates
        };
        struct ArticulationDiagnostic
        {
            juce::String noteId,candidateId,disclosedFallback;
            NativeArticulationBudget budget;
            bool selected=false,chain=false,declinedChain=false;
        };
        std::vector<ArticulationDiagnostic> articulationDiagnostics; // bounded, includes selected singles/fallbacks
        std::vector<ChainDiagnostic> chainDiagnostics; // bounded operation-local actual shared-clock receipts
        struct QualityStatistics
        {
            std::size_t measured=0,unknown=0,fullUV=0,insufficient=0,stretchRejected=0,prefixRejected=0;
            std::size_t prefixEstimated=0,prefixZero=0,prefixCompressedC=0,prefixMeasuredZero=0;
            std::size_t chainEnumerated=0,chainEligible=0,chainSelected=0,chainRejectedByStretch=0,chainRejectedByContinuity=0;
            std::size_t chainRejectedByArticulation=0,selectedArticulationShortfall=0,disclosedIndependentFallbacks=0;
            double measuredUVSum=0,maximumUnvoicedRunSeconds=0;
            std::size_t prefixBudgetOverrun=0;double maximumPrefixBudgetOverrunSeconds=0;
            bool operator==(const QualityStatistics&) const=default;
        } quality;
        // Observational worker profiling only; never enters cost/proof/cache keys.
        struct PreparationStatistics
        {
            double catalogueMs=0,sourceIndexMs=0,generatedViewValidationMs=0,sourcePitchMs=0,entryFactsMs=0,fullConsonantProofMs=0,inventoryCaptureMs=0,candidateAndBridgeMs=0,decisionMs=0,totalMs=0;
            bool retargeted=false;
            unsigned generatedWorkers=0,sourcePitchWorkers=0;
            std::size_t sharedDocuments=0,audioVariantsIndexed=0,variantLookups=0,generatedViewValidations=0,fullConsonantProofChecks=0,classicEntriesGrouped=0;
            std::size_t contextGeneratedSignatureChecks=0,contextVariantParses=0,contextInventoryParses=0,contextFullConsonantChecks=0;
        } preparation;
    private:
        friend class NativeAutoMaterialIndex;
        std::shared_ptr<const Inventory> inventory;
    };
    static bool prepare(const ProjectData&, const juce::String& trackId,
                        const std::vector<juce::String>& noteIds,
                        const std::vector<MaterialPronunciationCatalog::Root>&,
                        const Options&, Prepared&, juce::String& error, Cancel = {});
    // Pure query rebuild from a verified immutable inventory. No manifest/audio
    // IO, full source/model SHA or NN. Same target/candidate/bridge/DP authority as
    // prepare; publication MUST still use resolve's original final proof gates.
    // Changed source-proof configuration requires a fresh prepare. Failure and
    // cancellation leave both input inventory and output unchanged.
    static bool retarget(const Prepared& inventorySource, const ProjectData& query,
                        const juce::String& trackId, const std::vector<juce::String>& noteIds,
                        const Options&, Prepared& output, juce::String& error, Cancel = {});
    struct SingleRecommendation
    {
        std::size_t entryIndex=0;native_auto_material::RecommendationCost cost;
        std::optional<double> sourceElasticSeconds,targetElasticSeconds;
        bool clarityKnown=false,requiresIncomingBridge=false;
        bool measuredPitchKnown=false;std::optional<double> absolutePitchDeltaSemitones; // null is unknown, never fabricated unison
        bool commitEligibilityDeferred=false; // manual listing is not final Model source/author-curve preflight
        juce::String pitchEvidence; // annotation / existingVerified / unknown
    };
    struct HydratedSource
    {
        MaterialPronunciationCatalog::Entry entry;
        MaterialPronunciationCatalog::SharedRows completeRows;
        juce::String sourceSHA256,observedManifestSHA256;
        juce::String cacheStatus="missing",cacheWarning; // hit / missing / invalid / variantMismatch; not source tuple validity
        std::shared_ptr<const backend::AnalysisResult> registeredFacts;
        std::optional<NativeSustainEvidence> sustainEvidence;
    };
    // Selected-only worker hydration: original Catalog/registered-cache codec,
    // one physical source SHA; no NN and no incident-bridge/manual quality gate.
    static bool hydrateSelectedSource(const Prepared&,std::size_t entryIndex,const Options&,
        HydratedSource&,juce::String& error,Cancel = {});
    // SAME cost vector as path DP/Top-K; callers retain exact Catalog identities.
    // No Model mutation, separate picker score, or acoustic measurement occurs.
    static std::vector<SingleRecommendation> rankedSingleEntries(const Prepared&,std::size_t noteIndex=0,
        std::optional<bool> bridgeBodyOnly={},const native_auto_material::Options& policy={});
    // Pure case-insensitive substring search of alias/additionalAliases in the
    // EXISTING catalogue, original order. Empty trimmed text => empty result.
    // maximum must be 1..200; argument failure leaves output unchanged. No IO,
    // NN, new index, score or eligibility bypass: resolve/Model remain required.
    static bool searchAliases(const Prepared&,const juce::String& text,std::size_t maximum,
        std::vector<std::size_t>& entryIndices,juce::String& error);
    // Explicit bounded browse fallback; unlike empty search, lists first N.
    static bool browseAliases(const Prepared&,std::size_t maximum,
        std::vector<std::size_t>& entryIndices,juce::String& error);
    // Re-resolves ALL selected exact source identities, full rows, the observed
    // manifest bytes and imported physical audio SHA before Model preflight.
    static bool resolve(Prepared&, juce::String& error, Cancel = {});
private:
    static bool prepareInternal(const ProjectData&, const juce::String&, const std::vector<juce::String>&,
                                const std::vector<MaterialPronunciationCatalog::Root>&, const Options&,
                                Prepared&, juce::String&, Cancel, const std::shared_ptr<const Inventory>&);
};
}
