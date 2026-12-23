#pragma once
#include "SampleSettings.h"
#include <memory>
#include <optional>

namespace hachi
{
// Strict folder-level native material codec; never reads or writes classic OTO.
class OttoMaterialIO final
{
public:
    struct Audio
    {
        // Annotation variant identity, NOT physical file/source identity.
        juce::String id, relativePath;
        std::vector<SampleRegionSetting> rows;
        juce::var sourceAnnotation; // immutable DS source truth; void for authored/v1 audio
        // Opaque derived acoustic cache, NEVER source truth. One owner per physical
        // path, not one copy per annotation variant. Only the worker cache helper
        // decodes/validates it; unknown/corrupt payloads must not discard rows.
        juce::String analysisCache;
        juce::String originalLanguage; // per annotation variant, never per physical recording
    };
    struct Document
    {
        std::vector<Audio> audio;
        // Exact byte fingerprint from loadDocument; do not modify these fields.
        juce::MemoryBlock fingerprint;
        bool existed = false;
        juce::var sourceProvenance; // original CSV/dictionary bytes once per document
    };
    static constexpr double connectionToleranceSeconds = 0.001;
    static constexpr size_t maxAnalysisCacheBytes = ((32u * 1024u * 1024u + 2u) / 3u) * 4u;
    static constexpr size_t maxTotalAnalysisCacheBytes = 128u * 1024u * 1024u;
    static juce::File findManifest(const juce::File& audio);
    // Empty audioId selects only an unambiguous path; multiple variants reject.
    // Keep the optional SHA-256 token with each editable draft and pass it to
    // saveAudio. Without it only a bounded last-observation cache is checked.
    static bool loadAudio(const juce::File& manifest, const juce::File& audio,
                          std::vector<SampleRegionSetting>& rows, juce::String& error,
                          juce::String* loadedFingerprint = nullptr,
                          const juce::String& audioId = {});
    static bool saveAudio(const juce::File& manifest, const juce::File& audio,
                          const std::vector<SampleRegionSetting>& rows, juce::String& error,
                          const juce::String& expectedFingerprint = {},
                          const juce::String& audioId = {});
    // Existence only: true for one or more variants, including empty sections.
    static bool containsAudio(const juce::File& manifest, const juce::File& audio,
                              juce::String& error);
    // All annotation variants for one physical path, in document order.
    static bool listAudioVariants(const juce::File& manifest, const juce::File& audio,
                                 std::vector<Audio>& variants, juce::String& error);
    // Pure merge for batch transactions; validates the entire candidate and
    // leaves document untouched on failure. Does not read or write any file.
    // Explicit audioId (or unanimous nonempty row IDs) selects exactly that
    // variant, creating a sibling if new. ID-less ambiguous paths reject.
    static bool replaceAudio(Document& document, const juce::File& manifest,
                             const juce::File& audio, const std::vector<SampleRegionSetting>& rows,
                             juce::String& error, const juce::String& audioId = {});
    struct AudioReplacement
    {
        juce::File audio;
        std::vector<SampleRegionSetting> rows;
        juce::String audioId;
        // nullopt preserves existing immutable source truth (single-row editor
        // semantics); an engaged void explicitly clears it; object replaces it.
        std::optional<juce::var> sourceAnnotation;
        std::optional<juce::String> originalLanguage; // nullopt preserves, empty clears
    };
    // One original validation, one candidate copy and one final full validation,
    // NOT growing-document work per audio. Uses the SAME ID/path/row-ID merge
    // authority as replaceAudio. Unique target IDs are required in one batch;
    // malformed requests cannot be hidden by later overwrites. Exact-ID removals
    // are applied first and cannot be re-added under the same ID in this batch.
    // Callers must authorize removal/ownership. No IO, locks or fingerprints are
    // changed here, and any failure leaves the complete Document unchanged.
    static bool replaceAudios(Document& document, const juce::File& manifest,
                              const std::vector<AudioReplacement>& replacements, juce::String& error,
                              const std::vector<juce::String>& removeAudioIds = {});
    // Helpers are transactional: failed decode/load does not change output.
    // saveDocument requires the unchanged fingerprint from loadDocument (or a
    // default Document for a new file), rechecks under the named process lock,
    // and updates the fingerprint only after successful atomic publication.
    static bool decode(const juce::String& text, Document& document, juce::String& error,unsigned preparationWorkers=0);
    static bool encode(const Document& document, juce::String& text, juce::String& error);
    // Canonical standalone audio witnesses, EXACT same bytes as encode(single).
    // One bounded aggregate encode/decode safety roundtrip validates every audio;
    // text generation and independent block decoding may run on bounded workers.
    // No unchecked/skip-validation receipt is exposed. Output is transactional.
    static bool encodeWitnesses(const std::vector<Audio>&,std::vector<juce::String>& texts,
                                juce::String& error,unsigned preparationWorkers=0);
    static bool validate(const Document& document, juce::String& error);
    // Same validated result, shared between callers in this process. The cached
    // value is keyed by the exact manifest bytes (size, mtime and SHA-256), so a
    // changed file is always re-parsed and never served from a stale entry.
    // Callers must treat the returned document as immutable.
    static std::shared_ptr<const Document> sharedDocument(const juce::File& manifest, juce::String& error);
    // Validates an existing manifest through the same shared decode without
    // copying the whole document out. Used where only acceptance is needed.
    static bool validateSharedManifest(const juce::File& manifest, juce::String& error);
    static void clearSharedDocuments();
    static bool saveDocument(const juce::File& manifest, Document& document, juce::String& error);
    static bool loadDocument(const juce::File& manifest, Document& document, juce::String& error);
};
}
