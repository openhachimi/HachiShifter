#include "CommunityDatasetIO.h"
#include "CvvcPosition.h"
#include "PronunciationTiming.h"
#include "NativeDatasetAnnotation.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <set>

namespace hachi
{
namespace
{
using IO = CommunityDatasetIO;
using juce::File;
using juce::String;
using juce::StringArray;
bool fail(IO::Report& report, const String& error) { report.errors.add(error); return false; }
bool stop(IO::Report& report, const IO::Cancel& cancel)
{ if (cancel && cancel()) { report.cancelled = true; return true; } return false; }
String pathKey(const File& file)
{
    auto value = file.getFullPathName().replaceCharacter('\\', '/');
#if JUCE_WINDOWS
    value = value.toLowerCase();
#endif
    return value;
}
String digest(const String& value)
{ return juce::SHA256(value.toRawUTF8(), value.getNumBytesAsUTF8()).toHexString(); }
StringArray words(const String& text)
{ auto result = StringArray::fromTokens(text, " \t\r\n", ""); result.removeEmptyStrings(); return result; }
bool special(const String& token) { return token == "SP" || token == "AP" || token == "EP" || token == "GS" || token == "cl"; }
bool barrier(const String& token, const IO::Dictionary& dictionary)
{ return special(token) || dictionary.special.contains(token); }
String eventKind(const String& token)
{
    if (token == "SP") return "silence";
    if (token == "AP") return "declared-aspiration";
    if (token == "cl") return "geminate-closure";
    return "declared-special"; // EP/GS identity is intentionally NOT guessed
}
bool number(const String& text, double& value)
{
    const auto trimmed = text.trim();
    if (trimmed.isEmpty()) return false;
    auto* begin = trimmed.toRawUTF8(); char* end = nullptr;
    value = std::strtod(begin, &end);
    return end != begin && *end == 0 && std::isfinite(value) && value >= 0;
}
bool relativeName(const String& value)
{
    if (value.isEmpty() || value != value.trim() || value.containsAnyOf(":\\\r\n")
        || value.startsWithChar('/') || value.endsWithChar('/') || value.contains("//") || File::isAbsolutePath(value)) return false;
    const auto parts = StringArray::fromTokens(value, "/", "");
    for (const auto& part : parts) if (part.isEmpty() || part == "." || part == "..") return false;
    return true;
}
bool utf8(const File& file, String& text, String& fingerprint, IO::Report& report, juce::MemoryBlock* raw = nullptr)
{
    if (!file.existsAsFile() || file.getSize() > 8 * 1024 * 1024)
        return fail(report, "Missing or oversized UTF-8 metadata: " + file.getFullPathName());
    juce::MemoryBlock bytes; String error;
    if (!NativeDatasetAnnotation::readBounded(file, bytes, 8u * 1024u * 1024u, error)) return fail(report, error);
    const auto* data = static_cast<const char*>(bytes.getData());
    const auto size = static_cast<int>(bytes.getSize());
    for (int i = 0; i < size; ++i) if (data[i] == 0) return fail(report, "NUL in metadata: " + file.getFullPathName());
    if (size > 0 && !juce::CharPointer_UTF8::isValidString(data, size)) return fail(report, "Invalid UTF-8 metadata: " + file.getFullPathName());
    fingerprint = juce::SHA256(bytes).toHexString();
    const int bom = size >= 3 && static_cast<unsigned char>(data[0]) == 0xef
        && static_cast<unsigned char>(data[1]) == 0xbb && static_cast<unsigned char>(data[2]) == 0xbf ? 3 : 0;
    text = size > bom ? String::fromUTF8(data + bom, size - bom) : String();
    if (raw) *raw = std::move(bytes);
    return true;
}
// Strict comma RFC4180, including embedded newlines and doubled quotes. There
// is no reuse of classic OTO's permissive, line-based CSV parser here.
bool csv(const String& text, std::vector<StringArray>& records, IO::Report& report, const IO::Cancel& cancel)
{
    StringArray row; String field;
    bool quoted = false, closed = false, started = false;
    const auto flushField = [&]() { row.add(field); field.clear(); closed = started = false; };
    const auto flushRow = [&]()
    {
        flushField();
        if (!(row.size() == 1 && row[0].isEmpty())) records.push_back(row);
        row.clear();
    };
    size_t characters = 0;
    for (auto cursor = text.getCharPointer(); !cursor.isEmpty();)
    {
        if ((characters++ & 4095) == 0 && stop(report, cancel)) return false;
        const auto ch = cursor.getAndAdvance();
        if (quoted)
        {
            if (ch == '"')
            {
                if (*cursor == '"') { field += '"'; ++cursor; }
                else { quoted = false; closed = true; }
            }
            else field += ch;
            continue;
        }
        if (ch == ',') { flushField(); continue; }
        if (ch == '\n' || ch == '\r')
        {
            flushRow();
            if (ch == '\r' && *cursor == '\n') ++cursor;
            continue;
        }
        if (closed) return fail(report, "Unexpected text after closing CSV quote");
        if (ch == '"')
        {
            if (started || field.isNotEmpty()) return fail(report, "CSV quote must begin a field");
            quoted = true; started = true;
        }
        else { field += ch; started = true; }
    }
    if (quoted) return fail(report, "Unterminated CSV quoted field");
    if (started || closed || !row.isEmpty()) flushRow();
    return true;
}
bool currentInputs(const IO::Dataset& dataset, const IO::Dictionary& dictionary,
                   IO::Report& report, const IO::Cancel& cancel, const StringArray& excluded)
{
    if (stop(report, cancel)) return false;
    if (!dataset.csv.existsAsFile() || juce::SHA256(dataset.csv).toHexString() != dataset.csvFingerprint)
        return fail(report, "Dataset CSV changed; reload before importing");
    for (const auto& source : dataset.sourceFiles)
        if (!source.file.existsAsFile() || juce::SHA256(source.file).toHexString() != source.fingerprint)
            return fail(report, "Dataset source CSV changed; reload before importing");
    if (dictionary.file != File{} && (!dictionary.file.existsAsFile()
        || juce::SHA256(dictionary.file).toHexString() != dictionary.fingerprint))
        return fail(report, "Dictionary changed; reload before importing");
    for (const auto& recording : dataset.recordings)
    {
        if (excluded.contains(recording.name)) continue;
        if (stop(report, cancel)) return false;
        if (!recording.audio.existsAsFile() || recording.audioFingerprint.isEmpty()
            || juce::SHA256(recording.audio).toHexString() != recording.audioFingerprint)
            return fail(report, "Dataset recording changed: " + recording.audio.getFullPathName());
    }
    return true;
}
struct Span
{
    int first = 0, count = 0, nucleus = 0;
    String alias; StringArray additional;
    bool silence = false, breath = false, standaloneConsonant = false;
};
String sequence(const IO::Recording& recording, int first, int count)
{
    StringArray values;
    for (int i = 0; i < count; ++i) values.add(recording.phones[static_cast<std::size_t>(first + i)].symbol);
    return values.joinIntoString(" ");
}
bool sourceEnd(const IO::Recording& recording, IO::Report& report, int& tail)
{
    tail = -1; const auto policy = recording.sourceEndPolicy; const auto maximum = recording.maximumTailProjectionSeconds;
    if ((policy != IO::SourceEndPolicy::strict && policy != IO::SourceEndPolicy::retainRawProjectPlayback)
        || !std::isfinite(maximum) || maximum <= 0 || maximum > .010
        || !std::isfinite(recording.physicalDuration) || recording.physicalDuration <= 0 || recording.phones.empty())
        return fail(report, "Invalid physical-end source policy or recording bounds: " + recording.name);
    const auto rawEnd = recording.phones.back().end;
    if (!std::isfinite(rawEnd)) return fail(report, "Invalid raw source end: " + recording.name);
    if (rawEnd <= recording.physicalDuration + 1.e-9) return true;
    if (policy == IO::SourceEndPolicy::strict)
        return fail(report, "Phoneme timing exceeds physical audio end (no clamping): " + recording.name);
    if (rawEnd - recording.physicalDuration > maximum + 1.e-9)
        return fail(report, "Phoneme timing exceeds the explicit 10ms-or-smaller playback projection bound: " + recording.name);
    double previous = 0;
    for (std::size_t i = 0; i < recording.phones.size(); ++i)
    {
        const auto& p = recording.phones[i]; double duration = 0;
        if (!std::isfinite(p.start) || !std::isfinite(p.end) || p.start < 0 || p.end < p.start
            || std::abs(p.start - previous) > 1.e-9 || !number(p.durationText, duration)
            || std::abs(p.end - p.start - duration) > 1.e-9) return fail(report, "Invalid raw timeline in physical-end retention: " + recording.name);
        if (p.end > recording.physicalDuration + 1.e-9)
        {
            if (p.end > p.start)
            {
                if (tail >= 0 || p.start >= recording.physicalDuration - 1.e-9)
                    return fail(report, "Physical-end retention permits only one final positive phone with real PCM support: " + recording.name);
                tail = static_cast<int>(i);
            }
            else if (tail < 0 || !special(p.symbol)) return fail(report, "Only declared zero events may follow a projected source tail: " + recording.name);
        }
        previous = p.end;
    }
    if (tail < 0) return fail(report, "Missing terminal projection phone: " + recording.name);
    return true;
}
juce::var strings(const StringArray& values)
{ juce::Array<juce::var> result; for (const auto& value : values) result.add(value); return result; }
juce::var sourceProvenance(const IO::Dataset& dataset, const IO::Dictionary& dictionary)
{
    using namespace NativeDatasetAnnotation;
    auto result = object(); put(result, "schema", "hachi.ds-provenance.v1");
    put(result, "selectedCSV", dataset.csv.getRelativePathFrom(dataset.root).replaceCharacter('\\', '/'));
    juce::Array<juce::var> files;
    for (const auto& source : dataset.sourceFiles)
    {
        auto file = object(); put(file, "path", source.file.getRelativePathFrom(dataset.root).replaceCharacter('\\', '/'));
        put(file, "sha256", source.fingerprint);
        put(file, "base64", juce::Base64::toBase64(source.bytes.getData(), source.bytes.getSize())); files.add(file);
    }
    put(result, "csvFiles", files);
    auto dict = object(); put(dict, "path", dictionary.file == File{} ? String()
        : (dictionary.file.isAChildOf(dataset.root) ? dictionary.file.getRelativePathFrom(dataset.root).replaceCharacter('\\', '/') : dictionary.file.getFullPathName()));
    put(dict, "sha256", dictionary.fingerprint);
    put(dict, "base64", juce::Base64::toBase64(dictionary.rawBytes.getData(), dictionary.rawBytes.getSize()));
    if (!dictionary.json.isVoid()) put(dict, "json", dictionary.json.clone());
    put(result, "dictionary", dict);
    auto inventory = object(); put(inventory, "vowels", strings(dictionary.vowels));
    put(inventory, "consonants", strings(dictionary.consonants)); put(inventory, "special", strings(dictionary.special));
    put(result, "inventories", inventory); return result;
}
juce::var sourceAnnotation(const IO::Recording& recording, const IO::Dictionary& dictionary,
                           const IO::PlannedAudio& planned, const std::vector<Span>& spans, const File& root,
                           const juce::Array<juce::var>& transitionFacts = {})
{
    using namespace NativeDatasetAnnotation;
    auto result = object(); put(result, "schema", "hachi.ds-source.v1");
    put(result, "recording", recording.audio.getRelativePathFrom(root).replaceCharacter('\\', '/'));
    put(result, "name", recording.name); put(result, "audioSHA", recording.audioFingerprint);
    put(result, "physicalDuration", recording.physicalDuration);
    juce::var projection; juce::Array<juce::var> projectedRows;
    if (!recording.phones.empty() && recording.phones.back().end > recording.physicalDuration + 1.e-9)
    {
        projection = object(); put(projection, "schema", "hachi.ds-physical-end.v1"); put(projection, "policy", "retainRawProjectPlayback");
        put(projection, "maximumOverrunSeconds", recording.maximumTailProjectionSeconds);
        put(projection, "rawEndSeconds", recording.phones.back().end); put(projection, "physicalEndSeconds", recording.physicalDuration);
        put(projection, "audioSHA", recording.audioFingerprint);
        for (std::size_t i = 0; i < recording.phones.size(); ++i)
            if (recording.phones[i].end > recording.physicalDuration + 1.e-9 && recording.phones[i].end > recording.phones[i].start)
            { put(projection, "tailPhoneIndex", static_cast<int>(i)); break; }
    }
    juce::Array<juce::var> phones, notes, syllables, declaredConsonants, counts, wordSpans;
    for (const auto& phone : recording.phones)
    {
        auto item = object(); put(item, "symbol", phone.symbol); put(item, "start", phone.start); put(item, "end", phone.end);
        put(item, "durationText", phone.durationText);
        if (barrier(phone.symbol, dictionary)) put(item, "eventKind", eventKind(phone.symbol));
        phones.add(item);
    }
    for (const auto& note : recording.notes)
    {
        auto item = object(); put(item, "token", note.token); put(item, "start", note.start); put(item, "end", note.end);
        put(item, "slur", note.slur); notes.add(item);
    }
    for (size_t i = 0; i < planned.rows.size() && i < spans.size(); ++i)
    {
        const auto& span = spans[i];
        const auto rawEnd = recording.phones[static_cast<size_t>(span.first + span.count - 1)].end;
        if (!projection.isVoid() && rawEnd > recording.physicalDuration + 1.e-9)
        {
            auto approved = object(); put(approved, "rowId", planned.rows[i].materialRegionId);
            put(approved, "firstPhone", span.first); put(approved, "phoneCount", span.count);
            put(approved, "rawEndSeconds", rawEnd); put(approved, "playbackEndSeconds", planned.rows[i].regionEndSeconds);
            put(approved, "risk", "physical_end_projection"); projectedRows.add(approved);
        }
        if (barrier(recording.phones[static_cast<size_t>(span.first)].symbol, dictionary)) continue;
        auto item = object(); put(item, "rowId", planned.rows[i].materialRegionId); put(item, "alias", span.alias);
        put(item, "firstPhone", span.first); put(item, "phoneCount", span.count);
        if (span.standaloneConsonant)
        { put(item, "role", "consonant"); declaredConsonants.add(item); }
        else { put(item, "nucleusOffset", span.nucleus); syllables.add(item); }
    }
    int firstPhone = 0;
    for (const auto count : recording.wordPhoneCounts)
    {
        counts.add(count); auto item = object(); put(item, "firstPhone", firstPhone); put(item, "phoneCount", count);
        wordSpans.add(item); firstPhone += count;
    }
    auto fields = object();
    for (const auto& field : recording.fields) fields.getDynamicObject()->setProperty(juce::Identifier(field.first), field.second);
    put(result, "phones", phones); put(result, "notes", notes); put(result, "syllables", syllables);
    if (!declaredConsonants.isEmpty()) put(result, "declaredConsonants", declaredConsonants);
    // Exact phone-index witnesses, rechecked against raw phones by the index.
    // Never infer bridge identity from an alias or a confidence score.
    if (!transitionFacts.isEmpty()) put(result, "viewRows", transitionFacts);
    put(result, "wordPhoneCounts", counts); put(result, "words", wordSpans); put(result, "fields", fields);
    if (!projection.isVoid()) { put(projection, "rows", projectedRows); put(result, "playbackProjection", projection); }
    return result;
}
}

bool IO::read(const File& root, Dataset& output, Report& report, Cancel cancel, SourceEndPolicy policy, double maximumTailProjectionSeconds)
{
    report = {};
    if (!root.isDirectory()) return fail(report, "Dataset root is not a directory: " + root.getFullPathName());
    if ((policy != SourceEndPolicy::strict && policy != SourceEndPolicy::retainRawProjectPlayback)
        || !std::isfinite(maximumTailProjectionSeconds) || maximumTailProjectionSeconds <= 0 || maximumTailProjectionSeconds > .010)
        return fail(report, "Physical-end retention requires an explicit valid policy and a bound no larger than 10ms");
    Dataset dataset; dataset.root = root; dataset.csv = root.getChildFile("transcriptions.csv");
    dataset.sourceEndPolicy = policy; dataset.maximumTailProjectionSeconds = maximumTailProjectionSeconds;
    String text; SourceFile original; original.file = dataset.csv;
    if (!utf8(original.file, text, original.fingerprint, report, &original.bytes)) return false;
    dataset.csvFingerprint = original.fingerprint;
    dataset.sourceFiles.push_back(std::move(original));
    std::vector<StringArray> records;
    if (!csv(text, records, report, cancel)) return false;
    if (records.empty()) return fail(report, "Empty transcriptions.csv");
    const auto midi = root.getChildFile("transcriptions-midi.csv");
    if (midi.exists())
    {
        SourceFile source; source.file = midi;
        if (!utf8(midi, text, source.fingerprint, report, &source.bytes)) return false;
        std::vector<StringArray> preferred;
        if (!csv(text, preferred, report, cancel) || preferred.empty()) return fail(report, "Empty/invalid MIDI CSV");
        const auto phoneColumns = [&](const std::vector<StringArray>& rows, std::map<String, StringArray>& values) {
            std::map<String, int> header;
            for (int i = 0; i < rows.front().size(); ++i)
                if (rows.front()[i].isEmpty() || !header.emplace(rows.front()[i], i).second) return false;
            for (const auto* key : {"name", "ph_seq", "ph_dur", "ph_num"}) if (!header.count(key)) return false;
            for (size_t i = 1; i < rows.size(); ++i)
            {
                if (rows[i].size() != rows.front().size()) return false;
                StringArray phones;
                for (const auto* key : {"ph_seq", "ph_dur", "ph_num"}) phones.add(rows[i][header[key]]);
                if (!values.emplace(rows[i][header["name"]], phones).second) return false;
            }
            return true;
        };
        std::map<String, StringArray> originalPhones, midiPhones;
        if (!phoneColumns(records, originalPhones) || !phoneColumns(preferred, midiPhones) || originalPhones != midiPhones)
            return fail(report, "MIDI CSV must exactly match original CSV name/ph_seq/ph_dur/ph_num fields");
        records = std::move(preferred); dataset.csv = midi; dataset.csvFingerprint = source.fingerprint;
        dataset.sourceFiles.push_back(std::move(source));
        report.warnings.add("MIDI CSV notes selected after exact original phone-column verification; both original byte streams retained");
    }
    std::map<String, int> columns;
    for (int i = 0; i < records.front().size(); ++i)
        if (records.front()[i].isEmpty() || !columns.emplace(records.front()[i], i).second)
            return fail(report, "Empty or duplicate CSV header");
    for (const auto* required : {"name", "ph_seq", "ph_dur"})
        if (!columns.count(required)) return fail(report, "Missing community CSV column: " + String(required)
            + "; original DiffSinger text and DS-only fallback are not imported");
    std::set<String> names, audioPaths;
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    for (std::size_t r = 1; r < records.size(); ++r)
    {
        if (stop(report, cancel)) return false;
        const auto& fields = records[r];
        if (fields.size() != records.front().size()) return fail(report, "CSV column count mismatch at record " + String(static_cast<int>(r + 1)));
        const auto field = [&](const char* column)
        { const auto found = columns.find(column); return found == columns.end() ? String() : fields[found->second]; };
        Recording recording; recording.name = field("name");
        recording.sourceEndPolicy = policy; recording.maximumTailProjectionSeconds = maximumTailProjectionSeconds;
        if (!relativeName(recording.name) || !names.insert(recording.name).second)
            return fail(report, "Unsafe or duplicate recording name: " + recording.name);
        const auto wav = root.getChildFile("wavs/" + recording.name + ".wav");
        const auto flac = root.getChildFile("wavs/" + recording.name + ".flac");
        recording.audio = wav.existsAsFile() ? wav : flac;
        if (!recording.audio.existsAsFile() || !recording.audio.isAChildOf(root)
            || !audioPaths.insert(pathKey(recording.audio)).second)
            return fail(report, "Missing or duplicate WAV/FLAC for recording: " + recording.name);
        if (wav.existsAsFile() && flac.existsAsFile()) report.warnings.add("WAV takes precedence over FLAC: " + recording.name);
        const auto phonemes = words(field("ph_seq")), durations = words(field("ph_dur"));
        if (phonemes.isEmpty() || phonemes.size() != durations.size()) return fail(report, "ph_seq/ph_dur length mismatch: " + recording.name);
        double position = 0;
        for (int i = 0; i < phonemes.size(); ++i)
        {
            double duration = 0;
            if (!number(durations[i], duration) || !std::isfinite(position + duration))
                return fail(report, "Invalid phoneme duration: " + recording.name);
            recording.phones.push_back({phonemes[i], position, position + duration, durations[i]}); position += duration;
        }
        if (position <= 0) return fail(report, "Zero-length recording annotation: " + recording.name);
        const auto counts = words(field("ph_num"));
        juce::int64 countTotal = 0;
        for (const auto& token : counts)
        {
            double count = 0;
            if (!number(token, count) || count < 1 || count > phonemes.size() || count != std::floor(count))
                return fail(report, "Invalid ph_num word count: " + recording.name);
            countTotal += static_cast<int>(count); recording.wordPhoneCounts.push_back(static_cast<int>(count));
        }
        if (!counts.isEmpty() && countTotal != phonemes.size()) return fail(report, "ph_num does not cover ph_seq: " + recording.name);
        const auto notes = words(field("note_seq")), noteDurations = words(field("note_dur"));
        const auto glides = words(field("note_glide"));
        const auto slurs = words(columns.count("note_slur") ? field("note_slur") : field("note_glide"));
        if (notes.size() != noteDurations.size() || (!glides.isEmpty() && glides.size() != notes.size())
            || (!slurs.isEmpty() && slurs.size() != notes.size()))
            return fail(report, "note_seq/note_dur/note_slur/note_glide length mismatch: " + recording.name);
        double notePosition = 0;
        for (int i = 0; i < notes.size(); ++i)
        {
            double duration = 0;
            if (!number(noteDurations[i], duration) || !std::isfinite(notePosition + duration))
                return fail(report, "Invalid note duration: " + recording.name);
            recording.notes.push_back({notes[i], glides.isEmpty() ? String() : glides[i], notePosition, notePosition + duration,
                                       slurs.isEmpty() ? String() : slurs[i]});
            notePosition += duration;
        }
        if (!notes.isEmpty()) report.warnings.add("Score notes retained as dataset metadata, NOT target pitch or measured F0: " + recording.name);
        for (const auto& [name, index] : columns)
        {
            recording.fields.emplace(name, fields[index]);
            if (name != "name" && name != "ph_seq" && name != "ph_dur" && name != "ph_num"
                && name != "note_seq" && name != "note_dur" && name != "note_glide" && name != "note_slur")
                recording.extraFields.emplace(name, fields[index]);
        }
        const auto audioSize = recording.audio.getSize(); const auto audioModified = recording.audio.getLastModificationTime();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(recording.audio));
        if (!reader || !std::isfinite(reader->sampleRate) || reader->sampleRate <= 0 || reader->lengthInSamples <= 0 || reader->numChannels == 0)
            return fail(report, "Unreadable recording header: " + recording.audio.getFullPathName());
        recording.physicalDuration = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
        int projectedTail = -1; if (!sourceEnd(recording, report, projectedTail)) return false;
        if (projectedTail >= 0) report.warnings.add("Raw source timing retained beyond physical EOF by "
            + String(position - recording.physicalDuration, 9) + " seconds; only native playback ends may be projected: " + recording.name);
        if (recording.physicalDuration - position > 1.0 / reader->sampleRate)
            report.warnings.add("Unannotated trailing audio stays outside imported pronunciation ranges: " + recording.name);
        if (!notes.isEmpty() && std::abs(notePosition - position) > 1.0 / reader->sampleRate)
            report.warnings.add("Note and phoneme totals differ; score metadata is retained without retiming audio: " + recording.name);
        recording.audioFingerprint = juce::SHA256(recording.audio).toHexString();
        if (recording.audio.getSize() != audioSize || recording.audio.getLastModificationTime() != audioModified)
            return fail(report, "Recording changed between physical-header and source-SHA validation: " + recording.name);
        dataset.recordings.push_back(std::move(recording));
    }
    if (dataset.recordings.empty()) return fail(report, "Dataset has no recording rows");
    report.recordings = static_cast<int>(dataset.recordings.size());
    output = std::move(dataset);
    return true;
}

