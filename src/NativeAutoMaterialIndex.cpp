#include "NativeAutoMaterialIndex.h"
#include "NativeUtauIndependentAdapter.h"
#include "NativeCvvcSyllablePlan.h"
#include "JapaneseDevoicing.h"
#include "OttoMaterialIO.h"
#include "MaterialSourceAnalysisCache.h"
#include "MaterialPreparationTasks.h"
#include "NativeMaterialAudibilityCache.h"
#include "NativeTrimSource.h"
#include "NativeContextMaterialViews.h"
#include "CvvcPosition.h"
#include "NativeSourceReplacementPlan.h"
#include "NativeSourceSustain.h"
#include "JapanesePronunciation.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <regex>
#include <set>
#include <tuple>

namespace hachi
{
namespace
{
namespace A=native_auto_material;
using juce::String;using juce::var;using Catalog=MaterialPronunciationCatalog;
String pathKey(const juce::File& f)
{
    auto p=f.getFullPathName().replaceCharacter('\\','/');
#if JUCE_WINDOWS
    p=p.toLowerCase();
#endif
    return p;
}
String sourceKey(const Catalog::Entry& e){return pathKey(e.audio)+"\n"+e.audioId;}
String rowKey(const Catalog::Entry& e){return sourceKey(e)+"\n"+e.regionId;}
String entryKey(const Catalog::Entry& e){return rowKey(e)+"\n"+e.alias;}
// The legacy matcher compares aliases case-insensitively. Lowercase SHA tokens
// preserve EXACT canonical phone case (N != n) without changing stored aliases.
String matchToken(const String& signature)
{ return "phones_"+juce::SHA256(signature.toRawUTF8(),signature.getNumBytesAsUTF8()).toHexString(); }
std::optional<double> pitchToken(const String& token)
{
    static const std::regex pattern("^([A-G])([#b]?)(-?[0-9]+)([+-][0-9]+)?$");
    std::smatch m;const auto s=token.toStdString();if(!std::regex_match(s,m,pattern))return {};
    static const int pc[]{9,11,0,2,4,5,7};
    try
    {
        const auto value=pc[m[1].str()[0]-'A']+(std::stoi(m[3].str())+1)*12
            +(m[2].str()=="#"?1:m[2].str()=="b"?-1:0)+(m[4].matched?std::stod(m[4].str())/100.:0.);
        if(std::isfinite(value)&&value>=0&&value<=127)return value;
    }catch(...){}
    return {};
}
std::optional<double> referencePitch(const var& annotation,double begin,double end)
{
    const auto values=annotation.getProperty("notes",{});const auto* notes=values.getArray();
    std::optional<double> result;double best=0;if(!notes)return result;
    for(const auto& n:*notes)
    {
        const double a=static_cast<double>(n.getProperty("start",{})),b=static_cast<double>(n.getProperty("end",{}));
        const double overlap=std::min(b,end)-std::max(a,begin);
        if(overlap>best)if(auto p=pitchToken(n.getProperty("token",{}).toString())){best=overlap;result=p;}
    }
    return result;
}
std::optional<double> annotatedPitchSpan(const var& annotation,double begin,double end)
{
    const auto values=annotation.getProperty("notes",{});const auto* notes=values.getArray();
    std::optional<double> low,high;if(!notes)return {};
    for(const auto& n:*notes)
    {
        const double a=static_cast<double>(n.getProperty("start",{})),b=static_cast<double>(n.getProperty("end",{}));
        if(std::min(b,end)-std::max(a,begin)<=1.e-8)continue;
        if(const auto midi=pitchToken(n.getProperty("token",{}).toString()))
        {low=low?std::min(*low,*midi):*midi;high=high?std::max(*high,*midi):*midi;}
    }
    return low?std::optional<double>(*high-*low):std::nullopt;
}
bool validFullPitch(const std::vector<NativeSourcePitchPoint>& points)
{
    if(points.empty())return false;double previous=-std::numeric_limits<double>::infinity();
    for(const auto& p:points)
    {
        if(!std::isfinite(p.sourceSeconds)||p.sourceSeconds<0||p.sourceSeconds<previous
            ||!std::isfinite(p.midi)||!std::isfinite(p.withoutVibratoMidi)
            ||(p.voiced&&(p.midi<0||p.midi>127||p.withoutVibratoMidi<0||p.withoutVibratoMidi>127)))return false;
        previous=p.sourceSeconds;
    }
    return true;
}
bool sameFullPitch(const std::vector<NativeSourcePitchPoint>& a,const std::vector<NativeSourcePitchPoint>& b)
{
    if(a.size()!=b.size())return false;
    for(std::size_t i=0;i<a.size();++i)if(a[i].sourceSeconds!=b[i].sourceSeconds||a[i].midi!=b[i].midi
        ||a[i].withoutVibratoMidi!=b[i].withoutVibratoMidi||a[i].voiced!=b[i].voiced)return false;
    return true;
}
struct SourcePitchSummary {double median=0,spread=0,residualSpread=0,maximumResidualSlope=0;};
std::optional<SourcePitchSummary> measuredVowelPitch(const std::vector<NativeSourcePitchPoint>& points,double begin,double end)
{
    if(points.empty()||!std::isfinite(begin)||!std::isfinite(end)||end<=begin
        ||begin<points.front().sourceSeconds-1.e-8||end>points.back().sourceSeconds+1.e-8)return {};
    std::vector<double> voiced;std::vector<double> residual;double maximumSlope=0;double previousSeconds=0,previousResidual=0;bool hasPrevious=false;
    auto at=std::lower_bound(points.begin(),points.end(),begin,[](const auto& p,double t){return p.sourceSeconds<t;});
    for(;at!=points.end()&&at->sourceSeconds<end;++at)if(at->voiced)
    {
        voiced.push_back(at->midi);
        // The recording's own FAST component: measured pitch minus its slow
        // baseline. This is what an aggressive source contributes to a new
        // score, so material selection can prefer steady recordings for steady
        // notes instead of only looking at total spread.
        const auto fast=at->midi-at->withoutVibratoMidi;residual.push_back(fast);
        if(hasPrevious)
        {
            const auto dt=at->sourceSeconds-previousSeconds;
            if(dt>=.005)maximumSlope=std::max(maximumSlope,std::abs(fast-previousResidual)/dt);
        }
        previousSeconds=at->sourceSeconds;previousResidual=fast;hasPrevious=true;
    }
    // Do not claim pitch spread from one isolated measured frame.
    if(voiced.size()<2)return {};
    std::sort(voiced.begin(),voiced.end());
    const auto q=[&](double fraction){const auto position=(voiced.size()-1)*fraction;const auto low=static_cast<std::size_t>(position);
        const auto high=std::min(voiced.size()-1,low+1);return voiced[low]+(voiced[high]-voiced[low])*(position-low);};
    std::sort(residual.begin(),residual.end());
    const auto qr=[&](double fraction){const auto position=(residual.size()-1)*fraction;const auto low=static_cast<std::size_t>(position);
        const auto high=std::min(residual.size()-1,low+1);return residual[low]+(residual[high]-residual[low])*(position-low);};
    SourcePitchSummary summary{q(.5),q(.95)-q(.05),qr(.95)-qr(.05),maximumSlope};
    return summary;
}
String readingAlias(String value)
{
    // Keep exact-single-mora catalogue semantics; sentence conversion is an
    // explicit command. Both consume one shared kana authority.
    return kanaMoraToRomaji(std::move(value));
}
// UTAU/OpenUtau accept a lyric that carries several mora in ONE note ("shin",
// "tou", "kyou"): the note is sung as its first syllable plus the remaining
// mora, the last of which is the trailing nasal/vowel. We must not reject the
// whole note as an unknown pronunciation just because no bank row is literally
// named "shin". Split only on well-formed kana romaji, never on guesswork.
struct MoraSplit
{
    juce::String head, tail;   // e.g. "shi" + "n", "to" + "u"
    bool valid=false;
};
inline MoraSplit splitTrailingMora(juce::String lyric)
{
    MoraSplit out;
    auto words=juce::StringArray::fromTokens(lyric," \t\"","");words.removeEmptyStrings();
    // A space already declares the mora split explicitly ("shi n").
    if(words.size()>=2){out.head=words[0];out.tail=words[words.size()-1];out.valid=out.head.isNotEmpty()&&out.tail.isNotEmpty();return out;}
    const auto value=readingAlias(lyric);
    // Recognised Japanese coda mora are a single nasal 'n' or a lengthened vowel
    // that repeats the previous vowel; anything else stays one exact mora.
    if(value.length()<2)return out;
    const auto last=value[value.length()-1];
    if(last=='n')
    {
        // "shin" -> "shi" + "n"; "nn"/"n" alone is a plain moraic nasal.
        const auto body=value.dropLastCharacters(1);
        if(body.length()>=1&&body.endsWithChar('n'))return out; // "nn" stays exact
        out.head=body;out.tail="n";out.valid=body.isNotEmpty();return out;
    }
    if((last=='u'||last=='i')&&value.length()>=3)
    {
        // Long vowel written with a second mora: "tou"->"to"+"u", "kei"->"ke"+"i".
        const auto body=value.dropLastCharacters(1);
        const auto vowel=body[body.length()-1];
        if((last=='u'&&(vowel=='o'||vowel=='u'))||(last=='i'&&(vowel=='e')))
        {out.head=body;out.tail=juce::String::charToString(last);out.valid=true;return out;}
    }
    return out;
}
// JUCE arrays ALSO report isObject(). Only DynamicObject has named phones.
String dictionarySignature(var value)
{
    if(value.getDynamicObject()!=nullptr)value=value.getProperty("phones",{});
    juce::StringArray tokens;
    if(const auto* values=value.getArray())
    {for(const auto& phone:*values){if(!phone.isString())return {};tokens.add(phone.toString().trim());}}
    else if(value.isString())tokens=juce::StringArray::fromTokens(value.toString()," \t","\"");
    tokens.trim();tokens.removeEmptyStrings();return tokens.joinIntoString(" ");
}
struct Grammar
{
    std::map<String,String> signatures;std::set<String> ambiguous;
    void add(const String& alias,const String& signature)
    {if(alias.trim().isEmpty()||signature.trim().isEmpty())return;auto [i,inserted]=signatures.emplace(alias,signature);if(!inserted&&i->second!=signature)ambiguous.insert(alias);}
    // A conventional single-CV declaration is phonetic metadata, not a time
    // split or a claim about recording quality. Unknown/custom symbols stay exact.
    static bool singleCV(String signature,String& consonant,String& vowel)
    {
        auto tokens=juce::StringArray::fromTokens(signature," ","\"");tokens.removeEmptyStrings();
        if(tokens.size()==2)signature=tokens[0]+tokens[1];
        static const std::set<String> onsets{"","k","ky","g","gy","s","sh","z","j","t","ch","ts","d","dy",
            "n","ny","h","hy","f","b","by","p","py","m","my","y","r","ry","w","v","kw","gw"};
        if(signature.isEmpty())return false;
        const auto v=signature.substring(signature.length()-1),c=signature.dropLastCharacters(1);
        if((v!="a"&&v!="i"&&v!="u"&&v!="e"&&v!="o")||!onsets.count(c))return false;
        consonant=c;vowel=v;return true;
    }
    String signature(String alias)const
    {
        const auto left=alias.indexOfChar('[');
        if(left>=0&&alias.endsWithChar(']'))return alias.substring(left+1,alias.length()-1).trim();
        auto words=juce::StringArray::fromTokens(alias," ","\"");words.removeEmptyStrings();
        if(words.size()==2&&(words[0]=="-"||words[0]=="a"||words[0]=="i"||words[0]=="u"||words[0]=="e"||words[0]=="o"||words[0]=="N"))alias=words[1];
        alias=readingAlias(alias);if(ambiguous.count(alias))return {};
        const auto at=signatures.find(alias);return at==signatures.end()?alias:at->second;
    }
    // True only for a declaration the bank actually contains; an unknown alias
    // falls through signature() unchanged, which must not be mistaken for known.
    bool declares(const String& alias)const
    {
        auto words=juce::StringArray::fromTokens(alias," ","\"");words.removeEmptyStrings();
        auto keyText=alias;
        if(words.size()==2&&(words[0]=="-"||words[0]=="a"||words[0]=="i"||words[0]=="u"||words[0]=="e"||words[0]=="o"||words[0]=="N"))keyText=words[1];
        const auto key=readingAlias(keyText);return !key.isEmpty()&&!ambiguous.count(key)&&signatures.count(key)>0;
    }
};

// UTAU/OpenUtau sing a note whose lyric carries several mora ("shin", "tou") as
// its first syllable plus the remaining mora. We cannot yet give the trailing
// mora its own note here, but we must never leave the whole note silent: use the
// first mora's pronunciation and report the tail explicitly.
inline juce::String resolveMultiMoraLabel(const Grammar& grammar,juce::String raw,
                                          bool& multiMora,juce::String& tail)
{
    multiMora=false;tail.clear();
    auto label=grammar.signature(raw);
    if(grammar.declares(raw)||label.isEmpty())return label;
    const auto split=splitTrailingMora(raw);
    if(!split.valid)return label;
    const auto head=grammar.signature(split.head);
    if(!grammar.declares(split.head))return label;
    multiMora=true;tail=split.tail;return head;
}
var matching(const var& items,const String& row)
{
    if(const auto* values=items.getArray())for(const auto& value:*values)
        if(value.getProperty("rowId",{}).toString()==row)return value;
    return {};
}
bool sameTime(double a,double b){return std::isfinite(a)&&std::isfinite(b)&&std::abs(a-b)<=1.e-8;}
NativeAutoMaterialIndex::Options diagnosticQualityOptions(const NativeAutoMaterialIndex::Options& input)
{
    auto result=input;
    const auto overrideValue=[&](const char* name,double& value)
    {const auto text=juce::SystemStats::getEnvironmentVariable(name,{}).trim();if(text.isNotEmpty()){value=text.getDoubleValue();result.diagnosticQualityOverride=true;}};
    overrideValue("HACHI_NATIVE_QUALITY_PREFIX_TAIL_FRACTION",result.policy.maximumPrefixTailFraction);
    overrideValue("HACHI_NATIVE_QUALITY_LEAD_TAIL_FRACTION",result.policy.maximumLeadTailFraction);
    overrideValue("HACHI_NATIVE_QUALITY_MAX_STRETCH",result.policy.maximumElasticStretchRatio);
    // Preferred band must stay below the absolute coverage ceiling.
    if(result.policy.hardMaximumElasticStretchRatio<result.policy.maximumElasticStretchRatio)
        result.policy.hardMaximumElasticStretchRatio=result.policy.maximumElasticStretchRatio;
    return result;
}
struct IndexSource{std::shared_ptr<const std::vector<SampleRegionSetting>> rows;var annotation,provenance;String relativePath;
    std::shared_ptr<NativeContextMaterialViews::ValidationSession> validation;};
struct IndexObservedPitch
{
    juce::File file;String sha;std::shared_ptr<const std::vector<NativeSourcePitchPoint>> reference;
    juce::int64 size=0;juce::Time modified;bool usable=false,conflict=false,registered=false;
};
}
struct NativeAutoMaterialIndex::Inventory
{
    Prepared baseline; // catalogue/facts/bytes/warnings ONLY; no query notes or candidates
    Options sourceOptions;
    Grammar grammar;
    std::map<String,IndexSource> sources;
    std::map<String,IndexObservedPitch> measuredSources;
    std::map<String,std::shared_ptr<const NativeMaterialRmsProfile>> audibleProfiles;
    bool useSourcePitchCompatibility=false;
};

bool NativeAutoMaterialIndex::hydrateSelectedSource(const Prepared& prepared,std::size_t entryIndex,const Options& options,
    HydratedSource& output,String& error,Cancel cancel)
{
    error.clear();if(entryIndex>=prepared.catalogue.entries.size()){error="Selected source entry is out of range";return false;}
    if(cancel&&cancel()){error="Selected-source hydration cancelled";return false;}
    const auto& requested=prepared.catalogue.entries[entryIndex];Catalog::ResolutionSession session(cancel);HydratedSource found;
    if(requested.format==Catalog::Format::otto)
    {
        const auto witness=prepared.observedManifests.find(pathKey(requested.manifest));
        if(witness==prepared.observedManifests.end()||!witness->second||!session.expectManifest(requested.manifest,*witness->second,error))return false;
        // Inventory construction already hashed these immutable exact bytes.
        // Reuse that digest after expectManifest's byte-for-byte comparison;
        // re-hashing a 50 MB manifest on every click only delays the handoff.
        const auto capturedSHA=prepared.observedManifestSHA256.find(pathKey(requested.manifest));
        found.observedManifestSHA256=capturedSHA!=prepared.observedManifestSHA256.end()&&!capturedSHA->second.isEmpty()
            ?capturedSHA->second:juce::SHA256(*witness->second).toHexString();
    }
    if(!session.resolve(requested,found.entry,error,&found.completeRows))return false;
    found.sourceSHA256=juce::SHA256(found.entry.audio).toHexString();
    if(!session.expectAudioSHA(found.entry.audio,found.sourceSHA256,error))return false;
    if(found.entry.format==Catalog::Format::otto)
    {
        const auto document=OttoMaterialIO::sharedDocument(found.entry.manifest,error);if(!document)return false;
        const auto witness=prepared.observedManifests.find(pathKey(found.entry.manifest));
        if(witness==prepared.observedManifests.end()||!witness->second||document->fingerprint!=*witness->second)
        {error="Selected manifest changed during hydration";return false;}
        backend::AnalysisResult analysis;String cacheError;
        if(MaterialSourceAnalysisCache::lookup(*document,found.entry.manifest,found.entry.audio,found.sourceSHA256,options.registeredAnalysisSignature,analysis,cacheError))
        {
            if(options.registeredGameModel.isNotEmpty()&&analysis.status.gameModel!=options.registeredGameModel)
            {found.cacheStatus="variantMismatch";found.cacheWarning="Selected registered GAME variant differs; selected-source analysis may be required";}
            else {found.cacheStatus="hit";found.registeredFacts=std::make_shared<const backend::AnalysisResult>(std::move(analysis));}
        }
        else {found.cacheStatus=cacheError.isEmpty()?"missing":"invalid";found.cacheWarning=cacheError;}
    }
    if(!session.finish(error))return false;
    // Cache miss/invalid is not a manual source-format rejection. The caller
    // may reuse a current verified project reference or queue ONLY this selected
    // source's existing owned analysis ticket. Never write the original OTTO.
    output=std::move(found);return true;
}

std::vector<NativeAutoMaterialIndex::SingleRecommendation> NativeAutoMaterialIndex::rankedSingleEntries(
    const Prepared& prepared,std::size_t noteIndex,std::optional<bool> body,const A::Options& policy)
{
    std::vector<SingleRecommendation> result;if(noteIndex>=prepared.notes.size())return result;
    const auto& n=prepared.notes[noteIndex];std::set<std::size_t> seen;
    for(const auto& c:prepared.candidates)
    {
        if(c.firstNote!=noteIndex||c.noteCount!=1||c.entryIndices.size()!=1||c.perNote.size()!=1)continue;
        if(!prepared.pitchDurationOnly&&(!c.geometryVerified||c.perNote[0].unsafe||!A::qualityEligible(c.perNote[0],policy)
            ||!A::musicalSourceEligible(n.musicalIntent,c.perNote[0].musicalCapability)||c.kind==A::Kind::VCV||c.kind==A::Kind::VV))continue;
        const auto entry=c.entryIndices.front();
        if(entry>=prepared.catalogue.entries.size()||entry>=prepared.facts.size()
            ||(!prepared.pitchDurationOnly&&body&&(prepared.facts[entry].kind=="vowelBody")!=*body)||!seen.insert(entry).second)continue;
        const auto& m=c.perNote.front();result.push_back({entry,prepared.pitchDurationOnly?A::pitchDurationRecommendation(m,n.midi,n.durationSeconds,policy):A::metricRecommendation(m,n.midi,n.durationSeconds,policy),m.sourceElasticSeconds,m.targetElasticSeconds,
            bool(m.phoneticClarity||m.quality),c.requiresIncomingBridge,
            bool(m.toneMidi&&m.sourcePitchCompatibility&&!m.unknownMeasuredPitch),m.toneMidi?std::optional<double>(std::abs(*m.toneMidi-n.midi)):std::nullopt,
            prepared.pitchDurationOnly,m.toneMidi?(m.sourcePitchCompatibility&&!m.unknownMeasuredPitch?String("existingVerified"):String("annotation")):String("unknown")});
    }
    std::stable_sort(result.begin(),result.end(),[&](const auto& a,const auto& b)
    {if(prepared.pitchDurationOnly){if(a.cost.fit!=b.cost.fit)return a.cost.fit<b.cost.fit;}
     else if(!A::recommendationEqual(a.cost,b.cost,policy.qualityEpoch.isNotEmpty()))return A::recommendationLess(a.cost,b.cost,policy.qualityEpoch.isNotEmpty());
     const auto& x=prepared.catalogue.entries[a.entryIndex];const auto& y=prepared.catalogue.entries[b.entryIndex];
     return std::make_tuple(x.audio.getFullPathName(),x.audioId,x.regionId,x.alias)<std::make_tuple(y.audio.getFullPathName(),y.audioId,y.regionId,y.alias);});
    return result;
}

bool NativeAutoMaterialIndex::searchAliases(const Prepared& prepared,const String& text,std::size_t maximum,
    std::vector<std::size_t>& indices,String& error)
{
    error.clear();if(maximum==0||maximum>200){error="Alias search maximum must be between 1 and 200";return false;}
    std::vector<std::size_t> found;const auto needle=text.trim();
    if(needle.isNotEmpty())for(std::size_t i=0;i<prepared.catalogue.entries.size()&&found.size()<maximum;++i)
    {
        const auto& entry=prepared.catalogue.entries[i];bool matches=entry.alias.containsIgnoreCase(needle);
        if(!matches)for(const auto& alias:entry.row.additionalAliases)if(alias.containsIgnoreCase(needle)){matches=true;break;}
        if(matches)found.push_back(i);
    }
    indices=std::move(found);return true;
}
bool NativeAutoMaterialIndex::browseAliases(const Prepared& prepared,std::size_t maximum,
    std::vector<std::size_t>& indices,String& error)
{
    error.clear();if(maximum==0||maximum>200){error="Alias browse maximum must be between 1 and 200";return false;}
    std::vector<std::size_t> found;const auto count=std::min(maximum,prepared.catalogue.entries.size());found.reserve(count);
    for(std::size_t i=0;i<count;++i)found.push_back(i);indices=std::move(found);return true;
}
bool NativeAutoMaterialIndex::prepare(const ProjectData& project,const String& trackId,
    const std::vector<String>& noteIds,const std::vector<Catalog::Root>& roots,const Options& options,
    Prepared& output,String& error,Cancel cancel)
{const auto effective=diagnosticQualityOptions(options);return prepareInternal(project,trackId,noteIds,roots,effective,output,error,std::move(cancel),{});}

bool NativeAutoMaterialIndex::retarget(const Prepared& source,const ProjectData& query,const String& trackId,
    const std::vector<String>& noteIds,const Options& options,Prepared& output,String& error,Cancel cancel)
{
    error.clear();if(!source.inventory){error="No immutable prepared inventory; prepare again";return false;}
    // Retain independently even when the caller intentionally retargets in place.
    const auto inventory=source.inventory;
    const auto effective=diagnosticQualityOptions(options);
    return prepareInternal(query,trackId,noteIds,{},effective,output,error,std::move(cancel),inventory);
}

bool NativeAutoMaterialIndex::prepareInternal(const ProjectData& project,const String& trackId,
    const std::vector<String>& noteIds,const std::vector<Catalog::Root>& roots,const Options& requestedOptions,
    Prepared& output,String& error,Cancel cancel,const std::shared_ptr<const Inventory>& reuse)
{
    auto options=requestedOptions;
    options.policy.coverEveryScoredNote=options.coverEveryScoredNote;
    options.policy.automaticContinuity=options.automaticContinuity&&requestedOptions.policy.automaticContinuity;    if(!options.automaticContinuity)
    {
        options.maximumChainNotes=1;options.policy.continuityBonus=0;
        options.policy.sourceSwitchPenalty=0;options.policy.seamPenalty=0;
        options.policy.preferCapabilityTiers=false;
        // Historical independent UTAU chooses before native measured-support /
        // elastic-fit qualification. Keep mandatory raw-source and real clock
        // proofs, but do not reject its exact winner using our newer taste tier.
        options.policy.qualityEpoch.clear();
        options.useAudibleMaterialQualification=false;
    }
    // Coarse phase timing for the planner; enabled only by the trace variable.
    const auto planTracePath=juce::SystemStats::getEnvironmentVariable("HACHI_PLAN_TRACE",{});
    const auto planStartMs=juce::Time::getMillisecondCounterHiRes();
    const auto planTrace=[&](const juce::String& phase)
    {if(planTracePath.isEmpty())return;juce::File(planTracePath).appendText(phase+" elapsed_ms="
        +juce::String(juce::Time::getMillisecondCounterHiRes()-planStartMs,1)+"\n");};

    error.clear();Prepared out;out.trackId=trackId;
    const auto preparationStart=juce::Time::getMillisecondCounterHiRes();
    const auto now=[] {return juce::Time::getMillisecondCounterHiRes();};
    const auto fail=[&](const String& why){error=why;return false;};
    const auto stopped=[&]{return cancel&&cancel();};
    const auto requestedQuality=A::qualityPolicy(options.policy);
    if(!options.pitchDurationOnly&&!validateNativeAutomaticQualityPolicy(requestedQuality,error))return false;
    if(options.pitchDurationOnly&&(!std::isfinite(options.policy.pitchWeight)||options.policy.pitchWeight<0||!std::isfinite(options.policy.logDurationWeight)||options.policy.logDurationWeight<0||!std::isfinite(options.policy.unknownPitchPenalty)||options.policy.unknownPitchPenalty<0))return fail("Invalid manual pitch-duration ranking weights");
    if(!options.pitchDurationOnly&&nativeAutomaticQualityActive(requestedQuality))for(const double weight:{options.policy.elasticStretchPenaltyWeight,options.policy.pitchSupportWeight,options.policy.unvoicedRunWeight,
        options.policy.detrendedResidualWeight,options.policy.slowDriftWeight,options.policy.unknownPitchSupportPenalty})
        if(!std::isfinite(weight)||weight<0)return fail("Invalid automatic measured-support/stretch weight");
    const auto trackAt=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==trackId;});
    if(trackAt==project.tracks.end()||!trackShowsAllNativeRegions(*trackAt)||trackAt->pitchAlgorithm==PitchAlgorithm::utau)
        return fail("Automatic material assignment requires a native note track");
    if(!options.maximumChainNotes||options.maximumChainNotes>64)return fail("Invalid maximum context chain length");
    const auto& track=*trackAt;
    std::optional<NativeUtauSelectionReference> utauReference;
    if(!options.automaticContinuity)
    {
        auto oto=options.utauReferenceOto;
        if(oto==juce::File{}&&!roots.empty())oto=roots.front().folder.getChildFile("oto.ini");
        NativeUtauSelectionReference exact;
        if(!nativeUtauIndependentReference(project,track,oto,exact,error))return false;
        utauReference=std::move(exact);out.utauReferenceOto=oto;out.utauReferenceOtoSHA=utauReference->sha;
    }
    std::set<String> requested(noteIds.begin(),noteIds.end());if(requested.size()!=noteIds.size())return fail("Duplicate selected score identity");
    struct Target{const NoteData* note;const ClipData* parent;double start;};std::vector<Target> targets;
    for(const auto& parent:track.clips)for(const auto& note:parent.notes)
    {
        if(!requested.empty()&&!requested.count(note.id))continue;
        if(note.pronunciationKind==PronunciationKind::transition)continue;
        const ClipData* owner=parent.parts.empty()?&parent:nullptr;
        for(const auto& part:parent.parts)if(part.id==note.clipPartId){if(owner)return fail("Ambiguous native source owner");owner=&part;}
        if(!owner)return fail("Missing explicit score source owner");
        // Explicit auto-selection may leave an unmatched raw physical use empty.
        // Actual replacements retain their existing Model representability gate.
        if(!options.pitchDurationOnly&&note.materialLocalOverride)return fail("Clear note-local material overrides before automatic assignment");
        if(!options.pitchDurationOnly&&note.importedConsonantVelocityAmbiguous)return fail("Unsupported non-uniform imported phoneme velocities require an explicit phone-to-source mapping: "+note.id);
        targets.push_back({&note,&parent,parent.startSeconds+note.startSeconds});
    }
    if(targets.empty())return fail("No eligible score notes selected");
    if(!requested.empty()&&targets.size()!=requested.size())return fail("Selected identities include a missing/non-score/transition note");
    if(targets.size()>options.policy.maxNotes)return fail("Too many score notes for one automatic planning operation");
    std::stable_sort(targets.begin(),targets.end(),[](const auto& a,const auto& b){return a.start==b.start?a.note->id<b.note->id:a.start<b.start;});
    for(std::size_t i=1;i<targets.size();++i)
        if(targets[i].start<targets[i-1].start+targets[i-1].note->durationSeconds-1.e-8)return fail("Select one monophonic score voice; overlapping notes are ambiguous");
    if(options.verifiedSourcePitch.size()>options.policy.maxCandidates)return fail("Too many verified source-pitch observations");
    Grammar grammar;std::map<String,IndexSource> sources;std::map<String,IndexObservedPitch> measuredSources;
    std::map<String,std::shared_ptr<const NativeMaterialRmsProfile>> audibleProfiles;
    bool useSourcePitchCompatibility=options.useSourcePitchCompatibility;
    if(reuse&&(reuse->sourceOptions.pitchDurationOnly!=options.pitchDurationOnly
        ||reuse->sourceOptions.useAudibleMaterialQualification!=options.useAudibleMaterialQualification))
        return fail("Material qualification profile changed; prepare a fresh inventory");
    if(options.pitchDurationOnly)
    {
        if(!options.skipDecisionGraph)return fail("pitchDurationOnly is a manual rank-only profile; skipDecisionGraph is required");
        if(reuse)
        {
            if(!reuse->sourceOptions.pitchDurationOnly)return fail("Ranking profile changed; prepare a fresh manual inventory");
            const auto& saved=reuse->sourceOptions.verifiedSourcePitch;
            if(saved.size()!=options.verifiedSourcePitch.size())return fail("Manual existing pitch references changed; prepare a fresh inventory");
            for(std::size_t i=0;i<saved.size();++i)if(saved[i].sourceFile!=options.verifiedSourcePitch[i].sourceFile||saved[i].expectedSHA256!=options.verifiedSourcePitch[i].expectedSHA256||saved[i].reference!=options.verifiedSourcePitch[i].reference)
                return fail("Manual existing pitch references changed; prepare a fresh inventory");
            out=reuse->baseline;out.trackId=trackId;out.preparation={};out.preparation.retargeted=true;grammar=reuse->grammar;out.inventory=reuse;
        }
        else
        {
            const auto begin=now();out.catalogue=Catalog::index(roots,cancel);out.preparation.catalogueMs=now()-begin;
            if(!out.catalogue.ok())return fail(out.catalogue.cancelled?"Manual material indexing cancelled":out.catalogue.errors.joinIntoString("\n"));
            out.warnings=out.catalogue.warnings;std::map<String,std::shared_ptr<const OttoMaterialIO::Document>> docs;
            std::map<String,Catalog::SharedRows> rows;out.facts.reserve(out.catalogue.entries.size());
            for(const auto& entry:out.catalogue.entries)
            {
                if(stopped())return fail("Manual source inventory cancelled");EntryFacts f;f.identity=entry.audioId+"|"+entry.regionId+"|"+entry.alias;
                f.sourceIdentity=sourceKey(entry);f.alias=entry.alias;var annotation;
                if(entry.format==Catalog::Format::otto)
                {
                    const auto key=pathKey(entry.manifest);auto at=docs.find(key);
                    if(at==docs.end())
                    {
                        const auto captured=out.catalogue.validatedDocuments.find(key);
                        const auto doc=captured!=out.catalogue.validatedDocuments.end()?captured->second:OttoMaterialIO::sharedDocument(entry.manifest,error);if(!doc)return false;
                        out.observedManifests[key]=std::shared_ptr<const juce::MemoryBlock>(doc,&doc->fingerprint);out.observedManifestSHA256[key]=juce::SHA256(doc->fingerprint).toHexString();at=docs.emplace(key,doc).first;
                        const auto dict=doc->sourceProvenance.getProperty("dictionary",{}).getProperty("json",{}).getProperty("syllables",{});
                        if(const auto* object=dict.getDynamicObject())for(const auto& pair:object->getProperties())
                        {const auto signature=dictionarySignature(pair.value);if(signature.isNotEmpty())grammar.add(pair.name.toString(),signature);}
                    }
                    const auto audio=std::find_if(at->second->audio.begin(),at->second->audio.end(),[&](const auto& a){return a.id==entry.audioId;});
                    if(audio==at->second->audio.end())return fail("Manual catalog source identity is missing");
                    f.rows=std::shared_ptr<const std::vector<SampleRegionSetting>>(at->second,&audio->rows);annotation=audio->sourceAnnotation;f.audioSHA=annotation.getProperty("audioSHA",{}).toString();
                }
                else
                {
                    auto at=rows.find(f.sourceIdentity);if(at==rows.end())
                    {auto all=std::make_shared<std::vector<SampleRegionSetting>>();std::set<String> seen;for(const auto& other:out.catalogue.entries)if(sourceKey(other)==f.sourceIdentity&&seen.insert(other.regionId).second)all->push_back(other.row);at=rows.emplace(f.sourceIdentity,all).first;}f.rows=at->second;
                }
                f.metrics.durationSeconds=std::max(.001,entry.row.regionEndSeconds-entry.row.alignmentSeconds);f.metrics.sourceElasticSeconds=f.metrics.durationSeconds;
                f.annotatedToneMidi=referencePitch(annotation,entry.row.alignmentSeconds,entry.row.regionEndSeconds);f.metrics.toneMidi=f.annotatedToneMidi;
                // Only already supplied immutable, SHA-labelled project references
                // may augment annotation pitch. Never hash all WAVs or unpack an
                // @analysis payload merely to sort the manual list.
                for(const auto& known:options.verifiedSourcePitch)if(known.sourceFile==entry.audio&&known.reference&&known.expectedSHA256.isNotEmpty()
                    &&(f.audioSHA.isEmpty()||known.expectedSHA256==f.audioSHA))
                {
                    std::vector<double> pitch;auto at=std::lower_bound(known.reference->begin(),known.reference->end(),entry.row.alignmentSeconds,[](const auto& point,double t){return point.sourceSeconds<t;});
                    for(;at!=known.reference->end()&&at->sourceSeconds<entry.row.regionEndSeconds;++at)if(at->voiced&&std::isfinite(at->midi))pitch.push_back(at->midi);
                    if(pitch.size()>1){std::sort(pitch.begin(),pitch.end());f.metrics.toneMidi=(pitch[(pitch.size()-1)/2]+pitch[pitch.size()/2])*.5;f.metrics.sourcePitchCompatibility=true;f.metrics.unknownMeasuredPitch=false;break;}
                }
                out.facts.push_back(std::move(f));
            }
            out.pitchDurationOnly=true;auto inventory=std::make_shared<Inventory>();inventory->baseline=out;inventory->sourceOptions=options;inventory->grammar=grammar;out.inventory=inventory;
        }
        out.pitchDurationOnly=true;out.notes.clear();out.candidates.clear();out.bridges.clear();out.noteQueries.clear();out.query={};out.plan={};out.choices.clear();out.bridgeChoices.clear();out.resolved=false;
        std::set<std::size_t> allMatched;
        for(std::size_t i=0;i<targets.size();++i)
        {
            const auto& target=targets[i];A::ScoreNote n;n.id=target.note->id;n.midi=target.note->midiNote;n.startSeconds=target.start;n.durationSeconds=target.note->durationSeconds;{bool multiMora=false;juce::String moraTail;n.label=resolveMultiMoraLabel(grammar,target.note->label,multiMora,moraTail);
                if(multiMora)out.warnings.add("Multi-mora lyric '"+target.note->label+"' lists as its first mora '"+n.label+"'");}out.notes.push_back(n);QueryDiagnostics query;
            for(std::size_t ei=0;ei<out.catalogue.entries.size();++ei)
            {
                const auto& entry=out.catalogue.entries[ei];const auto entrySignature=grammar.signature(entry.alias);
                const bool samePronunciation=n.label.isNotEmpty()?entrySignature.isNotEmpty()&&entrySignature==n.label
                    :!target.note->label.trim().isEmpty()&&entry.alias.trim()==target.note->label.trim();
                if(!samePronunciation)continue; // unknown/ambiguous EMPTY is never a shared pronunciation
                allMatched.insert(ei);++query.exactPronunciationMatches;++query.rendererEligible;auto m=out.facts[ei].metrics;m.targetElasticSeconds=n.durationSeconds;
                A::Candidate c;c.id=n.id+"|manual|"+String(juce::int64(ei));c.firstNote=i;c.kind=A::Kind::CV;c.entryIndices={ei};c.perNote={m};c.sourceIdentity=out.facts[ei].sourceIdentity;
                // geometryVerified intentionally stays false: this is a cheap
                // listing receipt, not an actual shared-clock approval.
                out.candidates.push_back(std::move(c));
            }
            if(n.label.isEmpty())out.warnings.addIfNotAlreadyThere("Manual target has ambiguous/unknown canonical phones; exact raw alias fallback only: "+target.note->label);
            query.queryStatus=query.rendererEligible?"ok":"noExactPronunciation";out.noteQueries.push_back(query);
        }
        out.query.exactPronunciationMatches=out.query.rendererEligible=allMatched.size();out.query.queryStatus=allMatched.empty()?"noExactPronunciation":"ok";out.plan.ready=true;
        out.warnings.add("Manual pitchDurationOnly: pitch+V-length ranking only; no incident bridge/quality/held/stretch gate; no opaque analysis payload decode or all-source WAV hash; selected-source hydration is deferred");
        out.preparation.totalMs=now()-preparationStart;output=std::move(out);return true;
    }
    if(reuse)
    {
        const auto& saved=reuse->sourceOptions;
        bool same=saved.useSourcePitchCompatibility==options.useSourcePitchCompatibility
            &&saved.restrictToVerifiedSourceFiles==options.restrictToVerifiedSourceFiles
            &&saved.registeredAnalysisSignature==options.registeredAnalysisSignature&&saved.registeredGameModel==options.registeredGameModel
            &&saved.policy.maxMetrics==options.policy.maxMetrics&&saved.policy.allowedMeasuredSpread==options.policy.allowedMeasuredSpread
            &&saved.policy.qualityEpoch==options.policy.qualityEpoch
            &&saved.verifiedSourcePitch.size()==options.verifiedSourcePitch.size();
        const auto bridgeProofProfile=[](const Options& q)
        {return q.fixedSources.size()>=2&&!q.useSourcePitchCompatibility&&!q.restrictToVerifiedSourceFiles
            &&q.verifiedSourcePitch.empty()&&q.policy.qualityEpoch.isEmpty()&&!q.nonlinearSegmentStretch&&!q.useAudibleMaterialQualification;};
        const bool queryOnlyPins=bridgeProofProfile(saved)&&bridgeProofProfile(options);
        // In this exact profile all source facts are independent of the pins:
        // they filter candidate add(), not Catalog/source-proof construction.
        // Retargeting the other side of one replacement may reuse that same
        // verified inventory; normal source-proof configurations remain exact.
        if(!queryOnlyPins)
        {
            same=same&&saved.fixedSources.size()==options.fixedSources.size();
            if(!options.fixedSources.empty())same=same&&saved.nonlinearSegmentStretch==options.nonlinearSegmentStretch
                &&saved.useAudibleMaterialQualification==options.useAudibleMaterialQualification;
            for(std::size_t i=0;same&&i<saved.fixedSources.size();++i)
            {
                const auto& a=saved.fixedSources[i];const auto& b=options.fixedSources[i];
                same=a.noteId==b.noteId&&a.audio==b.audio&&a.audioId==b.audioId&&a.regionId==b.regionId&&a.alias==b.alias;
            }
        }
        for(std::size_t i=0;same&&i<saved.verifiedSourcePitch.size();++i)
        {
            const auto& a=saved.verifiedSourcePitch[i];const auto& b=options.verifiedSourcePitch[i];
            same=a.sourceFile==b.sourceFile&&a.expectedSHA256==b.expectedSHA256&&a.reference==b.reference;
        }
        if(!same)return fail("Source-proof configuration changed; prepare a fresh inventory");
        const auto captureStart=now();out=reuse->baseline;out.trackId=trackId;out.preparation={};out.preparation.retargeted=true;
        out.inventory=reuse;grammar=reuse->grammar;sources=reuse->sources;measuredSources=reuse->measuredSources;audibleProfiles=reuse->audibleProfiles;
        useSourcePitchCompatibility=reuse->useSourcePitchCompatibility;out.preparation.inventoryCaptureMs=now()-captureStart;
    }
    else
    {
    const auto catalogueStart=now();out.catalogue=Catalog::index(roots,cancel);planTrace("catalogue-indexed");
    out.preparation.catalogueMs=now()-catalogueStart;
    if(!out.catalogue.ok())return fail(out.catalogue.cancelled?"Material indexing cancelled":out.catalogue.errors.joinIntoString("\n"));
    if(out.catalogue.entries.empty())return fail("No authoritative pronunciations in the registered material folders");
    out.warnings=out.catalogue.warnings;
    const auto sourceIndexStart=now();
    using SharedDocument=std::shared_ptr<const OttoMaterialIO::Document>;
    std::map<String,SharedDocument> documents;
    std::map<String,std::shared_ptr<NativeContextMaterialViews::ValidationSession>> contextSessions;
    std::map<String,std::map<String,const OttoMaterialIO::Audio*>> audioById;
    std::map<String,std::vector<String>> contextIds;std::map<String,std::set<String>> contextSeen;
    for(const auto& entry:out.catalogue.entries)if(entry.format==Catalog::Format::otto)
    {const auto manifest=pathKey(entry.manifest);if(contextSeen[manifest].insert(entry.audioId).second)contextIds[manifest].push_back(entry.audioId);}
    // Preserve catalogue order and first occurrence of each region ID exactly as
    // the old per-source full-catalogue scan, but group classic rows only once.
    struct ClassicRows{std::set<String> ids;std::vector<SampleRegionSetting> rows;};
    std::map<String,ClassicRows> classicRows;
    for(const auto& e:out.catalogue.entries)if(e.format!=Catalog::Format::otto)classicRows.try_emplace(sourceKey(e));
    if(!classicRows.empty())for(const auto& e:out.catalogue.entries)
    {
        if(stopped())return fail("Material preparation cancelled");
        const auto found=classicRows.find(sourceKey(e));if(found==classicRows.end())continue;
        ++out.preparation.classicEntriesGrouped;
        if(found->second.ids.insert(e.regionId).second)found->second.rows.push_back(e.row);
    }
    for(const auto& e:out.catalogue.entries)
    {
        if(stopped())return fail("Material preparation cancelled");
        const auto key=sourceKey(e);if(sources.count(key))continue;
        if(e.format==Catalog::Format::otto)
        {
            const auto manifest=pathKey(e.manifest);
            auto at=documents.find(manifest);
            if(at==documents.end())
            {
                juce::String loadError;
                const auto snapshot=out.catalogue.validatedDocuments.find(manifest);
                const auto shared=snapshot!=out.catalogue.validatedDocuments.end()?snapshot->second:OttoMaterialIO::sharedDocument(e.manifest,loadError);
                if(!shared){error=loadError;return false;}
                out.observedManifests[manifest]=std::shared_ptr<const juce::MemoryBlock>(shared,&shared->fingerprint);at=documents.emplace(manifest,shared).first;
                ++out.preparation.sharedDocuments;
                const auto validation=std::make_shared<NativeContextMaterialViews::ValidationSession>(shared);
                contextSessions.emplace(manifest,validation);out.observedManifestSHA256.emplace(manifest,validation->manifestSHA256());
                if(out.observedManifestSHA256.at(manifest).isEmpty())return fail("Missing full-byte catalog manifest snapshot");
                const auto signatureStart=now();
                if(!validation->prime(contextIds.at(manifest),error,options.preparationWorkers,cancel))return false;
                out.preparation.generatedViewValidationMs+=now()-signatureStart;
                out.preparation.generatedWorkers=std::max(out.preparation.generatedWorkers,material_preparation::concurrency(options.preparationWorkers,contextIds.at(manifest).size()));
                auto& indexed=audioById[manifest];
                for(const auto& audio:shared->audio)
                {
                    if(!indexed.emplace(audio.id,&audio).second)return fail("Duplicate catalog variant identity during preparation");
                    ++out.preparation.audioVariantsIndexed;
                }
                const auto dict=shared->sourceProvenance.getProperty("dictionary",{}).getProperty("json",{}).getProperty("syllables",{});
                if(const auto* object=dict.getDynamicObject())for(const auto& pair:object->getProperties())
                {
                    const auto signature=dictionarySignature(pair.value);
                    if(signature.isNotEmpty())grammar.add(pair.name.toString(),signature);
                }
            }
            const auto& indexed=audioById.at(manifest);const auto audio=indexed.find(e.audioId);++out.preparation.variantLookups;
            if(audio==indexed.end())return fail("Catalog variant disappeared during preparation");
            const auto* a=audio->second;
            // sources already deduplicates physical path + variant, so the exact
            // generated signature proof still runs ONCE per selected variant.
            if(a->sourceAnnotation.getProperty("derivedFrom",{}).toString().isNotEmpty())
            {
                const auto proofStart=now();++out.preparation.generatedViewValidations;
                const bool valid=contextSessions.at(manifest)->validateGeneratedView(e.audioId,error);
                out.preparation.generatedViewValidationMs+=now()-proofStart;if(!valid)return false;
            }
            // Aliasing ownership keeps the validated immutable document alive;
            // no clone of its large raw metadata OR each variant's rows.
            sources[key]={std::shared_ptr<const std::vector<SampleRegionSetting>>(at->second,&a->rows),a->sourceAnnotation,at->second->sourceProvenance,a->relativePath,contextSessions.at(manifest)};
        }
        else
        {
            sources[key]={std::make_shared<const std::vector<SampleRegionSetting>>(std::move(classicRows.at(key).rows)),{}};
        }
    }
    out.preparation.sourceIndexMs=now()-sourceIndexStart;
    const auto sourcePitchStart=now();
    using ObservedPitch=IndexObservedPitch;
    struct ObservedFile
    {
        juce::File file;String sha;juce::int64 size=0;juce::Time modified;bool usable=false;
    };
    std::map<String,ObservedFile> observedFiles;
    const auto observeFile=[&](const juce::File& file)->const ObservedFile&
    {
        const auto key=pathKey(file);auto [at,inserted]=observedFiles.try_emplace(key);
        if(inserted)
        {
            auto& observed=at->second;observed.file=file;
            if(file.existsAsFile())
            {
                observed.size=file.getSize();observed.modified=file.getLastModificationTime();
                observed.sha=juce::SHA256(file).toHexString();++out.registeredAnalysis.sourceFileHashes;
                observed.usable=file.existsAsFile()&&observed.size==file.getSize()&&observed.modified==file.getLastModificationTime();
            }
        }
        return at->second;
    };
    std::set<String> manifestsWithAnalysis,registeredFiles;
    for(const auto& [manifest,document]:documents)
        if(std::any_of(document->audio.begin(),document->audio.end(),[](const auto& a){return a.analysisCache.isNotEmpty();}))manifestsWithAnalysis.insert(manifest);
    struct RegisteredInput{String key,manifest;const Catalog::Entry* entry=nullptr;};std::vector<RegisteredInput> registeredInputs;
    // Pinned manual completion needs raw phone/C correspondence and the LIVE
    // endpoint clocks, not a fresh acoustic ranking of every alias in the bank.
    // Keep all signed donor rows and resolve/SHA proofs; skip only unrelated
    // stored GAME/FCPE payload decoding/sustain scans under this strict profile.
    const bool pinnedBridgeProofOnly=options.fixedSources.size()>=2&&!options.useSourcePitchCompatibility
        &&!options.restrictToVerifiedSourceFiles&&options.verifiedSourcePitch.empty()
        &&!nativeAutomaticQualityActive(requestedQuality)&&!options.nonlinearSegmentStretch
        &&!options.useAudibleMaterialQualification;
    for(const auto& entry:out.catalogue.entries)if(!pinnedBridgeProofOnly&&entry.format==Catalog::Format::otto&&manifestsWithAnalysis.count(pathKey(entry.manifest)))
    {const auto key=pathKey(entry.audio);if(registeredFiles.insert(key).second)registeredInputs.push_back({key,pathKey(entry.manifest),&entry});}
    std::vector<ObservedFile> hashed(registeredInputs.size());
    const auto hashFile=[&](std::size_t i)
    {
        auto& observed=hashed[i];const auto& file=registeredInputs[i].entry->audio;observed.file=file;
        if(file.existsAsFile())
        {observed.size=file.getSize();observed.modified=file.getLastModificationTime();observed.sha=juce::SHA256(file).toHexString();
            observed.usable=file.existsAsFile()&&observed.size==file.getSize()&&observed.modified==file.getLastModificationTime();}
    };
    out.preparation.sourcePitchWorkers=material_preparation::concurrency(options.preparationWorkers,registeredInputs.size());
    if(!material_preparation::run(registeredInputs.size(),options.preparationWorkers,hashFile,error,cancel))return false;
    for(std::size_t i=0;i<registeredInputs.size();++i)
    {if(hashed[i].sha.isNotEmpty())++out.registeredAnalysis.sourceFileHashes;observedFiles.emplace(registeredInputs[i].key,std::move(hashed[i]));}
    if(options.useSourcePitchCompatibility||options.restrictToVerifiedSourceFiles||!options.verifiedSourcePitch.empty())
    {
        if(options.verifiedSourcePitch.size()>options.policy.maxCandidates)return fail("Too many verified source-pitch observations");
        for(const auto& supplied:options.verifiedSourcePitch)
        {
            if(stopped())return fail("Material source-pitch verification cancelled");
            const auto key=pathKey(supplied.sourceFile);const auto sha=supplied.expectedSHA256.toLowerCase();
            if(const auto previous=measuredSources.find(key);previous!=measuredSources.end())
            {
                if(previous->second.sha!=sha||!supplied.reference||!previous->second.reference
                    ||!sameFullPitch(*previous->second.reference,*supplied.reference))
                {previous->second.usable=false;previous->second.conflict=true;out.warnings.addIfNotAlreadyThere("Conflicting full-source pitch evidence ignored: "+supplied.sourceFile.getFileName());}
                continue;
            }
            ObservedPitch observed;observed.file=supplied.sourceFile;observed.sha=sha;observed.reference=supplied.reference;
            if(sha.length()==64&&sha.containsOnly("0123456789abcdef")&&supplied.reference
                &&supplied.reference->size()<=options.policy.maxMetrics&&validFullPitch(*supplied.reference)&&supplied.sourceFile.existsAsFile())
            {
                const auto& current=observeFile(supplied.sourceFile);
                observed.size=current.size;observed.modified=current.modified;
                observed.usable=current.usable&&current.sha==sha;
            }
            if(!observed.usable)out.warnings.addIfNotAlreadyThere("Unverified/stale full-source pitch evidence ignored: "+supplied.sourceFile.getFileName());
            measuredSources.emplace(key,std::move(observed));
        }
    }
    // Registered acoustic payloads are derived facts, not DS source truth. Read
    // at most once per physical WAV, regardless of aliases/annotation variants.
    // No model hashes, NN execution, source annotation writes or pool restriction
    // are introduced here. Caller-provided and registered facts must agree.
    std::map<String,std::unique_ptr<MaterialSourceAnalysisCache::LookupSession>> registeredLookups;
    for(const auto& [manifest,document]:documents)if(!pinnedBridgeProofOnly&&manifestsWithAnalysis.count(manifest))
        registeredLookups.emplace(manifest,std::make_unique<MaterialSourceAnalysisCache::LookupSession>(*document,options.preparationWorkers));
    enum class CacheState{missingSource,miss,invalid,variantMismatch,pitchInvalid,valid};
    struct DecodedSource{CacheState state=CacheState::missingSource;String error,gameModel;std::shared_ptr<const std::vector<NativeSourcePitchPoint>> reference;};
    std::vector<DecodedSource> decoded(registeredInputs.size());const auto& immutableObserved=observedFiles;const auto& immutableLookups=registeredLookups;
    const auto decodeSource=[&](std::size_t i)
    {
        const auto& input=registeredInputs[i];const auto& entry=*input.entry;const auto& current=immutableObserved.at(input.key);auto& result=decoded[i];
        if(!current.usable)return;
        backend::AnalysisResult stored;
        if(!immutableLookups.at(input.manifest)->lookup(entry.manifest,entry.audio,current.sha,options.registeredAnalysisSignature,stored,result.error))
        {result.state=result.error.isNotEmpty()?CacheState::invalid:CacheState::miss;return;}
        if(options.registeredGameModel.isNotEmpty()&&!stored.status.gameModel.equalsIgnoreCase(options.registeredGameModel.trim()))
        {result.state=CacheState::variantMismatch;result.gameModel=stored.status.gameModel;return;}
        result.reference=nativeSourcePitchReference(stored.sourcePitchNotes,[](double seconds){return seconds;});
        result.state=(!result.reference||result.reference->size()>options.policy.maxMetrics||!validFullPitch(*result.reference))?CacheState::pitchInvalid:CacheState::valid;
    };
    if(!material_preparation::run(registeredInputs.size(),options.preparationWorkers,decodeSource,error,cancel))return false;
    // Deterministic merge in original catalogue/physical-file order. No worker
    // touches warnings, counters, maps or the caller-supplied evidence pool.
    for(std::size_t i=0;i<registeredInputs.size();++i)
    {
        if(stopped())return fail("Registered source-pitch lookup cancelled");
        const auto& input=registeredInputs[i];const auto& e=*input.entry;const auto& key=input.key;const auto& current=observedFiles.at(key);const auto& result=decoded[i];
        ++out.registeredAnalysis.files;
        if(result.state==CacheState::missingSource){++out.registeredAnalysis.invalid;out.warnings.addIfNotAlreadyThere("Registered analysis source is missing/changed while hashing: "+e.audio.getFullPathName());continue;}
        if(result.state==CacheState::miss){++out.registeredAnalysis.misses;continue;}
        if(result.state==CacheState::invalid){++out.registeredAnalysis.invalid;out.warnings.addIfNotAlreadyThere("Invalid registered analysis ignored (human rows retained): "+e.audio.getFullPathName()+" | "+result.error);continue;}
        ++out.registeredAnalysis.hits;
        if(result.state==CacheState::variantMismatch){++out.registeredAnalysis.variantMismatches;out.warnings.addIfNotAlreadyThere("Registered analysis GAME variant mismatch; acoustic facts ignored: "+e.audio.getFullPathName()+" stored="+result.gameModel+" requested="+options.registeredGameModel);continue;}
        if(result.state==CacheState::pitchInvalid){++out.registeredAnalysis.invalid;out.warnings.addIfNotAlreadyThere("Registered full-source pitch is invalid/over budget; ignored: "+e.audio.getFullPathName());continue;}
        ObservedPitch observed;observed.file=e.audio;observed.sha=current.sha;observed.reference=result.reference;
        observed.size=current.size;observed.modified=current.modified;observed.usable=true;observed.registered=true;
        const auto previous=measuredSources.find(key);
        if(previous!=measuredSources.end())
        {
            if(previous->second.conflict||previous->second.sha!=observed.sha||!previous->second.reference||!sameFullPitch(*previous->second.reference,*result.reference))
            {previous->second.usable=false;previous->second.conflict=true;out.warnings.addIfNotAlreadyThere("Registered/caller full-source pitch evidence conflicts; neither is promoted to quality/source truth: "+e.audio.getFullPathName());continue;}
            previous->second=std::move(observed);
        }
        else measuredSources.emplace(key,std::move(observed));
        ++out.registeredAnalysis.usableFiles;useSourcePitchCompatibility=true;
    }
    if(out.registeredAnalysis.files)
    {
        const auto& stats=out.registeredAnalysis;
        out.warnings.add("Registered analysis cache: physical files="+String(juce::int64(stats.files))+", hits="+String(juce::int64(stats.hits))
            +", usable="+String(juce::int64(stats.usableFiles))+", source/config misses="+String(juce::int64(stats.misses))
            +", invalid="+String(juce::int64(stats.invalid))+", GAME variant mismatch="+String(juce::int64(stats.variantMismatches))
            +"; no NN or annotation writes; no automatic verified-file pool restriction");
        if(options.registeredAnalysisSignature.isEmpty()&&stats.usableFiles)
            out.warnings.add("Registered analysis stored-facts mode: source SHA/epoch/payload verified; current model bytes were NOT compared (caller selected no current signature)");
        else if(stats.misses)
            out.warnings.add("Registered analysis cache source/config mismatch or missing matching payload: ignored, not classified as known acoustic quality");
    }
    out.preparation.sourcePitchMs=now()-sourcePitchStart;
    const auto entryFactsStart=now();
    if(options.useAudibleMaterialQualification)
    {
        std::map<String,juce::File> uniqueFiles;
        for(const auto& e:out.catalogue.entries)uniqueFiles.emplace(pathKey(e.audio),e.audio);
        std::vector<std::pair<String,juce::File>> files(uniqueFiles.begin(),uniqueFiles.end());
        std::vector<std::shared_ptr<const NativeMaterialRmsProfile>> preparedProfiles(files.size());
        std::vector<String> errors(files.size());
        const auto preparePcm=[&](std::size_t i)
        {
            const auto observed=observedFiles.find(files[i].first);
            String sha;
            if(observed!=observedFiles.end()&&observed->second.usable)sha=observed->second.sha;
            else sha=juce::SHA256(files[i].second).toHexString();
            preparedProfiles[i]=nativeMaterialRmsProfileFor(files[i].second,sha,errors[i]);
        };
        if(!material_preparation::run(files.size(),options.preparationWorkers,preparePcm,error,cancel))return false;
        std::size_t good=0;
        for(std::size_t i=0;i<files.size();++i)
        {
            if(preparedProfiles[i]){audibleProfiles.emplace(files[i].first,std::move(preparedProfiles[i]));++good;}
            else out.warnings.addIfNotAlreadyThere("Audible-body evidence unavailable (not confirmed good): "+files[i].second.getFileName()+" | "+errors[i]);
        }
        out.warnings.add("Source PCM audibility qualification: verified files="+String(juce::int64(good))
            +"; 5ms energy bins; no voicing/F0 inference; raw source/clock unchanged");
    }
    std::map<std::tuple<String,double,double>,NativePitchSupportEvidence> pitchSupportByDomain;
    out.facts.reserve(out.catalogue.entries.size());
    for(const auto& e:out.catalogue.entries)
    {
        const auto& source=sources.at(sourceKey(e));EntryFacts f;f.identity=entryKey(e);f.sourceIdentity=sourceKey(e);f.rows=source.rows;f.alias=e.alias;
        f.metrics.durationSeconds=std::max(.001,e.row.regionEndSeconds-e.row.alignmentSeconds);
        const auto& truth=source.annotation;f.audioSHA=truth.getProperty("audioSHA",{}).toString();
        if(const auto observed=measuredSources.find(pathKey(e.audio));observed!=measuredSources.end())
        {
            f.verifiedSourceFileMatched=observed->second.usable
                &&(f.audioSHA.isEmpty()||observed->second.sha==f.audioSHA.toLowerCase());
            f.registeredSourcePitchMatched=f.verifiedSourceFileMatched&&observed->second.registered;
        }
        auto description=matching(truth.getProperty("viewRows",{}),e.regionId);
        if(description.isObject())
        {
            f.kind=description.getProperty("kind",{}).toString();f.alias=description.getProperty("baseAlias",{}).toString();
            f.consonant=description.getProperty("consonant",{}).toString();f.vowel=description.getProperty("vowel",{}).toString();
            f.previousVowel=description.getProperty("previousVowel",{}).toString();
            f.sourceTruthKnown=static_cast<bool>(description.getProperty("physicalContext",false))&&f.audioSHA.isNotEmpty();
            if (truth.getProperty("derivedFrom", {}).toString().isEmpty())
            {
                String proofError;
                f.sourceTruthKnown = validateCvvcTransitionEvidence(e.row, description, truth, source.provenance, proofError);
                if (!f.sourceTruthKnown) out.warnings.addIfNotAlreadyThere("CVVC bridge evidence rejected: " + e.regionId + " | " + proofError);
            }
        }
        else
        {
            description=matching(truth.getProperty("syllables",{}),e.regionId);
            const auto phoneValues=truth.getProperty("phones",{});const auto* phones=phoneValues.getArray();
            const int first=static_cast<int>(description.getProperty("firstPhone",-1)),count=static_cast<int>(description.getProperty("phoneCount",0));
            const int nucleus=static_cast<int>(description.getProperty("nucleusOffset",-1));
            String evidenceError;
            if(phones&&first>=0&&count>0&&nucleus>=0&&nucleus<count&&first<=phones->size()-count
                &&NativeContextMaterialViews::validateBaseRowEvidence(e.row,truth,source.provenance,evidenceError))
            {
                f.vowel=(*phones)[first+nucleus].getProperty("symbol",{}).toString();
                for(int j=0;j<nucleus;++j){if(j)f.consonant+=" ";f.consonant+=(*phones)[first+j].getProperty("symbol",{}).toString();}
                f.sourceTruthKnown=f.audioSHA.isNotEmpty();
                if(first==0)f.startsAfterBarrier=true;
                else
                {
                    const auto symbol=(*phones)[first-1].getProperty("symbol",{}).toString();
                    f.startsAfterBarrier=symbol=="SP"||symbol=="AP"||symbol=="EP"||symbol=="GS"||symbol=="cl";
                }
            }
            else if(description.isObject())
                out.warnings.addIfNotAlreadyThere("Base pronunciation evidence is no longer exact; CV context/pitch remain unknown: "+e.regionId+" | "+evidenceError);
        }
        // Ordinary CV banks do not need DS source truth. Only recognise one
        // conventional CV alias on a normal row; never split a sentence/VC alias
        // or infer a transition's internal boundary from whitespace/filename.
        f.pronunciationKnown=f.sourceTruthKnown;
        if(!f.sourceTruthKnown&&truth.isVoid()&&f.kind.isEmpty()&&e.row.pronunciationKind==PronunciationKind::normal&&!e.row.nativeTransition)
        {
            auto exact=e.alias.trim();
            // Context-prefix aliases require separate physical proof and must
            // not be silently downgraded to a full-CV recording.
            if(!exact.containsAnyOf(" \t[]"))f.pronunciationKnown=Grammar::singleCV(grammar.signature(exact),f.consonant,f.vowel);
            else if(!exact.containsAnyOf("[]"))
            {
                const auto words=juce::StringArray::fromTokens(exact," \t","\"");
                String c,v;
                // Standard start/same-vowel aliases may name ONE real pure-V
                // row. Zero C and all-V geometry are indispensable; do not drop
                // a different-vowel prefix or normalise arbitrary multiwords.
                if(words.size()==2&&Grammar::singleCV(grammar.signature(words[1]),c,v)&&c.isEmpty()
                    &&(words[0]=="-"||grammar.signature(words[0])==grammar.signature(words[1]))
                    &&sameTime(e.row.regionStartSeconds,e.row.alignmentSeconds)&&std::abs(e.row.fixedDurationSeconds)<=1.e-8)
                {
                    const auto segments=SampleSettings::nativeSegmentsFor(e.row);
                    if(!segments.empty()&&std::all_of(segments.begin(),segments.end(),[](const auto& s){return s.role==NativeSegmentRole::vowel;}))
                    {f.pronunciationKnown=true;f.consonant.clear();f.vowel=v;f.alias=words[1];}
                }
            }
        }
        const auto baseRow=description.getProperty("baseRowId",e.regionId).toString();
        if(matching(truth.getProperty("playbackProjection",{}).getProperty("rows",{}),baseRow).isObject())
            f.metrics.riskFlags.push_back("physical_end_projection");
        if(f.sourceTruthKnown)f.annotatedToneMidi=f.metrics.toneMidi=referencePitch(truth,e.row.alignmentSeconds,e.row.regionEndSeconds);
        if(useSourcePitchCompatibility&&(f.sourceTruthKnown||f.registeredSourcePitchMatched)&&!e.row.nativeUnpitched
            &&e.row.pronunciationKind==PronunciationKind::normal&&f.kind!="VC")
        {
            f.metrics.sourcePitchCompatibility=true;
            // ONLY the semantic V domain P..end, not prefix/C or a neighbouring
            // syllable. This is cost evidence; no region/clock/source F0 changes.
            f.metrics.annotatedPitchSpanSemitones=annotatedPitchSpan(truth,e.row.alignmentSeconds,e.row.regionEndSeconds);
            const auto evidence=measuredSources.find(pathKey(e.audio));
            if(evidence!=measuredSources.end()&&evidence->second.usable&&f.audioSHA.isNotEmpty()&&evidence->second.sha!=f.audioSHA.toLowerCase())
                out.warnings.addIfNotAlreadyThere("Full-source pitch/catalogue audio SHA disagree; measured pitch ignored: "+e.audio.getFileName());
            if(evidence!=measuredSources.end()&&evidence->second.usable&&(f.audioSHA.isEmpty()||evidence->second.sha==f.audioSHA.toLowerCase()))
                if(const auto pitch=measuredVowelPitch(*evidence->second.reference,e.row.alignmentSeconds,e.row.regionEndSeconds))
                {
                    f.metrics.toneMidi=pitch->median;f.metrics.measuredPitchSpreadSemitones=pitch->spread;f.metrics.unknownMeasuredPitch=false;
                    f.metrics.measuredResidualSpreadSemitones=pitch->residualSpread;
                    f.metrics.measuredResidualSlopeSemitonesPerSecond=pitch->maximumResidualSlope;
                    if(f.annotatedToneMidi&&std::abs(*f.annotatedToneMidi-pitch->median)>options.policy.allowedMeasuredSpread)
                        out.warnings.addIfNotAlreadyThere("Annotation/measured V pitch disagree (cost evidence only, source unchanged): "+e.audio.getFileName()
                            +" P="+String(e.row.alignmentSeconds,6)+" end="+String(e.row.regionEndSeconds,6)
                            +" annotated="+String(*f.annotatedToneMidi,3)+" measured="+String(pitch->median,3));
                }
        }
        if(f.verifiedSourceFileMatched)
        {
            const auto evidence=measuredSources.find(pathKey(e.audio));
            if(evidence!=measuredSources.end()&&evidence->second.usable&&evidence->second.reference)
            {
                auto exact=e.row;exact.materialAudioId=e.audioId;exact.materialRegionId=e.regionId;
                f.sustainEvidence=deriveNativeSustainEvidence(exact,*evidence->second.reference,evidence->second.sha,"native-index-verified-full-file-pitch");
            }
        }
        if(nativeAutomaticQualityActive(requestedQuality))
        {
            if(f.verifiedSourceFileMatched&&!e.row.nativeUnpitched)
            {
                const auto measured=measuredSources.find(pathKey(e.audio));
                if(measured!=measuredSources.end()&&measured->second.usable&&measured->second.reference)
                {
                    const auto begin=e.row.pronunciationKind==PronunciationKind::transition?e.row.regionStartSeconds:e.row.alignmentSeconds;
                    const auto end=e.row.pronunciationKind==PronunciationKind::transition&&e.row.nativeTransition?e.row.nativeTransition->boundarySourceSeconds:e.row.regionEndSeconds;
                    const auto key=std::make_tuple(pathKey(e.audio),begin,end);const auto [cached,first]=pitchSupportByDomain.try_emplace(key);
                    if(first)cached->second=measureNativePitchSupport(*measured->second.reference,begin,end);
                    f.metrics.pitchSupport=cached->second;
                }
            }
            const auto& support=f.metrics.pitchSupport;
            switch(support.status)
            {
                case NativePitchSupportStatus::measured:++out.quality.measured;break;
                case NativePitchSupportStatus::fullUV:++out.quality.fullUV;break;
                case NativePitchSupportStatus::insufficient:++out.quality.insufficient;break;
                default:++out.quality.unknown;break;
            }
            if(support.unvoicedFraction)out.quality.measuredUVSum+=*support.unvoicedFraction;
            if(support.longestUnvoicedSeconds)out.quality.maximumUnvoicedRunSeconds=std::max(out.quality.maximumUnvoicedRunSeconds,*support.longestUnvoicedSeconds);
        }
        if(f.metrics.toneMidi&&f.metrics.unknownMeasuredPitch)f.metrics.riskFlags.push_back("pitch_annotation_only");
        else if(truth.isVoid()&&e.row.melodyneData&&e.row.melodyneOriginalPitchCenterCents>0)
            f.metrics.toneMidi=e.row.melodyneOriginalPitchCenterCents/100.;
        // Only ordinary semantic V domains (or the real donor-V prefix of a
        // VC) are qualified. Never reject a consonant for lacking F0: PCM
        // energy, including noisy/unvoiced speech, is the evidence here.
        if(options.useAudibleMaterialQualification&&!e.row.nativeUnpitched)
            if(const auto pcm=audibleProfiles.find(pathKey(e.audio));pcm!=audibleProfiles.end())
            {
                const auto from=e.row.pronunciationKind==PronunciationKind::transition?e.row.regionStartSeconds:e.row.alignmentSeconds;
                const auto to=e.row.pronunciationKind==PronunciationKind::transition&&e.row.nativeTransition
                    ?e.row.nativeTransition->boundarySourceSeconds:e.row.regionEndSeconds;
                f.pcmSourceSHA=juce::String(pcm->second->sourceSHA);
                f.metrics.audibleBody=nativeMaterialBodyEvidence(*pcm->second,from,to);
                if(f.metrics.audibleBody.hardRejected)
                {if(e.row.pronunciationKind!=PronunciationKind::transition)f.metrics.unsafe=true;f.metrics.riskFlags.push_back("pcm_absent_semantic_vowel");}
                else if(f.metrics.audibleBody.known&&f.metrics.audibleBody.activeFraction<.70)
                    f.metrics.riskFlags.push_back("pcm_majority_quiet_semantic_vowel");
            }
        // Annotation confidence and audibility are NOT articulation clarity.
        out.facts.push_back(std::move(f));
    }
    out.preparation.entryFactsMs=now()-entryFactsStart;
    const auto fullConsonantStart=now();
    // Target-independent signed/raw full-C proof is retained with exactly this
    // immutable manifest snapshot. Query retargeting never invents or weakens it;
    // resolution/Model still recheck the original exact source bytes on apply.
    std::map<String,std::pair<bool,String>> fullConsonantByRow;
    for(std::size_t ei=0;ei<out.facts.size();++ei)if(out.facts[ei].kind=="VC"&&out.facts[ei].sourceTruthKnown
        &&(!options.restrictToVerifiedSourceFiles||out.facts[ei].verifiedSourceFileMatched))
    {
        if(stopped())return fail("Material full-consonant verification cancelled");
        auto& f=out.facts[ei];const auto& e=out.catalogue.entries[ei];const auto& source=sources.at(f.sourceIdentity);
        const auto [proof,first]=fullConsonantByRow.try_emplace(rowKey(e));
        if(first)
        {
            ++out.preparation.fullConsonantProofChecks;
            if(!source.validation)return fail("Missing immutable full-consonant validation session");
            proof->second.first=source.validation->validateFullConsonantBridge(e.audioId,e.regionId,proof->second.second);
        }
        f.fullConsonantBridgeVerified=proof->second.first;
        if(!f.fullConsonantBridgeVerified)out.warnings.addIfNotAlreadyThere("VC review-only; cannot pair with P-start vowelBody: "+e.regionId+" | "+proof->second.second);
    }
    out.preparation.fullConsonantProofMs=now()-fullConsonantStart;
    for(const auto& [manifest,session]:contextSessions)
    {
        juce::ignoreUnused(manifest);const auto stats=session->statistics();
        out.preparation.contextGeneratedSignatureChecks+=stats.generatedSignatureChecks;out.preparation.contextVariantParses+=stats.variantParses;
        out.preparation.contextInventoryParses+=stats.inventoryParses;out.preparation.contextFullConsonantChecks+=stats.fullConsonantChecks;
    }
    const auto captureStart=now();auto inventory=std::make_shared<Inventory>();inventory->baseline=out;inventory->baseline.trackId.clear();
    inventory->baseline.notes.clear();inventory->baseline.candidates.clear();inventory->baseline.bridges.clear();inventory->baseline.plan={};
    inventory->baseline.choices.clear();inventory->baseline.bridgeChoices.clear();inventory->baseline.missingNoteIds.clear();inventory->baseline.resolved=false;
    inventory->sourceOptions=options;inventory->grammar=grammar;inventory->sources=sources;inventory->measuredSources=measuredSources;inventory->audibleProfiles=audibleProfiles;
    // Session memo lives only in this preparation operation. The immutable
    // inventory retains its proven facts/bytes, not mutable validator caches.
    for(auto& [key,source]:inventory->sources){juce::ignoreUnused(key);source.validation.reset();}
    inventory->useSourcePitchCompatibility=useSourcePitchCompatibility;out.inventory=std::move(inventory);
    out.preparation.inventoryCaptureMs=now()-captureStart;
    }
    out.automaticQuality=requestedQuality;
    out.modulationOnlySourcePitch=requestedOptions.modulationOnlySourcePitch;
    out.honourAuthoredPreutterance=requestedOptions.honourAuthoredPreutterance;
    out.nonlinearSegmentStretch=requestedOptions.nonlinearSegmentStretch;
    if(options.diagnosticQualityOverride)out.warnings.add("diagnostic override active: maximumElasticStretchRatio="+String(requestedQuality.maximumElasticStretchRatio,6)
        +" prefixTailFraction="+String(requestedQuality.maximumPrefixTailFraction,6)+" leadTailFraction="+String(requestedQuality.maximumLeadTailFraction,6));
    const auto candidateStart=now();
    std::set<String> knownVowels;
    for(const auto& [key,source]:sources)
    {
        juce::ignoreUnused(key);const auto inventory=source.provenance.getProperty("inventories",{}).getProperty("vowels",{});
        if(const auto* values=inventory.getArray())for(const auto& v:*values)knownVowels.insert(v.toString());
    }
    for(const auto& f:out.facts)if(f.pronunciationKnown&&f.vowel.isNotEmpty())knownVowels.insert(f.vowel);
    for(const auto& target:targets)
    {
        const auto raw=target.note->label.trim();auto words=juce::StringArray::fromTokens(raw," \t","\"");words.removeEmptyStrings();
        A::ScoreNote n;n.id=target.note->id;n.startSeconds=target.start;n.durationSeconds=target.note->durationSeconds;n.midi=target.note->midiNote;
        n.extend=raw=="+"||raw==juce::String::fromUTF8("ー");n.breakAfter=words.size()==2&&words[1]=="R";
        bool multiMora=false;juce::String moraTail;
        n.label=resolveMultiMoraLabel(grammar,n.breakAfter?words[0]:raw,multiMora,moraTail);
        if(multiMora)out.warnings.add("Multi-mora lyric '"+raw+"' is sung as its first mora '"+n.label
            +"' (trailing '"+moraTail+"' has no separate score note; add one to hear it, as in UTAU)");
        A::ScoreNote barrierProbe;barrierProbe.label=raw;
        if(A::isBarrier(barrierProbe)){n.barrier=true;n.label=raw;}
        const auto parts=juce::StringArray::fromTokens(n.label," ","\"");
        if(parts.size()>0){n.currentVowel=parts[parts.size()-1];for(int i=0;i+1<parts.size();++i){if(i)n.currentConsonant+=" ";n.currentConsonant+=parts[i];}}
        if(!n.extend&&!n.breakAfter&&n.currentVowel==n.label&&!knownVowels.count(n.currentVowel))
        {
            std::set<std::pair<String,String>> phones;
            for(const auto& f:out.facts)if(f.pronunciationKnown&&grammar.signature(f.alias)==n.label)phones.insert({f.consonant,f.vowel});
            if(phones.size()==1){n.currentConsonant=phones.begin()->first;n.currentVowel=phones.begin()->second;}
        }
        if(n.extend)
        {
            n.label=raw;n.currentConsonant.clear();n.currentVowel.clear();
            if(!out.notes.empty())
            {
                const auto& previous=out.notes.back();
                if(!A::isBarrier(previous)&&!previous.breakAfter&&sameTime(previous.startSeconds+previous.durationSeconds,n.startSeconds)
                    &&knownVowels.count(previous.currentVowel))n.label=n.currentVowel=previous.currentVowel;
            }
            if(n.currentVowel.isEmpty())out.warnings.add("Extender has no adjacent declared preceding vowel; left uncovered: "+n.id);
        }
        if(n.breakAfter)
        {
            // Score aliases such as Japanese `n` can explicitly denote the
            // vowel-only dictionary phone N. Resolve ONLY a unique no-onset
            // source declaration; never collapse the distinct raw C phone n.
            if(parts.size()==1&&!knownVowels.count(n.label))
            {
                std::set<String> declared;
                for(const auto& f:out.facts)if(f.pronunciationKnown&&f.consonant.isEmpty()
                    &&knownVowels.count(f.vowel)&&grammar.signature(f.alias)==n.label)declared.insert(f.vowel);
                if(declared.size()==1)n.label=n.currentVowel=*declared.begin();
            }
            if(parts.size()!=1||!knownVowels.count(n.label))
            {n.label="unresolved-vowel-release:"+raw;n.currentVowel.clear();}
            n.currentConsonant.clear();
            out.warnings.add("Explicit vowel release requests only V and resets following context; no unproved tail/release sound assumed: "+n.id);
        }
        if(raw.equalsIgnoreCase("br"))out.warnings.add("br retained as an explicit silent/breath barrier; no AP sample was guessed or synthesized: "+n.id);
        const auto& authored=*target.note;
        const bool hasAuthoredPitch=!authored.pitchControlPoints.empty()||std::any_of(authored.contour.begin(),authored.contour.end(),[](const auto& p){return p.hasManualTarget;});
        if(n.breakAfter||(n.extend&&!out.notes.empty()&&out.notes.back().musicalIntent==A::MusicalSourceIntent::vowelRelease))
            n.musicalIntent=A::MusicalSourceIntent::vowelRelease;
        else if(options.musicalIntent!=A::MusicalSourceIntent::unspecified)n.musicalIntent=options.musicalIntent;
        else if(hasAuthoredPitch)n.musicalIntent=A::MusicalSourceIntent::authoredPitch;
        else if(authored.nativeSourceTrendTranspose&&authored.materialTargetPitchLocked)n.musicalIntent=A::MusicalSourceIntent::retainedHeld;
        out.notes.push_back(std::move(n));
    }
    enum class QueryRejection {quality,stretch,prefix,capability};
    struct QueryWork
    {
        std::vector<std::size_t> exactEntries;std::set<String> rendererRows,admittedRows;
        std::map<String,QueryRejection> firstRejection;
    };
    std::vector<QueryWork> queryWork(out.notes.size());std::map<String,std::vector<std::size_t>> queryTargets;
    for(std::size_t i=0;i<out.notes.size();++i)if(!A::isBarrier(out.notes[i]))
        queryTargets[(out.notes[i].extend||out.notes[i].breakAfter?String("V:")+out.notes[i].currentVowel:String("A:")+out.notes[i].label)].push_back(i);
    const auto observeExact=[&](const String& key,std::size_t entry,bool rendererEligible)
    {
        const auto wanted=queryTargets.find(key);if(wanted==queryTargets.end())return;
        const auto physical=rowKey(out.catalogue.entries[entry]);
        for(const auto note:wanted->second){queryWork[note].exactEntries.push_back(entry);if(rendererEligible)queryWork[note].rendererRows.insert(physical);}
    };
    struct CanonicalSource
    {
        std::vector<Catalog::Entry> views;
        std::map<std::pair<String,String>,std::vector<std::size_t>> originals;
    };
    std::map<String,std::vector<std::size_t>> bySignature,byVowel;std::map<String,CanonicalSource> baseGroups;
    // Which source groups even contain a given opening syllable. The chain search
    // used to run matchSequences against EVERY group for EVERY note (330 x 278
    // calls, ~120 s on a full lane).
    std::map<String,std::vector<String>> groupsByToken;
    // Diagnostic: does ANY source recording hold both a signed VC bridge and a
    // full CV for the same syllable? Decides whether "bridge + syllable" can be
    // realised from one recording before it is implemented.
    std::map<std::pair<String,String>,bool> syllableBySource;
    std::size_t bridgeBodySameRecording=0,bridgeBodySyllableAvailable=0;
    for(std::size_t ei=0;ei<out.facts.size();++ei)
    {
        const auto& f=out.facts[ei];const auto& e=out.catalogue.entries[ei];
        const auto signature=f.pronunciationKnown?grammar.signature(f.alias):f.alias.trim();
        const bool rendererRow=f.kind!="VC"&&e.row.pronunciationKind==PronunciationKind::normal&&!e.row.nativeUnpitched;
        if(signature.isNotEmpty())observeExact("A:"+signature,ei,rendererRow);
        if(signature.isNotEmpty()&&rendererRow)bySignature[signature].push_back(ei);
        if(signature.isNotEmpty()&&rendererRow)syllableBySource[{f.sourceIdentity,matchToken(signature)}]=true;
        bool pureVRendererRow=false;
        if(f.pronunciationKnown&&f.vowel.isNotEmpty()&&(f.kind=="vowelBody"||(f.kind.isEmpty()&&f.consonant.isEmpty()))
            &&e.row.pronunciationKind==PronunciationKind::normal&&!e.row.nativeUnpitched&&!e.row.nativeTransition
            &&sameTime(e.row.regionStartSeconds,e.row.alignmentSeconds)&&std::abs(e.row.fixedDurationSeconds)<=1.e-8)
        {
            const auto segments=SampleSettings::nativeSegmentsFor(e.row);
            if(!segments.empty()&&std::all_of(segments.begin(),segments.end(),[](const auto& s){return s.role==NativeSegmentRole::vowel;})){byVowel[f.vowel].push_back(ei);pureVRendererRow=true;}
        }
        if(f.pronunciationKnown&&f.vowel.isNotEmpty())observeExact("V:"+f.vowel,ei,pureVRendererRow);
        if(f.kind.isEmpty()&&signature.isNotEmpty()&&e.row.pronunciationKind==PronunciationKind::normal)
        {
            auto& group=baseGroups[f.sourceIdentity];const auto token=matchToken(signature);
            auto& originals=group.originals[{rowKey(e),token}];
            if(originals.empty()){auto view=e;view.alias=token;group.views.push_back(std::move(view));}
            groupsByToken[token].push_back(f.sourceIdentity);
            originals.push_back(ei);
        }
    }
    for(auto& [token,groups]:groupsByToken)
    {
        juce::ignoreUnused(token);std::set<String> seen;
        std::erase_if(groups,[&](const auto& group){return !seen.insert(group).second;});
    }
    // References are pinned by the captured validated documents for this operation.
    std::map<std::pair<String,String>,const OttoMaterialIO::Audio*> immutableAudio;
    for(const auto& [manifest,doc]:out.catalogue.validatedDocuments)
        for(const auto& audio:doc->audio)immutableAudio.emplace(std::make_pair(manifest,audio.id),&audio);
    const auto audioFor=[&](std::size_t ei)->const OttoMaterialIO::Audio*
    {const auto& e=out.catalogue.entries[ei];const auto at=immutableAudio.find({pathKey(e.manifest),e.audioId});return at==immutableAudio.end()?nullptr:at->second;};
    const auto preferAlias=[&](std::size_t a,std::size_t b,std::size_t position)
    {
        const auto rank=[&](std::size_t at)
        {const auto& e=out.catalogue.entries[at];return e.alias==targets[position].note->label.trim()?0:e.alias==e.row.name?1:2;};
        const auto x=rank(a),y=rank(b);return x==y?out.catalogue.entries[a].alias<out.catalogue.entries[b].alias:x<y;
    };
    // A zero-duration declared event has no physical gap and cannot be encoded
    // as a fake playable OTTO row. The raw phone-index barrier therefore remains
    // an additional phonetic-chain guard above the generic physical Catalog API.
    // The adjacency proof depends only on the two catalog rows, but it re-parsed
    // provenance JSON on every call (once per source group per score note). One
    // memo removes ~120 s of repeated JSON work on a 330-note lane.
    std::map<std::pair<std::size_t,std::size_t>,bool> chainAllowedCache;
    const auto sourceAllowsChainUncached=[&](std::size_t left,std::size_t right)
    {
        // OFF removes multi-note optimization, not a real source-continuity
        // fact between two independently selected rows. Such a fact may avoid
        // inventing an unnecessary VC; it never changes either selected row.
        const auto& le=out.catalogue.entries[left];const auto& re=out.catalogue.entries[right];
        const auto at=sources.find(sourceKey(le));if(at==sources.end())return false;
        const auto& truth=at->second.annotation;
        if(truth.getProperty("schema",{}).toString()!="hachi.ds-source.v1")return true;
        auto a=matching(truth.getProperty("viewRows",{}),le.regionId);
        auto b=matching(truth.getProperty("viewRows",{}),re.regionId);
        const bool derived=a.isObject()||b.isObject();
        if(!a.isObject())a=matching(truth.getProperty("syllables",{}),le.regionId);
        if(!b.isObject())b=matching(truth.getProperty("syllables",{}),re.regionId);
        const int first=static_cast<int>(a.getProperty("firstPhone",-1)),count=static_cast<int>(a.getProperty("phoneCount",0));
        const int next=static_cast<int>(b.getProperty("firstPhone",-1));
        return first>=0&&count>0&&first+count==next&&(derived||le.row.connectedNextRegionId==re.regionId);
    };
    const auto sourceNode=[&](std::size_t ei,std::size_t position)
    {
        const auto& e=out.catalogue.entries[ei];const auto& f=out.facts[ei];const auto& n=out.notes[position];
        const auto& target=*targets[position].note;
        const auto velocity=target.importedConsonantVelocity.value_or(double(target.utauConsonantVelocity==inheritedUtauConsonantVelocity?track.utauConsonantVelocity:target.utauConsonantVelocity));
        auto exact=e.row;exact.materialAudioId=e.audioId;exact.materialRegionId=e.regionId;
        NativeScoreMaterialSource node{n.id,e.audioId,e.regionId,e.audio,exact,f.rows,n.startSeconds,n.durationSeconds,
            options.honourAuthoredPreutterance&&target.utauPreutteranceOverrideEnabled,target.utauPreutteranceSeconds,velocity,{},f.sustainEvidence};
        node.consonantVelocityKnown=target.importedConsonantVelocity.has_value()||target.utauConsonantVelocity!=inheritedUtauConsonantVelocity||track.utauConsonantVelocity!=100;
        node.automaticQuality=requestedQuality;
        return node;
    };
    std::map<std::pair<String,String>,std::vector<std::size_t>> bridgeEntries;
    for(std::size_t ei=0;ei<out.facts.size();++ei)if(out.facts[ei].kind=="VC"&&out.facts[ei].sourceTruthKnown
        &&out.facts[ei].fullConsonantBridgeVerified&&!out.facts[ei].metrics.unsafe&&(!options.restrictToVerifiedSourceFiles||out.facts[ei].verifiedSourceFileMatched))
    {const auto& f=out.facts[ei];bridgeEntries[{f.previousVowel,f.consonant}].push_back(ei);}
    // Full syllables need not share a recording with the VC: compare exact raw
    // consonant phones and their boundary correspondence, never alias spelling.
    struct SyllablePair {bool valid=false;NativeCvvcConsonantMap map;String error;};
    std::map<std::pair<std::size_t,std::size_t>,SyllablePair> syllablePairs;
    const auto syllablePairFor=[&](std::size_t donor,std::size_t receiver)->const SyllablePair&
    {
        const auto [at,fresh]=syllablePairs.try_emplace({donor,receiver});
        if(fresh)
        {
            const auto* a=audioFor(donor);const auto* b=audioFor(receiver);
            at->second.valid=a&&b&&nativeCvvcConsonantMap(*a,out.catalogue.entries[donor].regionId,
                *b,out.catalogue.entries[receiver].regionId,at->second.map,at->second.error);
        }
        return at->second;
    };
    auto indexOptions=options;
    if(indexOptions.completeSyllableCvvc)indexOptions.policy.preferCoveredConsonantJunctions=true;
    if(indexOptions.completeSyllableCvvc&&indexOptions.policy.reachabilityLaneCapacity==0)
        indexOptions.policy.reachabilityLaneCapacity=indexOptions.policy.topKPerPositionAndKind;
    std::set<String> candidateIds;bool preparationPruned=false;
    double profAddMs=0;std::size_t profCalls=0;
    std::set<String> articulationFallbackNotes;
    const auto pcmFor=[&](const juce::File& file)->const NativeMaterialRmsProfile*
    {const auto at=audibleProfiles.find(pathKey(file));return at==audibleProfiles.end()?nullptr:at->second.get();};
    const auto sourceAllowsChain=[&](std::size_t left,std::size_t right)
    {
        const auto key=std::make_pair(left,right);
        const auto found=chainAllowedCache.find(key);
        if(found!=chainAllowedCache.end())return found->second;
        const auto value=sourceAllowsChainUncached(left,right);
        chainAllowedCache.emplace(key,value);
        return value;
    };
    std::vector<std::optional<std::size_t>> utauMain(out.notes.size());
    std::vector<std::optional<native_utau_independent::Oto>> utauVc(out.notes.size());
    std::map<String,String> originalAudioSHAs,nativeAudioSHAs;
    for(std::size_t ei=0;ei<out.facts.size();++ei){const auto& f=out.facts[ei];
        nativeAudioSHAs.emplace(out.catalogue.entries[ei].audio.getFullPathName(),!f.pcmSourceSHA.isEmpty()?f.pcmSourceSHA:f.audioSHA);}
    const auto matchesUtauAudio=[&](const Catalog::Entry& e,const native_utau_independent::Oto& oto)
    {
        const juce::File original(String::fromUTF8(oto.file.c_str()));
        if(e.audio.getFileName()!=original.getFileName())return false;
        const auto key=original.getFullPathName();auto at=originalAudioSHAs.find(key);
        if(at==originalAudioSHAs.end())at=originalAudioSHAs.emplace(key,original.existsAsFile()?juce::SHA256(original).toHexString():String{}).first;
        const auto f=nativeAudioSHAs.find(e.audio.getFullPathName());
        const auto nativeSHA=f==nativeAudioSHAs.end()?String{}:f->second;
        return at->second.isNotEmpty()&&at->second==nativeSHA;
    };
    if(utauReference)
    {
        out.utauReferenceOto=utauReference->oto;out.utauReferenceOtoSHA=utauReference->sha;
        for(std::size_t i=0;i<out.notes.size();++i)
        {
            const auto found=utauReference->byNote.find(out.notes[i].id);
            if(found==utauReference->byNote.end())return fail("Exact UTAU reference has no matching score identity");
            const auto* main=found->second.main();
            if(found->second.phonemes.size()>1&&found->second.phonemes[1].oto)utauVc[i]=found->second.phonemes[1].oto;
            const bool requestedVowel=out.notes[i].currentConsonant.isEmpty();
            const auto requestedNucleus=out.notes[i].currentVowel;
            double distance=std::numeric_limits<double>::infinity();
            if(main&&main->oto)for(std::size_t ei=0;ei<out.facts.size();++ei)
            {
                const auto& e=out.catalogue.entries[ei];const auto& f=out.facts[ei];const auto& o=*main->oto;
                if(!f.pronunciationKnown||e.row.nativeTransition||e.row.pronunciationKind!=PronunciationKind::normal||!matchesUtauAudio(e,o))continue;
                if(requestedVowel&&(f.vowel!=requestedNucleus||!f.consonant.isEmpty()
                    ||e.row.regionStartSeconds<e.row.alignmentSeconds-1.e-8))continue;
                const auto p=o.sourcePms()/1000.;const auto end=o.sourceSegmentEndMs();
                // OTO V/VV prefixes use 5%/40% source offsets and rounded
                // boundaries; native rows preserve the complete raw phoneme.
                // Match the SAME physical nucleus, not incompatible cut lengths.
                // The same source nucleus is proved by containment in its
                // exact raw V interval. An OTO P may have a different deliberate
                // offset inside that V; no arbitrary 5% distance gate applies.
                if(e.row.alignmentSeconds>p+.0015||p>e.row.regionEndSeconds+.0015)continue;
                const auto delta=std::abs(e.row.alignmentSeconds-p)+(f.kind.isEmpty()?0.:1.e-7);
                if(delta<distance){distance=delta;utauMain[i]=ei;}
            }
            const auto witness=out.notes[i].id+" | UTAU="+(main?String::fromUTF8(main->alias.c_str()):String("missing"))
                +" | native="+(utauMain[i]?out.catalogue.entries[*utauMain[i]].regionId:String("parity-blocked/no-safe-native-row"));
            out.utauSelectionWitnesses.add(witness);
            if(utauMain[i]&&!options.recoveryNoteIds.count(out.notes[i].id))
            {out.notes[i].currentConsonant=out.facts[*utauMain[i]].consonant;out.notes[i].currentVowel=out.facts[*utauMain[i]].vowel;}
        }
        out.warnings.add("Independent selection uses the original UTAU OTO/DLL bucket and linear tick ranking; no continuity or native-fit reselection. Native proof failures stay explicitly uncovered.");
    }
    const auto utauBridgeAllowed=[&](std::size_t leftNote,std::size_t entry)
    {
        if(!utauReference)return true;
        if(options.recoveryNoteIds.count(out.notes[leftNote].id)
            ||(leftNote+1<out.notes.size()&&options.recoveryNoteIds.count(out.notes[leftNote+1].id)))return true;
        if(leftNote>=utauVc.size()||!utauVc[leftNote])return false;
        const auto& e=out.catalogue.entries[entry];const auto& o=*utauVc[leftNote];
        if(!matchesUtauAudio(e,o)||!e.row.nativeTransition)return false;
        return std::abs(e.row.nativeTransition->boundarySourceSeconds-o.sourcePms()/1000.)<=.0015;
    };
    const auto add=[&](std::size_t start,const std::vector<std::size_t>& indices,A::Kind kind,bool chain,bool sameVowelBridgeFallback=false)->bool
    {
        for(std::size_t k=0;k<indices.size();++k)
        {
            if(start+k>=out.notes.size()||indices[k]>=out.catalogue.entries.size())return true;
            const auto fixed=std::find_if(options.fixedSources.begin(),options.fixedSources.end(),
                [&](const auto& source){return source.noteId==out.notes[start+k].id;});
            if(fixed==options.fixedSources.end())continue;
            const auto& entry=out.catalogue.entries[indices[k]];
            if(entry.audio!=fixed->audio||entry.audioId!=fixed->audioId||entry.regionId!=fixed->regionId
                ||(!fixed->alias.isEmpty()&&entry.alias!=fixed->alias))return true;
        }
        const bool nativeRecovery=options.recoveryNoteIds.count(out.notes[start].id)>0;
        if(utauReference&&!nativeRecovery&&(indices.size()!=1||start>=utauMain.size()||!utauMain[start]||rowKey(out.catalogue.entries[indices.front()])!=rowKey(out.catalogue.entries[*utauMain[start]])))return true;
        if(options.restrictToVerifiedSourceFiles&&std::any_of(indices.begin(),indices.end(),[&](auto ei){return !out.facts[ei].verifiedSourceFileMatched;}))return true;
        ++profCalls;const auto profT0=juce::Time::getMillisecondCounterHiRes();
        struct ProfGuard{double& acc;const double started;~ProfGuard(){acc+=juce::Time::getMillisecondCounterHiRes()-started;}};
        const ProfGuard profGuard{profAddMs,profT0};
        A::Candidate c;c.firstNote=start;c.noteCount=indices.size();c.entryIndices=indices;c.kind=kind;
        const auto& first=out.facts[indices.front()];const auto& last=out.facts[indices.back()];
        if(options.completeSyllableCvvc&&out.notes[start].currentConsonant.isNotEmpty())
        {
            const auto& row=out.catalogue.entries[indices.front()].row;
            if(!first.sourceTruthKnown||first.consonant!=out.notes[start].currentConsonant
                ||sources.at(first.sourceIdentity).annotation.getProperty("derivedFrom",{}).toString().isNotEmpty()
                ||row.regionStartSeconds>=row.alignmentSeconds-1.e-6)return true;
            // Reachability is assessed below before Top-K. A complete CV is not
            // discarded merely because its own recording lacks a matching VC;
            // independent signed VC donors may supply the same C phone sequence.
        }
        // Aliases that canonically name the same physical row are one decision
        // state, not extra Top-K slots. Keep the chosen REAL catalog alias below.
        String identity;for(const auto ei:indices)identity+=rowKey(out.catalogue.entries[ei])+"\n";
        c.id=out.notes[start].id+"|c_"+juce::SHA256(identity.toRawUTF8(),identity.getNumBytesAsUTF8()).toHexString();
        if(!candidateIds.insert(c.id).second)return true;
        if(chain&&nativeAutomaticQualityActive(requestedQuality))++out.quality.chainEnumerated;
        c.sourceIdentity=first.sourceIdentity;c.sourceContextKnown=first.pronunciationKnown;c.leadingConsonant=first.consonant;
        c.nucleusVowel=first.vowel;c.trailingVowel=last.vowel;c.chainVerified=chain;
        c.previousVowel=(kind==A::Kind::VCV||kind==A::Kind::VV)?first.previousVowel:String{};
        c.contextVerified=first.sourceTruthKnown;
        const bool pureVIntent=out.notes[start].extend||out.notes[start].breakAfter;
        c.requiresIncomingBridge=c.acceptsIncomingBridge=(first.kind=="vowelBody"||sameVowelBridgeFallback)&&!pureVIntent;
        if(options.completeSyllableCvvc)
        {
            const auto& row=out.catalogue.entries[indices.front()].row;
            const auto& source=sources.at(first.sourceIdentity);
            c.requiresIncomingBridge=false; // phrase starts/true continuity need no VC
            c.acceptsIncomingBridge=!pureVIntent&&first.sourceTruthKnown&&first.consonant.isNotEmpty()
                &&source.annotation.getProperty("derivedFrom",{}).toString().isEmpty()
                &&row.pronunciationKind==PronunciationKind::normal&&!row.nativeTransition&&!row.nativeUnpitched
                &&row.regionStartSeconds<row.alignmentSeconds-1.e-6;
        }
        if(sameVowelBridgeFallback){c.leadingConsonant=out.notes[start].currentConsonant;c.sameVowelBridgeFallback=true;}
        if(pureVIntent){c.leadingConsonant.clear();c.kind=A::Kind::CV;}
        std::vector<NativeScoreMaterialSource> nodes;
        for(std::size_t j=0;j<indices.size();++j)
        {
            const auto at=indices[j];const auto& e=out.catalogue.entries[at];const auto& f=out.facts[at];
            const auto& n=out.notes[start+j];c.perNote.push_back(f.metrics);
            if(n.breakAfter)c.perNote.back().riskFlags.push_back("release_evidence_unknown");
            nodes.push_back(sourceNode(at,start+j));
        }
        std::vector<NativeScoreMaterialGroup> clocks;String why;
        if(!planNativeScoreMaterialClocks(nodes,clocks,why)
            ||(chain&&(clocks.size()!=1||clocks.front().members.size()!=nodes.size())))
        {for(std::size_t j=0;j<indices.size();++j)queryWork[start+j].firstRejection.try_emplace(rowKey(out.catalogue.entries[indices[j]]),QueryRejection::capability);
            if(chain&&nativeAutomaticQualityActive(requestedQuality))
            {++out.quality.chainRejectedByContinuity;if(out.chainDiagnostics.size()<options.policy.maxDiagnostics)out.chainDiagnostics.push_back({c.id,"continuity: "+why,start,indices.size(),0,0,0});}
            out.warnings.addIfNotAlreadyThere("Rejected source clock: "+(why.isEmpty()?String("Catalog chain did not retain one shared partial-cut clock"):why));return true;}
        // Read elastic V budgets back from the SAME approved clock. Protected
        // C/fixed material must not masquerade as stretchable vowel duration.
        bool rejectedStretch=false,rejectedArticulation=false;double chainSourceElastic=0,chainTargetElastic=0,chainMaximumRatio=0;
        std::vector<NativeArticulationBudget> memberArticulation;
        for(std::size_t j=0;j<nodes.size();++j)
        {
            const auto group=std::find_if(clocks.begin(),clocks.end(),[&](const auto& g){return std::find(g.members.begin(),g.members.end(),j)!=g.members.end();});
            if(group==clocks.end())return false;
            const auto& node=nodes[j];const auto timing=pronunciationTimingFor(node.row);
            const auto scoreSourceFrom=nativeSourceTimeAt(group->clock,node.scoreStart),scoreSourceTo=nativeSourceTimeAt(group->clock,node.scoreStart+node.scoreDuration);
            const auto budget=nativeScoreElasticBudget(node,*group,nativeAutomaticQualityActive(requestedQuality));
            const auto sourceElastic=budget.sourceSeconds,targetElastic=budget.targetSeconds;
            chainSourceElastic+=sourceElastic;chainTargetElastic+=targetElastic;
            if(const auto ratio=nativeElasticStretchRatio(budget))chainMaximumRatio=std::max(chainMaximumRatio,*ratio);
            c.perNote[j].sourceElasticSeconds=sourceElastic;c.perNote[j].targetElasticSeconds=targetElastic;
            const auto articulation=nativeScoreArticulationBudget(node,*group,pcmFor(node.audio));
            c.perNote[j].articulation=articulation;memberArticulation.push_back(articulation);
            if(articulation.known)
            {
                c.perNote[j].riskFlags.push_back("target_v_seconds="+String(articulation.targetVSeconds,6));
                c.perNote[j].riskFlags.push_back("target_v_contiguous_seconds="+String(articulation.longestTargetVSeconds,6));
                if(articulation.shortfallSeconds>1.e-9)c.perNote[j].riskFlags.push_back("articulation_shortfall_seconds="+String(articulation.shortfallSeconds,6));
            }
            if(chain&&nativeAutomaticQualityActive(requestedQuality)&&!articulation.usable())rejectedArticulation=true;
            if(options.useAudibleMaterialQualification)
                if(const auto pcm=audibleProfiles.find(pathKey(node.audio));pcm!=audibleProfiles.end())
                {
                    // Measure only the source part consumed by THIS actual
                    // protected/elastic clock. Do not change that clock to make
                    // a preferred sample fit or count quiet audio as long V.
                    auto sustain=node.sustainEvidence;
                    if(nativeAutomaticQualityActive(requestedQuality)&&sustain&&!nativeSustainClockIsCanonical(node.row,*sustain,group->clock,0))sustain.reset();
                    double active=0;bool measured=false,complete=true;
                    for(const auto& segment:nativeSustainSegmentsFor(node.row,sustain))if(segment.role==NativeSegmentRole::vowel&&segment.stretchable)
                    {
                        const auto a=std::max(timing.sourceStartSeconds+segment.sourceStartSeconds,scoreSourceFrom);
                        const auto b=std::min(timing.sourceStartSeconds+segment.sourceEndSeconds,scoreSourceTo);
                        if(b<=a)continue;
                        const auto usable=nativeMaterialBodyEvidence(*pcm->second,a,b);
                        measured=true;complete&=usable.known;active+=usable.activeSeconds;
                    }
                    if(measured&&complete)c.perNote[j].usableSourceSeconds=std::min(sourceElastic,active);
                }
            if(nativeAutomaticQualityActive(requestedQuality))
            {
                c.perNote[j].targetElasticTailSeconds=budget.targetTailSeconds;c.perNote[j].targetElasticTailEstimated=budget.tailEstimated;String budgetError;
                if(!validateNativeElasticBudget(budget,requestedQuality,budgetError))
                {out.notes[start+j].unavailableReason="stretchLimit";++out.quality.stretchRejected;rejectedStretch=true;
                    queryWork[start+j].firstRejection.try_emplace(rowKey(out.catalogue.entries[indices[j]]),QueryRejection::stretch);
                    if(const auto ratio=nativeElasticStretchRatio(budget)){const auto [found,first]=out.closestRejectedStretchRatio.try_emplace(out.notes[start+j].id,*ratio);if(!first)found->second=std::min(found->second,*ratio);}}
            }
            const auto& facts=out.facts[indices[j]];const auto observed=measuredSources.find(pathKey(node.audio));
            A::MusicalCapabilityDomain musicalDomain;musicalDomain.vowelFrom=std::max(protectedPronunciationSourceEnd(timing),scoreSourceFrom);musicalDomain.vowelTo=std::min(timing.sourceEndSeconds,scoreSourceTo);
            if(node.sustainEvidence)
            {musicalDomain.kernelFrom=std::max(musicalDomain.vowelFrom,node.sustainEvidence->bodyBegin);musicalDomain.kernelTo=std::min(musicalDomain.vowelTo,node.sustainEvidence->bodyEnd);}
            if(out.notes[start+j].musicalIntent==A::MusicalSourceIntent::retainedHeld&&facts.verifiedSourceFileMatched&&observed!=measuredSources.end()&&observed->second.usable&&observed->second.reference)
            {
                std::vector<A::MusicalSourceNoteSpan> sourceNotes;
                const auto originalNotes=sources.at(facts.sourceIdentity).annotation.getProperty("notes",{});
                if(const auto* values=originalNotes.getArray())for(const auto& original:*values)
                {const double a=double(original.getProperty("start",{})),b=double(original.getProperty("end",{}));if(b>musicalDomain.vowelFrom&&a<musicalDomain.vowelTo)
                    sourceNotes.push_back({a,b,pitchToken(original.getProperty("token",{}).toString())});}
                c.perNote[j].musicalCapability=A::assessMusicalSourceCapability(*observed->second.reference,musicalDomain,sourceNotes,
                    [&](double source){return nativeTargetTimeAt(group->clock,source);},out.notes[start+j].musicalIntent,true,options.musicalCapabilityPolicy);
            }
            else if(out.notes[start+j].musicalIntent==A::MusicalSourceIntent::retainedHeld)
                c.perNote[j].musicalCapability.reason=A::MusicalCapabilityReason::unverifiedReference;
            if(sourceElastic>1.e-8&&targetElastic>sourceElastic*1.000001)c.perNote[j].riskFlags.push_back("elastic_v_stretch_ratio="+String(targetElastic/sourceElastic,3));
        }
        if(chain&&nativeAutomaticQualityActive(requestedQuality))
        {
            if(rejectedStretch)++out.quality.chainRejectedByStretch;
            else if(rejectedArticulation)++out.quality.chainRejectedByArticulation;
            else ++out.quality.chainEligible;
            if(out.chainDiagnostics.size()<options.policy.maxDiagnostics)out.chainDiagnostics.push_back({c.id,rejectedStretch?String("stretchLimit"):rejectedArticulation?String("articulationBudget: independent same-pronunciation candidates retained"):String("eligible"),start,indices.size(),chainSourceElastic,chainTargetElastic,chainMaximumRatio,memberArticulation});
            if(rejectedArticulation)for(std::size_t j=0;j<nodes.size();++j)
            {
                articulationFallbackNotes.insert(nodes[j].noteId);
                if(out.articulationDiagnostics.size()<options.policy.maxDiagnostics)
                    out.articulationDiagnostics.push_back({nodes[j].noteId,c.id,"shared chain declined; independent same-pronunciation CVVC candidates retained",memberArticulation[j],false,true,true});
            }
        }
        if(!rejectedStretch&&!rejectedArticulation)for(std::size_t j=0;j<indices.size();++j)
        {
            auto& observed=queryWork[start+j];const auto key=rowKey(out.catalogue.entries[indices[j]]);const auto& metric=c.perNote[j];
            if(metric.unsafe)observed.firstRejection.try_emplace(key,QueryRejection::quality);
            else if(!A::musicalSourceEligible(out.notes[start+j].musicalIntent,metric.musicalCapability))observed.firstRejection.try_emplace(key,QueryRejection::capability);
            else observed.admittedRows.insert(key);
        }
        if(rejectedStretch||rejectedArticulation)return true; // decline THIS chain, never remove the independent note candidates
        if(std::any_of(c.perNote.begin(),c.perNote.end(),[](const auto& m){return m.unsafe;}))return true;
        c.geometryVerified=true;c.leadSeconds=std::max(0.,out.notes[start].startSeconds-clocks.front().targetBegin);
        c.approvedMaxLead=start?out.notes[start-1].durationSeconds*.8:0;
        if(first.sourceTruthKnown&&start&&sameTime(out.notes[start-1].startSeconds+out.notes[start-1].durationSeconds,out.notes[start].startSeconds))
            c.previousToneMidi=referencePitch(sources.at(first.sourceIdentity).annotation,
                out.catalogue.entries[indices.front()].row.regionStartSeconds,out.catalogue.entries[indices.front()].row.alignmentSeconds);
        if(out.candidates.size()>=options.policy.maxCandidates)return false;
        out.candidates.push_back(std::move(c));return true;
    };
    struct BodyProof {bool valid=false;String vowel,origin,error;};
    std::map<std::size_t,BodyProof> bodyProofs;
    struct TargetProof {bool valid=false;String consonant,vowel;};
    std::map<std::pair<String,String>,TargetProof> targetProofs;
    const auto profLoopStart=juce::Time::getMillisecondCounterHiRes();
    for(std::size_t i=0;i<out.notes.size();++i)
    {
        if(stopped())return fail("Material candidate generation cancelled");
        const auto candidateBegin=out.candidates.size();
        const bool pureVIntent=out.notes[i].extend||out.notes[i].breakAfter;
        const auto& lookup=pureVIntent?byVowel:bySignature;
        const auto found=lookup.find(pureVIntent?out.notes[i].currentVowel:out.notes[i].label);
        std::map<String,std::size_t> singleRows;
        if(found!=lookup.end())for(const auto ei:found->second)
        {
            const auto key=rowKey(out.catalogue.entries[ei]);const auto at=singleRows.find(key);
            if(at==singleRows.end()||preferAlias(ei,at->second,i))singleRows[key]=ei;
        }
        if(utauReference&&utauMain[i]&&!A::isBarrier(out.notes[i]))
        {
            const auto ei=*utauMain[i];const auto& f=out.facts[ei];
            const auto kind=f.kind=="VV"?A::Kind::VV:f.kind=="VCV"?A::Kind::VCV:A::Kind::CV;
            if(!add(i,{ei},kind,false))return fail("Exact UTAU source candidate limit exceeded");
        }
        // Preserve the complete same-pronunciation set. Source-proof reuse below
        // removes the expensive work without discarding potentially reachable CVs.
        for(const auto& [rowIdentity,ei]:singleRows)
        {
            juce::ignoreUnused(rowIdentity);const auto& f=out.facts[ei];
            const bool phraseStart=i==0||out.notes[i-1].breakAfter||A::isBarrier(out.notes[i-1])||!sameTime(out.notes[i-1].startSeconds+out.notes[i-1].durationSeconds,out.notes[i].startSeconds);
            const auto kind=pureVIntent?A::Kind::CV:f.kind=="VCV"?A::Kind::VCV:f.kind=="VV"?A::Kind::VV
                :(f.kind.isEmpty()&&f.startsAfterBarrier&&phraseStart)?A::Kind::Start:A::Kind::CV;
            if(!add(i,{ei},kind,false))return fail("Candidate limit exceeded; reduce the selected score range");
        }
        juce::StringArray labels;
        for(std::size_t j=i;j<out.notes.size()&&j<i+options.maximumChainNotes;++j)
        {
            if(j>i&&(targets[j].parent!=targets[i].parent||out.notes[j-1].breakAfter
                ||!sameTime(out.notes[j-1].startSeconds+out.notes[j-1].durationSeconds,out.notes[j].startSeconds)))break;
            if(A::isBarrier(out.notes[j])||out.notes[j].extend||out.notes[j].breakAfter||out.notes[j].label.isEmpty())break;
            labels.add(matchToken(out.notes[j].label));
        }
        if(labels.size()>=2)
        {
            // Only the groups that actually contain this opening syllable can
            // produce a chain for this note.
            const auto chainGroups=groupsByToken.find(labels[0]);
            if(chainGroups!=groupsByToken.end())
            for(const auto& groupKey:chainGroups->second)
            {
                const auto groupAt=baseGroups.find(groupKey);
                if(groupAt==baseGroups.end())continue;
                auto& group=groupAt->second;
                std::vector<Catalog::Sequence> chains;
            // Temporary aliases are exact canonical hashes. Row/source facts are
            // untouched, so the existing matcher still proves real continuity.
            if(!Catalog::matchSequences(group.views,labels,chains,error,cancel))return false;
            std::set<String> seen;
            for(const auto& chain:chains)
            {
                std::vector<std::size_t> indices;String identity;
                for(std::size_t j=0;j<chain.members.size();++j)
                {
                    const auto& e=chain.members[j];const auto at=group.originals.find({rowKey(e),e.alias});
                    if(at==group.originals.end()||at->second.empty())return fail("Lost canonical chain source identity");
                    auto chosen=at->second.front();for(const auto ei:at->second)if(preferAlias(ei,chosen,i+j))chosen=ei;
                    indices.push_back(chosen);identity+=rowKey(out.catalogue.entries[chosen])+"\n";
                }
                bool barriersClear=true;for(std::size_t j=1;j<indices.size();++j)barriersClear&=sourceAllowsChain(indices[j-1],indices[j]);
                if(!seen.insert(identity).second)continue;
                if(!barriersClear)
                {if(nativeAutomaticQualityActive(requestedQuality)){++out.quality.chainEnumerated;++out.quality.chainRejectedByContinuity;}continue;}
                if(!add(i,indices,A::Kind::Chain,true))return fail("Candidate limit exceeded; reduce the selected score range");
            }
            }
        }
        // A long CV must not be delivered by hard-stretching a very short taken of
        // the SAME syllable when a properly fitting vowel body exists. This is the
        // UTAU-like preference: pick the sample that is close in pitch AND length;
        // stretching short material is only the last resort, not the first choice.
        bool exactWithinPreferred=false;
        for(std::size_t at=candidateBegin;at<out.candidates.size();++at)
        {const auto& c=out.candidates[at];bool eligible=true;for(const auto& m:c.perNote)eligible&=!m.unsafe&&A::qualityEligible(m,options.policy)&&A::musicalSourceEligible(out.notes[i].musicalIntent,m.musicalCapability);
         if(eligible&&!c.perNote.empty())
         {const auto ratio=nativeElasticStretchRatio(A::elasticBudget(c.perNote.front()));
          if(!ratio||!std::isfinite(*ratio)||*ratio<=options.policy.maximumElasticStretchRatio+1.e-9)exactWithinPreferred=true;}}
        if(!options.completeSyllableCvvc&&!pureVIntent&&!exactWithinPreferred&&out.notes[i].currentConsonant.isNotEmpty()
            &&i>0&&!out.notes[i-1].breakAfter&&!A::isBarrier(out.notes[i-1])&&sameTime(out.notes[i-1].startSeconds+out.notes[i-1].durationSeconds,out.notes[i].startSeconds))
        {
            const auto bodies=byVowel.find(out.notes[i].currentVowel);std::set<String> seenBodies;
            if(bodies!=byVowel.end())for(const auto ei:bodies->second)
            {
                const auto& f=out.facts[ei];const auto& entry=out.catalogue.entries[ei];if(!f.sourceTruthKnown||!seenBodies.insert(rowKey(entry)).second)continue;
                const auto& source=sources.at(f.sourceIdentity);
                // Immutable source proof is independent of score position. Reuse
                // the session's already verified signature/inventory and memoize
                // each row, rather than copy/encode the entire source per note.
                const auto [body,firstBody]=bodyProofs.try_emplace(ei);
                if(firstBody)
                {
                    auto& proof=body->second;
                    if(source.validation)
                        proof.valid=source.validation->validateBridgeVowelBodySource(entry.audioId,entry.regionId,proof.vowel,proof.origin,proof.error);
                    else
                    {
                        OttoMaterialIO::Audio raw{entry.audioId,source.relativePath,*source.rows};raw.sourceAnnotation=source.annotation;
                        proof.valid=NativeContextMaterialViews::validateBridgeVowelBodySource(raw,entry.regionId,source.provenance,proof.vowel,proof.origin,proof.error);
                    }
                }
                if(!body->second.valid)continue;
                const auto [target,firstTarget]=targetProofs.try_emplace(std::make_pair(pathKey(entry.manifest),targets[i].note->label));
                if(firstTarget){String why;auto& p=target->second;p.valid=NativeContextMaterialViews::declaredScorePhones(source.provenance,targets[i].note->label,p.consonant,p.vowel,why);}
                if(!target->second.valid||body->second.vowel!=target->second.vowel
                    ||target->second.vowel!=out.notes[i].currentVowel||target->second.consonant!=out.notes[i].currentConsonant)continue;
                if(!add(i,{ei},A::Kind::CV,false,true))return fail("Candidate limit exceeded during proved same-V bridge fallback");
            }
        }
        // Bound the PAIRWISE bridge graph before constructing it. This is an
        // explicitly reported local-cost approximation, NOT a global guarantee.
        // Retain each chain length and bridge-required mode independently.
        const auto limit=indexOptions.policy.topKPerPositionAndKind;
        const auto perNoteLimit=indexOptions.policy.reachabilityLaneCapacity
            ?indexOptions.policy.reachabilityLaneCapacity:limit;
        if(limit&&out.candidates.size()-candidateBegin>indexOptions.policy.exactCandidateThreshold/out.notes.size()+perNoteLimit)
        {
            const auto localCost=[&](const A::Candidate& c)
            {A::RecommendationCost rank;for(std::size_t j=0;j<c.noteCount;++j)rank+=A::metricRecommendation(c.perNote[j],out.notes[i+j].midi,out.notes[i+j].durationSeconds,options.policy);return rank;};
            std::map<String,int> incomingClass;
            if(nativeAutomaticQualityActive(requestedQuality))
            {
                std::vector<const A::Candidate*> lefts;
                for(std::size_t at=0;at<candidateBegin;++at)if(out.candidates[at].firstNote+out.candidates[at].noteCount==i)lefts.push_back(&out.candidates[at]);
                std::map<String,std::vector<std::size_t>> cvvcDonors;
                std::map<std::size_t,std::vector<NativeScoreMaterialGroup>> receiverClocks;
                std::optional<double> widestTail;bool anyTailEstimated=false;
                for(const auto* left:lefts)
                {
                    if(const auto value=left->perNote.back().targetElasticTailSeconds)
                        widestTail=widestTail?std::max(*widestTail,*value):*value;
                    else anyTailEstimated=true;
                }
                const auto representativeTail=widestTail.value_or(out.notes[i].durationSeconds*.5);
                std::map<std::tuple<std::size_t,std::size_t,double,bool>,std::pair<bool,bool>> clockFits;
                std::set<String> trailingVowels;
                for(const auto* left:lefts)if(out.facts[left->entryIndices.back()].sourceTruthKnown)trailingVowels.insert(left->trailingVowel);
                // The donor pool for one receiver consonant is the union over the
                // possible preceding vowels, not the full left x witness cross
                // product. Probing each donor once is what keeps this pass cheap
                // while still distinguishing reachable from blocked receivers.
                const auto donorsFor=[&](const String& consonant)->const std::vector<std::size_t>&
                {
                    const auto known=cvvcDonors.find(consonant);
                    if(known!=cvvcDonors.end())return known->second;
                    std::set<std::size_t> seen;std::vector<std::size_t> list;
                    for(const auto& vowel:trailingVowels)
                    {
                        const auto witnesses=bridgeEntries.find({vowel,consonant});
                        if(witnesses==bridgeEntries.end())continue;
                        for(const auto ei:witnesses->second)if(seen.insert(ei).second)list.push_back(ei);
                    }
                    return cvvcDonors.emplace(consonant,std::move(list)).first->second;
                };
                std::vector<std::size_t> probeOrder;
                const auto probeLaneCapacity=indexOptions.policy.reachabilityLaneCapacity
                    ?indexOptions.policy.reachabilityLaneCapacity:indexOptions.policy.topKPerPositionAndKind;
                if(options.completeSyllableCvvc)
                {
                    // Reachability only changes the ordering of candidates that
                    // can still survive the Top-K below. Classifying every one
                    // cost ~50 s per lane; the lanes keep far fewer.
                    probeOrder.reserve(out.candidates.size()-candidateBegin);
                    for(std::size_t index=candidateBegin;index<out.candidates.size();++index)probeOrder.push_back(index);
                    const auto probeLimit=std::max<std::size_t>(probeLaneCapacity*6,48);
                    // Classification stays complete: limiting it to the cheapest
                    // rows measurably lost coverage (331 -> 322 of 332 notes), and
                    // the pruning lanes below already bound what survives.
                    juce::ignoreUnused(probeLimit);
                }
                const auto probeCount=options.completeSyllableCvvc?probeOrder.size():out.candidates.size()-candidateBegin;
                for(std::size_t probe=0;probe<probeCount;++probe)
                {
                    const auto at=options.completeSyllableCvvc?probeOrder[probe]:candidateBegin+probe;
                    const auto& c=out.candidates[at];const bool evaluateIncoming=c.requiresIncomingBridge||(options.completeSyllableCvvc&&c.acceptsIncomingBridge);
                    int reach=evaluateIncoming?2:0;bool onlyOverrun=evaluateIncoming;
                    if(evaluateIncoming&&i>0&&!out.notes[i-1].breakAfter&&sameTime(out.notes[i-1].startSeconds+out.notes[i-1].durationSeconds,out.notes[i].startSeconds))
                    {
                        const auto& receiver=out.catalogue.entries[c.entryIndices.front()];const auto right=sourceNode(c.entryIndices.front(),i);
                        if(options.completeSyllableCvvc)
                        {
                            auto& clocks=receiverClocks[c.entryIndices.front()];
                            if(clocks.empty())
                            {
                                String clockWhy;
                                if(!planNativeScoreMaterialClocks({right},clocks,clockWhy)||clocks.size()!=1)
                                {clocks.clear();clocks.emplace_back();}
                            }
                            if(clocks.front().clock.size()>=2)for(const auto ei:donorsFor(c.leadingConsonant))
                            {
                                const auto& pair=syllablePairFor(ei,c.entryIndices.front());
                                if(!pair.valid)continue;
                                // Classification must stay EXACT. A cheap bound here
                                // mis-rejected 9 of 332 notes (the planner maps C
                                // through the real clock, so the natural C is not an
                                // upper bound on its target length).
                                const auto& donor=out.catalogue.entries[ei];
                                juce::ignoreUnused(donor);
                                NativeScoreMaterialGroup clock;String clockWhy;
                                if(!planNativeIndependentCvvcOverlap(out.catalogue.entries[ei].row,right,clocks.front(),pair.map,
                                    out.notes[i-1].durationSeconds,clock,clockWhy,representativeTail,requestedQuality,anyTailEstimated))continue;
                                reach=0;onlyOverrun=clock.prefixBudgetOverrunSeconds>1.e-8;
                                if(!onlyOverrun)break;
                            }
                            if(reach!=0)for(const auto* left:lefts)
                            {
                                if(!out.facts[left->entryIndices.back()].sourceTruthKnown||!out.facts[c.entryIndices.front()].sourceTruthKnown)continue;
                                const auto li=left->entryIndices.back();const auto& previous=out.catalogue.entries[li];String continuousError;
                                if(previous.audio==receiver.audio&&previous.audioId==receiver.audioId
                                    &&sourceAllowsChain(li,c.entryIndices.front())&&Catalog::continuousRows(*out.facts[li].rows,previous.regionId,receiver.regionId,continuousError))
                                {reach=0;onlyOverrun=false;break;}
                            }
                            incomingClass.emplace(c.id,reach);out.candidates[at].incomingReachability=reach;
                            out.candidates[at].incomingOverrunRequired=reach==0&&onlyOverrun;
                            continue;
                        }
                        for(const auto* left:lefts)
                        {
                            if(!out.facts[left->entryIndices.back()].sourceTruthKnown||!out.facts[c.entryIndices.front()].sourceTruthKnown)continue;
                            const auto li=left->entryIndices.back();const auto& previous=out.catalogue.entries[li];String continuousError;
                            juce::ignoreUnused(previous,continuousError);
                            const auto witnesses=bridgeEntries.find({left->trailingVowel,c.leadingConsonant});if(witnesses==bridgeEntries.end())continue;
                            for(const auto ei:witnesses->second)
                            {
                                const auto& donor=out.catalogue.entries[ei];
                                if(donor.audio==receiver.audio&&sameTime(donor.row.regionEndSeconds,receiver.row.regionStartSeconds))continue;
                                reach=std::min(reach,1);const auto& tail=left->perNote.back().targetElasticTailSeconds;
                                const bool estimated=left->perNote.back().targetElasticTailEstimated;
                                const auto key=std::make_tuple(ei,c.entryIndices.front(),tail.value_or(-1.),estimated);const auto [fit,first]=clockFits.try_emplace(key);
                                if(first)
                                {
                                    NativeScoreMaterialGroup clock;String why;
                                    fit->second.first=planNativeAutomaticBridgeClock(donor.row,out.notes[i].startSeconds,out.notes[i].durationSeconds,
                                        out.notes[i-1].durationSeconds,right.consonantVelocity,right.consonantVelocityKnown,clock,why,tail,requestedQuality,estimated);
                                    fit->second.second=clock.prefixBudgetOverrunSeconds>1.e-8;
                                }
                                if(fit->second.first){reach=0;if(!fit->second.second){onlyOverrun=false;break;}}
                            }
                            if(reach==0&&!onlyOverrun)break;
                        }
                    }
                    incomingClass.emplace(c.id,reach);out.candidates[at].incomingReachability=reach;out.candidates[at].incomingOverrunRequired=reach==0&&onlyOverrun;
                }
            }
            std::stable_sort(out.candidates.begin()+static_cast<std::ptrdiff_t>(candidateBegin),out.candidates.end(),[&](const auto& a,const auto& b)
            {const auto eligible=[&](const auto& c){for(std::size_t j=0;j<c.noteCount;++j)if(!A::qualityEligible(c.perNote[j],options.policy)||!A::musicalSourceEligible(out.notes[c.firstNote+j].musicalIntent,c.perNote[j].musicalCapability))return false;return true;};
             const bool ax=eligible(a),by=eligible(b);if(ax!=by)return ax;
              if(nativeAutomaticQualityActive(requestedQuality))
              {const auto classOf=[&](const A::Candidate& c){const auto found=incomingClass.find(c.id);return found==incomingClass.end()?2:found->second;};
               if(classOf(a)!=classOf(b))return classOf(a)<classOf(b);}
             
              const auto x=localCost(a),y=localCost(b);if(x.articulationShortfall!=y.articulationShortfall)return x.articulationShortfall<y.articulationShortfall;
               if(x.materialSupport!=y.materialSupport)return x.materialSupport<y.materialSupport;
               if(nativeAutomaticQualityActive(requestedQuality)&&x.fit!=y.fit)return x.fit<y.fit;
              if(nativeAutomaticQualityActive(requestedQuality)&&a.incomingOverrunRequired!=b.incomingOverrunRequired&&(x.clarity+x.duration)==(y.clarity+y.duration))return !a.incomingOverrunRequired;
              if(options.policy.clarityDurationFirst&&!A::recommendationEqual(x,y,options.policy.qualityEpoch.isNotEmpty()))return A::recommendationLess(x,y,options.policy.qualityEpoch.isNotEmpty());
             return x.total()==y.total()?a.id<b.id:x.total()<y.total();});
            const auto laneCapacity=indexOptions.policy.reachabilityLaneCapacity
                ?indexOptions.policy.reachabilityLaneCapacity:limit;
            std::map<std::tuple<int,std::size_t,bool,int>,std::size_t> counts;std::vector<A::Candidate> retained;
            for(std::size_t c=candidateBegin;c<out.candidates.size();++c)
            {
                auto& value=out.candidates[c];
                // A reachability lane per class: an ordering pass that cannot
                // solve the real clock must never let bridge-blocked candidates
                // evict the ones the DP can actually route.
                const auto observed=incomingClass.find(value.id);
                const auto reach=observed==incomingClass.end()?0:observed->second;
                if(counts[{static_cast<int>(value.kind),value.noteCount,value.requiresIncomingBridge,reach}]++<laneCapacity)
                    retained.push_back(std::move(value));
                else preparationPruned=true;
            }
            out.candidates.resize(candidateBegin);out.candidates.insert(out.candidates.end(),std::make_move_iterator(retained.begin()),std::make_move_iterator(retained.end()));
        }
    }
    std::vector<std::vector<std::size_t>> ends(out.notes.size()+1),starts(out.notes.size());
    for(std::size_t i=0;i<out.candidates.size();++i){const auto& c=out.candidates[i];ends[c.firstNote+c.noteCount].push_back(i);starts[c.firstNote].push_back(i);}
    std::map<std::size_t,std::set<String>> bridgeRejections;
    String capabilityError;const bool bridgesSupported=nativeAutomaticMaterialBridgeSupported(track,capabilityError);
    if(!bridgesSupported)out.warnings.add(capabilityError);
    for(std::size_t i=1;!options.skipDecisionGraph&&i<out.notes.size();++i)
    {
        if(out.notes[i-1].breakAfter||!sameTime(out.notes[i-1].startSeconds+out.notes[i-1].durationSeconds,out.notes[i].startSeconds))continue;
        for(const auto ri:starts[i])for(const auto li:ends[i])
        {
            if(stopped())return fail("Material edge preparation cancelled");
            auto& right=out.candidates[ri];const auto& left=out.candidates[li];
            const auto& re=out.catalogue.entries[right.entryIndices.front()];const auto& le=out.catalogue.entries[left.entryIndices.back()];
            if(!right.sameVowelBridgeFallback&&!out.notes[i-1].extend&&!out.notes[i].extend&&targets[i-1].parent==targets[i].parent&&left.sourceIdentity==right.sourceIdentity
                &&sourceAllowsChain(left.entryIndices.back(),right.entryIndices.front())
                &&Catalog::continuousRows(*out.facts[right.entryIndices.front()].rows,le.regionId,re.regionId,capabilityError))
            {
                std::vector<NativeScoreMaterialSource> joined;
                for(std::size_t j=0;j<left.entryIndices.size();++j)joined.push_back(sourceNode(left.entryIndices[j],left.firstNote+j));
                for(std::size_t j=0;j<right.entryIndices.size();++j)joined.push_back(sourceNode(right.entryIndices[j],right.firstNote+j));
                std::vector<NativeScoreMaterialGroup> clocks;String why;
                bool jointUsable=planNativeScoreMaterialClocks(joined,clocks,why)&&clocks.size()==1&&clocks.front().members.size()==joined.size();
                if(jointUsable&&options.automaticContinuity&&nativeAutomaticQualityActive(requestedQuality))
                    for(const auto& member:joined)
                    {
                        const auto budget=nativeScoreArticulationBudget(member,clocks.front(),pcmFor(member.audio));
                        if(!budget.usable())
                        {
                            jointUsable=false;why="articulationBudget: member "+member.noteId+" targetV="+String(budget.targetVSeconds,6)
                                +" contiguousV="+String(budget.longestTargetVSeconds,6)+" shortfall="+String(budget.shortfallSeconds,6)+"; independent CVVC retained";
                            articulationFallbackNotes.insert(member.noteId);
                            if(out.articulationDiagnostics.size()<options.policy.maxDiagnostics)
                                out.articulationDiagnostics.push_back({member.noteId,left.id+" -> "+right.id,"continuous joint declined; independent same-pronunciation CVVC retained",budget,false,true,true});
                        }
                    }
                if(jointUsable)right.continuousPredecessorIds.push_back(left.id);
                else out.warnings.addIfNotAlreadyThere("Unreachable partial-cut joint clock ["+out.notes[i-1].id+" -> "+out.notes[i].id+"]: "+why);
            }
            if(!bridgesSupported||!right.acceptsIncomingBridge||!left.sourceContextKnown||left.trailingVowel.isEmpty())continue;
            if(!out.facts[left.entryIndices.back()].sourceTruthKnown||!out.facts[right.entryIndices.front()].sourceTruthKnown)
            {bridgeRejections[i].insert("exact endpoint source-phone witnesses are unavailable (alias spelling is not signed bridge context)");continue;}
            const auto availableBridges=bridgeEntries.find({left.trailingVowel,right.leadingConsonant});
            if(availableBridges==bridgeEntries.end())
            {bridgeRejections[i].insert("missing signed full-C VC for "+left.trailingVowel+"_"+right.leadingConsonant);continue;}
            std::optional<A::BridgeCandidate> bestBridge;double bestBridgeCost=std::numeric_limits<double>::infinity();
            for(const auto ei:availableBridges->second)
            {
                if(!utauBridgeAllowed(i-1,ei))continue;
                const auto& f=out.facts[ei];
                const auto& e=out.catalogue.entries[ei];const auto& row=e.row;
                if(row.pronunciationKind!=PronunciationKind::transition||!row.nativeTransition||row.nativeUnpitched
                    ||row.connectedNextRegionId.isNotEmpty())
                {bridgeRejections[i].insert("VC lacks independent typed pitched transition support");continue;}
                // Such a pair is physically continuous, not virtual assembly;
                // the existing native graph explicitly refuses to fake it.
                if(e.audio==re.audio&&sameTime(row.regionEndSeconds,re.row.regionStartSeconds))
                {bridgeRejections[i].insert("bridge/right source is physically continuous, not an independent virtual seam");continue;}
                const auto rightSource=sourceNode(right.entryIndices.front(),i);
                NativeScoreMaterialGroup bridgeClock;String clockError;bool clockReady=false;
                if(options.completeSyllableCvvc)
                {
                    const auto& pair=syllablePairFor(ei,right.entryIndices.front());
                    if(!pair.valid)continue;
                    std::vector<NativeScoreMaterialGroup> rightClocks;
                    if(planNativeScoreMaterialClocks({rightSource},rightClocks,clockError)&&rightClocks.size()==1)
                        clockReady=planNativeIndependentCvvcOverlap(row,rightSource,rightClocks.front(),pair.map,out.notes[i-1].durationSeconds,
                            bridgeClock,clockError,left.perNote.back().targetElasticTailSeconds.value_or(out.notes[i-1].durationSeconds*.5),
                            requestedQuality,left.perNote.back().targetElasticTailEstimated);
                }
                else clockReady=planNativeAutomaticBridgeClock(row,out.notes[i].startSeconds,out.notes[i].durationSeconds,out.notes[i-1].durationSeconds,
                    rightSource.consonantVelocity,rightSource.consonantVelocityKnown,bridgeClock,clockError,
                    left.perNote.back().targetElasticTailSeconds,requestedQuality,left.perNote.back().targetElasticTailEstimated);
                if(!clockReady)
                {
                    bridgeRejections[i].insert(clockError);
                    if(clockError.startsWith("prefixBudget"))
                    {++out.quality.prefixRejected;if(!left.perNote.back().targetElasticTailEstimated&&left.perNote.back().targetElasticTailSeconds&&*left.perNote.back().targetElasticTailSeconds<=0)++out.quality.prefixMeasuredZero;
                        out.notes[i].unavailableReason="prefixBudget";out.notes[i-1].unavailableReason="prefixBudget";}
                    continue;
                }
                if(options.useAudibleMaterialQualification&&!bridgeClock.zeroPrefix&&f.metrics.audibleBody.hardRejected)
                {bridgeRejections[i].insert("pcm_absent_consumed_VC_prefix");continue;}
                if(bridgeClock.prefixBudgetOverrunSeconds>1.e-8){++out.quality.prefixBudgetOverrun;out.quality.maximumPrefixBudgetOverrunSeconds=std::max(out.quality.maximumPrefixBudgetOverrunSeconds,bridgeClock.prefixBudgetOverrunSeconds);}
                if(bridgeClock.prefixBudgetEstimated)++out.quality.prefixEstimated;if(bridgeClock.zeroPrefix)++out.quality.prefixZero;if(bridgeClock.compressedC)++out.quality.prefixCompressedC;
                const double fixed=bridgeClock.targetEnd-nativeTargetTimeAt(bridgeClock.clock,row.nativeTransition->boundarySourceSeconds);
                const double available=out.notes[i-1].durationSeconds*.8;
                const auto bodySegments=SampleSettings::nativeSegmentsFor(re.row);
                if(!options.completeSyllableCvvc&&(!sameTime(re.row.regionStartSeconds,re.row.alignmentSeconds)||std::abs(re.row.fixedDurationSeconds)>1.e-8
                    ||re.row.nativeUnpitched||re.row.nativeTransition||bodySegments.empty()
                    ||std::any_of(bodySegments.begin(),bodySegments.end(),[](const auto& s){return s.role!=NativeSegmentRole::vowel;})))
                {bridgeRejections[i].insert("right source is not a proved P-start vowel-only body (duplicate/unknown C)");continue;}
                A::BridgeCandidate b;b.id=left.id+"->"+f.identity+"->"+right.id;b.firstNote=i;b.entryIndex=ei;
                b.completeSyllableCvvc=options.completeSyllableCvvc;
                b.sourceIdentity=f.sourceIdentity;b.previousVowel=f.previousVowel;b.currentConsonant=f.consonant;
                b.previousCandidateId=left.id;b.currentCandidateId=right.id;b.compatibleRightCandidateIds={right.id};
                b.metrics=f.metrics;b.metrics.durationSeconds=row.regionEndSeconds-row.nativeTransition->boundarySourceSeconds;b.contextVerified=true;b.geometryVerified=true;b.noDuplicateRelease=true;
                b.sourceBeginSeconds=bridgeClock.sourceBegin;b.sourceEndSeconds=bridgeClock.sourceEnd;b.fixedSeconds=fixed;b.approvedMaxLead=nativeAutomaticQualityActive(requestedQuality)?bridgeClock.prefixMaximumLead+requestedQuality.maximumPrefixLeadOverrunSeconds:available;
                b.prefixBudgetEstimated=bridgeClock.prefixBudgetEstimated;b.zeroPrefix=bridgeClock.zeroPrefix;b.compressedC=bridgeClock.compressedC;b.targetPrefixSeconds=bridgeClock.targetPrefixSeconds;
                b.prefixBudgetOverrunSeconds=bridgeClock.prefixBudgetOverrunSeconds;b.baseLeadCapSeconds=bridgeClock.prefixMaximumLead;b.naturalConsonantTargetSeconds=bridgeClock.naturalConsonantTargetSeconds;
                if(options.useAudibleMaterialQualification&&b.metrics.audibleBody.known&&!b.zeroPrefix)
                {b.metrics.usableSourceSeconds=b.metrics.audibleBody.activeSeconds;b.metrics.targetElasticSeconds=bridgeClock.targetPrefixSeconds;}
                if(b.zeroPrefix){b.metrics.audibleBody={};b.metrics.usableSourceSeconds.reset();}
                if(b.zeroPrefix)b.metrics.pitchSupport={};
                const double cost=A::metricCost(b.metrics,out.notes[i-1].midi,fixed,options.policy)
                    +(left.sourceIdentity==b.sourceIdentity?0:options.policy.sourceSwitchPenalty)
                    +(right.sourceIdentity==b.sourceIdentity?0:options.policy.sourceSwitchPenalty);
                const bool overrun=b.prefixBudgetOverrunSeconds>1.e-8,bestOverrun=bestBridge&&bestBridge->prefixBudgetOverrunSeconds>1.e-8;
                const auto rank=A::bridgeSelectionRank(b.metrics,right.perNote.front(),out.notes[i-1].midi,out.notes[i].midi,fixed,out.notes[i].durationSeconds,options.policy);
                const auto oldRank=bestBridge?A::bridgeSelectionRank(bestBridge->metrics,right.perNote.front(),out.notes[i-1].midi,out.notes[i].midi,bestBridge->fixedSeconds,out.notes[i].durationSeconds,options.policy):A::RecommendationCost{};
                if(!bestBridge||A::bridgeSelectionLess(rank,overrun,cost,b.id,oldRank,bestOverrun,bestBridgeCost,bestBridge->id,options.policy))
                {bestBridge=std::move(b);bestBridgeCost=cost;}
            }
            // All alternatives end at the same right-main state. A more costly
            // bridge cannot improve any future edge: this reduction is exact.
            if(bestBridge)
            {
                if(right.sourceIdentity==bestBridge->sourceIdentity)++bridgeBodySameRecording;
                else if(syllableBySource.count({bestBridge->sourceIdentity,matchToken(out.notes[i].label)}))++bridgeBodySyllableAvailable;
                if(out.bridges.size()>=options.policy.maxBridges)return fail("Bridge edge limit exceeded; reduce the selected score range");
                out.bridges.push_back(std::move(*bestBridge));
            }
        }
    }
    if(nativeAutomaticQualityActive(requestedQuality))
    {
        std::set<String> reachable,bounded;for(const auto& bridge:out.bridges){reachable.insert(bridge.currentCandidateId);if(bridge.prefixBudgetOverrunSeconds<=1.e-8)bounded.insert(bridge.currentCandidateId);}
        for(auto& candidate:out.candidates)if(candidate.requiresIncomingBridge)
        {candidate.incomingReachability=reachable.count(candidate.id)?0:(out.notes[candidate.firstNote].unavailableReason=="prefixBudget"?1:2);
            candidate.incomingOverrunRequired=reachable.count(candidate.id)&&!bounded.count(candidate.id);}
    }
    for(const auto& [position,reasons]:bridgeRejections)for(const auto& why:reasons)
        out.warnings.addIfNotAlreadyThere("Missing/unreachable VC ["+out.notes[position-1].id+" -> "+out.notes[position].id+"]: "+why);
    if(nativeAutomaticQualityActive(requestedQuality))
    {
        const auto known=out.quality.measured+out.quality.fullUV;
        out.warnings.add("Automatic quality policy="+requestedQuality.epoch+" preferredElasticStretchRatio="+String(requestedQuality.maximumElasticStretchRatio,3)
            +", absoluteCoverageCeiling="+String(requestedQuality.hardMaximumElasticStretchRatio,3)
            +"; exceeding the preferred band only ranks a source lower (UTAU-style resampler stretch), it never silences a normal note"
            +"; measured F0-support entries="+String(juce::int64(out.quality.measured))+", unknown="+String(juce::int64(out.quality.unknown))
            +", fullUV="+String(juce::int64(out.quality.fullUV))+", insufficient="+String(juce::int64(out.quality.insufficient))
            +", mean measured V-UV="+(known?String(out.quality.measuredUVSum/double(known),6):String("unknown"))
            +", maximum continuous V-UV seconds="+String(out.quality.maximumUnvoicedRunSeconds,6)
            +"; pitch support/stability is NOT phonetic clarity or measured HNR/noise quality");
        out.warnings.add("Shared-clock chain eligibility: chainEnumerated="+String(juce::int64(out.quality.chainEnumerated))+", chainEligible="+String(juce::int64(out.quality.chainEligible))
            +", chainRejectedByStretch="+String(juce::int64(out.quality.chainRejectedByStretch))+", chainRejectedByContinuity="+String(juce::int64(out.quality.chainRejectedByContinuity))
            +"; scope=unique Catalog-matched chain attempts; aggregate is diagnostic only, every actual shared-clock member still obeys the hard cap");
        out.warnings.add("Hard quality eligibility: stretchLimit candidate-notes rejected="+String(juce::int64(out.quality.stretchRejected))
            +", prefixBudget bridge-pairs rejected="+String(juce::int64(out.quality.prefixRejected))
            +", prefixBudgetEstimated="+String(juce::int64(out.quality.prefixEstimated))+", zeroPrefix="+String(juce::int64(out.quality.prefixZero))
            +", prefixBudgetCompressedC="+String(juce::int64(out.quality.prefixCompressedC))+", measuredTailZero="+String(juce::int64(out.quality.prefixMeasuredZero))
            +"; counts are examined bridge-pairs, no continuity/Top-K hardlimit rescue, no bare-CV fallback");
    }
    out.preparation.candidateAndBridgeMs=now()-candidateStart;
    const auto decisionStart=now();
    if(useSourcePitchCompatibility||options.restrictToVerifiedSourceFiles||!options.verifiedSourcePitch.empty())
    {
        for(const auto& [key,evidence]:measuredSources)if(evidence.usable)
        {
            juce::ignoreUnused(key);
            if(!reuse&&(!evidence.file.existsAsFile()||evidence.file.getSize()!=evidence.size||evidence.file.getLastModificationTime()!=evidence.modified))
                return fail("Source changed while deriving pitch-compatibility evidence; plan again");
        }
        const auto measured=std::count_if(out.facts.begin(),out.facts.end(),[](const auto& f){return f.metrics.sourcePitchCompatibility&&!f.metrics.unknownMeasuredPitch;});
        const auto unknown=std::count_if(out.facts.begin(),out.facts.end(),[](const auto& f){return f.metrics.sourcePitchCompatibility&&f.metrics.unknownMeasuredPitch;});
        if(useSourcePitchCompatibility)out.warnings.add("Source pitch compatibility: measured V entries="+String(static_cast<int>(measured))+", unknownMeasuredPitch entries="+String(static_cast<int>(unknown))
            +"; measured source-grid median/spread are cost facts, not sourceMidiCenter edits or acoustic quality scores");
        if(options.restrictToVerifiedSourceFiles)
        {
            std::set<String> files;for(std::size_t i=0;i<out.facts.size();++i)if(out.facts[i].verifiedSourceFileMatched)files.insert(pathKey(out.catalogue.entries[i].audio));
            out.warnings.add("Bounded verified-source-file pool: "+String(static_cast<int>(files.size()))
                +" physical files admitted; unmeasured files excluded by explicit policy (not classified as bad audio); full-file UV/C/VC domains are not rejected for missing voiced F0; optimality remains within the retained pool/candidates");
        }
    }
    std::size_t heldCompatible=0,heldUnknown=0,heldIncompatible=0;
    for(const auto& c:out.candidates)for(std::size_t j=0;j<c.perNote.size();++j)if(out.notes[c.firstNote+j].musicalIntent==A::MusicalSourceIntent::retainedHeld)
    {switch(c.perNote[j].musicalCapability.capability){case A::MusicalSourceCapability::compatible:++heldCompatible;break;case A::MusicalSourceCapability::incompatible:++heldIncompatible;break;case A::MusicalSourceCapability::unknown:++heldUnknown;break;}}
    if(heldCompatible||heldUnknown||heldIncompatible)out.warnings.add("Retained-held musical capability: compatible="+String(juce::int64(heldCompatible))+", unknown="+String(juce::int64(heldUnknown))+", known-incompatible review-only="+String(juce::int64(heldIncompatible))
        +"; unknown is not confirmed good, source expression/raw vibrato are not modified, this is not phonetic clarity");
    const auto finishQueryDiagnostics=[&]
    {
        // Observe existing gate results only. No result below is read back by
        // candidate generation, ranking, DP, resolve or Model publication.
        if(!options.skipDecisionGraph)for(const auto& c:out.candidates)if(c.requiresIncomingBridge&&c.incomingReachability>0)
        {
            auto& observed=queryWork[c.firstNote];const auto key=rowKey(out.catalogue.entries[c.entryIndices.front()]);
            observed.admittedRows.erase(key);observed.firstRejection.try_emplace(key,c.incomingReachability==1?QueryRejection::prefix:QueryRejection::capability);
        }
        if(!options.skipDecisionGraph)
        {
            std::map<String,const A::Candidate*> ids;for(const auto& c:out.candidates)ids.emplace(c.id,&c);
            for(const auto& diagnostic:out.plan.diagnostics)
            {
                if(diagnostic.bridge)continue;const auto found=ids.find(diagnostic.id);if(found==ids.end())continue;
                std::optional<QueryRejection> reason;
                if(diagnostic.reason=="stretchLimit")reason=QueryRejection::stretch;
                else if(diagnostic.reason.startsWith("Hard unsafe")||diagnostic.reason.startsWith("Real context fails known"))reason=QueryRejection::quality;
                else if(diagnostic.reason.startsWith("Known retained-held")||diagnostic.reason.startsWith("Real context lacks")||diagnostic.reason.startsWith("Candidate lacks approved"))reason=QueryRejection::capability;
                if(!reason)continue;const auto& candidate=*found->second;
                for(std::size_t j=0;j<candidate.noteCount;++j){auto& observed=queryWork[candidate.firstNote+j];const auto key=rowKey(out.catalogue.entries[candidate.entryIndices[j]]);
                    observed.admittedRows.erase(key);observed.firstRejection.try_emplace(key,*reason);}
            }
        }
        out.query={};out.noteQueries.clear();out.noteQueries.reserve(out.notes.size());bool anyUsable=false,anyUncovered=false;
        for(std::size_t i=0;i<out.notes.size();++i)
        {
            QueryDiagnostics diagnostic;diagnostic.prefixBudgetEvaluated=!options.skipDecisionGraph;std::size_t usable=0;const auto& observed=queryWork[i];
            diagnostic.exactPronunciationMatches=observed.exactEntries.size();
            for(const auto entry:observed.exactEntries)
            {
                const auto key=rowKey(out.catalogue.entries[entry]);
                if(!observed.rendererRows.count(key)){++diagnostic.rejectedByCapability;continue;}
                ++diagnostic.rendererEligible;if(observed.admittedRows.count(key)){++usable;continue;}
                const auto rejection=observed.firstRejection.find(key);const auto reason=rejection==observed.firstRejection.end()?QueryRejection::capability:rejection->second;
                switch(reason){case QueryRejection::quality:++diagnostic.rejectedByQuality;break;case QueryRejection::stretch:++diagnostic.rejectedByStretch;break;
                    case QueryRejection::prefix:++diagnostic.rejectedByPrefixBudget;break;case QueryRejection::capability:++diagnostic.rejectedByCapability;break;}
            }
            const bool uncovered=!options.skipDecisionGraph&&std::any_of(out.plan.uncovered.begin(),out.plan.uncovered.end(),[&](const auto& gap){return gap.noteIndex==i&&!gap.barrier;});
            diagnostic.queryStatus=diagnostic.exactPronunciationMatches==0?"noExactPronunciation":usable==0?"allCandidatesFiltered":uncovered?"noFeasiblePath":"ok";
            anyUsable|=usable>0;anyUncovered|=uncovered;
            out.query.exactPronunciationMatches+=diagnostic.exactPronunciationMatches;out.query.rendererEligible+=diagnostic.rendererEligible;
            out.query.rejectedByQuality+=diagnostic.rejectedByQuality;out.query.rejectedByStretch+=diagnostic.rejectedByStretch;
            out.query.rejectedByPrefixBudget+=diagnostic.rejectedByPrefixBudget;out.query.rejectedByCapability+=diagnostic.rejectedByCapability;
            out.noteQueries.push_back(std::move(diagnostic));
        }
        // Aggregate is a UNION of catalogue entry identities, not a sum over
        // repeated notes. An entry usable in any queried note is not reported
        // as globally filtered; otherwise its first observed reason is counted.
        struct AggregateQueryEntry{bool renderer=false,admitted=false;std::optional<QueryRejection> first;};
        std::map<std::size_t,AggregateQueryEntry> unique;
        for(const auto& observed:queryWork)for(const auto entry:observed.exactEntries)
        {
            auto& aggregate=unique[entry];const auto key=rowKey(out.catalogue.entries[entry]);
            const bool renderer=observed.rendererRows.count(key)!=0;aggregate.renderer|=renderer;aggregate.admitted|=renderer&&observed.admittedRows.count(key)!=0;
            if(!aggregate.first){const auto reason=observed.firstRejection.find(key);aggregate.first=!renderer?QueryRejection::capability:reason==observed.firstRejection.end()?QueryRejection::capability:reason->second;}
        }
        out.query={};out.query.exactPronunciationMatches=unique.size();
        for(const auto& [entry,aggregate]:unique)
        {
            juce::ignoreUnused(entry);out.query.rendererEligible+=aggregate.renderer?1:0;if(aggregate.admitted)continue;
            switch(*aggregate.first){case QueryRejection::quality:++out.query.rejectedByQuality;break;case QueryRejection::stretch:++out.query.rejectedByStretch;break;
                case QueryRejection::prefix:++out.query.rejectedByPrefixBudget;break;case QueryRejection::capability:++out.query.rejectedByCapability;break;}
        }
        out.query.prefixBudgetEvaluated=!options.skipDecisionGraph;
        out.query.queryStatus=out.query.exactPronunciationMatches==0?"noExactPronunciation":!anyUsable?"allCandidatesFiltered":anyUncovered?"noFeasiblePath":"ok";
    };
    const auto finishProfile=[&]{out.preparation.decisionMs=now()-decisionStart;out.preparation.totalMs=now()-preparationStart;};
    if(options.skipDecisionGraph){finishQueryDiagnostics();finishProfile();output=std::move(out);return true;}
    if(planTracePath.isNotEmpty())juce::File(planTracePath).appendText("bridge-body-diag sameRecording="+juce::String(static_cast<juce::int64>(bridgeBodySameRecording))
        +" syllableAvailableInBridgeRecording="+juce::String(static_cast<juce::int64>(bridgeBodySyllableAvailable))+"\n");
    if(planTracePath.isNotEmpty())juce::File(planTracePath).appendText("note-loop ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-profLoopStart,1)+"\n");
    if(planTracePath.isNotEmpty())juce::File(planTracePath).appendText("add-profiler calls="+juce::String(static_cast<juce::int64>(profCalls))
        +" add_ms="+juce::String(profAddMs,1)+"\n");
    planTrace("notes-and-candidates-built");
    // Japanese vowel devocalisation is a SCORE fact, evaluated once per phrase:
    // です/ます/すき sing a reduced high vowel, and selection must prefer source
    // material whose measured vowel voicing matches (a real devoiced recording).
    for(std::size_t i=0;i<out.notes.size();++i)
    {
        auto& note=out.notes[i];
        const auto joined=[&](std::size_t a,std::size_t b)
        {return !out.notes[a].barrier&&!out.notes[b].barrier
            &&std::abs(out.notes[a].startSeconds+out.notes[a].durationSeconds-out.notes[b].startSeconds)<.06;};
        const bool hasPrev=i>0&&joined(i-1,i);
        const bool hasNext=i+1<out.notes.size()&&joined(i,i+1);
        const auto context=nativeJapaneseDevoicing(note.label,
            hasPrev?out.notes[i-1].label:juce::String{},hasPrev,
            hasNext?out.notes[i+1].label:juce::String{},hasNext);
        note.devoicingStrength=context.strength==JapaneseDevoicingStrength::strong?2
            :context.strength==JapaneseDevoicingStrength::weak?1:0;
    }
    out.decisionPolicy=indexOptions.policy;
    out.plan=A::plan(out.notes,out.candidates,out.bridges,out.catalogue.entries.size(),out.decisionPolicy,cancel);planTrace("dp-planned");
    if(out.plan.malformed||out.plan.tooComplex||out.plan.cancelled)return fail(out.plan.error);
    // Selected receipts use the complete final owner grouping, not each single's
    // provisional isolated clock. Keep these before bounded rejected-candidate
    // diagnostics so every selected note can be disclosed by the producer.
    if(nativeAutomaticQualityActive(requestedQuality))
    {
        std::vector<NativeScoreMaterialSource> selectedNodes;
        std::vector<std::pair<std::size_t,std::size_t>> selectedMetrics;
        for(const auto& step:out.plan.steps)
        {
            const auto& c=out.candidates[step.candidateIndex];
            for(std::size_t j=0;j<c.entryIndices.size();++j)
            {selectedNodes.push_back(sourceNode(c.entryIndices[j],step.start+j));selectedMetrics.emplace_back(step.candidateIndex,j);}
        }
        std::vector<NativeScoreMaterialGroup> selectedClocks;String selectedError;
        if(planNativeScoreMaterialClocks(selectedNodes,selectedClocks,selectedError))
        {
            std::vector<Prepared::ArticulationDiagnostic> selectedDiagnostics;
            for(const auto& group:selectedClocks)for(const auto member:group.members)
            {
                const auto& node=selectedNodes[member];const auto [ci,j]=selectedMetrics[member];auto& c=out.candidates[ci];
                const auto budget=nativeScoreArticulationBudget(node,group,pcmFor(node.audio));c.perNote[j].articulation=budget;
                auto& flags=c.perNote[j].riskFlags;
                std::erase_if(flags,[](const auto& flag){return flag.startsWith("target_v_seconds=")||flag.startsWith("target_v_contiguous_seconds=")||flag.startsWith("articulation_shortfall_seconds=");});
                flags.push_back("target_v_seconds="+String(budget.targetVSeconds,6));
                flags.push_back("target_v_contiguous_seconds="+String(budget.longestTargetVSeconds,6));
                if(budget.shortfallSeconds>1.e-9)flags.push_back("articulation_shortfall_seconds="+String(budget.shortfallSeconds,6));
                String fallback;
                if(articulationFallbackNotes.count(node.noteId)&&group.members.size()==1)
                {fallback="declined shared chain; selected independent same-pronunciation material";++out.quality.disclosedIndependentFallbacks;}
                if(!budget.usable())
                {++out.quality.selectedArticulationShortfall;fallback+=(fallback.isEmpty()?String{}:String("; "))+"no retained alternative with the policy contiguous V/support budget; source preserved, no C/V cut";}
                if(fallback.isNotEmpty())c.perNote[j].riskFlags.push_back("disclosed_fallback="+fallback);
                if(selectedDiagnostics.size()<options.policy.maxDiagnostics)
                    selectedDiagnostics.push_back({node.noteId,c.id,fallback,budget,true,group.members.size()>1,false});
            }
            for(auto& diagnostic:out.articulationDiagnostics)
                if(selectedDiagnostics.size()<options.policy.maxDiagnostics)selectedDiagnostics.push_back(std::move(diagnostic));
            out.articulationDiagnostics=std::move(selectedDiagnostics);
        }
        else out.warnings.add("Selected articulation-clock receipt unavailable: "+selectedError);
    }
    if(nativeAutomaticQualityActive(requestedQuality))
    {
        std::size_t stretch=0,prefix=0,other=0,known=0,estimated=0,zero=0,compressed=0,capViolations=0,overruns=0,ratioCount=0;double uv=0,longest=0,maxOverrun=0,ratioSum=0,minimumRatio=std::numeric_limits<double>::infinity();
        for(const auto& missing:out.plan.uncovered)if(!missing.barrier)
        {if(missing.reason=="stretchLimit")
            {++stretch;const auto ratio=out.closestRejectedStretchRatio.find(missing.noteId);out.warnings.add("stretchLimit detail: note="+missing.noteId+" label="+out.notes[missing.noteIndex].label
                +" closestRejectedRatio="+(ratio==out.closestRejectedStretchRatio.end()?String("unknown"):String(ratio->second,6)));}
            else if(missing.reason=="prefixBudget")++prefix;else++other;}
        for(const auto& step:out.plan.steps)for(const auto& metric:out.candidates[step.candidateIndex].perNote)
        {if(metric.pitchSupport.unvoicedFraction){++known;uv+=*metric.pitchSupport.unvoicedFraction;}if(metric.pitchSupport.longestUnvoicedSeconds)longest=std::max(longest,*metric.pitchSupport.longestUnvoicedSeconds);}
        for(const auto& step:out.plan.steps)if(out.candidates[step.candidateIndex].kind==A::Kind::Chain)
        {
            ++out.quality.chainSelected;double source=0,target=0,maximum=0;
            for(const auto& metric:out.candidates[step.candidateIndex].perNote)
            {const auto budget=A::elasticBudget(metric);source+=budget.sourceSeconds;target+=budget.targetSeconds;if(const auto ratio=nativeElasticStretchRatio(budget))maximum=std::max(maximum,*ratio);}
            out.warnings.add("Selected continuous chain: first="+String(juce::int64(step.start))+" count="+String(juce::int64(step.count))+" sourceElastic="+String(source,9)
                +" targetElastic="+String(target,9)+" aggregateRatio="+(source>0?String(target/source,6):String("none"))+" maximumActualMemberRatio="+String(maximum,6)+" id="+step.candidateId);
        }
        out.warnings.add("Shared-clock chain decision: chainEligible="+String(juce::int64(out.quality.chainEligible))+", chainSelected="+String(juce::int64(out.quality.chainSelected))
            +", chainRejectedByStretch="+String(juce::int64(out.quality.chainRejectedByStretch))+", chainRejectedByContinuity="+String(juce::int64(out.quality.chainRejectedByContinuity))
            +", chainRejectedByArticulation="+String(juce::int64(out.quality.chainRejectedByArticulation))+", independentFallbacks="+String(juce::int64(out.quality.disclosedIndependentFallbacks))
            +", selectedArticulationShortfall="+String(juce::int64(out.quality.selectedArticulationShortfall))
            +"; contiguous V/support policy=min("+String(requestedQuality.minimumArticulationTargetSeconds,6)+"s, noteDuration*"+String(requestedQuality.minimumArticulationNoteFraction,3)+"), not acoustic truth; F0/UV preserved");
        for(const auto& step:out.plan.steps)if(step.incomingBridge)
        {const auto& bridge=out.bridges[step.incomingBridge->bridgeIndex];estimated+=bridge.prefixBudgetEstimated?1:0;zero+=bridge.zeroPrefix?1:0;compressed+=bridge.compressedC?1:0;
            if(bridge.fixedSeconds+bridge.targetPrefixSeconds>bridge.approvedMaxLead+1.e-8)++capViolations;
            if(bridge.prefixBudgetOverrunSeconds>1.e-8){++overruns;maxOverrun=std::max(maxOverrun,bridge.prefixBudgetOverrunSeconds);}
            if(bridge.naturalConsonantTargetSeconds>0){const auto ratio=bridge.fixedSeconds/bridge.naturalConsonantTargetSeconds;++ratioCount;ratioSum+=ratio;minimumRatio=std::min(minimumRatio,ratio);}}
        out.warnings.add("Selected prefix decisions: prefixBudgetEstimated="+String(juce::int64(estimated))+", zeroPrefix="+String(juce::int64(zero))
            +", prefixBudgetCompressedC="+String(juce::int64(compressed))+", leadCapViolations="+String(juce::int64(capViolations))+", prefixBudgetOverrun="+String(juce::int64(overruns))+", maximumOverrunSeconds="+String(maxOverrun,9)
            +", meanConsonantTargetRatio="+(ratioCount?String(ratioSum/double(ratioCount),6):String("unknown"))+", minimumConsonantTargetRatio="+(ratioCount?String(minimumRatio,6):String("unknown")));
        out.warnings.add("Quality uncovered (NOT unbridged): stretchLimit="+String(juce::int64(stretch))+", prefixBudget="+String(juce::int64(prefix))+", other="+String(juce::int64(other))
            +"; selected measured V-UV="+(known?String(uv/double(known),6):String("unknown"))+", selected maximum UV-run seconds="+String(longest,6));
    }
    if(nativeAutomaticQualityActive(requestedQuality))
    {
        std::size_t measuredKnown=0,unknownMeasured=0;std::vector<double> deltas;double fitProjection=0;
        for(const auto& step:out.plan.steps)for(std::size_t j=0;j<out.candidates[step.candidateIndex].perNote.size();++j)
        {
            const auto& metric=out.candidates[step.candidateIndex].perNote[j];const auto& note=out.notes[step.start+j];
            const bool measured=metric.toneMidi&&metric.sourcePitchCompatibility&&!metric.unknownMeasuredPitch;
            measuredKnown+=measured?1:0;unknownMeasured+=measured?0:1;
            if(metric.toneMidi)deltas.push_back(std::abs(*metric.toneMidi-note.midi));fitProjection+=A::metricRecommendation(metric,note.midi,note.durationSeconds,options.policy).fit;
        }
        std::sort(deltas.begin(),deltas.end());double sum=0;for(const auto value:deltas)sum+=value;
        out.warnings.add("Fit-before-continuity: measuredPitchKnown="+String(juce::int64(measuredKnown))+", unknownMeasuredPitch="+String(juce::int64(unknownMeasured))
            +", knownOrAnnotatedDeltaCount="+String(juce::int64(deltas.size()))+", absolutePitchDeltaMedianSemitones="+(deltas.empty()?String("unknown"):String((deltas[(deltas.size()-1)/2]+deltas[deltas.size()/2])*.5,6))
            +", absolutePitchDeltaMeanSemitones="+(deltas.empty()?String("unknown"):String(sum/double(deltas.size()),6))+", leadingFitProjection="+String(fitProjection,6)
            +"; fit includes pitch+actual shared-clock elastic log fit+convex stretch, unknown octave prior; projection NOT added to legacy scalar cost");
    }
    std::vector<std::pair<double,String>> stretchReport;
    for(const auto& step:out.plan.steps)if(step.candidateIndex<out.candidates.size())
    {
        const auto& c=out.candidates[step.candidateIndex];
        for(std::size_t j=0;j<c.perNote.size();++j)
        {const auto& m=c.perNote[j];if(m.sourceElasticSeconds&&m.targetElasticSeconds&&*m.sourceElasticSeconds>1.e-8)
            {const auto ratio=*m.targetElasticSeconds/ *m.sourceElasticSeconds;if(ratio>1.000001)stretchReport.push_back({ratio,out.notes[step.start+j].id+" V="+String(*m.sourceElasticSeconds*1000.,2)+"ms -> "+String(*m.targetElasticSeconds*1000.,2)+"ms ("+String(ratio,3)+"x)"});}}
    }
    std::stable_sort(stretchReport.begin(),stretchReport.end(),[](const auto& a,const auto& b){return a.first>b.first;});
    for(std::size_t i=0;i<std::min<std::size_t>(16,stretchReport.size());++i)out.warnings.add("Selected elastic-V clock budget (not a clarity measurement): "+stretchReport[i].second);
    if(preparationPruned){out.plan.approximate=true;out.warnings.add("Candidate preparation used per-position/kind/chain-length Top-K; this is an explicitly approximate search.");}
    if(options.maximumChainNotes<out.notes.size())out.warnings.add("Source-chain search is bounded to "+String(static_cast<int>(options.maximumChainNotes))+" notes per unit; longer continuity can still connect successive units.");
    out.warnings.add("Pitch references from dataset note_seq are annotations, not measured F0. Unknown acoustic quality/stability is not fabricated; real VCV gates remain conservative.");
    finishQueryDiagnostics();finishProfile();
    if(utauReference&&options.recoverAvailablePronunciations&&options.recoveryNoteIds.empty()&&!out.plan.uncovered.empty())
    {
        auto recoveryOptions=requestedOptions;recoveryOptions.recoverAvailablePronunciations=false;
        const auto originalMissing=out.plan.uncovered.size();
        // Each pass rebuilds the WHOLE candidate graph (~12 s on a 332-note lane),
        // so the context neighbours are folded into the FIRST scope and the loop
        // stops as soon as coverage stops improving instead of always running three.
        for(int pass=0;pass<2;++pass)
        {
            auto scope=recoveryOptions.recoveryNoteIds;
            for(const auto& missing:out.plan.uncovered)if(!missing.barrier)
            {
                scope.insert(missing.noteId);
                // An incoming CV/VC edge depends on BOTH chosen syllables.
                if(missing.noteIndex>0)scope.insert(out.notes[missing.noteIndex-1].id);
                if(missing.noteIndex+1<out.notes.size())scope.insert(out.notes[missing.noteIndex+1].id);
            }
            if(scope.empty()||scope==recoveryOptions.recoveryNoteIds)break;
            recoveryOptions.recoveryNoteIds=std::move(scope);
            Prepared recovered;String why;
            if(!prepareInternal(project,trackId,noteIds,roots,recoveryOptions,recovered,why,cancel,out.inventory))return fail(why);
            const auto before=out.plan.uncovered.size();
            if(recovered.plan.uncovered.size()<=before)out=std::move(recovered);
            if(out.plan.uncovered.empty()||out.plan.uncovered.size()>=before)break;
        }
        if(out.plan.uncovered.size()<originalMissing)
        {
            out.warnings.add("Explicit native pronunciation recovery: original UTAU rows were absent or native-unreachable on "
                +String(int(recoveryOptions.recoveryNoteIds.size()))+" notes; canonical single-note source/VC selection improved coverage. NOT exact UTAU source identity on recovered notes.");
            for(const auto& id:recoveryOptions.recoveryNoteIds)out.utauSelectionWitnesses.add(id+" | nativeDeclaredPronunciationRecovery=enabled");
        }
    }
    output=std::move(out);return true;
}

