#include "NativeAutomaticMaterial.h"
#include "backend/AudioFileReader.h"
#include "Pinyin.h"
#include "OttoMaterialIO.h"
#include "backend/UtauRenderer.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace hachi
{
namespace automatic_selection
{
using Catalog = MaterialPronunciationCatalog;
using Entry = Catalog::Entry;
using RowId = std::tuple<juce::String, juce::String, juce::String>;

RowId rowId(const Entry& e, const juce::String& region)
{
    return {e.audio.getFullPathName(), e.audioId, region};
}

juce::String phone(const juce::String& text)
{
    return lyricInPinyin(text.trim()).toLowerCase();
}

class Audibility
{
public:
    Audibility() { formats.registerBasicFormats(); }
    bool audible(const Entry& entry)
    {
        const auto id = rowId(entry, entry.regionId);
        auto [it, fresh] = levels.try_emplace(id, false);
        if (!fresh) return it->second;
        if (file != entry.audio)
        {
            file = entry.audio;
            reader = backend::createAudioReader(formats, file);
        }
        if (!reader || reader->sampleRate <= 0 || !reader->numChannels) return false;
        const auto& row = entry.row;
        const auto from = static_cast<juce::int64>(std::floor(row.regionStartSeconds * reader->sampleRate));
        const auto to = static_cast<juce::int64>(std::ceil(row.regionEndSeconds * reader->sampleRate));
        if (from < 0 || to > reader->lengthInSamples + 1 || from >= to) return false;
        std::vector<juce::Range<float>> channels(reader->numChannels);
        reader->readMaxLevels(from, std::min(to, reader->lengthInSamples) - from, channels.data(),
                              static_cast<int>(channels.size()));
        // Reject digital silence. Unvoiced consonants do not require measured F0.
        return it->second = std::any_of(channels.begin(), channels.end(), [](const auto& peak) {
            return std::max(std::abs(peak.getStart()), std::abs(peak.getEnd())) > 1.0e-5f;
        });
    }
private:
    juce::AudioFormatManager formats;
    juce::File file;
    std::unique_ptr<juce::AudioFormatReader> reader;
    std::map<RowId, bool> levels;
};

struct Target
{
    const NoteData* note;
    double start;
    juce::String pronunciation;
    std::map<juce::String, juce::String> mappedAliases;
};
struct Candidate
{
    const Entry* entry;
    double cost;
    size_t predecessor = 0;
    bool connected = false;
    const Entry* bridge = nullptr;
};
struct Link
{
    size_t index;
    const Entry* bridge;
};
bool contiguous(const Entry& left, const Entry& right)
{
    return left.audio == right.audio && left.audioId == right.audioId
        && left.row.connectedNextRegionId == right.regionId
        && std::abs(left.row.regionEndSeconds - right.row.regionStartSeconds) <= OttoMaterialIO::connectionToleranceSeconds + 1.e-12;
}
double distance(const Target& target, const Entry& entry)
{
    const auto& row = entry.row;
    const auto duration = row.regionEndSeconds - row.regionStartSeconds;
    const auto pitch = row.melodyneOriginalPitchCenterCents > 0 ? row.melodyneOriginalPitchCenterCents
                                                              : row.melodynePitchCenterCents;
    double cost = std::abs(std::log2(duration / target.note->durationSeconds));
    if (pitch > 0) cost += std::abs(target.note->midiNote - pitch / 100.0) * .14;
    if (!entry.alias.equalsIgnoreCase(target.note->label.trim())) cost += .1;
    if (pronunciationTimingFor(row).consonantEndSeconds - row.regionStartSeconds >= target.note->durationSeconds)
        cost += 2.;
    return cost;
}
bool stale(juce::String& error)
{
    error = "The project or source changed after preview. Preview the material selection again.";
    return false;
}

bool identicalClassicRow(const Entry& advertised, const SampleRegionSetting& live)
{
    // Includes classic P/C/overlap and Jie/Mou extension metadata, even when
    // the region identities and the WAV's physical limits did not change.
    const auto encoded = [&](const SampleRegionSetting& r, juce::String& text)
    {
        OttoMaterialIO::Document d; juce::String error;
        d.audio.push_back({advertised.audioId,advertised.audio.getFileName(),{r}});
        return OttoMaterialIO::encode(d,text,error);
    };
    juce::String before, after;
    return encoded(advertised.row,before) && encoded(live,after) && before==after;
}
}

bool NativeAutomaticMaterial::preview(const ProjectData& data, std::uint64_t revision, const juce::String& trackId,
    const std::vector<juce::String>& noteIds, const std::vector<Catalog::Root>& roots, Options options,
    Plan& result, juce::String& error, Catalog::Cancel cancel)
{
    using namespace automatic_selection;
    error.clear();
    Plan plan; plan.revision = revision; plan.trackId = trackId; plan.options = options;
    const auto track = std::find_if(data.tracks.begin(), data.tracks.end(), [&](const auto& t){return t.id == trackId;});
    if (track == data.tracks.end() || !trackShowsAllNativeRegions(*track) || track->pitchAlgorithm == PitchAlgorithm::utau)
    { error = "Choose a native tuning track."; return false; }
    const std::set<juce::String> wanted(noteIds.begin(), noteIds.end());
    std::vector<Target> targets;
    std::set<juce::String> phones;
    // All notes remain in order: an unselected or unassigned syllable breaks a chain.
    for (const auto& clip : track->clips) for (const auto& n : clip.notes)
    {
        const bool selected = wanted.empty() || wanted.contains(n.id);
        const bool eligible = selected && !n.materialLocalOverride && n.durationSeconds >= .001
            && n.pronunciationKind != PronunciationKind::transition;
        auto syllable = eligible ? phone(n.label) : juce::String{};
        if (eligible && syllable.isNotEmpty()) phones.insert(syllable);
        targets.push_back({&n, clip.startSeconds + n.startSeconds, std::move(syllable), {}});
    }
    std::stable_sort(targets.begin(), targets.end(), [](const auto& a, const auto& b){return a.start < b.start;});
    const auto catalog = Catalog::index(roots, cancel, true);
    if (!catalog.ok()) { error = catalog.cancelled ? "Cancelled" : catalog.errors.joinIntoString("\n"); return false; }
    std::set<juce::String> otoRoots;
    for (const auto& entry : catalog.entries)
        if (entry.format != Catalog::Format::otto) otoRoots.insert(entry.root.getFullPathName());
    std::map<std::tuple<juce::String, juce::String, int>, juce::String> resolvedAliases;
    for (auto& target : targets)
    {
        if (target.pronunciation.isEmpty()) continue;
        for (const auto& root : otoRoots)
        {
            if (cancel && cancel()) {error = "Cancelled"; return false;}
            const auto midi = juce::roundToInt(target.note->midiNote);
            auto [it, fresh] = resolvedAliases.try_emplace({root,target.pronunciation,midi});
            if (fresh)
                if (const auto oto = backend::UtauRenderer::mappedAliasTiming(juce::File(root), target.pronunciation, float(midi)))
                    it->second = phone(oto->resolvedAlias);
            if (it->second.isNotEmpty())
            {
                target.mappedAliases.emplace(root, it->second);
                phones.insert(it->second);
            }
        }
    }
    std::map<juce::String, std::vector<const Entry*>> byPhone;
    std::map<RowId, const Entry*> transitions;
    Audibility sound;
    for (const auto& entry : catalog.entries)
    {
        if (cancel && cancel()) { error = "Cancelled"; return false; }
        if (entry.row.pronunciationKind == PronunciationKind::transition)
        {
            if (options.continuous && entry.row.connectedNextRegionId.isNotEmpty() && sound.audible(entry))
                transitions.try_emplace(rowId(entry, entry.regionId), &entry);
            continue;
        }
        const auto key = phone(entry.alias);
        if (phones.contains(key) && sound.audible(entry))
            byPhone[key].push_back(&entry);
    }

    std::vector<std::vector<Candidate>> sequence;
    size_t sequenceStart = 0;
    const auto finish = [&]()
    {
        if (sequence.empty()) return;
        const auto& last = sequence.back();
        auto index = static_cast<size_t>(std::min_element(last.begin(), last.end(),
            [](const auto& a, const auto& b){return a.cost < b.cost;}) - last.begin());
        std::vector<Choice> run(sequence.size());
        for (auto i = sequence.size(); i-- > 0;)
        {
            const auto& node = sequence[i][index];
            const auto& target = targets[sequenceStart + i];
            run[i] = { target.note->id, target.note->label, *node.entry, node.connected, {}, {} };
            if (node.bridge) { run[i].bridge = *node.bridge; run[i].bridgeAlias = node.bridge->alias; }
            index = node.predecessor;
        }
        plan.choices.insert(plan.choices.end(), std::make_move_iterator(run.begin()), std::make_move_iterator(run.end()));
        sequence.clear();
    };
    for (size_t i = 0; i < targets.size(); ++i)
    {
        if (cancel && cancel()) { error = "Cancelled"; return false; }
        const auto& t = targets[i];
        if (!options.continuous || (i && std::abs(t.start - targets[i-1].start - targets[i-1].note->durationSeconds) > .001))
            finish();
        std::vector<const Entry*> items;
        if (const auto primary = byPhone.find(t.pronunciation); primary != byPhone.end())
            for (const auto* e : primary->second)
            {
                const auto mapped = t.mappedAliases.find(e->root.getFullPathName());
                if (mapped == t.mappedAliases.end() || mapped->second == t.pronunciation) items.push_back(e);
            }
        for (const auto& [root, alias] : t.mappedAliases)
            if (alias != t.pronunciation)
                if (const auto exact = byPhone.find(alias); exact != byPhone.end())
                    for (const auto* e : exact->second) if (e->root.getFullPathName() == root) items.push_back(e);
        const bool breath = t.note->pronunciationKind == PronunciationKind::breath;
        std::erase_if(items, [breath](const Entry* e) {
            return (e->row.pronunciationKind == PronunciationKind::breath) != breath;
        });
        // Choose the naming tier within each matched spelling. Distinct pitch-layer
        // aliases and alternate readings still compete under the usual acoustic rules.
        std::map<juce::String, PronunciationNamePriority> priorities;
        for (const auto* e : items)
        {
            auto& priority = priorities[e->alias.toLowerCase()];
            priority = std::max(priority, e->namePriority);
        }
        std::erase_if(items, [&](const Entry* e) { return e->namePriority < priorities.at(e->alias.toLowerCase()); });
        if (items.empty())
        {
            finish();
            if ((wanted.empty() || wanted.contains(t.note->id)) && t.note->pronunciationKind != PronunciationKind::transition)
                plan.unmatched.add(t.note->label.isEmpty() ? t.note->id : t.note->label);
            continue;
        }
        if (sequence.empty()) sequenceStart = i;
        // Retain links for a single adjacent pair, even on long scores.
        std::map<RowId, std::vector<Link>> incoming;
        size_t work=0;
        const auto interrupted=[&]{return (++work%1024)==0 && cancel && cancel();};
        size_t bestIndex = 0;
        double bestCost = 0;
        if (!sequence.empty())
        {
            const auto& prev = sequence.back();
            bestCost = std::numeric_limits<double>::infinity();
            for (size_t n = 0; n < prev.size(); ++n)
            {
                if(interrupted()){error="Cancelled";return false;}
                const auto& prior = *prev[n].entry;
                if (prev[n].cost < bestCost) {bestIndex = n; bestCost = prev[n].cost;}
                if (prior.row.connectedNextRegionId.isEmpty()) continue;
                const auto next = rowId(prior, prior.row.connectedNextRegionId);
                incoming[next].push_back({n, nullptr});
                if (const auto tr = transitions.find(next); tr != transitions.end() && contiguous(prior,*tr->second))
                    incoming[rowId(prior, tr->second->row.connectedNextRegionId)].push_back({n, tr->second});
            }
        }
        std::vector<Candidate> candidates;
        for (auto* e : items)
        {
            Candidate unit{e, bestCost, bestIndex};
            const auto links = incoming.find(rowId(*e, e->regionId));
            if (links != incoming.end())
                for (const auto& link : links->second)
                {
                    if(interrupted()){error="Cancelled";return false;}
                    const auto& previous = sequence.back()[link.index];
                    if (!contiguous(link.bridge ? *link.bridge : *previous.entry, *e)) continue;
                    if(link.bridge)++plan.bridgeAlternatives;
                    const auto connectedCost = previous.cost - .85;
                    if (connectedCost < unit.cost)
                    {unit.cost = connectedCost; unit.predecessor = link.index; unit.connected = true; unit.bridge = link.bridge;}
                }
            unit.cost += distance(t, *e);
            candidates.push_back(unit);
        }
        sequence.push_back(std::move(candidates));
    }
    finish();
    for (const auto& item : plan.choices)
    {
        if (cancel && cancel()) { error = "Cancelled"; return false; }
        const auto& e = item.entry;
        auto capture = [](auto& table, const juce::File& file)
        {
            if (!table.contains(file.getFullPathName()))
                table.emplace(file.getFullPathName(), juce::SHA256(file).toHexString());
        };
        capture(plan.sourceHashes, e.audio);
        if (e.format == Catalog::Format::otto) capture(plan.manifestHashes, e.manifest);
    }
    result = std::move(plan);
    return true;
}

bool NativeAutomaticMaterial::apply(ProjectModel& model, const Plan& plan,
    std::vector<ProjectModel::MaterialSourceBindingTicket>& tickets, juce::String& error, Catalog::Cancel cancel)
{
    using namespace automatic_selection;
    tickets.clear();
    error.clear();
    const auto cancelled = [&] { return cancel && cancel(); };
    if (plan.choices.empty()) { error = "No matching pronunciations."; return false; }
    if (cancelled() || model.revisionNumber() != plan.revision) return stale(error);
    for (const auto* collection : {&plan.sourceHashes, &plan.manifestHashes})
        for (const auto& [path, hash] : *collection)
        {
            const juce::File file(path);
            if (cancelled() || !file.existsAsFile() || juce::SHA256(file).toHexString() != hash) return stale(error);
        }

    ProjectModel draft;
    draft.suppressNestedUndo = true;
    struct SourceState
    {
        juce::String id;
        NativeSourcePitchReference reference;
        bool pending;
        bool operator==(const SourceState&) const = default;
    };
    const auto analysisState = [](const ClipData& parent)
    {
        std::vector<SourceState> result;
        const auto add = [&](const ClipData& c) {
            result.push_back({c.id, c.nativeSourcePitch, c.materialSourceAnalysisPending || c.nativeSourcePitchPending});
        };
        add(parent); for (const auto& part : parent.parts) add(part);
        return result;
    };
    std::map<juce::String, std::vector<SourceState>> originalAnalysis;
    std::map<juce::String, size_t> targetClip;
    const auto getTrack = [&](auto& project) {
        return std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& track){return track.id==plan.trackId;});
    };
    {
        const juce::ScopedLock guard(model.lock);
        if (model.revision != plan.revision || cancelled()) return stale(error);
        const auto track = getTrack(model.project);
        if (track == model.project.tracks.end() || !trackShowsAllNativeRegions(*track)) return stale(error);
        draft.project.tracks.push_back(*track);
    }
    auto& track = draft.project.tracks.front();
    for (size_t i = 0; i < track.clips.size(); ++i)
        for (const auto& n : track.clips[i].notes)
            targetClip.emplace(n.id, i);
    std::set<size_t> changedClips;
    std::map<std::pair<juce::String,juce::String>, std::vector<SampleRegionSetting>> rowsByVariant;
    std::vector<ProjectModel::MaterialSourceBindingTicket> pending;
    for (const auto& choice : plan.choices)
    {
        if (cancelled()) return stale(error);
        const auto clipAt = targetClip.find(choice.noteId);
        if (clipAt == targetClip.end()) return stale(error);
        auto& original = track.clips[clipAt->second];
        if (!originalAnalysis.contains(original.id)) originalAnalysis.emplace(original.id, analysisState(original));
        const auto& e = choice.entry;
        const auto hash = plan.sourceHashes.find(e.audio.getFullPathName());
        if (hash == plan.sourceHashes.end()) return stale(error);
        const auto variant = std::make_pair(e.audio.getFullPathName(), e.audioId);
        auto [rows, fresh] = rowsByVariant.try_emplace(variant);
        if (fresh)
        {
            Catalog::Entry current;
            if (!Catalog::resolve(e, current, error, &rows->second)) return false;
        }
        const auto selected = std::find_if(rows->second.begin(), rows->second.end(), [&](const auto& row){
            return row.materialRegionId == e.regionId && (row.name == e.alias || row.additionalAliases.contains(e.alias));
        });
        if (selected == rows->second.end() || selected->regionStartSeconds != e.row.regionStartSeconds
            || selected->regionEndSeconds != e.row.regionEndSeconds || selected->connectedNextRegionId != e.row.connectedNextRegionId
            || (e.format != Catalog::Format::otto && !identicalClassicRow(e, *selected)))
            return stale(error);
        const auto replacement = draft.replaceNoteMaterialSourceVerified(choice.noteId, e.audio, rows->second,
            e.audioId, e.regionId, e.alias, error, true, hash->second);
        if (replacement.rejected) return false;
        if (replacement.pendingAnalysis) pending.push_back(replacement.ticket);
        changedClips.insert(clipAt->second);
    }

    struct Bound
    {
        NoteData& note;
        ClipData& owner;
    };
    const auto bound = [&](const Choice& choice) -> std::optional<Bound>
    {
        auto& p = track.clips[targetClip.at(choice.noteId)];
        const auto n = std::find_if(p.notes.begin(), p.notes.end(), [&](const auto& n){return n.id == choice.noteId;});
        if (n==p.notes.end()) return {};
        if (p.parts.empty()) return Bound{*n,p};
        const auto owner=std::find_if(p.parts.begin(),p.parts.end(),[&](const auto& part){return part.id==n->clipPartId;});
        if (owner==p.parts.end()) return {};
        return Bound{*n,*owner};
    };
    for (size_t i = 0; i < plan.choices.size(); ++i)
    {
        const auto& choice = plan.choices[i];
        const auto pair = bound(choice);
        if (!pair) return stale(error);
        auto [note, owner] = *pair;
        // Keep the user's lyric (e.g. 光) while the actual lookup alias is guang.
        note.label = choice.lyric;
        note.materialLabelFollowsAlias = (choice.lyric == choice.entry.alias);
        if (plan.options.followSourcePitch)
        {
            note.pitchControlPoints.clear();
            note.nativeIndependentPitch = note.nativePitchHandlesPlaced = note.nativeSparsePitchControls = false;
            note.materialTargetPitchLocked = false;
            note.materialUseSourceContourOnAnalysis = owner.materialSourceAnalysisPending;
            note.drift = note.modulation = 1.f;
            for (auto& point : note.contour) point.hasManualTarget = false;
        }
        else note.materialUseSourceContourOnAnalysis = false;

        if (choice.bridge)
        {
            if (!i || !choice.continuesPrevious || !contiguous(plan.choices[i-1].entry, *choice.bridge)
                || !contiguous(*choice.bridge, choice.entry)) return stale(error);
            // CV -> actual recorded VC -> next CV. Include the transition at the
            // end of the previous physical use, with its own source-clock span.
            // Score timing, note count, pitch and the next CV's attack stay intact.
            const auto previousPair=bound(plan.choices[i-1]);
            if(!previousPair) return stale(error);
            auto [left, audio] = *previousPair;
            const auto& leftRow = plan.choices[i-1].entry.row;
            const auto& vc = choice.bridge->row;
            const double span = vc.regionEndSeconds-vc.regionStartSeconds;
            const double localStart = leftRow.regionStartSeconds-audio.sourceOffsetSeconds;
            const double localEnd = vc.regionEndSeconds-audio.sourceOffsetSeconds;
            if (!audio.parts.empty() || std::abs(localStart) > 1.e-5 || std::abs(audio.durationSeconds-left.durationSeconds) > 1.e-5)
            { error = "The transition cannot be assigned to an independent material span."; return false; }
            // Reserve the same proportion as the recorded VC if the host is too short.
            const double tail = std::min(span, left.durationSeconds*span/(vc.regionEndSeconds-leftRow.regionStartSeconds));
            const double cvEnd = left.durationSeconds-tail;
            const double cvSource = leftRow.regionEndSeconds-leftRow.regionStartSeconds;
            if (cvEnd <= 0 || tail <= 0 || cvSource <= 0) return stale(error);
            if (left.ustxConsonantVelocity && left.consonantSeconds > 0 && left.consonantSeconds < left.durationSeconds)
            {
                const auto oldC = left.consonantSeconds;
                const auto newC = std::min(oldC, cvEnd * (1.0 - 1.e-6));
                const auto cvTime = [&](double t) {
                    return t <= oldC ? t * newC / oldC : newC + (t-oldC) * (cvEnd-newC) / (left.durationSeconds-oldC);
                };
                for (auto& point : audio.sourceTimeMap) point.targetSeconds = cvTime(point.targetSeconds);
                left.utauPreutteranceSeconds = cvTime(left.utauPreutteranceSeconds);
                left.consonantSeconds = newC;
                left.attackSpeed *= static_cast<float>(oldC / newC);
            }
            else
                for (auto& point : audio.sourceTimeMap) point.targetSeconds *= cvEnd / left.durationSeconds;
            if (audio.sourceTimeMap.empty()) audio.sourceTimeMap = {{0.,0.},{cvEnd,cvSource}};
            audio.sourceTimeMap.push_back({left.durationSeconds, localEnd});
            audio.sourceDurationSeconds = localEnd;
            left.nativeSourceEndSeconds = vc.regionEndSeconds;
        }
    }
    {
        const juce::ScopedLock guard(model.lock);
        if (model.revision != plan.revision || cancelled()) return stale(error);
        const auto live = getTrack(model.project);
        if (live == model.project.tracks.end()) return stale(error);
        for (const auto index : changedClips)
        {
            if (index >= live->clips.size()) return stale(error);
            const auto& clip = live->clips[index];
            if (track.clips[index].id != clip.id || originalAnalysis.at(clip.id) != analysisState(clip))
                return stale(error);
        }
        model.pushUndoLocked();
        for (const auto index : changedClips) live->clips[index] = std::move(track.clips[index]);
    }
    tickets = std::move(pending);
    model.sendChangeMessage();
    return true;
}
}