bool IO::readTwoPartDictionary(const File& file, Dictionary& output, Report& report, Cancel cancel)
{
    report = {}; Dictionary dictionary; dictionary.file = file;
    String text;
    if (!utf8(file, text, dictionary.fingerprint, report, &dictionary.rawBytes)) return false;
    std::set<String> aliases, vowels, consonants;
    vowels.insert("SP"); vowels.insert("AP");
    for (const auto& line : StringArray::fromLines(text))
    {
        if (stop(report, cancel)) return false;
        if (line.trim().isEmpty()) continue;
        const auto tab = line.indexOfChar('\t');
        if (tab <= 0 || line.indexOfChar(tab + 1, '\t') >= 0) return fail(report, "Dictionary requires alias<TAB>phones");
        Rule rule; rule.alias = line.substring(0, tab); rule.phones = words(line.substring(tab + 1));
        if (rule.alias != rule.alias.trim() || !aliases.insert(rule.alias).second || rule.phones.isEmpty() || rule.phones.size() > 2)
            return fail(report, "Not an unambiguous declared two-part dictionary: " + rule.alias);
        rule.nucleusOffset = rule.phones.size() - 1;
        vowels.insert(rule.phones[rule.nucleusOffset]);
        if (rule.nucleusOffset == 1) consonants.insert(rule.phones[0]);
        dictionary.rules.push_back(std::move(rule));
    }
    for (const auto& token : consonants) if (vowels.count(token)) return fail(report, "Conflicting declared dictionary C/V inventory: " + token);
    if (dictionary.rules.empty()) return fail(report, "Empty declared dictionary");
    for (const auto& token : vowels) dictionary.vowels.add(token);
    for (const auto& token : consonants) dictionary.consonants.add(token);
    dictionary.special.add("SP"); dictionary.special.add("AP");
    output = std::move(dictionary);
    return true;
}