bool NativeAutoMaterialIndex::resolve(Prepared& prepared,String& error,Cancel cancel)
{
    if(prepared.utauReferenceOto!=juce::File{}&&(!prepared.utauReferenceOto.existsAsFile()
        ||juce::SHA256(prepared.utauReferenceOto).toHexString()!=prepared.utauReferenceOtoSHA))
    {error="Original UTAU reference OTO changed; reselect materials";return false;}
    error.clear();prepared.resolved=false;
    if(prepared.pitchDurationOnly){error="Manual pitch-duration ranking is not an automatic plan; hydrate only the explicitly selected source";return false;}
    if(!prepared.plan.ready){error="No complete ready material plan to resolve";return false;}
    std::map<String,std::shared_ptr<const std::vector<SampleRegionSetting>>> rows;
    std::map<String,Catalog::Entry> entries;
    Catalog::ResolutionSession session(cancel);
    std::set<String> checkedManifests;std::map<String,String> manifestHashes;
    const auto resolveEntry=[&](std::size_t ei,Catalog::Entry& current,std::shared_ptr<const std::vector<SampleRegionSetting>>& full)->bool
    {
        if(cancel&&cancel()){error="Material resolution cancelled";return false;}
        if(!session.checkFresh(error))return false;
        if(ei>=prepared.catalogue.entries.size()){error="Invalid selected catalog reference";return false;}
        const auto& selected=prepared.catalogue.entries[ei];const auto& f=prepared.facts[ei];
        const auto manifest=pathKey(selected.manifest);
        if(selected.format==Catalog::Format::otto&&checkedManifests.insert(manifest).second)
        {
            const auto expected=prepared.observedManifests.find(manifest);
            if(expected==prepared.observedManifests.end()||!expected->second){error="Missing prepared manifest snapshot; plan again";return false;}
            if(!session.expectManifest(selected.manifest,*expected->second,error))return false;
        }
        if(f.audioSHA.isNotEmpty()&&!session.expectAudioSHA(selected.audio,f.audioSHA,error))return false;
        if(f.pcmSourceSHA.isNotEmpty()&&!session.expectAudioSHA(selected.audio,f.pcmSourceSHA,error))return false;
        if(const auto old=entries.find(f.identity);old!=entries.end()){current=old->second;full=rows.at(f.sourceIdentity);return true;}
        // One coherent, freshly resolved OTTO variant is authoritative for ALL
        // its selected rows/aliases during this operation. Do not reparse the
        // entire (possibly multi-megabyte) bank once per score note. The first
        // row uses the operation-local trusted Catalog session; finish() below
        // performs the final full-file hash guard for the complete batch.
        if(selected.format==Catalog::Format::otto)if(const auto snapshot=rows.find(f.sourceIdentity);snapshot!=rows.end())
        {
            Catalog::SharedRows authoritative;
            if(!session.resolve(selected,current,error,&authoritative))return false;
            if(authoritative!=snapshot->second){error="Resolved variant snapshot changed within one operation";return false;}
            full=snapshot->second;entries.emplace(f.identity,current);return true;
        }
        Catalog::SharedRows complete;
        if(!session.resolve(selected,current,error,&complete))return false;
        const auto stored=rows.find(f.sourceIdentity);
        if(stored!=rows.end())
        {
            if(stored->second!=complete)
            {
                OttoMaterialIO::Document a,b;a.audio.push_back({current.audioId,current.audio.getFileName(),*stored->second});b.audio.push_back({current.audioId,current.audio.getFileName(),*complete});
                String aa,bb;if(!OttoMaterialIO::encode(a,aa,error)||!OttoMaterialIO::encode(b,bb,error))return false;
                if(aa!=bb){error="Source rows changed during selected-entry resolution";return false;}
            }
            full=stored->second;
        }
        else{full=std::move(complete);rows.emplace(f.sourceIdentity,full);}
        entries.emplace(f.identity,current);return true;
    };
    std::vector<ProjectModel::MaterialSourceChoice> choices;std::vector<ProjectModel::MaterialBridgeChoice> bridges;
    for(const auto& step:prepared.plan.steps)
    {
        for(std::size_t j=0;j<step.entryIndices.size();++j)
        {
            Catalog::Entry e;std::shared_ptr<const std::vector<SampleRegionSetting>> full;
            if(!resolveEntry(step.entryIndices[j],e,full))return false;
            auto sustain=prepared.facts[step.entryIndices[j]].sustainEvidence;
            if(sustain){auto exact=e.row;exact.materialAudioId=e.audioId;exact.materialRegionId=e.regionId;
                if(!validateNativeSustainEvidence(*sustain,exact,sustain->audioSha256,error)||!session.expectAudioSHA(e.audio,sustain->audioSha256,error))return false;}
            String manifestSHA;
            if(e.format==Catalog::Format::otto)
            {
                const auto key=pathKey(e.manifest);const auto observed=prepared.observedManifests.find(key);
                if(observed==prepared.observedManifests.end()||!observed->second){error="Missing exact endpoint Catalog witness";return false;}
                auto digest=manifestHashes.find(key);if(digest==manifestHashes.end())digest=manifestHashes.emplace(key,juce::SHA256(*observed->second).toHexString()).first;
                manifestSHA=digest->second;
            }
            choices.push_back({prepared.notes[step.start+j].id,e.audio,full,e.audioId,e.regionId,e.alias,true,sustain,e.manifest,manifestSHA});
            choices.back().automaticQuality=prepared.automaticQuality;
            choices.back().honourAuthoredPreutterance=prepared.honourAuthoredPreutterance;
            choices.back().modulationOnlySourcePitch=prepared.modulationOnlySourcePitch;
            choices.back().nonlinearSegmentStretch=prepared.nonlinearSegmentStretch;
            choices.back().referenceSelectionManifest=prepared.utauReferenceOto;
            choices.back().referenceSelectionSHA256=prepared.utauReferenceOtoSHA;
        }
        if(step.incomingBridge)
        {
            if(step.start==0){error="A phrase-start candidate cannot use an incoming bridge";return false;}
            Catalog::Entry e;std::shared_ptr<const std::vector<SampleRegionSetting>> full;
            if(!resolveEntry(step.incomingBridge->entryIndex,e,full))return false;
            const auto observed=prepared.observedManifests.find(pathKey(e.manifest));
            if(e.format!=Catalog::Format::otto||observed==prepared.observedManifests.end()||!observed->second)
            {error="A real automatic bridge requires the exact signed Catalog manifest witness";return false;}
            const auto key=pathKey(e.manifest);auto digest=manifestHashes.find(key);
            if(digest==manifestHashes.end())digest=manifestHashes.emplace(key,juce::SHA256(*observed->second).toHexString()).first;
            bridges.push_back({prepared.notes[step.start-1].id,prepared.notes[step.start].id,e.audio,full,e.audioId,e.regionId,e.alias,e.manifest,digest->second});
            bridges.back().automaticQuality=prepared.automaticQuality;
            bridges.back().completeSyllableCvvc=step.incomingBridge->completeSyllableCvvc;
        }
    }
    if(!session.finish(error))return false; // common final manifest/audio/legacy full-SHA authority
    const auto stats=session.statistics();
    prepared.warnings.addIfNotAlreadyThere("Resolution session: manifests="+String(static_cast<int>(stats.manifestLoads))
        +", headers="+String(static_cast<int>(stats.audioHeaderReads))+", classic="+String(static_cast<int>(stats.classicReads))
        +", finalFileHashes="+String(static_cast<int>(stats.finalFileHashes)));
    prepared.missingNoteIds.clear();
    for(const auto& missing:prepared.plan.uncovered)if(!missing.barrier)prepared.missingNoteIds.push_back(missing.noteId);
    prepared.choices=std::move(choices);prepared.bridgeChoices=std::move(bridges);prepared.resolved=true;return true;
}
}
