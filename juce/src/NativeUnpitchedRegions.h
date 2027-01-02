#pragma once
#include "NativeAudioDisconnect.h"
#include <set>

namespace hachi
{
// Cover the audio clock, rather than guessing whether a gap is a consonant,
// background noise or silence. The row pitch is only a display position.
inline std::size_t appendNativeUnpitchedRegions(ClipData& clip)
{
    if (!clip.sourceFile.existsAsFile() || !clip.parts.empty()) return 0;
    const auto first = clip.audioStartSeconds;
    const auto last = std::min(clip.durationSeconds, first + nativeAudioPreviewClip(clip).durationSeconds);
    if (last <= first) return 0;
    const auto clock = nativeClipClock(clip);
    std::vector<const NoteData*> order;
    for (const auto& note : clip.notes) order.push_back(&note);
    std::stable_sort(order.begin(), order.end(), [](auto a, auto b) { return a->startSeconds < b->startSeconds; });
    std::vector<NoteData> gaps;
    const auto emit = [&](double begin, double end, float displayPitch)
    {
        if (end - begin < 0.005) return;
        NoteData note;
        note.id = "unpitched_" + juce::Uuid().toString();
        note.label = ""; // Localised type label is drawn independently of lyrics.
        note.nativeUnpitched = true;
        note.nativeIndependentPitch = true;
        note.utauAutoPitchTransition = false;
        note.startSeconds = begin;
        note.durationSeconds = end - begin;
        note.consonantSeconds = 0;
        note.midiNote = note.sourceMidiCenter = displayPitch;
        note.sourcePitchMeasured = true;
        note.contour = {{0, 0, 0, false}, {note.durationSeconds, 0, 0, false}};
        note.nativeProvenance = "uncovered-audio";
        bindNativeNoteSource(note, clip, &clock);
        gaps.push_back(std::move(note));
    };
    auto cursor = first;
    auto pitch = order.empty() ? 60.0f : order.front()->midiNote;
    for (const auto* note : order)
    {
        const auto begin = juce::jlimit(first, last, note->startSeconds);
        const auto end = juce::jlimit(first, last, note->startSeconds + note->durationSeconds);
        emit(cursor, begin, pitch);
        cursor = std::max(cursor, end);
        pitch = note->midiNote;
    }
    emit(cursor, last, pitch);
    const auto count = gaps.size();
    if (count) clip.sourceTimeMap = clock;
    for (auto& note : gaps) clip.notes.push_back(std::move(note));
    std::stable_sort(clip.notes.begin(), clip.notes.end(), [](const auto& a, const auto& b) { return a.startSeconds < b.startSeconds; });
    return count;
}

// The playable recording is the union of its surviving notes, including
// explicit unpitched notes. A raw take with no segmentation is not a gap.
// nullopt means no crop. An empty vector means the last note was removed.
inline std::optional<std::vector<ClipData>> nativeNoteSlices(
    const ClipData& original, const std::set<juce::String>& removed)
{
    if (original.notes.empty() || original.materialSourceAnalysisPending || original.spliceImported
        || !original.parts.empty() || original.audioLength() <= 0
        || original.sourceFile == juce::File{} || original.sourceFile.hasFileExtension("ust;ustx;mid;midi;mpd;hjpx;hspx"))
        return {};
    const auto first = original.audioStartSeconds, last = first + original.audioLength();
    constexpr double epsilon = 1.e-7;
    std::vector<const NoteData*> order;
    order.reserve(original.notes.size());
    for (const auto& note : original.notes)
    {
        if (removed.contains(note.id)) continue;
        // Score-aligned sources own a separate preutterance / release window.
        // Do not truncate it to a written score rectangle.
        if (note.nativeScoreMaterialAligned || !std::isfinite(note.startSeconds)
            || !std::isfinite(note.durationSeconds) || note.durationSeconds <= 0
            || note.startSeconds < first-epsilon || note.startSeconds+note.durationSeconds > last+epsilon)
            return {};
        order.push_back(&note);
    }
    if (order.empty()) return std::vector<ClipData>{};
    const auto earlier=[](auto a,auto b){return a->startSeconds<b->startSeconds;};
    if (!std::is_sorted(order.begin(),order.end(),earlier)) std::stable_sort(order.begin(),order.end(),earlier);
    struct Run { double begin, end; size_t from, to; };
    std::vector<Run> runs;
    for (size_t i=0; i<order.size(); ++i)
    {
        const auto begin=order[i]->startSeconds, end=begin+order[i]->durationSeconds;
        if (runs.empty() || begin>runs.back().end+epsilon) runs.push_back({begin,end,i,i+1});
        else { runs.back().end=std::max(runs.back().end,end); runs.back().to=i+1; }
    }
    if (runs.size()==1 && runs.front().begin<=first+epsilon && runs.front().end>=last-epsilon) return {};
    if (!original.sourceFile.existsAsFile()) return {}; // offline source: preserve its restoration metadata

    // Freeze the original clock BEFORE removing a consonant or other timing
    // anchor. Slice the audio in target time, never by a source/target ratio.
    std::vector<ClipData> physical{original};
    auto& source=physical.front();
    rememberNativeTrimSource(source);
    source.sourceTimeMap=nativeClipClock(source);
    source.startSeconds=0;
    source.notes.clear();
    std::vector<ClipData> result;
    result.reserve(runs.size());
    for (const auto& run : runs)
    {
        auto cut=slicedClipParts(physical,run.begin,run.end,false,true);
        if (cut.size()!=1 || cut.front().audioLength()<=0 || cut.front().sourceDurationSeconds<=0) return {};
        auto& part=cut.front();
        part.startSeconds=original.startSeconds+run.begin;
        part.notes.reserve(run.to-run.from);
        for (size_t i=run.from; i<run.to; ++i)
        {
            auto note=*order[i];
            bindNativeNoteSource(note,source,&source.sourceTimeMap);
            note.startSeconds-=run.begin;
            note.clipPartId.clear();
            part.notes.push_back(std::move(note));
        }
        result.push_back(std::move(part));
    }
    return result;
}
// Delete actual playback spans. Keep the source file intact and use the same
// source clock/trim machinery as ordinary audio cuts, with no timeline ripple.
inline std::vector<ClipData> removeNativeNoteAudio(
    const ClipData& original, const std::set<juce::String>& ids)
{
    const auto selected = [&](const auto& id) { return ids.contains(id); };
    // A pitched block owns PCM too. Score-aligned notes have separate lead-in
    // ownership and are removed by the material-owner cleanup, not a score cut.
    const auto cutAudio = [&](const NoteData& n) { return selected(n.id) && !n.nativeScoreMaterialAligned; };
    if (std::none_of(original.notes.begin(), original.notes.end(), cutAudio))
        return {original};
    std::vector<ClipData> result;
    for (auto source : expandedClipParts(original))
    {
        std::vector<juce::Range<double>> cuts;
        for (const auto& note : source.notes)
            if (cutAudio(note))
                cuts.emplace_back(std::max(0.0, note.startSeconds), std::min(source.durationSeconds, note.startSeconds + note.durationSeconds));
        // An overlapped, unselected note owns its audio and must survive.
        for (const auto& note : source.notes) if (!selected(note.id))
        {
            std::vector<juce::Range<double>> remaining;
            const juce::Range<double> protectedRange(note.startSeconds, note.startSeconds + note.durationSeconds);
            for (const auto& cut : cuts)
            {
                if (!cut.intersects(protectedRange)) { remaining.push_back(cut); continue; }
                if (cut.getStart() < protectedRange.getStart()) remaining.emplace_back(cut.getStart(), protectedRange.getStart());
                if (cut.getEnd() > protectedRange.getEnd()) remaining.emplace_back(protectedRange.getEnd(), cut.getEnd());
            }
            cuts = std::move(remaining);
        }
        std::stable_sort(cuts.begin(), cuts.end(), [](auto a, auto b) { return a.getStart() < b.getStart(); });
        if (cuts.empty()) { result.push_back(std::move(source)); continue; }
        rememberNativeTrimSource(source);
        const auto absoluteStart = source.startSeconds;
        source.startSeconds = 0;
        source.sourceTimeMap = nativeClipClock(source);
        const auto emit = [&](double begin, double end)
        {
            if (end - begin < 1.e-7) return;
            auto parts = slicedClipParts({source}, begin, end, false, true);
            if (parts.empty()) return;
            auto part = std::move(parts.front());
            part.startSeconds = absoluteStart + begin;
            for (auto note : source.notes)
                if (!selected(note.id) && note.startSeconds >= begin - 1.e-7
                    && note.startSeconds + note.durationSeconds <= end + 1.e-7)
                {
                    bindNativeNoteSource(note, source, &source.sourceTimeMap);
                    note.startSeconds -= begin;
                    note.clipPartId.clear();
                    part.notes.push_back(std::move(note));
                }
            if (!part.notes.empty()) result.push_back(std::move(part));
        };
        auto cursor = 0.0;
        for (const auto& cut : cuts)
        {
            emit(cursor, cut.getStart());
            cursor = std::max(cursor, cut.getEnd());
        }
        emit(cursor, source.durationSeconds);
    }
    return result;
}
}
