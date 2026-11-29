#include "CvvcPosition.h"
#include "ProjectModel.h"
#include <algorithm>
#include <cmath>

namespace hachi
{
namespace
{
double clampChannel(double value,double low,double high) { return std::max(low,std::min(high,value)); }
bool finitePositive(double value) { return std::isfinite(value) && value > 0; }
}

juce::String cvvcTransitionAlias(const juce::String& vowelPhone,
                                 const juce::String& consonantPhones)
{
    // Display spelling only. The caller supplies the dictionary/annotation's
    // exact phone symbols, never whole syllables or a guessed romaji split.
    if (vowelPhone.trim().isEmpty() || consonantPhones.trim().isEmpty()) return {};
    return vowelPhone.trim() + "_" + consonantPhones.trim().replaceCharacter(' ', '+');
}

bool validateCvvcTransitionEvidence(const SampleRegionSetting& row, const juce::var& descriptor,
    const juce::var& annotation, const juce::var& provenance, juce::String& error)
{
    const auto fail = [&](const char* why) { error = why; return false; };
    error.clear();
    if (descriptor.getProperty("schema", {}).toString() != "hachi.cvvc-source.v1"
        || descriptor.getProperty("rowId", {}).toString() != row.materialRegionId
        || annotation.getProperty("schema", {}).toString() != "hachi.ds-source.v1"
        || row.pronunciationKind != PronunciationKind::transition || !row.nativeTransition)
        return fail("Missing exact imported CVVC identity");
    const auto sha = annotation.getProperty("audioSHA", {}).toString();
    if (sha.length() != 64 || !sha.containsOnly("0123456789abcdef")) return fail("Missing recording SHA");
    const auto phoneValues = annotation.getProperty("phones", {});
    const auto* phones = phoneValues.getArray();
    const int previous = int(descriptor.getProperty("previousPhone", -1));
    const int first = int(descriptor.getProperty("firstPhone", -1));
    const int nucleus = int(descriptor.getProperty("nucleusOffset", -1));
    if (!phones || previous < 0 || first != previous + 1 || nucleus <= 0
        || first >= phones->size() || nucleus >= phones->size() - first)
        return fail("Invalid CVVC phone span");
    const auto inventories = provenance.getProperty("inventories", {});
    const auto contains = [&](const char* key, const juce::String& symbol)
    {
        const auto handle = inventories.getProperty(key, {});
        if (const auto* values = handle.getArray()) for (const auto& value : *values)
            if (value.toString() == symbol) return true;
        return false;
    };
    const auto& v = (*phones)[previous]; const auto& c = (*phones)[first];
    const auto& nextV = (*phones)[first + nucleus];
    const auto vowel = v.getProperty("symbol", {}).toString();
    if (!contains("vowels", vowel) || !contains("vowels", nextV.getProperty("symbol", {}).toString()))
        return fail("CVVC nucleus is not a declared vowel");
    juce::String consonants;
    double previousEnd = double(v.getProperty("end", -1));
    const auto near = [](double a, double b) { return std::isfinite(a) && std::isfinite(b) && std::abs(a-b) < 1.e-8; };
    for (int i = first; i < first + nucleus; ++i)
    {
        const auto& phone = (*phones)[i]; const auto symbol = phone.getProperty("symbol", {}).toString();
        const double a = double(phone.getProperty("start", -1)), b = double(phone.getProperty("end", -1));
        if (!contains("consonants", symbol) || contains("special", symbol) || !near(a, previousEnd) || b <= a)
            return fail("CVVC crosses a barrier or an invalid consonant");
        if (consonants.isNotEmpty()) consonants += " "; consonants += symbol; previousEnd = b;
    }
    const double next = double(nextV.getProperty("start", -1));
    if (!near(previousEnd, next)) return fail("CVVC C/V boundary is not contiguous");
    const auto position = planCvvcVc(double(v.getProperty("start", -1)), double(v.getProperty("end", -1)),
        double(c.getProperty("start", -1)), next, next, std::nullopt);
    if (!cvvcPositionValid(position, next, error)) return false;
    if (row.name != cvvcTransitionAlias(vowel, consonants)
        || descriptor.getProperty("previousVowel", {}).toString() != vowel
        || descriptor.getProperty("consonant", {}).toString() != consonants
        || !near(row.regionStartSeconds, position.offsetSeconds)
        || !near(row.regionEndSeconds, position.cutoffSeconds)
        || !near(row.nativeTransition->boundarySourceSeconds, position.preutteranceSeconds))
        return fail("Edited CVVC timing or phoneme facts no longer match the source");
    return true;
}

CvvcPosition planCvvcCv(double consonantStart,double consonantEnd,double vowelStart,double vowelEnd,
    std::optional<double> burst,const CvvcPositionConfig& config)
{
    CvvcPosition out;
    const auto consonantLength = consonantEnd - consonantStart;
    const auto vowelLength = vowelEnd - vowelStart;
    if (!finitePositive(consonantLength) || !finitePositive(vowelLength))
    { out.cutoffSeconds = vowelEnd; out.consonantEndSeconds = consonantEnd; return out; }

    out.offsetSeconds = consonantStart;
    out.preutteranceSeconds = vowelStart; // the annotation's own C|V boundary
    out.consonantEndSeconds = consonantEnd;
    // calc_cv: the fixed region covers at least the configured vowel onset span,
    // never past the cutoff.
    const auto cutoff = vowelStart + vowelLength * 0.7;
    const auto fixed = vowelStart + std::max(vowelLength * config.cvFixedVowelFraction,
                                             config.minimumCvFixedSeconds);
    out.cutoffSeconds = std::min(fixed, cutoff);

    if (burst && std::isfinite(*burst) && *burst > consonantStart && *burst < consonantEnd)
    {
        // v6: a plosive keeps only ~45 ms of closure ahead of the burst, and the
        // crossfade sits in the closure rather than over half the consonant.
        out.plosive = true;
        out.burstResolved = true;
        out.offsetSeconds = std::max(consonantStart, *burst - config.plosiveCvBurstLeadSeconds);
        out.overlapSeconds = (out.offsetSeconds + *burst) * 0.5;
    }
    else
    {
        out.overlapSeconds = out.offsetSeconds
            + std::min(consonantLength / 3.0, config.softCvOverlapMaxSeconds);
    }
    out.overlapSeconds = clampChannel(out.overlapSeconds, out.offsetSeconds, out.preutteranceSeconds);
    return out;
}

CvvcPosition planCvvcVc(double vowelStart,double vowelEnd,double consonantStart,double consonantEnd,
    double nextVowelStart,std::optional<double> burst,const CvvcPositionConfig& config)
{
    CvvcPosition out;
    const auto vowelLength = vowelEnd - vowelStart;
    if (!finitePositive(vowelLength))
    { out.cutoffSeconds = consonantEnd; out.consonantEndSeconds = consonantEnd; return out; }

    out.offsetSeconds = vowelStart + vowelLength * config.vcOffsetVowelFraction;
    out.overlapSeconds = vowelStart + vowelLength * config.vcOverlapVowelFraction;
    out.preutteranceSeconds = consonantStart; // VC preutterance is the V|C boundary
    out.consonantEndSeconds = consonantEnd;
    out.plosive = burst && std::isfinite(*burst) && *burst > consonantStart && *burst < consonantEnd;
    out.burstResolved = out.plosive;
    if (out.plosive)
    {
        // Never let a VC entry contain the burst: the following CV already has it.
        out.cutoffSeconds = *burst - config.vcPlosiveBurstGuardSeconds;
        if (out.cutoffSeconds <= consonantStart + config.vcPlosiveBurstGuardSeconds)
            out.cutoffSeconds = (consonantStart + *burst) * 0.5;
    }
    else
    {
        // Other consonants stop before the vowel can sound, so the CV is not doubled.
        // A consonant shorter than the guard still has real positive support.
        // Keep half of it rather than extending beyond its annotated C|V edge.
        const auto length = nextVowelStart - consonantStart;
        out.cutoffSeconds = nextVowelStart - std::min(config.vcSoftVowelGuardSeconds, length * .5);
    }
    out.overlapSeconds = clampChannel(out.overlapSeconds, out.offsetSeconds, vowelEnd);
    return out;
}

bool cvvcPositionValid(const CvvcPosition& position,double limitSeconds,juce::String& error)
{
    error.clear();
    if (!std::isfinite(position.offsetSeconds) || !std::isfinite(position.overlapSeconds)
        || !std::isfinite(position.preutteranceSeconds) || !std::isfinite(position.cutoffSeconds))
    { error = "CVVC positions must be finite"; return false; }
    if (position.offsetSeconds < 0 || position.cutoffSeconds > limitSeconds + 1.e-9)
    { error = "CVVC positions leave the recording"; return false; }
    // A degenerate (zero-length) source can still produce ordered numbers, so
    // require a real positive span as well.
    if (position.cutoffSeconds <= 0 || !finitePositive(limitSeconds)
        || !(position.offsetSeconds < position.cutoffSeconds - 1.e-6))
    { error = "CVVC positions have no positive playable span"; return false; }
    if (!(position.offsetSeconds <= position.overlapSeconds
          && position.overlapSeconds <= position.preutteranceSeconds))
    { error = "CVVC offset/overlap/preutterance are not ordered"; return false; }
    if (!(position.preutteranceSeconds < position.cutoffSeconds - 1.e-6))
    { error = "CVVC cutoff leaves no playable body"; return false; }
    return true;
}

bool applyCvvcCvSegments(SampleRegionSetting& row,juce::String& error)
{
    error.clear();
    const auto timing = pronunciationTimingFor(row);
    // Only a row that already has both a real consonant span and a vowel span can
    // be described as C+V. Standalone consonants and pure vowels are left alone.
    if (!(timing.sourceStartSeconds < timing.alignmentSeconds - 1.e-6
          && timing.alignmentSeconds < timing.sourceEndSeconds - 1.e-6))
        return false;
    // `alignmentSeconds` is the annotated C|V boundary; `consonantEndSeconds`
    // is the protected consonant end. A pure vowel has no consonant span at all,
    // so this must be strictly after the start (not merely equal to it).
    if (!(timing.consonantEndSeconds > timing.sourceStartSeconds + 1.e-6))
        return false;
    const auto limit = row.regionEndSeconds;
    const auto position = planCvvcCv(timing.sourceStartSeconds, timing.alignmentSeconds,
        timing.alignmentSeconds, timing.sourceEndSeconds, std::nullopt);
    if (!cvvcPositionValid(position, limit, error)) return false;

    NativeSegment consonant;
    consonant.id = row.materialRegionId + "-C";
    consonant.alias = row.name;
    consonant.role = NativeSegmentRole::consonant;
    consonant.sourceStartSeconds = timing.sourceStartSeconds;
    consonant.sourceEndSeconds = timing.alignmentSeconds;
    consonant.alignmentSeconds = timing.sourceStartSeconds;
    consonant.provenance = row.provenance;
    consonant.confidence = row.confidence;
    consonant.stretchable = false;
    consonant.stretchWeight = 1;

    NativeSegment vowel;
    vowel.id = row.materialRegionId + "-V";
    vowel.alias = row.name;
    vowel.role = NativeSegmentRole::vowel;
    vowel.sourceStartSeconds = timing.alignmentSeconds;
    vowel.sourceEndSeconds = timing.sourceEndSeconds;
    vowel.alignmentSeconds = timing.alignmentSeconds;
    vowel.provenance = row.provenance;
    vowel.confidence = row.confidence;
    vowel.stretchable = true;
    vowel.stretchWeight = 1;

    auto candidate = row;
    candidate.segments = {std::move(consonant), std::move(vowel)};
    candidate.role = NativeSegmentRole::consonant;
    candidate.fixedDurationSeconds = timing.alignmentSeconds - timing.sourceStartSeconds;
    SampleRegionSetting checked = candidate;
    if (!applyPronunciationTiming(checked, timing, error)) return false;
    row = std::move(candidate);
    return true;
}

CvvcTransitionBuild buildCvvcTransition(const SampleRegionSetting& vowelRow,double vowelStart,
    double vowelEnd,const SampleRegionSetting& consonantRow,double consonantStart,double consonantEnd,
    double nextVowelStart,std::optional<double> burst,const juce::String& audioId,
    const juce::String& transitionRegionId,const CvvcPositionConfig& config)
{
    CvvcTransitionBuild build;
    const auto position = planCvvcVc(vowelStart, vowelEnd, consonantStart, consonantEnd, nextVowelStart, burst, config);
    juce::String error;
    if (!cvvcPositionValid(position, consonantEnd > vowelEnd ? consonantEnd : nextVowelStart, error))
    { build.reason = error; return build; }

    SampleRegionSetting row;
    // CVVC spells a V→C transition as the PREVIOUS vowel, an underscore and the
    // NEXT consonant ("e_s" between "de" and "su"). It is never the two whole
    // syllables, and never a bare "-": the alias has to identify exactly which
    // vowel glides into which consonant.
    row.name = cvvcTransitionAlias(vowelRow.name, consonantRow.name);
    row.materialAudioId = audioId;
    row.materialRegionId = transitionRegionId;
    row.pronunciationKind = PronunciationKind::transition;
    row.provenance = "cvvc-position-authority";
    row.confidence = 1.0f;
    row.regionStartSeconds = position.offsetSeconds;
    row.regionEndSeconds = position.cutoffSeconds;
    row.alignmentSeconds = position.preutteranceSeconds;
    row.fixedDurationSeconds = std::max(0.0, position.preutteranceSeconds - position.offsetSeconds);
    row.overlapSeconds = position.overlapSeconds - position.offsetSeconds;
    row.nativeUnpitched = false;
    row.nativeTransition = NativeTransitionShape{1, position.preutteranceSeconds,
        "cvvc-position-authority"};
    if (!validateNativeTransitionShape(*row.nativeTransition, row.regionStartSeconds,
            row.regionEndSeconds, error))
    { build.reason = error; return build; }

    NativeSegment vowel;
    vowel.id = transitionRegionId + "-V";
    vowel.alias = vowelRow.name;
    vowel.role = NativeSegmentRole::vowel;
    vowel.sourceStartSeconds = position.offsetSeconds;
    vowel.sourceEndSeconds = position.preutteranceSeconds;
    vowel.alignmentSeconds = position.offsetSeconds;
    vowel.provenance = "cvvc-position-authority";
    vowel.confidence = 1.0f;
    vowel.stretchable = true;
    vowel.stretchWeight = 1;

    NativeSegment consonant;
    consonant.id = transitionRegionId + "-C";
    consonant.alias = consonantRow.name;
    consonant.role = NativeSegmentRole::consonant;
    consonant.sourceStartSeconds = position.preutteranceSeconds;
    consonant.sourceEndSeconds = position.cutoffSeconds;
    consonant.alignmentSeconds = position.preutteranceSeconds;
    consonant.provenance = "cvvc-position-authority";
    consonant.confidence = 1.0f;
    consonant.stretchable = false;
    consonant.stretchWeight = 1;

    row.segments = {std::move(vowel), std::move(consonant)};
    row.role = NativeSegmentRole::vowel;
    build.row = std::move(row);
    build.ready = true;
    return build;
}
}
