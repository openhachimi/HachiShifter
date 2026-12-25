#pragma once
#include "OttoMaterialIO.h"
#include <functional>
#include <map>

namespace hachi
{
// openvpi COMMUNITY transcriptions.csv adapter, not original DiffSinger's
// transcriptions.txt and not an ASR/forced-aligner. All timing comes from input.
class CommunityDatasetIO final
{
public:
    using Cancel = std::function<bool()>;
    struct Report
    {
        juce::StringArray errors, warnings;
        bool cancelled = false, published = false;
        int recordings = 0, pronunciations = 0, skippedSpecialPhones = 0;
        bool ok() const { return !cancelled && errors.isEmpty(); }
    };
    enum class SourceEndPolicy { strict, retainRawProjectPlayback };
    struct Phone { juce::String symbol; double start = 0, end = 0; juce::String durationText; };
    struct ScoreNote { juce::String token, glide; double start = 0, end = 0; juce::String slur; };
    struct SourceFile { juce::File file; juce::String fingerprint; juce::MemoryBlock bytes; };
    struct Recording
    {
        juce::String name;
        juce::File audio;
        std::vector<Phone> phones;
        // openvpi's V-leading WORD division, NEVER a C+V syllable division.
        std::vector<int> wordPhoneCounts;
        std::vector<ScoreNote> notes;
        std::map<juce::String, juce::String> extraFields;
        double physicalDuration = 0;
        juce::String audioFingerprint;
        std::map<juce::String, juce::String> fields; // ALL original CSV string fields, including known ones
        SourceEndPolicy sourceEndPolicy = SourceEndPolicy::strict;
        double maximumTailProjectionSeconds = .010; // authorization bound, NEVER applied to raw phones
    };
    struct Dataset
    {
        juce::File root, csv;
        juce::String csvFingerprint;
        std::vector<Recording> recordings;
        std::vector<SourceFile> sourceFiles; // original CSV and optional MIDI CSV, exact bytes
        SourceEndPolicy sourceEndPolicy = SourceEndPolicy::strict;
        double maximumTailProjectionSeconds = .010;
    };
    struct Rule
    {
        juce::String alias;
        juce::StringArray phones;
        int nucleusOffset = 0; // explicit dictionary/import contract, not acoustic inference
    };
    struct Dictionary
    {
        juce::File file;
        juce::String fingerprint;
        std::vector<Rule> rules;
        juce::MemoryBlock rawBytes;
        juce::var json; // complete snapshot JSON (including custom/inventories)
        juce::StringArray vowels, consonants, special;
        bool canonicalOrder = false; // JSON syllables order, never alphabetic order
    };
    // For polysyllabic/ambiguous dictionaries or CSVs without syllable text,
    // caller explicitly chooses spans/aliases. Every non-special speech phone must be
    // covered once; omitted/gapped/overlapping speech is rejected, not invented.
    struct Selection
    {
        juce::String recordingName, alias;
        int firstPhone = 0, phoneCount = 0, nucleusOffset = 0;
        juce::StringArray additionalAliases;
        // Exact declared inventory C with no vowel nucleus. The offset is not
        // interpreted as a V in this mode; alias must equal the source symbol.
        bool standaloneConsonant = false;
    };
    enum class Specials { reject, skipWithReport, importDeclaredSPAP, preserveDeclaredEvents };
    struct Options
    {
        // Required explicit consent: dataset has no independent native P/C.
        // The selected nucleus onset is mapped to BOTH markers, through the
        // shared PronunciationTiming authority. Never an implicit default.
        bool confirmNucleusAsAlignmentAndConsonant = false;
        Specials specials = Specials::reject;
        bool replacePreviouslyImportedAudio = false;
        // Separate annotation registration for the SAME physical recording.
        // Explicit opt-in only; never overwrites a foreign same-path variant.
        bool allowSiblingAnnotationVariant = false;
        // Exact phone-sequence key (space joined) -> selected dictionary alias.
        // Legacy TXT needs this for duplicate-phone aliases; snapshot JSON may
        // use its original canonical order with a warning when no override exists.
        std::map<juce::String, juce::String> primaryAliases;
        bool autoSelectPronunciations = true; // explicit selections for a recording always win
        // CVVC layout: express the reviewed CVVC position contract in the native
        // rows (protected C up to the annotated C|V boundary, stretchable V body,
        // plus one typed VC transition per V→C pair). Off by default so every
        // existing import keeps its exact current shape.
        bool cvvcSegmentation = false;
        // Independent switch for the additive VC transition rows, so a failure in
        // one half of the CVVC layout can be isolated from the other.
        bool cvvcTransitions = false;
        juce::StringArray excludedRecordingNames; // exact CSV names; provenance retains entire source CSV
    };
    struct PlannedAudio
    {
        juce::File audio;
        juce::String audioId; // explicit annotation-registration ID, including empty-row variants
        std::vector<SampleRegionSetting> rows;
    };
    struct Plan
    {
        Dataset dataset;
        Dictionary dictionary;
        juce::File manifest;
        OttoMaterialIO::Document document; // original observed write fingerprint retained
        std::vector<PlannedAudio> audio;
        bool ready = false, published = false;
        juce::StringArray excludedRecordingNames; // publish rechecks selected physical recordings only
    };
    // Synchronous worker APIs, operation-local state, no folder registration.
    // Read is transactional; WAV > FLAC as in upstream. Headers + streaming
    // content hashes only; no PCM decoding/analysis or Python runtime.
    // STRICT remains the default. Explicit retention permits only one terminal
    // positive phone to straddle physical EOF by <= the caller's bound (hard
    // ceiling 10ms). Raw phone times/lexemes/CSV bytes remain unchanged; only
    // planImport may project playable row ends, with explicit source metadata.
    static bool read(const juce::File& root, Dataset&, Report&, Cancel = {},
                     SourceEndPolicy = SourceEndPolicy::strict, double maximumTailProjectionSeconds = .010);
    // Explicit documented V / C-V dictionary mode. Rejects >2-phone rules and
    // conflicting inventories. It does NOT infer polysyllabic syllables.
    static bool readTwoPartDictionary(const juce::File&, Dictionary&, Report&, Cancel = {});
    // Snapshot JSON {syllables,vowels,consonants,special,custom}, or legacy TXT.
    // Multi-phone rules require an explicitly identifiable declared vowel nucleus.
    static bool readDictionary(const juce::File&, Dictionary&, Report&, Cancel = {});
    // Pure exact-phone matcher (no files/PCM/side effects). Ambiguous partitions
    // and unknown phones fail transactionally; ph_num never supplies CV groups.
    // A declared inventory C with no complete ordinary rule at that position is
    // an explicit singleton C source, not a guessed CV or competing C+V split.
    static bool autoSelections(const Dataset&, const Dictionary&, const Options&,
                               std::vector<Selection>&, Report&, Cancel = {});
    static bool planImport(const Dataset&, const Dictionary&, const std::vector<Selection>&,
                           const Options&, Plan&, Report&, Cancel = {});
    // One existing conflict-protected OttoMaterialIO atomic folder transaction.
    // Rechecks CSV/dictionary/audio bytes before publishing; no cancellation
    // after commit starts, no file-copy/audio rewrite, no automatic registration.
    static bool publish(Plan&, Report&, Cancel = {});
};
}
