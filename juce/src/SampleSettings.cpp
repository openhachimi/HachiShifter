#include "backend/LegacyTextCodec.h"
#include "backend/UstText.h"
#include "SampleSettings.h"
#include "PronunciationName.h"
#include "OttoMaterialIO.h"
#include "NativeNoteTiming.h"
#include "NativeTransitionDetection.h"
#include "NativeLogicalTransitionSource.h"
#include "NativeAudioOverlap.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <atomic>
#include <map>
#include <numeric>
#include <set>
#include <memory>
#include <vector>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif defined(HACHI_HAS_ICONV)
 #include <iconv.h>
#endif

namespace hachi
{
namespace
{
std::atomic<std::uint64_t>& voicebankFilesRevisionCounter()
{
    static std::atomic<std::uint64_t> revision { 0 };
    return revision;
}

// Wraps every write to a file the voicebank index is read from.  Counted once
// the write has returned, succeeded or not -- a failed write can still have
// changed the file -- and never before it, or an index built in between would
// be filed under the new count while holding the old contents.
bool voicebankFileWritten(bool result)
{
    voicebankFilesRevisionCounter().fetch_add(1, std::memory_order_relaxed);
    return result;
}

juce::String csvEscape(const juce::String& value);

juce::String encodeSegments(const std::vector<NativeSegment>& segments)
{
    juce::String result;
    for (const auto& segment : segments)
    {
        if (result.isNotEmpty()) result += ";";
        result += csvEscape(segment.id) + "|" + csvEscape(segment.alias) + "|"
            + nativeSegmentRoleName(segment.role) + "|" + juce::String(segment.sourceStartSeconds, 9)
            + "|" + juce::String(segment.sourceEndSeconds, 9) + "|"
            + csvEscape(segment.provenance) + "|" + juce::String(segment.confidence, 6)
            + "|" + juce::String(segment.alignmentSeconds, 9) + "|"
            + juce::String(segment.overlapSeconds, 9) + "|"
            + (segment.stretchable ? "1" : "0") + "|" + juce::String(segment.stretchWeight, 6);
    }
    return result;
}

std::vector<NativeSegment> decodeSegments(const juce::String& text)
{
    std::vector<NativeSegment> result;
    for (const auto& encoded : juce::StringArray::fromTokens(text, ";", ""))
    {
        const auto values = juce::StringArray::fromTokens(encoded, "|", "");
        if (values.size() < 11) continue;
        NativeSegment segment;
        segment.id = values[0]; segment.alias = values[1];
        segment.role = parseNativeSegmentRole(values[2]);
        segment.sourceStartSeconds = values[3].getDoubleValue();
        segment.sourceEndSeconds = values[4].getDoubleValue();
        segment.provenance = values[5]; segment.confidence = values[6].getFloatValue();
        segment.alignmentSeconds = values[7].getDoubleValue();
        segment.overlapSeconds = values[8].getDoubleValue();
        segment.stretchable = values[9] != "0";
        segment.stretchWeight = values[10].getDoubleValue();
        result.push_back(std::move(segment));
    }
    return result;
}

juce::String encodeAmplitudeEnvelope(const std::vector<AmplitudeEnvelopePoint>& points)
{
    juce::String result;
    for (const auto& point : points)
    {
        if (result.isNotEmpty()) result += ";";
        result += juce::String(point.timeSeconds, 9) + "|"
            + juce::String(point.gainDb, 6) + "|" + (point.linearToNext ? "1" : "0");
    }
    return result;
}

std::vector<AmplitudeEnvelopePoint> decodeAmplitudeEnvelope(const juce::String& text)
{
    std::vector<AmplitudeEnvelopePoint> result;
    for (const auto& encoded : juce::StringArray::fromTokens(text, ";", ""))
    {
        const auto values = juce::StringArray::fromTokens(encoded, "|", "");
        if (values.size() < 2) continue;
        result.push_back({ values[0].getDoubleValue(),
            juce::jlimit(-60.0f, 12.0f, values[1].getFloatValue()),
            values.size() >= 3 && values[2] == "1" });
    }
    return result;
}
}
namespace
{
juce::String csvEscape(const juce::String& value)
{
    if (!value.containsAnyOf(",\"\r\n")) return value;
    return "\"" + value.replace("\"", "\"\"") + "\"";
}

juce::StringArray splitCsv(const juce::String& line)
{
    juce::StringArray fields;
    juce::String current;
    auto quoted = false;
    for (int index = 0; index < line.length(); ++index)
    {
        const auto character = line[index];
        if (character == '"')
        {
            if (quoted && index + 1 < line.length() && line[index + 1] == '"')
            {
                current += '"';
                ++index;
            }
            else quoted = !quoted;
        }
        else if (character == ',' && !quoted)
        {
            fields.add(current);
            current.clear();
        }
        else current += character;
    }
    fields.add(current);
    return fields;
}

double number(const juce::StringArray& values, int index, double fallback)
{
    if (index >= values.size() || values[index].trim().isEmpty()) return fallback;
    return values[index].getDoubleValue();
}

juce::String decodeOtoText(const juce::File& file)
{
    juce::String error;const auto doc=backend::LegacyTextCodec::read(file,error);
    return doc?doc->text:juce::String();
}

juce::String otoNumber(double value)
{
    if (std::abs(value) < 0.0005) value = 0.0;
    auto text = juce::String(value, 3);
    while (text.containsChar('.') && text.endsWithChar('0'))
        text = text.dropLastCharacters(1);
    if (text.endsWithChar('.')) text = text.dropLastCharacters(1);
    return text;
}

juce::String otoEntryText(const VoicebankOtoEntry& entry)
{
    return entry.sourceName + "=" + entry.alias + ","
        + otoNumber(entry.offsetMs) + "," + otoNumber(entry.consonantMs) + ","
        + otoNumber(entry.cutoffMs) + "," + otoNumber(entry.preutteranceMs) + ","
        + otoNumber(entry.overlapMs);
}

bool writeOtoTextPreservingEncoding(const juce::File& file,const juce::String& output,juce::String& error,
                                    const juce::String* expectedText = nullptr)
{
    backend::LegacyTextDocument original;
    if(file.existsAsFile()){auto read=backend::LegacyTextCodec::read(file,error);if(!read)return false;original=*read;}
    else
    {
        original.codePage=backend::LegacyTextCodec::directoryCodePage(file.getParentDirectory());
        if(original.codePage==0){juce::String ignored;const auto parent=backend::LegacyTextCodec::read(file.getSiblingFile("oto.ini"),ignored);original.codePage=parent?parent->codePage:65001;}
        original.bom=original.codePage==65001;
    }
    if (expectedText && original.text != *expectedText)
    {
        error = "OTO changed during editing: " + file.getFullPathName();
        return false;
    }
    return voicebankFileWritten(backend::LegacyTextCodec::write(file,output,original,error));
}

}

namespace
{
juce::CriticalSection materialRootsLock;
juce::StringArray registeredMaterialRoots;
}

juce::File SampleSettings::sidecarFor(const juce::File& audio)
{
    // Compatibility READ path only. Native writes go to folder-level otto.ini.
    return juce::File(audio.getFullPathName() + ".hjm.csv");
}

void SampleSettings::setMaterialRoots(const juce::StringArray& roots)
{
    const juce::ScopedLock guard(materialRootsLock);
    registeredMaterialRoots = roots;
    registeredMaterialRoots.removeDuplicates(false);
}

juce::StringArray SampleSettings::materialRoots()
{
    const juce::ScopedLock guard(materialRootsLock);
    return registeredMaterialRoots;
}

juce::File SampleSettings::annotationFor(const juce::File& audio)
{
    // A registered root is an explicit storage boundary. Never borrow an
    // unrelated manifest from an ancestor outside it.
    juce::File root;
    {
        const juce::ScopedLock guard(materialRootsLock);
        for (const auto& path : registeredMaterialRoots)
        {
            const juce::File candidate(path);
            if (audio.isAChildOf(candidate)
                && candidate.getFullPathName().length() > root.getFullPathName().length())
                root = candidate;
        }
    }
    if (root != juce::File{}) return root.getChildFile("otto.ini");
    const auto manifest = OttoMaterialIO::findManifest(audio);
    return manifest != juce::File{} ? manifest : audio.getSiblingFile("otto.ini");
}

bool SampleSettings::hasNativeAnnotation(const juce::File& audio, juce::String* error)
{
    if (error != nullptr) error->clear();
    const auto manifest = annotationFor(audio);
    if (manifest.existsAsFile())
    {
        juce::String problem;
        const auto found = OttoMaterialIO::containsAudio(manifest, audio, problem);
        if (problem.isNotEmpty())
        {
            if (error != nullptr) *error = problem;
            return false;
        }
        return found; // OTTO is authoritative even when this audio has no row.
    }
    return sidecarFor(audio).existsAsFile()
        || juce::File(audio.getFullPathName() + ".hachi.csv").existsAsFile();
}

bool SampleSettings::copyAnnotations(const juce::File& source,
                                     const juce::File& destination, juce::String& error)
{
    error.clear();
    if (!hasNativeAnnotation(source, &error)) return error.isEmpty();
    auto rows = loadOrDerive(source, ProjectData{}, &error);
    if (error.isNotEmpty()) return false;
    // Pronunciation IDs are scoped by audio identity. A copied recording gets
    // a new audio ID, while its internal next-ID links remain valid.
    for (auto& row : rows) row.materialAudioId.clear();
    return save(destination, rows, error);
}

std::vector<NativeSegment> SampleSettings::nativeSegmentsFor(
    const SampleRegionSetting& row)
{
    return pronunciationSegmentsFor(row);
}

bool SampleSettings::convertMelodyneProject(ProjectData& project,
                                            juce::StringArray& warnings,bool autoRegisterTransitions,bool publishAnnotations)
{
    const auto transitionCandidates=autoRegisterTransitions?detectMelodyneTransitions(project):std::vector<NativeTransitionCandidate>{};
    auto converted = false;
    std::map<juce::String, std::vector<SampleRegionSetting>> materialRows;
    for (auto& track : project.tracks)
        for (auto& clip : track.clips)
        {
            if (!clip.sourceFile.existsAsFile() || clip.notes.empty()) continue;
            std::vector<SampleRegionSetting> rows;
            rows.reserve(clip.notes.size());
            // Capture the heard source clock BEFORE changing any display timing.
            // Explicit Melodyne attack/time-function knots stay authoritative.
            const auto originalClock = nativeClipClock(clip);
            const auto sourceAtTarget = [&clip,&originalClock](double target)
            { return clip.sourceOffsetSeconds + nativeSourceTimeAt(originalClock,target); };

            for (auto& note : clip.notes)
            {
                SampleRegionSetting row;
                row.name = "-"; // MPD has no reusable phoneme annotation.
                row.hjmVersion = 2;
                row.role = NativeSegmentRole::unknown;
                row.provenance = "melodyne";
                row.confidence = 0.0f;
                row.regionStartSeconds = std::max(0.0,
                    sourceAtTarget(note.startSeconds));
                row.regionEndSeconds = std::min(clip.sourceOffsetSeconds + clip.sourceDurationSeconds,
                    sourceAtTarget(note.startSeconds + note.durationSeconds));
                if (row.regionEndSeconds <= row.regionStartSeconds) continue;
                const bool hasCarriedP=note.utauPreutteranceOverrideEnabled
                    ||std::abs(note.utauPreutteranceSeconds)>1.e-12||!note.nativeSegments.empty();
                const auto effectiveBefore=nativeNoteSourceTiming(note,clip,originalClock);
                const bool mergedConsonant=note.consonantMergeId.isNotEmpty()&&std::any_of(project.consonantMerges.begin(),project.consonantMerges.end(),[&](const auto& r){return r.id==note.consonantMergeId&&r.mergedNoteId==note.id;});
                // Importer carries the explicit Melodyne anchorPoint through
                // its real source warp. Preserve that SOURCE P (or authored P),
                // independently of voicing/sibilants/attackDuration. If no anchor
                // survived import, there is no evidence for a later P: do not
                // invent one from stable F0 or an arbitrary duration fraction.
                row.alignmentSeconds = std::clamp(hasCarriedP?effectiveBefore.alignmentSeconds
                    :sourceAtTarget(note.startSeconds),
                    row.regionStartSeconds, row.regionEndSeconds);
                // The internal boundary is alignment/preutterance, not OTO's
                // fixed-region end. Estimate a separate vowel centre from the
                // voiced source positions; mark this stretch plan as estimated.
                double weightedTime = 0.0, weight = 0.0;
                for (const auto& point : note.contour)
                    if (point.voiced && point.timeSeconds > note.consonantSeconds
                        && point.timeSeconds < note.durationSeconds)
                    {
                        weightedTime += sourceAtTarget(note.startSeconds + point.timeSeconds);
                        weight += 1.0;
                    }
                const auto centre = juce::jlimit(row.alignmentSeconds, row.regionEndSeconds,
                    weight > 0.0 ? weightedTime / weight
                        : (row.alignmentSeconds + row.regionEndSeconds) * 0.5);
                row.fixedDurationSeconds = centre - row.regionStartSeconds;
                row.melodyneData = true;
                row.melodynePitchCenterCents = note.midiNote * 100.0;
                row.melodyneOriginalPitchCenterCents = note.sourceMidiCenter * 100.0;
                row.melodynePitchDrift = note.drift;
                row.melodynePitchModulation = note.modulation;
                row.melodyneFormantCents = note.formantSemitones * 100.0;
                row.melodyneAmplitude = note.gain;
                row.melodyneSibilantBalance = note.breath;
                row.melodyneAttackSeconds = note.consonantSeconds;
                row.amplitudeEnvelope = note.amplitudeEnvelope;
                const auto appendSegment = [&](double start, double end,
                                                NativeSegmentRole role, bool stretchable)
                {
                    if (end - start <= 1.0e-9) return;
                    row.segments.push_back({ "segment_" + juce::String(
                        static_cast<int>(row.segments.size() + 1)), "-", role,
                        start, end, "estimated", weight > 0.0 ? 0.5f : 0.0f,
                        row.alignmentSeconds, row.overlapSeconds, stretchable, 1.0 });
                };
                appendSegment(row.regionStartSeconds, row.alignmentSeconds,
                    NativeSegmentRole::consonant, false);
                appendSegment(row.alignmentSeconds, centre, NativeSegmentRole::vowel, false);
                appendSegment(centre, row.regionEndSeconds, NativeSegmentRole::vowel, true);
                if(mergedConsonant)
                {
                    row.fixedDurationSeconds=effectiveBefore.fixedDurationSeconds;row.segments=effectiveBefore.segments;
                    juce::String problem;if(!applyPronunciationTiming(row,pronunciationTimingFor(row),problem))warnings.add(problem);
                }
                rows.push_back(std::move(row));

                note.label = "-";
                note.nativeRole = NativeSegmentRole::unknown;
                note.nativeProvenance = "melodyne";
                note.nativeConfidence = 0.0f;
                note.nativeSourceStartSeconds = row.regionStartSeconds;
                note.nativeSourceEndSeconds = row.regionEndSeconds;
                note.nativeSegments = nativeSegmentsFor(rows.back());
                // Convert the imported source/target attack slope into the
                // common velocity scale (100 = neutral) without changing audio.
                note.utauConsonantVelocity = static_cast<int>(std::lround(100.0
                    + 100.0 * std::log2(std::max(1.0e-6f, note.attackSpeed))));
                note.utauPreutteranceOverrideEnabled = true;
                // P (source offset from this note's own support) is the row's
                // alignment: carried explicit source P stays exact. Missing
                // synchronization metadata stays at support onset. Material keeps C=P
                // (193 rule), mapped through the captured heard clock.
                if(!mergedConsonant)
                {
                    note.utauPreutteranceSeconds = std::max(0.0,rows.back().alignmentSeconds-rows.back().regionStartSeconds);
                    note.consonantSeconds = juce::jlimit(0.0,note.durationSeconds,
                        nativeTargetTimeAt(originalClock,rows.back().alignmentSeconds-clip.sourceOffsetSeconds)-note.startSeconds);
                }
                note.utauOverlapOverrideEnabled = false;
                note.utauOverlapSeconds = 0.0;
            }

            // Cross-note consonant attachment is separate from the internal
            // alignment line. Only an explicitly classified candidate may
            // extend another region; missing F0 alone is not that evidence.
            for (std::size_t index = 0; rows.size() == clip.notes.size()
                 && index + 1 < clip.notes.size(); ++index)
            {
                const auto& consonant = clip.notes[index];
                const auto& vowel = clip.notes[index + 1];
                const auto pitchless = std::none_of(consonant.contour.begin(),
                    consonant.contour.end(), [](const auto& point) { return point.voiced; });
                const auto vowelHasPitch = std::any_of(vowel.contour.begin(),
                    vowel.contour.end(), [](const auto& point) { return point.voiced; });
                const auto adjacent = std::abs(consonant.startSeconds
                    + consonant.durationSeconds - vowel.startSeconds) <= 0.002;
                if (!consonant.melodyneConsonantCandidate
                    || consonant.melodyneVowelNoteId != vowel.id
                    || !pitchless || !vowelHasPitch || !adjacent) continue;

                auto& onset = rows[index];
                auto& nucleus = rows[index + 1];
                nucleus.regionStartSeconds = onset.regionStartSeconds;
                nucleus.fixedDurationSeconds = std::max(0.0,
                    onset.fixedDurationSeconds
                    + (nucleus.alignmentSeconds - nucleus.regionStartSeconds));
                nucleus.alignmentSeconds = std::clamp(
                    onset.regionStartSeconds + nucleus.fixedDurationSeconds,
                    nucleus.regionStartSeconds, nucleus.regionEndSeconds);
                nucleus.overlapSeconds = std::max(nucleus.overlapSeconds,
                    onset.regionEndSeconds - nucleus.regionStartSeconds);
                nucleus.provenance = "estimated";
                nucleus.confidence = 0.5f;
                nucleus.segments = {
                    { "segment_1", "_", NativeSegmentRole::transition,
                      onset.regionStartSeconds, onset.regionEndSeconds,
                      "estimated", 0.5f, onset.regionEndSeconds,
                      nucleus.overlapSeconds, false, 0.5 },
                    { "segment_2", "-", NativeSegmentRole::unknown,
                      onset.regionEndSeconds, nucleus.regionEndSeconds,
                      "melodyne", 0.0f, nucleus.alignmentSeconds,
                      nucleus.overlapSeconds, true, 1.0 }
                };
                onset.regionEndSeconds = onset.regionStartSeconds;
                auto& consonantNote = clip.notes[index];
                consonantNote.melodyneConsonantCandidate = true;
                consonantNote.melodyneVowelNoteId = vowel.id;
                consonantNote.nativeSourceStartSeconds = onset.regionStartSeconds;
                consonantNote.nativeSourceEndSeconds = onset.regionEndSeconds;
                auto& vowelNote = clip.notes[index + 1];
                vowelNote.label = "-";
                vowelNote.nativeRole = NativeSegmentRole::unknown;
                vowelNote.nativeProvenance = "estimated";
                vowelNote.nativeConfidence = 0.5f;
                vowelNote.nativeSourceStartSeconds = nucleus.regionStartSeconds;
                vowelNote.nativeSourceEndSeconds = nucleus.regionEndSeconds;
                vowelNote.nativeSegments = nativeSegmentsFor(nucleus);
                vowelNote.utauPreutteranceOverrideEnabled = true;
                vowelNote.utauPreutteranceSeconds = std::max(0.0,
                    nucleus.alignmentSeconds - nucleus.regionStartSeconds);
                vowelNote.utauOverlapOverrideEnabled =
                    std::abs(nucleus.overlapSeconds) > 1.0e-9;
                vowelNote.utauOverlapSeconds = nucleus.overlapSeconds;
            }
            // Source-editor defaults use the SAME physical P marker, not the
            // estimated vowel centre used by the retained legacy source snapshot.
            // Keep note.nativeSegments/contours/envelopes exactly as built above.
            if(rows.size()==clip.notes.size())for(std::size_t i=0;i<rows.size();++i)
            {
                auto& row=rows[i];auto& note=clip.notes[i];
                if(row.regionEndSeconds<=row.regionStartSeconds)continue;
                const bool mergedConsonant=note.consonantMergeId.isNotEmpty()&&std::any_of(project.consonantMerges.begin(),project.consonantMerges.end(),[&](const auto& r){return r.id==note.consonantMergeId&&r.mergedNoteId==note.id;});
                if(!mergedConsonant)row.fixedDurationSeconds=row.alignmentSeconds-row.regionStartSeconds;
                const auto base=note.materialSourceStartSeconds>=0?note.materialSourceStartSeconds
                    :note.nativeSourceStartSeconds>=0?note.nativeSourceStartSeconds:row.regionStartSeconds;
                note.utauPreutteranceOverrideEnabled=true;
                note.utauPreutteranceSeconds=row.alignmentSeconds-base;
                const auto effective=nativeNoteSourceTiming(note,clip,originalClock);
                const auto targetP=nativeTargetTimeAt(originalClock,effective.alignmentSeconds-clip.sourceOffsetSeconds);
                const auto consonant=juce::jlimit(0.0,note.durationSeconds,targetP-note.startSeconds);
                if(!mergedConsonant)
                {
                    if(consonant!=note.consonantSeconds&&clip.sourceTimeMap.empty())clip.sourceTimeMap=originalClock;
                    note.consonantSeconds=consonant;
                }
                const auto transition=std::find_if(transitionCandidates.begin(),transitionCandidates.end(),[&](const auto& candidate){return candidate.noteId==note.id;});
                if(transition!=transitionCandidates.end())
                {
                    // SOURCE registration after freezing the carried render
                    // snapshot. Do not activate new edge gains on that snapshot.
                    row.pronunciationKind=PronunciationKind::transition;row.nativeTransition=transition->shape;row.confidence=transition->confidence;
                    juce::String problem;if(applyPronunciationTiming(row,pronunciationTimingFor(row),problem))
                    {
                        NativePronunciationEdges edges;if(defaultNativeTransitionEdges(row,edges,problem))row.nativePronunciationEdges=edges;
                        note.pronunciationKind=PronunciationKind::transition;note.nativeTransition=transition->shape;
                    }
                    else warnings.add(problem);
                }
            }
            rows.erase(std::remove_if(rows.begin(), rows.end(),
                [](const auto& row)
                {
                    return row.regionEndSeconds <= row.regionStartSeconds + 0.001;
                }), rows.end());
            auto& allRows = materialRows[clip.sourceFile.getFullPathName()];
            allRows.insert(allRows.end(), rows.begin(), rows.end());

            for (std::size_t index = 0; index + 1 < clip.notes.size(); ++index)
            {
                const auto& left = clip.notes[index];
                const auto& right = clip.notes[index + 1];
                if (!left.connectedToNext && !right.connectedToPrevious) continue;
                const auto exists = std::any_of(project.nativeConnections.begin(),
                    project.nativeConnections.end(), [&](const auto& connection)
                    {
                        return connection.leftNoteId == left.id
                            && connection.rightNoteId == right.id;
                    });
                if (exists) continue;
                NativeConnection connection;
                connection.id = "connection_" + juce::Uuid().toString().removeCharacters("-");
                connection.leftNoteId = left.id;
                connection.rightNoteId = right.id;
                connection.type = "melodyne-pitch-join";
                connection.boundarySeconds = clip.startSeconds + right.startSeconds;
                if (clip.crossfadeInSeconds > 1.0e-9)
                    connection.amplitudeCurve = {
                        { connection.boundarySeconds - clip.crossfadeInSeconds, -60.0f },
                        { connection.boundarySeconds, 0.0f } };
                project.nativeConnections.push_back(std::move(connection));
            }
        }
    // Melodyne commonly stores overlapping elements. They are authored audio,
    // not editing collisions: keep them editable instead of blocking moves or
    // letting a later toggle crop them. Editing policy only; no render input.
    for(auto& track:project.tracks)if(nativeAudioOverlapCount(track)>0)track.allowNativeAudioOverlap=true;
    coalesceNativeLogicalTransitionSourceRows(project,materialRows,warnings);
    if(!publishAnnotations)return !materialRows.empty(); // same projection, no material-library writes
    for (const auto& [path, rows] : materialRows)
    {
        juce::String error;
        if (!save(juce::File(path), rows, error)) warnings.add(error);
        else converted = true;
    }
    return converted;
}

std::vector<SampleRegionSetting> SampleSettings::loadOrDerive(const juce::File& audio,
                                                              const ProjectData& project,
                                                              juce::String* error,
                                                              bool explicitLegacyMigration,
                                                              const juce::String& audioId)
{
    if (error != nullptr) error->clear();
    const auto manifest = annotationFor(audio);
    if (manifest.existsAsFile())
    {
        juce::String problem;
        const auto found = OttoMaterialIO::containsAudio(manifest, audio, problem);
        std::vector<SampleRegionSetting> nativeRows;
        if (problem.isEmpty() && (found || audioId.isNotEmpty()))
            OttoMaterialIO::loadAudio(manifest, audio, nativeRows, problem, nullptr, audioId);
        if (problem.isNotEmpty())
        {
            if (error != nullptr) *error = problem;
            DBG("Could not read native material annotations: " + problem);
            return {}; // Never hide a corrupt/future manifest with derived data.
        }
        if (found || !explicitLegacyMigration) return nativeRows;
    }
    if (audioId.isNotEmpty())
    {
        if (error != nullptr) *error = "Explicit audioId requires a matching native annotation variant";
        return {}; // Never derive a different source baseline for a selected identity.
    }
    auto sidecar = sidecarFor(audio);
    if (!sidecar.existsAsFile())
    {
        const juce::File legacy(audio.getFullPathName() + ".hachi.csv");
        if (legacy.existsAsFile()) sidecar = legacy;
    }
    std::vector<SampleRegionSetting> rows;
    if (sidecar.existsAsFile())
    {
        auto lines = juce::StringArray::fromLines(sidecar.loadFileAsString());
        for (int lineIndex = 0; lineIndex < lines.size(); ++lineIndex)
        {
            const auto line = lines[lineIndex].trim();
            if (line.isEmpty() || line.startsWithIgnoreCase("name,")) continue;
            const auto values = splitCsv(line);
            if (values.size() < 6) continue;
            SampleRegionSetting row;
            row.name = values[0].trim();
            row.regionStartSeconds = number(values, 1, 0.0);
            row.regionEndSeconds = number(values, 2, row.regionStartSeconds + 0.5);
            row.alignmentSeconds = number(values, 3, row.regionStartSeconds);
            row.fixedDurationSeconds = number(values, 4, 0.0);
            row.relativePitchCents = number(values, 5, 0.0);
            row.melodyneData = number(values, 6, 0.0) >= 0.5;
            row.melodynePitchCenterCents = number(values, 7, 0.0);
            row.melodyneOriginalPitchCenterCents = number(values, 8, 0.0);
            row.melodynePitchDrift = number(values, 9, 1.0);
            row.melodynePitchModulation = number(values, 10, 1.0);
            row.melodyneTransitionSeconds = number(values, 11, 0.0);
            row.melodyneFormantCents = number(values, 12, 0.0);
            row.melodyneAmplitude = number(values, 13, 1.0);
            row.melodyneSibilantBalance = number(values, 14, 0.0);
            row.melodyneAttackSeconds = number(values, 15, 0.0);
            row.melodyneDecayElongation = number(values, 16, 0.0);
            row.overlapSeconds = number(values, 17, 0.0);
            row.hjmVersion = static_cast<int>(number(values, 18, 1.0));
            row.role = parseNativeSegmentRole(values.size() > 19 ? values[19] : "unknown");
            if (row.role == NativeSegmentRole::breath) row.pronunciationKind = PronunciationKind::breath;
            else if (row.role == NativeSegmentRole::transition) row.pronunciationKind = PronunciationKind::transition;
            row.provenance = values.size() > 20 ? values[20].trim() : "estimated";
            row.confidence = static_cast<float>(number(values, 21, 0.0));
            if (values.size() > 22) row.segments = decodeSegments(values[22]);
            if (values.size() > 23) row.amplitudeEnvelope = decodeAmplitudeEnvelope(values[23]);
            row.nativeUnpitched = number(values, 24, 0.0) != 0.0;
            if (row.regionEndSeconds > row.regionStartSeconds) rows.push_back(std::move(row));
        }
    }
    if (!rows.empty()) return rows;

    struct Positioned { const ClipData* clip; const NoteData* note; double sourceStart; };
    std::vector<Positioned> notes;
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
            if (clip.sourceFile == audio)
                for (const auto& note : clip.notes)
                {
                    const auto ratio = clip.durationSeconds > 1.0e-9
                        ? clip.sourceDurationSeconds / clip.durationSeconds : 1.0;
                    notes.push_back({ &clip, &note,
                        clip.sourceOffsetSeconds + note.startSeconds * ratio });
                }
    std::stable_sort(notes.begin(), notes.end(), [](const auto& left, const auto& right)
    {
        return left.sourceStart < right.sourceStart;
    });
    // The same source may be placed many times on the timeline.  Wrench mode
    // describes the source file, so equal source regions are one HJM row rather
    // than one row per project placement.
    std::vector<Positioned> uniqueNotes;
    uniqueNotes.reserve(notes.size());
    for (const auto& item : notes)
    {
        const auto ratio = item.clip->durationSeconds > 1.0e-9
            ? item.clip->sourceDurationSeconds / item.clip->durationSeconds : 1.0;
        const auto sourceDuration = item.note->durationSeconds * ratio;
        const auto duplicate = std::any_of(uniqueNotes.begin(), uniqueNotes.end(),
            [&](const auto& existing)
            {
                const auto existingRatio = existing.clip->durationSeconds > 1.0e-9
                    ? existing.clip->sourceDurationSeconds / existing.clip->durationSeconds : 1.0;
                return std::abs(existing.sourceStart - item.sourceStart) < 0.0005
                    && std::abs(existing.note->durationSeconds * existingRatio - sourceDuration)
                        < 0.0005;
            });
        if (!duplicate) uniqueNotes.push_back(item);
    }
    notes = std::move(uniqueNotes);
    for (std::size_t index = 0; index < notes.size(); ++index)
    {
        const auto& item = notes[index];
        const auto ratio = item.clip->durationSeconds > 1.0e-9
            ? item.clip->sourceDurationSeconds / item.clip->durationSeconds : 1.0;
        SampleRegionSetting row;
        row.nativeUnpitched = item.note->nativeUnpitched;
        row.name = item.note->label.isNotEmpty()
            ? item.note->label : "note " + juce::String(index + 1);
        row.regionStartSeconds = std::max(0.0, item.sourceStart);
        row.regionEndSeconds = std::max(row.regionStartSeconds + 0.001,
            row.regionStartSeconds + item.note->durationSeconds * ratio);
        row.fixedDurationSeconds = std::min(row.regionEndSeconds - row.regionStartSeconds,
                                             item.note->consonantSeconds * ratio);
        row.alignmentSeconds = row.regionStartSeconds + row.fixedDurationSeconds;
        row.relativePitchCents = (item.note->midiNote - item.note->sourceMidiCenter) * 100.0;
        row.melodyneData = true;
        row.melodynePitchCenterCents = item.note->midiNote * 100.0;
        row.melodyneOriginalPitchCenterCents = item.note->sourceMidiCenter * 100.0;
        row.melodynePitchDrift = item.note->drift;
        row.melodynePitchModulation = item.note->modulation;
        row.melodyneFormantCents = item.note->formantSemitones * 100.0;
        // Melodyne amplitude is note-local.  Persisting the clip gain here
        // discarded the vocal's per-note level when the HJM file was loaded.
        row.melodyneAmplitude = item.note->gain;
        row.melodyneSibilantBalance = item.note->breath;
        row.melodyneAttackSeconds = item.note->consonantSeconds;
        rows.push_back(std::move(row));
    }
    if (rows.empty()) rows.push_back({ "region 1", 0.0, 0.5, 0.0, 0.0 });
    return rows;
}

bool SampleSettings::save(const juce::File& audio,
                          const std::vector<SampleRegionSetting>& input,
                          juce::String& error, const juce::String& audioId)
{
    auto rows = input;
    std::stable_sort(rows.begin(), rows.end(), [](const auto& left, const auto& right)
    {
        return left.regionStartSeconds < right.regionStartSeconds;
    });
    for (std::size_t index = 0; index < rows.size(); ++index)
    {
        auto& row = rows[index];
        row.hjmVersion = std::max(2, row.hjmVersion);
        if (row.provenance.isEmpty()) row.provenance = "estimated";
        if (row.segments.empty())
        {
            row.segments = nativeSegmentsFor(row);
            for (auto& segment : row.segments)
            {
                segment.sourceStartSeconds += row.regionStartSeconds;
                segment.sourceEndSeconds += row.regionStartSeconds;
                segment.alignmentSeconds += row.regionStartSeconds;
            }
        }
        if (row.role == NativeSegmentRole::unknown && !row.segments.empty())
            row.role = row.segments.front().role;
        row.regionStartSeconds = std::max(0.0, row.regionStartSeconds);
        row.regionEndSeconds = std::max(row.regionStartSeconds + 0.001, row.regionEndSeconds);
        row.alignmentSeconds = juce::jlimit(row.regionStartSeconds, row.regionEndSeconds,
                                            row.alignmentSeconds);
        row.fixedDurationSeconds = juce::jlimit(0.0, row.regionEndSeconds - row.regionStartSeconds,
                                                row.fixedDurationSeconds);
        if (row.name.isEmpty()) row.name = "region " + juce::String(index + 1);
    }
    // Only this audio's rows are merged into the folder-level document. The
    // codec validates and atomically publishes it, preserving sibling audio.
    return voicebankFileWritten(OttoMaterialIO::saveAudio(annotationFor(audio), audio, rows, error, {}, audioId));
}

bool SampleSettings::importOto(const juce::File& oto, const juce::File& audio,
                               double audioDuration,
                               std::vector<SampleRegionSetting>& rows,
                               juce::String& error)
{
    if (!oto.existsAsFile()) { error = "oto.ini not found"; return false; }
    rows.clear();
    for (const auto& raw : juce::StringArray::fromLines(decodeOtoText(oto)))
    {
        const auto equals = raw.indexOfChar('=');
        if (equals <= 0) continue;
        const auto wav = raw.substring(0, equals).trim();
        // An oto.ini normally describes a complete voicebank.  Wrench mode is
        // scoped to one source file, so only import rows belonging to that WAV
        // instead of accidentally applying every alias in the bank to it.
        if (audio != juce::File{}
            && !juce::File(wav.replaceCharacter('\\', '/')).getFileName()
                    .equalsIgnoreCase(audio.getFileName()))
            continue;
        auto fields = juce::StringArray::fromTokens(raw.substring(equals + 1), ",", "\"");
        if (fields.size() < 6) continue;
        const auto offset = std::max(0.0, fields[1].getDoubleValue() / 1000.0);
        const auto consonant = std::max(0.0, fields[2].getDoubleValue() / 1000.0);
        const auto cutoffMs = fields[3].getDoubleValue();
        const auto preutter = std::max(0.0, fields[4].getDoubleValue() / 1000.0);
        const auto overlap = fields[5].getDoubleValue() / 1000.0;
        SampleRegionSetting row;
        row.name = fields[0].trim().isNotEmpty() ? fields[0].trim()
                                                   : juce::File(wav).getFileNameWithoutExtension();
        row.regionStartSeconds = offset;
        row.fixedDurationSeconds = consonant;
        row.alignmentSeconds = offset + preutter;
        row.overlapSeconds = overlap;
        // UTAU uses a negative cutoff as the region length from offset, while
        // a positive cutoff trims that amount from the physical file end.
        row.regionEndSeconds = cutoffMs < 0.0
            ? offset + (-cutoffMs) / 1000.0
            : audioDuration > 0.0 ? audioDuration - cutoffMs / 1000.0
                                  : offset + std::max({ 0.05, consonant, preutter });
        if (audioDuration > 0.0)
            row.regionEndSeconds = juce::jlimit(offset + 0.001,
                                                std::max(offset + 0.001, audioDuration),
                                                row.regionEndSeconds);
        else row.regionEndSeconds = std::max(offset + 0.001, row.regionEndSeconds);
        row.alignmentSeconds = juce::jlimit(row.regionStartSeconds, row.regionEndSeconds,
                                            row.alignmentSeconds);
        row.fixedDurationSeconds = juce::jlimit(0.0,
            row.regionEndSeconds - row.regionStartSeconds, row.fixedDurationSeconds);
        row.hjmVersion = 2;
        // An alias (including '_' multipitch suffixes) never determines whole
        // pronunciation identity. OTO C/P lines use the same native zone builder.
        row.role = NativeSegmentRole::unknown;
        row.pronunciationKind = PronunciationKind::normal;
        row.provenance = "utau";
        row.confidence = 1.0f;
        row.segments = nativeSegmentsFor(row);
        for (auto& segment : row.segments)
        {
            segment.sourceStartSeconds += row.regionStartSeconds;
            segment.sourceEndSeconds += row.regionStartSeconds;
            segment.alignmentSeconds += row.regionStartSeconds;
        }
        rows.push_back(std::move(row));
    }
    if (rows.empty())
    {
        error = audio == juce::File{} ? "oto.ini contains no valid entries"
                                      : "oto.ini contains no entries for " + audio.getFileName();
        return false;
    }
    return true;
}

bool SampleSettings::exportOto(const juce::File& oto, const juce::File& audio,
                               const std::vector<SampleRegionSetting>& rows,
                               double audioDuration, juce::String& error)
{
    // Rows for this one audio file, as oto.ini lines.
    juce::StringArray mine;
    for (const auto& row : rows)
    {
        // Import interprets negative cutoff as a length from offset. Export a
        // positive tail trim instead so the exact region end round-trips.
        const auto cutoff = std::max(0.0, audioDuration - row.regionEndSeconds) * 1000.0;
        mine.add(audio.getFileName() + "=" + row.name + ","
            + juce::String(row.regionStartSeconds * 1000.0, 3) + ","
            + juce::String(row.fixedDurationSeconds * 1000.0, 3) + ","
            + juce::String(cutoff, 3) + ","
            + juce::String((row.alignmentSeconds - row.regionStartSeconds) * 1000.0, 3)
            + "," + juce::String(row.overlapSeconds * 1000.0, 3));
    }

    // Merge, never clobber: exporting one sample into a shared voicebank
    // oto.ini must preserve every other sample's entries.  Existing lines that
    // describe THIS audio file are replaced; all other lines are kept in place,
    // and this file's new rows take the position of its first old row (or the
    // end when it had none).
    juce::StringArray out;
    const auto prefix = audio.getFileName() + "=";
    auto inserted = false;
    if (oto.existsAsFile())
    {
        juce::String codecError;const auto document=backend::LegacyTextCodec::read(oto,codecError);if(!document){error=codecError;return false;}
        const auto existing = juce::StringArray::fromLines(document->text);
        for (auto line : existing)
        {
            if (line.trimStart().startsWithIgnoreCase(prefix))
            {
                if (!inserted) { out.addArray(mine); inserted = true; }
                continue; // drop the old rows for this audio
            }
            out.add(line);
        }
    }
    if (!inserted) out.addArray(mine);
    while (out.size() > 0 && out[out.size() - 1].trim().isEmpty())
        out.remove(out.size() - 1);

    if (!writeOtoTextPreservingEncoding(oto,out.joinIntoString("\n") + "\n",error))
    {
        if(error.isEmpty())error = "Could not write " + oto.getFullPathName();
        return false;
    }
    return true;
}

namespace
{
// A sample dropped into a voicebank has no oto row until someone writes one,
// and UTAU itself will still play it -- offsets simply default to zero.  Left
// out of the listing it cannot even be opened to be described, so the folder
// is scanned and anything unaccounted for is offered as an entry that has yet
// to be written (lineIndex -1).
void appendUnlistedAudio(const juce::File& root,
                         const juce::Array<juce::File>& otoFiles,
                         bool jieMode,
                         std::vector<VoicebankOtoEntry>& entries)
{
    if (!root.isDirectory()) return;
    juce::Array<juce::File> audioFiles;
    root.findChildFiles(audioFiles, juce::File::findFiles, true,
                        "*.wav;*.flac;*.aif;*.aiff");
    if (audioFiles.isEmpty()) return;

    std::set<juce::String> described;
    for (const auto& entry : entries)
        described.insert(entry.audioFile.getFullPathName().toLowerCase());

    for (const auto& file : audioFiles)
    {
        if (described.count(file.getFullPathName().toLowerCase()) > 0) continue;
        // The row belongs in the oto governing this sample's own folder.  Where
        // there is none, name the file it would be written to so saving can
        // create it rather than failing.
        auto governing = file.getParentDirectory().getChildFile("oto.ini");
        auto bestDepth = -1;
        for (const auto& oto : otoFiles)
        {
            const auto folder = oto.getParentDirectory();
            if (folder != file.getParentDirectory()
                && !file.isAChildOf(folder))
                continue;
            // Deepest wins: a sample is described by the nearest oto above it.
            const auto depth = folder.getFullPathName().length();
            if (depth > bestDepth) { bestDepth = depth; governing = oto; }
        }
        VoicebankOtoEntry entry;
        entry.otoFile = jieMode ? SampleSettings::jieClassicOtoFileFor(governing) : governing;
        entry.audioFile = file;
        // Keyed the way the oto file itself keys a sample: relative to the
        // folder that oto lives in.
        entry.sourceName = file.getRelativePathFrom(governing.getParentDirectory());
        entry.lineIndex = -1;
        entries.push_back(std::move(entry));
    }
}
}

std::vector<VoicebankOtoEntry> SampleSettings::loadVoicebankOto(
    const juce::File& root, juce::StringArray& warnings, bool jieMode,
    bool mouMode, const juce::File& onlyOtoFile)
{
    warnings.clear();
    std::vector<VoicebankOtoEntry> entries;
    if (!root.isDirectory())
    {
        warnings.add("Voicebank directory not found: " + root.getFullPathName());
        return entries;
    }

    juce::Array<juce::File> otoFiles;
    if (onlyOtoFile != juce::File{})
        otoFiles.add(onlyOtoFile.getParentDirectory().getChildFile("oto.ini"));
    else root.findChildFiles(otoFiles, juce::File::findFiles, true, "oto.ini");
    otoFiles.sort();
    // Each entry's oto file relative to the root, which is what the entries
    // are sorted by first.  Worked out once per file: asked inside the
    // comparison it was two path computations for every compare, and a
    // thousand-row bank kept under a long path spent seconds sorting.
    std::vector<juce::String> otoOrderKeys;
    for (const auto& originalOto : otoFiles)
    {
        const auto jieOto = jieClassicOtoFileFor(originalOto);
        const auto sourceOto = jieMode && jieOto.existsAsFile() ? jieOto : originalOto;
        // In Jie mode entries always point at their independent destination,
        // even before that destination has been seeded.  Saving can therefore
        // never accidentally fall back to the original oto.ini.
        const auto storageOto = jieMode ? jieOto : originalOto;
        const auto otoOrderKey = storageOto.getRelativePathFrom(root);
        auto malformed = 0;
        juce::String codecError;const auto document=backend::LegacyTextCodec::read(sourceOto,codecError);
        if(!document){warnings.add(codecError);continue;}
        const auto otoLines = juce::StringArray::fromLines(document->text);
        std::map<std::pair<juce::String, juce::String>, int> aliasCounts;
        for (int lineIndex = 0; lineIndex < otoLines.size(); ++lineIndex)
        {
            const auto& rawLine = otoLines[lineIndex];
            const auto line = rawLine.trim();
            if (line.isEmpty() || line.startsWithChar(';') || line.startsWithChar('#'))
                continue;
            const auto equals = line.indexOfChar('=');
            if (equals <= 0)
            {
                ++malformed;
                continue;
            }
            const auto wav = line.substring(0, equals).trim();
            const auto fields = splitCsv(line.substring(equals + 1));
            if (wav.isEmpty() || fields.size() < 6)
            {
                ++malformed;
                continue;
            }

            VoicebankOtoEntry entry;
            entry.otoFile = storageOto;
            entry.sourceEncoding=document->encoding;
            entry.sourceFingerprint=document->fingerprint;
            entry.sourceName = wav;
            entry.audioFile = originalOto.getParentDirectory().getChildFile(
                wav.replaceCharacter('\\', '/'));
            entry.alias = fields[0].trim();
            entry.aliasOccurrence = ++aliasCounts[{wav.toLowerCase(), entry.alias}];
            entry.offsetMs = fields[1].trim().getDoubleValue();
            entry.consonantMs = fields[2].trim().getDoubleValue();
            entry.cutoffMs = fields[3].trim().getDoubleValue();
            entry.preutteranceMs = fields[4].trim().getDoubleValue();
            entry.overlapMs = fields[5].trim().getDoubleValue();
            entry.lineIndex = lineIndex;
            entries.push_back(std::move(entry));
            otoOrderKeys.push_back(otoOrderKey);
        }
        if (malformed > 0)
            warnings.add(sourceOto.getRelativePathFrom(root) + ": "
                         + juce::String(malformed) + " malformed line(s)");
    }

    std::vector<std::size_t> order(entries.size());
    std::iota(order.begin(), order.end(), std::size_t { 0 });
    std::stable_sort(order.begin(), order.end(),
        [&entries, &otoOrderKeys](std::size_t left, std::size_t right)
    {
        const auto otoOrder = otoOrderKeys[left].compareNatural(otoOrderKeys[right]);
        if (otoOrder != 0) return otoOrder < 0;
        const auto fileOrder = entries[left].sourceName.compareNatural(entries[right].sourceName);
        return fileOrder != 0 ? fileOrder < 0
                              : entries[left].alias.compareNatural(entries[right].alias) < 0;
    });
    {
        std::vector<VoicebankOtoEntry> sorted;
        sorted.reserve(entries.size());
        for (const auto index : order) sorted.push_back(std::move(entries[index]));
        entries = std::move(sorted);
    }
    if (otoFiles.isEmpty()) warnings.add("No oto.ini found in voicebank directory");
    else if (entries.empty()) warnings.add("No valid oto.ini entries found");
    if (onlyOtoFile == juce::File{}) appendUnlistedAudio(root, otoFiles, jieMode, entries);
    mergeJieOto(entries);
    if (mouMode) mergeMouOto(entries);
    return entries;
}

std::vector<VoicebankOtoEntry> SampleSettings::loadAudioOto(const juce::File& audio,
    const juce::File& root, UtauMode mode, juce::StringArray& warnings)
{
    warnings.clear();
    if (!audio.existsAsFile() || !root.isDirectory()
        || !audio.isAChildOf(root)) return {};
    for (auto folder = audio.getParentDirectory();; folder = folder.getParentDirectory())
    {
        const auto classic = folder.getChildFile("oto.ini");
        if (classic.existsAsFile() || (mode == UtauMode::jie
            && folder.getChildFile("oto.jie.ini").existsAsFile()))
        {
            juce::StringArray localWarnings;
            auto entries = loadVoicebankOto(root, localWarnings, mode == UtauMode::jie,
                                           mode == UtauMode::mou, classic);
            warnings.addArray(localWarnings);
            std::erase_if(entries, [&](const auto& entry) { return entry.audioFile != audio; });
            if (!entries.empty()) return entries;
        }
        if (folder == root || folder.getParentDirectory() == folder) break;
    }
    return {};
}

std::optional<ClipData> SampleSettings::nativeAudioFromOto(const VoicebankOtoEntry& entry,
    UtauMode mode, double sourceDurationSeconds)
{
    if (!std::isfinite(sourceDurationSeconds) || sourceDurationSeconds <= 0
        || !std::isfinite(entry.offsetMs) || !std::isfinite(entry.cutoffMs)
        || !std::isfinite(entry.consonantMs)) return {};
    if (mode != UtauMode::classic && !entry.hasJieOto) return {};
    if (mode == UtauMode::mou)
    {
        if (entry.mouClasses.length() < 2 || entry.mouClasses.length() > 4) return {};
        for (const auto kind : entry.mouClasses) if (kind != 'C' && kind != 'V' && kind != 'S') return {};
    }
    const auto begin = juce::jlimit(0.0, sourceDurationSeconds, entry.offsetMs / 1000.0);
    const auto end = juce::jlimit(begin, sourceDurationSeconds, entry.cutoffMs < 0
        ? entry.offsetMs / 1000.0 - entry.cutoffMs / 1000.0
        : sourceDurationSeconds - entry.cutoffMs / 1000.0);
    const auto span = end - begin;
    if (span < 0.001) return {};
    const auto count = mode == UtauMode::classic ? 2
        : mode == UtauMode::jie ? 4 : mouRegionCount(entry.mouClasses);
    const std::array<double, 3> boundaries = mode == UtauMode::classic
        ? std::array<double, 3>{entry.consonantMs, 0, 0}
        : std::array<double, 3>{entry.jieOnsetMs, entry.jieGlideMs, entry.jieNucleusMs};
    ClipData clip;
    clip.sourceFile = entry.audioFile;
    clip.sourceOffsetSeconds = begin;
    clip.durationSeconds = clip.sourceDurationSeconds = span;
    double previous = 0;
    for (int i = 0; i < count; ++i)
    {
        if (i < count - 1 && !std::isfinite(boundaries[static_cast<std::size_t>(i)])) return {};
        const auto next = i == count - 1 ? span
            : juce::jlimit(previous, span, boundaries[static_cast<std::size_t>(i)] / 1000.0);
        if (next - previous > 1.e-6)
        {
            NoteData note;
            note.label = entryLookupName(entry);
            note.startSeconds = previous;
            note.durationSeconds = next - previous;
            note.nativeSourceStartSeconds = begin + previous;
            note.nativeSourceEndSeconds = begin + next;
            note.nativeProvenance = mode == UtauMode::classic ? "oto" : mode == UtauMode::jie ? "oto4" : "otomou";
            note.nativeConfidence = 1;
            if (mode == UtauMode::mou)
            {
                const auto kind = entry.mouClasses[i];
                note.nativeRole = kind == 'C' ? NativeSegmentRole::consonant
                    : kind == 'S' ? NativeSegmentRole::silence : NativeSegmentRole::vowel;
            }
            else if (mode == UtauMode::jie)
            {
                const NativeSegmentRole roles[]{NativeSegmentRole::consonant, NativeSegmentRole::transition,
                    NativeSegmentRole::vowel, NativeSegmentRole::ending};
                note.nativeRole = roles[i];
            }
            else note.nativeRole = i == 0 ? NativeSegmentRole::consonant : NativeSegmentRole::vowel;
            note.nativeUnpitched = note.nativeRole == NativeSegmentRole::silence;
            note.sourceMidiCenter = -1;
            note.utauAutoPitchTransition = false;
            note.nativeSegments.push_back({"segment_1", note.label, note.nativeRole, 0,
                note.durationSeconds, note.nativeProvenance, 1, note.durationSeconds, 0, true, 1});
            note.contour = {{0, 0, 0, !note.nativeUnpitched},
                            {note.durationSeconds, 0, 0, !note.nativeUnpitched}};
            clip.notes.push_back(std::move(note));
        }
        previous = next;
    }
    return clip;
}

bool SampleSettings::updateVoicebankOtoEntry(const VoicebankOtoEntry& original,
                                             const VoicebankOtoEntry& updated,
                                             juce::String& error)
{
    if (!original.otoFile.existsAsFile())
    {
        // Writing the first row of a Jie oto that has not been seeded yet: take
        // the classic file beside it as the starting point, the way duplicating
        // an alias does.  Without this a sample with no row at all could be
        // listed in Jie mode but never saved.
        const auto sibling = original.otoFile.getParentDirectory().getChildFile("oto.ini");
        if (original.lineIndex >= 0 || !sibling.existsAsFile()
            || !voicebankFileWritten(sibling.copyFileTo(original.otoFile)))
        {
            error = "oto.ini not found: " + original.otoFile.getFullPathName();
            return false;
        }
    }

    juce::String codecError;const auto document=backend::LegacyTextCodec::read(original.otoFile,codecError);
    if(!document){error=codecError;return false;}
    if(original.sourceFingerprint.isNotEmpty()&&original.sourceFingerprint!=document->fingerprint)
    {error=juce::String::fromUTF8("OTO 文件已被其他操作修改，请刷新音源后重试。");return false;}
    const auto decoded = document->text;
    auto lines = juce::StringArray::fromLines(decoded);
    auto targetLine = original.lineIndex;
    const auto lineMatchesSource = [&original](const juce::String& candidate)
    {
        const auto equals = candidate.indexOfChar('=');
        return equals > 0 && candidate.substring(0, equals).trim() == original.sourceName;
    };
    if (!juce::isPositiveAndBelow(targetLine, lines.size())
        || !lineMatchesSource(lines[targetLine]))
    {
        targetLine = -1;
        for (int index = 0; index < lines.size(); ++index)
            if (lineMatchesSource(lines[index]))
            {
                const auto equals = lines[index].indexOfChar('=');
                const auto fields = splitCsv(lines[index].substring(equals + 1));
                if (!fields.isEmpty() && (fields[0].trim() == original.alias
                    || targetLine < 0))
                    targetLine = index;
                if (!fields.isEmpty() && fields[0].trim() == original.alias) break;
            }
    }
    if (!juce::isPositiveAndBelow(targetLine, lines.size()))
    {
        // A sample that had no row yet gets one appended.  Anything else means
        // the row was there when the list was built and has since gone.
        if (original.lineIndex >= 0)
        {
            error = "The selected oto.ini entry no longer exists";
            return false;
        }
        while (!lines.isEmpty() && lines[lines.size() - 1].trim().isEmpty())
            lines.remove(lines.size() - 1);
        lines.add(otoEntryText(updated));
    }
    else
    {
        const auto oldLine=lines[targetLine];const auto eq=oldLine.indexOfChar('=');juce::StringArray fields;fields.addTokens(oldLine.substring(eq+1),",","\"");
        if(fields.size()>=6)
        {
            if(updated.alias!=original.alias)fields.set(0,updated.alias);
            const double before[]{original.offsetMs,original.consonantMs,original.cutoffMs,original.preutteranceMs,original.overlapMs};
            const double after[]{updated.offsetMs,updated.consonantMs,updated.cutoffMs,updated.preutteranceMs,updated.overlapMs};
            for(int i=0;i<5;++i)if(before[i]!=after[i])fields.set(i+1,otoNumber(after[i]));
            lines.set(targetLine,(updated.sourceName==original.sourceName?oldLine.substring(0,eq):updated.sourceName)+"="+fields.joinIntoString(","));
        }
        else lines.set(targetLine,otoEntryText(updated));
    }

    const auto lineEnding = decoded.contains("\r\n") ? juce::String("\r\n")
                                                        : juce::String("\n");
    auto output = lines.joinIntoString(lineEnding);
    const auto originalLines=backend::usttext::lines(decoded);
    if(targetLine>=0&&(size_t)targetLine<originalLines.size())
    {output.clear();output.preallocateBytes(decoded.getNumBytesAsUTF8()+64);for(size_t i=0;i<originalLines.size();++i)output+=(i==(size_t)targetLine?lines[targetLine]:originalLines[i].body)+originalLines[i].ending;}

    if (!voicebankFileWritten(backend::LegacyTextCodec::write(original.otoFile,output,*document,error)))
        return false;

    // OTO edits are authoritative for UTAU banks. Do not mirror them into HJM
    // implicitly: HJM is a separate native-material storage choice and must be
    // created only by an explicit user action.
    return true;
}

std::uint64_t SampleSettings::voicebankFilesRevision()
{
    return voicebankFilesRevisionCounter().load(std::memory_order_relaxed);
}

juce::File SampleSettings::jieClassicOtoFileFor(const juce::File& otoFile)
{
    if (otoFile.getFileName().equalsIgnoreCase("oto.jie.ini")) return otoFile;
    return otoFile.getParentDirectory().getChildFile("oto.jie.ini");
}

bool SampleSettings::updateJieVoicebankOtoEntry(const VoicebankOtoEntry& original,
                                                const VoicebankOtoEntry& updated,
                                                juce::String& error)
{
    const auto target = jieClassicOtoFileFor(original.otoFile);
    if (!target.existsAsFile())
    {
        const auto source = original.otoFile.getFileName().equalsIgnoreCase("oto.jie.ini")
            ? original.otoFile.getParentDirectory().getChildFile("oto.ini")
            : original.otoFile;
        if (!source.existsAsFile())
        {
            error = "Original oto.ini not found: " + source.getFullPathName();
            return false;
        }
        if (!voicebankFileWritten(source.copyFileTo(target)))
        {
            error = "Could not create independent Jie oto: " + target.getFullPathName();
            return false;
        }
    }

    auto targetOriginal = original;
    auto targetUpdated = updated;
    targetOriginal.otoFile = target;
    targetUpdated.otoFile = target;
    // Jie timing must not overwrite the classic mode's shared legacy sidecar.
    // Rendering now reads the selected oto file directly, so no Jie sidecar is
    // required here.
    targetUpdated.audioFile = juce::File();
    return updateVoicebankOtoEntry(targetOriginal, targetUpdated, error);
}

bool SampleSettings::duplicateVoicebankOtoEntry(const VoicebankOtoEntry& source,
                                                const juce::String& newAlias,
                                                bool jieMode,
                                                juce::String& error)
{
    const auto alias = newAlias.trim();
    if (alias.isEmpty() || alias.containsAnyOf(",\r\n"))
    {
        error = "Alias must not be empty or contain comma/newline characters";
        return false;
    }

    auto target = source.otoFile;
    if (jieMode)
    {
        target = jieClassicOtoFileFor(source.otoFile);
        if (!target.existsAsFile())
        {
            const auto original = source.otoFile.getFileName().equalsIgnoreCase("oto.jie.ini")
                ? source.otoFile.getParentDirectory().getChildFile("oto.ini")
                : source.otoFile;
            if (!original.existsAsFile() || !voicebankFileWritten(original.copyFileTo(target)))
            {
                error = "Could not create independent Jie oto: " + target.getFullPathName();
                return false;
            }
        }
    }
    if (!target.existsAsFile())
    {
        error = "OTO file not found: " + target.getFullPathName();
        return false;
    }

    const auto decoded = decodeOtoText(target);
    auto lines = juce::StringArray::fromLines(decoded);
    for (const auto& rawLine : lines)
    {
        const auto equals = rawLine.indexOfChar('=');
        if (equals <= 0) continue;
        const auto fields = splitCsv(rawLine.substring(equals + 1));
        if (!fields.isEmpty() && fields[0].trim().equalsIgnoreCase(alias))
        {
            error = "Alias already exists: " + alias;
            return false;
        }
    }

    auto copied = source;
    copied.otoFile = target;
    copied.alias = alias;
    copied.aliasOccurrence = 1;
    lines.add(otoEntryText(copied));
    const auto lineEnding = decoded.contains("\r\n") ? juce::String("\r\n")
                                                        : juce::String("\n");
    const auto output = lines.joinIntoString(lineEnding) + lineEnding;
    if (!writeOtoTextPreservingEncoding(target, output, error)) return false;

    // A copied Jie alias intentionally starts with the same four-region
    // boundaries as its source.  No audio file is duplicated.
    if (jieMode && source.hasJieOto)
    {
        copied.hasJieOto = true;
        if (!updateJieOtoEntry(copied, copied, error)) return false;
    }
    return true;
}

bool SampleSettings::importVoicebank(const juce::File& root, juce::StringArray& audioFiles,
                                     int& sidecarsWritten, int& regionsWritten,
                                     juce::StringArray& warnings)
{
    audioFiles.clear();
    warnings.clear();
    sidecarsWritten = 0;
    regionsWritten = 0;
    juce::Array<juce::File> otoFiles;
    if (root.existsAsFile() && root.getFileName().equalsIgnoreCase("oto.ini"))
        otoFiles.add(root);
    else if (root.isDirectory())
    {
        juce::Array<juce::File> candidates;
        root.findChildFiles(candidates, juce::File::findFiles, true, "*");
        for (const auto& candidate : candidates)
            if (candidate.getFileName().equalsIgnoreCase("oto.ini")) otoFiles.add(candidate);
    }
    if (otoFiles.isEmpty())
    {
        // A native HJM bank no longer needs an OTO source file.  Register its
        // annotated audio directly so a bank remains reusable after the one
        // time UTAU -> HJM conversion.
        juce::Array<juce::File> nativeAudio;
        if (root.isDirectory())
            root.findChildFiles(nativeAudio, juce::File::findFiles, true, "*");
        for (const auto& sample : nativeAudio)
        {
            if (!sample.hasFileExtension("wav;flac;aif;aiff;mp3;ogg")) continue;
            if (!hasNativeAnnotation(sample)) continue;
            const auto rows = loadOrDerive(sample, ProjectData{});
            if (rows.empty()) continue;
            audioFiles.addIfNotAlreadyThere(sample.getFullPathName(), false);
            ++sidecarsWritten;
            regionsWritten += static_cast<int>(rows.size());
        }
        if (audioFiles.isEmpty())
            warnings.add("oto.ini and HJM annotations not found under " + root.getFullPathName());
        return !audioFiles.isEmpty();
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    for (const auto& oto : otoFiles)
    {
        juce::Array<juce::File> samples;
        oto.getParentDirectory().findChildFiles(samples, juce::File::findFiles, false, "*");
        for (const auto& sample : samples)
        {
            if (!sample.hasFileExtension("wav;flac;aif;aiff;mp3;ogg")) continue;
            audioFiles.addIfNotAlreadyThere(sample.getFullPathName(), false);
            auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(sample));
            if (reader == nullptr || reader->sampleRate <= 0.0) continue;
            const auto duration = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
            // Registering a UTAU bank is read-only by default. Keep OTO as the
            // authority and do not create HJM sidecars as a hidden conversion.
            // HJM creation remains an explicit native-material action.
            std::vector<SampleRegionSetting> rows;
            juce::String error;
            if (!importOto(oto, sample, duration, rows, error)) continue;
            regionsWritten += static_cast<int>(rows.size());
        }
    }
    return !audioFiles.isEmpty();
}

// ---------------------------------------------------------------------------
// Jie-oto (oto4.ini): the four-region companion to oto.ini
//
// A comment immediately before each generated row identifies the original
// alias, including an empty alias or a repeated occurrence on the same WAV.
// Untagged legacy rows are matched by WAV and offset.
//
//     <wav>=<oto_offset>,<b1>,<b2>,<b3>[,w1..w4][,mn1..mn4][,mx1..mx4]
//
// b1..b3 are milliseconds relative to the offset and split the sample into
// onset / glide / nucleus / coda.  Fields past b3 are optional per-entry
// stretch policy that the WCSNDM engine reads; this editor never writes them
// but preserves whatever is already on the row.
//
// The file is called oto4.ini on disk because that is the name the engine
// looks for; the interface calls it Jie-oto.
// ---------------------------------------------------------------------------
namespace
{
constexpr double jieOffsetTolerance = 0.5;   // ms

constexpr auto aliasPrefix = ";@oto-alias ";

juce::String aliasMarker(const VoicebankOtoEntry& entry)
{
    return juce::String(aliasPrefix) + juce::String(entry.aliasOccurrence) + "=" + entry.alias;
}

struct JieRow
{
    juce::String wav, alias, classes;
    int occurrence = 0;  // zero denotes an old row shared by WAV and offset
    double offsetMs = 0.0;
    juce::StringArray fields;  // offset, boundaries and optional stretch policy
    int lineIndex = -1;
};

juce::String takeClassString(juce::StringArray& fields);

struct RegionRows
{
    std::map<juce::String, std::vector<JieRow>> byRecording;