bool IO::readDictionary(const File& file, Dictionary& output, Report& report, Cancel cancel)
{
    if (!file.hasFileExtension("json")) return readTwoPartDictionary(file, output, report, cancel);
    report = {}; Dictionary dictionary; dictionary.file = file; String text, error;
    if (!utf8(file, text, dictionary.fingerprint, report, &dictionary.rawBytes)) return false;
    if (!NativeDatasetAnnotation::parseObject(text, dictionary.json, error)) return fail(report, error);
    const auto inventory = [&](const char* key, StringArray& result) {
        const auto* array = dictionary.json[key].getArray();
        if (!array) return fail(report, "Dictionary inventory must be a string array: " + String(key));
        for (const auto& item : *array)
        {
            if (!item.isString() || item.toString().isEmpty() || words(item.toString()).size() != 1
                || item.toString() != item.toString().trim() || result.contains(item.toString()))
                return fail(report, "Invalid/duplicate dictionary inventory: " + String(key));
            result.add(item.toString());
        }
        return true;
    };
    if (!inventory("vowels", dictionary.vowels) || !inventory("consonants", dictionary.consonants)
        || !inventory("special", dictionary.special)) return false;
    // custom is a phone inventory annotation, NEVER an alias/syllable table.
    if (dictionary.json.hasProperty("custom"))
    {
        auto* custom = dictionary.json["custom"].getDynamicObject();
        if (!custom) return fail(report, "Dictionary custom must be an object");
        for (const auto& p : custom->getProperties())
        {
            const auto symbol = p.name.toString(), type = p.value["type"].toString();
            if (type == "vowel") dictionary.vowels.addIfNotAlreadyThere(symbol);
            else if (type == "consonant") dictionary.consonants.addIfNotAlreadyThere(symbol);
        }
    }
    for (const auto& token : dictionary.vowels)
        if (dictionary.consonants.contains(token)) return fail(report, "Conflicting dictionary C/V inventory: " + token);
    auto* syllables = dictionary.json["syllables"].getDynamicObject();
    if (!syllables) return fail(report, "Dictionary syllables must be an ordered alias object");
    for (const auto& property : syllables->getProperties())
    {
        if (stop(report, cancel)) return false;
        Rule rule; rule.alias = property.name.toString(); const auto& value = property.value;
        if (rule.alias.isEmpty() || rule.alias != rule.alias.trim()) return fail(report, "Invalid dictionary alias");
        const auto& phones = value.getDynamicObject() ? value["phones"] : value;
        if (auto* list = phones.getArray())
        {
            for (const auto& phone : *list)
            {
                if (!phone.isString() || phone.toString().isEmpty() || words(phone.toString()).size() != 1
                    || phone.toString() != phone.toString().trim()) return fail(report, "Invalid dictionary phone: " + rule.alias);
                rule.phones.add(phone.toString());
            }
        }
        else if (phones.isString()) rule.phones = words(phones.toString());
        else return fail(report, "Dictionary rule phones must be an array/string: " + rule.alias);
        if (rule.phones.isEmpty()) return fail(report, "Empty dictionary rule: " + rule.alias);
        int nuclei = 0;
        for (int i = 0; i < rule.phones.size(); ++i)
        {
            const auto& phone = rule.phones[i];
            if (dictionary.vowels.contains(phone)) { ++nuclei; rule.nucleusOffset = i; }
            else if (!dictionary.consonants.contains(phone) && !barrier(phone, dictionary))
                return fail(report, "Dictionary phone lacks declared inventory: " + phone);
        }
        if (value.getDynamicObject() && value.hasProperty("nucleusOffset"))
        {
            const auto& offset = value["nucleusOffset"];
            const auto integer = static_cast<juce::int64>(offset);
            if (!(offset.isInt() || offset.isInt64()) || integer < 0 || integer >= rule.phones.size()
                || !dictionary.vowels.contains(rule.phones[static_cast<int>(integer)]))
                return fail(report, "Invalid explicit dictionary nucleus: " + rule.alias);
            rule.nucleusOffset = static_cast<int>(integer);
        }
        else if (nuclei != 1 && !(rule.phones.size() == 1 && barrier(rule.phones[0], dictionary)))
            return fail(report, "Multi/zero-nucleus rule requires explicit nucleusOffset: " + rule.alias);
        dictionary.rules.push_back(std::move(rule));
    }
    if (dictionary.rules.empty()) return fail(report, "Empty dictionary syllables");
    dictionary.canonicalOrder = true; output = std::move(dictionary); return true;
}

