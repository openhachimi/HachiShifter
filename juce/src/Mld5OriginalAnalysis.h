#pragma once

#include <juce_cryptography/juce_cryptography.h>
#include <juce_data_structures/juce_data_structures.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace hachi
{
// Raw MPD evidence only. Neither an editable curve nor a render request.
struct Mld5OriginalSampledFunction
{
    std::uint32_t functionObject = 0xffffffffu, dataObject = 0xffffffffu;
    double resolution = 0.; // stored values per second
    std::optional<double> rawStart; // absent when the sampled-function schema does not store an origin
    std::vector<float> values;
};

struct Mld5OriginalAnalysis
{
    int version = 1;
    juce::String mpdSha256, resolvedMediaSha256; // resolved file digest is not proof of original separated PCM
    std::uint32_t elementObject = 0xffffffffu, principalComponentObject = 0xffffffffu,
        sourceComponentObject = 0xffffffffu, sourceElementObject = 0xffffffffu,
        sourceItemObject = 0xffffffffu, sourceDescriptionObject = 0xffffffffu, sourceObject = 0xffffffffu;
    double sourceSampleRate = 0.; // raw MPD source metadata, not the session rate
    std::int64_t sourceItemStartSample = -1, sourceItemSampleCount = 0; // raw item fields, NOT the sampled-function origin
    Mld5OriginalSampledFunction periods; // source samples per period, finite and strictly positive
    Mld5OriginalSampledFunction amplitudeEnvelope; // linear analysis amplitude, not note gain; zero is permitted
};

namespace mld5_original_analysis_detail
{
inline constexpr std::size_t maxSamples = 262144;
inline constexpr std::uint32_t missingObject = 0xffffffffu;
static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);

inline bool validHash(const juce::String& hex)
{
    return hex.length()==64 && hex.containsOnly("0123456789abcdef");
}

inline bool validObject(std::uint32_t id) { return id!=missingObject; }

inline bool validValue(float value,bool period)
{
    return std::isfinite(value) && (period ? value>0.f : value>=0.f);
}

inline bool validFunction(const Mld5OriginalSampledFunction& function,bool period)
{
    return validObject(function.functionObject) && validObject(function.dataObject)
        && std::isfinite(function.resolution) && function.resolution>0.
        && (!function.rawStart || std::isfinite(*function.rawStart))
        && !function.values.empty() && function.values.size()<=maxSamples
        && std::all_of(function.values.begin(),function.values.end(),[&](float value){return validValue(value,period);});
}

// GNData and the optional project fact both carry little-endian binary32.
// Explicit byte assembly keeps the exact bit pattern, including signed zero.
inline bool decodeFloats(const void* data,std::size_t bytes,bool period,std::vector<float>& values)
{
    if(data==nullptr || bytes==0 || bytes%4u!=0 || bytes/4u>maxSamples)return false;
    const auto* p=static_cast<const std::uint8_t*>(data);
    std::vector<float> decoded(bytes/4u);
    for(auto& value:decoded)
    {
        const auto bits=std::uint32_t(p[0])|(std::uint32_t(p[1])<<8)|(std::uint32_t(p[2])<<16)|(std::uint32_t(p[3])<<24);
        std::memcpy(&value,&bits,sizeof(value));p+=4;
        if(!validValue(value,period))return false;
    }
    values=std::move(decoded);
    return true;
}

inline juce::MemoryBlock encodeFloats(const std::vector<float>& values)
{
    juce::MemoryBlock data(values.size()*4u);
    auto* p=static_cast<std::uint8_t*>(data.getData());
    for(const auto& value:values)
    {
        std::uint32_t bits=0;std::memcpy(&bits,&value,sizeof(bits));
        for(unsigned byte=0;byte<4;++byte)*p++=static_cast<std::uint8_t>(bits>>(byte*8u));
    }
    return data;
}

inline std::optional<juce::int64> integer(const juce::ValueTree& tree,const juce::Identifier& key)
{
    const auto& v=tree.getProperty(key);
    if(!v.isInt() && !v.isInt64())return std::nullopt;
    return static_cast<juce::int64>(v);
}

inline std::optional<double> number(const juce::ValueTree& tree,const juce::Identifier& key)
{
    const auto& v=tree.getProperty(key);
    if(!v.isDouble() && !v.isInt() && !v.isInt64())return std::nullopt;
    const auto n=static_cast<double>(v);
    return std::isfinite(n)?std::optional<double>(n):std::nullopt;
}

inline std::uint32_t object(const juce::ValueTree& tree,const juce::Identifier& key)
{
    const auto n=integer(tree,key);
    return n && *n>=0 && *n<missingObject ? static_cast<std::uint32_t>(*n) : missingObject;
}

inline juce::ValueTree writeFunction(const juce::Identifier& type,const Mld5OriginalSampledFunction& f)
{
    juce::ValueTree t(type);
    t.setProperty("functionObject",juce::int64(f.functionObject),nullptr);
    t.setProperty("dataObject",juce::int64(f.dataObject),nullptr);
    t.setProperty("resolution",f.resolution,nullptr);
    if(f.rawStart)t.setProperty("rawStart",*f.rawStart,nullptr);
    auto bytes=encodeFloats(f.values);
    t.setProperty("sha256",juce::SHA256(bytes).toHexString(),nullptr);
    t.setProperty("f32le",juce::var(bytes),nullptr);
    return t;
}

inline bool readFunction(const juce::ValueTree& t,bool period,Mld5OriginalSampledFunction& f)
{
    if(!t.isValid() || t.getNumChildren()!=0)return false;
    f.functionObject=object(t,"functionObject");f.dataObject=object(t,"dataObject");
    f.resolution=number(t,"resolution").value_or(0.);
    if(!validObject(f.functionObject)||!validObject(f.dataObject)||f.resolution<=0.)return false;
    if(t.hasProperty("rawStart"))
    {
        f.rawStart=number(t,"rawStart");
        if(!f.rawStart)return false;
    }
    const auto& packed=t.getProperty("f32le");
    const auto* bytes=packed.getBinaryData();
    if(!bytes||bytes->getSize()==0||bytes->getSize()%4u!=0||bytes->getSize()/4u>maxSamples)return false;
    const auto& hash=t.getProperty("sha256");
    return hash.isString() && validHash(hash.toString()) && juce::SHA256(*bytes).toHexString()==hash.toString()
        && decodeFloats(bytes->getData(),bytes->getSize(),period,f.values);
}
}