    const JieRow* find(const VoicebankOtoEntry& entry, bool preferAnnotation = false) const
    {
        const auto bucket = byRecording.find(entry.sourceName.toLowerCase());
        if (bucket == byRecording.end()) return nullptr;
        const JieRow* best = nullptr;
        double bestDistance = jieOffsetTolerance;
        int bestRank = 0;
        for (const auto& row : bucket->second)
        {
            if (row.occurrence && (row.alias != entry.alias || row.occurrence != entry.aliasOccurrence))
                continue;
            const auto distance = std::abs(row.offsetMs - entry.offsetMs);
            if (!row.occurrence && distance > jieOffsetTolerance) continue;
            // Explicit identities survive edits to the independent timing.
            const int rank = row.occurrence ? 2 : 1;
            if (rank < bestRank || (rank == bestRank && distance > bestDistance)) continue;
            if (preferAnnotation && rank == bestRank && distance == bestDistance && best
                && best->classes.isNotEmpty() && best->classes != "CVVV" && row.classes == "CVVV") continue;
            best = &row;
            bestDistance = distance;
            bestRank = rank;
        }
        return best;
    }
};

RegionRows parseRegionRows(const juce::StringArray& lines)
{
    RegionRows rows;
    for (int index = 0; index < lines.size(); ++index)
    {
        const auto line = lines[index].trim();
        if (line.isEmpty() || line.startsWithChar(';') || line.startsWithChar('#')) continue;
        const auto equals = line.indexOfChar('=');
        if (equals <= 0) continue;
        JieRow row;
        row.wav = line.substring(0, equals).trim();
        row.fields = splitCsv(line.substring(equals + 1));
        row.classes = takeClassString(row.fields);
        if (row.fields.size() < (row.classes.isEmpty() ? 4 : row.classes.length())) continue;
        row.offsetMs = row.fields[0].trim().getDoubleValue();
        row.lineIndex = index;
        const auto marker = index > 0 ? lines[index - 1].trimStart() : juce::String{};
        if (marker.startsWith(aliasPrefix))
        {
            const auto identity = marker.substring(juce::String(aliasPrefix).length());
            const auto split = identity.indexOfChar('=');
            const auto ordinal = identity.substring(0, split);
            if (split > 0 && ordinal.containsOnly("0123456789") && ordinal.getIntValue() > 0)
            {
                row.occurrence = ordinal.getIntValue();
                row.alias = identity.substring(split + 1);
            }
        }
        rows.byRecording[row.wav.toLowerCase()].push_back(std::move(row));
    }
    return rows;
}

RegionRows readJieRows(const juce::File& file)
{
    return file.existsAsFile() ? parseRegionRows(juce::StringArray::fromLines(decodeOtoText(file))) : RegionRows{};
}

juce::String jieNumber(double value)
{
    if (std::abs(value) < 0.0005) value = 0.0;
    auto text = juce::String(value, 3);
    while (text.containsChar('.') && text.endsWithChar('0')) text = text.dropLastCharacters(1);
    if (text.endsWithChar('.')) text = text.dropLastCharacters(1);
    return text;
}

// 谋-oto (otomou.ini): the Jie row with a class string in front.
// ASCII on purpose.  An oto file whose rows carry CP932 aliases is decoded as
// CP932, so a non-ASCII comment written here comes back re-encoded and is
// written out corrupted a little further each time.  Nothing but a human reads
// these lines, so they say it in ASCII and the question never arises.
juce::StringArray mouHeaderLines()
{
    juce::StringArray header;
    header.add("; otomou.ini - per-region phoneme classes for the Mou UTAU mode");
    header.add("; <wav>=<classes>,<oto_offset>,<b1>,<b2>,<b3>[,policy...]");
    header.add("; classes: one letter per region, C consonant / V vowel / S silence.");
    header.add(";          its length is the region count, two to four, and the");
    header.add(";          letters say which part is the vowel.");
    header.add("; All three boundaries are always written, whatever the count: the");
    header.add("; class string alone decides how many regions there are, and the");
    header.add("; ones it does not reach are kept so a different split can use them.");
    return header;
}

// The row for one entry.  All three boundaries, whatever the count: the
// class string alone says how many regions there are, so the ones the count
// does not reach are carried rather than dropped -- otherwise switching an
// entry down to two regions and back up to four reads them back as zero.  It
// also keeps field 4 meaning "policy" for every row, short ones included.
juce::String mouRowText(const VoicebankOtoEntry& entry, const juce::String& classes,
                        const juce::StringArray& extras)
{
    juce::StringArray fields;
    fields.add(classes);
    fields.add(jieNumber(entry.offsetMs));
    fields.add(jieNumber(entry.jieOnsetMs));
    fields.add(jieNumber(entry.jieGlideMs));
    fields.add(jieNumber(entry.jieNucleusMs));
    for (const auto& extra : extras) fields.add(extra);
    return entry.sourceName + "=" + fields.joinIntoString(",");
}

juce::String jieRowText(const VoicebankOtoEntry& entry, const juce::StringArray& extras)
{
    juce::StringArray fields;
    fields.add(jieNumber(entry.offsetMs));
    fields.add(jieNumber(entry.jieOnsetMs));
    fields.add(jieNumber(entry.jieGlideMs));
    fields.add(jieNumber(entry.jieNucleusMs));
    for (const auto& extra : extras) fields.add(extra);
    return entry.sourceName + "=" + fields.joinIntoString(",");
}

double jieEntryEndMs(const VoicebankOtoEntry& entry, double durationMs)
{
    return entry.cutoffMs < 0.0 ? entry.offsetMs - entry.cutoffMs
                                : durationMs - entry.cutoffMs;
}

// Original OTO rows determine which pronunciations exist. The independent
// table may supply different timing for those same pronunciations.
bool originalOtoGroups(const juce::File& root, bool ensureIndependent,
                       std::map<juce::String, std::vector<VoicebankOtoEntry>>& groups,
                       juce::String& error)
{
    groups.clear();
    juce::Array<juce::File> files;
    if (root.isDirectory())
        root.findChildFiles(files, juce::File::findFiles, true, "oto.ini");
    if (files.isEmpty())
    {
        error = "No oto.ini found under " + root.getFullPathName();
        return false;
    }
    const auto readRows = [&](const juce::File& file, bool jie)
    {
        juce::StringArray warnings;
        auto rows = SampleSettings::loadVoicebankOto(root, warnings, jie, false, file);
        std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.lineIndex < b.lineIndex; });
        return rows;
    };
    const auto identity = [](const VoicebankOtoEntry& row)
    {
        return std::make_tuple(row.sourceName.toLowerCase(), row.alias, row.aliasOccurrence);
    };
    for (const auto& original : files)
    {
        const auto source = backend::LegacyTextCodec::read(original, error);
        if (!source) return false;
        auto& rows = groups[original.getFullPathName()];
        rows = readRows(original, false);
        const auto independent = SampleSettings::jieClassicOtoFileFor(original);
        if (!independent.existsAsFile())
        {
            if (!ensureIndependent) continue;
            if (!voicebankFileWritten(backend::LegacyTextCodec::writeBytes(independent, source->bytes, {}, error)))
                return false;
            for (auto& row : rows) row.otoFile = independent;
            continue;
        }
        auto existing = readRows(original, true);
        if (rows.size() == existing.size()
            && std::equal(rows.begin(), rows.end(), existing.begin(),
                          [&](const auto& a, const auto& b) { return identity(a) == identity(b); }))
        {
            rows = std::move(existing);
            continue;
        }

        const auto saved = backend::LegacyTextCodec::read(independent, error);
        if (!saved) return false;
        if (!existing.empty() && saved->fingerprint != existing.front().sourceFingerprint)
        {
            error = "Independent OTO was edited during conversion: " + independent.getFullPathName();
            return false;
        }
        const auto savedLines = juce::StringArray::fromLines(saved->text);
        const auto sourceLines = juce::StringArray::fromLines(source->text);
        std::map<decltype(identity(VoicebankOtoEntry{})), int> lineByIdentity;
        for (const auto& row : existing) lineByIdentity.emplace(identity(row), row.lineIndex);
        juce::StringArray wanted;
        for (const auto& row : rows)
        {
            if (row.sourceFingerprint != source->fingerprint)
            {
                error = "Original OTO was edited during conversion: " + original.getFullPathName();
                return false;
            }
            const auto found = lineByIdentity.find(identity(row));
            wanted.add(found == lineByIdentity.end() ? sourceLines[row.lineIndex] : savedLines[found->second]);
        }
        // Replace only the previous data slots. Keep comments, blank lines,
        // unrecognised text and the original spelling of retained timing rows.
        auto out = savedLines;
        for (int i = static_cast<int>(existing.size()) - 1; i >= 0; --i)
        {
            const int line = existing[static_cast<size_t>(i)].lineIndex;
            if (i < wanted.size()) out.set(line, wanted[i]);
            else out.remove(line);
        }
        int at = existing.empty() ? out.size() : existing.back().lineIndex + 1;
        if (existing.empty() && at > 0 && out[at - 1].isEmpty()) --at;
        for (int i = static_cast<int>(existing.size()); i < wanted.size(); ++i)
            out.insert(at++, wanted[i]);
        const auto newline = saved->text.contains("\r\n") ? "\r\n" : saved->text.containsChar('\r') ? "\r" : "\n";
        const auto backup = independent.getParentDirectory().getNonexistentChildFile("oto.jie.before-alias-sync", ".bak", false);
        if (!independent.copyFileTo(backup))
        {
            error = "Could not back up " + independent.getFullPathName();
            return false;
        }
        if (!voicebankFileWritten(backend::LegacyTextCodec::write(independent, out.joinIntoString(newline), *saved, error)))
            return false;
        rows = readRows(original, true);
    }
    return true;
}

