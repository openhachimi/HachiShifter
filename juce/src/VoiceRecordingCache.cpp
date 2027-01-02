#include "VoiceRecordingCache.h"
#include "backend/AnalysisModelIdentity.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace hachi::VoiceRecordingCache
{
namespace
{
// Little-endian v1: magic, source SHA and config SHA (64 hex bytes each),
// binary SHA-256 of payload, then metadata, full FCPE frames and GAME notes.
// Changes to GAME's output fields must update this codec and the analysis signature.
constexpr char magic[] = "HACGF001";
constexpr int magicBytes = 8, digestBytes = 32;
constexpr int headerBytes = magicBytes + 64 + 64 + digestBytes;
constexpr juce::int64 maxBytes = 256LL * 1024 * 1024;
constexpr size_t maxNotes = 100000;
constexpr int pointBytes = sizeof(double) + 2 * sizeof(float) + 1;

bool validHash(const juce::String& value)
{
    return value.length() == 64 && value.containsOnly("0123456789abcdef");
}

juce::File record(const juce::File& root, const juce::String& source, const juce::String& config)
{
    if (!root.isDirectory() || !validHash(source) || !validHash(config)) return {};
    const auto name = juce::SHA256((source + config).toUTF8()).toHexString() + ".game-fcpe";
    return root.getChildFile(".hachi-analysis").getChildFile(name);
}

// The wire format contains only detector fields. A cache hit may be imported
// beside a previous hit, so project note IDs must be allocated anew each time.
bool noteValid(const NoteData& n)
{
    if (!std::isfinite(n.startSeconds) || n.startSeconds < 0 || !std::isfinite(n.durationSeconds)
        || n.durationSeconds <= 0 || !std::isfinite(n.consonantSeconds) || n.consonantSeconds < 0
        || n.consonantSeconds > n.durationSeconds || !std::isfinite(n.midiNote)
        || !std::isfinite(n.sourceMidiCenter) || !std::isfinite(n.breath)
        || !n.sourcePitchMeasured || n.contour.empty())
        return false;
    double previous = -1.0;
    for (const auto& p : n.contour)
    {
        if (!std::isfinite(p.timeSeconds) || p.timeSeconds < 0 || p.timeSeconds < previous
            || p.timeSeconds > n.durationSeconds + 1.e-7 || !std::isfinite(p.relativeCents)
            || !std::isfinite(p.withoutVibratoCents) || p.hasManualTarget) return false;
        previous = p.timeSeconds;
    }
    return std::all_of(n.sibilantMarkers.begin(), n.sibilantMarkers.end(), [&](double t) {
        return std::isfinite(t) && t >= 0 && t <= n.durationSeconds + 1.e-7;
    });
}

bool referenceValid(const std::vector<NativeSourcePitchPoint>& reference)
{
    if (reference.empty()) return false;
    double previous = -1.0;
    for (const auto& p : reference)
    {
        if (!std::isfinite(p.sourceSeconds) || p.sourceSeconds < 0 || p.sourceSeconds <= previous
            || !std::isfinite(p.midi) || !std::isfinite(p.withoutVibratoMidi)) return false;
        previous = p.sourceSeconds;
    }
    return true;
}

bool writePayload(juce::MemoryOutputStream& out, const backend::AnalysisResult& result)
{
    const bool completed = result.status.activeBackend == "GAME+FCPE" || result.status.activeBackend == "GAME+AstraF0"
        || (result.gameCompleted && result.status.activeBackend == "native-hq+FCPE");
    if (!completed || !result.sourcePitch || result.notes.size() > maxNotes || !referenceValid(*result.sourcePitch))
        return false;
    const auto& status = result.status;
    auto metadata = juce::var(new juce::DynamicObject);
    auto* fields = metadata.getDynamicObject();
    fields->setProperty("model", status.gameModel);
    fields->setProperty("backend", status.activeBackend);
    fields->setProperty("requested", status.requestedInference);
    fields->setProperty("active", status.activeInference);
    fields->setProperty("message", status.message);
    fields->setProperty("warning", result.warning);
    const auto text = juce::JSON::toString(metadata, true);
    if (text.getNumBytesAsUTF8() > 65536 || result.sourcePitch->size() > size_t(maxBytes / pointBytes)) return false;
    out.writeInt(int(text.getNumBytesAsUTF8()));
    out.write(text.toRawUTF8(), text.getNumBytesAsUTF8());

    out.writeInt(int(result.sourcePitch->size()));
    for (const auto& p : *result.sourcePitch)
    {
        out.writeDouble(p.sourceSeconds);
        out.writeFloat(p.midi);
        out.writeFloat(p.withoutVibratoMidi);
        out.writeBool(p.voiced);
    }
    out.writeInt(int(result.notes.size()));
    for (const auto& n : result.notes)
    {
        if (!noteValid(n) || n.contour.size() > size_t(maxBytes / pointBytes)
            || n.sibilantMarkers.size() > size_t(maxBytes / sizeof(double))
            || out.getDataSize() + n.contour.size() * pointBytes + n.sibilantMarkers.size() * sizeof(double) + 64 > maxBytes)
            return false;
        out.writeDouble(n.startSeconds);
        out.writeDouble(n.durationSeconds);
        out.writeDouble(n.consonantSeconds);
        out.writeFloat(n.midiNote);
        out.writeFloat(n.sourceMidiCenter);
        out.writeFloat(n.breath);
        out.writeInt(int(n.sibilantMarkers.size()));
        for (const auto marker : n.sibilantMarkers) out.writeDouble(marker);
        out.writeInt(int(n.contour.size()));
        for (const auto& p : n.contour)
        {
            out.writeDouble(p.timeSeconds);
            out.writeFloat(p.relativeCents);
            out.writeFloat(p.withoutVibratoCents);
            out.writeBool(p.voiced);
        }
    }
    return out.getDataSize() <= size_t(maxBytes - headerBytes);
}

int count(juce::MemoryInputStream& in, int minRecordSize)
{
    if (in.getNumBytesRemaining() < 4) return -1;
    const auto n = in.readInt();
    return n >= 0 && n <= in.getNumBytesRemaining() / minRecordSize ? n : -1;
}

bool readPoint(juce::MemoryInputStream& in, double& time, float& midi, float& smoothed, bool& voiced)
{
    time = in.readDouble();
    midi = in.readFloat();
    smoothed = in.readFloat();
    const auto flag = in.readByte();
    voiced = flag == 1;
    return flag == 0 || voiced;
}

bool readPayload(juce::MemoryInputStream& in, backend::AnalysisResult& result)
{
    const auto metadataBytes = count(in, 1);
    if (metadataBytes <= 0 || metadataBytes > 65536) return false;
    juce::HeapBlock<char> text(size_t(metadataBytes) + 1);
    if (in.read(text.getData(), metadataBytes) != metadataBytes) return false;
    text[metadataBytes] = 0;
    if (!juce::CharPointer_UTF8::isValidString(text.getData(), metadataBytes)) return false;
    const auto metadata = juce::JSON::parse(juce::String::fromUTF8(text.getData(), metadataBytes));
    for (const auto* key : {"model", "backend", "requested", "active", "message", "warning"})
        if (!metadata.getProperty(key, {}).isString()) return false;
    result.status.gameModel = metadata["model"].toString();
    result.status.requestedInference = metadata["requested"].toString();
    result.status.activeInference = metadata["active"].toString();
    result.status.message = metadata["message"].toString();
    result.warning = metadata["warning"].toString();
    result.status.activeBackend = metadata["backend"].toString();
    if (result.status.activeBackend != "GAME+FCPE" && result.status.activeBackend != "GAME+AstraF0" && result.status.activeBackend != "native-hq+FCPE") return false;
    result.gameCompleted = true;
    result.status.gameModelReady = result.status.fcpeModelReady = result.status.onnxRuntimeReady = true;

    const auto frames = count(in, pointBytes);
    if (frames <= 0) return false;
    auto reference = std::make_shared<std::vector<NativeSourcePitchPoint>>(size_t(frames));
    for (auto& p : *reference)
        if (!readPoint(in, p.sourceSeconds, p.midi, p.withoutVibratoMidi, p.voiced)) return false;
    if (!referenceValid(*reference)) return false;
    result.sourcePitch = std::move(reference);
    const auto notes = count(in, 44 + pointBytes);
    if (notes < 0 || size_t(notes) > maxNotes) return false;
    for (int i = 0; i < notes; ++i)
    {
        if (in.getNumBytesRemaining() < 44 + pointBytes) return false;
        auto& n = result.notes.emplace_back();
        n.startSeconds = in.readDouble();
        n.durationSeconds = in.readDouble();
        n.consonantSeconds = in.readDouble();
        n.midiNote = in.readFloat();
        n.sourceMidiCenter = in.readFloat();
        n.breath = in.readFloat();
        n.sourcePitchMeasured = true;
        const auto markers = count(in, sizeof(double));
        if (markers < 0) return false;
        n.sibilantMarkers.resize(size_t(markers));
        for (auto& marker : n.sibilantMarkers) marker = in.readDouble();
        const auto points = count(in, pointBytes);
        if (points <= 0) return false;
        n.contour.resize(size_t(points));
        for (auto& p : n.contour)
            if (!readPoint(in, p.timeSeconds, p.relativeCents, p.withoutVibratoCents, p.voiced)) return false;
        if (!noteValid(n)) return false;
        n.id = "note_game_" + juce::Uuid().toString().removeCharacters("-");
    }
    return in.isExhausted();
}
}

juce::String sourceSignature(const juce::File& audio)
{
    return backend::AnalysisModelIdentity::fileHash(audio);
}

namespace
{
juce::File userRecord(const juce::File& root, const juce::File& file)
{
    const auto settings = juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", "HachiShifterNext");
    const auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(settings);
    const auto libraryKey = juce::SHA256(root.getFullPathName().toUTF8()).toHexString().substring(0, 32);
    return base.getChildFile("MaterialAnalysis").getChildFile(libraryKey).getChildFile(file.getFileName());
}

bool loadFile(const juce::File& file, const juce::String& source, const juce::String& config,
              backend::AnalysisResult& result)
{
    auto stream = file.createInputStream();
    if (!stream) return false;
    const auto length = stream->getTotalLength();
    if (length <= headerBytes || length > maxBytes) return false;
    char header[headerBytes];
    if (stream->read(header, headerBytes) != headerBytes || std::memcmp(header, magic, magicBytes) != 0
        || std::memcmp(header + magicBytes, source.toRawUTF8(), 64) != 0
        || std::memcmp(header + magicBytes + 64, config.toRawUTF8(), 64) != 0) return false;
    const auto payloadSize = int(length - headerBytes);
    juce::MemoryBlock bytes(size_t(payloadSize), false);
    if (stream->read(bytes.getData(), payloadSize) != payloadSize || stream->getStatus().failed()) return false;
    const auto hash = juce::SHA256(bytes).getRawData();
    if (std::memcmp(header + headerBytes - digestBytes, hash.getData(), digestBytes) != 0) return false;
    backend::AnalysisResult found;
    juce::MemoryInputStream in(bytes, false);
    if (!readPayload(in, found)) return false;
    result = std::move(found);
    return true;
}

bool publish(const juce::File& file, const juce::String& source, const juce::String& config,
             const juce::MemoryOutputStream& payload, juce::String& error)
{
    error.clear();
    const auto folder = file.getParentDirectory().createDirectory();
    if (folder.failed()) { error = folder.getErrorMessage(); return false; }
    juce::TemporaryFile temporary(file, file.getSiblingFile(juce::Uuid().toString() + ".tmp"));
    const auto hash = juce::SHA256(payload.getData(), payload.getDataSize()).getRawData();
    {
        juce::FileOutputStream out(temporary.getFile());
        if (!out.openedOk() || !out.write(magic, magicBytes) || !out.write(source.toRawUTF8(), 64)
            || !out.write(config.toRawUTF8(), 64) || !out.write(hash.getData(), hash.getSize())
            || !out.write(payload.getData(), payload.getDataSize()))
        { error = "Could not write the material analysis cache."; return false; }
        out.flush();
        if (out.getStatus().failed()) { error = out.getStatus().getErrorMessage(); return false; }
    }
    // Different sources have independent files. Concurrent writes of the same
    // key atomically publish one complete result without touching OTTO edits.
    juce::InterProcessLock publishLock("HachiAnalysis-" + source + "-" + config);
    if (!publishLock.enter(5000)) { error = "Material analysis cache is busy."; return false; }
    struct Release { juce::InterProcessLock& lock; ~Release() { lock.exit(); } } release { publishLock };
    if (!temporary.overwriteTargetFileWithTemporary())
    { error = "Could not publish the material analysis cache."; return false; }
    return true;
}
}

bool load(const juce::File& root, const juce::String& source, const juce::String& config,
          backend::AnalysisResult& result)
{
    const auto file = record(root, source, config);
    return file != juce::File{} && (loadFile(file, source, config, result)
        || loadFile(userRecord(root, file), source, config, result));
}

bool store(const juce::File& root, const juce::String& source, const juce::String& config,
           const backend::AnalysisResult& result, juce::String& error)
{
    const auto file = record(root, source, config);
    if (file == juce::File{}) { error = "Invalid material analysis cache key or library folder."; return false; }
    juce::MemoryOutputStream payload;
    if (!writePayload(payload, result)) { error = "Incomplete or unsupported whole-recording GAME/FCPE analysis."; return false; }
    return publish(file, source, config, payload, error)
        || publish(userRecord(root, file), source, config, payload, error);
}
}
