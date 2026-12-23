#include "NativeContextMaterialViews.h"
#include "NativeDatasetAnnotation.h"
#include "PronunciationTiming.h"
#include "JapanesePronunciation.h"
#include "MaterialPreparationTasks.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <iterator>
#include <set>

namespace hachi
{
namespace
{
using juce::String;
using juce::var;
using IO = CommunityDatasetIO;
constexpr double epsilon = 1.e-9;
var object() { return var(new juce::DynamicObject()); }
void put(var& o, const juce::Identifier& key, const var& value) { o.getDynamicObject()->setProperty(key, value); }
bool fail(String& error, const String& text) { error = text; return false; }
String digest(const String& seed) { return juce::SHA256(seed.toRawUTF8(), seed.getNumBytesAsUTF8()).toHexString(); }
bool near(double a, double b) { return std::abs(a - b) <= epsilon; }
bool number(const var& v, double& n)
{
    if (!(v.isInt() || v.isInt64() || v.isDouble())) return false;
    n = static_cast<double>(v); return std::isfinite(n);
}
bool integer(const var& v, int& n)
{
    if (!(v.isInt() || v.isInt64())) return false;
    const auto value = static_cast<juce::int64>(v);
    if (value < 0 || value > 2147483647) return false;
    n = static_cast<int>(value); return true;
}
struct Phone { String symbol; double from = 0, to = 0; bool barrier = false; };
struct Span { String id; int first = 0, count = 0, nucleus = 0; const SampleRegionSetting* base = nullptr; };
struct Inventory
{
    std::set<String> vowels, consonants, special { "SP", "AP", "EP", "GS", "cl" };
};
bool inventory(const var& metadata, Inventory& output, String& error)
{
    const auto inventories = metadata.getProperty("inventories", {});
    const auto read = [&](const char* key, std::set<String>& values) {
        const auto handle = inventories.getProperty(key, {}); const auto* array = handle.getArray();
        if (!array) return fail(error, "Missing declared context inventory: " + String(key));
        for (const auto& value : *array)
        {
            if (!value.isString() || value.toString().isEmpty() || value.toString().containsAnyOf(" \t\r\n"))
                return fail(error, "Invalid declared context inventory: " + String(key));
            values.insert(value.toString());
        }
        return true;
    };
    if (!read("vowels", output.vowels) || !read("consonants", output.consonants) || !read("special", output.special)) return false;
    for (const auto& v : output.vowels)
        if (!output.special.count(v) && output.consonants.count(v)) return fail(error, "Conflicting context C/V inventory: " + v);
    return true;
}
struct ContextInventoryState
{
    const var& provenance;Inventory types;bool checked=false,valid=false;String error;
    explicit ContextInventoryState(const var& value):provenance(value){}
    bool load(String& output)
    {if(!checked){checked=true;valid=inventory(provenance,types,error);}if(!valid)output=error;return valid;}
};
bool baseRowEvidence(const SampleRegionSetting&,const var&,ContextInventoryState&,String&);
bool baseTimingEvidence(const SampleRegionSetting& row, const Phone& head, const Phone& nucleus,
                        double approvedEnd, const Inventory& types, String& error)
{
    if (!types.vowels.count(nucleus.symbol) || nucleus.barrier
        || row.pronunciationKind != PronunciationKind::normal || row.nativeUnpitched || row.nativeTransition
        || !near(row.regionStartSeconds, head.from) || !near(row.regionEndSeconds, approvedEnd)
        || !near(row.alignmentSeconds, nucleus.from) || !near(row.regionStartSeconds + row.fixedDurationSeconds, nucleus.from))
        return fail(error, "Edited or incompatible base timing cannot be reinterpreted as raw context timing");
    return true;
}
// The complete OTTO codec is the comparison authority, including envelopes,
// extended segments, aliases, transition geometry and future supported fields.
bool fingerprint(const OttoMaterialIO::Audio& audio, bool includeTruth, String& output, String& error)
{
    OttoMaterialIO::Document witness; auto copy = audio;
    // Derived acoustic storage is not authoring/source-phone geometry. Moving
    // its single physical owner or refreshing GAME must not invalidate an
    // otherwise unchanged generated view's source proof.
    copy.analysisCache.clear();
    if (includeTruth)
    {
        copy.sourceAnnotation = audio.sourceAnnotation.clone();
        if (auto* o = copy.sourceAnnotation.getDynamicObject()) o->removeProperty("generatedViewSHA");
    }
    else copy.sourceAnnotation = juce::var{};
    witness.audio.push_back(std::move(copy)); String encoded;
    if (!OttoMaterialIO::encode(witness, encoded, error)) return false;
    output = digest(encoded); return true;
}
bool ownedShape(const OttoMaterialIO::Audio& audio,const String& baseId,const String& kind,const String& relativePath,String& error)
{
    if(audio.relativePath!=relativePath||audio.sourceAnnotation.getProperty("derivedFrom",{}).toString()!=baseId
        ||audio.sourceAnnotation.getProperty("viewKind",{}).toString()!=kind
        ||std::any_of(audio.rows.begin(),audio.rows.end(),[](const auto& r){return r.provenance!="openvpi-context";}))
        return fail(error,"Existing context variant is not owned by this projection: "+audio.id);
    return true;
}
bool signatureClaim(const OttoMaterialIO::Audio& audio,const String* actual,String& error)
{
    const auto expected=audio.sourceAnnotation.getProperty("generatedViewSHA",{});
    if(!expected.isString()||expected.toString().length()!=64||(actual&&*actual!=expected.toString()))
        return fail(error,"Edited or unsigned context variant is protected; reconcile it explicitly: "+audio.id);
    return true;
}
bool generatedKind(const OttoMaterialIO::Audio& audio,String& base,String& kind,String& error)
{
    base=audio.sourceAnnotation.getProperty("derivedFrom",{}).toString();kind=audio.sourceAnnotation.getProperty("viewKind",{}).toString();
    return (!base.isEmpty()&&(kind=="context"||kind=="bridge"||kind=="vowelBody"))||fail(error,"Not a generated context view");
}
bool ownsUnedited(const OttoMaterialIO::Audio& audio, const String& baseId, const String& kind,
                  const String& relativePath, String& error)
{
    if(!ownedShape(audio,baseId,kind,relativePath,error)||!signatureClaim(audio,nullptr,error))return false;
    const auto expected = audio.sourceAnnotation.getProperty("generatedViewSHA", {});
    String actual;
    if (!expected.isString() || expected.toString().length() != 64 || !fingerprint(audio, true, actual, error)
        || actual != expected.toString())
        return fail(error, "Edited or unsigned context variant is protected; reconcile it explicitly: " + audio.id);
    return true;
}
bool sourceTruth(const IO::Plan& plan, const IO::PlannedAudio& source, const OttoMaterialIO::Audio& audio,
                 const Inventory& types, std::vector<Phone>& phones, std::vector<Span>& spans, String& error)
{
    const auto truth = audio.sourceAnnotation;
    const auto name = truth.getProperty("name", {}), audioSHA = truth.getProperty("audioSHA", {});
    const auto recordingPath = truth.getProperty("recording", {});
    const auto relative = source.audio.getRelativePathFrom(plan.dataset.root).replaceCharacter('\\', '/');
    if (!name.isString() || !audioSHA.isString() || !recordingPath.isString()
        || truth.getProperty("schema", {}).toString() != "hachi.ds-source.v1"
        || audio.relativePath != relative || plan.dataset.root.getChildFile(audio.relativePath) != source.audio
        || truth.getProperty("recording", {}).toString() != relative)
        return fail(error, "Context source lacks an exact recording identity");
    const auto recording = std::find_if(plan.dataset.recordings.begin(), plan.dataset.recordings.end(), [&](const auto& r) {
        return r.audio == source.audio && r.name == truth.getProperty("name", {}).toString();
    });
    if (recording == plan.dataset.recordings.end() || recording->audioFingerprint.isEmpty()
        || !std::isfinite(recording->physicalDuration) || recording->physicalDuration <= 0
        || truth.getProperty("audioSHA", {}).toString() != recording->audioFingerprint)
        return fail(error, "Context source recording SHA/name does not match the dataset read snapshot");
    auto planned = audio; planned.rows = source.rows; String actualRows, plannedRows;
    if (!fingerprint(audio, false, actualRows, error) || !fingerprint(planned, false, plannedRows, error)) return false;
    if (actualRows != plannedRows) return fail(error, "Context source draft rows disagree with the publish document");
    // Keep owning var handles alive: getProperty(...).getArray() alone dangles.
    const auto phoneValues = truth.getProperty("phones", {}), syllableValues = truth.getProperty("syllables", {});
    const auto* rawPhones = phoneValues.getArray(); const auto* rawSpans = syllableValues.getArray();
    if (!rawPhones || !rawSpans || rawPhones->size() != static_cast<int>(recording->phones.size()))
        return fail(error, "Missing or inconsistent exact source phone/syllable truth");
    double previousEnd = 0;
    for (int i = 0; i < rawPhones->size(); ++i)
    {
        const auto& value = (*rawPhones)[i]; Phone p;
        const auto& original = recording->phones[static_cast<size_t>(i)];
        const auto symbol = value.getProperty("symbol", {}), duration = value.getProperty("durationText", {});
        if (!value.getDynamicObject() || !symbol.isString() || symbol.toString().isEmpty() || !duration.isString()
            || !number(value.getProperty("start", {}), p.from) || !number(value.getProperty("end", {}), p.to)
            || p.from < 0 || p.to < p.from || !near(p.from, previousEnd)
            || symbol.toString() != original.symbol || duration.toString() != original.durationText
            || !near(p.from, original.start) || !near(p.to, original.end))
            return fail(error, "Context raw phone truth differs from the dataset read snapshot");
        p.symbol = symbol.toString();
        const auto event = value.getProperty("eventKind", {});
        if (!event.isVoid() && !event.isString()) return fail(error, "Invalid source event kind");
        p.barrier = types.special.count(p.symbol) != 0 || event.toString().isNotEmpty();
        if (!p.barrier && !types.vowels.count(p.symbol) && !types.consonants.count(p.symbol))
            return fail(error, "Unknown context phone inventory gap: " + p.symbol);
        phones.push_back(std::move(p)); previousEnd = phones.back().to;
    }
    NativeDatasetAnnotation::PhysicalEndProjection projection;
    if (!NativeDatasetAnnotation::physicalEndProjection(truth, projection, error, recording->physicalDuration)) return false;
    if (projection.active && (recording->sourceEndPolicy != IO::SourceEndPolicy::retainRawProjectPlayback
        || !near(projection.maximumOverrun, recording->maximumTailProjectionSeconds)
        || !near(projection.rawEnd, previousEnd))) return fail(error, "Context projection has no matching explicit dataset read authorization");
    if (projection.active) if (const auto* rows = projection.rows.getArray()) for (const auto& approved : *rows)
    {
        const auto row = std::find_if(audio.rows.begin(), audio.rows.end(), [&](const auto& r) { return r.materialRegionId == approved.getProperty("rowId", {}).toString(); });
        if (row == audio.rows.end() || !near(row->regionEndSeconds, projection.physicalEnd))
            return fail(error, "Projected playback-row approval does not match the exact base source row");
    }
    std::vector<bool> covered(phones.size(), false); std::set<String> ids;
    const auto consonantValues = truth.getProperty("declaredConsonants", {});
    if (!consonantValues.isVoid() && !consonantValues.isArray()) return fail(error, "Invalid declared-consonant source ledger");
    if (const auto* declarations = consonantValues.getArray()) for (const auto& value : *declarations)
    {
        int first = 0, count = 0; const auto id = value.getProperty("rowId", {}), alias = value.getProperty("alias", {});
        if (!value.isObject() || !id.isString() || id.toString().isEmpty() || !ids.insert(id.toString()).second
            || !alias.isString() || !integer(value.getProperty("firstPhone", {}), first)
            || !integer(value.getProperty("phoneCount", {}), count) || count != 1 || first >= static_cast<int>(phones.size())
            || value.getProperty("role", {}).toString() != "consonant" || value.hasProperty("nucleusOffset"))
            return fail(error, "Standalone consonant must identify one source C, never a vowel nucleus");
        auto& phone = phones[static_cast<size_t>(first)];
        const auto row = std::find_if(audio.rows.begin(), audio.rows.end(), [&](const auto& r) { return r.materialRegionId == id.toString(); });
        double approvedEnd = phone.to;
        if (!types.consonants.count(phone.symbol) || phone.barrier || covered[static_cast<size_t>(first)] || phone.to <= phone.from
            || alias.toString() != phone.symbol || row == audio.rows.end()
            || !NativeDatasetAnnotation::approvedPlaybackEnd(truth, id.toString(), first, count, phone.to, approvedEnd, error, recording->physicalDuration)
            || row->pronunciationKind != PronunciationKind::normal || !row->nativeUnpitched || row->nativeTransition
            || row->role != NativeSegmentRole::consonant || row->name != phone.symbol || !row->additionalAliases.isEmpty()
            || !near(row->regionStartSeconds, phone.from) || !near(row->regionEndSeconds, approvedEnd)
            || !near(row->alignmentSeconds, phone.from) || !near(row->fixedDurationSeconds, approvedEnd - phone.from))
            return fail(error, "Declared standalone-C geometry/inventory differs from its exact physical source phone");
        covered[static_cast<size_t>(first)] = true;
        phone.barrier = true; // local planning only; raw sourceAnnotation is never rewritten
    }
    int endPhone = 0;
    for (const auto& value : *rawSpans)
    {
        Span s; const auto id = value.getProperty("rowId", {}), alias = value.getProperty("alias", {});
        if (!value.getDynamicObject() || !id.isString() || id.toString().isEmpty() || !alias.isString() || alias.toString().isEmpty()
            || !integer(value.getProperty("firstPhone", {}), s.first) || !integer(value.getProperty("phoneCount", {}), s.count)
            || !integer(value.getProperty("nucleusOffset", {}), s.nucleus) || s.count <= 0 || s.nucleus >= s.count
            || s.first > static_cast<int>(phones.size()) - s.count || s.first < endPhone || !ids.insert(id.toString()).second)
            return fail(error, "Invalid/duplicate source syllable phone span");
        s.id = id.toString();
        const auto row = std::find_if(audio.rows.begin(), audio.rows.end(), [&](const auto& r) { return r.materialRegionId == s.id; });
        if (row == audio.rows.end()) return fail(error, "Source syllable has no exact base pronunciation identity");
        s.base = &*row;
        const auto& head = phones[static_cast<size_t>(s.first)]; const auto& last = phones[static_cast<size_t>(s.first + s.count - 1)];
        const auto& nucleus = phones[static_cast<size_t>(s.first + s.nucleus)];
        double approvedEnd = last.to;
        if (!NativeDatasetAnnotation::approvedPlaybackEnd(truth, row->materialRegionId, s.first, s.count, last.to,
            approvedEnd, error, recording->physicalDuration) || !baseTimingEvidence(*row, head, nucleus, approvedEnd, types, error)) return false;
        if (projection.active && nucleus.from >= row->regionEndSeconds - epsilon)
            return fail(error, "Projected source vowel nucleus has no physical PCM support");
        for (int i = s.first; i < s.first + s.count; ++i)
        {
            if (phones[static_cast<size_t>(i)].barrier || covered[static_cast<size_t>(i)])
                return fail(error, "Source syllable crosses an event barrier or another syllable");
            covered[static_cast<size_t>(i)] = true;
        }
        endPhone = s.first + s.count; spans.push_back(s);
    }
    for (size_t i = 0; i < phones.size(); ++i)
        if (!phones[i].barrier && !covered[i]) return fail(error, "Source syllables leave an uncovered speech phone");
    return true;
}
var descriptor(const SampleRegionSetting& row, const SampleRegionSetting& base, const String& kind,
               const String& previous, const String& consonant, const String& vowel,
               const Span& span, double consonantStart, double vowelStart)
{
    auto v = object(); put(v, "rowId", row.materialRegionId); put(v, "baseRowId", base.materialRegionId);
    put(v, "baseAlias", base.name); put(v, "kind", kind); put(v, "previousVowel", previous);
    put(v, "consonant", consonant); put(v, "vowel", vowel); put(v, "firstPhone", span.first);
    put(v, "phoneCount", span.count); put(v, "nucleusOffset", span.nucleus); put(v, "consonantStart", consonantStart);
    put(v, "vowelStart", vowelStart); put(v, "physicalContext", true); return v;
}
}

namespace
{
bool pureVowelSource(const OttoMaterialIO::Audio& audio,const String& rowId,
    const String& selectedAlias,ContextInventoryState& ledger,const std::function<bool(String&)>& generated,
    String& canonicalVowel,String& error)
{
    error.clear();canonicalVowel.clear();const SampleRegionSetting* row=nullptr;
    for(const auto& r:audio.rows)if(r.materialRegionId==rowId){if(row)return fail(error,"Ambiguous pure-V source row");row=&r;}
    if(!row||row->materialAudioId!=audio.id||row->pronunciationKind!=PronunciationKind::normal||row->nativeTransition||row->nativeUnpitched
        ||!near(row->regionStartSeconds,row->alignmentSeconds)||!near(row->fixedDurationSeconds,0))return fail(error,"Pure-V source needs normal P-start/C0 physical geometry");
    const auto alias=selectedAlias.isEmpty()?row->name:selectedAlias;
    if(alias!=row->name&&!row->additionalAliases.contains(alias))return fail(error,"Pure-V alias is not part of its exact source row");
    const auto segments=SampleSettings::nativeSegmentsFor(*row);
    if(segments.empty()||std::any_of(segments.begin(),segments.end(),[](const auto& s){return s.role!=NativeSegmentRole::vowel;}))
        return fail(error,"Pure-V source has consonant or unknown support");
    const auto& truth=audio.sourceAnnotation;
    if(truth.isVoid())
    {
        // Existing ordinary bank declaration only: one conventional pure-V
        // alias, or its proved - V / same-V prefix. Never guess n as nasal N.
        const auto unit=[](const String& text)->String
        {const auto value=kanaMoraToRomaji(text);return value=="a"||value=="i"||value=="u"||value=="e"||value=="o"?value:String{};};
        auto words=juce::StringArray::fromTokens(alias," \t","\"");words.removeEmptyStrings();
        if(words.size()==1)canonicalVowel=unit(words[0]);
        else if(words.size()==2)
        {const auto vowel=unit(words[1]);if(vowel.isNotEmpty()&&(words[0]=="-"||unit(words[0])==vowel))canonicalVowel=vowel;}
        return canonicalVowel.isNotEmpty()||fail(error,"No original pure-V phone declaration (alias spelling is not nasal proof)");
    }
    const bool derived=truth.getProperty("derivedFrom",{}).toString().isNotEmpty();
    if(derived?!generated(error):!baseRowEvidence(*row,truth,ledger,error))return false;
    if(!ledger.load(error))return false;const auto& types=ledger.types;
    const auto spans=truth.getProperty(derived?"viewRows":"syllables",{});var span;
    if(const auto* values=spans.getArray())for(const auto& s:*values)if(s.getProperty("rowId",{}).toString()==rowId)
    {if(span.isObject())return fail(error,"Duplicate pure-V raw span");span=s;}
    int first=0,count=0,nucleus=0;
    const auto values=truth.getProperty("phones",{});const auto* phones=values.getArray();
    if(!span.isObject()||!integer(span.getProperty("firstPhone",{}),first)||!integer(span.getProperty("phoneCount",{}),count)
        ||!integer(span.getProperty("nucleusOffset",{}),nucleus)||count!=1||nucleus!=0||!phones||first>=phones->size())
        return fail(error,"A CV-derived body is not an independent pure-V pronunciation");
    const auto& phone=(*phones)[first];const auto symbol=phone.getProperty("symbol",{}).toString();double from=0,to=0;
    if(!types.vowels.count(symbol)||types.special.count(symbol)||phone.getProperty("eventKind",{}).toString().isNotEmpty()
        ||!number(phone.getProperty("start",{}),from)||!number(phone.getProperty("end",{}),to)||to<=from
        ||!near(from,row->regionStartSeconds))return fail(error,"Pure-V identity disagrees with its original inventory/source phone");
    canonicalVowel=symbol;return true;
}
}
bool NativeContextMaterialViews::validatePureVowelSource(const OttoMaterialIO::Audio& audio,const String& rowId,
    const String& selectedAlias,const var& provenance,String& canonicalVowel,String& error)
{
    ContextInventoryState ledger(provenance);
    return pureVowelSource(audio,rowId,selectedAlias,ledger,[&](String& why){return validateGeneratedView(audio,why);},canonicalVowel,error);
}

bool NativeContextMaterialViews::declaredScorePhones(const var& provenance,const String& label,String& consonant,String& vowel,String& error)
{
    consonant.clear();vowel.clear();error.clear();Inventory types;if(!inventory(provenance,types,error))return false;
    const auto key=kanaMoraToRomaji(label.trim());const auto rules=provenance.getProperty("dictionary",{}).getProperty("json",{}).getProperty("syllables",{});
    var value=rules.getProperty(key,{});if(value.getDynamicObject()!=nullptr)value=value.getProperty("phones",{});
    juce::StringArray phones;if(const auto* a=value.getArray())
    {for(const auto& p:*a){if(!p.isString())return fail(error,"Target dictionary phone must be a string");phones.add(p.toString().trim());}}
    else if(value.isString())phones=juce::StringArray::fromTokens(value.toString()," \t","\"");phones.trim();phones.removeEmptyStrings();
    if(phones.isEmpty())return fail(error,"Target pronunciation has no exact captured dictionary declaration");
    for(int i=0;i<phones.size();++i)
    {
        const auto& p=phones[i];if(types.special.count(p)||(i+1==phones.size()?!types.vowels.count(p):!types.consonants.count(p)))
            return fail(error,"Target declaration is not a supported single-nucleus C/V pronunciation");
        if(i+1==phones.size())vowel=p;else{if(consonant.isNotEmpty())consonant+=" ";consonant+=p;}
    }
    return true;
}

namespace
{
bool bridgeVowelBodySource(const OttoMaterialIO::Audio& audio,const String& rowId,
    ContextInventoryState& ledger,const std::function<bool(String&)>& generated,String& vowel,String& originConsonant,String& error)
{
    error.clear();vowel.clear();originConsonant.clear();const SampleRegionSetting* row=nullptr;
    for(const auto& r:audio.rows)if(r.materialRegionId==rowId){if(row)return fail(error,"Duplicate bridge-body source row");row=&r;}
    if(!row||row->materialAudioId!=audio.id||row->pronunciationKind!=PronunciationKind::normal||row->nativeTransition||row->nativeUnpitched
        ||!near(row->regionStartSeconds,row->alignmentSeconds)||!near(row->fixedDurationSeconds,0))return fail(error,"Bridge-body source requires actual normal P-start/C0 geometry");
    const auto segments=SampleSettings::nativeSegmentsFor(*row);
    if(segments.empty()||std::any_of(segments.begin(),segments.end(),[](const auto& s){return s.role!=NativeSegmentRole::vowel;}))return fail(error,"Bridge-body source has non-vowel playback support");
    const auto& truth=audio.sourceAnnotation;if(truth.isVoid())return fail(error,"Automatic bridge body requires imported raw-phone proof, not a conventional alias");
    const bool derived=truth.getProperty("derivedFrom",{}).toString().isNotEmpty();
    if(!derived)return pureVowelSource(audio,rowId,row->name,ledger,generated,vowel,error);
    if(truth.getProperty("viewKind",{}).toString()!="vowelBody"||!generated(error))return fail(error,"Bridge body is not an unedited signed vowelBody");
    if(!ledger.load(error))return false;const auto& types=ledger.types;var span;
    const auto values=truth.getProperty("viewRows",{});if(const auto* a=values.getArray())for(const auto& d:*a)if(d.getProperty("rowId",{}).toString()==rowId)
    {if(!span.isVoid())return fail(error,"Duplicate bridge-body raw descriptor");span=d;}
    int first=0,count=0,nucleus=0;const auto phoneValues=truth.getProperty("phones",{});const auto* phones=phoneValues.getArray();
    if(!span.isObject()||span.getProperty("kind",{}).toString()!="vowelBody"||!bool(span.getProperty("physicalContext",false))
        ||!integer(span.getProperty("firstPhone",{}),first)||!integer(span.getProperty("phoneCount",{}),count)||!integer(span.getProperty("nucleusOffset",{}),nucleus)
        ||!phones||count<1||nucleus!=count-1||first>phones->size()-count)return fail(error,"Bridge body lacks an exact raw single-nucleus span");
    double previous=0;for(int i=0;i<count;++i)
    {
        const auto& p=(*phones)[first+i];const auto symbol=p.getProperty("symbol",{}).toString();double from=0,to=0;
        if(!number(p.getProperty("start",{}),from)||!number(p.getProperty("end",{}),to)||to<=from||(i&&!near(from,previous))
            ||types.special.count(symbol)||p.getProperty("eventKind",{}).toString().isNotEmpty()
            ||(i==nucleus?!types.vowels.count(symbol):!types.consonants.count(symbol)))return fail(error,"Bridge body raw phone inventory/domain is invalid");
        previous=to;if(i==nucleus){if(!near(from,row->regionStartSeconds))return fail(error,"Bridge body does not start at its exact raw vowel P");vowel=symbol;}
        else{if(originConsonant.isNotEmpty())originConsonant+=" ";originConsonant+=symbol;}
    }
    double end=previous;if(!NativeDatasetAnnotation::approvedPlaybackEnd(truth,span.getProperty("baseRowId",{}).toString(),first,count,previous,end,error))return false;
    if(!near(row->regionEndSeconds,end)||span.getProperty("vowel",{}).toString()!=vowel||span.getProperty("consonant",{}).toString()!=originConsonant)
        return fail(error,"Bridge-body exact playback end or origin phone descriptor changed");
    return true;
}

}
bool NativeContextMaterialViews::validateBridgeVowelBodySource(const OttoMaterialIO::Audio& audio,const String& rowId,
    const var& provenance,String& vowel,String& originConsonant,String& error)
{
    ContextInventoryState ledger(provenance);
    return bridgeVowelBodySource(audio,rowId,ledger,[&](String& why){return validateGeneratedView(audio,why);},vowel,originConsonant,error);
}

namespace
{
struct ContextVariantState
{
    struct ParsedPhone{String symbol;bool noEvent=false,startValid=false,endValid=false;double from=0,to=0;};
    struct Descriptor
    {
        bool object=false,physical=false,firstValid=false,nucleusValid=false,countValid=false;
        String kind,previousVowel,consonant,vowel;int first=0,nucleus=0,count=0;double consonantStart=-1,vowelStart=-1;
    };
    const OttoMaterialIO::Audio& audio;
    bool generatedChecked=false,generatedValid=false,parsed=false,hasPhones=false;
    String generatedError;std::size_t fullChecks=0;
    std::map<String,const SampleRegionSetting*> rows;
    std::map<String,Descriptor> descriptors;std::set<String> duplicateRows,duplicateDescriptors;
    std::vector<ParsedPhone> phones;
    struct BridgeBodyResult { bool valid=false;String vowel,origin,error; };
    std::map<String,BridgeBodyResult> bridgeBodies;
    explicit ContextVariantState(const OttoMaterialIO::Audio& value):audio(value){}
    bool generated(String& error)
    {
        if(!generatedChecked){generatedChecked=true;generatedValid=NativeContextMaterialViews::validateGeneratedView(audio,generatedError);}
        if(!generatedValid)error=generatedError;return generatedValid;
    }
    void parse()
    {
        if(parsed)return;parsed=true;
        for(const auto& row:audio.rows)if(!rows.emplace(row.materialRegionId,&row).second)duplicateRows.insert(row.materialRegionId);
        const auto spans=audio.sourceAnnotation.getProperty("viewRows",{});
        if(const auto* values=spans.getArray())for(const auto& value:*values)
        {
            Descriptor d;d.object=value.isObject();d.kind=value.getProperty("kind",{}).toString();d.physical=bool(value.getProperty("physicalContext",false));
            d.firstValid=integer(value.getProperty("firstPhone",{}),d.first);d.nucleusValid=integer(value.getProperty("nucleusOffset",{}),d.nucleus);
            d.countValid=integer(value.getProperty("phoneCount",{}),d.count);d.previousVowel=value.getProperty("previousVowel",{}).toString();
            d.consonant=value.getProperty("consonant",{}).toString();d.vowel=value.getProperty("vowel",{}).toString();
            d.consonantStart=double(value.getProperty("consonantStart",-1));d.vowelStart=double(value.getProperty("vowelStart",-1));
            const auto id=value.getProperty("rowId",{}).toString();if(!descriptors.emplace(id,std::move(d)).second)duplicateDescriptors.insert(id);
        }
        const auto values=audio.sourceAnnotation.getProperty("phones",{});const auto* array=values.getArray();hasPhones=array!=nullptr;
        if(array){phones.reserve(std::size_t(array->size()));for(const auto& value:*array)
        {
            ParsedPhone p;p.symbol=value.getProperty("symbol",{}).toString();p.noEvent=value.getProperty("eventKind",{}).toString().isEmpty();
            p.startValid=number(value.getProperty("start",{}),p.from);p.endValid=number(value.getProperty("end",{}),p.to);phones.push_back(std::move(p));
        }}
    }
};
bool fullConsonantProof(ContextVariantState& state,const String& rowId,ContextInventoryState& ledger,String& error)
{
    error.clear();++state.fullChecks;const auto& audio=state.audio;const auto& truth=audio.sourceAnnotation;
    if(truth.getProperty("derivedFrom",{}).toString().isEmpty()||truth.getProperty("viewKind",{}).toString()!="bridge"
        ||!state.generated(error))return fail(error,"Automatic complete-C bridge requires an exact signed context bridge view: "+rowId);
    const auto sha=truth.getProperty("audioSHA",{}).toString();
    if(truth.getProperty("schema",{}).toString()!="hachi.ds-source.v1"||sha.length()!=64||!sha.containsOnly("0123456789abcdef"))
        return fail(error,"Complete-C bridge lacks original recording evidence");
    state.parse();if(state.duplicateRows.count(rowId))return fail(error,"Ambiguous complete-C bridge row");
    const auto found=state.rows.find(rowId);const auto* row=found==state.rows.end()?nullptr:found->second;
    if(!row||row->materialAudioId!=audio.id||row->pronunciationKind!=PronunciationKind::transition||!row->nativeTransition
        ||row->nativeUnpitched||row->connectedNextRegionId.isNotEmpty()
        ||!validateNativeTransitionShape(*row->nativeTransition,row->regionStartSeconds,row->regionEndSeconds,error))
        return fail(error,"Complete-C bridge is not one independent typed transition");
    if(state.duplicateDescriptors.count(rowId))return fail(error,"Ambiguous complete-C bridge descriptor");
    const auto description=state.descriptors.find(rowId);
    if(description==state.descriptors.end())return fail(error,"Complete-C bridge has no exact single-nucleus raw phone span");
    const auto& d=description->second;const int first=d.first,nucleus=d.nucleus,count=d.count;
    if(!d.object||d.kind!="VC"||!d.physical||!d.firstValid||!d.nucleusValid||!d.countValid
        ||!state.hasPhones||first<1||nucleus<1||nucleus>=int(state.phones.size())||count-1!=nucleus||first>=int(state.phones.size())||count>int(state.phones.size())-first)
        return fail(error,"Complete-C bridge has no exact single-nucleus raw phone span");
    if(!ledger.load(error))return false;const auto& types=ledger.types;
    const auto& previous=state.phones[std::size_t(first-1)];const auto& head=state.phones[std::size_t(first)];const auto& vowel=state.phones[std::size_t(first+nucleus)];
    const auto& previousVowel=previous.symbol;const auto& currentVowel=vowel.symbol;
    const auto speech=[&](const ContextVariantState::ParsedPhone& p){return p.noEvent&&!types.special.count(p.symbol);};
    const double previousBegin=previous.from,previousEnd=previous.to,vowelBegin=vowel.from,vowelEnd=vowel.to;
    if(!speech(previous)||!speech(vowel)||!types.vowels.count(previousVowel)||!types.vowels.count(currentVowel)
        ||!previous.startValid||!previous.endValid||!vowel.startValid||!vowel.endValid
        ||previousEnd<=previousBegin||vowelEnd<=vowelBegin)return fail(error,"Complete-C bridge crosses a non-vowel/barrier source domain");
    String consonants;double cursor=previousEnd;
    for(int i=first;i<first+nucleus;++i)
    {
        const auto& p=state.phones[std::size_t(i)];
        if(!speech(p)||!types.consonants.count(p.symbol)||!p.startValid||!p.endValid||!near(p.from,cursor)||p.to<=p.from)
            return fail(error,"Complete-C bridge has a missing/overlapping/unsupported C phone");
        if(consonants.isNotEmpty())consonants+=" ";consonants+=p.symbol;cursor=p.to;
    }
    if(!near(cursor,vowelBegin)||row->regionStartSeconds<previousBegin||row->regionStartSeconds>=previousEnd
        ||!near(row->nativeTransition->boundarySourceSeconds,previousEnd)||!near(row->regionEndSeconds,vowelBegin)
        ||!near(row->alignmentSeconds,row->regionStartSeconds)||!near(row->fixedDurationSeconds,0)
        ||row->name!=previousVowel+"_"+consonants.replaceCharacter(' ','+')||d.previousVowel!=previousVowel||d.consonant!=consonants||d.vowel!=currentVowel
        ||!near(d.consonantStart,head.from)||!near(d.vowelStart,vowelBegin))
        return fail(error,"Complete-C bridge timing does not own every original C sample through source P");
    return true;
}
}
struct NativeContextMaterialViews::ValidationSession::Impl
{
    std::shared_ptr<const OttoMaterialIO::Document> document;
    ContextInventoryState inventory;String byteSHA;
    std::map<String,std::unique_ptr<ContextVariantState>> variants;std::set<String> duplicateAudio;
    explicit Impl(std::shared_ptr<const OttoMaterialIO::Document> value):document(std::move(value)),inventory(document->sourceProvenance),
        byteSHA(document->fingerprint.getSize()?juce::SHA256(document->fingerprint).toHexString():String{})
    {for(const auto& audio:document->audio)if(!variants.emplace(audio.id,std::make_unique<ContextVariantState>(audio)).second)duplicateAudio.insert(audio.id);}
    ContextVariantState* find(const String& id,String& error)
    {
        if(duplicateAudio.count(id)){fail(error,"Ambiguous generated audio identity");return nullptr;}
        const auto at=variants.find(id);if(at==variants.end()){fail(error,"Missing generated audio identity");return nullptr;}return at->second.get();
    }
};
NativeContextMaterialViews::ValidationSession::ValidationSession(std::shared_ptr<const OttoMaterialIO::Document> document)
    :impl(document?std::make_unique<Impl>(std::move(document)):nullptr){}
NativeContextMaterialViews::ValidationSession::~ValidationSession()=default;
bool NativeContextMaterialViews::ValidationSession::prime(const std::vector<String>& ids,String& error,unsigned workers,IO::Cancel cancel)
{
    error.clear();if(!impl)return fail(error,"Missing immutable generated document");
    std::vector<ContextVariantState*> states;std::set<String> seen;
    for(const auto& id:ids)if(seen.insert(id).second){auto* state=impl->find(id,error);if(!state)return false;states.push_back(state);}
    std::vector<std::size_t> generated;std::vector<int> generatedAt(states.size(),-1);
    for(std::size_t i=0;i<states.size();++i)if(states[i]->audio.sourceAnnotation.getProperty("derivedFrom",{}).toString().isNotEmpty())
    {
        if(states[i]->generatedChecked){if(!states[i]->generatedValid){error=states[i]->generatedError;return false;}continue;}
        generatedAt[i]=int(generated.size());generated.push_back(i);
    }
    std::vector<OttoMaterialIO::Audio> witnesses(generated.size());std::vector<String> errors(generated.size());
    const auto copy=[&](std::size_t i)
    {
        const auto& audio=states[generated[i]]->audio;String base,kind;
        if(!generatedKind(audio,base,kind,errors[i])||!ownedShape(audio,base,kind,audio.relativePath,errors[i])||!signatureClaim(audio,nullptr,errors[i]))return;
        auto witness=audio;witness.analysisCache.clear();witness.sourceAnnotation=audio.sourceAnnotation.clone();
        auto* metadata=witness.sourceAnnotation.getDynamicObject();if(!metadata){errors[i]="Unsupported dataset metadata schema";return;}
        metadata->removeProperty("generatedViewSHA");witnesses[i]=std::move(witness);
    };
    if(!material_preparation::run(generated.size(),workers,copy,error,cancel))return false;
    for(std::size_t i=0;i<errors.size();++i)if(errors[i].isNotEmpty())
    {auto& state=*states[generated[i]];state.generatedChecked=true;state.generatedValid=false;state.generatedError=errors[i];error=errors[i];return false;}
    std::vector<String> texts;
    // Same canonical writer and ONE complete aggregate safety decode. Each
    // standalone section is byte-identical to old encode(singleAudio), including
    // its own v1/v2 header. Every claimed old SHA is compared, not sampled.
    if(!generated.empty()&&!OttoMaterialIO::encodeWitnesses(witnesses,texts,error,workers))return false;
    const auto verify=[&](std::size_t i)
    {
        auto& state=*states[i];state.parse();const auto at=generatedAt[i];
        if(at>=0){const auto actual=digest(texts[std::size_t(at)]);state.generatedChecked=true;state.generatedValid=signatureClaim(state.audio,&actual,state.generatedError);}
    };
    if(!material_preparation::run(states.size(),workers,verify,error,cancel))return false;
    for(const auto* state:states)if(state->generatedChecked&&!state->generatedValid){error=state->generatedError;return false;}
    // The raw phone/descriptor parse is a pure function of one immutable
    // variant. Doing it lazily inside every per-row proof serialised it on the
    // caller thread (measured ~37 s of a 49 s commit on a real lane); parse the
    // whole batch here with the same bounded worker pool instead.
    const auto parseVariant=[&](std::size_t i){states[i]->parse();};
    if(!material_preparation::run(states.size(),workers,parseVariant,error,cancel))return false;
    return true;
}
bool NativeContextMaterialViews::ValidationSession::validateGeneratedView(const String& audioId,String& error)
{error.clear();if(!impl)return fail(error,"Missing immutable generated document");const auto state=impl->find(audioId,error);return state&&state->generated(error);}
bool NativeContextMaterialViews::ValidationSession::validateFullConsonantBridge(const String& audioId,const String& rowId,String& error)
{error.clear();if(!impl)return fail(error,"Missing immutable generated document");const auto state=impl->find(audioId,error);return state&&fullConsonantProof(*state,rowId,impl->inventory,error);}
bool NativeContextMaterialViews::ValidationSession::validateBridgeVowelBodySource(const String& audioId,const String& rowId,
    String& vowel,String& origin,String& error)
{
    error.clear();vowel.clear();origin.clear();if(!impl)return fail(error,"Missing immutable generated document");
    auto* state=impl->find(audioId,error);if(!state)return false;
    const auto [at,first]=state->bridgeBodies.try_emplace(rowId);auto& result=at->second;
    if(first)result.valid=bridgeVowelBodySource(state->audio,rowId,impl->inventory,
        [&](String& why){return state->generated(why);},result.vowel,result.origin,result.error);
    vowel=result.vowel;origin=result.origin;error=result.error;return result.valid;
}
NativeContextMaterialViews::ValidationSession::Statistics NativeContextMaterialViews::ValidationSession::statistics() const
{
    Statistics out;if(!impl)return out;out.inventoryParses=impl->inventory.checked?1:0;
    for(const auto& [id,state]:impl->variants){juce::ignoreUnused(id);out.generatedSignatureChecks+=state->generatedChecked?1:0;out.variantParses+=state->parsed?1:0;out.fullConsonantChecks+=state->fullChecks;}return out;
}
String NativeContextMaterialViews::ValidationSession::manifestSHA256() const
{return impl?impl->byteSHA:String{};}
bool NativeContextMaterialViews::validateFullConsonantBridge(const OttoMaterialIO::Audio& audio,const String& rowId,const var& provenance,String& error)
{ContextVariantState state(audio);ContextInventoryState ledger(provenance);return fullConsonantProof(state,rowId,ledger,error);}

namespace
{
bool baseRowEvidence(const SampleRegionSetting& row,const var& annotation,ContextInventoryState& ledger,String& error)
{
    error.clear();
    const auto sha = annotation.getProperty("audioSHA", {}).toString();
    if (annotation.getProperty("schema", {}).toString() != "hachi.ds-source.v1"
        || sha.length() != 64 || !sha.containsOnly("0123456789abcdef"))
        return fail(error, "Base row lacks exact imported recording evidence");
    if(!ledger.load(error))return false;const auto& types=ledger.types;
    const auto phoneValues = annotation.getProperty("phones", {}), spans = annotation.getProperty("syllables", {});
    const auto* phones = phoneValues.getArray(); const auto* syllables = spans.getArray();
    if (!phones || !syllables) return fail(error, "Base row lacks original phone spans");
    var span;
    for (const auto& candidate : *syllables) if (candidate.getProperty("rowId", {}).toString() == row.materialRegionId)
    { if (!span.isVoid()) return fail(error, "Duplicate original row span"); span = candidate; }
    int first = 0, count = 0, nucleus = 0;
    if (!span.isObject() || !integer(span.getProperty("firstPhone", {}), first)
        || !integer(span.getProperty("phoneCount", {}), count) || !integer(span.getProperty("nucleusOffset", {}), nucleus)
        || count <= 0 || nucleus != count - 1 || first > phones->size() - count)
        return fail(error, "Missing or unsupported original simple CV/V phone span");
    std::vector<Phone> selected;
    for (int j = 0; j < count; ++j)
    {
        const auto& value = (*phones)[first + j]; Phone p;
        const auto symbol = value.getProperty("symbol", {}); const auto event = value.getProperty("eventKind", {});
        if (!value.isObject() || !symbol.isString() || symbol.toString().isEmpty()
            || !number(value.getProperty("start", {}), p.from) || !number(value.getProperty("end", {}), p.to)
            || p.from < 0 || p.to <= p.from || (j && !near(p.from, selected.back().to)))
            return fail(error, "Invalid original source phone boundaries");
        p.symbol = symbol.toString(); p.barrier = types.special.count(p.symbol) != 0 || !event.toString().isEmpty();
        if (p.barrier || (j < nucleus ? !types.consonants.count(p.symbol) : !types.vowels.count(p.symbol)))
            return fail(error, "Base row crosses a barrier or unsupported C/V inventory");
        selected.push_back(std::move(p));
    }
    double approvedEnd = selected.back().to;
    if (!NativeDatasetAnnotation::approvedPlaybackEnd(annotation, row.materialRegionId, first, count, selected.back().to, approvedEnd, error)) return false;
    if (nucleus >= 0 && selected[static_cast<std::size_t>(nucleus)].from >= approvedEnd - epsilon)
        return fail(error, "Base row vowel nucleus has no real playback support");
    return baseTimingEvidence(row, selected.front(), selected[static_cast<std::size_t>(nucleus)], approvedEnd, types, error);
}
}
bool NativeContextMaterialViews::validateBaseRowEvidence(const SampleRegionSetting& row,const var& annotation,
    const var& provenance,String& error)
{
    ContextInventoryState ledger(provenance);
    return baseRowEvidence(row,annotation,ledger,error);
}

bool NativeContextMaterialViews::validateGeneratedView(const OttoMaterialIO::Audio& audio,String& error)
{
    error.clear();String base,kind;if(!generatedKind(audio,base,kind,error))return false;
    return ownsUnedited(audio,base,kind,audio.relativePath,error);
}

bool NativeContextMaterialViews::append(IO::Plan& plan, const Options& options,
                                        Report& report, String& error, IO::Cancel cancel)
{
    error.clear(); report = {};
    if (!options.enabled) return true;
    if (!plan.ready || plan.published) return fail(error, "Context views require an unpublished ready dataset plan");
    if (!std::isfinite(options.maximumPrefixSeconds) || !std::isfinite(options.prefixFraction)
        || !std::isfinite(options.minimumPrefixSeconds) || options.minimumPrefixSeconds <= epsilon
        || options.maximumPrefixSeconds > .070 || options.maximumPrefixSeconds < options.minimumPrefixSeconds
        || options.prefixFraction <= 0 || options.prefixFraction > 1)
        return fail(error, "Invalid source context prefix policy (maximum 70 ms)");
    if (!OttoMaterialIO::validate(plan.document, error)) return false;
    Inventory types; if (!inventory(plan.document.sourceProvenance, types, error)) return false;
    const auto& document = plan.document; Report built;
    std::vector<OttoMaterialIO::AudioReplacement> replacements; std::vector<String> removals;
    std::vector<IO::PlannedAudio> additions; std::set<String> projectedIds, sourceIds;
    struct View { String suffix, kind; std::vector<SampleRegionSetting> rows; juce::Array<var> descriptors; };
    for (const auto& source : plan.audio)
    {
        if (cancel && cancel()) return fail(error, "Context view preparation cancelled");
        if (!sourceIds.insert(source.audioId).second) return fail(error, "Duplicate planned annotation identity");
        const auto original = std::find_if(plan.document.audio.begin(), plan.document.audio.end(), [&](const auto& a) { return a.id == source.audioId; });
        if (original == plan.document.audio.end()) return fail(error, "Dataset annotation variant disappeared");
        if (original->sourceAnnotation.getProperty("derivedFrom", {}).toString().isNotEmpty()) continue;
        // Input stays immutable until the ONE final batch merge, so row/phone
        // proof pointers remain stable without per-record document/audio copies.
        const auto& baseAudio = *original; const auto truth = baseAudio.sourceAnnotation;
        std::vector<Phone> phones; std::vector<Span> spans;
        if (!sourceTruth(plan, source, baseAudio, types, phones, spans, error)) return false;
        std::vector<View> views {{"_ctx_vcv", "context"}, {"_ctx_vc", "bridge"}, {"_ctx_v", "vowelBody"}};
        for (size_t si = 0; si < spans.size(); ++si)
        {
            if (cancel && cancel()) return fail(error, "Context view preparation cancelled");
            const auto& span = spans[si]; const auto& base = *span.base;
            const auto& head = phones[static_cast<size_t>(span.first)];
            const auto& nucleus = phones[static_cast<size_t>(span.first + span.nucleus)];
            int nuclei = 0; bool shape = span.nucleus == span.count - 1;
            String consonant;
            for (int j = 0; j < span.count; ++j)
            {
                const auto& p = phones[static_cast<size_t>(span.first + j)];
                if (types.vowels.count(p.symbol)) ++nuclei;
                if (p.to <= p.from || (j < span.nucleus && !types.consonants.count(p.symbol))) shape = false;
                if (j < span.nucleus) { if (j) consonant += " "; consonant += p.symbol; }
            }
            if (!shape || nuclei != 1)
            {
                built.warnings.add("Context view skipped unsupported multi-nucleus/coda/zero-duration speech span: " + base.name);
                continue; // Keep the exact base/raw facts; never invent a vowel identity.
            }
            if (options.vowelBodies && consonant.isNotEmpty())
            {
                auto row = base; row.materialAudioId = source.audioId + views[2].suffix;
                row.materialRegionId = "p_ctx_" + digest(source.audioId + "|" + span.id + "|vowelBody"); row.provenance = "openvpi-context";
                row.connectedNextRegionId.clear(); row.nativePronunciationEdges.reset(); row.nativeTransition.reset(); row.vowelSplitsExplicit = false;
                if (!applyPronunciationTiming(row, {nucleus.from, base.regionEndSeconds, nucleus.from, nucleus.from, 0, false}, error)) return false;
                row.role = NativeSegmentRole::vowel;
                views[2].descriptors.add(descriptor(row, base, "vowelBody", {}, consonant, nucleus.symbol, span, head.from, nucleus.from));
                views[2].rows.push_back(std::move(row)); ++built.vowelBodies;
            }
            if (span.first == 0 || si == 0) continue;
            const auto& previousSpan = spans[si - 1]; const auto& previous = phones[static_cast<size_t>(span.first - 1)];
            if (previousSpan.first + previousSpan.count != span.first || previous.barrier || !types.vowels.count(previous.symbol)
                || previous.to <= previous.from || !near(previous.to, head.from)
                || previousSpan.base->connectedNextRegionId != base.materialRegionId) continue;
            const double prefix = std::min(options.maximumPrefixSeconds, (previous.to - previous.from) * options.prefixFraction);
            if (prefix < options.minimumPrefixSeconds)
            { built.warnings.add("Source vowel too short for a context prefix: " + source.audio.getFileName() + " / " + base.name); continue; }
            const double begin = previous.to - prefix;
            if (options.contextual)
            {
                auto row = base; row.name = previous.symbol + " " + base.name; row.additionalAliases.clear();
                row.materialAudioId = source.audioId + views[0].suffix;
                row.materialRegionId = "p_ctx_" + digest(source.audioId + "|" + span.id + "|context|" + String(begin, 17)); row.provenance = "openvpi-context";
                row.connectedNextRegionId.clear(); row.nativePronunciationEdges.reset(); row.nativeTransition.reset(); row.vowelSplitsExplicit = false;
                if (!applyPronunciationTiming(row, {begin, base.regionEndSeconds, nucleus.from, nucleus.from, 0, false}, error)) return false;
                row.segments.clear(); row.role = NativeSegmentRole::vowel;
                const auto add = [&](const String& name, NativeSegmentRole role, double from, double to) {
                    if (to - from <= epsilon) return;
                    NativeSegment s; s.id = "ctx_" + String(static_cast<int>(row.segments.size())); s.alias = name; s.role = role;
                    s.sourceStartSeconds = from; s.sourceEndSeconds = to; s.alignmentSeconds = std::clamp(nucleus.from, from, to);
                    s.provenance = "openvpi-context"; s.confidence = 1; s.stretchable = role == NativeSegmentRole::vowel;
                    row.segments.push_back(std::move(s));
                };
                add(previous.symbol, NativeSegmentRole::vowel, begin, head.from);
                if (span.nucleus) add(consonant, NativeSegmentRole::consonant, head.from, nucleus.from);
                add(nucleus.symbol, NativeSegmentRole::vowel, nucleus.from, base.regionEndSeconds);
                views[0].descriptors.add(descriptor(row, base, consonant.isEmpty() ? "VV" : "VCV", previous.symbol, consonant, nucleus.symbol, span, head.from, nucleus.from));
                views[0].rows.push_back(std::move(row)); ++built.contextual;
            }
            if (!options.bridges || consonant.isEmpty() || nucleus.from - head.from <= epsilon) continue;
            {
                // Initialise the final source interval BEFORE attaching the shape.
                // applyPronunciationTiming must not affine-remap its physical C onset.
                SampleRegionSetting row; row.name = previous.symbol + "_" + consonant.replaceCharacter(' ', '+');
                row.materialAudioId = source.audioId + views[1].suffix;
                row.materialRegionId = "p_ctx_" + digest(source.audioId + "|" + span.id + "|bridge|" + String(begin, 17)); row.provenance = "openvpi-context"; row.confidence = 1;
                row.pronunciationKind = PronunciationKind::transition;
                row.regionStartSeconds = begin; row.regionEndSeconds = nucleus.from; row.alignmentSeconds = begin;
                row.nativeTransition = NativeTransitionShape {1, head.from, "dataset-phone-boundary"};
                if (!applyPronunciationTiming(row, {begin, nucleus.from, begin, begin, 0, false}, error)) return false;
                views[1].descriptors.add(descriptor(row, base, "VC", previous.symbol, consonant, nucleus.symbol, span, head.from, nucleus.from));
                views[1].rows.push_back(std::move(row)); ++built.bridges;
            }
        }
        for (auto& view : views)
        {
            if (cancel && cancel()) return fail(error, "Context view preparation cancelled");
            const auto audioId = source.audioId + view.suffix; projectedIds.insert(audioId);
            const auto old = std::find_if(document.audio.begin(), document.audio.end(), [&](const auto& a) { return a.id == audioId; });
            if (old != document.audio.end())
            {
                if (!options.replaceOwnedViews) return fail(error, "Existing context view requires explicit replacement: " + audioId);
                if (!ownsUnedited(*old, source.audioId, view.kind, baseAudio.relativePath, error)) return false;
                if (view.rows.empty()) { removals.push_back(audioId); continue; }
            }
            if (view.rows.empty()) continue;
            auto metadata = truth.clone(); put(metadata, "derivedFrom", source.audioId); put(metadata, "viewKind", view.kind);
            put(metadata, "viewRows", var(view.descriptors));
            OttoMaterialIO::Audio current{audioId, baseAudio.relativePath, std::move(view.rows), std::move(metadata)};
            // Signature still uses the complete codec authority, but ONLY this
            // audio witness, never the growing document or large root archive.
            String generated; if (!fingerprint(current, true, generated, error)) return false;
            put(current.sourceAnnotation, "generatedViewSHA", generated);
            additions.push_back({source.audio, audioId, current.rows});
            replacements.push_back({source.audio, std::move(current.rows), audioId, current.sourceAnnotation});
        }
    }
    if (cancel && cancel()) return fail(error, "Context view preparation cancelled");
    std::vector<IO::PlannedAudio> audio;
    for (const auto& existing : plan.audio) if (!projectedIds.count(existing.audioId)) audio.push_back(existing);
    audio.insert(audio.end(), std::make_move_iterator(additions.begin()), std::make_move_iterator(additions.end()));
    // This is the only document mutation; all cancellation/ownership/signature
    // preflight above is complete, and a failed batch leaves the Plan untouched.
    if (!OttoMaterialIO::replaceAudios(plan.document, plan.manifest, replacements, error, removals)) return false;
    plan.audio = std::move(audio); report = std::move(built); return true;
}
}