juce::StringArray jieHeaderLines()
{
    juce::StringArray header;
    header.add("; oto4.ini - four-region (Jie) oto for the WCSNDM engine");
    header.add("; <wav>=<oto_offset>,<onset|glide>,<glide|nucleus>,<nucleus|coda>");
    header.add("; the three boundaries are milliseconds relative to the oto offset");
    return header;
}
}

juce::File SampleSettings::jieOtoFileFor(const juce::File& otoFile)
{
    return otoFile.getParentDirectory().getChildFile("oto4.ini");
}

juce::File SampleSettings::mouOtoFileFor(const juce::File& otoFile)
{
    // 谋•OTO, read only in 谋•UTAU mode.  Its rows are oto4 rows with an
    // optional class string in front, so the same parser reads both and a
    // voicebank can start from a copy of its oto4.ini.
    return otoFile.getParentDirectory().getChildFile("otomou.ini");
}

namespace
{
// A leading token made only of class letters, exactly one per region.  Only
// class letters and the right length count: half a class string ("CV,") would
// otherwise read as a wildcard row whose boundaries are right and whose
// annotation quietly went missing, which is the same rule the engine applies.
juce::String takeClassString(juce::StringArray& fields)
{
    // The length is the region count: two, three or four.  A 谋 entry says
    // how many parts it has by how many letters it writes, and which of them
    // is the vowel by where it puts the V.
    if (fields.isEmpty()) return {};
    const auto head = fields[0].trim().toUpperCase();
    if (head.length() < 2 || head.length() > 4) return {};
    for (auto c : head)
        if (c != 'C' && c != 'V' && c != 'S') return {};
    fields.remove(0);
    return head;
}
}  // namespace

