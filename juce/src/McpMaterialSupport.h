#pragma once
// Material operations for one live window. The GUI and MCP use the same
// recording store, pronunciation timing, project and collection codecs.
#include "MaterialCollection.h"
#include "NativeSourceTimeMap.h"
#include <deque>

namespace hachi::mcpmaterial
{
using collection::mediaIO::Source;
using collection::mediaIO::reject;

struct Selection
{
    juce::File file;
    juce::String expectedHash;
    double begin = 0., end = 0.;
};

// Resolve an exact note against the owning physical part, never another
// recording that happens to have the same name or nominal pitch.
inline bool noteSource(const ProjectData& data, const juce::String& noteId,
                       Selection& selected, juce::String& error)
{
    bool found = false;
    for (const auto& track : data.tracks)
    {
        if (!trackShowsAllNativeRegions(track)) continue;
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
            {
                if (note.id != noteId) continue;
                if (found) return reject(error, "Ambiguous note identity");
                found = true;
                const ClipData* owner = clip.parts.empty() ? &clip : nullptr;
                for (const auto& part : clip.parts)
                    if (part.id == note.clipPartId)
                    {
                        if (owner) return reject(error, "Ambiguous source part");
                        owner = &part;
                    }
                if (!owner || owner->sourceFile == juce::File{})
                    return reject(error, "No recording for this note");
                selected.file = owner->sourceFile;
                selected.expectedHash = owner->materialSourceFingerprint;
                if (note.nativeSourceStartSeconds >= 0. && note.nativeSourceEndSeconds > note.nativeSourceStartSeconds)
                {
                    selected.begin = note.nativeSourceStartSeconds;
                    selected.end = note.nativeSourceEndSeconds;
                }
                else
                {
                    const auto clock = nativeAudioSourceTimeMap(*owner);
                    const auto local = note.startSeconds - owner->audioStartSeconds
                                     - (owner == &clip ? 0. : owner->startSeconds);
                    selected.begin = owner->sourceOffsetSeconds + nativeSourceTimeAt(clock, local);
                    selected.end = owner->sourceOffsetSeconds + nativeSourceTimeAt(clock, local + note.durationSeconds);
                }
            }
    }
    return found || reject(error, "Select a native note with a recording");
}

// Only this private directory is exposed to read_file, never the system
// temporary directory. Keep successful previews through subsequent MCP calls.
struct PreviewFiles
{
    const juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("HachiMaterial-" + juce::Uuid().toString());
    std::deque<std::shared_ptr<juce::TemporaryFile>> retained;
    ~PreviewFiles() { retained.clear(); folder.deleteFile(); } // empty directory only
    void keep(const std::shared_ptr<juce::TemporaryFile>& file)
    {
        retained.push_back(file);
        if (retained.size() > 32) retained.pop_front();
    }
};

struct Excerpt
{
    Source source;
    juce::String id, document;
    std::uint64_t revision = 0;
    double begin = 0., end = 0.;
    std::vector<std::pair<double, double>> activity;
    bool current(const juce::String& doc, std::uint64_t rev) const
    {
        return id.isNotEmpty() && document == doc && revision == rev;
    }
};

// Adapted from openhachimi/HachiShifter 1f89c43. Bounds and activity hints
// refer to the full original recording, not the target project timeline.
inline bool listen(const Selection& selection, const juce::File& output,
                   Excerpt& result, juce::String& error, const std::atomic<bool>& cancelled)
{
    const auto& file = selection.file;
    if (!collection::mediaIO::inspect(file, result.source, error)) return false;
    const auto& source = result.source;
    if (selection.expectedHash.isNotEmpty() && selection.expectedHash != source.sha)
        return reject(error, "STALE_SOURCE: recording changed since analysis");
    const double from = selection.begin, to = selection.end;
    if (!std::isfinite(from) || !std::isfinite(to) || from < 0. || from >= source.duration
        || to <= from || to - from > 30.000001)
        return reject(error, "Choose up to 30 seconds of source audio");
    const juce::int64 first = std::llround(from * source.rate);
    const juce::int64 last = std::llround(std::min(to, source.duration) * source.rate);
    if (last <= first) return reject(error, "Empty audio range");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (!reader || reader->sampleRate != source.rate || reader->numChannels < 1
        || reader->numChannels > 2 || reader->lengthInSamples < last)
        return reject(error, "Recording changed");
    auto stream = output.createOutputStream();
    if (!stream) return reject(error, "Cannot open listening file");
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), source.rate, reader->numChannels, 24, {}, 0));
    if (!writer) return reject(error, "Cannot create WAV");
    stream.release();
    result.id = juce::Uuid().toString();
    result.begin = first / source.rate;
    result.end = last / source.rate;
    const int hop = std::max(1, int(std::round(.01 * source.rate)));
    juce::AudioBuffer<float> pcm(static_cast<int>(reader->numChannels), hop);
    std::vector<float> rms;
    for (auto pos = first; pos < last; pos += hop)
    {
        if (cancelled.load()) return reject(error, "Cancelled");
        const int count = int(std::min<juce::int64>(hop, last - pos));
        if (!reader->read(&pcm, 0, count, pos, true, true) || !writer->writeFromAudioSampleBuffer(pcm, 0, count))
            return reject(error, "Audio read/write failed");
        float peak = 0.f;
        for (int channel = 0; channel < pcm.getNumChannels(); ++channel)
            peak = std::max(peak, pcm.getRMSLevel(channel, 0, count));
        rms.push_back(peak);
    }
    writer.reset();
    if (juce::SHA256(file).toHexString() != source.sha) return reject(error, "STALE_SOURCE: listen again");
    const float gate = std::max(1.e-5f, *std::max_element(rms.begin(), rms.end()) * .008f);
    int a = -1, b = -1;
    const auto finish = [&] {
        if (a >= 0 && b - a >= 2)
            result.activity.emplace_back((first + a * hop) / source.rate,
                std::min(result.end, (first + (b + 1) * hop) / source.rate));
    };
    for (int i = 0; i < int(rms.size()); ++i)
    {
        if (rms[std::size_t(i)] < gate) continue;
        if (a < 0 || i - b > 12) { finish(); a = i; }
        b = i;
    }
    finish();
    return true;
}

