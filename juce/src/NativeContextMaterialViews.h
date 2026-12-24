#pragma once
#include "CommunityDatasetIO.h"

namespace hachi
{
// Pure projection of IMPORTED phone truth into optional playable context views.
// Base syllables stay in their exact annotation variant, so auxiliary overlapping
// VCV/VC rows never interrupt Catalog::continuousRows on the original recording.
// No PCM copying, source editing, acoustic inference or independent writer.
class NativeContextMaterialViews final
{
public:
    struct Options
    {
        // Replacement/removal requires an unchanged generatedViewSHA signature;
        // even explicit opt-in never overwrites edited or unsigned derived rows.
        bool enabled = true, replaceOwnedViews = false;
        // Independently select projections. A CVVC source bank can retain its
        // own typed bridges and add only hidden V-body references for the right
        // side of automatic assembly, without registering VCV/extra VC entries.
        bool contextual = true, bridges = true, vowelBodies = true;
        double maximumPrefixSeconds = .070, prefixFraction = .5; // hard ceiling: 70 ms
        double minimumPrefixSeconds = .015;
    };
    struct Report
    {
        int contextual = 0, bridges = 0, vowelBodies = 0;
        juce::StringArray warnings;
    };
    // Same codec signature authority used by automatic indexing. Edited or
    // unsigned context geometry cannot silently retain its generated proof.
    static bool validateGeneratedView(const OttoMaterialIO::Audio&, juce::String& error);
    // Operation-local proof authority for an immutable validated document. The
    // exact generated signature is checked once per variant; raw row/span/phone
    // indexes and declared inventory are parsed once, never per bridge/alias.
    // No path/mtime/global memo or caller-asserted proof bypass is accepted.
    class ValidationSession final
    {
    public:
        struct Statistics { std::size_t generatedSignatureChecks=0,variantParses=0,inventoryParses=0,fullConsonantChecks=0; };
        explicit ValidationSession(std::shared_ptr<const OttoMaterialIO::Document>);
        ~ValidationSession();
        ValidationSession(const ValidationSession&)=delete;
        ValidationSession& operator=(const ValidationSession&)=delete;
        bool prime(const std::vector<juce::String>& audioIds,juce::String& error,unsigned workers=0,CommunityDatasetIO::Cancel cancel={});
        bool validateGeneratedView(const juce::String& audioId,juce::String& error);
        bool validateFullConsonantBridge(const juce::String& audioId,const juce::String& rowId,juce::String& error);
        // Same proof as the static API; memoizes success/failure and outputs per immutable row.
        bool validateBridgeVowelBodySource(const juce::String& audioId,const juce::String& rowId,
            juce::String& vowel,juce::String& originConsonant,juce::String& error);
        Statistics statistics() const;
        juce::String manifestSHA256() const; // complete captured bytes, never size/mtime identity
    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };
    // Automatic VC+P-start-body routing needs the COMPLETE source consonant,
    // unlike a conventional CVVC cutoff intended to precede another full CV.
    // Reuses the existing generated-view signature and exact raw-phone ledger.
    static bool validateFullConsonantBridge(const OttoMaterialIO::Audio&, const juce::String& rowId,
                                          const juce::var& sourceProvenance, juce::String& error);
    // Exact source-phonetic pure-V classification shared by automatic Model
    // gates and cold audits. Score spelling never declares n/N/wo identity.
    // P-start/all-V is necessary, not sufficient: a CV-derived vowelBody still
    // carries its original C in raw phones and is NOT a pure-V exception.
    static bool validatePureVowelSource(const OttoMaterialIO::Audio&, const juce::String& rowId,
                                       const juce::String& selectedAlias, const juce::var& sourceProvenance,
                                       juce::String& canonicalVowel, juce::String& error);
    // Real-C bridge route ONLY (not a pure-V exception): exact registered
    // all-V playback domain of a signed CV-derived body or original raw pure V.
    // Original source onset is returned as provenance, never target C identity.
    static bool validateBridgeVowelBodySource(const OttoMaterialIO::Audio&,const juce::String& rowId,
        const juce::var& sourceProvenance,juce::String& vowel,juce::String& originConsonant,juce::String& error);
    // Resolve score phones only from the captured original dictionary snapshot
    // and declared C/V inventory. No alias spelling/renderer fallback proof.
    static bool declaredScorePhones(const juce::var& sourceProvenance,const juce::String& scoreLabel,
        juce::String& consonant,juce::String& vowel,juce::String& error);
    // Read-only evidence check used by indexing after source rows may have been
    // edited. A supported single-nucleus CV/V row must still match its original
    // exact phone span, P/C geometry and inventories. Only an explicit validated
    // physical-end playback projection may differ at END; raw P/C/start never do.
    // False means unknown context,
    // not permission to discard the playable row or invent acoustic metrics.
    static bool validateBaseRowEvidence(const SampleRegionSetting&, const juce::var& sourceAnnotation,
                                       const juce::var& sourceProvenance, juce::String& error);
    // Transactional: errors/cancellation leave the document and planned audio
    // list unchanged. Multi-nucleus/coda/zero-length speech spans remain only in
    // the base view (warning); no-C spans can form VV, never a fabricated VC.
    // All supplied viewRows descriptor fields are source facts, not label parsing.
    // Exact declaredConsonants singleton spans count as covered C-only sources
    // and block context/ordinary chains; they never acquire a V nucleus.
    static bool append(CommunityDatasetIO::Plan&, const Options&, Report&,
                       juce::String& error, CommunityDatasetIO::Cancel = {});
};
}