int SampleSettings::mouRegionCount(const juce::String& classes)
{
    const auto length = classes.trim().length();
    return length >= 2 && length <= 4 ? length : 4;
}

juce::String SampleSettings::mouClassesForCount(const juce::String& classes, int count)
{
    count = juce::jlimit(2, 4, count);
    auto from = classes.trim().toUpperCase();
    if (from.length() < 2) from = "CVVV";
    juce::String next;
    for (int index = 0; index < count; ++index)
    {
        // Avoid forming an unsigned ternary result on platforms where wchar_t
        // is unsigned: juce::String::operator+= has no unsigned-int overload.
        if (index < from.length()) next += from[index];
        else next += 'V';
    }
    return next;
}

namespace
{
void mergeRegions(std::vector<VoicebankOtoEntry>& entries, bool mou)
{
    std::map<juce::String, RegionRows> cache;
    for (auto& entry : entries)
    {
        const auto file = mou ? SampleSettings::mouOtoFileFor(entry.otoFile)
                              : SampleSettings::jieOtoFileFor(entry.otoFile);
        auto [it, inserted] = cache.try_emplace(file.getFullPathName());
        if (inserted) it->second = readJieRows(file);
        const auto* row = it->second.find(entry);
        if (!row || (mou && row->classes.isEmpty())) continue;
        entry.hasJieOto = true;
        entry.jieOnsetMs = row->fields[1].getDoubleValue();
        entry.jieGlideMs = row->fields[2].getDoubleValue();
        entry.jieNucleusMs = row->fields[3].getDoubleValue();
        if (mou) entry.mouClasses = row->classes;
        entry.aliasRegionPolicy = row->occurrence ? std::optional(row->fields.joinIntoString(",", 4)) : std::nullopt;
    }
}
}

