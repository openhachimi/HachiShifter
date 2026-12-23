#pragma once
#include <juce_core/juce_core.h>
#include <cmath>
#include <array>
#include <cstring>
#include <functional>
#include <vector>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>

namespace hachi::NativeDatasetAnnotation
{
// Source truth is opaque to playback. Seconds are absolute recording seconds;
// all phone indexes are zero-based. Audio.sourceAnnotation contract:
// {schema:"hachi.ds-source.v1",recording:<root-relative audio>,name:<CSV name>,
//  audioSHA:<exact file SHA256>, phones:[{symbol,start,end,durationText,eventKind?}],
//  syllables:[{rowId,alias,firstPhone,phoneCount,nucleusOffset}],
//  declaredConsonants?:[{rowId,alias,firstPhone,phoneCount:1,role:"consonant"}], // NO V nucleus
//  notes:[{token,start,end,slur}],fields:{<ALL original CSV string fields>},
//  wordPhoneCounts:[int],words:[{firstPhone,phoneCount}],physicalDuration?:seconds,
//  playbackProjection?:{schema:"hachi.ds-physical-end.v1",policy:"retainRawProjectPlayback",
//    maximumOverrunSeconds,rawEndSeconds,physicalEndSeconds,tailPhoneIndex,audioSHA,
//    rows:[{rowId,firstPhone,phoneCount,rawEndSeconds,playbackEndSeconds,risk:"physical_end_projection"}]}}
// Document.sourceProvenance contract (original bytes appear once, not per row):
// {schema:"hachi.ds-provenance.v1",selectedCSV:<relative path>,
//  csvFiles:[{path,sha256,base64}],dictionary:{path,sha256,base64,json?},
//  inventories:{vowels:[string],consonants:[string],special:[string]}}
// Canonical zone/alias edits must NOT rewrite either source-truth object.
// Bounds apply before JSON parsing and while serializing, including recursive vars.
inline constexpr size_t maxObjectBytes = 32u * 1024u * 1024u;
inline constexpr size_t maxTotalBytes = 128u * 1024u * 1024u;
inline constexpr size_t maxManifestBytes = 256u * 1024u * 1024u;
inline juce::var object() { return juce::var(new juce::DynamicObject()); }
inline void put(juce::var& v, const char* key, const juce::var& value)
{ v.getDynamicObject()->setProperty(key, value); }
inline bool fail(juce::String& error, const juce::String& text) { error = text; return false; }

// Explicit playback-only projection, separate from immutable raw phone facts.
// A proof never licenses moving P/C/start, clipping an interior phone, or
// accepting more than 10ms. Expected physical duration is supplied by read-only
// header validation when available (Context import owns that snapshot).
struct PhysicalEndProjection
{
    bool active = false;
    double physicalEnd = 0, rawEnd = 0, maximumOverrun = 0;
    int tailPhoneIndex = -1;
    juce::var rows;
};
inline bool projectionNumber(const juce::var& v, double& number)
{ if (!(v.isInt() || v.isInt64() || v.isDouble())) return false; number = double(v); return std::isfinite(number); }
inline bool projectionInteger(const juce::var& v, int& number)
{
    if (!(v.isInt() || v.isInt64())) return false;
    const auto n = static_cast<juce::int64>(v); if (n < 0 || n > 2147483647) return false; number = int(n); return true;
}
inline bool projectionEvent(const juce::String& symbol)
{ return symbol == "SP" || symbol == "AP" || symbol == "EP" || symbol == "GS" || symbol == "cl"; }
inline bool physicalEndProjection(const juce::var& annotation, PhysicalEndProjection& output,
                                  juce::String& error, double expectedPhysical = -1)
{
    constexpr double eps = 1.e-9; PhysicalEndProjection result;
    const auto metadata = annotation.getProperty("playbackProjection", {});
    const auto physical = annotation.getProperty("physicalDuration", {});
    if (!physical.isVoid() && (!projectionNumber(physical, result.physicalEnd) || result.physicalEnd <= 0))
        return fail(error, "Invalid physical source duration metadata");
    if (expectedPhysical >= 0 && (!std::isfinite(expectedPhysical) || expectedPhysical <= 0
        || (!physical.isVoid() && std::abs(result.physicalEnd - expectedPhysical) > eps)))
        return fail(error, "Physical source duration disagrees with the recording snapshot");
    if (physical.isVoid() && expectedPhysical > 0) result.physicalEnd = expectedPhysical;
    const auto phoneValues = annotation.getProperty("phones", {}); const auto* phones = phoneValues.getArray();
    if (metadata.isVoid())
    {
        if (result.physicalEnd > 0 && phones && !phones->isEmpty())
        {
            double end = 0;
            if (!projectionNumber(phones->getLast().getProperty("end", {}), end) || end > result.physicalEnd + eps)
                return fail(error, "Raw phone end exceeds physical audio without an explicit playback projection");
        }
        output = result; return true;
    }
    if (!metadata.isObject() || metadata.getProperty("schema", {}).toString() != "hachi.ds-physical-end.v1"
        || metadata.getProperty("policy", {}).toString() != "retainRawProjectPlayback"
        || physical.isVoid() || !phones || phones->isEmpty()
        || !projectionNumber(metadata.getProperty("physicalEndSeconds", {}), result.physicalEnd)
        || std::abs(double(physical) - result.physicalEnd) > eps
        || !projectionNumber(metadata.getProperty("rawEndSeconds", {}), result.rawEnd)
        || !projectionNumber(metadata.getProperty("maximumOverrunSeconds", {}), result.maximumOverrun)
        || result.maximumOverrun <= 0 || result.maximumOverrun > .010 + eps || result.physicalEnd <= 0
        || result.rawEnd <= result.physicalEnd + eps || result.rawEnd - result.physicalEnd > result.maximumOverrun + eps
        || !projectionInteger(metadata.getProperty("tailPhoneIndex", {}), result.tailPhoneIndex)
        || result.tailPhoneIndex >= phones->size()) return fail(error, "Invalid explicit physical-end projection policy");
    const auto sha = annotation.getProperty("audioSHA", {}).toString();
    if (sha.length() != 64 || !sha.containsOnly("0123456789abcdef") || metadata.getProperty("audioSHA", {}).toString() != sha)
        return fail(error, "Playback projection source SHA does not match raw source evidence");
    int crossing = -1; double previous = 0;
    for (int i = 0; i < phones->size(); ++i)
    {
        const auto& p = (*phones)[i]; double start = 0, end = 0;
        if (!p.isObject() || !p.getProperty("symbol", {}).isString() || p.getProperty("symbol", {}).toString().isEmpty()
            || !projectionNumber(p.getProperty("start", {}), start) || !projectionNumber(p.getProperty("end", {}), end)
            || start < 0 || end < start || std::abs(start - previous) > eps) return fail(error, "Invalid raw phone timeline in playback projection");
        if (end > result.physicalEnd + eps)
        {
            if (end > start)
            {
                if (crossing >= 0 || start >= result.physicalEnd - eps) return fail(error, "Projection cannot cover non-terminal or absent physical speech");
                crossing = i;
            }
            else if (crossing < 0 || !projectionEvent(p.getProperty("symbol", {}).toString()))
                return fail(error, "Only declared zero-duration barriers may follow the projected tail");
        }
        previous = end;
    }
    if (crossing != result.tailPhoneIndex || std::abs(previous - result.rawEnd) > eps)
        return fail(error, "Playback projection does not identify the exact raw terminal phone");
    result.rows = metadata.getProperty("rows", {}); const auto* rows = result.rows.getArray();
    if (!rows) return fail(error, "Missing explicit projected playback-row list");
    std::set<juce::String> ids;
    for (const auto& row : *rows)
    {
        int first = 0, count = 0; double rawEnd = 0, playbackEnd = 0;
        const auto id = row.getProperty("rowId", {}).toString();
        if (!row.isObject() || id.isEmpty() || !ids.insert(id).second
            || !projectionInteger(row.getProperty("firstPhone", {}), first) || !projectionInteger(row.getProperty("phoneCount", {}), count)
            || count <= 0 || first > phones->size() - count || result.tailPhoneIndex < first || result.tailPhoneIndex >= first + count
            || !projectionNumber(row.getProperty("rawEndSeconds", {}), rawEnd) || std::abs(rawEnd - result.rawEnd) > eps
            || !projectionNumber(row.getProperty("playbackEndSeconds", {}), playbackEnd) || std::abs(playbackEnd - result.physicalEnd) > eps
            || row.getProperty("risk", {}).toString() != "physical_end_projection") return fail(error, "Invalid projected playback-row approval");
        double lastEnd = 0, firstStart = 0;
        if (!projectionNumber((*phones)[first + count - 1].getProperty("end", {}), lastEnd) || std::abs(lastEnd - rawEnd) > eps
            || !projectionNumber((*phones)[first].getProperty("start", {}), firstStart) || firstStart >= playbackEnd - eps)
            return fail(error, "Projected row lacks real physical source support");
    }
    result.active = true; output = std::move(result); return true;
}
inline bool approvedPlaybackEnd(const juce::var& annotation, const juce::String& rowId, int first, int count,
                                double rawEnd, double& playbackEnd, juce::String& error, double expectedPhysical = -1)
{
    PhysicalEndProjection proof; if (!physicalEndProjection(annotation, proof, error, expectedPhysical)) return false;
    if (proof.physicalEnd <= 0 || rawEnd <= proof.physicalEnd + 1.e-9) { playbackEnd = rawEnd; return true; }
    if (proof.active) if (const auto* rows = proof.rows.getArray()) for (const auto& row : *rows)
        if (row.getProperty("rowId", {}).toString() == rowId
            && int(row.getProperty("firstPhone", -1)) == first && int(row.getProperty("phoneCount", -1)) == count
            && std::abs(double(row.getProperty("rawEndSeconds", {})) - rawEnd) <= 1.e-9)
        { playbackEnd = proof.physicalEnd; return true; }
    return fail(error, "Row/raw mismatch has no exact explicit physical-end projection approval");
}

inline bool readBounded(const juce::File& file, juce::MemoryBlock& output, size_t limit, juce::String& error)
{
    auto stream = file.createInputStream();
    if (!stream) return fail(error, "Cannot read metadata: " + file.getFullPathName());
    juce::MemoryBlock bytes; std::array<char, 65536> buffer;
    for (;;)
    {
        const auto count = stream->read(buffer.data(), int(juce::jmin(buffer.size(), limit + 1 - bytes.getSize())));
        if (count <= 0) break;
        bytes.append(buffer.data(), size_t(count));
        if (bytes.getSize() > limit) return fail(error, "Metadata size limit: " + file.getFullPathName());
    }
    if (stream->getStatus().failed()) return fail(error, "Cannot read metadata: " + file.getFullPathName());
    output = std::move(bytes); return true;
}
inline bool serialize(const juce::var& value, juce::String& output, juce::String& error);
inline bool parseObject(const juce::String& text, juce::var& output, juce::String& error,
                        size_t limit = maxObjectBytes, size_t* canonicalBytes = nullptr)
{
    if (text.getNumBytesAsUTF8() > limit || !text.trim().startsWithChar('{'))
        return fail(error, "Dataset JSON must be a bounded object");
    const auto bytes = text.toStdString();
    std::vector<char> stack; std::vector<std::set<juce::String>> keys;
    size_t tokens = 0; bool started = false;
    for (size_t i = 0; i < bytes.size(); ++i)
    {
        const auto c = bytes[i];
        if (started && stack.empty() && c != ' ' && c != '\t' && c != '\r' && c != '\n')
            return fail(error, "Trailing dataset JSON content");
        if (c == '{' || c == '[')
        {
            started = true;
            if (stack.size() >= 32 || ++tokens > 2000000) return fail(error, "Dataset JSON complexity limit");
            stack.push_back(c); keys.emplace_back();
        }
        else if (c == '}' || c == ']')
        {
            if (stack.empty() || stack.back() != (c == '}' ? '{' : '[')) return fail(error, "Unbalanced dataset JSON");
            stack.pop_back(); keys.pop_back();
        }
        else if (c == '"')
        {
            const auto first = i++; bool escaped = false;
            for (; i < bytes.size(); ++i)
            {
                if (bytes[i] == '\\') { escaped = true; ++i; continue; }
                if (bytes[i] == '"') break;
            }
            if (i >= bytes.size()) return fail(error, "Unterminated dataset JSON string");
            auto next = i + 1;
            while (next < bytes.size() && (bytes[next] == ' ' || bytes[next] == '\t' || bytes[next] == '\r' || bytes[next] == '\n')) ++next;
            if (next < bytes.size() && bytes[next] == ':')
            {
                if (stack.empty() || stack.back() != '{') return fail(error, "Dataset JSON key outside object");
                juce::String key;
                if (!escaped)
                {
                    // Common metadata keys need no miniature JSON object/parser
                    // allocation. The complete JSON parse and all existing
                    // structural/UTF-8/type/serialization budgets still run below.
                    key = juce::String::fromUTF8(bytes.data() + first + 1, int(i - first - 1));
                }
                else
                {
                    // Escaped keys MUST use the original JSON decoder so e.g.
                    // "phones" and "ph\\u006fnes" remain the SAME duplicate key.
                    juce::var single;
                    const auto literal = juce::String::fromUTF8(bytes.data() + first, int(i - first + 1));
                    if (juce::JSON::parse("{" + literal + ":0}", single).failed() || !single.getDynamicObject())
                        return fail(error, "Invalid dataset JSON key");
                    key = single.getDynamicObject()->getProperties().getName(0).toString();
                }
                if (!keys.back().insert(key).second) return fail(error, "Duplicate dataset JSON key: " + key);
            }
        }
    }
    if (!stack.empty()) return fail(error, "Unbalanced dataset JSON");
    juce::var parsed;
    const auto result = juce::JSON::parse(text, parsed);
    if (result.failed() || !parsed.getDynamicObject()) return fail(error, "Invalid dataset JSON: " + result.getErrorMessage());
    juce::String checked;
    if (!serialize(parsed, checked, error)) return false;
    const auto canonicalSize=checked.getNumBytesAsUTF8();
    output = std::move(parsed); if(canonicalBytes)*canonicalBytes=canonicalSize; return true;
}
inline bool serialize(const juce::var& value, juce::String& output, juce::String& error)
{
    juce::String result; size_t bytes = 0, nodes = 0;
    const auto append = [&](const juce::String& s) {
        const auto n = s.getNumBytesAsUTF8();
        if (n > maxObjectBytes - bytes) return false;
        bytes += n; result += s; return true;
    };
    std::function<bool(const juce::var&, int)> emit = [&](const juce::var& v, int depth) -> bool {
        if (depth > 32 || (depth == 32 && (v.getDynamicObject() || v.isArray())) || ++nodes > 2000000) return false;
        if (auto* o = v.getDynamicObject())
        {
            if (!append("{")) return false; bool first = true;
            for (const auto& p : o->getProperties())
            {
                if ((!first && !append(",")) || !append(juce::JSON::toString(p.name.toString(), true)) || !append(":")) return false;
                first = false; if (!emit(p.value, depth + 1)) return false;
            }
            return append("}");
        }
        if (auto* a = v.getArray())
        {
            if (!append("[")) return false; bool first = true;
            for (const auto& item : *a) { if (!first && !append(",")) return false; first = false; if (!emit(item, depth + 1)) return false; }
            return append("]");
        }
        if (v.isDouble())
        {
            if (!std::isfinite(double(v))) return false;
            std::ostringstream s; s.imbue(std::locale::classic()); s << std::setprecision(17) << double(v); return append(s.str());
        }
        if (!(v.isString() || v.isBool() || v.isInt() || v.isInt64() || v.isVoid())) return false;
        return append(juce::JSON::toString(v, true));
    };
    if (!value.getDynamicObject() || !emit(value, 0)) return fail(error, "Invalid or oversized dataset metadata");
    output = std::move(result); return true;
}
inline bool validate(const juce::var& value, const char* schema, size_t& total, juce::String& error)
{
    if (value.isVoid()) return true;
    if (!value.getDynamicObject() || !value["schema"].isString() || value["schema"].toString() != schema)
        return fail(error, "Unsupported dataset metadata schema");
    juce::String json;
    if (!serialize(value, json, error)) return false;
    if (std::strcmp(schema, "hachi.ds-source.v1") == 0
        && (value.hasProperty("playbackProjection") || value.hasProperty("physicalDuration")))
    { PhysicalEndProjection proof; if (!physicalEndProjection(value, proof, error)) return false; }
    const auto bytes = json.getNumBytesAsUTF8();
    if (bytes > maxTotalBytes - total) return fail(error, "Total dataset metadata size limit");
    total += bytes; return true;
}
inline bool decodeBase64(const juce::String& encoded, juce::var& output, juce::String& error, size_t* canonicalBytes=nullptr)
{
    if (encoded.length() > int(((maxObjectBytes + 2) / 3) * 4)) return fail(error, "Dataset metadata size limit");
    juce::MemoryOutputStream bytes;
    if (!juce::Base64::convertFromBase64(bytes, encoded) || bytes.getDataSize() == 0 || bytes.getDataSize() > maxObjectBytes
        || juce::Base64::toBase64(bytes.getData(), bytes.getDataSize()) != encoded
        || std::memchr(bytes.getData(), 0, bytes.getDataSize()) != nullptr
        || !juce::CharPointer_UTF8::isValidString(static_cast<const char*>(bytes.getData()), int(bytes.getDataSize())))
        return fail(error, "Invalid dataset metadata base64/UTF-8");
    return parseObject(juce::String::fromUTF8(static_cast<const char*>(bytes.getData()), int(bytes.getDataSize())), output, error,maxObjectBytes,canonicalBytes);
}
// Read-only receipt: canonical size was just established by the SAME strict
// parser+full serializer, not supplied by a caller or guessed from raw/base64
// length. Public validate/writers above still perform their complete serialize.
inline bool decodeValidatedBase64(const juce::String& encoded,const char* schema,juce::var& output,
                                  size_t& total,juce::String& error)
{
    juce::var value;size_t canonicalBytes=0;
    if(!decodeBase64(encoded,value,error,&canonicalBytes))return false;
    if(!value.getDynamicObject()||!value["schema"].isString()||value["schema"].toString()!=schema)
        return fail(error,"Unsupported dataset metadata schema");
    if(std::strcmp(schema,"hachi.ds-source.v1")==0&&(value.hasProperty("playbackProjection")||value.hasProperty("physicalDuration")))
    {PhysicalEndProjection proof;if(!physicalEndProjection(value,proof,error))return false;}
    if(canonicalBytes>maxTotalBytes-total)return fail(error,"Total dataset metadata size limit");
    total+=canonicalBytes;output=std::move(value);return true;
}
inline juce::String base64(const juce::String& json)
{ return juce::Base64::toBase64(json.toRawUTF8(), json.getNumBytesAsUTF8()); }
}