bool IO::autoSelections(const Dataset& dataset, const Dictionary& dictionary, const Options& options,
                        std::vector<Selection>& output, Report& report, Cancel cancel)
{
    report = {}; std::vector<Selection> result;
    if (dictionary.rules.empty()) return fail(report, "Explicit syllable spans or a declared dictionary required");
    bool selectedAny = false;
    for (const auto& recording : dataset.recordings)
    {
        if (options.excludedRecordingNames.contains(recording.name)) continue;
        selectedAny = true;
        const int size = static_cast<int>(recording.phones.size());
        std::vector<int> ways(static_cast<size_t>(size + 1), 0), next(static_cast<size_t>(size), -1);
        std::vector<std::vector<const Rule*>> candidates(static_cast<size_t>(size));
        std::vector<bool> standalone(static_cast<size_t>(size), false);
        ways.back() = 1;
        for (int i = size - 1; i >= 0; --i)
        {
            if (stop(report, cancel)) return false;
            if (barrier(recording.phones[static_cast<size_t>(i)].symbol, dictionary))
            { ways[static_cast<size_t>(i)] = ways[static_cast<size_t>(i + 1)]; next[static_cast<size_t>(i)] = i + 1; continue; }
            std::map<String, std::vector<const Rule*>> matches;
            for (const auto& rule : dictionary.rules)
            {
                const int count = rule.phones.size();
                if (count <= 0 || i + count > size || rule.nucleusOffset < 0 || rule.nucleusOffset >= count) continue;
                bool match = true;
                for (int p = 0; p < count; ++p)
                    if (barrier(recording.phones[static_cast<size_t>(i + p)].symbol, dictionary)
                        || rule.phones[p] != recording.phones[static_cast<size_t>(i + p)].symbol) { match = false; break; }
                if (match) matches[rule.phones.joinIntoString(" ") + "|" + String(rule.nucleusOffset)].push_back(&rule);
            }
            // A declared raw C is legitimate even without a following vowel.
            // Only add this edge when NO complete ordinary rule matches here;
            // never turn every ka into the extra competing partition k + a.
            if (matches.empty() && dictionary.consonants.contains(recording.phones[static_cast<size_t>(i)].symbol))
            {
                standalone[static_cast<size_t>(i)] = true;
                ways[static_cast<size_t>(i)] = ways[static_cast<size_t>(i + 1)]; next[static_cast<size_t>(i)] = i + 1;
            }
            for (const auto& entry : matches)
            {
                const auto& rules = entry.second; const int end = i + rules.front()->phones.size();
                if (!ways[static_cast<size_t>(end)]) continue;
                ways[static_cast<size_t>(i)] = std::min(2, ways[static_cast<size_t>(i)] + ways[static_cast<size_t>(end)]);
                next[static_cast<size_t>(i)] = end; candidates[static_cast<size_t>(i)] = rules;
            }
        }
        if (ways.front() != 1)
        {
            StringArray uncovered;
            for (int i = 0; i < size; ++i)
            {
                const auto& token = recording.phones[static_cast<size_t>(i)].symbol;
                if (barrier(token, dictionary)) continue;
                bool known = false;
                for (const auto& rule : dictionary.rules) known |= rule.phones.contains(token);
                if (!known) uncovered.addIfNotAlreadyThere(token);
            }
            return fail(report, "No unique syllable segmentation; explicit phone spans/aliases required: " + recording.name
                + (uncovered.isEmpty() ? String() : " / unknown phone gaps: " + uncovered.joinIntoString(" ")));
        }
        for (int i = 0; i < size;)
        {
            if (barrier(recording.phones[static_cast<size_t>(i)].symbol, dictionary)) { ++i; continue; }
            if (standalone[static_cast<size_t>(i)])
            {
                Selection selection; selection.recordingName = recording.name; selection.alias = recording.phones[static_cast<size_t>(i)].symbol;
                selection.firstPhone = i; selection.phoneCount = 1; selection.nucleusOffset = -1; selection.standaloneConsonant = true;
                report.warnings.add("Declared standalone consonant retained without inventing a vowel nucleus: " + recording.name
                    + " / phone[" + String(i) + "]=" + selection.alias);
                result.push_back(std::move(selection)); ++i; continue;
            }
            const auto& rules = candidates[static_cast<size_t>(i)];
            String alias = rules.front()->alias;
            const auto chosen = options.primaryAliases.find(rules.front()->phones.joinIntoString(" "));
            if (chosen != options.primaryAliases.end())
            {
                alias = chosen->second;
                if (std::none_of(rules.begin(), rules.end(), [&](const auto* rule) { return rule->alias == alias; }))
                    return fail(report, "Chosen alias is not declared by the dictionary: " + alias);
                if (rules.size() > 1) report.warnings.add("Same-phone aliases use explicit primary choice: " + recording.name + " / " + alias);
            }
            else if (rules.size() > 1)
            {
                if (!dictionary.canonicalOrder) return fail(report, "Multiple dictionary aliases need an explicit primary choice: " + recording.name);
                report.warnings.add("Same-phone aliases use dictionary canonical order: " + recording.name + " / " + alias);
            }
            Selection selection; selection.recordingName = recording.name; selection.alias = alias;
            selection.firstPhone = i; selection.phoneCount = next[static_cast<size_t>(i)] - i;
            selection.nucleusOffset = rules.front()->nucleusOffset;
            for (const auto* rule : rules) if (rule->alias != alias) selection.additionalAliases.add(rule->alias);
            result.push_back(std::move(selection)); i = next[static_cast<size_t>(i)];
        }
    }
    if (!selectedAny) return fail(report, "No dataset recordings selected");
    output = std::move(result); return true;
}