void SampleSettings::mergeMouOto(std::vector<VoicebankOtoEntry>& entries) { mergeRegions(entries, true); }
void SampleSettings::mergeJieOto(std::vector<VoicebankOtoEntry>& entries) { mergeRegions(entries, false); }

namespace
{
bool generateRegions(const juce::File& root, bool mou, int& written, int& kept, int& removed,
                     juce::String& error)
{
    written = kept = removed = 0;
    std::map<juce::String, std::vector<VoicebankOtoEntry>> groups;
    if (!originalOtoGroups(root, !mou, groups, error)) return false;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    for (const auto& [name, entries] : groups)
    {
        const juce::File timing(name);
        const auto target = mou ? SampleSettings::mouOtoFileFor(timing) : SampleSettings::jieOtoFileFor(timing);
        const auto old = decodeOtoText(target);
        const auto oldLines = juce::StringArray::fromLines(old);
        const auto existing = parseRegionRows(oldLines);
        const auto eol = old.isEmpty() ? juce::String("\n") : backend::usttext::eol(old);
        auto lines = target.existsAsFile() ? juce::StringArray{} : (mou ? mouHeaderLines() : jieHeaderLines());
        std::set<int> dataLines, reusedLines;
        for (const auto& [_, rows] : existing.byRecording)
            for (const auto& row : rows) dataLines.insert(row.lineIndex);
        if (target.existsAsFile())
            for (int i = 0; i < oldLines.size(); ++i)
            {
                const auto line = oldLines[i].trim();
                if (line.isEmpty() || line.startsWith(aliasPrefix) || dataLines.count(i)) continue;
                if (!line.startsWithChar(';') && !line.startsWithChar('#') && line.containsChar('='))
                    dataLines.insert(i);
                else
                    lines.add(oldLines[i]);
            }
        std::map<juce::String, double> durations;
        for (auto entry : entries)
        {
            lines.add(aliasMarker(entry));
            if (const auto* row = existing.find(entry, mou))
            {
                auto fields = row->fields;
                fields.set(0, jieNumber(entry.offsetMs));
                if (mou) fields.insert(0, row->classes.isEmpty() ? juce::String("CVVV") : row->classes);
                lines.add(entry.sourceName + "=" + fields.joinIntoString(","));
                reusedLines.insert(row->lineIndex);
                ++kept;
                continue;
            }
            if (!entry.hasJieOto)
            {
                auto [it, fresh] = durations.try_emplace(entry.audioFile.getFullPathName(), 0.0);
                if (fresh)
                    if (auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(entry.audioFile)))
                        if (reader->sampleRate > 0.0)
                            it->second = 1000.0 * double(reader->lengthInSamples) / reader->sampleRate;
                const auto span = std::max(0.0, jieEntryEndMs(entry, it->second) - entry.offsetMs);
                entry.jieOnsetMs = juce::jlimit(0.0, span, entry.consonantMs);
                entry.jieGlideMs = entry.jieOnsetMs;
                entry.jieNucleusMs = span;
            }
            lines.add(mou ? mouRowText(entry, "CVVV", {}) : jieRowText(entry, {}));
            ++written;
        }
        const auto output = lines.joinIntoString(eol) + eol;
        if (old == output) continue;
        const auto obsolete = int(dataLines.size() - reusedLines.size());
        if (obsolete)
        {
            const auto backup = target.getParentDirectory()
                .getNonexistentChildFile(target.getFileNameWithoutExtension() + ".before-aliases", ".bak", false);
            if (!target.copyFileTo(backup))
            {
                error = "Could not back up " + target.getFullPathName();
                return false;
            }
        }
        if (!writeOtoTextPreservingEncoding(target, output, error, &old)) return false;
        removed += obsolete;
    }
    return true;
}
}

