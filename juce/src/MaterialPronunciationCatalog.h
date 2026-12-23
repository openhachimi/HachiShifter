#pragma once
#include "SampleSettings.h"
#include "OttoMaterialIO.h"
#include <functional>
#include <memory>
#include <map>

namespace hachi
{
// Read-only, operation-local indexing. Call on a caller-owned worker, never paint
// or the audio callback. Does not register folders, create manifests or decode PCM.
class MaterialPronunciationCatalog final
{
public:
    struct Root
    {
        juce::File folder; UtauMode otoMode = UtauMode::classic;
        // Project-carried voicebank paths are optional search hints. An offline
        // unrelated bank must not block explicitly registered material roots.
        // Registered roots remain required; probing happens only on the worker.
        bool optionalIfMissing = false;
    };
    enum class Format { otto, classicOto, jieOto, mouOto };
    struct Entry
    {
        juce::File audio, root, manifest; // root/otto.ini, possibly absent for OTO
        juce::String audioId, regionId, alias;
        SampleRegionSetting row; // untouched authoritative row, including secondary aliases
        Format format = Format::otto;
        UtauMode otoMode = UtauMode::classic;
        juce::String sourceFingerprint; // classic source-byte fingerprint
    };
    struct Result
    {
        std::vector<Entry> entries;
        juce::StringArray warnings, errors;
        bool cancelled = false;
        // Exact full-byte/SHA-validated snapshots acquired by THIS index call.
        // Worker adapters reuse them instead of rereading the same large manifest
        // a second time. Resolve still reopens/checks the final original bytes.
        std::map<juce::String,std::shared_ptr<const OttoMaterialIO::Document>> validatedDocuments;
        bool ok() const { return !cancelled && errors.isEmpty(); }
    };
    struct Sequence { std::vector<Entry> members; };
    using Cancel = std::function<bool()>;
    // Explicit same-recording/variant source-row prefixes of remaining score
    // lyrics. Does not split filenames/aliases into invented pronunciation time.
    // Returns chains of 2+ rows; callers retain ordinary single-row choices.
    static bool continuousRows(const std::vector<SampleRegionSetting>& completeRows,
                               const juce::String& leftRegion, const juce::String& rightRegion,
                               juce::String& error);
    static bool matchSequences(const std::vector<Entry>&, const juce::StringArray& remainingLyrics,
                               std::vector<Sequence>&, juce::String& error, Cancel cancel = {});
    // Same normalized root is visited once; conflicting modes reject that root
    // with an error. Deepest registered root owns a nested recording.
    // Order is normalized root/audio path, variant ID, row ID, alias (case sensitive).
    // Existing OTTO governs the whole root, even absent/empty audio sections.
    static Result index(const std::vector<Root>& roots, Cancel cancel = {});
    using SharedRows = std::shared_ptr<const std::vector<SampleRegionSetting>>;
    class ResolutionSession final
    {
    public:
        struct Statistics
        { std::size_t manifestLoads=0, audioHeaderReads=0, classicReads=0, finalFileHashes=0; };
        explicit ResolutionSession(Cancel cancel = {});
        ~ResolutionSession();
        ResolutionSession(const ResolutionSession&) = delete;
        ResolutionSession& operator=(const ResolutionSession&) = delete;
        // Session itself loads/validates the file; expected bytes are only a
        // stale-plan guard, NEVER a caller-supplied trusted Document/cache.
        bool expectManifest(const juce::File&, const juce::MemoryBlock& expectedBytes, juce::String& error);
        bool resolve(const Entry&, Entry& current, juce::String& error, SharedRows* fullRows = nullptr);
        // The registered annotation already records this recording's exact
        // audioSHA and the row geometry was measured against those bytes, so the
        // path+annotation identity is the source identity. This only re-checks the
        // cheap physical facts (exists / size / mtime) that reveal a swap; it does
        // NOT re-hash a multi-megabyte WAV on the commit path.
        bool expectAudioSHA(const juce::File&, const juce::String& expectedSHA, juce::String& error);
        bool checkFresh(juce::String& error); // cheap existence/type/size/mtime only
        // Cheap physical freshness for everything this session touched. Set
        // verifyContent when a caller needs the byte-level guarantee back (a
        // deliberate audit, or a caller that cannot rely on registered identity).
        bool finish(juce::String& error, bool verifyContent = false);
        Statistics statistics() const;
    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };
    // Required immediately before insertion/replacement, on the caller worker.
    // One-shot wrapper delegates to the same trusted session and final SHA guard.
    // A stale classic fingerprint/row ID rejects; never substitutes by row index
    // or alias. On failure output is unchanged. Does not publish annotations.
    // Optional fullRows receives ALL authoritative rows of the selected audioId
    // variant ONLY (never its same-physical-path siblings), for existing model
    // insertion/replacement, not a newly constructed single-alias business path.
    static bool resolve(const Entry& selected, Entry& current, juce::String& error,
                        std::vector<SampleRegionSetting>* fullRows = nullptr);
};
}
