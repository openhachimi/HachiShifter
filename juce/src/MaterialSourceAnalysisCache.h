#pragma once
#include "OttoMaterialIO.h"
#include "backend/AnalysisService.h"

namespace hachi
{
// Worker-only derived acoustic facts embedded in the SAME OTTO transaction.
// Never changes sourceAnnotation/provenance or authored rows. No NN calls, disk
// cache, sidecars, project-file writes, or source-clock conversion live here.
class MaterialSourceAnalysisCache final
{
public:
    static juce::String sourceSignature(const juce::File&);
    static constexpr const char* algorithmEpoch = "backend_GAME_FCPE_fullsource_v1";
    static constexpr size_t maxPayloadBytes = 64u * 1024u * 1024u;
    // Hashes complete resolved model files, not paths/mtime. Compute ONCE per
    // operation, outside per-note loops; requires preserveFullSourcePitch=true.
    // Empty signature + error means unusable configuration; never cache under it.
    static juce::String signature(const backend::AnalysisConfig&, juce::String& error,
                                 const juce::String& epoch = algorithmEpoch);
    // Explicit registration only. Checks the actual complete source SHA before
    // encoding facts through ProjectModel's sole in-memory codec, gzip+Base64.
    static bool encode(const juce::File& file, const juce::String& expectedSHA,
                       const juce::String& configSig, const backend::AnalysisResult&,
                       juce::String& encoded, juce::String& error);
    // Read-only. expectedSHA MUST be the current, complete source SHA verified by
    // the operation's worker (can be shared among its notes/variants). No hashing
    // of models or sources per lookup. Empty configSig explicitly opts into
    // models-unavailable stored-facts mode: stored signature/epoch/SHA are still
    // checked, but NO current model equivalence is claimed. Caller must check
    // the requested variant against result.status.gameModel and report that mode.
    // Nonempty configSig always requires exact current-model/config equivalence.
    // false + empty error = miss; nonempty error
    // = invalid cache (reanalyze); result is unchanged on either failure.
    // Identical source bytes can reuse facts across paths/aliases/author P/C edits.
    // One-shot convenience; loops/batches must retain one LookupSession below.
    static bool lookup(const OttoMaterialIO::Document&, const juce::File& manifest,
                       const juce::File& audio, const juce::String& expectedSHA,
                       const juce::String& configSig, backend::AnalysisResult&,
                       juce::String& error);
    // Immutable, operation-local metadata index. Parse each old opaque envelope
    // once, then filter by complete source SHA/config BEFORE inflating a Model.
    // Captures cache strings, not mutable Document pointers or path/mtime trust.
    struct LookupReceipt
    {
        juce::String encoded, sourceSHA, configSig, payloadSHA;
    };
    class LookupSession final
    {
    public:
        explicit LookupSession(const OttoMaterialIO::Document&,unsigned preparationWorkers=0);
        ~LookupSession();
        LookupSession(const LookupSession&) = delete;
        LookupSession& operator=(const LookupSession&) = delete;
        bool lookup(const juce::File& manifest, const juce::File& audio,
                    const juce::String& expectedSHA, const juce::String& configSig,
                    backend::AnalysisResult&, juce::String& error,
                    LookupReceipt* receipt = nullptr) const;
    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };
    struct StoreRequest
    {
        juce::File audio; // logical registered path, may not yet be copied
        juce::String encoded;
        juce::String expectedSHA, configSig; // nonempty complete operation proofs
    };
    // One original validation, one clone, one final validation for the ENTIRE
    // batch, not per file. Every incoming envelope/Model is fully validated and
    // must match its expected SHA/config. Duplicate paths and contradictory
    // same-SHA payloads reject. Existing opaque headers are indexed only once;
    // unrelated unknown/bad caches and all human annotation facts are preserved.
    static bool storeBatch(OttoMaterialIO::Document&, const juce::File& manifest,
                           const std::vector<StoreRequest>&, juce::String& error);
    // Explicit registration only; transactional pure Document edit, not a save.
    // The caller publishes once through OttoMaterialIO::saveDocument with its
    // original expected fingerprint/cancellation gate. One physical/hash owner,
    // never a copy in each contextual annotation variant. Failed store is inert.
    static bool store(OttoMaterialIO::Document&, const juce::File& manifest,
                      const juce::File& audio, const juce::String& encoded,
                      juce::String& error);
};
}