bool SampleSettings::createJieOto(const juce::File& root, int& written, int& kept, juce::String& error)
{
    int removed;
    return generateRegions(root, false, written, kept, removed, error);
}

bool SampleSettings::createJieOtoFromMou(const juce::File& root,
                                         JieFromMouResult& result, juce::String& error)
{
    result = {}; error.clear();
    juce::StringArray warnings;
    const auto entries = loadVoicebankOto(root, warnings, true);
    std::map<juce::String, std::vector<const VoicebankOtoEntry*>> groups;
    for (const auto& entry : entries)
        if (entry.lineIndex >= 0) groups[entry.otoFile.getFullPathName()].push_back(&entry);
    if (groups.empty())
    {
        error = juce::String::fromUTF8("没有可匹配的界 OTO 条目：") + root.getFullPathName();
        return false;
    }
    for (const auto& group : groups)
    {
        const juce::File timingFile(group.first);
        const auto mouFile = mouOtoFileFor(timingFile);
        if (mouFile.existsAsFile() && !backend::LegacyTextCodec::read(mouFile, error)) return false;
        const auto source = readJieRows(mouFile);
        const auto target = jieOtoFileFor(timingFile);
        backend::LegacyTextDocument document;
        if (target.existsAsFile())
        {
            const auto read = backend::LegacyTextCodec::read(target, error);
            if (!read) return false;
            document = *read;
        }
        else
        {
            document.codePage = backend::LegacyTextCodec::directoryCodePage(target.getParentDirectory());
            if (document.codePage == 0)
            {
                const auto original = backend::LegacyTextCodec::read(timingFile.existsAsFile()
                    ? timingFile : target.getSiblingFile("oto.ini"), error);
                if (!original) return false;
                document.codePage = original->codePage;
            }
            document.bom = document.codePage == 65001;
        }
        auto lines = backend::usttext::lines(document.text);
        const auto existing = readJieRows(target);
        std::set<juce::String> handled;
        std::map<int, juce::StringArray> expanded;
        std::set<int> stillShared;
        int changed = 0;
        for (const auto* entry : group.second)
        {
            const auto* from = source.find(*entry);
            const auto* row = existing.find(*entry);
            const bool named = (from && from->occurrence) || (row && row->occurrence);
            const auto key = entry->sourceName.toLowerCase() + "\n" + juce::String(entry->offsetMs, 9);
            if (!named && !handled.insert(key).second) continue;
            const auto skipped = [&] {
                if (row && !row->occurrence) stillShared.insert(row->lineIndex);
                ++result.skipped;
            };
            if (!from || from->classes.length() != 4) { skipped(); continue; }
            auto fields = from->fields;
            bool valid = fields.size() >= 4;
            double previous = 0.0;
            for (int i = 0; valid && i < 4; ++i)
            {
                const auto token = fields[i].trim();
                const auto utf = token.toUTF8(); char* end = nullptr;
                const auto value = std::strtod(utf.getAddress(), &end);
                valid = token.isNotEmpty() && end != utf.getAddress() && *end == '\0'
                    && std::isfinite(value) && value >= 0.0 && (i < 2 || value >= previous);
                previous = value;
            }
            if (!valid) { skipped(); continue; }
            fields.set(0, jieNumber(entry->offsetMs));
            const auto text = entry->sourceName + "=" + fields.joinIntoString(",");
            if (named && row && !row->occurrence)
            {
                auto& replacement = expanded[row->lineIndex];
                replacement.add(aliasMarker(*entry));
                replacement.add(text);
            }
            else if (row && juce::isPositiveAndBelow(row->lineIndex, static_cast<int>(lines.size())))
            {
                auto& line = lines[static_cast<std::size_t>(row->lineIndex)];
                if (!named) stillShared.insert(row->lineIndex);
                if (line.body.trim() == text) { ++result.unchanged; continue; }
                line.body = text;
            }
            else
            {
                const auto eol = backend::usttext::eol(document.text);
                if (!lines.empty() && lines.back().ending.isEmpty()) lines.back().ending = eol;
                if (named) lines.push_back({ aliasMarker(*entry), eol });
                lines.push_back({ text, eol });
            }
            ++changed;
        }
        if (changed == 0) continue;
        juce::String output;
        const auto eol = backend::usttext::eol(document.text);
        for (int i = 0; i < static_cast<int>(lines.size()); ++i)
        {
            const auto& line = lines[static_cast<size_t>(i)];
            const auto next = expanded.find(i);
            if (next == expanded.end()) output += line.body + line.ending;
            else
            {
                if (stillShared.count(i)) output += line.body + eol;
                output += next->second.joinIntoString(eol) + line.ending;
            }
        }
        // Keep a recoverable copy before replacing any existing Jie divisions.
        if (target.existsAsFile())
        {
            const auto backup = target.getParentDirectory().getNonexistentChildFile("oto4.before-mou", ".bak", false);
            if (!target.copyFileTo(backup)) { error = "Could not back up " + target.getFullPathName(); return false; }
        }
        if (!voicebankFileWritten(backend::LegacyTextCodec::write(target, output, document, error))) return false;
        result.written += changed;
    }
    return true;
}

