#pragma once
#include "MaterialSourceAnalysisCache.h"
#include <functional>

namespace hachi
{
// One worker-only registration analysis controller shared by GUI and producer.
// Only an owned candidate is edited; the caller retains publication/CAS/revision
// authority and performs the sole final Otto write/copy transaction.
class MaterialRegistrationAnalysis final
{
public:
    using Cancel = std::function<bool()>;
    using Progress = std::function<void(const juce::String&)>;
    // logicalAudio = manifest.parent / Audio.relativePath. For a not-yet-copied
    // project registration, resolve to the original physical recording.
    using SourceResolver = std::function<juce::File(const juce::File& logicalAudio)>;
    // Optional producer-owned temporary recovery hooks. They never publish Otto
    // or replace the canonical annotation cache; GUI callers leave them empty.
    using CacheResolver = std::function<bool(const juce::File& actual, const juce::String& sourceSHA,
        const juce::String& configSig, backend::AnalysisResult&, juce::String& error)>;
    using CacheSink = std::function<bool(const juce::File& actual, const juce::String& sourceSHA,
        const juce::String& configSig, const backend::AnalysisResult&, juce::String& error)>;
    struct Report
    {
        int files=0,hits=0,analysisCalls=0;
        juce::String configSig;
        juce::StringArray warnings;
        juce::StringArray silenceOnlyPaths; // declared SP only; no pitch cache claimed
    };
    static bool prepare(OttoMaterialIO::Document& candidate, const juce::File& manifest,
        const backend::AnalysisConfig&, Report&, juce::String& error,
        Cancel = {}, Progress = {}, SourceResolver = {}, CacheResolver = {}, CacheSink = {});
    // Shared cache-miss acquisition, also used by ordinary producer tickets.
    // configSig is the operation's already-computed current signature. This is
    // the ONLY NN call site; result/encoded stay unchanged on cancellation/fail.
    static bool ensure(const juce::File& actual, const juce::String& sourceSHA,
        const backend::AnalysisConfig&, const juce::String& configSig,
        backend::AnalysisResult&, juce::String& encoded, Report&, juce::String& error,
        Cancel = {}, Progress = {}, CacheResolver = {}, CacheSink = {});
};
}