struct Draft
{
    Excerpt evidence;
    juce::String token;
    OttoMaterialIO::Audio variant;
};

inline bool plan(const Excerpt& heard, const juce::var& regions, Draft& draft, juce::String& error)
{
    if (!regions.isArray() || regions.size() < 1 || regions.size() > 128)
        return reject(error, "Provide 1..128 proposed ranges");
    draft.evidence = heard;
    draft.token = juce::Uuid().toString();
    auto& audio = draft.variant;
    audio.id = "a" + draft.token;
    audio.relativePath = "Audio/" + heard.source.sha + heard.source.file.getFileExtension().toLowerCase();
    for (const auto& v : *regions.getArray())
    {
        SampleRegionSetting r;
        r.name = v["label"].toString().trim();
        if (r.name.isEmpty()) r.name = "-";
        r.regionStartSeconds = double(v["start"]);
        r.regionEndSeconds = double(v["end"]);
        r.alignmentSeconds = double(v.getProperty("p", r.regionStartSeconds));
        const auto fixedEnd = double(v.getProperty("c_end", r.alignmentSeconds));
        r.fixedDurationSeconds = fixedEnd - r.regionStartSeconds;
        if (r.name.length() > 128 || r.name.containsAnyOf("\r\n\t")
            || !std::isfinite(r.regionStartSeconds) || !std::isfinite(r.regionEndSeconds)
            || !std::isfinite(r.alignmentSeconds) || !std::isfinite(fixedEnd)
            || r.regionStartSeconds < heard.begin - 1.e-9 || r.regionEndSeconds > heard.end + 1.e-9
            || r.regionEndSeconds - r.regionStartSeconds < .001
            || r.alignmentSeconds < r.regionStartSeconds || r.alignmentSeconds > r.regionEndSeconds
            || fixedEnd < r.regionStartSeconds || fixedEnd > r.regionEndSeconds)
            return reject(error, "Invalid label or range outside the reviewed source interval");
        r.materialAudioId = audio.id;
        r.materialRegionId = "p" + juce::Uuid().toString();
        r.provenance = "assisted";
        r.confidence = 0.f;
        r.nativeUnpitched = bool(v["unpitched"]);
        r.role = r.nativeUnpitched ? NativeSegmentRole::noise : NativeSegmentRole::vowel;
        if (!applyPronunciationTiming(r, pronunciationTimingFor(r), error)) return false;
        audio.rows.push_back(std::move(r));
    }
    OttoMaterialIO::Document doc;
    doc.audio.push_back(audio);
    return OttoMaterialIO::validate(doc, error);
}

inline bool unchanged(const Source& source, juce::String& error)
{
    return (source.file.existsAsFile() && juce::SHA256(source.file).toHexString() == source.sha)
        || reject(error, "STALE_SOURCE: listen again");
}

inline bool publish(const juce::File& root, const Draft& draft, Source& managed,
                    const std::atomic<bool>& cancelled, juce::String& error)
{
    const auto& source = draft.evidence.source;
    if (!unchanged(source, error) || !collection::mediaIO::adopt(root, source, managed, error)) return false;
    OttoMaterialIO::Document doc;
    const auto manifest = root.getChildFile("otto.ini");
    if (manifest.exists() && !OttoMaterialIO::loadDocument(manifest, doc, error)) return false;
    if (std::any_of(doc.audio.begin(), doc.audio.end(), [&](const auto& a){ return a.id == draft.variant.id; }))
        return reject(error, "Already published");
    auto& variant = doc.audio.emplace_back(draft.variant);
    variant.relativePath = "Audio/" + managed.file.getFileName();
    return !cancelled.load() && OttoMaterialIO::saveDocument(manifest, doc, error);
}

// Collection slices retain their original source clock. Original recordings
// can have overlapping annotation alternatives, but a phrase is one layer.
inline bool phraseFromDraft(const Draft& draft, ProjectData& phrase, juce::String& error)
{
    const auto& source = draft.evidence.source;
    if (!unchanged(source, error)) return false;
    std::vector<juce::String> selected;
    double previous = draft.evidence.begin;
    for (const auto& row : draft.variant.rows)
    {
        if (row.regionStartSeconds < previous - 1.e-9)
            return reject(error, "Choose one ordered layer without overlapping alternatives");
        previous = row.regionEndSeconds;
        selected.push_back(row.materialRegionId);
    }
    ProjectModel model;
    const auto track = model.addTypedTrack(TrackType::hachi, "Material");
    if (model.addMaterialPronunciations(source.file, draft.variant.rows, selected, 0., track, error).isEmpty()) return false;
    phrase = model.snapshot();
    for (auto& clip : phrase.tracks.front().clips)
    {
        clip.materialSourceFingerprint = source.sha;
        for (auto& part : clip.parts) part.materialSourceFingerprint = source.sha;
    }
    return true;
}
}