namespace
{
bool saveRegionEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated,
                     bool mou, juce::String& error)
{
    const auto target = mou ? SampleSettings::mouOtoFileFor(updated.otoFile) : SampleSettings::jieOtoFileFor(updated.otoFile);
    if (!target.getParentDirectory().isDirectory() || (!mou && !updated.otoFile.existsAsFile()))
    {
        error = "Voicebank timing file missing: " + updated.otoFile.getFullPathName();
        return false;
    }
    const auto old = decodeOtoText(target);
    auto lines = target.existsAsFile() ? juce::StringArray::fromLines(old) : (mou ? mouHeaderLines() : jieHeaderLines());
    while (!lines.isEmpty() && lines[lines.size()-1].trim().isEmpty()) lines.remove(lines.size()-1);
    const auto rows = parseRegionRows(lines);
    const auto* row = rows.find(original);
    if (!row) row = rows.find(updated);
    auto classes = updated.mouClasses.trim().toUpperCase();
    juce::StringArray extras;
    if (row)
    {
        if (classes.isEmpty()) classes = row->classes;
        for (int i = 4; i < row->fields.size(); ++i) extras.add(row->fields[i]);
    }
    if (classes.isEmpty()) classes = "CVVV";
    const auto text = mou ? mouRowText(updated, classes, extras) : jieRowText(updated, extras);
    if (row)
    {
        lines.set(row->lineIndex, text);
        if (row->occurrence) lines.set(row->lineIndex - 1, aliasMarker(updated));
    }
    else
    {
        lines.add(aliasMarker(updated));
        lines.add(text);
    }
    const auto eol = old.isEmpty() ? juce::String("\n") : backend::usttext::eol(old);
    return writeOtoTextPreservingEncoding(target, lines.joinIntoString(eol) + eol, error, &old);
}
}

bool SampleSettings::updateMouOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)
{
    return saveRegionEntry(original, updated, true, error);
}

bool SampleSettings::createMouOto(const juce::File& root, int& written, int& kept, int& merged, juce::String& error)
{
    return generateRegions(root, true, written, kept, merged, error);
}

bool SampleSettings::updateJieOtoEntry(const VoicebankOtoEntry& original, const VoicebankOtoEntry& updated, juce::String& error)
{
    return saveRegionEntry(original, updated, false, error);
}

namespace
{
using TimingSelection = std::vector<const VoicebankOtoEntry*>;
using OtoLine = backend::usttext::Line;

struct BatchFile
{
    juce::File file;
    backend::LegacyTextDocument original;
    std::optional<juce::String> replacement;
    juce::MemoryBlock encoded;
};

class OtoBatch
{
public:
    BatchFile* read(const juce::File& file, juce::String& error)
    {
        auto [it, fresh] = files.try_emplace(file.getFullPathName());
        auto& state = it->second;
        if (!fresh) return &state;
        state.file = file;
        if (file.existsAsFile())
        {
            auto doc = backend::LegacyTextCodec::read(file, error);
            if (!doc) return nullptr;
            state.original = std::move(*doc);
        }
        else if (file.exists() || !file.getParentDirectory().isDirectory())
        {
            error = "Invalid OTO file: " + file.getFullPathName();
            return nullptr;
        }
        return &state;
    }