inline bool validMld5OriginalAnalysis(const Mld5OriginalAnalysis& a)
{
    using namespace mld5_original_analysis_detail;
    return a.version==1 && validHash(a.mpdSha256)
        && (a.resolvedMediaSha256.isEmpty() || validHash(a.resolvedMediaSha256))
        && validObject(a.elementObject) && validObject(a.principalComponentObject) && validObject(a.sourceComponentObject)
        && validObject(a.sourceElementObject) && validObject(a.sourceItemObject) && validObject(a.sourceDescriptionObject)
        && validObject(a.sourceObject) && std::isfinite(a.sourceSampleRate) && a.sourceSampleRate>0.
        && a.sourceItemStartSample>=0 && a.sourceItemSampleCount>0
        && a.sourceItemStartSample<=std::numeric_limits<std::int64_t>::max()-a.sourceItemSampleCount
        && validFunction(a.periods,true) && validFunction(a.amplitudeEnvelope,false);
}

inline juce::ValueTree mld5OriginalAnalysisToValueTree(const Mld5OriginalAnalysis& a)
{
    using namespace mld5_original_analysis_detail;
    if(!validMld5OriginalAnalysis(a))return {};
    juce::ValueTree tree("Mld5OriginalAnalysis");
    tree.setProperty("version",a.version,nullptr);
    tree.setProperty("mpdSha256",a.mpdSha256,nullptr);
    if(a.resolvedMediaSha256.isNotEmpty())tree.setProperty("resolvedMediaSha256",a.resolvedMediaSha256,nullptr);
    tree.setProperty("elementObject",juce::int64(a.elementObject),nullptr);
    tree.setProperty("principalComponentObject",juce::int64(a.principalComponentObject),nullptr);
    tree.setProperty("sourceComponentObject",juce::int64(a.sourceComponentObject),nullptr);
    tree.setProperty("sourceElementObject",juce::int64(a.sourceElementObject),nullptr);
    tree.setProperty("sourceItemObject",juce::int64(a.sourceItemObject),nullptr);
    tree.setProperty("sourceDescriptionObject",juce::int64(a.sourceDescriptionObject),nullptr);
    tree.setProperty("sourceObject",juce::int64(a.sourceObject),nullptr);
    tree.setProperty("sourceSampleRate",a.sourceSampleRate,nullptr);
    tree.setProperty("sourceItemStartSample",juce::int64(a.sourceItemStartSample),nullptr);
    tree.setProperty("sourceItemSampleCount",juce::int64(a.sourceItemSampleCount),nullptr);
    tree.addChild(writeFunction("Periods",a.periods),-1,nullptr);
    tree.addChild(writeFunction("AmplitudeEnvelope",a.amplitudeEnvelope),-1,nullptr);
    return tree;
}

inline std::shared_ptr<const Mld5OriginalAnalysis> mld5OriginalAnalysisFromValueTree(const juce::ValueTree& tree)
{
    using namespace mld5_original_analysis_detail;
    if(!tree.hasType("Mld5OriginalAnalysis") || integer(tree,"version")!=1 || tree.getNumChildren()!=2
        || !tree.getProperty("mpdSha256").isString()
        || (tree.hasProperty("resolvedMediaSha256")&&!tree.getProperty("resolvedMediaSha256").isString()))return {};
    auto a=std::make_shared<Mld5OriginalAnalysis>();
    a->mpdSha256=tree.getProperty("mpdSha256").toString();
    a->resolvedMediaSha256=tree.getProperty("resolvedMediaSha256").toString();
    a->elementObject=object(tree,"elementObject");a->principalComponentObject=object(tree,"principalComponentObject");
    a->sourceComponentObject=object(tree,"sourceComponentObject");a->sourceElementObject=object(tree,"sourceElementObject");
    a->sourceItemObject=object(tree,"sourceItemObject");a->sourceDescriptionObject=object(tree,"sourceDescriptionObject");a->sourceObject=object(tree,"sourceObject");
    a->sourceSampleRate=number(tree,"sourceSampleRate").value_or(0.);
    a->sourceItemStartSample=integer(tree,"sourceItemStartSample").value_or(-1);
    a->sourceItemSampleCount=integer(tree,"sourceItemSampleCount").value_or(0);
    if(!readFunction(tree.getChildWithName("Periods"),true,a->periods)
        || !readFunction(tree.getChildWithName("AmplitudeEnvelope"),false,a->amplitudeEnvelope)
        || !validMld5OriginalAnalysis(*a))return {};
    return a;
}
}