bool IO::planImport(const Dataset& dataset, const Dictionary& dictionary, const std::vector<Selection>& selections,
                    const Options& options, Plan& output, Report& report, Cancel cancel)
{
    report = {};
    if (!options.confirmNucleusAsAlignmentAndConsonant)
        return fail(report, "Explicit confirmation of P=C=selected nucleus onset is required; CSV has no author P/C markers");
    for (const auto& excluded : options.excludedRecordingNames)
        if (std::none_of(dataset.recordings.begin(), dataset.recordings.end(), [&](const auto& recording) { return recording.name == excluded; }))
            return fail(report, "Excluded recording name is not in the dataset: " + excluded);
    if (std::none_of(dataset.recordings.begin(), dataset.recordings.end(), [&](const auto& recording) { return !options.excludedRecordingNames.contains(recording.name); }))
        return fail(report, "No dataset recordings selected");
    if (!currentInputs(dataset, dictionary, report, cancel, options.excludedRecordingNames)) return false;
    Plan plan; plan.dataset = dataset; plan.dictionary = dictionary; plan.manifest = dataset.root.getChildFile("otto.ini");
    plan.excludedRecordingNames = options.excludedRecordingNames;
    if (plan.manifest.exists())
    {
        String error;
        if (!OttoMaterialIO::loadDocument(plan.manifest, plan.document, error)) return fail(report, error);
    }
    plan.document.sourceProvenance = sourceProvenance(dataset, dictionary);
    std::set<String> selectedNames;
    for (const auto& selected : selections) selectedNames.insert(selected.recordingName);
    std::set<String> recordingNames;
    for (const auto& recording : dataset.recordings) recordingNames.insert(recording.name);
    for (const auto& name : selectedNames) if (!recordingNames.count(name)) return fail(report, "Selection refers to unknown dataset recording: " + name);
    std::vector<OttoMaterialIO::AudioReplacement> replacements; replacements.reserve(dataset.recordings.size());
    // Per-recording CVVC transition buffer; appended only after the annotation
    // writer has walked the span rows.
    std::vector<SampleRegionSetting> cvvcTransitionsForRecording;
    for (const auto& recording : dataset.recordings)
    {
        if (options.excludedRecordingNames.contains(recording.name)) continue;
        if (stop(report, cancel)) return false;
        if (recording.sourceEndPolicy != dataset.sourceEndPolicy || recording.maximumTailProjectionSeconds != dataset.maximumTailProjectionSeconds)
            return fail(report, "Recording physical-end authorization differs from the dataset read policy: " + recording.name);
        int projectedTail = -1; if (!sourceEnd(recording, report, projectedTail)) return false;
        std::vector<Span> spans;        if (selectedNames.count(recording.name))
        {
            for (const auto& selected : selections) if (selected.recordingName == recording.name)
            {
                if (selected.firstPhone < 0 || selected.phoneCount <= 0 || selected.firstPhone > static_cast<int>(recording.phones.size()) - selected.phoneCount
                    || (!selected.standaloneConsonant && (selected.nucleusOffset < 0 || selected.nucleusOffset >= selected.phoneCount)) || selected.alias.trim().isEmpty())
                    return fail(report, "Invalid explicit syllable selection: " + recording.name);
                if (selected.standaloneConsonant && (selected.phoneCount != 1
                    || !dictionary.consonants.contains(recording.phones[static_cast<size_t>(selected.firstPhone)].symbol)
                    || barrier(recording.phones[static_cast<size_t>(selected.firstPhone)].symbol, dictionary)
                    || selected.alias != recording.phones[static_cast<size_t>(selected.firstPhone)].symbol || !selected.additionalAliases.isEmpty()))
                    return fail(report, "Standalone-C selection must name one exact declared consonant, without a fake vowel or alias: " + recording.name);
                spans.push_back({selected.firstPhone, selected.phoneCount, selected.nucleusOffset, selected.alias, selected.additionalAliases, false, false, selected.standaloneConsonant});
            }
        }
        else
        {
            if (!options.autoSelectPronunciations) return fail(report, "Explicit syllable selections required while automatic selection is disabled: " + recording.name);
            Dataset one; one.recordings.push_back(recording);
            std::vector<Selection> automatic; Report matchReport;
            if (!autoSelections(one, dictionary, options, automatic, matchReport, cancel))
            { report.cancelled |= matchReport.cancelled; report.errors.addArray(matchReport.errors); return false; }
            report.warnings.addArray(matchReport.warnings);
            for (const auto& selected : automatic)
                spans.push_back({selected.firstPhone, selected.phoneCount, selected.nucleusOffset, selected.alias, selected.additionalAliases, false, false, selected.standaloneConsonant});
        }
        std::vector<bool> covered(recording.phones.size(), false);
        for (const auto& span : spans)
            for (int i = span.first; i < span.first + span.count; ++i)
            {
                if (covered[static_cast<std::size_t>(i)] || barrier(recording.phones[static_cast<std::size_t>(i)].symbol, dictionary))
                    return fail(report, "Explicit speech spans overlap or include special barriers; special-phone policy is separate: " + recording.name);
                covered[static_cast<std::size_t>(i)] = true;
            }
        for (std::size_t i = 0; i < recording.phones.size(); ++i)
        {
            const auto& phone = recording.phones[i];
            if (!barrier(phone.symbol, dictionary))
            { if (!covered[i]) return fail(report, "Explicit syllable selections leave uncovered speech: " + recording.name); continue; }
            if (options.specials == Specials::reject) return fail(report, "Explicit special-event import/skip policy required: " + recording.name);
            if (options.specials == Specials::importDeclaredSPAP && phone.symbol != "SP" && phone.symbol != "AP")
                return fail(report, "SP/AP-only policy cannot classify declared event: " + phone.symbol);
            // cl is a geminate closure, EP/GS have no guessed voiced/breath kind.
            // Keep every event in source truth, not as a fake playable syllable.
            if (options.specials == Specials::skipWithReport || phone.end == phone.start
                || (phone.symbol != "SP" && phone.symbol != "AP"))
            { ++report.skippedSpecialPhones; continue; }
            Span span; span.first = static_cast<int>(i); span.count = 1; span.alias = phone.symbol;
            span.silence = phone.symbol == "SP"; span.breath = phone.symbol == "AP"; spans.push_back(std::move(span));
        }
        std::sort(spans.begin(), spans.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        PlannedAudio planned; planned.audio = recording.audio;
        const auto audioId = "a_dsc_" + digest(recording.audio.getRelativePathFrom(dataset.root).replaceCharacter('\\', '/')
            + "|" + recording.audioFingerprint);
        planned.audioId = audioId;
        // Region id per span, so later phases can find the exact row a span owns
        // without assuming rows and spans share an index.
        std::vector<juce::String> spanRowIds(spans.size());
        for (size_t spanIndex = 0; spanIndex < spans.size(); ++spanIndex)
        {
            const auto& span = spans[spanIndex];
            const auto& first = recording.phones[static_cast<std::size_t>(span.first)];
            const auto& last = recording.phones[static_cast<std::size_t>(span.first + span.count - 1)];
            const auto nucleus = span.standaloneConsonant ? first.start : recording.phones[static_cast<std::size_t>(span.first + span.nucleus)].start;
            if (last.end <= first.start) return fail(report, "Selected pronunciation has no positive source interval: " + recording.name);
            const auto playbackEnd = projectedTail >= 0 ? std::min(last.end, recording.physicalDuration) : last.end;
            const bool projected = last.end > playbackEnd + 1.e-9;
            if (playbackEnd <= first.start || (projected && (playbackEnd <= nucleus + 1.e-9
                || (!span.silence && !span.breath && !span.standaloneConsonant
                    && !dictionary.vowels.contains(recording.phones[static_cast<size_t>(span.first + span.nucleus)].symbol)))))
                return fail(report, "Selected pronunciation/nucleus has no real playable physical support: " + recording.name);
            if (projected) report.warnings.add("Playback-only physical-end projection (raw phones/CSV unchanged): " + recording.name
                + " / " + span.alias + " / " + String(last.end, 9) + " -> " + String(playbackEnd, 9));
            SampleRegionSetting row; row.name = span.alias; row.additionalAliases = span.additional;
            row.materialAudioId = audioId;
            row.materialRegionId = "p_dsc_" + digest(audioId
                + "|" + recording.name + "|" + String(span.first) + "|" + String(span.count) + "|"
                + sequence(recording, span.first, span.count) + "|" + String(first.start, 17) + "|" + String(last.end, 17));
            row.provenance = "openvpi-community"; row.confidence = 1;
            row.pronunciationKind = span.breath ? PronunciationKind::breath : PronunciationKind::normal;
            row.nativeUnpitched = span.silence || span.standaloneConsonant;
            if (span.standaloneConsonant)
            {
                // No vowel nucleus exists. Preserve the complete real C as a
                // protected unpitched source; never route it through V timing.
                row.regionStartSeconds = row.alignmentSeconds = first.start; row.regionEndSeconds = playbackEnd;
                row.fixedDurationSeconds = playbackEnd - first.start; row.role = NativeSegmentRole::consonant;
                NativeSegment c; c.id = row.materialRegionId + "-C"; c.alias = first.symbol; c.role = NativeSegmentRole::consonant;
                c.sourceStartSeconds = first.start; c.sourceEndSeconds = playbackEnd; c.alignmentSeconds = first.start;
                c.provenance = "declared-source-consonant"; c.confidence = 1; c.stretchable = false; c.stretchWeight = 1;
                row.segments = {std::move(c)};
            }
            else
            {
                PronunciationTiming timing{first.start, playbackEnd, nucleus, nucleus, 0, false};
                String error;
                if (!applyPronunciationTiming(row, timing, error)) return fail(report, error + ": " + recording.name);
            }
            // Vowel-bearing rows use the shared one-C/one-V factory. Explicit
            // standalone C rows instead retain one protected C and NO logical V.
            // Raw phone boundaries never become named authoring vowel splits.
            row.vowelSplitsExplicit = false;
            if (!row.segments.empty()) row.role = row.segments.front().role;
            // CVVC layout is opt-in. It only re-expresses positions the
            // annotation already declares; pitches, P and source bounds stay.
            if (options.cvvcSegmentation && !span.standaloneConsonant && !span.silence && !span.breath)
            {
                juce::String cvvcError;
                if (!applyCvvcCvSegments(row, cvvcError) && cvvcError.isNotEmpty())
                    return fail(report, cvvcError + ": " + recording.name);
            }
            spanRowIds[spanIndex] = row.materialRegionId;
            planned.rows.push_back(std::move(row)); ++report.pronunciations;
        }
        for (size_t i = 1; i < spans.size(); ++i)
        {
            const auto& previous = spans[i - 1]; const auto& nextSpan = spans[i];
            if (!previous.standaloneConsonant && !nextSpan.standaloneConsonant && previous.first + previous.count == nextSpan.first
                && !barrier(recording.phones[static_cast<size_t>(previous.first)].symbol, dictionary)
                && !barrier(recording.phones[static_cast<size_t>(nextSpan.first)].symbol, dictionary))
                planned.rows[i - 1].connectedNextRegionId = planned.rows[i].materialRegionId;
        }
        // CVVC layout: one explicit typed transition per real V→C pair, using the
        // same absolute cut the accepted bank used. The vowel row and the
        // consonant row keep their own bounds; the transition is additive.
        juce::Array<juce::var> transitionFacts;
        if (options.cvvcTransitions)
        {
            if (juce::SystemStats::getEnvironmentVariable("HACHI_CVVC_TRACE", {}) == "1")
                std::cout << "cvvc: recording " << recording.name.toStdString()
                          << " spans=" << spans.size() << " phones=" << recording.phones.size()
                          << " rows=" << planned.rows.size() << std::endl;
            // Transitions are appended AFTER the span rows, so they must not shift
            // the row/span correspondence the annotation writer relies on.
            auto& transitions = cvvcTransitionsForRecording;
            transitions.clear();
            // Rows are not one-per-span (special events are counted but produce no
            // row), so neighbours are found by the ids the rows already carry.
            const auto rowForSpan = [&](int spanIndex) -> const SampleRegionSetting*
            {
                if (spanIndex < 0 || static_cast<size_t>(spanIndex) >= spanRowIds.size()) return nullptr;
                const auto& id = spanRowIds[static_cast<std::size_t>(spanIndex)];
                if (id.isEmpty()) return nullptr;
                for (const auto& candidate : planned.rows)
                    if (candidate.materialRegionId == id) return &candidate;
                return nullptr;
            };
            for (size_t i = 1; i < spans.size(); ++i)
            {
                const auto& previous = spans[i - 1]; const auto& nextSpan = spans[i];
                if (previous.standaloneConsonant || nextSpan.standaloneConsonant
                    || previous.first + previous.count != nextSpan.first) continue;
                const auto* vowelRow = rowForSpan(static_cast<int>(i - 1));
                const auto* consonantRow = rowForSpan(static_cast<int>(i));
                if (vowelRow == nullptr || consonantRow == nullptr) continue;
                // Copy: the loop below may append to planned.rows, which would
                // otherwise invalidate these pointers.
                const SampleRegionSetting vowelCopy = *vowelRow;
                const SampleRegionSetting consonantCopy = *consonantRow;
                // The nucleus offset is only meaningful inside this span; a span
                // whose nucleus lies outside the phone list must never index it.
                if (previous.nucleus < 0 || previous.nucleus >= previous.count) continue;
                const auto vowelIndex = static_cast<size_t>(previous.first + previous.nucleus);
                if (vowelIndex >= recording.phones.size()) continue;
                const auto consonantIndex = static_cast<size_t>(nextSpan.first);
                if (consonantIndex >= recording.phones.size()) continue;
                const auto& vowelPhone = recording.phones[vowelIndex];
                if (!dictionary.vowels.contains(vowelPhone.symbol)) continue;
                const auto& consonantPhone = recording.phones[consonantIndex];
                if (dictionary.vowels.contains(consonantPhone.symbol)) continue;
                if (barrier(vowelPhone.symbol, dictionary) || barrier(consonantPhone.symbol, dictionary)) continue;
                // The next vowel is INSIDE the receiving syllable, at its
                // annotated nucleus. Looking past that syllable skipped valid
                // bridges whenever the following syllable happened to be V-only.
                if (previous.nucleus != previous.count - 1 || nextSpan.nucleus <= 0
                    || nextSpan.nucleus >= nextSpan.count) continue;
                const auto& nextVowel = recording.phones[static_cast<size_t>(nextSpan.first + nextSpan.nucleus)];
                if (!dictionary.vowels.contains(nextVowel.symbol)) continue;
                const double nextVowelStart = nextVowel.start;
                juce::String consonants;
                for (int phone = 0; phone < nextSpan.nucleus; ++phone)
                {
                    if (phone) consonants += " ";
                    consonants += recording.phones[static_cast<size_t>(nextSpan.first + phone)].symbol;
                }
                const auto id = "p_cvvc_" + digest(audioId + "|" + recording.name + "|"
                    + String(previous.first) + "|" + String(consonantPhone.symbol) + "|"
                    + String(vowelPhone.start, 17) + "|" + String(consonantPhone.end, 17));
                auto vowelFactRow = vowelCopy; vowelFactRow.name = vowelPhone.symbol;
                auto consonantFactRow = consonantCopy; consonantFactRow.name = consonants;
                auto build = buildCvvcTransition(vowelFactRow, vowelPhone.start, vowelPhone.end,
                    consonantFactRow, consonantPhone.start, nextVowelStart, nextVowelStart,
                    std::nullopt, audioId, id);
                if (juce::SystemStats::getEnvironmentVariable("HACHI_CVVC_TRACE", {}) == "1")
                    std::cout << "cvvc pair " << vowelPhone.symbol.toStdString() << "+"
                              << consonantPhone.symbol.toStdString() << " ready=" << build.ready
                              << " cutoff=" << build.row.regionEndSeconds
                              << " start=" << build.row.regionStartSeconds
                              << " pre=" << build.row.alignmentSeconds << std::flush;
                if (build.ready)
                {
                    using namespace NativeDatasetAnnotation;
                    auto fact = object(); put(fact, "schema", "hachi.cvvc-source.v1");
                    put(fact, "rowId", id); put(fact, "baseRowId", consonantCopy.materialRegionId);
                    put(fact, "baseAlias", consonantCopy.name); put(fact, "kind", "VC");
                    put(fact, "previousPhone", previous.first + previous.nucleus);
                    put(fact, "firstPhone", nextSpan.first); put(fact, "phoneCount", nextSpan.count);
                    put(fact, "nucleusOffset", nextSpan.nucleus);
                    put(fact, "previousVowel", vowelPhone.symbol); put(fact, "consonant", consonants);
                    put(fact, "vowel", nextVowel.symbol); put(fact, "physicalContext", true);
                    transitionFacts.add(fact);
                    transitions.push_back(std::move(build.row));
                }
                else if (build.reason.isNotEmpty())
                    report.warnings.add("CVVC transition skipped (" + build.reason + "): "
                        + recording.name + " / " + vowelPhone.symbol + " " + consonantPhone.symbol);
            }
            if (!transitions.empty())
                report.warnings.add("CVVC layout: added typed VC transitions (positions from the reviewed CVVC contract): "
                    + String(int(transitions.size())) + " in " + recording.name);
        }
        // Written BEFORE transitions are appended: the annotation writer walks
        // rows and spans in lockstep, so the extra transition rows must come last.
        const auto annotation = sourceAnnotation(recording, dictionary, planned, spans, dataset.root,
                                                 transitionFacts);
        for (int i = 0; i < transitionFacts.size(); ++i)
        {
            juce::String proofError;
            if (!validateCvvcTransitionEvidence(cvvcTransitionsForRecording[static_cast<size_t>(i)],
                    transitionFacts[i], annotation, plan.document.sourceProvenance, proofError))
                return fail(report, proofError + ": " + recording.name);
        }
        for (auto& transition : cvvcTransitionsForRecording) planned.rows.push_back(std::move(transition));
        cvvcTransitionsForRecording.clear();
        const auto relative = recording.audio.getRelativePathFrom(dataset.root).replaceCharacter('\\', '/');
        bool targetExists = false, hasSibling = false;
        for (const auto& existing : plan.document.audio)
            if (pathKey(dataset.root.getChildFile(existing.relativePath)) == pathKey(recording.audio))
            {
                if (existing.id != audioId) { hasSibling = true; continue; }
                targetExists = true;
                if (!options.replacePreviouslyImportedAudio
                    || std::any_of(existing.rows.begin(), existing.rows.end(), [](const auto& row)
                    { return row.provenance != "openvpi-community" || !row.materialRegionId.startsWith("p_dsc_"); }))
                    return fail(report, "Existing target registration requires explicit replacement of dataset-owned rows only: " + relative);
                report.warnings.add("Explicitly replacing prior dataset annotations; changed phone spans/timing create new IDs: " + recording.name);
            }
        if (hasSibling && !targetExists && !options.allowSiblingAnnotationVariant)
            return fail(report, "Recording already has another annotation registration; explicitly allow a separate dataset variant: " + relative);
        if (hasSibling) report.warnings.add("Other same-recording annotation registrations retained unchanged: " + relative);
        replacements.push_back({recording.audio, planned.rows, audioId, annotation});
        plan.audio.push_back(std::move(planned)); ++report.recordings;
    }
    if (stop(report, cancel)) return false;
    String mergeError;
    if (!OttoMaterialIO::replaceAudios(plan.document, plan.manifest, replacements, mergeError)) return fail(report, mergeError);
    if (report.skippedSpecialPhones) report.warnings.add("Special events omitted from playable rows but retained losslessly in sourceAnnotation: " + String(report.skippedSpecialPhones));
    report.warnings.add("P=C for vowel-bearing rows uses explicitly confirmed nucleus onset. Declared C-only rows have no V nucleus and protect the complete consonant. Dataset phoneme/note/word/extra facts remain source metadata, not target pitch; no manual vowel subdivisions inferred.");
    report.warnings.add("Publishing root OTTO makes it authoritative for the entire dataset root; old OTO files stay unchanged and are not fallback.");
    plan.ready = true; output = std::move(plan);
    return true;
}

bool IO::publish(Plan& plan, Report& report, Cancel cancel)
{
    report = {};
    if (!plan.ready || plan.published || plan.manifest != plan.dataset.root.getChildFile("otto.ini"))
        return fail(report, "Import plan is absent, already published or has a different governing manifest");
    if (!currentInputs(plan.dataset, plan.dictionary, report, cancel, plan.excludedRecordingNames)) return false;
    // Projection authorization is tied to this exact read snapshot, not merely
    // to self-consistent JSON. Validate touched base/derived variants even when
    // a caller publishes without requesting context views.
    for (const auto& planned : plan.audio)
    {
        const auto audio = std::find_if(plan.document.audio.begin(), plan.document.audio.end(), [&](const auto& a) { return a.id == planned.audioId; });
        if (audio == plan.document.audio.end()) return fail(report, "Planned source variant disappeared before publish");
        const auto& truth = audio->sourceAnnotation;
        const auto recording = std::find_if(plan.dataset.recordings.begin(), plan.dataset.recordings.end(), [&](const auto& r) {
            return r.audio == planned.audio && r.name == truth.getProperty("name", {}).toString();
        });
        if (recording == plan.dataset.recordings.end() || recording->phones.empty()) return fail(report, "Planned source evidence lost its exact recording identity/phone timeline");
        const bool rawOverrun = recording->phones.back().end > recording->physicalDuration + 1.e-9;
        if (!rawOverrun && !truth.hasProperty("playbackProjection")) continue;
        NativeDatasetAnnotation::PhysicalEndProjection proof; String why;
        if (!NativeDatasetAnnotation::physicalEndProjection(truth, proof, why, recording->physicalDuration)) return fail(report, why);
        if (!proof.active || recording->sourceEndPolicy != SourceEndPolicy::retainRawProjectPlayback
            || plan.dataset.sourceEndPolicy != SourceEndPolicy::retainRawProjectPlayback
            || std::abs(proof.maximumOverrun - recording->maximumTailProjectionSeconds) > 1.e-9
            || std::abs(proof.rawEnd - recording->phones.back().end) > 1.e-9
            || truth.getProperty("audioSHA", {}).toString() != recording->audioFingerprint)
            return fail(report, "Playback projection no longer matches explicit dataset read authorization");
        const auto values = truth.getProperty("phones", {}); const auto* phones = values.getArray();
        if (!phones || phones->size() != static_cast<int>(recording->phones.size())) return fail(report, "Projected raw source phones changed before publish");
        for (int i = 0; i < phones->size(); ++i)
        {
            const auto& actual = (*phones)[i]; const auto& original = recording->phones[static_cast<size_t>(i)];
            if (actual.getProperty("symbol", {}).toString() != original.symbol
                || actual.getProperty("durationText", {}).toString() != original.durationText
                || std::abs(double(actual.getProperty("start", {})) - original.start) > 1.e-9
                || std::abs(double(actual.getProperty("end", {})) - original.end) > 1.e-9)
                return fail(report, "Projected raw source phone facts/lexemes changed before publish");
        }
    }
    if (stop(report, cancel)) return false;
    String error;
    // saveDocument retains and rechecks the original observed manifest token
    // under its existing process lock, then validates/rereads/atomically commits.
    if (!OttoMaterialIO::saveDocument(plan.manifest, plan.document, error)) return fail(report, error);
    plan.published = report.published = true;
    report.recordings = static_cast<int>(plan.audio.size());
    for (const auto& audio : plan.audio) report.pronunciations += static_cast<int>(audio.rows.size());
    return true;
}
}