    bool commit(juce::String& error)
    {
        std::vector<BatchFile*> writes;
        for (auto& [_, state] : files)
        {
            const auto& doc = state.original;
            juce::MemoryBlock now;
            if (state.file.exists() != doc.existed
                || (doc.existed && (!state.file.loadFileAsData(now) || now != doc.bytes)))
            {
                error = juce::String::fromUTF8("音源文件已变更，请刷新后重试：") + state.file.getFullPathName();
                return false;
            }
            if (!state.replacement || (doc.existed && *state.replacement == doc.text)) continue;
            if (!backend::LegacyTextCodec::encode(*state.replacement, doc.codePage, doc.bom, state.encoded, error))
                return false;
            writes.push_back(&state);
        }

        for (size_t i = 0; i < writes.size(); ++i)
        {
            auto& next = *writes[i];
            if (voicebankFileWritten(backend::LegacyTextCodec::writeBytes(next.file, next.encoded, next.original, error)))
                continue;
            // Restore precisely the bytes this batch replaced. An intervening
            // external write is reported and never overwritten by rollback.
            while (i > 0)
            {
                auto& previous = *writes[--i];
                backend::LegacyTextDocument expected;
                expected.existed = true;
                expected.bytes = std::move(previous.encoded);
                juce::String rollbackError;
                bool restored = false;
                if (previous.original.existed)
                    restored = backend::LegacyTextCodec::writeBytes(previous.file, previous.original.bytes, expected, rollbackError);
                else
                {
                    juce::MemoryBlock current;
                    restored = previous.file.loadFileAsData(current) && current == expected.bytes && previous.file.deleteFile();
                }
                if (!voicebankFileWritten(restored))
                    error += juce::String::fromUTF8("\n无法还原：") + previous.file.getFullPathName() + " " + rollbackError;
            }
            return false;
        }
        return true;
    }
private:
    std::map<juce::String, BatchFile> files;
};

juce::String joinOtoLines(const std::vector<OtoLine>& lines)
{
    juce::String result;
    for (const auto& line : lines) result << line.body << line.ending;
    return result;
}

void appendOtoLine(std::vector<OtoLine>& lines, const juce::String& body, const juce::String& eol)
{
    if (!lines.empty() && lines.back().ending.isEmpty()) lines.back().ending = eol;
    lines.push_back({ body, eol });
}

using AliasKey = std::pair<juce::String, juce::String>;

void removeRegionReferences(BatchFile& file, const TimingSelection& selection,
                            const std::map<juce::String, std::vector<double>>& remainingOffsets)
{
    if (!file.original.existed) return;
    std::map<AliasKey, std::vector<int>> removed;
    std::map<juce::String, std::vector<double>> removedOffsets;
    for (const auto* entry : selection)
    {
        const auto wav = entry->sourceName.toLowerCase();
        removed[{wav, entry->alias}].push_back(entry->aliasOccurrence);
        removedOffsets[wav].push_back(entry->offsetMs);
    }
    for (auto& [_, ordinals] : removed)
    {
        std::sort(ordinals.begin(), ordinals.end());
        ordinals.erase(std::unique(ordinals.begin(), ordinals.end()), ordinals.end());
    }
    for (auto& [_, offsets] : removedOffsets) std::sort(offsets.begin(), offsets.end());
    auto nearOffset = [](const auto& table, const auto& wav, double offset)
    {
        const auto it = table.find(wav);
        if (it == table.end()) return false;
        const auto found = std::lower_bound(it->second.begin(), it->second.end(), offset - jieOffsetTolerance);
        return found != it->second.end() && *found <= offset + jieOffsetTolerance;
    };

    auto lines = backend::usttext::lines(file.original.text);
    const auto regions = parseRegionRows(juce::StringArray::fromLines(file.original.text));
    for (const auto& [wav, rows] : regions.byRecording)
        for (const auto& row : rows)
        {
            if (!row.occurrence)
            {
                if (nearOffset(removedOffsets, wav, row.offsetMs) && !nearOffset(remainingOffsets, wav, row.offsetMs))
                    lines[static_cast<size_t>(row.lineIndex)] = {};
                continue;
            }
            const auto it = removed.find({wav, row.alias});
            if (it == removed.end()) continue;
            const auto& ordinals = it->second;
            const auto first = std::lower_bound(ordinals.begin(), ordinals.end(), row.occurrence);
            auto& marker = lines[static_cast<size_t>(row.lineIndex - 1)];
            if (first != ordinals.end() && *first == row.occurrence)
            {
                marker = {};
                lines[static_cast<size_t>(row.lineIndex)] = {};
            }
            else if (first != ordinals.begin())
                marker.body = juce::String(aliasPrefix) + juce::String(row.occurrence - int(first - ordinals.begin())) + "=" + row.alias;
        }
    file.replacement = joinOtoLines(lines);
}

bool editTimingSelection(const std::vector<VoicebankOtoEntry>& entries, int count, juce::String& error)
{
    error.clear();
    if (entries.empty()) { error = juce::String::fromUTF8("请先选择音源条目。"); return false; }
    std::map<juce::String, TimingSelection> groups;
    for (const auto& entry : entries)
    {
        if ((!entry.otoFile.getFileName().equalsIgnoreCase("oto.ini")
             && !entry.otoFile.getFileName().equalsIgnoreCase("oto.jie.ini"))
            || (!count && entry.lineIndex < 0))
        {
            error = juce::String::fromUTF8("只能删除已登记的 OTO 条目。");
            return false;
        }
        groups[entry.otoFile.getFullPathName()].push_back(&entry);
    }

    OtoBatch batch;
    for (const auto& [path, selected] : groups)
    {
        const juce::File timing(path);
        auto* target = batch.read(timing, error);
        if (!target) return false;
        auto* source = target;
        const bool independent = timing.getFileName().equalsIgnoreCase("oto.jie.ini");
        if (independent && !target->original.existed)
        {
            source = batch.read(timing.getSiblingFile("oto.ini"), error);
            if (!source) return false;
            target->original.codePage = source->original.codePage;
            target->original.bom = source->original.bom;
        }
        auto lines = backend::usttext::lines(source->original.text);
        std::set<int> selectedLines;
        std::set<juce::String> unregistered;
        for (const auto* entry : selected)
        {
            if (entry->lineIndex < 0)
            {
                unregistered.insert(entry->sourceName.toLowerCase().replaceCharacter('\\', '/'));
                continue;
            }
            if (entry->sourceFingerprint != source->original.fingerprint
                || !juce::isPositiveAndBelow(entry->lineIndex, static_cast<int>(lines.size())))
            {
                error = juce::String::fromUTF8("OTO 条目已变更，请刷新后重试：") + timing.getFullPathName();
                return false;
            }
            selectedLines.insert(entry->lineIndex);
        }
        if (!unregistered.empty())
            for (const auto& line : lines)
            {
                const auto body = line.body.trim();
                const auto eq = body.indexOfChar('=');
                if (eq <= 0 || body.startsWithChar(';') || body.startsWithChar('#')) continue;
                const auto name = body.substring(0, eq).trim().toLowerCase().replaceCharacter('\\', '/');
                if (unregistered.count(name) && splitCsv(body.substring(eq + 1)).size() >= 6)
                {
                    error = juce::String::fromUTF8("录音已登记新的 OTO 条目，请刷新后重试：") + name;
                    return false;
                }
            }

        if (!count)
        {
            for (const auto i : selectedLines) lines[static_cast<size_t>(i)] = {};
            target->replacement = joinOtoLines(lines);
            // Both extended modes share the independent timing table (or fall
            // back to classic while it does not exist) and its alias ordinals.
            auto* jieTiming = independent ? target : batch.read(SampleSettings::jieClassicOtoFileFor(timing), error);
            if (!jieTiming) return false;
            if (!independent && jieTiming->original.existed) continue;
            std::map<juce::String, std::vector<double>> remainingOffsets;
            for (const auto& line : lines)
            {
                auto text = line.body.trim();
                const auto eq = text.indexOfChar('=');
                if (eq <= 0 || text.startsWithChar(';') || text.startsWithChar('#')) continue;
                const auto fields = splitCsv(text.substring(eq + 1));
                if (fields.size() >= 6)
                    remainingOffsets[text.substring(0, eq).trim().toLowerCase()].push_back(fields[1].getDoubleValue());
            }
            for (auto& [_, offsets] : remainingOffsets) std::sort(offsets.begin(), offsets.end());
            for (const auto& extension : { SampleSettings::jieOtoFileFor(timing), SampleSettings::mouOtoFileFor(timing) })
            {
                auto* sidecar = batch.read(extension, error);
                if (!sidecar) return false;
                removeRegionReferences(*sidecar, selected, remainingOffsets);
            }
            continue;
        }

        auto* sidecar = batch.read(SampleSettings::mouOtoFileFor(timing), error);
        if (!sidecar) return false;
        const auto& old = sidecar->original.text;
        const auto regions = parseRegionRows(juce::StringArray::fromLines(old));
        auto regionLines = backend::usttext::lines(old);
        const auto eol = backend::usttext::eol(old);
        if (!sidecar->original.existed)
        {
            const auto cp = backend::LegacyTextCodec::directoryCodePage(timing.getParentDirectory());
            sidecar->original.codePage = cp ? cp : source->original.codePage;
            sidecar->original.bom = sidecar->original.codePage == 65001;
            for (const auto& line : mouHeaderLines()) appendOtoLine(regionLines, line, eol);
        }
        std::set<std::pair<juce::String, int>> seen;
        for (const auto* entry : selected)
        {
            if (!seen.emplace(entry->sourceName, entry->lineIndex).second) continue;
            const auto* row = regions.find(*entry);
            const auto classes = row ? row->classes : entry->mouClasses;
            if (SampleSettings::mouRegionCount(classes) == count) continue;
            auto fields = row ? row->fields : juce::StringArray{};
            if (!row) fields.add(jieNumber(entry->offsetMs));
            const double boundaries[] = { entry->jieOnsetMs, entry->jieGlideMs, entry->jieNucleusMs };
            while (fields.size() < 4) fields.add(jieNumber(boundaries[fields.size() - 1]));
            fields.insert(0, SampleSettings::mouClassesForCount(classes, count));
            const auto text = entry->sourceName + "=" + fields.joinIntoString(",");
            if (row && row->occurrence)
                regionLines[static_cast<size_t>(row->lineIndex)].body = text;
            else
            {
                // Retain an untagged legacy row for every other alias sharing
                // that source and offset. A tagged row wins on later reads.
                appendOtoLine(regionLines, aliasMarker(*entry), eol);
                appendOtoLine(regionLines, text, eol);
            }
            sidecar->replacement.emplace();
        }
        if (sidecar->replacement) sidecar->replacement = joinOtoLines(regionLines);
    }
    return batch.commit(error);
}
}

bool SampleSettings::deleteVoicebankOtoEntries(const std::vector<VoicebankOtoEntry>& entries, juce::String& error)
{
    return editTimingSelection(entries, 0, error);
}

bool SampleSettings::setMouRegionCount(const std::vector<VoicebankOtoEntry>& entries, int count, juce::String& error)
{
    if (count < 2 || count > 4) { error = juce::String::fromUTF8("谋 OTO 支持 2、3 或 4 段。"); return false; }
    return editTimingSelection(entries, count, error);
}

static juce::String otoRecordingStem(const VoicebankOtoEntry& entry)
{
    return entry.audioFile != juce::File{} ? entry.audioFile.getFileNameWithoutExtension()
        : entry.sourceName.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false)
              .upToLastOccurrenceOf(".", false, true);
}

juce::String SampleSettings::entryLookupName(const VoicebankOtoEntry& entry)
{
    // An oto line may leave the alias empty, in which case UTAU addresses the
    // sample by its file stem.
    const auto alias = entry.alias.trim();
    if (alias.isNotEmpty()) return alias;
    return otoRecordingStem(entry);
}

int SampleSettings::findEntryForAlias(const std::vector<VoicebankOtoEntry>& entries,
                                      const juce::String& alias)
{
    if (entries.empty()) return -1;
    const auto wanted = alias.trim();
    if (wanted.isEmpty()) return 0;

    int best = -1;
    int fileMatch = -1;
    PronunciationNamePriority bestPriority = PronunciationNamePriority::fileName;
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const auto& entry = entries[i];
        const auto stem = otoRecordingStem(entry);
        const auto declared = entry.alias.trim();
        if (fileMatch < 0 && stem.equalsIgnoreCase(wanted)) fileMatch = static_cast<int>(i);
        if (!(declared.isEmpty() ? stem : declared).equalsIgnoreCase(wanted)) continue;
        const auto priority = pronunciationNamePriority(declared, stem);
        if (priority == PronunciationNamePriority::alias) return static_cast<int>(i);
        if (best < 0 || priority > bestPriority) { best = static_cast<int>(i); bestPriority = priority; }
    }
    if (best >= 0) return best;
    if (fileMatch >= 0) return fileMatch;
    std::vector<int> order(entries.size());
    std::iota(order.begin(), order.end(), 0);
    const auto nameOf = [&entries](int index)
    {
        return entryLookupName(entries[static_cast<std::size_t>(index)]);
    };
    // No such alias: fall back to the alphabetically nearest one.  Sort by
    // name, find where the wanted alias would go, and pick whichever of the two
    // neighbours shares the longer prefix with it.
    std::stable_sort(order.begin(), order.end(), [&](int left, int right)
    {
        return nameOf(left).compareIgnoreCase(nameOf(right)) < 0;
    });
    std::size_t position = 0;
    while (position < order.size()
           && nameOf(order[position]).compareIgnoreCase(wanted) < 0)
        ++position;
    if (position == 0) return order.front();
    if (position >= order.size()) return order.back();

    const auto shared = [](const juce::String& a, const juce::String& b)
    {
        const auto lowerA = a.toLowerCase(), lowerB = b.toLowerCase();
        int count = 0;
        while (count < lowerA.length() && count < lowerB.length()
               && lowerA[count] == lowerB[count])
            ++count;
        return count;
    };
    const auto after = order[position];
    const auto before = order[position - 1];
    return shared(nameOf(before), wanted) > shared(nameOf(after), wanted) ? before : after;
}
}
