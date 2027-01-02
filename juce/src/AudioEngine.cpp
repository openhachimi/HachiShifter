#include "backend/MixedEnvelopeIO.h"
#include "backend/FlagCurveSampling.h"
#include "backend/UtauPitchTimeline.h"
#include "UtauPointCurve.h"
#include "backend/WcsNeural.h"
#include "NativeSourceTimeMap.h"
#include "NativeMaterialContinuity.h"
#include "Mld5ContinuousSource.h"
#include "backend/PsolaRenderer.h"
#include "backend/Mld5OverlapPhase.h"
#include "backend/MldSourceFeatureTables.h"
#include "NativePitchIdentity.h"
#include "NativeSharedEnvelope.h"
#include "NativeVocalEnvelope.h"
#include "AudioEngine.h"
#include "backend/AudioFileReader.h"
#include "WaveformIdentityQueue.h"
#include "NativeExpressionBudget.h"
#include "NativeSourceEdgePlan.h"
#include "NativeOverlapConnection.h"
#include "NativeVirtualRenderPlan.h"
#include "NativeMld5HandoverSupport.h"
#include "NativeVirtualWaveformContext.h"
#include "ClipParts.h"
#include "TrackGainEnvelope.h"
#include "StartupLog.h"
#include "backend/MelodyneProvider.h"
#include "backend/DiffSingerRenderer.h"
#include "backend/HifisamplerFlags.h"
#include "I18n.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <atomic>
#include <exception>
#include <map>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace hachi
{
namespace
{
// How many fixed workers may prepare distinct tracks at once. HACHI_PREP_PARALLEL_-
// TRACKS overrides: "1" (or "0") keeps the previous strictly serial order, any
// value above one is used as the worker count, otherwise cpus-1 capped to 8.
// Reuse-cache reads, published order and every per-track artifact stay exactly
// as the serial path produced them; only the order in which independent tracks
// are *computed* changes.
int perfTrackPreparationWorkers()
{
    const auto text = juce::SystemStats::getEnvironmentVariable(
        "HACHI_PREP_PARALLEL_TRACKS", {}).trim();
    if (text == "0" || text == "1") return 1;
    const auto requested = text.getIntValue();
    if (requested > 1) return juce::jlimit(1, 8, requested);
    return juce::jlimit(1, 8, std::max(1, juce::SystemStats::getNumCpus() - 1));
}

// HACHI_PEAKS_PROFILE=1 only: measurement of the waveform-peak stage and of the
// threads that actually run the per-owner renders. Off by default and never read
// by the audio callback. One line is printed when a WAV export finishes.
struct RenderStageProfile
{
    std::atomic<long long> peakCalls { 0 }, peakNanos { 0 }, renders { 0 };
    std::mutex threadsLock;
    std::set<std::size_t> renderThreads;
};
RenderStageProfile renderStageProfile;
bool renderStageProfileOn()
{
    static const bool on=juce::SystemStats::getEnvironmentVariable(
        "HACHI_PEAKS_PROFILE",{}).trim()=="1";
    return on;
}
inline juce::int64 renderStageClock()
{return renderStageProfileOn()?juce::Time::getHighResolutionTicks():juce::int64{0};}
inline void renderStageAdd(juce::int64 from)
{
    if(!renderStageProfileOn())return;
    const auto seconds=juce::Time::highResolutionTicksToSeconds(
        juce::Time::getHighResolutionTicks()-from);
    renderStageProfile.peakNanos.fetch_add(static_cast<long long>(seconds*1.0e9),
        std::memory_order_relaxed);
    renderStageProfile.peakCalls.fetch_add(1,std::memory_order_relaxed);
}
inline void renderStageNoteRenderThread()
{
    if(!renderStageProfileOn())return;
    renderStageProfile.renders.fetch_add(1,std::memory_order_relaxed);
    const auto id=reinterpret_cast<std::size_t>(juce::Thread::getCurrentThreadId());
    const std::scoped_lock lock(renderStageProfile.threadsLock);
    renderStageProfile.renderThreads.insert(id);
}
inline std::shared_ptr<const hachi::NativeRenderedPeaks> profiledNativeRenderedPeaks(
    const juce::AudioBuffer<float>& buffer,double sampleRate,int* firstAudibleOut,int* lastAudibleOut)
{
    const auto clock=renderStageClock();
    auto peaks=hachi::measureNativeRenderedPeaks(buffer,sampleRate,firstAudibleOut,lastAudibleOut);
    renderStageAdd(clock);
    renderStageNoteRenderThread();
    return peaks;
}
void renderStageReport()
{
    if(!renderStageProfileOn())return;
    std::string line="HACHI_PEAKS_PROFILE peaks_calls="
        +std::to_string(renderStageProfile.peakCalls.load())
        +" peaks_ms="+std::to_string(renderStageProfile.peakNanos.load()/1000000.0)
        +" rendered_clips="+std::to_string(renderStageProfile.renders.load())
        +" render_threads=";
    {const std::scoped_lock lock(renderStageProfile.threadsLock);
     line+=std::to_string(renderStageProfile.renderThreads.size());}
    std::fprintf(stderr,"%s\n",line.c_str());
    std::fflush(stderr);
}

// Fixed-size fork/join over an index range. Each worker owns one index at a
// time and callers only write their own slot, which is how per-track
// preparation is partitioned. Exceptions are carried back to the caller so a
// failure is reported on the same thread that would have raised it before.
template <typename Fn>
void perfParallelFor(std::size_t count, int workers, Fn&& fn)
{
    if (workers <= 1 || count <= 1)
    {
        for (std::size_t index = 0; index < count; ++index) fn(index);
        return;
    }
    const auto threadCount = std::min<std::size_t>(static_cast<std::size_t>(workers), count);
    std::atomic<std::size_t> next { 0 };
    std::exception_ptr failure;
    juce::CriticalSection failureLock;
    const auto body = [&]
    {
        for (;;)
        {
            const auto index = next.fetch_add(1, std::memory_order_relaxed);
            if (index >= count) return;
            try { fn(index); }
            catch (...)
            {
                const juce::ScopedLock lock(failureLock);
                if (failure == nullptr) failure = std::current_exception();
                return;
            }
        }
    };
    std::vector<std::thread> threads;
    threads.reserve(threadCount - 1);
    for (std::size_t index = 1; index < threadCount; ++index) threads.emplace_back(body);
    body();
    for (auto& thread : threads) thread.join();
    if (failure != nullptr) std::rethrow_exception(failure);
}

double automaticUtauPitchTransitionInset(double leftDuration, double rightDuration)
{
    return std::max(0.002, std::min({ 0.020,
        std::max(0.01, leftDuration) * 0.20,
        std::max(0.01, rightDuration) * 0.20 }));
}

// Scoped to one immutable preparation; never keep clip addresses across edits.
// A version-0 request needs neither a batch nor a cache entry.
struct RenderContourBatches
{
    std::unordered_map<const NoteData*, std::vector<float>> values;
    const std::vector<float>* forNote(const NoteData& note)
    {
        if (note.nativeMaterialPitchVersion != 1) return nullptr;
        auto [it, inserted] = values.try_emplace(&note);
        if (inserted) it->second = renderedContourCents(note);
        return &it->second;
    }
};

float contourTarget(const NoteData& note, std::size_t index, const std::vector<float>* batch)
{
    return batch ? (*batch)[index] : renderedPitchCents(note, note.contour[index]);
}

std::optional<std::pair<float, float>> contourAt(const NoteData& note, double localSeconds,
                                                 const std::vector<float>* batch)
{
    if (note.nativeUnpitched) return std::nullopt;
    // Only the first coordinate changes. Manual targets, musical centre,
    // vibrato, drift and modulation still come from the original note.
    float repaired=0;
    if (note.sourceF0)
    {
        const auto midi=note.sourceF0->at(localSeconds/std::max(1.e-9,note.durationSeconds));
        if (midi<=0.f) return std::nullopt;
        repaired=100.f*(midi-(note.sourceMidiCenter>=0.f?note.sourceMidiCenter:note.midiNote));
    }
    if (note.contour.empty()) return std::pair { repaired, 0.0f };
    const auto right = std::lower_bound(note.contour.begin(), note.contour.end(), localSeconds,
        [](const PitchPoint& point, double time) { return point.timeSeconds < time; });
    const auto rightIndex = right == note.contour.end()
        ? note.contour.size() - 1 : static_cast<std::size_t>(std::distance(note.contour.begin(), right));
    const auto leftIndex = rightIndex > 0 && note.contour[rightIndex].timeSeconds > localSeconds
        ? rightIndex - 1 : rightIndex;
    const auto& left = note.contour[leftIndex];
    const auto& next = note.contour[rightIndex];
    if (!note.sourceF0 && (!left.voiced || !next.voiced)) return std::nullopt;
    const auto amount = next.timeSeconds > left.timeSeconds
        ? static_cast<float>(juce::jlimit(0.0, 1.0,
            (localSeconds - left.timeSeconds) / (next.timeSeconds - left.timeSeconds))) : 0.0f;
    const auto source = left.relativeCents
        + (next.relativeCents - left.relativeCents) * amount;
    const auto leftTarget = contourTarget(note, leftIndex, batch);
    const auto rightTarget = contourTarget(note, rightIndex, batch);
    return std::pair { note.sourceF0 ? repaired : source, leftTarget + (rightTarget - leftTarget) * amount };
}

float amplitudeGainAt(const std::vector<AmplitudeEnvelopePoint>& envelope,
                      double localSeconds, float basePercent = 100.0f)
{
    // The base value scales the whole envelope, and an empty envelope is an
    // implied flat 0 dB line that the base raises just the same.  Everything
    // is done on the linear gain so the -60 dB floor and +12 dB ceiling match
    // the drawn envelope's own clamps.
    const auto factor = juce::jlimit(0.0f, 200.0f, basePercent) / 100.0f;
    const auto apply = [factor](float linearGain)
    {
        if (factor <= 1.0e-6f) return 0.0f;
        const auto scaled = linearGain * factor;
        if (scaled <= 1.0e-4f) return 0.0f;
        return juce::jlimit(0.0f, 3.981072f, scaled); // +12 dB ceiling.
    };
    if (envelope.empty()) return apply(1.0f);
    const auto right = std::lower_bound(envelope.begin(), envelope.end(), localSeconds,
        [](const auto& point, double time) { return point.timeSeconds < time; });
    if (right == envelope.begin())
        return apply(backend::envelopeGainFromDb(right->gainDb));
    if (right == envelope.end())
        return apply(backend::envelopeGainFromDb(envelope.back().gainDb));
    const auto& left = *(right - 1);
    const auto span = right->timeSeconds - left.timeSeconds;
    const auto amount = span > 1.0e-9
        ? static_cast<float>(juce::jlimit(0.0, 1.0,
            (localSeconds - left.timeSeconds) / span)) : 0.0f;
    const auto db = backend::envelopeDbBetween(left.gainDb,right->gainDb,amount,left.linearToNext);
    return apply(backend::envelopeGainFromDb(db));
}

std::pair<float, float> panGains(float pan, bool mono)
{
    pan = juce::jlimit(-1.0f, 1.0f, pan);
    if (mono)
        return { std::sqrt(0.5f * (1.0f - pan)),
                 std::sqrt(0.5f * (1.0f + pan)) };
    // Stereo tracks use a balance law: centre must preserve both source
    // channels at unity instead of applying an unintended -3 dB attenuation.
    return { pan > 0.0f ? std::sqrt(1.0f - pan) : 1.0f,
             pan < 0.0f ? std::sqrt(1.0f + pan) : 1.0f };
}

// Request adapter for the shared limiter (NativeExpressionBudget.h).
inline void boundNativeTargetExpressionFrames(backend::Mld5FileRenderRequest& request,
    const std::vector<NativeOwnedFrame>& frames, const NativeExpressionBudget& budget = {})
{ boundNativeExpressionFrames(request.targetMidi, frames, budget); }
void boundNativeTargetExpression(backend::Mld5FileRenderRequest& request, const ClipData& clip,
    const SharedPitchLines& lines, double requestOffset = 0.0)
{
    if (clip.notes.empty()) return;
    std::vector<NativeOwnedFrame> frames(request.targetMidi.size());
    const auto period = request.framePeriodMs / 1000.0;
    for (std::size_t frame = 0; frame < request.targetMidi.size(); ++frame)
    {
        const auto local = std::min(request.targetDurationSeconds, frame * period) - requestOffset;
        for (const auto& note : clip.notes)
        {
            if (note.pronunciationKind != PronunciationKind::normal || note.nativeUnpitched
                || note.durationSeconds <= 1.0e-9) continue;
            if (local < note.startSeconds - 1.0e-9 || local >= note.startSeconds + note.durationSeconds) continue;
            // Split bridge halves carry arbitrary annotation pitches. Their
            // resolved shared target cannot be budgeted around those pitches.
            if(const auto* m=lines.memberFor(note.id);m&&m->inSplitPitch(clip.startSeconds+local))break;
            frames[frame] = {&note, local - note.startSeconds,
                std::max(1.0e-9, std::min(.12, note.durationSeconds * .25))};
            break;
        }
    }
    boundNativeTargetExpressionFrames(request, frames, nativeExpressionBudgetFromEnvironment());
}
void applyNativeSharedPitch(backend::Mld5FileRenderRequest& request, const ClipData& clip,
    const SharedPitchLines& lines, double requestOffset = 0.0)
{
    const auto period = request.framePeriodMs / 1000.0;
    for (std::size_t frame = 0; frame < request.targetMidi.size(); ++frame)
    {
        const bool voiced=request.targetMidi[frame]>0;
        const bool hasIntent=frame<request.mld5TargetMidiIntent.size()&&request.mld5TargetMidiIntent[frame]>0;
        if (!voiced&&!hasIntent) continue; // never fabricate a source voicing mask
        const auto local = std::min(request.targetDurationSeconds, frame * period) - requestOffset;
        for (const auto& note : clip.notes)
        {
            if (local < note.startSeconds - 1.0e-9
                || local > note.startSeconds + note.durationSeconds + 1.0e-9) continue;
            const auto* member = lines.memberFor(note.id);
            if (!member || !member->nativeSharedCurve || !member->renderSharedCurve) continue;
            const auto absoluteTime = clip.startSeconds + local;
            if (member->connectionPitchOnly && std::none_of(member->connectionPitchWindows.begin(),member->connectionPitchWindows.end(),
                [&](const auto& window){return absoluteTime>=window.getStart()-1.0e-9&&absoluteTime<=window.getEnd()+1.0e-9;})) continue;
            const auto target=member->line->midiAt(clip.startSeconds + local)
                + (member->virtualSinglePitch ? 0.f : static_cast<float>(vibratoCentsAt(note,
                    juce::jlimit(0.0, note.durationSeconds, local - note.startSeconds)) / 100.0));
            if(voiced)request.targetMidi[frame]=target;
            if(hasIntent&&target>0)request.mld5TargetMidiIntent[frame]=target;
            break;
        }
    }
}

// Shared with the offline request probe: these are render-only transformations,
// never edits to the authoring snapshot.
void normalizeNativeRenderContent(ProjectData& project)
{
    expandProjectClipParts(project);
    for (auto& track : project.tracks)
    {
        if (trackUsesVoicebankSynthesis(track)) continue;
        std::erase_if(track.clips, [](const auto& clip) { return clip.audioDurationSeconds == 0.0; });
        for (auto& clip : track.clips)
            if (clip.audioDurationSeconds >= 0.0)
            {
                const auto offset = clip.audioStartSeconds;
                clip.startSeconds += offset;
                clip.durationSeconds = clip.audioDurationSeconds;
                for (auto& note : clip.notes) note.startSeconds -= offset;
                for (auto& point : clip.sourceTimeMap) point.targetSeconds -= offset;
                shiftClipGainEnvelopes(clip,-offset);
                clip.audioStartSeconds = 0.0; clip.audioDurationSeconds = -1.0;
            }
    }
}

bool resolveNativeRenderOverlaps(const TrackData& original,
    const std::vector<NativeConnection>& connections,
    std::vector<ResolvedNativeOverlapBoundary>& boundaries,
    std::set<juce::String>& assemblyClips, juce::String& error)
{
    for (const auto& edge : connections)
    {
        if (edge.type != "native-overlap") continue;
        const bool ownsLeft = std::any_of(original.clips.begin(),original.clips.end(),[&](const auto& clip)
        {return std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& note){return note.id==edge.leftNoteId;});});
        if (!ownsLeft) continue;
        ResolvedNativeOverlapBoundary boundary;
        if (!resolveNativeOverlapBoundary(original,edge,boundary,error)) return false;
        assemblyClips.insert(boundary.parentClipId+":"+boundary.leftOwnerId);
        assemblyClips.insert(boundary.parentClipId+":"+boundary.rightOwnerId);
        boundaries.push_back(std::move(boundary));
    }
    return true;
}

void applyNativeVirtualPitchStages(const TrackData& authority,
    const std::vector<NativeVirtualRenderGroup>& groups, SharedPitchLines& lines,
    std::vector<ResolvedConnectionPitchCurve>& curves)
{
    if (!curves.empty()) lines=overlayResolvedConnectionPitchCurves(authority,std::move(lines),curves);
    std::vector<ResolvedConnectionPitchCurve> continuity;
    const NativeVirtualEndpointIndex endpoints(authority);
    // Every group reads the same pre-overlay lines. Join all work before
    // changing any line and preserve the original traversal order for ties.
    std::vector<const NativeVirtualRenderGroup*> active;
    for(const auto& group:groups)if(group.trackId==authority.id)active.push_back(&group);
    std::vector<std::vector<ResolvedConnectionPitchCurve>> byGroup(active.size());
    perfParallelFor(active.size(),active.size()<4?1:std::min(4,perfTrackPreparationWorkers()),[&](size_t index){
        const auto& group=*active[index];
        byGroup[index]=nativeVirtualContinuityCurves(authority,group.id,group.plan,lines,{},nullptr,&endpoints);
    });
    for(auto& derived:byGroup)continuity.insert(continuity.end(),std::make_move_iterator(derived.begin()),std::make_move_iterator(derived.end()));
    if (!continuity.empty())
    {
        lines=overlayResolvedConnectionPitchCurves(authority,std::move(lines),continuity);
        curves.insert(curves.end(),std::make_move_iterator(continuity.begin()),std::make_move_iterator(continuity.end()));
    }
    for (const auto& group : groups) if (group.trackId==authority.id)
        bindNativeVirtualSinglePitch(lines,authority,group.id,group.plan,&endpoints);
}

backend::PitchRenderBackend wcsBackend(PitchAlgorithm a)
{
    return a==PitchAlgorithm::wcsK0?backend::PitchRenderBackend::wcsK0:
           a==PitchAlgorithm::wcsHF?backend::PitchRenderBackend::wcsHF:
           a==PitchAlgorithm::wcsHN?backend::PitchRenderBackend::wcsHN:
           a==PitchAlgorithm::wcsK1?backend::PitchRenderBackend::wcsK1:
           a==PitchAlgorithm::wcsV1?backend::PitchRenderBackend::wcsV1:
           a==PitchAlgorithm::wcsV2?backend::PitchRenderBackend::wcsV2:
           a==PitchAlgorithm::wcsPK?backend::PitchRenderBackend::wcsPK:backend::PitchRenderBackend::wcsK2;
}

void appendWcsSpans(backend::Mld5FileRenderRequest& r,const ClipData& clip,double offset)
{
    if(!backend::isWcsBackend(r.pitchBackend))return;
    for(const auto& n:clip.notes)if(!n.nativeUnpitched&&n.wcsKernel&&isWcsPitch(*n.wcsKernel)){
        const double from=offset+std::max(0.,n.startSeconds),to=offset+std::min(clip.durationSeconds,n.startSeconds+n.durationSeconds);
        if(to>from){r.wcsSpans.push_back({from,to,wcsBackend(*n.wcsKernel)});r.preserveUneditedSource=false;}
    }
    // A one-note recording may include a consonant before its score start.
    // Its override owns that pre-roll and any released tail as well.
    if(clip.notes.size()==1&&clip.notes.front().wcsKernel&&!clip.notes.front().nativeUnpitched&&!r.wcsSpans.empty()
        &&r.wcsSpans.back().from>=offset){r.wcsSpans.back().from=offset;r.wcsSpans.back().to=offset+clip.durationSeconds;}
}

// Bind curve references once per active note, never copy point vectors per frame.
// A dev-authored enabled lane owns its parameter. 0.31 automation may replace
// a scalar but never an existing active dev curve.
struct WcsFrameSampler
{
    const NoteData* bound=nullptr;
    std::array<const FlagCurve*,backend::wcsNames.size()> curves{};
    bool automated=false;
    void sample(backend::Mld5FileRenderRequest& request,const NoteData& note,int frame,double local)
    {
        if(!backend::isWcsBackend(request.pitchBackend))return;
        if(bound!=&note){
            bound=&note;curves.fill(nullptr);automated=false;
            if(note.utauFlagCurveEnabled)for(const auto& curve:note.utauFlagCurves){
                if(curve.points.empty()||!curve.flag.startsWith("WCS:"))continue;
                const auto name=curve.flag.substring(4);
                for(size_t i=0;i<curves.size();++i)if(name==backend::wcsNames[i]){curves[i]=&curve;break;}
            }
            for(const auto& lane:note.wcsTone.lanes)if(lane.enabled&&!lane.points.empty())curves.at(lane.parameter)=nullptr;
            automated=std::any_of(curves.begin(),curves.end(),[](auto* c){return c!=nullptr;});
        }
        if(!automated&&note.wcsTone.lanes.empty())return;
        if(request.wcsTone.empty())request.wcsTone.resize(request.targetMidi.size());
        auto& values=request.wcsTone[size_t(frame)];
        values=note.wcsTone.at(local/std::max(1.e-9,note.durationSeconds));
        if(automated)for(int i=0;i<int(curves.size());++i)if(curves[i])
            values[i]=std::clamp(flagCurveValueAt(curves[i]->points,local),backend::wcsMin(i),backend::wcsMax(i));
        request.preserveUneditedSource=false;
    }
};

// joinedStart / joinedEnd indicate a Melodyne pitch join (AudioEngine::clipsJoinAt).
backend::Mld5FileRenderRequest makeRenderRequest(const ClipData& clip, const TrackData& track,
                                                  const juce::File& hifiganModelDirectory,
                                                  const backend::OrtExecutionConfig& inference,
                                                  bool joinedStart = false,
                                                  bool joinedEnd = false,
                                                  const SharedPitchLines* sharedLines = nullptr,
                                                  const NativeSharedEnvelopes* sharedEnvelopes = nullptr)
{
    const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_NATIVE_REQUEST_TRACE",{});
    const auto traceStart=tracePath.isNotEmpty()?juce::Time::getMillisecondCounterHiRes():0.;
    const auto trace=[&](const char* stage)
    {
        if(tracePath.isNotEmpty())juce::File(tracePath).appendText(juce::String(stage)+" | clip="+clip.id+" file="+clip.sourceFile.getFileName()+" target="+juce::String(clip.durationSeconds,6)+" notes="+juce::String(int(clip.notes.size()))+" elapsed_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-traceStart,3)+"\n");
    };
    trace("begin");
    backend::Mld5FileRenderRequest request;
    request.sourceFile = clip.sourceFile;
    request.sourceOffsetSeconds = clip.sourceOffsetSeconds;
    request.sourceDurationSeconds = clip.sourceDurationSeconds > 1.0e-9
        ? clip.sourceDurationSeconds : clip.durationSeconds;
    // Every clip in a real project carries an explicit sourceTimeMap, so the
    // per-note consonant anchor below is never used: the whole crop is read at
    // one rate, sourceDuration/duration. Measured on mottai that ratio reaches
    // 6.09x (+31 semitones), i.e. a 32 ms consonant window reading 150 ms of
    // source, which is what destroys the burst. Cap the read rate for MLD only.
    // HACHI_MLD5_CONSONANT_RATE=0 disables; the default cap is 3x.
    {
        const auto text = juce::SystemStats::getEnvironmentVariable(
            "HACHI_MLD5_CONSONANT_RATE", {});
        const auto isMld = track.pitchAlgorithm == PitchAlgorithm::mld5
            || track.pitchAlgorithm == PitchAlgorithm::mld3;
        const auto cap = text.trim().isNotEmpty() && isMld
            ? std::clamp(text.getDoubleValue(), 1.0, 8.0) : 0.0;
        if (cap > 0.0)
        {
            const auto maxSource = request.targetDurationSeconds * cap;
            if (request.sourceDurationSeconds > maxSource)
                request.sourceDurationSeconds = maxSource;
        }
    }
    request.targetDurationSeconds = clip.durationSeconds;
    // Diagnostic post-roll: render a short real tail beyond the owner's audible
    // end so a handover can still hear it. Source clock, pitch curves and author
    // controls are untouched; the mixer decides whether the tail is used.
    const auto postRollMs = track.pitchAlgorithm==PitchAlgorithm::mld5
        ? juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_POSTROLL_MS",{}).getDoubleValue() : 0.0;
    const auto postRollSeconds = std::isfinite(postRollMs)&&postRollMs>0.0
        ? std::clamp(postRollMs/1000.0,0.0,0.03) : 0.0;
    if(postRollSeconds>0.0)
    {
        request.targetDurationSeconds += postRollSeconds;
        request.sourceDurationSeconds += postRollSeconds;
    }
    request.preserveUneditedSource = trackIsSpeech(track) || std::all_of(clip.notes.begin(), clip.notes.end(), [](const auto& note)
    { return nativeSourcePitchIsKnown(note) || nativePendingPitchIsNeutral(note); });
    request.hifiganModelDirectory = hifiganModelDirectory;
    request.inference = inference;
    // The neural decoder fades each edge over 3 ms so that a clip boundary
    // whose phase is unrelated to the next one does not click.  A joined seam
    // is not one of those -- the mixer crossfades it -- and baking a 3 ms fade
    // into both sides of every join dips the level at each of them.  A bare
    // de-click is enough there.
    if (track.pitchAlgorithm == PitchAlgorithm::nsfHifigan)
    {
        if (joinedStart) request.neuralGuardStartSeconds = 0.0005f;
        if (joinedEnd) request.neuralGuardEndSeconds = 0.0005f;
    }
    switch (track.pitchAlgorithm)
    {
        case PitchAlgorithm::nsfHifigan:
            request.pitchBackend = backend::PitchRenderBackend::nsfHifigan;
            break;
        case PitchAlgorithm::mld3:
            request.pitchBackend = backend::PitchRenderBackend::mld3;
            break;
        case PitchAlgorithm::mld3Smooth:
            request.pitchBackend = backend::PitchRenderBackend::mld3Smooth;
            break;
        case PitchAlgorithm::psola:
            request.pitchBackend = backend::PitchRenderBackend::psola;
            break;
        case PitchAlgorithm::speech:
            request.pitchBackend = backend::PitchRenderBackend::speech;
            break;
        case PitchAlgorithm::world:
            request.pitchBackend = backend::PitchRenderBackend::world;
            break;
        case PitchAlgorithm::vocalShifter:
            request.pitchBackend = backend::PitchRenderBackend::vslib;
            break;
        case PitchAlgorithm::wcsK2:
        case PitchAlgorithm::wcsPK:
        case PitchAlgorithm::wcsK0:
        case PitchAlgorithm::wcsK1:
        case PitchAlgorithm::wcsV1:
        case PitchAlgorithm::wcsV2:
        case PitchAlgorithm::wcsHF:
        case PitchAlgorithm::wcsHN:
            request.pitchBackend = wcsBackend(track.pitchAlgorithm);
            appendWcsSpans(request,clip,0.);
            if(track.pitchAlgorithm==PitchAlgorithm::wcsPK)request.preserveUneditedSource=false;
            break;
        case PitchAlgorithm::utau:
        case PitchAlgorithm::mld5:
        default:
            request.pitchBackend = backend::PitchRenderBackend::mld5;
            break;
    }
    request.stretchAlgorithm = trackIsSpeech(track) || track.pitchAlgorithm == PitchAlgorithm::psola ? 0 : static_cast<int>(track.stretchAlgorithm);
    request.normalizeVolume = track.normalizeVolume&&!trackShowsAllNativeRegions(track);
    request.nsfSmoothPitchTransitions = track.nsfSmoothPitchTransitions;
    request.nsfNoiseProtection = track.nsfNoiseProtection;
    request.nsfHnsepEnabled = track.nsfHnsepEnabled;
    request.nsfIncrementalRender = track.nsfNoiseProtection;
    request.mld5UseNativeGrid=track.pitchAlgorithm==PitchAlgorithm::mld5 && track.mld5UseNativeGrid;
     request.referencePitchHz=std::clamp(track.referencePitchHz,300.0,600.0);
    request.mld5SpliceBeforePitch=track.pitchAlgorithm==PitchAlgorithm::mld5&&track.renderOrder==RenderOrder::stretchSpliceThenPitch;
    // Decoding a clip on its own can leave its level below the source's; the
    // phrase-at-a-time order does not have that problem, because the model sees
    // the whole phrase.  The floor was raised in the per-clip order to
    // compensate -- but a splice-first reference never raises it, so per-clip
    // flooring is exactly what pulled a process-then-splice render away from a
    // splice-first bounce (each of many short clips floored independently).
    // Match the reference's behaviour: leave the neural level untouched here.
    request.matchNsfSourceLevel = false;
    // MLD5/MLD3 read the whole crop through one time map, so the consonant anchor
    // is the only thing that can keep a burst near 1:1. Allow at most 3x there.
    // HACHI_MLD5_CONSONANT_RATE=0 restores the unclamped map.
    const auto consonantRateText = juce::SystemStats::getEnvironmentVariable(
        "HACHI_MLD5_CONSONANT_RATE", {});
    const auto consonantRate = consonantRateText.trim() == "0" ? 0.0
        : (track.pitchAlgorithm == PitchAlgorithm::mld5 || track.pitchAlgorithm == PitchAlgorithm::mld3)
            ? (consonantRateText.getDoubleValue() > 0.0 ? consonantRateText.getDoubleValue() : 3.0)
            : 0.0;
    for (const auto& point : nativeSourceTimeMap(clip, clip.durationSeconds, 0.0, consonantRate))
        request.timeMap.push_back({ point.targetSeconds, point.sourceSeconds });
    constexpr auto framePeriodSeconds = 0.005;
    request.framePeriodMs = framePeriodSeconds * 1000.0;
    const auto frameCount = std::max(2, static_cast<int>(std::ceil(clip.durationSeconds
                                                                   / framePeriodSeconds)) + 1);
    request.sourceMidi.resize(static_cast<std::size_t>(frameCount), 0.0f);
    request.targetMidi.resize(static_cast<std::size_t>(frameCount), 0.0f);
    if(track.pitchAlgorithm==PitchAlgorithm::mld5 || track.pitchAlgorithm==PitchAlgorithm::psola){request.mld5SourceMidiHint.assign(std::size_t(frameCount),0.f);request.mld5TargetMidiIntent.assign(std::size_t(frameCount),0.f);}
    request.formantSemitones.resize(static_cast<std::size_t>(frameCount), 0.0f);
    trace("source-clock-ready");
    const auto ownEnvelopes = sharedEnvelopes ? NativeSharedEnvelopes{} : nativeSharedEnvelopes(track);
    trace("shared-envelopes-ready");
    const auto& envelopes = sharedEnvelopes ? *sharedEnvelopes : ownEnvelopes;
    request.noteGain.resize(static_cast<std::size_t>(frameCount), 1.0f);
    request.tension.resize(static_cast<std::size_t>(frameCount), 0.0f);
    request.breath.resize(static_cast<std::size_t>(frameCount), 0.0f);
    request.robustPitchCurve.resize(static_cast<std::size_t>(frameCount), 0.0f);
    RenderContourBatches contourBatches;
    WcsFrameSampler wcsSampler;
    for (int frame = 0; frame < frameCount; ++frame)
    {
        const auto time = std::min(clip.durationSeconds, static_cast<double>(frame) * framePeriodSeconds);
        for (std::size_t noteIndex = 0; noteIndex < clip.notes.size(); ++noteIndex)
        {
            const auto& note = clip.notes[noteIndex];
            const auto local = time - note.startSeconds;
            if (local < -1.0e-9 || local > note.durationSeconds + 1.0e-9) continue;
            request.formantSemitones[static_cast<std::size_t>(frame)] = trackIsSpeech(track) ? 0.f : note.formantSemitones;
            const auto clampedLocal = juce::jlimit(0.0, note.durationSeconds, local);
            wcsSampler.sample(request,note,frame,clampedLocal);
            request.noteGain[static_cast<std::size_t>(frame)] = vocal::noteLevel(note,clampedLocal,
                envelopes.contains(note.id) ? backend::envelopeGainFromDb(nativeEnvelopeDbAt(*envelopes.at(note.id).points, clip.startSeconds + time))
                    : amplitudeGainAt(note.amplitudeEnvelope, clampedLocal, note.amplitudeEnvelopeBasePercent));
            if (trackIsSpeech(track)) break; // Timing and level only. Keep authored pitch edits dormant.
            request.tension[static_cast<std::size_t>(frame)] = note.tension;
            request.breath[static_cast<std::size_t>(frame)] = note.breath;
            // Keep adjacent robust notes as separate detector regions.  A
            // boolean mask alone lets a slope limiter bridge two valid notes
            // at a hard musical interval and mistakes it for an F0 outlier.
            // Zero remains disabled; positive values identify the owning note.
            request.robustPitchCurve[static_cast<std::size_t>(frame)] =
                note.robustPitchCurve && !note.sourceF0 ? static_cast<float>(noteIndex + 1) : 0.0f;
            const auto* batch = contourBatches.forNote(note);
            const auto cents = contourAt(note, clampedLocal, batch);
            const auto sourceCenter = note.sourceMidiCenter >= 0.0f ? note.sourceMidiCenter : note.midiNote;
            if((track.pitchAlgorithm==PitchAlgorithm::mld5 || track.pitchAlgorithm==PitchAlgorithm::psola)&&!note.sourceF0&&!note.nativeUnpitched&&note.sourceMidiCenter>=0&&nativeSourcePitchIsKnown(note)
                &&note.nativeRole!=NativeSegmentRole::silence&&note.nativeRole!=NativeSegmentRole::noise&&note.nativeRole!=NativeSegmentRole::breath)
            {
                // Legacy imports conflated missing sparse-property coverage with
                // true UV. Preserve its mask here; merely pass SAME-note intent.
                // Only the source-PCM detector may authorise a render-only repair.
                std::optional<std::pair<float,float>> intent=cents;
                if(!intent)for(std::size_t i=0;i<note.contour.size();++i)
                {
                    const auto& point=note.contour[i];
                    if(point.voiced&&point.timeSeconds<=clampedLocal+1.e-9)
                        intent=std::pair{point.relativeCents,contourTarget(note,i,batch)};
                }
                if(intent){request.mld5SourceMidiHint[std::size_t(frame)]=sourceCenter+intent->first/100.f;
                    request.mld5TargetMidiIntent[std::size_t(frame)]=note.midiNote+(intent->second+vibratoCentsAt(note,clampedLocal))/100.f;}
            }
            if (!cents) break; // Preserve the analysed unvoiced mask for all existing backends.
            request.sourceMidi[static_cast<std::size_t>(frame)] = sourceCenter + cents->first / 100.0f;
            if (note.sourceF0)
            {
                if (request.repairedSourceMidi.empty()) request.repairedSourceMidi.resize(request.sourceMidi.size());
                request.repairedSourceMidi[std::size_t(frame)]=request.sourceMidi[std::size_t(frame)];
            }
            // Vibrato is a target-pitch edit, not a display-only decoration.
            // Keep it in the common request so NSF-HiFiGAN and every model-free
            // native backend hear exactly what the piano roll draws.
            request.targetMidi[static_cast<std::size_t>(frame)] = note.midiNote
                + (cents->second + vibratoCentsAt(note, clampedLocal)) / 100.0f;
            break;
        }
    }

    if (trackIsSpeech(track)) return request;
    trace("frame-controls-ready");
    // Optional source-pitch refinement. The 441 Hz tables come from the offline
    // Melodyne-3 reverse front end and are 4.4x finer than FCPE's 10 ms frame /
    // 64 ms window. Only the PITCH VALUE of a frame the host already marks voiced
    // is replaced; voicing itself is never changed here, so the host's UV mask,
    // author fades and note structure stay authoritative. Off unless
    // HACHI_MLD5_SOURCE_TABLES points at a directory holding index.json.
    // MLD5 only. The 441 Hz refinement measurably helps MLD5 (period slips
    // -7.7%) but regresses MLD3 crisp/smooth, which derives its source period
    // through a different path: measured whole-song MLD3 M1 >=0.1 FS
    // 12,418 -> 12,555, M2 1,846 -> 1,909, M4 4,637 -> 4,703 when it is on.
    if (track.pitchAlgorithm == PitchAlgorithm::mld5)
    {
        const auto tablesDir = juce::SystemStats::getEnvironmentVariable(
            "HACHI_MLD5_SOURCE_TABLES", {});
        if (tablesDir.isNotEmpty() && clip.sourceFile.existsAsFile())
        {
            auto& tables = backend::MldSourceFeatureTables::instance();
            if (!tables.ready()) tables.open(juce::File(tablesDir));
            static const bool tablesDiag = juce::SystemStats::getEnvironmentVariable(
                "HACHI_MLD5_SOURCE_TABLES_TRACE", {}).isNotEmpty();
            static juce::CriticalSection shaMutex;
            static std::unordered_map<std::string, std::string> shaCache;
            std::string sha;
            const auto shaKey = clip.sourceFile.getFullPathName().toStdString();
            // The digest is a pure function of the file, so the cache lock only
            // has to cover the lookup and the store. Holding it across the whole
            // file hash serialised every render/preparation thread behind one
            // large WAV. HACHI_SHA_OFFLOCK=0 restores that exact previous scope.
            if (juce::SystemStats::getEnvironmentVariable("HACHI_SHA_OFFLOCK", {}).trim() == "0")
            {
                const juce::ScopedLock lock(shaMutex);
                if (const auto it = shaCache.find(shaKey); it != shaCache.end()) sha = it->second;
                else
                {
                    sha = juce::SHA256(clip.sourceFile).toHexString().toStdString();
                    std::transform(sha.begin(), sha.end(), sha.begin(),
                        [](unsigned char c) { return char(std::tolower(c)); });
                    shaCache[shaKey] = sha;
                }
            }
            else
            {
                {
                    const juce::ScopedLock lock(shaMutex);
                    if (const auto it = shaCache.find(shaKey); it != shaCache.end()) sha = it->second;
                }
                if (sha.empty())
                {
                    auto computed = juce::SHA256(clip.sourceFile).toHexString().toStdString();
                    std::transform(computed.begin(), computed.end(), computed.begin(),
                        [](unsigned char c) { return char(std::tolower(c)); });
                    const juce::ScopedLock lock(shaMutex);
                    // A concurrent owner may have finished the same file first.
                    // Every candidate is the same digest, and the cache stays
                    // the single published authority.
                    const auto [stored, inserted] = shaCache.try_emplace(shaKey, computed);
                    sha = inserted ? computed : stored->second;
                }
            }
            if (tablesDiag)
            {
                static juce::CriticalSection diagMutex;
                static int reported = 0;
                const juce::ScopedLock lock(diagMutex);
                if (reported < 3)
                {
                    ++reported;
                    std::fprintf(stderr, "source-tables count=%zu sha=%s file=%s\n",
                        tables.tableCount(), sha.c_str(),
                        clip.sourceFile.getFileName().toRawUTF8());
                    std::fflush(stderr);
                }
            }
            if (auto table = tables.find(sha); table && table->rows > 1)
            {
                const auto diag = juce::SystemStats::getEnvironmentVariable(
                    "HACHI_MLD5_SOURCE_TABLES_TRACE", {}).isNotEmpty();
                const auto& map = request.timeMap;
                const auto mapped = [&map](double target)
                {
                    if (map.empty()) return 0.0;
                    if (target <= map.front().targetSeconds) return map.front().sourceSeconds;
                    if (target >= map.back().targetSeconds) return map.back().sourceSeconds;
                    for (std::size_t i = 1; i < map.size(); ++i)
                        if (target <= map[i].targetSeconds)
                        {
                            const auto& a = map[i - 1];
                            const auto& b = map[i];
                            const auto span = b.targetSeconds - a.targetSeconds;
                            const auto f = span > 1.0e-12 ? (target - a.targetSeconds) / span : 0.0;
                            return a.sourceSeconds + (b.sourceSeconds - a.sourceSeconds) * f;
                        }
                    return map.back().sourceSeconds;
                };
                int refined = 0;
                int forcedUv = 0;
                // Real unvoiced detection, not the input pitch line. A continuous
                // author curve must not make the engine run periodic transport
                // through a consonant: Melodyne's own analysis says those rows have
                // no period, and 10_unpitched.md requires such spans to be handled
                // as unpitched. Opt-in (HACHI_MLD5_SOURCE_UV=1) until a listening
                // comparison decides: forcing it changes 37% of the song's frames
                // and measured M1/M3b/M5 all got worse while roughness stayed flat.
                const bool useRealUv = juce::SystemStats::getEnvironmentVariable(
                    "HACHI_MLD5_SOURCE_UV", {}).trim() == "1";
                for (int frame = 0; frame < frameCount; ++frame)
                {
                    auto slot = static_cast<std::size_t>(frame);
                    if (!request.repairedSourceMidi.empty() && request.repairedSourceMidi[slot]>0) continue;
                    const auto absoluteForUv = request.sourceOffsetSeconds
                        + mapped(std::min(clip.durationSeconds, frame * framePeriodSeconds));
                    const auto uvIndex = static_cast<std::ptrdiff_t>(std::lower_bound(
                        table->rowSeconds.begin(), table->rowSeconds.end(),
                        absoluteForUv) - table->rowSeconds.begin());
                    const auto uvRow = static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(
                        uvIndex, 0, std::ptrdiff_t(table->rows) - 1));
                    if (useRealUv && !table->voiced(uvRow))
                    {
                        // The acoustic analyser heard no period here. Drop the
                        // periodic path so the owner's dry source carries the
                        // consonant instead of a transported earlier period.
                        if (request.sourceMidi[slot] > 0.0f) ++forcedUv;
                        request.sourceMidi[slot] = 0.0f;
                        request.targetMidi[slot] = 0.0f;
                        continue;
                    }
                    if (!(request.sourceMidi[slot] > 0.0f)) continue;
                    const auto absolute = request.sourceOffsetSeconds
                        + mapped(std::min(clip.durationSeconds, frame * framePeriodSeconds));
                    const auto it = std::lower_bound(table->rowSeconds.begin(),
                        table->rowSeconds.end(), absolute);
                    const auto index = static_cast<std::ptrdiff_t>(it - table->rowSeconds.begin());
                    const auto lower = static_cast<std::ptrdiff_t>(std::clamp<std::ptrdiff_t>(
                        index - 1, 0, std::ptrdiff_t(table->rows) - 1));
                    const auto upper = static_cast<std::ptrdiff_t>(std::clamp<std::ptrdiff_t>(
                        index, 0, std::ptrdiff_t(table->rows) - 1));
                    const auto midiAt = [&table](std::ptrdiff_t row)
                    {
                        const auto r = static_cast<std::size_t>(row);
                        return table->voiced(r) ? table->midi(r) : 0.0f;
                    };
                    const auto lowMidi = midiAt(lower);
                    const auto highMidi = midiAt(upper);
                    // Interpolate between the two 441 Hz rows that straddle the read
                    // point instead of snapping to the nearest one: a nearest-row
                    // pick adds a 2.27 ms staircase to a curve the host samples every
                    // 5 ms, which shows up as extra flux. A missing neighbour (UV or a
                    // gap between analysed ranges) falls back to the voiced one.
                    float midi = 0.f;
                    if (lowMidi > 0.f && highMidi > 0.f && upper > lower)
                    {
                        const auto t0 = table->rowSeconds[std::size_t(lower)];
                        const auto t1 = table->rowSeconds[std::size_t(upper)];
                        const auto f = t1 > t0 ? std::clamp((absolute - t0) / (t1 - t0), 0.0, 1.0) : 0.0;
                        midi = static_cast<float>(lowMidi + (highMidi - lowMidi) * f);
                    }
                    else midi = lowMidi > 0.f ? lowMidi : highMidi;
                    if (!(midi > 0.0f)) continue;
                    request.sourceMidi[slot] = midi;
                    ++refined;
                }
                if (diag)
                {
                    std::fprintf(stderr, "source-tables %s refined=%d/%d rows=%zu\n",
                        clip.sourceFile.getFileName().toRawUTF8(), refined, frameCount, table->rows);
                    std::fflush(stderr);
                }
            }
        }
    }
    for (const auto& joinedNote : clip.notes)
    {
        if (!joinedNote.connectedToPrevious || joinedNote.nativeIndependentPitch) continue;
        const NoteData* previousNote = nullptr;
        auto previousEnd = -std::numeric_limits<double>::infinity();
        const auto joinedStart = clip.startSeconds + joinedNote.startSeconds;
        for (const auto& candidateClip : track.clips)
            for (const auto& candidate : candidateClip.notes)
            {
                const auto end = candidateClip.startSeconds + candidate.startSeconds
                    + candidate.durationSeconds;
                if (end <= joinedStart + 0.002
                    && end > previousEnd && candidate.id != joinedNote.id)
                {
                    previousEnd = end;
                    previousNote = &candidate;
                }
            }
        if (previousNote != nullptr && !previousNote->nativeIndependentPitch)
        {
            const auto previousCents = contourAt(*previousNote, previousNote->durationSeconds, contourBatches.forNote(*previousNote));
            const auto previousPitch = previousNote->midiNote + (previousCents
                ? (previousCents->second
                    + vibratoCentsAt(*previousNote, previousNote->durationSeconds)) / 100.0f
                : 0.0f);
            const auto joinSeconds = std::min(0.08,
                std::max(0.012, joinedNote.durationSeconds * 0.22));
            const auto firstFrame = juce::jlimit(0, frameCount - 1,
                static_cast<int>(std::llround(joinedNote.startSeconds / framePeriodSeconds)));
            const auto joinFrames = std::min(frameCount - firstFrame,
                std::max(2, static_cast<int>(std::ceil(joinSeconds / framePeriodSeconds))));
            if (joinFrames < 2) continue;
            for (int frame = 0; frame < joinFrames; ++frame)
            {
                auto& target = request.targetMidi[static_cast<std::size_t>(firstFrame + frame)];
                if (!(target > 0.0f)) continue;
                const auto x = static_cast<float>(frame) / static_cast<float>(joinFrames - 1);
                const auto smooth = x * x * (3.0f - 2.0f * x);
                target = previousPitch + (target - previousPitch) * smooth;
            }
        }
    }

    // Native timeline-pitch continuity: where two notes abut on the timeline
    // (not an explicit glide, just neighbours), the per-frame target otherwise
    // steps from the first note's tail pitch to the next note's head pitch in a
    // single frame -- an audible seam in the model backends.  Lay the same short
    // automatic S-transition the UTAU path uses (smoothstep across a small inset
    // either side of the boundary) directly into the target-MIDI line, so the
    // one native pitch line the models read is continuous across the seam.  Only
    // between two voiced sides, so an analysed unvoiced gap is never bridged.
    {
        std::vector<std::size_t> order(clip.notes.size());
        std::iota(order.begin(), order.end(), std::size_t { 0 });
        std::stable_sort(order.begin(), order.end(), [&](auto left, auto right)
        {
            return clip.notes[left].startSeconds < clip.notes[right].startSeconds;
        });
        const auto targetAt = [&](double seconds) -> float
        {
            const auto frame = static_cast<int>(std::llround(seconds / framePeriodSeconds));
            if (frame < 0 || frame >= frameCount) return 0.0f;
            return request.targetMidi[static_cast<std::size_t>(frame)];
        };
        for (std::size_t position = 1; position < order.size(); ++position)
        {
            const auto& previous = clip.notes[order[position - 1]];
            const auto& next = clip.notes[order[position]];
            // Measured F0 already contains the recording's own transition.
            // An analysis boundary must never introduce a target-pitch edit.
            if (nativeTargetIsUnedited(previous) && nativeTargetIsUnedited(next)) continue;
            // Explicit source-pitch restoration excludes artificial boundary bends.
            if (!previous.utauAutoPitchTransition || !next.utauAutoPitchTransition) continue;
            const auto previousEnd = previous.startSeconds + previous.durationSeconds;
            if (std::abs(previousEnd - next.startSeconds) > 0.002) continue;
            // An explicit connection already glided this seam above.
            if (next.connectedToPrevious) continue;
            const auto inset = automaticUtauPitchTransitionInset(
                previous.durationSeconds, next.durationSeconds);
            const auto startSeconds = previousEnd - inset;
            const auto endSeconds = next.startSeconds + inset;
            const auto startPitch = targetAt(startSeconds - framePeriodSeconds * 0.0);
            const auto endPitch = targetAt(endSeconds);
            // Both sides must be voiced (a real target); 0 marks unvoiced.
            if (!(startPitch > 0.0f) || !(endPitch > 0.0f)) continue;
            const auto firstFrame = juce::jlimit(0, frameCount - 1,
                static_cast<int>(std::llround(startSeconds / framePeriodSeconds)));
            const auto lastFrame = juce::jlimit(0, frameCount - 1,
                static_cast<int>(std::llround(endSeconds / framePeriodSeconds)));
            if (lastFrame - firstFrame < 2) continue;
            for (int frame = firstFrame; frame <= lastFrame; ++frame)
            {
                auto& target = request.targetMidi[static_cast<std::size_t>(frame)];
                if (!(target > 0.0f)) continue; // never fabricate over unvoiced
                const auto x = static_cast<float>(frame - firstFrame)
                    / static_cast<float>(lastFrame - firstFrame);
                const auto smooth = x * x * (3.0f - 2.0f * x);
                target = startPitch + (endPitch - startPitch) * smooth;
            }
        }
    }
    trace("adjacent-controls-ready");
    const auto localLines = sharedLines ? SharedPitchLines{} : sharedPitchLines(track);
    trace("shared-lines-ready");
    applyNativeSharedPitch(request, clip, sharedLines ? *sharedLines : localLines);
    // Final-stage musical budget: after every curve/virtual stage is resolved.
    // The saved note target and the drawn line are untouched.
    boundNativeTargetExpression(request, clip, sharedLines ? *sharedLines : localLines);
    for(std::size_t i=0;i<request.mld5TargetMidiIntent.size();++i)if(request.targetMidi[i]>0)request.mld5TargetMidiIntent[i]=request.targetMidi[i];
    trace("done");
    return request;
}

// One request covering a whole glide chain: the clips' time maps stitched
// end to end into one map, and one pitch line with every seam glided so the
// single decode never meets a hard F0 step inside the phrase.
}

backend::Mld5FileRenderRequest AudioEngine::mergedRequestFor(
    const std::vector<const ClipData*>& group, const TrackData& track,
    const juce::File& hifiganModelDirectory,
    const backend::OrtExecutionConfig& inference,
    std::optional<bool> legacyUvCarrier, bool skipSharedPitch,
    const SharedPitchLines* sharedLines)
{
    const bool useLegacyUvCarrier = !isWcsPitch(track.pitchAlgorithm)&&legacyUvCarrier.value_or(!track.nsfNoiseProtection);
    backend::Mld5FileRenderRequest request;
    request.sourceFile = group.front()->sourceFile;
    auto sourceStart = std::numeric_limits<double>::max();
    auto sourceEnd = 0.0;
    std::vector<double> targetOffsets;
    targetOffsets.reserve(group.size());
    auto targetDuration = 0.0;
    for (const auto* clip : group)
    {
        targetOffsets.push_back(targetDuration);
        targetDuration += clip->durationSeconds;
        sourceStart = std::min(sourceStart, clip->sourceOffsetSeconds);
        sourceEnd = std::max(sourceEnd, clip->sourceOffsetSeconds + clip->sourceDurationSeconds);
    }
    request.sourceOffsetSeconds = sourceStart;
    request.sourceDurationSeconds = std::max(1.0e-6, sourceEnd - sourceStart);
    request.targetDurationSeconds = targetDuration;
    request.preserveUneditedSource = std::all_of(group.begin(), group.end(), [](const auto* clip)
    {return std::all_of(clip->notes.begin(), clip->notes.end(), nativeSourcePitchIsKnown);});
    request.hifiganModelDirectory = hifiganModelDirectory;
    request.inference = inference;
    request.pitchBackend = backend::PitchRenderBackend::nsfHifigan;
    if(isWcsPitch(track.pitchAlgorithm))
    {
        request.pitchBackend=wcsBackend(track.pitchAlgorithm);
        for(size_t i=0;i<group.size();++i)appendWcsSpans(request,*group[i],targetOffsets[i]);
        request.referencePitchHz=std::clamp(track.referencePitchHz,300.,600.);
        request.preserveUneditedSource=false;
    }
    request.stretchAlgorithm = static_cast<int>(track.stretchAlgorithm);
    request.normalizeVolume = track.normalizeVolume&&!trackShowsAllNativeRegions(track);
    request.nsfSmoothPitchTransitions = track.nsfSmoothPitchTransitions;
    request.nsfNoiseProtection = track.nsfNoiseProtection;
    request.nsfHnsepEnabled = track.nsfHnsepEnabled;
    request.nsfIncrementalRender = track.nsfNoiseProtection;
    request.isGlideMerged = true;
    // The variable-hop paths read the two sides of a source discontinuity in
    // order, choosing the old source before a seam and the new one after it,
    // so their anchors must not be sorted together across the seam.
    const auto preserveSourceSeams = isWcsPitch(track.pitchAlgorithm)||track.stretchAlgorithm == StretchAlgorithm::variableMelHop
        || track.stretchAlgorithm == StretchAlgorithm::nsfShiftThenSplice
        || track.stretchAlgorithm == StretchAlgorithm::hifiShifterMel
        || track.stretchAlgorithm == StretchAlgorithm::wcsNonLoop;

    for (std::size_t index = 0; index < group.size(); ++index)
    {
        const auto& clip = *group[index];
        const auto targetOffset = targetOffsets[index];
        const auto sourceOffset = clip.sourceOffsetSeconds - sourceStart;
        std::vector<backend::TimeMapPoint> localAnchors;
        if (!clip.sourceTimeMap.empty())
        {
            for (const auto& point : clip.sourceTimeMap)
                localAnchors.push_back({
                    juce::jlimit(0.0, clip.durationSeconds, point.targetSeconds),
                    juce::jlimit(0.0, clip.sourceDurationSeconds, point.sourceSeconds) });
        }
        else
        {
            for (const auto& note : clip.notes)
            {
                const auto noteStart = juce::jlimit(0.0, clip.durationSeconds, note.startSeconds);
                const auto srcStart = clip.durationSeconds > 1.0e-9
                    ? noteStart / clip.durationSeconds * clip.sourceDurationSeconds : 0.0;
                localAnchors.push_back({ noteStart, srcStart });
                if (note.consonantSeconds <= 1.0e-6 || note.attackSpeed <= 1.0e-6f) continue;
                const auto targetAttack = juce::jlimit(noteStart, clip.durationSeconds,
                    noteStart + note.consonantSeconds);
                const auto sourceAttack = juce::jlimit(srcStart, clip.sourceDurationSeconds,
                    srcStart + note.consonantSeconds * static_cast<double>(note.attackSpeed));
                localAnchors.push_back({ targetAttack, sourceAttack });
            }
        }
        localAnchors.push_back({ 0.0, 0.0 });
        localAnchors.push_back({ clip.durationSeconds, clip.sourceDurationSeconds });
        std::stable_sort(localAnchors.begin(), localAnchors.end(),
                         [](const auto& left, const auto& right)
        {
            if (std::abs(left.targetSeconds - right.targetSeconds) > 1.0e-9)
                return left.targetSeconds < right.targetSeconds;
            return left.sourceSeconds < right.sourceSeconds;
        });
        std::vector<backend::TimeMapPoint> localMap;
        for (const auto& anchor : localAnchors)
        {
            if (localMap.empty())
            {
                localMap.push_back(anchor);
                continue;
            }
            auto& previous = localMap.back();
            if (std::abs(anchor.targetSeconds - previous.targetSeconds) <= 1.0e-7)
            {
                previous.sourceSeconds = std::max(previous.sourceSeconds, anchor.sourceSeconds);
                continue;
            }
            if (anchor.sourceSeconds > previous.sourceSeconds + 1.0e-7)
                localMap.push_back(anchor);
        }
        for (const auto& anchor : localMap)
        {
            const backend::TimeMapPoint mapped {
                targetOffset + anchor.targetSeconds,
                sourceOffset + anchor.sourceSeconds
            };
            if (!request.timeMap.empty()
                && std::abs(mapped.targetSeconds - request.timeMap.back().targetSeconds) <= 1.0e-7
                && std::abs(mapped.sourceSeconds - request.timeMap.back().sourceSeconds) <= 1.0e-7)
                continue;
            request.timeMap.push_back(mapped);
        }
    }
    if (!preserveSourceSeams)
    {
        auto anchors = std::move(request.timeMap);
        request.timeMap.clear();
        std::stable_sort(anchors.begin(), anchors.end(), [](const auto& left, const auto& right)
        {
            if (std::abs(left.targetSeconds - right.targetSeconds) > 1.0e-9)
                return left.targetSeconds < right.targetSeconds;
            return left.sourceSeconds < right.sourceSeconds;
        });
        for (const auto& anchor : anchors)
        {
            if (request.timeMap.empty())
            {
                request.timeMap.push_back(anchor);
                continue;
            }
            auto& previous = request.timeMap.back();
            if (std::abs(anchor.targetSeconds - previous.targetSeconds) <= 1.0e-7)
            {
                previous.sourceSeconds = std::max(previous.sourceSeconds, anchor.sourceSeconds);
                continue;
            }
            if (anchor.sourceSeconds > previous.sourceSeconds + 1.0e-7)
                request.timeMap.push_back(anchor);
        }
    }
    if (request.timeMap.empty() || request.timeMap.back().targetSeconds < targetDuration - 1.0e-7)
        request.timeMap.push_back({ targetDuration, sourceEnd - sourceStart });

    constexpr auto framePeriodSeconds = 0.005;
    request.framePeriodMs = framePeriodSeconds * 1000.0;
    const auto frameCount = std::max(2, static_cast<int>(
        std::ceil(targetDuration / framePeriodSeconds)) + 1);
    request.sourceMidi.assign(static_cast<std::size_t>(frameCount), 0.0f);
    request.targetMidi.assign(static_cast<std::size_t>(frameCount), 0.0f);
    request.formantSemitones.assign(static_cast<std::size_t>(frameCount), 0.0f);
    const auto envelopes = nativeSharedEnvelopes(track);
    request.noteGain.assign(static_cast<std::size_t>(frameCount), 1.0f);
    request.tension.assign(static_cast<std::size_t>(frameCount), 0.0f);
    request.breath.assign(static_cast<std::size_t>(frameCount), 0.0f);
    request.robustPitchCurve.assign(static_cast<std::size_t>(frameCount), 0.0f);
    auto lastSourceMidi = 0.0f;
    auto lastTargetMidi = 0.0f;
    RenderContourBatches contourBatches;
    WcsFrameSampler wcsSampler;
    std::vector<NativeOwnedFrame> mergedFrames(static_cast<std::size_t>(frameCount));
    for (int frame = 0; frame < frameCount; ++frame)
    {
        const auto time = std::min(targetDuration, static_cast<double>(frame) * framePeriodSeconds);
        std::size_t index = 0;
        while (index + 1 < group.size() && targetOffsets[index + 1] <= time) ++index;
        const auto& clip = *group[index];
        const auto local = time - targetOffsets[index];
        for (const auto& note : clip.notes)
        {
            const auto noteLocal = local - note.startSeconds;
            if (noteLocal < -1.0e-9 || noteLocal > note.durationSeconds + 1.0e-9) continue;
            if (note.pronunciationKind == PronunciationKind::normal && !note.nativeUnpitched
                && note.durationSeconds > 1.0e-9)
                mergedFrames[static_cast<std::size_t>(frame)] = {&note,
                    std::clamp(noteLocal, 0.0, note.durationSeconds),
                    std::max(1.0e-9, std::min(.12, note.durationSeconds * .25))};
            request.formantSemitones[static_cast<std::size_t>(frame)] = note.formantSemitones;
            const auto clampedLocal = juce::jlimit(0.0, note.durationSeconds, noteLocal);
            wcsSampler.sample(request,note,frame,clampedLocal);
            request.noteGain[static_cast<std::size_t>(frame)] = vocal::noteLevel(note,clampedLocal,
                envelopes.contains(note.id) ? backend::envelopeGainFromDb(nativeEnvelopeDbAt(*envelopes.at(note.id).points, clip.startSeconds + local))
                    : amplitudeGainAt(note.amplitudeEnvelope, clampedLocal, note.amplitudeEnvelopeBasePercent));
            request.tension[static_cast<std::size_t>(frame)] = note.tension;
            request.breath[static_cast<std::size_t>(frame)] = note.breath;
            request.robustPitchCurve[static_cast<std::size_t>(frame)] =
                note.robustPitchCurve && !note.sourceF0 ? static_cast<float>(index + 1) : 0.0f;
            const auto* batch = contourBatches.forNote(note);
            const auto cents = contourAt(note, clampedLocal, batch);
            // Noise protection uses a true UV mask; the unprotected legacy
            // decoder keeps its previous voiced carrier, as old projects did.
            // Explicit native unpitched/muted regions must remain zero in both.
            if (!cents)
            {
                if (useLegacyUvCarrier && !note.nativeUnpitched && !note.sourceF0)
                {
                    if (lastSourceMidi > 0.0f)
                    {
                        request.sourceMidi[static_cast<std::size_t>(frame)] = lastSourceMidi;
                        request.targetMidi[static_cast<std::size_t>(frame)] = lastTargetMidi;
                    }
                    continue;
                }
                break;
            }
            const auto sourceCenter = note.sourceMidiCenter >= 0.0f
                ? note.sourceMidiCenter : note.midiNote;
            lastSourceMidi = sourceCenter + cents->first / 100.0f;
            lastTargetMidi = note.midiNote
                + (cents->second + vibratoCentsAt(note, clampedLocal)) / 100.0f;
            request.sourceMidi[static_cast<std::size_t>(frame)] = lastSourceMidi;
            if (note.sourceF0)
            {
                if (request.repairedSourceMidi.empty()) request.repairedSourceMidi.resize(request.sourceMidi.size());
                request.repairedSourceMidi[std::size_t(frame)]=request.sourceMidi[std::size_t(frame)];
            }
            request.targetMidi[static_cast<std::size_t>(frame)] = lastTargetMidi;
            break;
        }
    }
    // Glide each seam out of the previous clip's tail pitch, so the one decode
    // never sees the step that splicing two independent renders would leave.
    if(!isWcsPitch(track.pitchAlgorithm))for (std::size_t index = 1; index < group.size(); ++index)
    {
        const auto& previousClip = *group[index - 1];
        const auto& nextClip = *group[index];
        if ((!previousClip.notes.empty() && previousClip.notes.back().nativeIndependentPitch)
            || (!nextClip.notes.empty() && nextClip.notes.front().nativeIndependentPitch)) continue;
        auto previousPitch = previousClip.notes.empty()
            ? 0.0 : static_cast<double>(previousClip.notes.back().midiNote);
        if (!previousClip.notes.empty())
        {
            const auto& note = previousClip.notes.back();
            const auto cents = contourAt(note, note.durationSeconds, contourBatches.forNote(note));
            previousPitch = note.midiNote + (cents
                ? (cents->second + vibratoCentsAt(note, note.durationSeconds)) / 100.0f
                : 0.0f);
        }
        const auto joinSeconds = std::min(0.08, std::max(0.012, nextClip.durationSeconds * 0.22));
        const auto firstFrame = juce::jlimit(0, frameCount - 1,
            static_cast<int>(std::llround(targetOffsets[index] / framePeriodSeconds)));
        const auto joinFrames = std::min(frameCount - firstFrame,
            std::max(2, static_cast<int>(std::ceil(joinSeconds / framePeriodSeconds))));
        if (joinFrames < 2) continue;
        for (int frame = 0; frame < joinFrames; ++frame)
        {
            auto& target = request.targetMidi[static_cast<std::size_t>(firstFrame + frame)];
            if (!(target > 0.0f)) continue;
            const auto x = static_cast<float>(frame) / static_cast<float>(joinFrames - 1);
            const auto smooth = x * x * (3.0f - 2.0f * x);
            target = static_cast<float>(previousPitch + (target - previousPitch) * smooth);
        }
    }
    if (!skipSharedPitch)
    {
        const auto localLines = sharedLines ? SharedPitchLines{} : sharedPitchLines(track);
        const auto& lines = sharedLines ? *sharedLines : localLines;
        for (std::size_t index = 0; index < group.size(); ++index)
            applyNativeSharedPitch(request, *group[index], lines, targetOffsets[index]);
        // Same final-stage budget as the single-clip request, on the merged
        // timeline: the ownership was recorded while the target was built, so
        // both paths use one authority and cannot disagree.
        for(std::size_t i=0;i<mergedFrames.size();++i)if(const auto* n=mergedFrames[i].note)
            if(const auto* m=lines.memberFor(n->id);m&&m->inSplitPitch(group.front()->startSeconds+i*framePeriodSeconds))mergedFrames[i]={};
        boundNativeTargetExpressionFrames(request, mergedFrames, nativeExpressionBudgetFromEnvironment());
    }
    return request;
}

namespace
{
bool hasUstPitchLead(const NoteData& note)
{
    // A negative Mode 2 bend is authored in the next note's coordinates.
    // Negative editor support points and Mode 1 samples are independent.
    return !note.utauAutoPitchTransition && !hasEditedUtauCurve(note) && note.pitchControlPoints.size() >= 2
        && note.pitchControlPoints.front().timeSeconds < -1.e-9
        && note.ustSourceSection.isNotEmpty()
        && (note.ustBaseline.isEmpty() ? note.ustSourceSection.containsIgnoreCase("PBW=")
                                       : note.ustBaseline.contains("\"PBS\""));
}

// Everything about one note that decides how it is rendered.  Written by
// the cache key, and hashed by the waveform display to ask whether the note
// under a drawn waveform is still the note that produced it -- one list, so
// the two can never disagree about what counts as an edit.
void writeNoteRenderFields(juce::MemoryOutputStream& stream, const NoteData& note,
                           bool withAmplitudeEnvelope = true,double startOriginSeconds=0)
{
    // Optional semantic intent: legacy false writes NO new bytes, preserving
    // accepted project/cache keys exactly. True changes the playable domain.
    if(note.pitchSupportAuthored)stream.writeString("pitch-support-authored-v1");
    if(hasUstPitchLead(note))stream.writeString("ust-mode2-lead-v1");
    if(note.utauPitchAttackOffset){stream.writeString("utau-pitch-attack-v1");stream.writeFloat(*note.utauPitchAttackOffset);}
    if(note.nativeScoreMaterialAligned)stream.writeString("native-score-material-aligned-v1");
    if(note.nativeMaterialPitchVersion!=0)
    {stream.writeString("native-material-pitch-cache-version");stream.writeInt(note.nativeMaterialPitchVersion);}
    const auto label = note.label.toUTF8();
    stream.write(label.getAddress(), label.sizeInBytes());
    const auto flags = note.utauFlags.toUTF8();
    stream.write(flags.getAddress(), flags.sizeInBytes());
    stream.writeInt(note.utauConsonantVelocity);
    stream.writeBool(note.utauPreutteranceOverrideEnabled);
    stream.writeDouble(note.utauPreutteranceSeconds);
    stream.writeBool(note.utauOverlapOverrideEnabled);
    stream.writeDouble(note.utauOverlapSeconds);
    stream.writeDouble(note.utauStpSeconds);
    stream.writeDouble(note.utauModulationPercent);
    // A note's own oto decides what it sounds, so it is part of what counts as
    // an edit -- for the render cache and for the waveform drawn under it.
    stream.writeBool(note.utauOto.enabled);
    stream.writeDouble(note.utauOto.offsetMs);
    stream.writeDouble(note.utauOto.consonantMs);
    stream.writeDouble(note.utauOto.cutoffMs);
    stream.writeDouble(note.utauOto.preutteranceMs);
    stream.writeDouble(note.utauOto.overlapMs);
    stream.writeDouble(note.utauOto.onsetMs);
    stream.writeDouble(note.utauOto.glideMs);
    stream.writeDouble(note.utauOto.nucleusMs);
    stream.writeBool(note.utauOto.hasRegions);
    stream.writeString(note.utauOto.classes);
    stream.writeBool(note.vibratoEnabled);
    stream.writeDouble(note.vibratoLengthPercent);
    stream.writeDouble(note.vibratoCycleMs);
    stream.writeDouble(note.vibratoDepthCents);
    stream.writeDouble(note.vibratoFadeInPercent);
    stream.writeDouble(note.vibratoFadeOutPercent);
    stream.writeDouble(note.vibratoPhasePercent);
    stream.writeDouble(note.vibratoOffsetPercent);
    stream.writeDouble(note.vibratoEndPercent);
    stream.writeDouble(note.vibratoReferenceDurationSeconds);
    stream.writeDouble(note.vibratoTimeOffsetSeconds);
    if(note.joinedVibratoClock)stream.writeString("joined-vibrato-clock-v1");
    stream.writeBool(note.utauFlagSplit);
    stream.writeBool(note.utauFlagCurveEnabled);
    for (const auto& curve : note.utauFlagCurves)
    {
        if (curve.flag.startsWith("DS:AUTO:")) continue;
        stream.writeString(curve.flag);
        for (const auto& point : curve.points)
        {
            stream.writeDouble(point.timeSeconds);
            stream.writeDouble(point.value);
            stream.writeInt(static_cast<int>(point.shape));
            for (const auto handle : { point.bezierX1, point.bezierY1,
                                       point.bezierX2, point.bezierY2 })
                stream.writeFloat(handle);
        }
    }
    stream.writeBool(note.utauSplice);
    stream.writeBool(note.utauAutoPitchTransition);
    stream.writeBool(note.nativeIndependentPitch);
    stream.writeBool(note.nativeUnpitched);
    stream.writeBool(note.nativePitchHandlesPlaced);
    if (note.pitchUserAuthored) stream.writeString("user-authored-pitch-v1"); // old keys unchanged
    for (const auto& text : { note.utauRegionFlags1, note.utauRegionFlags2,
                              note.utauRegionFlags3, note.utauRegionFlags4 })
    {
        const auto raw = text.toUTF8();
        stream.write(raw.getAddress(), raw.sizeInBytes());
    }
    stream.writeBool(note.utauJieSplitSet);
    if(!note.cvvcBoundaries.empty()){stream.writeString("cvvc-boundaries-v1");
        stream.writeString(juce::JSON::toString(backend::cvvcBoundariesToVar(note.cvvcBoundaries),true,17));}
    stream.writeDouble(note.utauJieSplit1);
    stream.writeDouble(note.utauJieSplit2);
    stream.writeDouble(note.utauJieSplit3);
    stream.writeDouble(startOriginSeconds==0?note.startSeconds:note.startSeconds+startOriginSeconds);
    stream.writeDouble(note.durationSeconds);
    stream.writeFloat(note.midiNote);
    if (const auto& repair=note.sourceF0)
    {
        stream.writeString("native-source-f0-v1");
        stream.writeInt(int(repair->mode)); stream.writeInt(int(repair->points.size()));
        for (const auto& k:repair->points) {stream.writeDouble(k.x); stream.writeFloat(k.midi);}
    }
    stream.writeFloat(note.sourceMidiCenter);
    stream.writeBool(note.sourcePitchMeasured);
    stream.writeString(note.diffSingerTiming);
    stream.writeString(note.diffSingerPronunciation);
    stream.writeDouble(note.consonantSeconds);
    stream.writeFloat(note.attackSpeed);
    stream.writeByte(static_cast<char>(note.robustPitchCurve ? 1 : 0));
    stream.writeByte(static_cast<char>(note.connectedToPrevious ? 1 : 0));
    stream.writeByte(static_cast<char>(note.connectedToNext ? 1 : 0));
    stream.writeFloat(note.modulation);
    stream.writeFloat(note.drift);
    if (note.bodyResidualScale != 1.f && NoteData::validBodyResidualScale(note.bodyResidualScale))
    {
        stream.writeString("automatic-body-residual-scale-v1");
        stream.writeFloat(note.bodyResidualScale);
    }
    stream.writeFloat(note.tension);
    stream.writeFloat(note.breath);
    stream.writeFloat(note.formantSemitones);
    if(!note.wcsTone.lanes.empty()){stream.writeString("WCS-tone-v1");stream.writeString(note.wcsTone.encode());}
    if(note.wcsKernel){stream.writeString("WCS-kernel-v1");stream.writeString(pitchAlgorithmName(*note.wcsKernel));}
    stream.writeFloat(note.gain);
    if (note.isAmplitudeMuted()) stream.writeString("intentional-native-mute-v1");
    if(note.nativeLocalEnvelope)stream.writeString("disconnected-native-envelope-v1");
    if(note.spliceFadeIn>0.||note.spliceFadeOut>0.){stream.writeString("sample-fade-v1");stream.writeDouble(note.spliceFadeIn);stream.writeDouble(note.spliceFadeOut);}
    if (withAmplitudeEnvelope)
    {
        stream.writeFloat(note.amplitudeEnvelopeBasePercent);
        stream.writeString(juce::JSON::toString(backend::nativeEnvelopeToVar(note.nativeEnvelope),true,17));
        stream.writeInt(note.utauTailFadeMode);
        stream.writeString(backend::mixedEnvelopeText(note.utauTailFade));
        stream.writeString(backend::mixedEnvelopeText(note.utauTailFade.head));
        if(note.utauTailFadeMode!=0)stream.writeString("oto-single-tail-v2");
        stream.writeDouble(note.utauTailFade.startFraction);
        stream.writeDouble(note.utauTailFade.endFraction);
        stream.writeDouble(note.utauTailFade.startGain);
        stream.writeDouble(note.utauTailFade.endGain);
        stream.writeDouble(note.utauTailFade.curvePower);
        stream.writeInt(note.utauTailFade.head.mode);
        stream.writeDouble(note.utauTailFade.head.startFraction);
        stream.writeDouble(note.utauTailFade.head.endFraction);
        stream.writeDouble(note.utauTailFade.head.startGain);
        stream.writeDouble(note.utauTailFade.head.endGain);
        stream.writeDouble(note.utauTailFade.head.curvePower);
        stream.writeBool(note.utauTailFade.head.customCurve);
        stream.writeDouble(note.utauTailFade.head.control1Time);
        stream.writeDouble(note.utauTailFade.head.control1Progress);
        stream.writeDouble(note.utauTailFade.head.control2Time);
        stream.writeDouble(note.utauTailFade.head.control2Progress);
    stream.writeBool(note.utauTailFade.customCurve);
    stream.writeDouble(note.utauTailFade.control1Time);
    stream.writeDouble(note.utauTailFade.control1Progress);
    stream.writeDouble(note.utauTailFade.control2Time);
    stream.writeDouble(note.utauTailFade.control2Progress);
        stream.writeInt64(static_cast<juce::int64>(note.amplitudeEnvelope.size()));
        for (const auto& point : note.amplitudeEnvelope)
        {
            stream.writeDouble(point.timeSeconds);
            stream.writeFloat(point.gainDb);
            stream.writeBool(point.linearToNext);
            stream.writeBool(point.nativeSeamAnchor);
            stream.writeByte(static_cast<char>(point.autoFade));
        }
    }
    for (const auto& [part, curves] : note.cvvcEnvelopes)
        for (const auto& [key, points] : curves)
        {
            if (key.isEmpty() && !withAmplitudeEnvelope) continue;
            stream.writeString("cvvc-envelope-v1"); stream.writeInt(part); stream.writeString(key);
            stream.writeInt(static_cast<int>(points.size()));
            for (const auto& point : points)
            {
                stream.writeDouble(point.position); stream.writeFloat(point.value); stream.writeBool(point.linear);
                stream.writeByte(static_cast<char>(point.autoFade));
                stream.writeBool(point.bezier.has_value());
                if(point.bezier){stream.writeDouble(point.bezier->control1Time);stream.writeDouble(point.bezier->control1Progress);
                    stream.writeDouble(point.bezier->control2Time);stream.writeDouble(point.bezier->control2Progress);}
            }
        }
    for (const auto& point : note.contour)
    {
        stream.writeDouble(point.timeSeconds);
        stream.writeFloat(point.relativeCents);
        stream.writeFloat(point.withoutVibratoCents);
        stream.writeByte(static_cast<char>(point.voiced ? 1 : 0));
        stream.writeFloat(point.manualTargetCents);
        stream.writeByte(static_cast<char>(point.hasManualTarget ? 1 : 0));
    }
    if (!note.diffSingerPitchOffset.empty())
    {
        stream.writeString("DS pitch offset");
        stream.writeInt64(static_cast<juce::int64>(note.diffSingerPitchOffset.size()));
        for (const auto& point : note.diffSingerPitchOffset)
        { stream.writeDouble(point.timeSeconds);stream.writeFloat(point.targetMidi); }
    }
    stream.writeInt64(static_cast<juce::int64>(note.pitchControlPoints.size()));
    for (const auto& point : note.pitchControlPoints)
    {
        stream.writeDouble(point.timeSeconds);
        stream.writeFloat(point.targetMidi);
        stream.writeInt(static_cast<int>(point.shape));
        stream.writeFloat(point.bezierX1);
        stream.writeFloat(point.bezierY1);
        stream.writeFloat(point.bezierX2);
        stream.writeFloat(point.bezierY2);
        if (point.highPrecisionBezier) stream.writeString("cropped-bezier-double-v1");
    }
    // Fields that change what is SUNG but were absent from this key. Two notes
    // that differ in any of them do not render the same audio, so editing one of
    // them without a key change served the previous audio from the cache.
    //
    // Deliberately NOT here: note id and clipPartId (identity, addressed by the
    // owning clip), scoreBaseline (provenance), material* bookkeeping (the
    // recording it selects already enters through the resolved owner/source
    // facts above), cvvcPhonemeCache (a cache), nativeRole/nativeProvenance/
    // nativeConfidence/nativeSegments (analysis bookkeeping).
    stream.writeInt(2026112401);
    stream.writeInt(static_cast<int>(note.pronunciationKind));
    stream.writeBool(note.simplifiedConsonant);
    stream.writeBool(note.vowelSplitsExplicit);
    stream.writeBool(note.nativeSourceTrendTranspose);
    stream.writeBool(note.materialTargetPitchLocked);
    stream.writeDouble(note.nativeSourceStartSeconds);
    stream.writeDouble(note.nativeSourceEndSeconds);
    stream.writeBool(note.melodyneConsonantCandidate);
    stream.writeString(note.melodyneVowelNoteId);
    stream.writeDouble(note.melodyneAttackSeconds);
    stream.writeString(note.consonantMergeId);
    // Presence only for the two optional structs: their members reach synthesis
    // through the resolved edges/transition, so a provider that fills them in
    // changes the plan without changing these notes' stored fields.
    stream.writeBool(note.nativePronunciationEdges.has_value());
    stream.writeBool(note.nativeTransition.has_value());
}

// The note as the cache key sees it, in one number.  Two notes with the same
// value render the same audio, which is what lets a drawn waveform be checked
// against the note still under it.
std::uint64_t noteRenderHash(const NoteData& note)
{
    return AudioEngine::utauNoteRenderHash(note);
}

std::uint64_t noteRenderHashImpl(const NoteData& note, bool withAmplitudeEnvelope = true)
{
    juce::MemoryOutputStream stream;
    writeNoteRenderFields(stream, note, withAmplitudeEnvelope);
    // FNV-1a: no dependency, and collisions here cost a waveform that is drawn
    // when it should not be, not audio that is wrong.
    std::uint64_t hash = 1469598103934665603ull;
    const auto* bytes = static_cast<const unsigned char*>(stream.getData());
    for (std::size_t index = 0; index < stream.getDataSize(); ++index)
    {
        hash ^= bytes[index];
        hash *= 1099511628211ull;
    }
    return hash;
}

std::string voicebankRenderStamp(const TrackData& track)
{
    juce::MemoryOutputStream stream;
    if (trackUsesVoicebankSynthesis(track) && track.voicebankDirectory.isDirectory())
    {
        juce::Array<juce::File> otoFiles;
        track.voicebankDirectory.findChildFiles(
            otoFiles, juce::File::findFiles, true, "*");
        otoFiles.removeIf([](const juce::File& file)
        {
            const auto name = file.getFileName();
            return !name.equalsIgnoreCase("oto.ini")
                && !name.equalsIgnoreCase("oto.jie.ini")
                && !name.equalsIgnoreCase("oto4.ini")
                && !name.equalsIgnoreCase("otomou.ini")
                && !name.equalsIgnoreCase("presamp.ini")
                && !name.equalsIgnoreCase("prefix.map")
                && !file.hasFileExtension("yaml;json;onnx;emb;txt;wav;flac;aif;aiff");
        });
        otoFiles.sort();
        for (const auto& file : otoFiles)
        {
            const auto relative = file.getRelativePathFrom(
                track.voicebankDirectory).toUTF8();
            stream.write(relative.getAddress(), relative.sizeInBytes());
            stream.writeInt64(file.getLastModificationTime().toMilliseconds());
            stream.writeInt64(file.getSize());
        }
    }
    return std::string(static_cast<const char*>(stream.getData()), stream.getDataSize());
}

// Bound to one immutable preparation snapshot, never retained by the engine,
// render workers, undo or a revision-indexed global cache. Cached values are the
// ORIGINAL canonical bytes, not lossy hashes or a second curve representation.
struct NativePreparationStats
{
    std::size_t expandedParents=0,pitchSerializations=0,pitchHits=0,groupSerializations=0,groupHits=0;
    std::size_t assemblyRequestBuilds=0,assemblyRequestHits=0;
    std::size_t pitchContextBytes=0;
};
struct NativePreparationContext
{
    const TrackData* track=nullptr;
    NativePreparationStats* stats=nullptr;
    bool pitchReady=false;
    std::map<juce::String,std::string> pitchContexts;
    // Absolute origin each pitch context above is normalised against (its
    // earliest note). Kept here so the clip's own key can write its distance from
    // its group's content without rescanning the track.
    std::map<juce::String,double> pitchGroupAnchors;
    // Fixed-size identity of each pitch context above, so a key that only has to
    // identify one never has to carry its megabytes again.
    std::map<juce::String,std::string> pitchContextDigests;
    // Every owner clip of this track grouped by source file, in track order. The
    // per-clip source session context needs all owners of this clip's own file,
    // and used to rescan the whole track and re-compare every File pair for
    // every clip -- quadratic on a one-file-per-track project.
    bool sourceSessionReady=false;
    std::vector<std::vector<ClipData>> sourceSessionOwners;
    std::map<juce::File,std::size_t> sourceSessionIndex;
    // Absolute-origin identity of each group above, computed once per group.
    bool sessionDigestsReady=false;
    std::vector<std::string> sourceSessionDigests;
    // Origin each of those identities is normalised against (its earliest owner).
    std::vector<double> sourceSessionAnchors;
    std::map<const NativeVirtualGroup*,std::string> waveformGroups;
    // Fixed-size identity of each group blob above, so a clip that owns a group
    // carries its digest instead of the whole serialisation.
    std::map<const NativeVirtualGroup*,std::string> waveformGroupDigests;
    std::optional<juce::MemoryBlock> modelStamp;
    explicit NativePreparationContext(const TrackData& source,NativePreparationStats* counts=nullptr):track(&source),stats(counts){}
};

using NativeAssemblyRequestCache=std::map<const ClipData*,backend::Mld5FileRenderRequest>;
const backend::Mld5FileRenderRequest& preparedAssemblyOwnerRequest(NativeAssemblyRequestCache& cache,
    const ClipData& owner,const TrackData& track,const juce::File& models,const backend::OrtExecutionConfig& inference,
    const SharedPitchLines& lines,const NativeSharedEnvelopes& envelopes,NativePreparationStats& stats)
{
    auto found=cache.find(&owner);
    if(found==cache.end())
    {
        found=cache.emplace(&owner,makeRenderRequest(owner,track,models,inference,false,false,&lines,&envelopes)).first;
        ++stats.assemblyRequestBuilds;
    }
    else ++stats.assemblyRequestHits;
    return found->second;
}

// A rendered waveform and the audio behind it are a pure function of the clip's
// own source window and of the notes over it. WHERE a clip sits on the timeline
// decides when it is heard, not what it sounds like -- so a pure horizontal move
// must reuse the audio that was already computed for it.
//
// The historic keys wrote ABSOLUTE seconds (clip.startSeconds, and note times
// after `note.startSeconds += part.startSeconds`), so dragging a clip sideways
// changed every identity and discarded the ready waveform: it vanished while the
// engine rendered the exact same samples again. Every absolute time that reaches
// a key below is now written relative to a per-group anchor (the earliest note
// the pitch group owns / the earliest owner of the source session), and the
// relative offsets are quantised to one microsecond before they are written:
// the same layout reached from two different absolute origins differs by a few
// ULP in binary64, which would otherwise survive into the bytes and defeat the
// whole point. 1 us is 1/21 of one sample at 48 kHz, so no audible edit can hide
// inside one step.
//
// The anchor itself is never written, so it cannot leak an absolute position,
// and each group keeps its identity string: two groups (or two tracks) with the
// same relative layout never collide.
// HACHI_WAVE_IDENTITY_TRANSLATION=0 restores the absolute-time keys exactly.
bool translationInvariantWaveIdentity()
{
    static const bool enabled=juce::SystemStats::getEnvironmentVariable(
        "HACHI_WAVE_IDENTITY_TRANSLATION",{}).trim()!="0";
    return enabled;
}

// `time` in the key's own frame: unchanged on the historic path, otherwise the
// quantised distance from the group anchor.
double identityRelativeSeconds(double time,double anchor)
{
    if(!translationInvariantWaveIdentity())return time;
    return std::round((time-anchor)*1000000.0)/1000000.0;
}

// Serialise one pitch group's notes (absolute `startSeconds`, target-time order)
// as the identity bytes of that group. Shared by the byte path, the digest path
// and the preparation table so the three can never disagree about what counts as
// an edit inside the group.
void writeNativePitchGroupNotes(juce::MemoryOutputStream& encoded,const juce::String& group,
    std::vector<NoteData>& notes)
{
    std::stable_sort(notes.begin(),notes.end(),[](const auto& a,const auto& b)
    {return a.startSeconds==b.startSeconds?a.id<b.id:a.startSeconds<b.startSeconds;});
    encoded.writeString("native-shared-pitch-envelope-131");
    if(translationInvariantWaveIdentity())
    {
        const auto anchor=notes.empty()?0.0:notes.front().startSeconds;
        // The group's own id: the unit the anchor is defined by, so two groups
        // with the same relative layout stay distinguishable.
        encoded.writeString(group);
        encoded.writeInt64(static_cast<juce::int64>(notes.size()));
        for(auto note:notes)
        {
            note.startSeconds=identityRelativeSeconds(note.startSeconds,anchor);
            writeNoteRenderFields(encoded,note);
        }
        return;
    }
    encoded.writeInt64(static_cast<juce::int64>(notes.size()));
    for(const auto& note:notes)writeNoteRenderFields(encoded,note);
}

// Build every pitch group's serialisation for this preparation snapshot once.
// Both the byte path and the identity path read the same table.
void ensureNativePitchContexts(const TrackData& track,NativePreparationContext& preparation)
{
    if(preparation.pitchReady)return;
    std::map<juce::String,std::vector<NoteData>> grouped;
    const auto collect=[&](const ClipData& parent,const ClipData& part)
    {
        const auto group=part.nativePitchGroupId.isNotEmpty()?part.nativePitchGroupId
            :parent.nativeAudioLinked?parent.id:part.id;
        auto& notes=grouped[group];
        for(auto note:part.notes){note.startSeconds+=part.startSeconds;notes.push_back(std::move(note));}
    };
    for(const auto& parent:track.clips)
        if(parent.parts.empty())collect(parent,parent);
        else
        {
            if(preparation.stats)++preparation.stats->expandedParents;
            for(const auto& part:expandedClipParts(parent))collect(parent,part);
        }
    for(auto& entry:grouped)
    {
        auto& notes=entry.second;
        std::stable_sort(notes.begin(),notes.end(),[](const auto& a,const auto& b)
        {return a.startSeconds==b.startSeconds?a.id<b.id:a.startSeconds<b.startSeconds;});
        if(!notes.empty())preparation.pitchGroupAnchors[entry.first]=notes.front().startSeconds;
        juce::MemoryOutputStream encoded;
        writeNativePitchGroupNotes(encoded,entry.first,notes);
        preparation.pitchContexts.emplace(entry.first,std::string(static_cast<const char*>(encoded.getData()),encoded.getDataSize()));
        if(preparation.stats){++preparation.stats->pitchSerializations;preparation.stats->pitchContextBytes+=encoded.getDataSize();}
    }
    preparation.pitchReady=true;
}

void writeNativePitchContext(juce::MemoryOutputStream& stream, const ClipData& clip, const TrackData& track,
                             NativePreparationContext* preparation=nullptr)
{
    if(preparation&&preparation->track==&track&&trackShowsAllNativeRegions(track))
    {
        ensureNativePitchContexts(track,*preparation);
        const auto group=clip.nativePitchGroupId.isNotEmpty()?clip.nativePitchGroupId:clip.id;
        const auto found=preparation->pitchContexts.find(group);
        if(found!=preparation->pitchContexts.end())stream.write(found->second.data(),found->second.size());
        else
        {
            stream.writeString("native-shared-pitch-envelope-131");
            if(translationInvariantWaveIdentity())stream.writeString(group);
            stream.writeInt64(0);
        }
        if(preparation->stats)++preparation->stats->pitchHits;
        return;
    }
    if (!trackShowsAllNativeRegions(track)) return;
    const auto group = clip.nativePitchGroupId.isNotEmpty() ? clip.nativePitchGroupId : clip.id;
    std::vector<NoteData> notes;
    for (const auto& parent : track.clips)
        for (const auto& part : expandedClipParts(parent))
        {
            const auto otherGroup = part.nativePitchGroupId.isNotEmpty() ? part.nativePitchGroupId
                : parent.nativeAudioLinked ? parent.id : part.id;
            if (otherGroup != group) continue;
            for (auto note : part.notes)
            {
                note.startSeconds += part.startSeconds;
                notes.push_back(std::move(note));
            }
        }
    writeNativePitchGroupNotes(stream, group, notes);
}

// Serialised pitch context of ONE pitch group, exactly as the byte paths above
// write it: every note the group owns in target time then id order.
std::string nativePitchGroupMaterial(const juce::String& group,const TrackData& track)
{
    std::vector<NoteData> notes;
    for (const auto& parent : track.clips)
        for (const auto& part : expandedClipParts(parent))
        {
            const auto otherGroup = part.nativePitchGroupId.isNotEmpty() ? part.nativePitchGroupId
                : parent.nativeAudioLinked ? parent.id : part.id;
            if (otherGroup != group) continue;
            for (auto note : part.notes)
            {
                note.startSeconds += part.startSeconds;
                notes.push_back(std::move(note));
            }
        }
    juce::MemoryOutputStream encoded;
    writeNativePitchGroupNotes(encoded, group, notes);
    return std::string(static_cast<const char*>(encoded.getData()), encoded.getDataSize());
}

std::string emptyNativePitchMaterial(const juce::String& group)
{
    juce::MemoryOutputStream encoded;
    encoded.writeString("native-shared-pitch-envelope-131");
    if(translationInvariantWaveIdentity())encoded.writeString(group);
    encoded.writeInt64(0);
    return std::string(static_cast<const char*>(encoded.getData()), encoded.getDataSize());
}

// A native pitch group's serialisation covers the whole group, so one clip of a
// 1000-note song rewrites megabytes for a key that only has to IDENTIFY that
// context. Carry its SHA-256 instead: same identity, constant size, and the
// digest is computed once per group instead of once per clip.
// HACHI_PREP_KEY_DIGEST=0 keeps the historical byte-embedded key.
bool prepDigestPitchContext()
{
    static const bool enabled=juce::SystemStats::getEnvironmentVariable(
        "HACHI_PREP_KEY_DIGEST",{}).trim()!="0";
    return enabled;
}

std::string nativePitchContextIdentity(const ClipData& clip,const TrackData& track,
    NativePreparationContext* preparation)
{
    const auto digestOf=[](const std::string& bytes)
    {return juce::SHA256(bytes.data(),bytes.size()).toHexString().toStdString();};
    if(!trackShowsAllNativeRegions(track))return digestOf({});
    const auto group=clip.nativePitchGroupId.isNotEmpty()?clip.nativePitchGroupId:clip.id;
    if(preparation!=nullptr&&preparation->track==&track)
    {
        ensureNativePitchContexts(track,*preparation);
        auto& digests=preparation->pitchContextDigests;
        if(const auto cached=digests.find(group);cached!=digests.end())return cached->second;
        const auto found=preparation->pitchContexts.find(group);
        const auto digest=digestOf(found!=preparation->pitchContexts.end()?found->second
            :emptyNativePitchMaterial(group));
        digests.emplace(group,digest);
        if(preparation->stats)++preparation->stats->pitchHits;
        return digest;
    }
    return digestOf(nativePitchGroupMaterial(group,track));
}

// The absolute origin the clip's pitch group is normalised against: the earliest
// note that group owns -- exactly the anchor writeNativePitchGroupNotes uses. A
// group that owns no note (nothing is written for it) falls back to the clip's
// own origin, so its keys are position-independent too.
double nativePitchGroupAnchor(const ClipData& clip,const TrackData& track,
    NativePreparationContext* preparation)
{
    if(!translationInvariantWaveIdentity())return 0.0;
    const auto group=clip.nativePitchGroupId.isNotEmpty()?clip.nativePitchGroupId:clip.id;
    if(preparation!=nullptr&&preparation->track==&track)
    {
        ensureNativePitchContexts(track,*preparation);
        if(const auto found=preparation->pitchGroupAnchors.find(group);found!=preparation->pitchGroupAnchors.end())
            return found->second;
        return clip.startSeconds;
    }
    double anchor=0.0;bool found=false;
    for(const auto& parent:track.clips)
        for(const auto& part:expandedClipParts(parent))
        {
            const auto otherGroup=part.nativePitchGroupId.isNotEmpty()?part.nativePitchGroupId
                :parent.nativeAudioLinked?parent.id:part.id;
            if(otherGroup!=group)continue;
            for(const auto& note:part.notes)
            {
                const auto start=part.startSeconds+note.startSeconds;
                if(!found||start<anchor){anchor=start;found=true;}
            }
        }
    return found?anchor:clip.startSeconds;
}

backend::RequestedVoicebankFamily requestedVoicebankFamily(const TrackData& track)
{
    if (!trackUsesVoicebankSynthesis(track)) return backend::RequestedVoicebankFamily::legacyAuto;
    return trackIsDiffSinger(track) ? backend::RequestedVoicebankFamily::diffSinger
        : backend::RequestedVoicebankFamily::utau;
}

// HACHI_PREP_SESSION_INDEX=0 restores the per-clip rescan of the whole track.
bool prepIndexSessionOwners()
{
    static const bool enabled=juce::SystemStats::getEnvironmentVariable(
        "HACHI_PREP_SESSION_INDEX",{}).trim()!="0";
    return enabled;
}

// The source-session context below is the ONE part of the per-clip key material
// that is still quadratic: it lists EVERY owner of this clip's source file, so a
// one-file track rewrites the complete owner list (~240 KB) once per clip, twice
// (render key + waveform hash). Only one field of it depends on the clip being
// keyed -- the owner origins are stored relative to clip.startSeconds -- so the
// owner list can be identified by a digest of its absolute origins plus the clip
// origin. "origin" is a bijection: owner_i.start = relative_i + clip.start, so
// (digest of absolutes, clip.start) identifies exactly the bytes the historic
// form wrote, for the same reason HACHI_PREP_KEY_DIGEST applies to the pitch
// context. HACHI_PREP_SESSION_DIGEST=0 restores the per-clip owner byte dump.
bool prepDigestSessionOwners()
{
    static const bool enabled=juce::SystemStats::getEnvironmentVariable(
        "HACHI_PREP_SESSION_DIGEST",{}).trim()!="0";
    return enabled;
}

// The virtual-pitch key suffix used to test every resolved curve against every
// note id of every clip. The curve set is a per-track constant, so its
// note-id -> curve map is built once and only narrows candidates; the historic
// predicate and curve order still decide the bytes.
// HACHI_PREP_VIRTUAL_SUFFIX_INDEX=0 restores the per-clip full scan.
bool prepIndexVirtualPitchSuffix()
{
    static const bool enabled=juce::SystemStats::getEnvironmentVariable(
        "HACHI_PREP_VIRTUAL_SUFFIX_INDEX",{}).trim()!="0";
    return enabled;
}

// NOT done, measured: caching the per-clip filesystem stamps of the per-track
// preparation key. The whole stamp block is 3 ms of a 2.45 s repeat preparation,
// so it stays as it is instead of adding a switch for no gain.

void ensureSourceSessionOwners(const TrackData& track,NativePreparationContext& preparation)
{
    if(preparation.sourceSessionReady)return;
    for(const auto& parent:track.clips)
        for(auto& owner:expandedClipParts(parent))
        {
            const auto [it,fresh]=preparation.sourceSessionIndex.try_emplace(owner.sourceFile,preparation.sourceSessionOwners.size());
            if(fresh)preparation.sourceSessionOwners.emplace_back();
            preparation.sourceSessionOwners[it->second].push_back(std::move(owner));
        }
    preparation.sourceSessionReady=true;
}

// One source-session owner. `startSeconds` is written exactly as passed: the
// historic per-clip form passes the clip-relative origin, the per-group identity
// below passes the owner's own absolute origin. Every field, and every write
// order, is shared so the two forms cannot drift apart.
void writeMld5SessionOwner(juce::MemoryOutputStream& stream,const ClipData& owner,double startSeconds)
{
    stream.writeString(owner.id);stream.writeString(owner.materialSourceUsageGroupId);stream.writeBool(owner.muted);
    stream.writeDouble(startSeconds);stream.writeDouble(owner.durationSeconds);stream.writeDouble(owner.sourceOffsetSeconds);stream.writeDouble(owner.sourceDurationSeconds);
    stream.writeDouble(owner.fadeInSeconds);stream.writeDouble(owner.fadeOutSeconds);stream.writeDouble(owner.crossfadeInSeconds);stream.writeDouble(owner.crossfadeOutSeconds);
    for(const auto& p:owner.sourceTimeMap){stream.writeDouble(p.targetSeconds);stream.writeDouble(p.sourceSeconds);}
    for(const auto& note:owner.notes)writeNoteRenderFields(stream,note);
}
void writeMld5SessionOwnersDigestHeader(juce::MemoryOutputStream& stream)
{
    stream.writeString(translationInvariantWaveIdentity()
        ?"mld5-source-session-owners-relative-v1":"mld5-source-session-owners-absolute-v1");
}
// The origin a source session is normalised against: its earliest owner. Never
// written, so it cannot carry an absolute position into a key.
double mld5SessionOwnersAnchor(const std::vector<ClipData>& owners)
{
    double anchor=0.0;bool found=false;
    for(const auto& owner:owners)
        if(!found||owner.startSeconds<anchor){anchor=owner.startSeconds;found=true;}
    return anchor;
}
std::string mld5SessionOwnersDigestOf(const std::vector<ClipData>& owners)
{
    juce::MemoryOutputStream stream;
    writeMld5SessionOwnersDigestHeader(stream);
    // Identifies the RELATIVE layout of the session in the default mode, so a
    // pure translation of the whole session keeps it and moving one owner of it
    // relative to the others changes it. HACHI_WAVE_IDENTITY_TRANSLATION=0 writes
    // the absolute origins exactly as the historic form did.
    const auto anchor=mld5SessionOwnersAnchor(owners);
    for(const auto& owner:owners)
        writeMld5SessionOwner(stream,owner,identityRelativeSeconds(owner.startSeconds,anchor));
    return juce::SHA256(stream.getData(),stream.getDataSize()).toHexString().toStdString();
}
void ensureSourceSessionDigests(NativePreparationContext& preparation)
{
    if(preparation.sessionDigestsReady)return;
    preparation.sourceSessionDigests.clear();
    preparation.sourceSessionDigests.reserve(preparation.sourceSessionOwners.size());
    preparation.sourceSessionAnchors.clear();
    preparation.sourceSessionAnchors.reserve(preparation.sourceSessionOwners.size());
    for(const auto& group:preparation.sourceSessionOwners)
    {
        preparation.sourceSessionDigests.push_back(mld5SessionOwnersDigestOf(group));
        preparation.sourceSessionAnchors.push_back(mld5SessionOwnersAnchor(group));
    }
    preparation.sessionDigestsReady=true;
}
// The waveform identity of a clip that owns a virtual group carries that group's
// whole serialisation -- all selected physical owners, their author gain
// envelopes, every peer's render fields and the group's own curves. One real
// clip carried ~250 KB of it, and the waveform hash then walked those bytes again
// byte by byte. The blob is already cached once per group, so its digest is too;
// the clip keeps the same identity in 64 bytes.
// HACHI_PREP_WAVE_GROUP_DIGEST=0 restores the embedded blob.
bool prepDigestWaveformGroups()
{
    static const bool enabled=juce::SystemStats::getEnvironmentVariable(
        "HACHI_PREP_WAVE_GROUP_DIGEST",{}).trim()!="0";
    return enabled;
}
void writeWaveformGroupIdentity(juce::MemoryOutputStream& stream,NativePreparationContext& preparation,
    const NativeVirtualGroup* group,const std::string& blob)
{
    auto found=preparation.waveformGroupDigests.find(group);
    if(found==preparation.waveformGroupDigests.end())
        found=preparation.waveformGroupDigests.emplace(group,
            juce::SHA256(blob.data(),blob.size()).toHexString().toStdString()).first;
    stream.writeString("virtual-group-sha256-v1");
    stream.write(found->second.data(),found->second.size());
}
// Identity of the byte block the historic form wrote for this clip: the ordered
// owners of its own source file and the clip origin that every stored origin was
// made relative to. `anchorSeconds` reports the origin the owners were normalised
// against, so the caller can write the clip's own distance from it instead of an
// absolute position.
std::string mld5SessionOwnersIdentity(const ClipData& clip,const TrackData& track,
    NativePreparationContext* preparation,double* anchorSeconds)
{
    if(prepIndexSessionOwners()&&preparation!=nullptr&&preparation->track==&track)
    {
        ensureSourceSessionOwners(track,*preparation);
        ensureSourceSessionDigests(*preparation);
        if(const auto it=preparation->sourceSessionIndex.find(clip.sourceFile);it!=preparation->sourceSessionIndex.end())
        {
            if(anchorSeconds!=nullptr)*anchorSeconds=preparation->sourceSessionAnchors[it->second];
            return preparation->sourceSessionDigests[it->second];
        }
        static const std::string noOwners=mld5SessionOwnersDigestOf({});
        if(anchorSeconds!=nullptr)*anchorSeconds=0.0;
        return noOwners;
    }
    // No preparation (UI/diagnostic identity) or the historic lookup: walk the
    // same owners in the same order the byte form used, and hash them here.
    std::vector<ClipData> owners;
    for(const auto& parent:track.clips)for(const auto& owner:expandedClipParts(parent))
        if(owner.sourceFile==clip.sourceFile)owners.push_back(owner);
    if(anchorSeconds!=nullptr)*anchorSeconds=mld5SessionOwnersAnchor(owners);
    return mld5SessionOwnersDigestOf(owners);
}
bool usesMldSourceSession(const TrackData& track)
{
    if(track.pitchAlgorithm==PitchAlgorithm::mld5 || track.pitchAlgorithm==PitchAlgorithm::psola || trackIsSpeech(track))return true;
    if(track.pitchAlgorithm!=PitchAlgorithm::mld3&&track.pitchAlgorithm!=PitchAlgorithm::mld3Smooth)return false;
    static const bool enabled=juce::SystemStats::getEnvironmentVariable("HACHI_MLD3_CONTIGUOUS_SOURCE",{}).trim()!="0";
    return enabled&&(track.mergeContiguousSource||track.renderOrder==RenderOrder::stretchSpliceThenPitch);
}
void writeMld5SourceSessionContext(juce::MemoryOutputStream& stream,const ClipData& clip,const TrackData& track,
    NativePreparationContext* preparation=nullptr)
{
    if(!usesMldSourceSession(track))return;
    if(prepDigestSessionOwners())
    {
        double anchor=0.0;
        stream.writeString("mld5-source-session-context-digest-v1");
        stream.writeString(mld5SessionOwnersIdentity(clip,track,preparation,&anchor));
        // The historic form re-introduced the absolute clip origin here, which
        // made a pure move a new session. Write the clip's offset inside its own
        // session instead: unchanged by a translation, still different for a
        // clip placed differently among its owners.
        stream.writeDouble(identityRelativeSeconds(clip.startSeconds,anchor));
        return;
    }
    stream.writeString("mld5-source-session-context-v2");
    const auto writeOwner=[&](const ClipData& owner)
    {writeMld5SessionOwner(stream,owner,translationInvariantWaveIdentity()
        ?identityRelativeSeconds(owner.startSeconds,clip.startSeconds)
        :owner.startSeconds-clip.startSeconds);};
    // Same owners, same order, same bytes: only the lookup changed.
    if(prepIndexSessionOwners()&&preparation!=nullptr&&preparation->track==&track)
    {
        ensureSourceSessionOwners(track,*preparation);
        for(const auto& group:preparation->sourceSessionOwners)
            if(!group.empty()&&group.front().sourceFile==clip.sourceFile)
            {
                for(const auto& owner:group)writeOwner(owner);
                return;
            }
        return;
    }
    for(const auto& parent:track.clips)for(const auto& owner:expandedClipParts(parent))if(owner.sourceFile==clip.sourceFile)
        writeOwner(owner);
}

// HACHI_PREP_TRACE only: where one clip's key material spends its time. The
// marks are one static-branch each when the gate is off.
struct PrepKeyProfileBlock
{
    double pitch=0,session=0,connections=0,sourceStamp=0,modelStamp=0,notes=0,hash=0;
    double loopKey=0,loopSuffix=0,loopCompact=0;
    double wavePitch=0,waveSession=0,waveBase=0,waveGroups=0,waveHash=0;
    long long calls=0,waveCalls=0,suffixCalls=0,suffixBytes=0;unsigned long long bytes=0;
};
thread_local PrepKeyProfileBlock prepKeyProfile;
bool prepKeyProfileOn()
{
    static const bool on=juce::SystemStats::getEnvironmentVariable("HACHI_PREP_TRACE",{}).trim()=="1";
    return on;
}
inline double prepKeyMark()
{return prepKeyProfileOn()?juce::Time::getMillisecondCounterHiRes():0.0;}
inline void prepKeyAdd(double& slot,double from)
{if(prepKeyProfileOn())slot+=juce::Time::getMillisecondCounterHiRes()-from;}

// Standalone and virtual jobs are already separated by the session planner.
// Bind their actual frame controls rather than every use of the same WAV.
static void writeResolvedControls(juce::MemoryOutputStream& out,const backend::Mld5FileRenderRequest& r)
{
    for(const auto* v:{&r.sourceMidi,&r.targetMidi,&r.noteGain,&r.formantSemitones,&r.tension,&r.breath,
                       &r.robustPitchCurve,&r.mld5SourceMidiHint,&r.mld5TargetMidiIntent}){
        out.writeInt64(juce::int64(v->size()));if(!v->empty())out.write(v->data(),v->size()*sizeof(float));
    }
    if (!r.repairedSourceMidi.empty())
    {
        out.writeString("source-f0-mask-v1");
        out.write(r.repairedSourceMidi.data(),r.repairedSourceMidi.size()*sizeof(float));
    }
    out.writeDouble(r.sourceOffsetSeconds);out.writeDouble(r.sourceDurationSeconds);out.writeDouble(r.targetDurationSeconds);
    out.writeBool(r.preserveUneditedSource);out.writeBool(r.mld5UseNativeGrid);out.writeBool(r.mld5SpliceBeforePitch);
    out.writeFloat(r.neuralGuardStartSeconds);out.writeFloat(r.neuralGuardEndSeconds);
    out.writeFloat(r.neighborEdgeF0Start);out.writeFloat(r.neighborEdgeF0End);
    out.writeInt64(juce::int64(r.timeMap.size()));for(auto& p:r.timeMap){out.writeDouble(p.targetSeconds);out.writeDouble(p.sourceSeconds);}
}

std::string renderKey(const ClipData& clip, const TrackData& track,
                      const juce::File& hifiganModelDirectory,
                      const backend::OrtExecutionConfig& inference,
                      const juce::File& utauResamplerFile, const juce::var& dsOptions = {},
                      UtauOutputEngine defaultEngine = UtauOutputEngine::resampler,
                      const juce::File& wavtool = {}, const std::string* voicebankStamp = nullptr,
                      const std::vector<NativeConnection>* connections = nullptr,
                      NativePreparationContext* preparation = nullptr,bool resolved=false)
{
    juce::MemoryOutputStream stream;
    auto mark=prepKeyMark();
    if(resolved)stream.writeString("resolved-owner-272");
    else if(prepDigestPitchContext())
    {
        stream.writeString("native-pitch-context-sha256-v1");
        stream.writeString(nativePitchContextIdentity(clip,track,preparation));
    }
    else
        writeNativePitchContext(stream, clip, track, preparation);
    if(track.pitchAlgorithm==PitchAlgorithm::mld5)
    {stream.writeString(backend::Mld5Renderer::implementationIdFor(track.mld5UseNativeGrid));stream.writeString("mld5-virtual-processed-owner-mix-v1");}
    if (track.pitchAlgorithm == PitchAlgorithm::psola) stream.writeString(backend::PsolaRenderer::implementationId);
    if (trackIsSpeech(track)) stream.writeString(backend::speechRendererId);
    if(track.pitchAlgorithm==PitchAlgorithm::mld3||track.pitchAlgorithm==PitchAlgorithm::mld3Smooth)
        stream.writeString("mld3-melodic-periodic-v1");
    prepKeyAdd(prepKeyProfile.pitch,mark);
    mark=prepKeyMark();
    if(!resolved)writeMld5SourceSessionContext(stream,clip,track,preparation);
    prepKeyAdd(prepKeyProfile.session,mark);
    if (connections != nullptr && !connections->empty())
    {
        const auto digest = connectionPitchDigest(track, *connections, clip);
        // Empty graphs keep the historical cache bytes exactly unchanged.
        if (digest.isNotEmpty()) { stream.writeString("explicit-pitch-bridge-v1"); stream.writeString(digest); }
    }
    prepKeyAdd(prepKeyProfile.connections,mark);
    if (!trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track))
        stream.writeInt(2026100711); // Free-crop sample alignment and source-preservation semantics.
    if (trackIsDiffSinger(track)) stream.writeString(juce::JSON::toString(dsOptions));
    if(trackUsesVoicebankSynthesis(track)&&!trackIsDiffSinger(track))stream.writeBool(track.utauPianoPreview);
    if (trackUsesVoicebankSynthesis(track))
    {
        backend::UtauRenderRequest routing;
        routing.voicebankDirectory = track.voicebankDirectory;
        routing.requestedFamily = requestedVoicebankFamily(track);
        const auto family = backend::resolveRequestedVoicebankFamily(routing);
        // Matching historic routes (including native Hachi files) add no bytes.
        // Only an explicitly corrected route/blocked old fallback gets a new key.
        if (family.cacheDiscriminator.isNotEmpty()) stream.writeString(family.cacheDiscriminator);
    }
    // The render order reaches the per-clip render through matchNsfSourceLevel,
    // so two orders are two different buffers and must not share a cache entry.
    stream.writeInt(static_cast<int>(track.renderOrder));
    stream.writeBool(track.mergeContiguousSource);
    if (trackUsesVoicebankSynthesis(track))
    {
        // A selected note can read a curve edited on an unselected neighbour
        // or another clip. The clip cache must include those dependencies too.
        stream.writeInt(20260921);
        // Neighbour positions enter RELATIVE to this clip, exactly like the rest
        // of the identity: only the layout around the keyed clip decides what it
        // can read, so sliding the whole phrase must not re-render it.
        stream.writeDouble(identityRelativeSeconds(clip.startSeconds,clip.startSeconds));
        stream.writeInt64(static_cast<juce::int64>(track.clips.size()));
        for (const auto& neighbourClip : track.clips)
        {
            stream.writeDouble(identityRelativeSeconds(neighbourClip.startSeconds,clip.startSeconds));
            stream.writeInt64(static_cast<juce::int64>(neighbourClip.notes.size()));
            for (const auto& neighbour : neighbourClip.notes)
                writeNoteRenderFields(stream, neighbour);
        }
    }
    const auto path = clip.sourceFile.getFullPathName().toUTF8();
    stream.write(path.getAddress(), path.sizeInBytes());
    mark=prepKeyMark();
    stream.writeInt64(clip.sourceFile.getLastModificationTime().toMilliseconds());
    prepKeyAdd(prepKeyProfile.sourceStamp,mark);
    stream.writeDouble(clip.sourceOffsetSeconds);
    stream.writeDouble(clip.sourceDurationSeconds);
    stream.writeDouble(clip.durationSeconds);
    stream.writeInt64(static_cast<juce::int64>(clip.sourceTimeMap.size()));
    for (const auto& point : clip.sourceTimeMap)
    {
        stream.writeDouble(point.targetSeconds);
        stream.writeDouble(point.sourceSeconds);
    }
    stream.writeInt(static_cast<int>(track.pitchAlgorithm));
    if (!trackUsesVoicebankSynthesis(track) && track.referencePitchHz != 440.0) { stream.writeString("native-reference-pitch-v1"); stream.writeDouble(track.referencePitchHz); }
    stream.writeInt(static_cast<int>(track.stretchAlgorithm));
    stream.writeBool(track.normalizeVolume);
    stream.writeBool(track.nsfSmoothPitchTransitions);
    stream.writeBool(track.nsfNoiseProtection);
    stream.writeBool(track.nsfHnsepEnabled);
    stream.writeBool(track.nativeNsfAudio);
    stream.writeInt(static_cast<int>(track.utauMode));
    if(track.scorePitchSource!=ScorePitchSource::automatic)
        stream.writeString(track.scorePitchSource==ScorePitchSource::utau?"score-utau-v1":"score-ds-v1");
    stream.writeBool(track.chineseCvvc);
    stream.writeBool(track.cvvcCurveCrossfade);
    if(track.chineseCvvc)stream.writeString("cvvc-single-edge-envelope-v2");
    if (track.chineseCvvc && track.utauMode == UtauMode::classic)
        stream.writeString("zh-cvvc-signed-velocity-timing-v4");
    stream.writeInt(static_cast<int>(effectiveUtauOutputEngine(track, defaultEngine)));
    if (effectiveUtauOutputEngine(track, defaultEngine) == UtauOutputEngine::pcNsfHifigan)
        stream.writeString("hifisampler-held-crossfade-v2");
    const auto selectedResampler = effectiveUtauResampler(track, utauResamplerFile);
    const auto selectedWavtool = effectiveUtauWavtool(track, wavtool);
    stream.writeString(selectedWavtool.getFullPathName());
    stream.writeInt64(selectedWavtool.getLastModificationTime().toMilliseconds());
    stream.writeInt64(selectedWavtool.getSize());
    stream.writeInt(track.utauConsonantVelocity);
    const auto globalFlags = track.utauGlobalFlags.toUTF8();
    stream.write(globalFlags.getAddress(), globalFlags.sizeInBytes());
    const auto voicebankPath = track.voicebankDirectory.getFullPathName().toUTF8();
    stream.write(voicebankPath.getAddress(), voicebankPath.sizeInBytes());
    stream.writeInt64(track.voicebankDirectory.getLastModificationTime().toMilliseconds());
    stream.writeString(track.diffSingerLanguage);
    stream.writeString(track.diffSingerSpeaker);
    stream.writeString(track.diffSingerDictionary);
    const auto bankStamp = voicebankStamp != nullptr ? *voicebankStamp : voicebankRenderStamp(track);
    stream.write(bankStamp.data(), bankStamp.size());
    mark=prepKeyMark();
    // Settings and model paths are constant within this track preparation.
    // Capture the exact stamp block once. Never reuse it across generations.
    if(preparation&&preparation->track==&track&&preparation->modelStamp)
        stream.write(preparation->modelStamp->getData(),preparation->modelStamp->getSize());
    else
    {
    const auto stampBegin=stream.getDataSize();
    const auto resamplerPath = selectedResampler.getFullPathName().toUTF8();
    stream.write(resamplerPath.getAddress(), resamplerPath.sizeInBytes());
    stream.writeInt64(selectedResampler.getLastModificationTime().toMilliseconds());
    stream.writeInt64(selectedResampler.getSize());
    const auto modelPath = hifiganModelDirectory.getFullPathName().toUTF8();
    stream.write(modelPath.getAddress(), modelPath.sizeInBytes());
    auto modelDirectory = hifiganModelDirectory.existsAsFile()
        ? hifiganModelDirectory.getParentDirectory() : hifiganModelDirectory;
    if (!modelDirectory.getChildFile("pc_nsf_hifigan.onnx").existsAsFile()) {
        const auto env = juce::SystemStats::getEnvironmentVariable("HACHISHIFTER_NSF_HIFIGAN_MODEL_DIR", {});
        if (env.isNotEmpty()) modelDirectory = juce::File(env);
        else if (hifiganModelDirectory == juce::File{}) modelDirectory = juce::File::getSpecialLocation(
            juce::File::currentExecutableFile).getParentDirectory().getChildFile("models/nsf_hifigan");
    }
    const auto model = modelDirectory.getChildFile("pc_nsf_hifigan.onnx");
    const auto config = modelDirectory.getChildFile("config.json");
    stream.writeInt64(model.getLastModificationTime().toMilliseconds());
    stream.writeInt64(model.getSize());
    stream.writeInt64(config.getLastModificationTime().toMilliseconds());
    stream.writeInt64(config.getSize());
    for (const auto* relative : { "hifisampler.json", "hnsep/model.onnx", "hnsep/config.json" }) {
        const auto file = modelDirectory.getChildFile(relative);
        stream.writeInt64(file.getLastModificationTime().toMilliseconds());
        stream.writeInt64(file.getSize());
    }
    stream.writeInt(static_cast<int>(inference.requested));
    stream.writeInt(inference.deviceIndex);
    stream.writeInt(inference.intraOpThreads);
    if(isWcsPitch(track.pitchAlgorithm)){
        stream.writeString(backend::wcs_neural::identity(hifiganModelDirectory,false));
        stream.writeString(backend::wcs_neural::identity(hifiganModelDirectory,true));}
    if(preparation&&preparation->track==&track)
        preparation->modelStamp.emplace(static_cast<const char*>(stream.getData())+stampBegin,stream.getDataSize()-stampBegin);
    }
    prepKeyAdd(prepKeyProfile.modelStamp,mark);
    mark=prepKeyMark();
    for (const auto& note : clip.notes)
        writeNoteRenderFields(stream, note);
    prepKeyAdd(prepKeyProfile.notes,mark);
    if(prepKeyProfileOn())
    {
        ++prepKeyProfile.calls;
        prepKeyProfile.bytes+=stream.getDataSize();
    }
    return std::string(static_cast<const char*>(stream.getData()), stream.getDataSize());
}

// One cache entry per phrase: the clips it is made of, in order, plus the
// order itself so the two never collide.
std::string mergedRenderKey(const std::vector<const ClipData*>& group, const TrackData& track,
                            const juce::File& hifiganModelDirectory,
                            const backend::OrtExecutionConfig& inference,
                            const std::vector<NativeConnection>* connections = nullptr,
                            NativePreparationContext* preparation = nullptr)
{
    std::string key = "merged|" + std::to_string(static_cast<int>(track.renderOrder)) + "|";
    for (const auto* clip : group)
        key += renderKey(*clip, track, hifiganModelDirectory, inference, {}, {},
            UtauOutputEngine::resampler, {}, nullptr, connections, preparation) + ";";
    if(usesMldSourceSession(track))
    {
        juce::MemoryOutputStream timeline;timeline.writeString("mld5-continuous-source-union-v2");
        for(const auto* clip:group){timeline.writeDouble(clip->startSeconds-group.front()->startSeconds);timeline.writeDouble(clip->durationSeconds);timeline.writeString(clip->materialSourceUsageGroupId);}
        key+="timeline="+juce::SHA256(timeline.getData(),timeline.getDataSize()).toHexString().toStdString();
    }
    return key;
}

// Identity of one render-cache entry.
// The serialised key material is an opaque token: it is only ever inserted into
// the key set, hashed for the render cache and compared byte by byte. On a large
// native-material project one clip's material reaches megabytes (a full native
// pitch context plus every member's own request), so holding it verbatim made the
// engine copy, hash and compare gigabytes per preparation. Its SHA-256 carries
// exactly the same identity in 71 bytes, so every one of those steps becomes
// constant size. "merged|" stays in front because the phrase bookkeeping counts
// keys by that prefix.
// HACHI_PREP_KEY_DIGEST=0 restores the raw key strings.
std::string compactRenderKey(std::string material)
{
    static const bool digest = juce::SystemStats::getEnvironmentVariable(
        "HACHI_PREP_KEY_DIGEST", {}).trim() != "0";
    if (!digest) return material;
    const auto mark=prepKeyMark();
    const bool phrase = material.rfind("merged|", 0) == 0;
    std::string key = phrase ? std::string("merged|") : std::string();
    key += "rk1:" + juce::SHA256(material.data(), material.size()).toHexString().toStdString();
    prepKeyAdd(prepKeyProfile.hash,mark);
    return key;
}

// One musical planner shared by UI/native projections and host packets. The
// optional switches retain explicit bench probes, never saved rendering modes.
std::vector<AudioEngine::ProjectedNotePitch> projectTrackPitchImpl(const TrackData& track,
    const std::vector<NativeConnection>& connections,bool ownHostPitch=true,bool nominalHostBridge=true)
{
    // Read over the whole track, not this request: a render is of the notes
    // selected, and the point that bends a selected note's tail may belong to
    // a note that was not.
    const auto sharedLines = ownHostPitch ? SharedPitchLines{} : sharedPitchLines(track);
    const bool utau=ownHostPitch&&trackUsesUtauPitchPlan(track);
    const UtauPitchPlan pitchPlan(track,utau);
    const auto& timeline=pitchPlan.timeline;
    if(utau)for(const auto& e:timeline){
        double last=-std::numeric_limits<double>::infinity();
        if(e.note->pitchControlPoints.size()>1000000)throw std::runtime_error("Over-budget UTAU pitch curve");
        for(const auto& p:e.note->pitchControlPoints){
            if(!std::isfinite(p.timeSeconds)||!std::isfinite(p.targetMidi)||p.timeSeconds<last)throw std::runtime_error("Invalid UTAU pitch corner");
            last=p.timeSeconds;
        }
    }
    const auto pointLines=utau?utauPointCurves(timeline):UtauPointLines{};
    // A note's pitch before any transition is laid over it: the curve it is
    // sung along, and where its own line runs from and to -- which is where
    // the roll hands it over to the transition: its own outermost points when
    // it has points of its own, and the inset the automatic curve is drawn
    // with when it has none.
    struct PlannedPitch
    {
        backend::UtauNoteRenderSpec spec;   // its pitch only; startSeconds absolute
        bool automaticTransition = false;
        bool sharesPrevious = false;
        bool sharesNext = false;
        std::optional<double> ustTakeoverSeconds;
        bool ownPointsPlaced = false;
        double ownFirst = 0.0;
        double ownLast = 0.0;
    };
    const auto planPitch = [&sharedLines,&pointLines, ownHostPitch, nominalHostBridge](const NoteData& note, double absoluteStart)
    {
        PlannedPitch planned;
        auto& renderedNote = planned.spec;
        renderedNote.startSeconds = absoluteStart;
        renderedNote.durationSeconds = note.durationSeconds;
        renderedNote.midiNote = note.midiNote;
        planned.automaticTransition = note.utauAutoPitchTransition;
        const auto* sharedMember = ownHostPitch ? nullptr : sharedLines.memberFor(note.id);
        planned.sharesPrevious = sharedMember != nullptr && sharedMember->joinsPrevious;
        planned.sharesNext = sharedMember != nullptr && sharedMember->joinsNext;
        if(const auto found=pointLines.find(&note);found!=pointLines.end()){
            const auto& line=*found->second;
            planned.sharesPrevious=planned.sharesNext=true;
            auto first=-.6,last=note.durationSeconds+.3;
            for(const auto& p:note.pitchControlPoints){first=std::min(first,p.timeSeconds);last=std::max(last,p.timeSeconds);}
            constexpr size_t limit=1000000;
            if(!std::isfinite(last-first)||last<first||std::ceil((last-first)/.005)+2>limit||line.points.empty())
                throw std::runtime_error("Invalid or over-budget UTAU support");
            const auto cents=[&](double t){return (line.midiAt(absoluteStart+t)-note.midiNote)*100.f
                +float(vibratoCentsAt(note,juce::jlimit(0.,note.durationSeconds,t)));};
            std::vector<double> knots{first,last};
            for(auto t=first;t<last;t+=.005)knots.push_back(t);
            auto point=std::lower_bound(line.points.begin(),line.points.end(),absoluteStart+first,
                [](const auto& p,double t){return p.timeSeconds<t;});
            for(;point!=line.points.end()&&point->timeSeconds<=absoluteStart+last;++point){
                if(knots.size()+2>limit)throw std::runtime_error("Over-budget UTAU pitch corners");
                const auto time=point->timeSeconds;
                if(point!=line.points.begin()&&time-std::prev(point)->timeSeconds<=1.e-9&&time>absoluteStart+first)
                    knots.push_back(std::nextafter(time,-std::numeric_limits<double>::infinity())-absoluteStart);
                knots.push_back(time-absoluteStart);
            }
            std::sort(knots.begin(),knots.end());knots.erase(std::unique(knots.begin(),knots.end()),knots.end());
            auto& packet=renderedNote.pitchCurve;packet.push_back({knots.front(),cents(knots.front())});
            const auto refine=[&](auto&& self,double a,float va,double b,float vb,int depth)->void{
                if(packet.size()>=limit)throw std::runtime_error("Over-budget UTAU pitch interpolation");
                if(depth<20&&b-a>1.e-6)for(const auto f:{.25,.5,.75})
                    if(std::abs(cents(a+(b-a)*f)-(va+(vb-va)*float(f)))>.1f){
                        const auto mid=(a+b)*.5;const auto v=cents(mid);
                        self(self,a,va,mid,v,depth+1);self(self,mid,v,b,vb,depth+1);return;
                    }
                packet.push_back({b,vb});
            };
            for(size_t i=1;i<knots.size();++i)refine(refine,knots[i-1],packet.back().cents,knots[i],cents(knots[i]),0);
        }
        else if (sharedMember != nullptr)
        {
            // The renderer queries the immutable line at its actual sounding
            // times. The sampled vector below is only a preview/test view, not
            // a limit on the lead-in or tail that PIT is allowed to read.
            const auto line = sharedMember->line;
            const auto centsAt = [line, absoluteStart, note](double time)
            {
                return (line->midiAt(absoluteStart + time) - note.midiNote) * 100.0f
                    + static_cast<float>(vibratoCentsAt(note,
                          juce::jlimit(0.0, note.durationSeconds, time)));
            };
            renderedNote.timelinePitchCents = centsAt;
            constexpr auto before = 0.6;
            constexpr auto after = 0.3;
            const auto last = note.durationSeconds + after;
            // Every five milliseconds, on the grid a note's own curve has always
            // been sampled on -- from its first point, stepping exactly as it
            // always stepped -- so inside its own stretch a note is sent the
            // very same samples as before; the grid is only carried further,
            // back over its consonant and on past its end.
            const auto origin = note.pitchControlPoints.empty()
                ? 0.0 : std::min(0.0, note.pitchControlPoints.front().timeSeconds);
            std::vector<double> times;
            times.reserve(static_cast<std::size_t>(std::ceil((last + before) / 0.005)) + 16);
            for (auto time = origin - 0.005; time >= -before; time -= 0.005) times.push_back(time);
            for (auto time = origin; time < note.durationSeconds; time += 0.005) times.push_back(time);
            times.push_back(note.durationSeconds);
            for (auto time = note.durationSeconds + 0.005; time < last; time += 0.005)
                times.push_back(time);
            times.push_back(last);
            for (const auto corner : line->cornersBetween(absoluteStart - before, absoluteStart + last))
                times.push_back(corner - absoluteStart);
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end(), [](double left, double right)
            {
                return std::abs(left - right) < 1.0e-7;
            }), times.end());
            renderedNote.pitchCurve.reserve(times.size());
            for (const auto time : times)
                renderedNote.pitchCurve.push_back({ time, centsAt(time) });
        }
        else if (!note.pitchControlPoints.empty())
        {
            auto firstTime = std::min(0.0,
                note.pitchControlPoints.front().timeSeconds);
            // Legacy host support remains nominal even when imported control
            // geometry extends past the body. Only an actual authoring action
            // opts into its stored curve extent; coordinates remain canonical.
            auto lastTime = note.durationSeconds;
            if (!ownHostPitch || note.pitchSupportAuthored)
                for (const auto& point : note.pitchControlPoints)
                {
                    lastTime = std::max(lastTime, point.timeSeconds);
                    if(note.pitchSupportAuthored)firstTime=std::min(firstTime,point.timeSeconds);
                }
            constexpr std::size_t maximumHostPitchPoints = 1000000;
            const auto invalidPitch = [&]() { throw std::runtime_error("Invalid or over-budget host pitch corners: " + note.id.toStdString()); };
            if (!std::isfinite(firstTime) || !std::isfinite(lastTime) || lastTime < firstTime
                || note.pitchControlPoints.size() > maximumHostPitchPoints
                || std::ceil((lastTime - firstTime) / .005) + 2 > double(maximumHostPitchPoints)) invalidPitch();
            const auto centsAt = [note](double time)
            {
                return (evaluatePitchCurve(note.pitchControlPoints, time) - note.midiNote)
                    * 100.0f + static_cast<float>(vibratoCentsAt(note,
                        juce::jlimit(0.0, note.durationSeconds, time)));
            };
            renderedNote.timelinePitchCents = centsAt;
            std::vector<double> times;
            times.reserve(static_cast<std::size_t>(std::ceil((lastTime - firstTime) / .005)) + 2);
            const auto addTime = [&](double t) {
                if (!std::isfinite(t) || times.size() >= maximumHostPitchPoints) invalidPitch();
                times.push_back(t);
            };
            // Preserve the established 5ms grid and its evaluator, while keeping
            // true body-internal USTX corners that the grid can straddle.
            for (auto time = firstTime; time < lastTime; time += .005) addTime(time);
            addTime(lastTime);
            double previous = -std::numeric_limits<double>::infinity();
            for (std::size_t pi = 0; pi < note.pitchControlPoints.size(); ++pi)
            {
                const auto& point = note.pitchControlPoints[pi];
                if (!std::isfinite(point.timeSeconds) || !std::isfinite(point.targetMidi) || point.timeSeconds < previous) invalidPitch();
                previous = point.timeSeconds;
                if (point.timeSeconds >= firstTime && point.timeSeconds <= lastTime) addTime(point.timeSeconds);
                // Native Mode-2 PBW=0 is a right-continuous corner. Keep its
                // exact single-sided limits; never spread it over a 1/5ms ramp.
                if (pi && point.timeSeconds - note.pitchControlPoints[pi - 1].timeSeconds <= 1.e-9
                    && point.targetMidi != note.pitchControlPoints[pi - 1].targetMidi)
                    for (const auto edge : {note.pitchControlPoints[pi - 1].timeSeconds, point.timeSeconds})
                    {
                        const auto left = std::nextafter(edge, -std::numeric_limits<double>::infinity());
                        const auto right = std::nextafter(edge, std::numeric_limits<double>::infinity());
                        if (left >= firstTime && left <= lastTime) addTime(left);
                        if (right >= firstTime && right <= lastTime) addTime(right);
                    }
            }
            if (note.pitchSupportAuthored) { addTime(0); addTime(note.durationSeconds); }
            std::sort(times.begin(), times.end()); times.erase(std::unique(times.begin(), times.end()), times.end());
            renderedNote.pitchCurve.reserve(times.size());
            for (const auto time : times)
            { const auto value = centsAt(time); if (!std::isfinite(value)) invalidPitch(); renderedNote.pitchCurve.push_back({time, value}); }
        }
        else
        {
            const auto targets = note.nativeMaterialPitchVersion==1 ? renderedContourCents(note) : std::vector<float>{};
            const auto at = [&](std::size_t i){ return contourTarget(note,i,targets.empty()?nullptr:&targets); };
            if (note.vibratoEnabled)
            {
                // A plain UTAU note carries a two-point contour: its start and
                // its end.  Sampling the swing only at those two instants
                // flattens it away entirely, so resample the base pitch densely
                // and add the swing to every point.
                const auto baseCentsAt = [&note,&at](double time)
                {
                    if (note.contour.empty()) return 0.0f;
                    if (time <= note.contour.front().timeSeconds)
                        return at(0);
                    if (time >= note.contour.back().timeSeconds)
                        return at(note.contour.size()-1);
                    for (std::size_t index = 1; index < note.contour.size(); ++index)
                    {
                        const auto& left = note.contour[index - 1];
                        const auto& right = note.contour[index];
                        if (time > right.timeSeconds) continue;
                        const auto width = right.timeSeconds - left.timeSeconds;
                        const auto amount = width > 1.0e-9
                            ? static_cast<float>((time - left.timeSeconds) / width) : 0.0f;
                        const auto leftTarget=at(index-1);
                        return leftTarget+(at(index)-leftTarget)*amount;
                    }
                    return at(note.contour.size()-1);
                };
                auto firstTime=0.0,lastTime=note.durationSeconds;
                if(note.pitchSupportAuthored)for(const auto& point:note.contour)
                {firstTime=std::min(firstTime,point.timeSeconds);lastTime=std::max(lastTime,point.timeSeconds);}
                renderedNote.pitchCurve.reserve(static_cast<std::size_t>(
                    std::ceil((lastTime-firstTime) / 0.005)) + 2);
                for (auto time = firstTime; time < lastTime; time += 0.005)
                    renderedNote.pitchCurve.push_back({ time,
                        baseCentsAt(time)
                            + static_cast<float>(vibratoCentsAt(note, time)) });
                renderedNote.pitchCurve.push_back({ lastTime,
                    baseCentsAt(lastTime)
                        + static_cast<float>(vibratoCentsAt(note, lastTime)) });
                if(note.pitchSupportAuthored)
                {
                    for(const auto& point:note.contour)if(point.timeSeconds<0||point.timeSeconds>note.durationSeconds)
                        renderedNote.pitchCurve.push_back({point.timeSeconds,baseCentsAt(point.timeSeconds)+static_cast<float>(vibratoCentsAt(note,point.timeSeconds))});
                    for(const auto time:{0.0,note.durationSeconds})
                        renderedNote.pitchCurve.push_back({time,baseCentsAt(time)+static_cast<float>(vibratoCentsAt(note,time))});
                    std::stable_sort(renderedNote.pitchCurve.begin(),renderedNote.pitchCurve.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
                    renderedNote.pitchCurve.erase(std::unique(renderedNote.pitchCurve.begin(),renderedNote.pitchCurve.end(),[](const auto& a,const auto& b){return a.timeSeconds==b.timeSeconds;}),renderedNote.pitchCurve.end());
                }
            }
            else
            {
                renderedNote.pitchCurve.reserve(note.contour.size());
                for (std::size_t i=0;i<note.contour.size();++i)
                    renderedNote.pitchCurve.push_back({ note.contour[i].timeSeconds, at(i) });
            }
        }
        const auto own = ownPitchPoints(note);
        auto first = 0.0;
        auto last = note.durationSeconds;
        if (!note.pitchControlPoints.empty() && !own.empty())
        {
            first = own.front().timeSeconds;
            last = own.front().timeSeconds;
            for (const auto& point : own)
            {
                first = std::min(first, point.timeSeconds);
                last = std::max(last, point.timeSeconds);
            }
        }
        planned.ownFirst = first;
        planned.ownLast = last;
        planned.ownPointsPlaced = !note.pitchControlPoints.empty();
        // Diagnostic isolation: the old host sampled the packet before reading
        // automatic-bridge endpoints, not through a continuous callback.
        if (nominalHostBridge) renderedNote.timelinePitchCents = {};
        return planned;
    };

    // Adjacent notes retain independent tail/head pitches, and the automatic
    // S transition carries the pitch from where one note's own line ends to
    // where the next one's begins -- the very stretch the roll draws it over.
    // With points of their own those are the points themselves, so dragging
    // them moves the transition; the automatic curve hands over an inset in
    // from each end instead, as it is drawn.  The identical absolute-pitch
    // bridge is written into both resampler requests so their overlap /
    // crossfade cannot produce two contradictory pitch trajectories.
    const auto centsAt = [](const backend::UtauNoteRenderSpec& note, double time)
    {
        if (note.timelinePitchCents) return note.timelinePitchCents(time);
        if (note.pitchCurve.empty()) return 0.0f;
        const auto right = std::lower_bound(note.pitchCurve.begin(), note.pitchCurve.end(), time,
            [](const backend::UtauPitchPoint& point, double value)
            {
                return point.timeSeconds < value;
            });
        if (right == note.pitchCurve.begin()) return right->cents;
        if (right == note.pitchCurve.end()) return note.pitchCurve.back().cents;
        const auto& left = *std::prev(right);
        const auto amount = right->timeSeconds > left.timeSeconds
            ? static_cast<float>((time - left.timeSeconds)
                / (right->timeSeconds - left.timeSeconds)) : 0.0f;
        return left.cents + (right->cents - left.cents) * amount;
    };
    const auto replaceCurveRange = [](backend::UtauNoteRenderSpec& note,
                                      double start, double end,
                                      float startMidi, float endMidi)
    {
        if (note.timelinePitchCents)
        {
            const auto existing = note.timelinePitchCents;
            note.timelinePitchCents = [existing, start, end, startMidi, endMidi,
                                      baseMidi = note.midiNote](double time)
            {
                if (time < start || time > end) return existing(time);
                const auto u = static_cast<float>(juce::jlimit(0.0, 1.0,
                    (time - start) / std::max(1.0e-6, end - start)));
                return (startMidi + (endMidi - startMidi) * u * u * (3.0f - 2.0f * u)
                        - baseMidi) * 100.0f;
            };
        }
        note.pitchCurve.erase(std::remove_if(note.pitchCurve.begin(), note.pitchCurve.end(),
            [&](const auto& point)
            {
                return point.timeSeconds >= start - 1.0e-7
                    && point.timeSeconds <= end + 1.0e-7;
            }), note.pitchCurve.end());
        const auto duration = std::max(1.0e-6, end - start);
        std::vector<backend::UtauPitchPoint> bridge;
        for (auto time = start; time < end; time += 0.005)
        {
            const auto u = static_cast<float>(juce::jlimit(0.0, 1.0,
                (time - start) / duration));
            const auto shaped = u * u * (3.0f - 2.0f * u);
            const auto midi = startMidi + (endMidi - startMidi) * shaped;
            bridge.push_back({ time, (midi - note.midiNote) * 100.0f });
        }
        bridge.push_back({ end, (endMidi - note.midiNote) * 100.0f });
        note.pitchCurve.insert(note.pitchCurve.end(), bridge.begin(), bridge.end());
        std::stable_sort(note.pitchCurve.begin(), note.pitchCurve.end(),
            [](const auto& left, const auto& right)
            {
                return left.timeSeconds < right.timeSeconds;
            });
    };
    const auto layTransition = [&](PlannedPitch& previousPlan, PlannedPitch& nextPlan)
    {
        auto& previous = previousPlan.spec;
        auto& next = nextPlan.spec;
        const auto previousEnd = previous.startSeconds + previous.durationSeconds;
        if (std::abs(previousEnd - next.startSeconds) > 0.002) return;
        // Only between two notes that both take the editor's transition: a
        // note from a UST is sung at the pitch its file gives it.
        if (!previousPlan.automaticTransition || !nextPlan.automaticTransition) return;
        // Nor between two that share a line: the line already says how one
        // turns into the other, and a bridge laid over it would sing
        // something else at the very points being dragged.
        if (previousPlan.sharesNext && nextPlan.sharesPrevious) return;
        const auto inset = automaticUtauPitchTransitionInset(
            previous.durationSeconds, next.durationSeconds);
        auto previousTailTime = previousPlan.ownPointsPlaced
            ? previousPlan.ownLast : previous.durationSeconds - inset;
        auto nextHeadTime = nextPlan.ownPointsPlaced ? nextPlan.ownFirst : inset;
        if (nominalHostBridge)
        {
            previousTailTime = previous.durationSeconds - inset;
            nextHeadTime = inset;
        }
        if (previous.durationSeconds + nextHeadTime <= previousTailTime + 1.0e-6)
        {
            // Their own lines already meet, or cross: there is no stretch
            // between them for the transition to carry, so it stays where it
            // has always been, an inset in from each side of the boundary.
            previousTailTime = previous.durationSeconds - inset;
            nextHeadTime = inset;
        }
        const auto startMidi = previous.midiNote
            + centsAt(previous, previousTailTime) / 100.0f;
        const auto endMidi = next.midiNote
            + centsAt(next, nextHeadTime) / 100.0f;
        replaceCurveRange(previous, previousTailTime,
                          previous.durationSeconds + nextHeadTime, startMidi, endMidi);
        replaceCurveRange(next, previousTailTime - previous.durationSeconds,
                          nextHeadTime, startMidi, endMidi);
    };

    // Planned over the whole track, as the roll draws them, and not over this
    // request.  A render holds only the notes selected, and pairing just
    // those left a note selected on its own with no transition into it or
    // out of it at all: sung at its first point from its very start, however
    // the line was drawn into it.  A transition only forms between touching
    // notes, so each run of touching notes that holds a note being sent is
    // planned whole, and a note is sung the same whatever else was selected
    // with it.
    std::vector<PlannedPitch> planned;
    planned.reserve(timeline.size());
    for(const auto& entry:timeline)planned.push_back(planPitch(*entry.note,entry.start));
    for(std::size_t i=1;i<planned.size();++i)layTransition(planned[i-1],planned[i]);
    // The resampler, roll and phonemizer all read this projection. Put the
    // negative part of a UST bend on every preceding body it actually covers,
    // before applying explicit connection edits. Do not mutate imported points.
    if (utau)
    {
        const auto pitched = [](const NoteData& n)
        { return !n.nativeUnpitched && n.label.trim().isNotEmpty() && !backend::isRestLyric(n.label); };
        for (std::size_t i = 1; i < planned.size(); ++i)
        {
            const auto& note = *timeline[i].note;
            if (!hasUstPitchLead(note) || !pitched(note)) continue;
            const auto& bend = planned[i].spec;
            const auto start = bend.startSeconds + note.pitchControlPoints.front().timeSeconds;
            for (auto j = i; j > 0; --j)
            {
                auto& previous = planned[j - 1];
                auto& body = previous.spec;
                const auto boundary = planned[j].spec.startSeconds;
                if (!pitched(*timeline[j - 1].note)
                    || std::abs(body.startSeconds + body.durationSeconds - boundary) >= .002
                    || start >= boundary) break;

                const auto from = std::max(0.0, start - body.startSeconds);
                const auto to = boundary - body.startSeconds;
                if (to <= from) break;
                const auto offset = (bend.midiNote - body.midiNote) * 100.0f;
                const auto at = [&](double t){return centsAt(bend, t - bend.startSeconds) + offset;};
                auto& points = body.pitchCurve;
                const auto guard = std::nextafter(from, -std::numeric_limits<double>::infinity());
                const auto held = centsAt(body, guard);
                points.erase(std::lower_bound(points.begin(), points.end(), guard,
                    [](const auto& p, double t){ return p.timeSeconds < t; }), points.end());
                if (from > 0 || !points.empty()) points.push_back({guard, held});
                points.push_back({from, at(std::max(start,body.startSeconds))});
                for (const auto& p : bend.pitchCurve)
                {
                    const auto local = (bend.startSeconds + p.timeSeconds) - body.startSeconds;
                    if (local >= to) break;
                    if (local > from) points.push_back({local, p.cents + offset});
                }
                if(points.size()>=1000000)throw std::runtime_error("UST takeover exceeds host pitch point limit");
                points.push_back({to, at(boundary)});
                previous.ustTakeoverSeconds = std::min(start, previous.ustTakeoverSeconds.value_or(start));
                if (start >= body.startSeconds) break;
            }
        }
    }
    std::unordered_set<std::string> trackNoteIds;
    for(const auto& entry:timeline)if(!entry.attackOnly)trackNoteIds.insert(entry.note->id.toStdString());
    const auto hasIncidentPitch=std::any_of(connections.begin(),connections.end(),[&](const auto& edge)
    {return !edge.pitchCurve.empty()&&trackNoteIds.contains(edge.leftNoteId.toStdString())&&trackNoteIds.contains(edge.rightNoteId.toStdString());});
    const auto graph=hasIncidentPitch?resolvedConnectionPitchCurves(track,connections):std::vector<ResolvedConnectionPitchCurve>{};
    std::vector<AudioEngine::ProjectedNotePitch> result;result.reserve(planned.size());
    for(std::size_t i=0;i<planned.size();++i)
    {
        if(timeline[i].attackOnly)continue;
        const auto& note=*timeline[i].note;auto renderedNote=std::move(planned[i].spec);
        AudioEngine::ProjectedNotePitch projected;projected.noteId=note.id;
        projected.ustTakeoverSeconds=planned[i].ustTakeoverSeconds;
        if(const auto line=pointLines.find(&note);line!=pointLines.end())
            if(const auto span=line->second->implicitSpans.find(note.id);span!=line->second->implicitSpans.end())projected.implicitHandleSpan=span->second;
        projected.absoluteStartSeconds=timeline[i].start;projected.durationSeconds=note.durationSeconds;projected.midiNote=note.midiNote;
        projected.supportStartSeconds=projected.absoluteStartSeconds;projected.supportEndSeconds=projected.absoluteStartSeconds+note.durationSeconds;
        // Rests participated in legacy context planning, never voiced output.
        if(note.nativeUnpitched||backend::isRestLyric(note.label)){result.push_back(std::move(projected));continue;}
        renderedNote.timelinePitchCents={};const auto base=renderedNote;
        const auto baseStart=base.pitchCurve.empty()?0.0:std::min(0.0,base.pitchCurve.front().timeSeconds);
        const auto baseEnd=base.pitchCurve.empty()?note.durationSeconds:std::max(note.durationSeconds,base.pitchCurve.back().timeSeconds);
        std::vector<const ResolvedConnectionPitchCurve*> incident;
        for(const auto& c:graph)if(c.active&&(c.leftNoteId==note.id||c.rightNoteId==note.id))incident.push_back(&c);
        std::stable_sort(incident.begin(),incident.end(),[](const auto* x,const auto* y){return x->fromSeconds<y->fromSeconds;});
        if(!incident.empty())
        {
            const auto graphAt=[&](const ResolvedConnectionPitchCurve& c,double local)
            {return (evaluatePitchCurve(c.points,projected.absoluteStartSeconds+local)-note.midiNote)*100.0f
                +static_cast<float>(vibratoCentsAt(note,juce::jlimit(0.0,note.durationSeconds,local)));};
            const auto inside=[&](double local){const auto t=projected.absoluteStartSeconds+local;
                return std::any_of(incident.begin(),incident.end(),[&](const auto* c){return t>=c->fromSeconds&&t<=c->toSeconds;});};
            std::vector<backend::UtauPitchPoint> samples;
            for(const auto& point:base.pitchCurve)if(!inside(point.timeSeconds))samples.push_back(point);
            for(const auto* c:incident)
            {
                const auto from=c->fromSeconds-projected.absoluteStartSeconds,to=c->toSeconds-projected.absoluteStartSeconds;
                // One-sided guards prevent graph edits leaking into the original
                // owned-domain interpolation. Extended tails hold their endpoint.
                if(from>baseStart&&from<=baseEnd){const auto t=std::nextafter(from,-std::numeric_limits<double>::infinity());samples.push_back({t,centsAt(base,t)});}
                // Keep curved graph projection below a tenth of a cent before
                // the host's integer-cent quantization. Base 5ms samples remain
                // byte-for-byte unchanged; only explicit graph windows refine.
                std::function<void(double,float,double,float,int)> appendGraph;
                appendGraph=[&](double a,float va,double b,float vb,int depth)
                {
                    bool flat=true;
                    for(const auto fraction:{.25,.5,.75})
                    {
                        const auto t=a+(b-a)*fraction;
                        if(std::abs(graphAt(*c,t)-(va+(vb-va)*static_cast<float>(fraction)))>.1f){flat=false;break;}
                    }
                    if(!flat&&depth<20&&b-a>1.e-6)
                    {const auto mid=(a+b)*.5;const auto value=graphAt(*c,mid);appendGraph(a,va,mid,value,depth+1);appendGraph(mid,value,b,vb,depth+1);}
                    else samples.push_back({b,vb});
                };
                samples.push_back({from,graphAt(*c,from)});
                std::vector<double> graphKnots{from,to};
                for(const auto& point:c->points)if(point.timeSeconds>c->fromSeconds&&point.timeSeconds<c->toSeconds)
                    graphKnots.push_back(point.timeSeconds-projected.absoluteStartSeconds);
                std::sort(graphKnots.begin(),graphKnots.end());graphKnots.erase(std::unique(graphKnots.begin(),graphKnots.end()),graphKnots.end());
                for(std::size_t k=1;k<graphKnots.size();++k)for(auto t=graphKnots[k-1];t<graphKnots[k];)
                {const auto next=std::min(graphKnots[k],t+.005);appendGraph(t,graphAt(*c,t),next,graphAt(*c,next),0);t=next;}
                for(const auto& point:c->points)if(point.timeSeconds>=c->fromSeconds&&point.timeSeconds<=c->toSeconds)
                {const auto t=point.timeSeconds-projected.absoluteStartSeconds;samples.push_back({t,graphAt(*c,t)});}
                if(to>=baseStart&&to<baseEnd){const auto t=std::nextafter(to,std::numeric_limits<double>::infinity());samples.push_back({t,centsAt(base,t)});}
            }
            if(samples.empty())samples={{baseStart,centsAt(base,baseStart)},{baseEnd,centsAt(base,baseEnd)}};
            std::stable_sort(samples.begin(),samples.end(),[](const auto& x,const auto& y){return x.timeSeconds<y.timeSeconds;});
            std::vector<backend::UtauPitchPoint> unique;
            for(const auto& point:samples)if(!unique.empty()&&unique.back().timeSeconds==point.timeSeconds)unique.back()=point;else unique.push_back(point);
            renderedNote.pitchCurve=std::move(unique);
        }
        // Both native/display readers and the packet see this bounded composition.
        const auto packet=renderedNote;
        renderedNote.timelinePitchCents=[packet,centsAt](double local){return centsAt(packet,local);};
        projected.sampledLocalCents=std::move(renderedNote.pitchCurve);projected.continuousLocalCents=std::move(renderedNote.timelinePitchCents);
        if(!projected.sampledLocalCents.empty())
        {
            projected.supportStartSeconds=projected.absoluteStartSeconds+std::min(0.0,projected.sampledLocalCents.front().timeSeconds);
            projected.supportEndSeconds=projected.absoluteStartSeconds+std::max(note.durationSeconds,projected.sampledLocalCents.back().timeSeconds);
        }
        result.push_back(std::move(projected));
    }
    return result;
}

// Pure expression adapter, separate from the bank-independent musical plan.
// Its caller retains the pre-existing DiffSinger capability decision; no other
// host receives a saved DS-specific offset merely because that field exists.
void applyDiffSingerPitchOffset(AudioEngine::ProjectedNotePitch& projection,
    const std::vector<PitchCurveEditPoint>& offsets)
{
    auto base=projection.continuousLocalCents;
    if(!base)
    {
        std::vector<PitchCurveEditPoint> cents;
        for(const auto& point:projection.sampledLocalCents)cents.push_back({point.timeSeconds,point.cents,PitchCurveShape::linear});
        base=[cents](double time){return cents.empty()?0.0f:evaluatePitchCurve(cents,time);};
    }
    const auto shifted=[base,offsets](double time){return base(time)+100.0f*evaluatePitchCurve(offsets,time);};
    auto from=-.6,to=projection.durationSeconds+.3;
    if(!projection.sampledLocalCents.empty())
    {from=std::min(from,projection.sampledLocalCents.front().timeSeconds);to=std::max(to,projection.sampledLocalCents.back().timeSeconds);}
    std::vector<double> times;
    for(auto time=from;time<to;time+=.005)times.push_back(time);
    times.push_back(to);
    for(const auto& point:offsets)times.push_back(point.timeSeconds);
    for(const auto& point:projection.sampledLocalCents)times.push_back(point.timeSeconds);
    std::sort(times.begin(),times.end());times.erase(std::unique(times.begin(),times.end()),times.end());
    projection.sampledLocalCents.clear();
    for(const auto time:times)projection.sampledLocalCents.push_back({time,shifted(time)});
    projection.continuousLocalCents=shifted;
    projection.supportStartSeconds=projection.absoluteStartSeconds+from;projection.supportEndSeconds=projection.absoluteStartSeconds+to;
}

struct VoicebankPitchPlan
{
    std::unordered_map<std::string,std::shared_ptr<const backend::UtauPitchTimeline>> timelines;
    std::unordered_map<std::string,AudioEngine::ProjectedNotePitch> planned;
};

VoicebankPitchPlan prepareVoicebankPitch(const TrackData& track,const ProjectData& project,
    const backend::UtauRenderRequest& request,std::optional<bool> ownHostPitch,std::optional<bool> nominalHostBridge)
{
    VoicebankPitchPlan plan;
    auto projections=ownHostPitch.has_value()||nominalHostBridge.has_value()
        ?projectTrackPitchImpl(track,project.nativeConnections,ownHostPitch.value_or(true),nominalHostBridge.value_or(true))
        :AudioEngine::projectTrackNotePitch(track,project.nativeConnections);
    // A carried offset must reach the shared UTAU timeline before it binds
    // neighbouring notes. The stored base curve remains independently editable.
    if(trackUsesSingerPitchOffset(track)&&request.requestedFamily==backend::RequestedVoicebankFamily::utau){
        std::unordered_map<std::string,const NoteData*> shifted;
        for(const auto& c:track.clips)for(const auto& n:c.notes)
            if(!n.diffSingerPitchOffset.empty())shifted.emplace(n.id.toStdString(),&n);
        if(!shifted.empty())for(auto& p:projections)
            if(const auto it=shifted.find(p.noteId.toStdString());it!=shifted.end())
                applyDiffSingerPitchOffset(p,it->second->diffSingerPitchOffset);
    }
    // Project the full track before selection. CVVC builds its own phoneme
    // timeline after expansion, and DS adds its own per-note offset below.
    if(request.requestedFamily==backend::RequestedVoicebankFamily::utau&&!request.chineseCvvc){
        std::unordered_map<std::string,const NoteData*> notes;
        for(const auto& c:track.clips)for(const auto& n:c.notes)notes.emplace(n.id.toStdString(),&n);
        std::vector<backend::UtauNoteRenderSpec> context;context.reserve(projections.size());
        for(const auto& p:projections){
            auto& n=context.emplace_back();const auto* source=notes.at(p.noteId.toStdString());
            n.alias=source->nativeUnpitched?juce::String("RR"):source->label;
            n.startSeconds=p.absoluteStartSeconds;n.durationSeconds=p.durationSeconds;n.midiNote=p.midiNote;
            n.pitchCurve=p.sampledLocalCents;n.timelinePitchCents=p.continuousLocalCents;
        }
        const auto runs=backend::makeUtauPitchTimelines(context);
        for(size_t i=0;i<projections.size();++i)plan.timelines.emplace(projections[i].noteId.toStdString(),runs[i]);
    }
    for(auto& p:projections)plan.planned.emplace(p.noteId.toStdString(),std::move(p));
    return plan;
}

backend::UtauRenderRequest makeUtauRequest(const ClipData& clip, const TrackData& track,
                                           const juce::File& resampler,
                                           const ProjectData& project, std::optional<bool> ownHostPitch = {},
                                           std::optional<bool> nominalHostBridge = {},
                                           std::optional<VoicebankPitchPlan>* sharedPlan=nullptr)
{
    backend::UtauRenderRequest request;
    request.requestedFamily = requestedVoicebankFamily(track);
    request.pianoPreviewEnabled=track.utauPianoPreview&&!trackIsDiffSinger(track);
    request.voicebankDirectory = track.voicebankDirectory;
    request.diffSingerCacheSession = backend::DiffSingerRenderer::cacheSession();
    request.diffSingerLanguage = track.diffSingerLanguage;
    request.diffSingerSpeaker = track.diffSingerSpeaker;
    request.diffSingerDictionary = track.diffSingerDictionary;
    request.resamplerExecutable = resampler;
    request.fourRegion = utauModeUsesRegions(track.utauMode);
    request.chineseCvvc = track.chineseCvvc && track.utauMode == UtauMode::classic && !trackIsDiffSinger(track);
    request.cvvcCurveCrossfade=track.cvvcCurveCrossfade;
    request.consonantClasses = track.utauMode == UtauMode::mou;
    request.targetDurationSeconds = clip.durationSeconds;
    request.bpm = project.bpm;
    request.notes.reserve(clip.notes.size());
    std::optional<VoicebankPitchPlan> single;
    auto& prepared=sharedPlan?*sharedPlan:single;
    if(!prepared)prepared.emplace(prepareVoicebankPitch(track,project,request,ownHostPitch,nominalHostBridge));
    const auto& planned=prepared->planned;

    for (const auto& note : clip.notes)
    {
        backend::UtauNoteRenderSpec renderedNote;
        renderedNote.alias = note.nativeUnpitched ? "RR" : note.label;
        renderedNote.diffSingerTiming = note.diffSingerTiming;
        renderedNote.diffSingerPronunciation = note.diffSingerPronunciation;
        renderedNote.diffSingerContext = clip.id;
        // The engine parses flags first-wins, so the note has to come first
        // for its own settings to override the track's rather than the other
        // way round.  This is also the order UTAU itself concatenates in.
        renderedNote.flags = note.utauFlags + track.utauGlobalFlags;
        renderedNote.splice = note.utauSplice;
        renderedNote.flagCurve = note.utauFlagCurveEnabled;
        if (request.chineseCvvc)
        {
            renderedNote.cvvcBoundaries = note.cvvcBoundaries;
            renderedNote.cvvcEnvelopes = note.cvvcEnvelopes;
            for (auto& [part, curves] : renderedNote.cvvcEnvelopes)
                if (auto it = curves.find(juce::String()); it != curves.end())
                    for (auto& point : it->second)
                    {
                        const auto percent = backend::envelopeGainFromDb(point.value)
                            * juce::jlimit(0.0f, 200.0f, note.amplitudeEnvelopeBasePercent);
                        point.value = percent <= .1f ? -60.0f : 20.0f * std::log10(percent / 100.0f);
                    }
        }
        // The engine reads a curve as straight lines between the points it is
        // given, so a curved segment is sampled into enough of them to follow.
        // Its store holds 64 per curve and drops the rest silently, so the
        // budget is spent here rather than losing the tail of a long curve.
        constexpr int flagCurvePointLimit = 60;
        for (const auto& curve : note.utauFlagCurves)
        {
            if (curve.flag.startsWith("DS:")||curve.flag.startsWith("WCS:")) continue;
            const auto& drawn = curve.points;
            if (drawn.empty()) {
                // Empty HIFI overrides intentionally suppress a saved legacy
                // curve while retaining it for the traditional resampler.
                if (curve.flag.startsWith("HIFI:")) renderedNote.flagCurves.emplace_back(curve.flag, std::vector<std::pair<double,double>>{});
                continue;
            }
            auto curved = 0;
            for (std::size_t index = 1; index < drawn.size(); ++index)
                if (drawn[index].shape != PitchCurveShape::linear) ++curved;
            const auto perSegment = curved > 0
                ? juce::jlimit(2, 12,
                    (flagCurvePointLimit - static_cast<int>(drawn.size())) / curved)
                : 0;
            std::vector<std::pair<double, double>> sampled;
            for (std::size_t index = 0; index < drawn.size(); ++index)
            {
                if (index > 0 && drawn[index].shape != PitchCurveShape::linear)
                    for (auto step = 1; step <= perSegment; ++step)
                    {
                        const auto at = drawn[index - 1].timeSeconds
                            + (drawn[index].timeSeconds - drawn[index - 1].timeSeconds)
                                * step / static_cast<double>(perSegment + 1);
                        sampled.emplace_back(at, flagCurveValueAt(drawn, at));
                    }
                sampled.emplace_back(drawn[index].timeSeconds, drawn[index].value);
            }
            if(!curve.flag.startsWith("HIFI:")&&!curve.flag.startsWith("RE:"))backend::fitResamplerCurve(sampled);
            renderedNote.flagCurves.emplace_back(curve.flag, std::move(sampled));
        }
        if (trackIsDiffSinger(track))
            renderedNote.flagCurves = sampleDiffSingerFlagCurves(note);
        renderedNote.startSeconds = note.startSeconds;
        renderedNote.durationSeconds = note.durationSeconds;
        renderedNote.midiNote = note.midiNote;
        renderedNote.gain = note.gain;
        renderedNote.nativeFormantSemitones = note.formantSemitones;
        renderedNote.nativeTension = note.tension;
        renderedNote.nativeBreath = note.breath;
        renderedNote.tailFadeMode = trackIsDiffSinger(track)?0:note.utauTailFadeMode;
        renderedNote.tailFadeSettings = note.utauTailFade;
        if(trackIsDiffSinger(track))renderedNote.tailFadeSettings.head.mode=0;
        {
            // A note with no envelope of its own still has one: a flat 100%.
            // Written out here so a base value raises it like any other.
            auto shaped = note.amplitudeEnvelope;
            const auto base = juce::jlimit(0.0f, 200.0f, note.amplitudeEnvelopeBasePercent);
            if(request.chineseCvvc && shaped.empty())renderedNote.cvvcDefaultEnvelopeGain=base/100.f;
            if (!request.chineseCvvc && shaped.empty() && std::abs(base - 100.0f) > 1.0e-6f)
                shaped = { { 0.0, 0.0f, true },
                           { std::max(0.01, note.durationSeconds), 0.0f, true } };
            shaped = scaledAmplitudeEnvelope(shaped, base);
            renderedNote.amplitudeEnvelope.reserve(shaped.size());
            for (const auto& point : shaped)
                renderedNote.amplitudeEnvelope.push_back({ point.timeSeconds, point.gainDb,
                                                          point.linearToNext,{},point.autoFade });
        }
        // Fitting the envelope to the note it is now is left to the mixer,
        // which is where the note's real lead-in is known.  Carrying only the
        // closing point out to the end here stretched the fall that belongs to
        // it, so a note twice as long faded for twice as long -- a shape
        // nobody chose, and not the one the roll was drawing.
        renderedNote.consonantVelocity =
            note.utauConsonantVelocity != inheritedUtauConsonantVelocity
            ? note.utauConsonantVelocity : track.utauConsonantVelocity;
        renderedNote.preutteranceOverrideEnabled =
            note.utauPreutteranceOverrideEnabled;
        renderedNote.preutteranceSeconds = note.utauPreutteranceSeconds;
        renderedNote.overlapOverrideEnabled = note.utauOverlapOverrideEnabled;
        renderedNote.overlapSeconds = note.utauOverlapSeconds;
        renderedNote.stpSeconds = note.utauStpSeconds;
        renderedNote.modulationPercent = note.utauModulationPercent;
        renderedNote.oto = note.utauOto;
        renderedNote.jieSplitSet = note.utauJieSplitSet;
        renderedNote.jieSplit = { note.utauJieSplit1, note.utauJieSplit2,
                                  note.utauJieSplit3 };
        renderedNote.flagSplit = note.utauFlagSplit;
        renderedNote.regionFlags = { note.utauRegionFlags1, note.utauRegionFlags2,
                                     note.utauRegionFlags3, note.utauRegionFlags4 };
        renderedNote.bpm = project.tempoAtSeconds(
            clip.startSeconds + note.startSeconds);
        if(const auto found=planned.find(note.id.toStdString());found!=planned.end())
        {
            auto projection=found->second;
            if(trackIsDiffSinger(track)&&!note.diffSingerPitchOffset.empty())applyDiffSingerPitchOffset(projection,note.diffSingerPitchOffset);
            renderedNote.pitchCurve=std::move(projection.sampledLocalCents);
            renderedNote.timelinePitchCents=std::move(projection.continuousLocalCents);
        }
        if(const auto found=prepared->timelines.find(note.id.toStdString());found!=prepared->timelines.end())
            found->second->bind(renderedNote,clip.startSeconds+note.startSeconds,found->second);
        request.notes.push_back(std::move(renderedNote));
    }

    return request;
}

// A render of a selection holds only the notes selected, and starts a second
// ahead of the first of them rather than at the clip's start: enough lead-in
// for an ordinary oto.ini preutterance without a song-length buffer for a
// small marquee selection.  Each note keeps its time on the track -- the clip
// moves by what its notes do -- and the offset is returned.
double startRequestAtSelection(ClipData& requestClip, bool neural = false)
{
    if (requestClip.notes.empty()) return 0.0;
    const auto first = std::min_element(requestClip.notes.begin(), requestClip.notes.end(),
        [](const auto& left, const auto& right)
        {
            return left.startSeconds < right.startSeconds;
        });
    const auto last = std::max_element(requestClip.notes.begin(), requestClip.notes.end(),
        [](const auto& left, const auto& right)
        {
            return left.startSeconds + left.durationSeconds
                < right.startSeconds + right.durationSeconds;
        });
    const auto offset = std::max(neural ? -requestClip.startSeconds : 0.0, first->startSeconds - 1.0);
    const auto selectedEnd = last->startSeconds + last->durationSeconds + 0.25;
    requestClip.durationSeconds = std::max(0.03,
        std::min(requestClip.durationSeconds, selectedEnd) - offset);
    for (auto& note : requestClip.notes)
        note.startSeconds -= offset;
    requestClip.startSeconds += offset;
    return offset;
}
}

std::vector<AudioEngine::ProjectedNotePitch> AudioEngine::projectTrackNotePitch(
    const TrackData& track,const std::vector<NativeConnection>& connections)
{
    return projectTrackPitchImpl(track,connections);
}

AudioEngine::AudioEngine(bool initialiseOutputDevice)
{
    startupLog("AudioEngine: construct");
    // Read the same preferences for GUI, offline export and headless MCP.
    juce::PropertiesFile::Options options;
    options.applicationName = "HachiShifterNext";
    options.filenameSuffix = "settings";
    options.folderName = juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", "HachiShifterNext");
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile settings(options);
    applyUtauOutputPreferences(settings);
    hifiganModelDirectory = juce::File(settings.getValue("algorithm.hifiganPath").trim().unquoted());
    formatManager.registerBasicFormats();
    sourcePlayer.setSource(this);
    if (initialiseOutputDevice)
    {
        startupLog("AudioEngine: opening default devices");
        deviceManager.initialiseWithDefaultDevices(0, 2);
        startupLog("AudioEngine: default devices returned");
        deviceManager.addAudioCallback(&sourcePlayer);
    }
}

std::unique_ptr<AudioEngine> AudioEngine::createExportSession() const
{
    auto session=std::make_unique<AudioEngine>(false);
    const juce::ScopedReadLock guard(renderLock);
    session->isolatedExport=true;
    session->outputSampleRate.store(outputSampleRate.load());
    session->hifiganModelDirectory=hifiganModelDirectory;
    session->utauResamplerFile=utauResamplerFile;
    session->configuredResampler=configuredResampler;
    session->utauWavtoolFile=utauWavtoolFile;
    session->defaultUtauOutputEngine=defaultUtauOutputEngine;
    session->inferenceConfiguration=inferenceConfiguration;
    session->auditionTrackId=auditionTrackId;
    session->diagnosticNsfIncrementalRender=diagnosticNsfIncrementalRender;
    session->diagnosticLegacyUvCarrier=diagnosticLegacyUvCarrier;
    session->diagnosticSkipSharedPitch=diagnosticSkipSharedPitch;
    session->diagnosticUtauTimelinePitch=diagnosticUtauTimelinePitch;
    session->diagnosticUtauOwnPitch=diagnosticUtauOwnPitch;
    session->diagnosticUtauNominalBridge=diagnosticUtauNominalBridge;
    return session;
}

AudioEngine::~AudioEngine()
{
    // Preparation captures this engine and can enqueue render callbacks. Join it
    // before cancelling RenderService or destroying any of its callback targets.
    {
        const std::scoped_lock lock(preparationRequestMutex);
        preparationStopping = true;
        pendingPreparation.reset();
        requestedPreparation.fetch_add(1, std::memory_order_release);
    }
    preparationChanged.notify_all();
    if (preparationThread.joinable()) preparationThread.join();
    // The device callback may be running on the driver's real-time thread.
    // Detach it before changing/destroying the AudioSourcePlayer; doing these
    // operations in the opposite order leaves a small release-build race in
    // which the driver can enter a player whose source is being torn down.
    playing.store(false, std::memory_order_release);
    deviceManager.removeAudioCallback(&sourcePlayer);
    sourcePlayer.setSource(nullptr);

    // RenderService is declared before the playback/cache members and would
    // therefore normally be destroyed after them.  Stop its jobs explicitly
    // while all callback targets and caches are still alive.
    renderService.cancelAll();
    deviceManager.closeAudioDevice();
}

bool AudioEngine::hasOutputDevice() const
{
    auto* device=deviceManager.getCurrentAudioDevice();
    return device&&device->isOpen()&&!device->getActiveOutputChannels().isZero();
}

bool AudioEngine::reopenOutputDevice(juce::String& error)
{
    // Message thread only. JUCE can synchronously call prepareToPlay here.
    if(hasOutputDevice()){
        lastOutputSetup=deviceManager.getAudioDeviceSetup();
        lastOutputType=deviceManager.getCurrentAudioDeviceType();
    }
    deviceManager.closeAudioDevice();
    if(auto* type=deviceManager.getCurrentDeviceTypeObject())type->scanForDevices();
    if(lastOutputSetup&&lastOutputType==deviceManager.getCurrentAudioDeviceType())
        error=deviceManager.setAudioDeviceSetup(*lastOutputSetup,false);
    else error=deviceManager.initialise(0,2,nullptr,false);
    if(error.isEmpty()&&hasOutputDevice())return true;
    if(error.isEmpty())error="No audio output device is available";
    startupLog("AudioEngine: output reopen failed: "+error);
    return false;
}

bool AudioEngine::ensureOutputDevice(juce::String& error)
{
    error.clear();
    if(!hasOutputDevice()&&!reopenOutputDevice(error))return false;
    lastOutputSetup=deviceManager.getAudioDeviceSetup();
    lastOutputType=deviceManager.getCurrentAudioDeviceType();
    return true;
}

AudioEngine::OutputWatch::Action AudioEngine::OutputWatch::observe(double now,double period,unsigned callbacks,
                                                                  unsigned waiting,unsigned moved,unsigned run)
{
    if(generation!=run){*this={callbacks,waiting,moved,run,now,now,0};return Action::normal;}
    if(callbacks!=pulls){
        lastPullMs=now;pulls=callbacks;
        if(moved!=advances||waiting!=waits)lastAdvanceMs=now;
        if(moved!=advances)attempts=0;
        advances=moved;waits=waiting;
    }
    const auto timeout=std::max(800.*(1+attempts),4.*period);
    if(now-lastPullMs<timeout&&now-lastAdvanceMs<timeout)return attempts?Action::waiting:Action::normal;
    if(attempts>=3)return Action::fail;
    ++attempts;lastPullMs=lastAdvanceMs=now;return Action::retry;
}

AudioEngine::OutputState AudioEngine::pollPlaybackOutput()
{
    if(!isPlaying()||isolatedExport||offlineRendering.load()||!lastOutputSetup)return OutputState::normal;
    const auto action=outputWatch.observe(juce::Time::getMillisecondCounterHiRes(),
        1000.*expectedBlockSamples.load()/outputSampleRate.load(),outputPulls.load(),mediaWaits.load(),outputAdvances.load(),playGeneration.load());
    if(!isPlaying()||action==OutputWatch::Action::normal)return OutputState::normal;
    if(action==OutputWatch::Action::fail){
        stop();setPlayUntil(0.);deviceManager.closeAudioDevice();return OutputState::failed;
    }
    if(action==OutputWatch::Action::retry){
        juce::String error;reopenOutputDevice(error);
        outputWatch.lastPullMs=outputWatch.lastAdvanceMs=juce::Time::getMillisecondCounterHiRes();
    }
    return isPlaying()?OutputState::reconnecting:OutputState::normal;
}

void AudioEngine::restoreDeviceState(juce::PropertiesFile& properties)
{
    const auto saved = properties.getValue("audio.deviceState");
    if (saved.isEmpty()) return;
    const auto xml = juce::parseXML(saved);
    if (xml == nullptr) return;
    startupLog("AudioEngine: restoring saved device");
    deviceManager.initialise(0, 2, xml.get(), true);
    startupLog("AudioEngine: saved device returned");
}

void AudioEngine::saveDeviceState(juce::PropertiesFile& properties) const
{
    // Closing settings or quitting during a reconnect must not forget the
    // last working endpoint. An offline export owns no device preferences.
    if(isolatedExport||!hasOutputDevice())return;
    if (const auto state = deviceManager.createStateXml())
    {
        properties.setValue("audio.deviceState", state->toString());
        properties.saveIfNeeded();
    }
}

void AudioEngine::prepareToPlay(int samplesPerBlockExpected, double sampleRate)
{
    ++previewEpoch;
    const auto rate=std::isfinite(sampleRate)&&sampleRate>0.?sampleRate:48000.;
    const auto previous=outputSampleRate.exchange(rate);
    if(previous>0.&&previous!=rate){
        timelineSample.store(std::llround(timelineSample.load()/previous*rate));
        projectTimelineSample.store(std::llround(projectTimelineSample.load()/previous*rate));
    }
    expectedBlockSamples.store(std::max(1, samplesPerBlockExpected));
}

void AudioEngine::releaseResources()
{
}

std::optional<double> AudioEngine::probeDuration(const juce::File& file)
{
    if (auto reader = std::unique_ptr<juce::AudioFormatReader>(formatManager.createReaderFor(file)))
        return static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
    return std::nullopt;
}

bool AudioEngine::setAuditionFile(const juce::File& file)
{
    auto reader = backend::openProjectReader(formatManager,file);
    if (reader == nullptr) return false;
    stop();
    {
        const juce::ScopedWriteLock guard(renderLock);
        auditionReader = std::move(reader);
        auditionScratch.setSize(juce::jlimit(1, 2, static_cast<int>(auditionReader->numChannels)), 2);
        // Only on the way in: swapping one audition file for another must not
        // overwrite the project position with an audition one.
        if (!auditionMode.exchange(true))
            projectTimelineSample.store(timelineSample.load());
    }
    timelineSample.store(0);
    sendChangeMessage();
    return true;
}

void AudioEngine::clearAuditionFile()
{
    // Focus and tool changes call this even during normal project playback.
    if(!auditionMode.load(std::memory_order_acquire))return;
    stop();
    {
        const juce::ScopedWriteLock guard(renderLock);
        auditionReader.reset();
        auditionScratch.setSize(0, 0);
        auditionMode.store(false);
    }
    // Back on the project's own timeline, standing where it was left.  Zeroing
    // it here sent the playhead to the beginning every time the sample editor
    // was closed, and the next zoom then dragged the whole view after it.
    timelineSample.store(projectTimelineSample.load());
    renderService.setPlaybackPosition(position());
    sendChangeMessage();
}

bool AudioEngine::clipsJoinAt(const ClipData& clip, const ClipData& neighbour,
                              bool asNext)
{
    if (clip.notes.empty()) return false;
    // Melodyne places the two elements of a pitch join exactly back to back,
    // so a seam that is not touching is not one of them however the notes are
    // marked.  Two milliseconds is the same tolerance the fades use.
    const auto overlap = asNext
        ? clip.startSeconds + clip.durationSeconds - neighbour.startSeconds
        : neighbour.startSeconds + neighbour.durationSeconds - clip.startSeconds;
    if (std::abs(overlap) > 0.002) return false;
    return asNext ? clip.notes.back().connectedToNext
                  : clip.notes.front().connectedToPrevious;
}

namespace
{
// One bucket per millisecond of the note, holding the extremes of the samples
// inside it.  A bucket is what a waveform is drawn from, and a millisecond is
// finer than any zoom this roll offers, so the peaks survive zooming in
// without the whole rendered buffer being kept around to be re-read.
UtauNoteWaveform measureNoteWaveform(const juce::AudioBuffer<float>& buffer,
                                     double sampleRate, double startInBuffer,
                                     double durationSeconds,
                                     const std::function<float(double)>& gainAt = {},
                                     double leadInSeconds = 0.0,
                                     const std::function<float(double)>& fadesAt = {})
{
    UtauNoteWaveform waveform;
    waveform.durationSeconds = durationSeconds;
    if (sampleRate <= 0.0 || durationSeconds <= 0.0 || buffer.getNumSamples() <= 0)
        return waveform;
    const auto buckets = std::max(1, static_cast<int>(std::ceil(durationSeconds * 1000.0)));
    waveform.minima.assign(static_cast<std::size_t>(buckets), 0.0f);
    waveform.maxima.assign(static_cast<std::size_t>(buckets), 0.0f);
    waveform.unshapedMinima.assign(static_cast<std::size_t>(buckets), 0.0f);
    waveform.unshapedMaxima.assign(static_cast<std::size_t>(buckets), 0.0f);
    const auto first = static_cast<juce::int64>(std::llround(startInBuffer * sampleRate));
    const auto samples = static_cast<juce::int64>(std::llround(durationSeconds * sampleRate));
    for (int bucket = 0; bucket < buckets; ++bucket)
    {
        const auto from = first + samples * bucket / buckets;
        const auto to = first + samples * (bucket + 1) / buckets;
        auto low = 0.0f;
        auto high = 0.0f;
        auto bareLow = 0.0f;
        auto bareHigh = 0.0f;
        for (auto index = std::max<juce::int64>(0, from);
             index < std::min<juce::int64>(to, buffer.getNumSamples()); ++index)
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            {
                const auto sample = buffer.getSample(channel, static_cast<int>(index));
                // Read where this sample is: the piece begins a lead-in before
                // the note, and both gains are measured from the note.
                const auto localSeconds = static_cast<double>(index) / sampleRate
                    - leadInSeconds;
                // The piece before the envelope, but with the fades the mix
                // puts on it regardless: what the envelope lane's line acts
                // on, which stops where the next note takes over.
                const auto bare = fadesAt ? sample * fadesAt(localSeconds) : sample;
                bareLow = std::min(bareLow, bare);
                bareHigh = std::max(bareHigh, bare);
                // And with everything, envelope included: what is heard of it.
                const auto value = gainAt ? sample * gainAt(localSeconds) : sample;
                low = std::min(low, value);
                high = std::max(high, value);
            }
        waveform.minima[static_cast<std::size_t>(bucket)] = low;
        waveform.maxima[static_cast<std::size_t>(bucket)] = high;
        waveform.unshapedMinima[static_cast<std::size_t>(bucket)] = bareLow;
        waveform.unshapedMaxima[static_cast<std::size_t>(bucket)] = bareHigh;
    }
    return waveform;
}
}

std::uint64_t AudioEngine::utauNoteRenderHash(const NoteData& note)
{
    return noteRenderHashImpl(note);
}

std::uint64_t AudioEngine::utauNoteAudioHash(const NoteData& note)
{
    // Bare preview peaks already contain the mixer ramps. A change of
    // automatic edge ownership changes those peaks, unlike a hand edit.
    auto hash = noteRenderHashImpl(note, false);
    for (const auto& point : note.amplitudeEnvelope)
        if (point.autoFade != backend::AutoFadeSide::none)
        {
            hash ^= static_cast<std::uint64_t>(std::llround(point.timeSeconds * 1.e6));
            hash = hash * 1099511628211ULL + static_cast<unsigned>(point.autoFade);
        }
    return hash;
}

std::uint64_t AudioEngine::utauNotePhonemeHash(const NoteData& note)
{
    // Envelope/FLAG edits do not change phoneme placement. Keep the editable
    // spans available while the asynchronous audio render catches up.
    NoteData timing;
    timing.label=note.label; timing.startSeconds=note.startSeconds;
    timing.durationSeconds=note.durationSeconds; timing.midiNote=note.midiNote;
    timing.cvvcBoundaries=note.cvvcBoundaries;
    timing.utauSplice=note.utauSplice;
    timing.utauConsonantVelocity=note.utauConsonantVelocity;
    timing.utauPreutteranceOverrideEnabled=note.utauPreutteranceOverrideEnabled;
    timing.utauPreutteranceSeconds=note.utauPreutteranceSeconds;
    timing.utauOverlapOverrideEnabled=note.utauOverlapOverrideEnabled;
    timing.utauOverlapSeconds=note.utauOverlapSeconds;
    timing.utauOto=note.utauOto; timing.utauStpSeconds=note.utauStpSeconds;
    return noteRenderHashImpl(timing, false);
}

std::uint64_t AudioEngine::utauPhonemeMixContextHash(const TrackData& track)
{
    auto hash = static_cast<std::uint64_t>(track.voicebankDirectory.getFullPathName().hashCode64());
    const auto add = [&](std::uint64_t value) { hash ^= value + 0x9e3779b97f4a7c15ULL + (hash<<6) + (hash>>2); };
    if (track.chineseCvvc) { add(164); add(track.cvvcCurveCrossfade); }
    add(static_cast<std::uint64_t>(track.outputEngine));
    add(static_cast<std::uint64_t>(track.utauConsonantVelocity));
    add(static_cast<std::uint64_t>(track.utauMode));
    add(static_cast<std::uint64_t>(track.chineseCvvc));
    add(static_cast<std::uint64_t>(track.outputResampler.getFullPathName().hashCode64()));
    for (const auto& clip : track.clips)
    {
        add(static_cast<std::uint64_t>(std::llround(clip.startSeconds*1000000)));
        for (const auto& note : clip.notes) add(utauNotePhonemeHash(note));
    }
    return hash;
}

std::vector<backend::UtauNoteRenderSpec> AudioEngine::utauRequestNotesForClip(
    const ProjectData& project, const juce::String& clipId)
{
    for (const auto& track : project.tracks) for (const auto& clip : track.clips)
        if (clip.id == clipId) return makeUtauRequest(clip, track, {}, project).notes;
    return {};
}

std::vector<backend::UtauNoteRenderSpec> AudioEngine::diagnosticUtauRequestNotes(
    const ProjectData& project, const juce::String& clipId,
    const std::vector<juce::String>& selection)
{
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId)
            {
                if (selection.empty()) return makeUtauRequest(clip, track, {}, project).notes;
                if (trackIsDiffSinger(track) || (track.chineseCvvc && track.utauMode == UtauMode::classic))
                {
                    auto context=clip;
                    for (auto& note:context.notes)
                        if (std::find(selection.begin(),selection.end(),note.id)==selection.end()) note.gain=0;
                    return makeUtauRequest(context,track,{},project).notes;
                }
                auto requestClip = clip;
                std::erase_if(requestClip.notes, [&selection](const auto& note)
                {
                    return std::find(selection.begin(), selection.end(), note.id)
                        == selection.end();
                });
                startRequestAtSelection(requestClip);
                return makeUtauRequest(requestClip, track, {}, project).notes;
            }
    return {};
}

backend::RequestedVoicebankFamily AudioEngine::diagnosticUtauRequestedFamily(
    const ProjectData& project, const juce::String& clipId)
{
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId) return makeUtauRequest(clip, track, {}, project).requestedFamily;
    return backend::RequestedVoicebankFamily::legacyAuto;
}

std::string AudioEngine::diagnosticUtauRenderKey(const ProjectData& project,
                                               const juce::String& clipId, UtauOutputEngine defaultEngine,
    const juce::File& resampler, const juce::File& wavtool)
{
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId) return renderKey(clip, track, {}, {}, resampler, {}, defaultEngine, wavtool, nullptr, &project.nativeConnections);
    return {};
}

std::shared_ptr<const std::vector<UtauNoteWaveform>>
    AudioEngine::utauNoteWaveforms() const
{
    const juce::ScopedLock guard(utauWaveformLock);
    return utauWaveformSnapshot;
}

void AudioEngine::expectWaveformDocument(std::uint64_t document)
{
    const juce::ScopedLock guard(utauWaveformLock);
    expectedWaveformDocument=document;
    utauWaveformSnapshot.reset();
    utauWaveformGeneration.fetch_add(1,std::memory_order_release);
}

void AudioEngine::refreshUtauWaveformSnapshot()
{
    std::uint64_t sourceDocument=0;
    auto collected = std::make_shared<std::vector<UtauNoteWaveform>>();
    std::unordered_map<std::string,size_t> positions;
    const auto append=[&](const std::shared_ptr<RenderedClip>& entry,bool current){
        if(!entry||!entry->ready.load(std::memory_order_acquire))return;
        const juce::ScopedLock sliceGuard(entry->sliceLock);
        for(const auto& wave:entry->utauWaveforms){
            const auto [it,added]=positions.emplace(wave.noteId.toStdString(),collected->size());
            if(added)collected->push_back(wave);else (*collected)[it->second]=wave;
            if(!current)(*collected)[it->second].diffSingerParameters.clear();
        }
    };
    {
        const juce::ScopedReadLock guard(renderLock);
        sourceDocument=publishedDocument;
        for (const auto& loaded : loadedClips)
        {
            if(loaded->diffSinger){
                const auto found=diffSingerPlaybackHistory.find(loaded->clip.id.toStdString());
                if(found!=diffSingerPlaybackHistory.end())for(const auto& entry:found->second.renders)append(entry,true);
                append(loaded->rendered,true);continue;
            }
            // The last render that was ready, which is the one being heard --
            // so an edit that has not finished rendering leaves the notes it
            // did not touch showing what they still sound like.
            const auto& entry = loaded->rendered != nullptr
                                && loaded->rendered->ready.load(std::memory_order_acquire)
                ? loaded->rendered : loaded->fallbackRendered;
            append(entry,entry==loaded->rendered);
        }
    }
    const juce::ScopedLock guard(utauWaveformLock);
    if(expectedWaveformDocument&&sourceDocument!=*expectedWaveformDocument)return;
    utauWaveformSnapshot = std::move(collected);
}

static std::uint64_t nativeClipWaveformHashPrepared(const ClipData& viewClip, const TrackData& track,
    const std::vector<NativeVirtualGroup>* virtualGroups,NativePreparationContext* preparation)
{
    const auto clip = nativeAudioPreviewClip(viewClip);
    juce::MemoryOutputStream stream;
    auto mark=prepKeyMark();
    if(prepDigestPitchContext())
    {
        stream.writeString("native-pitch-context-sha256-v1");
        stream.writeString(nativePitchContextIdentity(clip,track,preparation));
    }
    else
        writeNativePitchContext(stream, clip, track, preparation);
    if(track.pitchAlgorithm==PitchAlgorithm::mld5)
    {stream.writeString(backend::Mld5Renderer::implementationIdFor(track.mld5UseNativeGrid));stream.writeString("mld5-virtual-processed-owner-mix-v1");}
    if (track.pitchAlgorithm == PitchAlgorithm::psola) stream.writeString(backend::PsolaRenderer::implementationId);
    if (trackIsSpeech(track)) stream.writeString(backend::speechRendererId);
    if(track.pitchAlgorithm==PitchAlgorithm::mld3||track.pitchAlgorithm==PitchAlgorithm::mld3Smooth)
        stream.writeString("mld3-melodic-periodic-v1");
    prepKeyAdd(prepKeyProfile.wavePitch,mark);
    mark=prepKeyMark();
    writeMld5SourceSessionContext(stream,clip,track,preparation);
    prepKeyAdd(prepKeyProfile.waveSession,mark);
    mark=prepKeyMark();
    stream.writeString(track.id); stream.writeString(clip.sourceFile.getFullPathName());
    // Distance from this clip's pitch-group anchor, not an absolute position: a
    // pure horizontal move must not change the waveform identity. Historic mode
    // (HACHI_WAVE_IDENTITY_TRANSLATION=0) keeps writing clip.startSeconds.
    stream.writeDouble(identityRelativeSeconds(clip.startSeconds,
        trackShowsAllNativeRegions(track)?nativePitchGroupAnchor(clip,track,preparation):clip.startSeconds));
    stream.writeDouble(clip.sourceOffsetSeconds);
    stream.writeDouble(clip.sourceDurationSeconds); stream.writeDouble(clip.durationSeconds);
    stream.writeInt(static_cast<int>(track.pitchAlgorithm));
    if (!trackUsesVoicebankSynthesis(track) && track.referencePitchHz != 440.0) { stream.writeString("native-reference-pitch-v1"); stream.writeDouble(track.referencePitchHz); }
    stream.writeInt(static_cast<int>(track.stretchAlgorithm));
    stream.writeInt(static_cast<int>(track.renderOrder)); stream.writeBool(track.mergeContiguousSource); stream.writeBool(track.normalizeVolume);
    stream.writeBool(track.nsfSmoothPitchTransitions);
    stream.writeBool(track.nsfNoiseProtection);
    stream.writeBool(track.nsfHnsepEnabled);
    stream.writeInt64(static_cast<juce::int64>(clip.sourceTimeMap.size()));
    for(const auto& point:clip.sourceTimeMap)
    {stream.writeDouble(point.targetSeconds);stream.writeDouble(point.sourceSeconds);}
    stream.writeInt64(static_cast<juce::int64>(clip.notes.size()));
    for(const auto& note:clip.notes) writeNoteRenderFields(stream,note);
    prepKeyAdd(prepKeyProfile.waveBase,mark);
    mark=prepKeyMark();
    // Only groups that actually own one of this clip's notes affect its audio.
    if(virtualGroups!=nullptr)
        for(const auto& group:*virtualGroups)
        {
            if(group.trackId!=track.id)continue;
            const auto owns=std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& note)
            {return std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),note.id)!=group.orderedNoteIds.end();});
            // A disabled group contributes nothing to the audio, so it must
            // leave the original waveform identity byte-for-byte untouched.
            if(!owns||!group.enabled)continue;
            const auto writeGroup=[&](juce::MemoryOutputStream& stream)
            {
            stream.writeString(track.pitchAlgorithm==PitchAlgorithm::mld5
                ?"mld5-virtual-processed-owner-mix-v1":"native-source-assembly-v5");
            // Group audio/display depends on all selected physical owners and
            // inherited envelopes, whether assembled or individually processed.
            for(const auto& id:group.orderedNoteIds)
                for(const auto& parent:track.clips)for(const auto& note:parent.notes)if(note.id==id)
                {
                    const ClipData* owner=parent.parts.empty()?&parent:nullptr;
                    for(const auto& part:parent.parts)if(part.id==note.clipPartId)owner=&part;
                    if(!owner)continue;
                    stream.writeFloat(owner->gain);stream.writeDouble(owner->fadeInSeconds);stream.writeDouble(owner->fadeOutSeconds);
                    stream.writeDouble(owner->crossfadeInSeconds);stream.writeDouble(owner->crossfadeOutSeconds);
                    juce::ValueTree gain("AssemblyAuthorGain");writeClipGainEnvelope(gain,*owner);gain.writeToStream(stream);
                }
            writeNativeVirtualWaveformPeers(stream,track,group,[](auto& output,const auto& note,double origin){writeNoteRenderFields(output,note,true,origin);});
            stream.writeString(group.id);
            stream.writeBool(group.automaticPitch);stream.writeDouble(group.pitchDurationSeconds);
            if(group.sharedPitch)stream.writeString("shared-virtual-pitch-v1");
            if(group.pitchCurveEncoding!=1)stream.writeInt(group.pitchCurveEncoding);
            for(const auto& id:group.orderedNoteIds)stream.writeString(id);
            stream.writeDouble(group.pitchFromOffsetSeconds);stream.writeDouble(group.pitchToOffsetSeconds);
            if(!group.handoverWindows.empty())
            {
                stream.writeString("virtual-handover-windows-v1");stream.writeInt64(static_cast<juce::int64>(group.handoverWindows.size()));
                for(const auto& window:group.handoverWindows)
                {stream.writeString(window.leftNoteId);stream.writeString(window.rightNoteId);stream.writeDouble(window.fromOffsetSeconds);stream.writeDouble(window.toOffsetSeconds);}
            }
            for(const auto& hop:group.hopPitchCurves)
            {
                stream.writeString(hop.leftNoteId);stream.writeString(hop.rightNoteId);stream.writeInt(hop.pitchCurveEncoding);
                stream.writeDouble(hop.pitchFromOffsetSeconds);stream.writeDouble(hop.pitchToOffsetSeconds);
                for(const auto& point:hop.pitchCurve){stream.writeDouble(point.timeSeconds);stream.writeFloat(point.targetMidi);stream.writeInt(int(point.shape));stream.writeFloat(point.bezierX1);stream.writeFloat(point.bezierY1);stream.writeFloat(point.bezierX2);stream.writeFloat(point.bezierY2);stream.writeBool(point.highPrecisionBezier);}
            }
            for(const auto& point:group.pitchCurve)
            {
                stream.writeDouble(point.timeSeconds);stream.writeFloat(point.targetMidi);
                stream.writeInt(static_cast<int>(point.shape));
                stream.writeDouble(point.bezierX1);stream.writeDouble(point.bezierY1);
                stream.writeDouble(point.bezierX2);stream.writeDouble(point.bezierY2);stream.writeBool(point.highPrecisionBezier);
            }
            };
            if(preparation&&preparation->track==&track)
            {
                auto found=preparation->waveformGroups.find(&group);
                if(found==preparation->waveformGroups.end())
                {
                    juce::MemoryOutputStream encoded;writeGroup(encoded);
                    found=preparation->waveformGroups.emplace(&group,std::string(static_cast<const char*>(encoded.getData()),encoded.getDataSize())).first;
                    if(preparation->stats)++preparation->stats->groupSerializations;
                }
                else if(preparation->stats)++preparation->stats->groupHits;
                if(prepDigestWaveformGroups())
                    writeWaveformGroupIdentity(stream,*preparation,&group,found->second);
                else stream.write(found->second.data(),found->second.size());
            }
            else if(prepDigestWaveformGroups())
            {
                juce::MemoryOutputStream encoded;writeGroup(encoded);
                stream.writeString("virtual-group-sha256-v1");
                const auto hex=juce::SHA256(encoded.getData(),encoded.getDataSize()).toHexString().toStdString();
                stream.write(hex.data(),hex.size());
            }
            else writeGroup(stream);
        }
    prepKeyAdd(prepKeyProfile.waveGroups,mark);
    mark=prepKeyMark();
    std::uint64_t hash=1469598103934665603ull;
    const auto* bytes=static_cast<const unsigned char*>(stream.getData());
    for(std::size_t i=0;i<stream.getDataSize();++i){hash^=bytes[i];hash*=1099511628211ull;}
    prepKeyAdd(prepKeyProfile.waveHash,mark);
    if(prepKeyProfileOn())++prepKeyProfile.waveCalls;
    return hash;
}

void WaveformIdentityQueue::calculate(const TrackData& track,const std::vector<NativeVirtualGroup>& groups,bool expand,Callback deliver)
{
    const auto generation=epoch->load();
    auto calculateBatch=[expand](const auto& lane,const auto& routes,const auto& stale){
        NativePreparationContext context(lane);Result batch;
        const auto add=[&](const ClipData& clip){batch.push_back({clip.id,nativeClipWaveformHashPrepared(clip,lane,&routes,&context)});};
        for(const auto& clip:lane.clips)
        {
            if(stale())break;
            if(expand&&!clip.parts.empty())for(const auto& part:expandedClipParts(clip)){if(stale())break;add(part);}
            else add(clip);
        }
        return batch;
    };
    size_t owners=0;for(const auto& clip:track.clips)owners+=std::max<size_t>(1,clip.parts.size());
    if(owners<=8){deliver(calculateBatch(track,groups,[]{return false;}));return;}
    auto lane=std::make_shared<const TrackData>(track);
    auto routes=std::make_shared<const std::vector<NativeVirtualGroup>>(groups);
    worker.addJob([generation,token=epoch,lane,routes,calculateBatch,deliver=std::move(deliver)]{
        const auto stale=[&]{return token->load()!=generation;};
        if(stale())return;
        auto result=calculateBatch(*lane,*routes,stale);
        if(!stale())juce::MessageManager::callAsync([generation,token,deliver,result=std::move(result)]()mutable{
            if(token->load()==generation)deliver(std::move(result));
        });
    });
}

std::uint64_t AudioEngine::nativeClipWaveformHash(const ClipData& clip,const TrackData& track,
    const std::vector<NativeVirtualGroup>* groups)
{
    return nativeClipWaveformHashPrepared(clip,track,groups,nullptr);
}

juce::var AudioEngine::diagnosticNativePreparation(const TrackData& track,const std::vector<NativeVirtualGroup>& groups)
{
    NativePreparationStats stats;NativePreparationContext preparation(track,&stats);
    NativeAssemblyRequestCache assemblyRequests;
    juce::Array<juce::var> rows;bool equal=true;
    const auto digest=[](const juce::MemoryOutputStream& stream)
    {return juce::SHA256(stream.getData(),stream.getDataSize()).toHexString();};
    const auto lines=overlayNativeVirtualSingleLine(track,sharedPitchLines(track),groups);
    const auto envelopes=nativeSharedEnvelopes(track);
    for(const auto& clip:track.clips)
    {
        juce::MemoryOutputStream canonicalContext,cachedContext;
        writeNativePitchContext(canonicalContext,clip,track);
        writeNativePitchContext(cachedContext,clip,track,&preparation);
        const auto canonicalKey=renderKey(clip,track,{}, {}, {});
        const auto cachedKey=renderKey(clip,track,{}, {}, {}, {},UtauOutputEngine::resampler,{},nullptr,nullptr,&preparation);
        const auto canonicalHash=nativeClipWaveformHashPrepared(clip,track,&groups,nullptr);
        const auto cachedHash=nativeClipWaveformHashPrepared(clip,track,&groups,&preparation);
        // The reuse path copies the original prepared request before per-part
        // moves. Check all control vectors, not merely target-pitch finiteness.
        const auto original=makeRenderRequest(clip,track,{}, {},false,false,&lines,&envelopes);
        auto consumed=preparedAssemblyOwnerRequest(assemblyRequests,clip,track,{}, {},lines,envelopes,stats);
        auto movedSource=std::move(consumed.sourceMidi);juce::ignoreUnused(movedSource);
        const auto copied=preparedAssemblyOwnerRequest(assemblyRequests,clip,track,{}, {},lines,envelopes,stats);
        bool clock=original.timeMap.size()==copied.timeMap.size();
        for(std::size_t i=0;i<original.timeMap.size()&&clock;++i)
            clock=original.timeMap[i].targetSeconds==copied.timeMap[i].targetSeconds&&original.timeMap[i].sourceSeconds==copied.timeMap[i].sourceSeconds;
        const bool frames=clock&&original.framePeriodMs==copied.framePeriodMs&&original.sourceOffsetSeconds==copied.sourceOffsetSeconds
            &&original.targetDurationSeconds==copied.targetDurationSeconds&&original.sourceMidi==copied.sourceMidi&&original.targetMidi==copied.targetMidi
            &&original.noteGain==copied.noteGain&&original.formantSemitones==copied.formantSemitones
            &&original.tension==copied.tension&&original.breath==copied.breath&&original.robustPitchCurve==copied.robustPitchCurve
            &&original.mld5SourceMidiHint==copied.mld5SourceMidiHint&&original.mld5TargetMidiIntent==copied.mld5TargetMidiIntent;
        juce::MemoryOutputStream sourceFrames,targetFrames;
        for(const auto value:copied.sourceMidi)sourceFrames.writeFloat(value);
        for(const auto value:copied.targetMidi)targetFrames.writeFloat(value);
        const bool matches=canonicalContext.getMemoryBlock()==cachedContext.getMemoryBlock()
            &&canonicalKey==cachedKey&&canonicalHash==cachedHash&&frames;equal&=matches;
        juce::DynamicObject::Ptr row=new juce::DynamicObject;
        row->setProperty("clip",clip.id);row->setProperty("equal",matches);row->setProperty("frames_equal",frames);
        row->setProperty("context_sha",digest(cachedContext));
        row->setProperty("key_sha",juce::SHA256(cachedKey.data(),cachedKey.size()).toHexString());
        row->setProperty("waveform_hash",juce::String(static_cast<juce::int64>(cachedHash)));
        row->setProperty("source_frames_sha",digest(sourceFrames));row->setProperty("target_frames_sha",digest(targetFrames));
        rows.add(juce::var(row.get()));
    }
    juce::DynamicObject::Ptr result=new juce::DynamicObject;result->setProperty("all_equal",equal);result->setProperty("rows",juce::var(rows));
    result->setProperty("expanded_parents",static_cast<int>(stats.expandedParents));
    result->setProperty("pitch_serializations",static_cast<int>(stats.pitchSerializations));result->setProperty("pitch_reuses",static_cast<int>(stats.pitchHits));
    result->setProperty("group_serializations",static_cast<int>(stats.groupSerializations));result->setProperty("group_reuses",static_cast<int>(stats.groupHits));
    result->setProperty("assembly_request_builds",static_cast<int>(stats.assemblyRequestBuilds));result->setProperty("assembly_request_reuses",static_cast<int>(stats.assemblyRequestHits));
    return juce::var(result.get());
}

std::shared_ptr<const std::vector<NativeRenderedWaveform>> AudioEngine::nativeClipWaveforms() const
{
    const juce::ScopedLock guard(nativeWaveformLock);return nativeWaveformSnapshot;
}

bool AudioEngine::nativeWaveformRefreshIncremental()
{
    static const bool enabled=[]
    {
        const auto value=juce::SystemStats::getEnvironmentVariable("HACHI_NATIVE_WAVE_REFRESH",{});
        return !(value=="0"||value.equalsIgnoreCase("false")||value=="off");
    }();
    return enabled;
}

double AudioEngine::nativeWaveformRefreshBudgetMs()
{
    static const double budget=[]
    {
        const auto ms=juce::SystemStats::getEnvironmentVariable(
            "HACHI_NATIVE_WAVE_REFRESH_BUDGET_MS",{}).getDoubleValue();
        return std::isfinite(ms)&&ms>0.0?std::clamp(ms,1.0,40.0):2.0;
    }();
    return budget;
}

double AudioEngine::nativeWaveformPublishIntervalMs()
{
    // Publishing builds a new immutable vector (the roll and the timeline swap
    // a shared_ptr) and makes both repaint, so it is worth coalescing: the
    // measurement keeps landing every tick, the picture follows at ~15 Hz.
    static const double interval=[]
    {
        const auto ms=juce::SystemStats::getEnvironmentVariable(
            "HACHI_NATIVE_WAVE_PUBLISH_MS",{}).getDoubleValue();
        return std::isfinite(ms)&&ms>0.0?std::clamp(ms,0.0,500.0):66.0;
    }();
    return interval;
}

namespace
{
// Content digest of a published clip-waveform snapshot. Used to prove the
// sliced rebuild produces exactly the peaks the one-shot rebuild produced: the
// two paths must print the same value for the same project.
juce::String nativeWaveformSnapshotDigest(const std::vector<NativeRenderedWaveform>& waveforms)
{
    std::uint64_t hash=1469598103934665603ull;
    const auto mix=[&hash](const void* data,std::size_t bytes)
    {
        const auto* bytesIn=static_cast<const unsigned char*>(data);
        for(std::size_t i=0;i<bytes;++i){hash^=bytesIn[i];hash*=1099511628211ull;}
    };
    const auto mixValue=[&mix](const auto& value){mix(&value,sizeof(value));};
    for(const auto& waveform:waveforms)
    {
        mixValue(waveform.audioHash);
        if(!waveform.peaks){const int missing=-1;mixValue(missing);continue;}
        const auto& peaks=*waveform.peaks;
        const auto applied=peaks.virtualContributionsApplied?1:0;
        mixValue(peaks.sampleCount);mixValue(peaks.sampleRate);mixValue(applied);
        const auto count=std::min(peaks.minima.size(),peaks.maxima.size());
        for(std::size_t i=0;i<count;++i){mixValue(peaks.minima[i]);mixValue(peaks.maxima[i]);}
    }
    return juce::String::toHexString(static_cast<juce::int64>(hash));
}
}

void AudioEngine::refreshNativeWaveforms()
{
    if(!nativeWaveformRefreshIncremental()){refreshNativeWaveformsLegacy();return;}
    const auto generation=nativeWaveformGeneration->load(std::memory_order_acquire);
    const auto working=nativeWaveformJob!=nullptr;
    if(!working&&generation==nativeWaveformSnapshotGeneration)return;
    if(!working||nativeWaveformJob->generation!=generation)
    {
        // A new render landed (or the job was for an older one): the work it
        // had queued is no longer what the song shows.
        beginNativeWaveformRefresh(generation);
        if(!nativeWaveformJob)return; // the capture itself found nothing to do
    }
    const auto complete=advanceNativeWaveformRefresh(nativeWaveformRefreshBudgetMs());
    // The tick never walks a clip's samples: it spends a bounded slice and the
    // publication is a shared_ptr swap. Nothing here can freeze the window.
    if(nativeWaveformJob)
    {
        const auto& job=*nativeWaveformJob;
        const auto now=juce::Time::getMillisecondCounterHiRes();
        // Nothing is republished until a measurement actually lands, and then
        // at most every publish interval: an idle tick keeps the same pointer.
        const auto due=job.settled>job.publishedSettled
            &&now-job.lastPublishMs>=nativeWaveformPublishIntervalMs();
        if(complete||due) publishNativeWaveformRefresh(complete);
    }
    if(complete)
    {
        nativeWaveformSnapshotGeneration=generation;
        nativeWaveformPending.store(false,std::memory_order_release);
        nativeWaveformJob.reset();
    }
}

void AudioEngine::prioritiseNativeWaveformRefresh(double fromSeconds,double toSeconds)
{
    if(!std::isfinite(fromSeconds)||!std::isfinite(toSeconds)||toSeconds<=fromSeconds)return;
    if(nativeWaveformPriorityRange.first==fromSeconds&&nativeWaveformPriorityRange.second==toSeconds)return;
    nativeWaveformPriorityRange={fromSeconds,toSeconds};
    if(!nativeWaveformJob)return;
    // Reorder only what has not been measured yet. Changing the order never
    // changes what is measured or the published order, only when.
    auto& job=*nativeWaveformJob;
    auto& items=job.items;
    const auto visible=[&](std::size_t index)
    {
        const auto& item=items[index];
        return item.clipStart<toSeconds&&item.clipStart+item.durationSeconds>fromSeconds;
    };
    std::stable_partition(job.work.begin()+std::min(job.workIndex,job.work.size()),job.work.end(),
        [&](std::size_t index){return visible(index);});
}

bool AudioEngine::nativeWaveformRefreshPending() const
{
    return nativeWaveformPending.load(std::memory_order_acquire);
}

AudioEngine::NativeWaveformRefreshStatus AudioEngine::nativeWaveformRefreshStatus() const
{
    NativeWaveformRefreshStatus status;
    status.pending = nativeWaveformPending.load(std::memory_order_acquire);
    // The job is advanced by the window's timer, so this reads it from that
    // same (message) thread; nothing here is touched by a render worker.
    if (nativeWaveformJob != nullptr)
    {
        const auto& job = *nativeWaveformJob;
        status.pending = true;
        status.settled = job.settled;
        status.total = static_cast<int>(job.items.size());
        status.slices = job.slices;
        status.maxSliceMs = job.maxSliceMs;
        if (job.startedMs > 0.0)
            status.elapsedMs = juce::Time::getMillisecondCounterHiRes() - job.startedMs;
    }
    return status;
}

void AudioEngine::beginNativeWaveformRefresh(std::uint64_t generation)
{
    auto job=std::make_unique<NativeWaveformRefreshJob>();
    job->generation=generation;
    {
        const juce::ScopedLock guard(nativeWaveformLock);
        if(nativeWaveformSnapshot) job->previous=*nativeWaveformSnapshot;
    }
    const auto [fromSeconds,toSeconds]=nativeWaveformPriorityRange;
    const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_WAVE_REFRESH_TRACE",{});
    int clipsSeen=0,clipsSkipped=0,clipsPlain=0,clipsWaiting=0,clipsComputed=0,clipsFromCache=0;
    long long plainSamples=0;
    int maxClipSamples=0;double maxClipMs=0.0;juce::String slowestClip;
    const auto captureStart=juce::Time::getMillisecondCounterHiRes();
    {
        const juce::ScopedReadLock guard(renderLock);
        std::unordered_map<std::string,std::pair<std::shared_ptr<RenderedClip>,double>> assemblies;
        assemblies.reserve(loadedClips.size());
        for(const auto& loaded:loadedClips)
            assemblies.emplace(loaded->clip.id.toStdString(),std::make_pair(loaded->rendered,loaded->clip.startSeconds));
        job->items.reserve(loadedClips.size());
        for(std::size_t order=0;order<loadedClips.size();++order)
        {
            auto& loaded=*loadedClips[order];
            ++clipsSeen;
            const auto& entry=loaded.rendered;
            // Old fallback audio may still be heard while rebuilding. It is
            // never labelled as the new render in the tuning editor.
            if(loaded.nativeWaveformHash==0||!entry||!entry->ready.load(std::memory_order_acquire)
                ||!entry->nativePeaks){++clipsSkipped;continue;}
            NativeWaveformRefreshJob::Item item;
            item.hash=loaded.nativeWaveformHash;
            item.order=order;
            item.clipStart=loaded.clip.startSeconds;
            item.durationSeconds=loaded.clip.durationSeconds;
            item.entry=entry;
            item.visible=item.clipStart<toSeconds&&item.clipStart+item.durationSeconds>fromSeconds;
            if(loaded.virtualBindings.empty())
            {
                // No route weight to apply: the decoder's own peaks are it.
                ++clipsPlain;
                plainSamples+=entry->buffer.getNumSamples();
                item.peaks=entry->nativePeaks;
                item.ready=true;
                job->items.push_back(std::move(item));
                continue;
            }
            // Display the same render route the callback consumes. Assembly
            // members wait for the one decoder; MLD5 owner-mix members already
            // have their own real processed output and must not wait for a
            // nonexistent synthetic assembly.
            item.bindings=loaded.virtualBindings;
            item.assembly.resize(item.bindings.size());
            bool assembledReady=true;
            for(std::size_t i=0;i<item.bindings.size();++i)
            {
                const auto& binding=item.bindings[i];
                if(binding.route==NativeVirtualRoute::processedOwnerMix)
                {
                    if(binding.incoming&&!binding.incoming->ready.load(std::memory_order_acquire)){assembledReady=false;break;}
                    continue;
                }
                const auto id="__virtual-source-assembly/"+binding.plan->members.front().noteId;
                const auto output=assemblies.find(id.toStdString());
                if(output==assemblies.end()||!output->second.first
                    ||!output->second.first->ready.load(std::memory_order_acquire)){assembledReady=false;break;}
                item.assembly[i]={output->second.first,output->second.second};
            }
            if(!assembledReady){++clipsWaiting;continue;}
            item.trial=loaded.handoverTrial;
            if(loaded.contributionPeaksEntry!=entry.get()||!loaded.contributionPeaks)
            {
                loaded.contributionPeaks.reset();
                if(const auto cached=contributionPeakCache.find(loaded.nativeWaveformHash);
                   cached!=contributionPeakCache.end()&&cached->second.entry.lock()==entry)
                    loaded.contributionPeaks=cached->second.peaks.lock();
                if(loaded.contributionPeaks) ++clipsFromCache;
                else
                {
                    ++clipsComputed;
                    // Do not mark an unfinished measurement as cached. A new
                    // render generation may supersede this slice before publication.
                    loaded.contributionPeaksEntry=nullptr;
                    job->work.push_back(job->items.size());
                    if(entry->buffer.getNumSamples()>maxClipSamples)
                    {maxClipSamples=entry->buffer.getNumSamples();slowestClip=loaded.clip.id;}
                    job->items.push_back(std::move(item));
                    continue;
                }
                loaded.contributionPeaksEntry=entry.get();
            }
            if(!loaded.contributionPeaks){++clipsSkipped;continue;}
            item.peaks=loaded.contributionPeaks;
            item.ready=true;
            job->items.push_back(std::move(item));
        }
    }
    if(job->work.empty())
    {
        // Everything was already measured (cache or the same entry as last
        // time): publish the same snapshot the one-shot rebuild would, once.
        std::vector<NativeRenderedWaveform> collected;
        collected.reserve(job->items.size());
        for(const auto& item:job->items) collected.push_back({item.hash,item.peaks});
        const auto digest=tracePath.isNotEmpty()?nativeWaveformSnapshotDigest(collected):juce::String{};
        {
            const juce::ScopedLock guard(nativeWaveformLock);
            nativeWaveformSnapshot=std::make_shared<const std::vector<NativeRenderedWaveform>>(std::move(collected));
        }
        // Judged done, so a later tick with the same generation does nothing.
        nativeWaveformSnapshotGeneration=generation;
        nativeWaveformPending.store(false,std::memory_order_release);
        nativeWaveformJob.reset();
        if(tracePath.isNotEmpty())
            juce::File(tracePath).appendText("wave-refresh gen="+juce::String(static_cast<juce::int64>(generation))
                +" total_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-captureStart,3)
                +" clips="+juce::String(clipsSeen)+" plain="+juce::String(clipsPlain)
                +" waiting="+juce::String(clipsWaiting)+" skipped="+juce::String(clipsSkipped)
                +" computed=0 cached="+juce::String(clipsFromCache)
                +" plain_samples="+juce::String(plainSamples)+" mix_samples=0 assembly_samples=0"
                +" plain_ms=0.000 mix_ms=0.000 assembly_ms=0.000 peaks_ms=0.000"
                +" slowest_clip= slowest_samples=0 slowest_ms=0.000"
                +" sliced=1 slices=0 capture_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-captureStart,3)
                +" compute_ms=0.000 max_slice_ms=0.000 publish_ms=0.000 publishes=0"
                +" peaks_digest="+digest+"\n");
        return;
    }
    // Visible clips first: the user is looking at them now.
    std::stable_partition(job->work.begin(),job->work.end(),[&](std::size_t index){return job->items[index].visible;});
    for(const auto& item:job->items) if(item.ready) ++job->settled;
    job->computed=clipsComputed;
    job->cached=clipsFromCache;
    job->plain=clipsPlain;
    job->waiting=clipsWaiting;
    job->skipped=clipsSkipped;
    job->clipsSeen=clipsSeen;
    job->plainSamples=plainSamples;
    job->maxClipSamples=maxClipSamples;
    job->slowestClip=slowestClip;
    job->captureMs=juce::Time::getMillisecondCounterHiRes()-captureStart;
    job->startedMs=juce::Time::getMillisecondCounterHiRes();
    nativeWaveformPending.store(true,std::memory_order_release);
    nativeWaveformJob=std::move(job);
}

bool AudioEngine::advanceNativeWaveformRefresh(double budgetMs)
{
    if(!nativeWaveformJob)return true;
    auto& job=*nativeWaveformJob;
    const auto deadline=juce::Time::getMillisecondCounterHiRes()+budgetMs;
    const auto sliceStart=juce::Time::getMillisecondCounterHiRes();
    // The probe is rebuilt only when the loop moves to another clip; the route
    // weight functions then see exactly the fields the LoadedClip had.
    LoadedClip probe;
    const void* probeOwner=nullptr;
    const auto context=VirtualContributionContext::fromEnvironment();
    while(job.workIndex<job.work.size())
    {
        auto& item=job.items[job.work[job.workIndex]];
        if(item.ready){++job.workIndex;continue;}
        const auto& buffer=item.entry->buffer;
        const auto sampleRate=item.entry->sampleRate;
        const auto samples=buffer.getNumSamples();
        const auto channels=buffer.getNumChannels();
        if(!item.started)
        {
            item.started=true;
            if(sampleRate<=0.0||samples<=0)
            {
                // Same answer measureWeightedNativeRenderedPeaks gives for an
                // empty buffer: a default peaks object, not a weighted one.
                item.peaks=std::make_shared<const NativeRenderedPeaks>();
                item.ready=true;++job.workIndex;continue;
            }
            auto peaks=std::make_shared<NativeRenderedPeaks>();
            peaks->sampleRate=sampleRate;
            peaks->sampleCount=samples;
            peaks->virtualContributionsApplied=true;
            const auto buckets=(samples+NativeRenderedPeaks::samplesPerBucket-1)
                /NativeRenderedPeaks::samplesPerBucket;
            peaks->minima.assign(static_cast<std::size_t>(buckets),0.0f);
            peaks->maxima.assign(static_cast<std::size_t>(buckets),0.0f);
            item.build=peaks;
        }
        if(probeOwner!=&item)
        {
            probeOwner=&item;
            probe.clip.startSeconds=item.clipStart;
            probe.virtualBindings=item.bindings;
            probe.handoverTrial=item.trial;
            probe.rendered=item.entry;
        }
        const auto origin=item.clipStart+item.entry->timelineOffsetSeconds;
        const auto originSamples=origin*sampleRate;
        const bool onGrid=std::isfinite(originSamples)&&std::abs(originSamples-std::round(originSamples))<1.e-7;
        auto& minima=item.build->minima;
        auto& maxima=item.build->maxima;
        int sample=item.cursor;
        bool yielding=false;
        while(sample<samples)
        {
            // Bounded slices: the deadline is checked in blocks, never per
            // sample, so the check itself stays invisible.
            const auto blockEnd=std::min(samples,sample+1024);
            for(;sample<blockEnd;++sample)
            {
                const auto absolute=onGrid?(std::round(originSamples)+sample)/sampleRate
                                           :origin+sample/sampleRate;
                const auto local=absolute-item.clipStart;
                const auto* binding=virtualBindingAt(probe,local,absolute);
                const auto bucket=static_cast<std::size_t>(sample)/NativeRenderedPeaks::samplesPerBucket;
                auto& minimum=minima[bucket];
                auto& maximum=maxima[bucket];
                if(!binding)
                {
                    for(int channel=0;channel<channels;++channel)
                    {
                        const auto value=buffer.getSample(channel,sample);
                        minimum=std::min(minimum,value);
                        maximum=std::max(maximum,value);
                    }
                    continue;
                }
                if(binding->route==NativeVirtualRoute::processedOwnerMix)
                {
                    ++job.mixSamples;
                    const auto weight=virtualContribution(probe,local,absolute,context);
                    for(int channel=0;channel<channels;++channel)
                    {
                        const auto value=buffer.getSample(channel,sample)*weight;
                        minimum=std::min(minimum,value);
                        maximum=std::max(maximum,value);
                    }
                    continue;
                }
                ++job.assemblySamples;
                const auto bindingIndex=static_cast<std::size_t>(binding-probe.virtualBindings.data());
                const auto& assembly=item.assembly[bindingIndex];
                if(!assembly.output)continue;
                const auto& assembled=*assembly.output;
                const auto position=(absolute-assembly.startSeconds)*assembled.sampleRate;
                float partition=0,total=0;
                for(std::size_t i=0;i<binding->plan->members.size();++i)
                {
                    const auto weight=float(nativeVirtualMemberContribution(*binding->plan,i,absolute));
                    total+=weight;
                    if(i==binding->member)partition=weight;
                }
                partition=total>1.e-9f?partition/total:0.f; // display-only shares sum to one
                for(int channel=0;channel<channels;++channel)
                {
                    float value=0;
                    if(position>=0&&position<assembled.buffer.getNumSamples())
                    {
                        const auto a=int(position),b=std::min(a+1,assembled.buffer.getNumSamples()-1);
                        const auto c=std::min(channel,assembled.buffer.getNumChannels()-1);
                        value=std::lerp(assembled.buffer.getSample(c,a),assembled.buffer.getSample(c,b),float(position-a));
                    }
                    const auto weighted=value*partition;
                    minimum=std::min(minimum,weighted);
                    maximum=std::max(maximum,weighted);
                }
            }
            if(juce::Time::getMillisecondCounterHiRes()>deadline){yielding=true;break;}
        }
        item.cursor=sample;
        if(yielding) break;
        item.cursor=samples;
        item.peaks=item.build;
        item.build.reset();
        item.ready=true;
        ++job.settled;
        job.measuredSamples+=samples;
        ++job.workIndex;
    }
    const auto now=juce::Time::getMillisecondCounterHiRes();
    job.lastSliceMs=now-sliceStart;
    job.maxSliceMs=std::max(job.maxSliceMs,job.lastSliceMs);
    ++job.slices;
    job.computeMs+=job.lastSliceMs;
    return job.workIndex>=job.work.size();
}

void AudioEngine::publishNativeWaveformRefresh(bool complete)
{
    if(!nativeWaveformJob)return;
    auto& job=*nativeWaveformJob;
    const auto publishStart=juce::Time::getMillisecondCounterHiRes();
    {
        // Adopt the new peaks into the clips the job actually measured, so a
        // later refresh of the same render reuses them instead of remeasuring.
        // Guarded by the entry identity: a snapshot swapped underneath this job
        // carries a new generation and never reaches here.
        const juce::ScopedReadLock guard(renderLock);
        for(auto& item:job.items)
        {
            if(!item.peaks||item.writtenBack)continue;
            if(item.order<loadedClips.size())
            {
                auto& loaded=*loadedClips[item.order];
                if(loaded.rendered.get()==item.entry.get())
                {
                    loaded.contributionPeaks=item.peaks;
                    loaded.contributionPeaksEntry=item.entry.get();
                    contributionPeakCache[item.hash]={item.entry,item.peaks};
                }
            }
            item.writtenBack=true;
        }
    }
    std::vector<NativeRenderedWaveform> collected;
    collected.reserve(job.items.size()+job.previous.size());
    std::unordered_set<std::uint64_t> published;
    for(const auto& item:job.items)
        if(item.peaks){collected.push_back({item.hash,item.peaks});published.insert(item.hash);}
    if(!complete)
    {
        // Clips this slice has not remeasured keep their previous entry under
        // their previous identity: nothing is ever drawn from the new hash with
        // the old PCM.
        for(const auto& previous:job.previous)
            if(previous.peaks&&published.insert(previous.audioHash).second)
                collected.push_back(previous);
    }
    {
        const juce::ScopedLock guard(nativeWaveformLock);
        nativeWaveformSnapshot=std::make_shared<const std::vector<NativeRenderedWaveform>>(std::move(collected));
    }
    job.publishedOnce=true;
    job.publishedSettled=job.settled;
    ++job.publishes;
    job.lastPublishMs=juce::Time::getMillisecondCounterHiRes();
    job.publishMs+=job.lastPublishMs-publishStart;
    if(!complete)return;
    std::erase_if(contributionPeakCache,[](const auto& item){
        return item.second.entry.expired()||item.second.peaks.expired();});
    const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_WAVE_REFRESH_TRACE",{});
    if(tracePath.isEmpty())return;
    std::vector<NativeRenderedWaveform> digestSource;
    digestSource.reserve(job.items.size());
    for(const auto& item:job.items) digestSource.push_back({item.hash,item.peaks});
    juce::File(tracePath).appendText("wave-refresh gen="+juce::String(static_cast<juce::int64>(job.generation))
        +" total_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-job.startedMs+job.captureMs,3)
        +" clips="+juce::String(job.clipsSeen)+" plain="+juce::String(job.plain)
        +" waiting="+juce::String(job.waiting)+" skipped="+juce::String(job.skipped)
        +" computed="+juce::String(job.computed)+" cached="+juce::String(job.cached)
        +" plain_samples="+juce::String(job.plainSamples)+" mix_samples="+juce::String(job.mixSamples)
        +" assembly_samples="+juce::String(job.assemblySamples)
        +" plain_ms=0.000 mix_ms="+juce::String(job.computeMs,3)+" assembly_ms=0.000 peaks_ms=0.000"
        +" slowest_clip="+job.slowestClip+" slowest_samples="+juce::String(job.maxClipSamples)
        +" slowest_ms=0.000"
        +" sliced=1 slices="+juce::String(job.slices)
        +" capture_ms="+juce::String(job.captureMs,3)
        +" compute_ms="+juce::String(job.computeMs,3)
        +" max_slice_ms="+juce::String(job.maxSliceMs,3)
        +" publish_ms="+juce::String(job.publishMs,3)
        +" publishes="+juce::String(job.publishes)
        +" peaks_digest="+nativeWaveformSnapshotDigest(digestSource)+"\n");
}

void AudioEngine::refreshNativeWaveformsLegacy()
{
    const auto generation=nativeWaveformGeneration->load(std::memory_order_acquire);
    if(generation==nativeWaveformSnapshotGeneration)return;
    nativeWaveformSnapshotGeneration=generation;
    // Diagnostic-only attribution of this refresh (HACHI_WAVE_REFRESH_TRACE).
    // Every mark is a clock read and two counters per 4096 samples; with the
    // gate off the loop below is the historic one.
    const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_WAVE_REFRESH_TRACE",{});
    const auto trace=tracePath.isNotEmpty();
    const auto refreshStart=juce::Time::getMillisecondCounterHiRes();
    double plainMs=0.0,mixMs=0.0,assemblyMs=0.0,peaksMs=0.0,maxClipMs=0.0;
    long long plainSamples=0,mixSamples=0,assemblySamples=0;
    int clipsSeen=0,clipsSkipped=0,clipsPlain=0,clipsWaiting=0,clipsComputed=0,clipsFromCache=0;
    int maxClipSamples=0;juce::String slowestClip;
    auto collected=std::make_shared<std::vector<NativeRenderedWaveform>>();
    {
        const juce::ScopedReadLock guard(renderLock);
        for(const auto& loaded:loadedClips)
        {
            // Old fallback audio may still be heard while rebuilding. It is
            // never labelled as the new render in the tuning editor.
            ++clipsSeen;
            const auto& entry=loaded->rendered;
            if(loaded->nativeWaveformHash==0||!entry||!entry->ready.load(std::memory_order_acquire)
                ||!entry->nativePeaks){++clipsSkipped;continue;}
            if(loaded->virtualBindings.empty()){++clipsPlain;plainSamples+=entry->buffer.getNumSamples();collected->push_back({loaded->nativeWaveformHash,entry->nativePeaks});continue;}
            // Display the same render route the callback consumes. Assembly
            // members wait for the one decoder; MLD5 owner-mix members already
            // have their own real processed output and must not wait for a
            // nonexistent synthetic assembly.
            bool assembledReady=true;
            for(const auto& binding:loaded->virtualBindings)
            {
                if(binding.route==NativeVirtualRoute::processedOwnerMix)
                {
                    if(binding.incoming&&!binding.incoming->ready.load(std::memory_order_acquire)){assembledReady=false;break;}
                    continue;
                }
                const auto id="__virtual-source-assembly/"+binding.plan->members.front().noteId;
                const auto output=std::find_if(loadedClips.begin(),loadedClips.end(),[&](const auto& value){return value->clip.id==id;});
                if(output==loadedClips.end()||!(*output)->rendered||!(*output)->rendered->ready.load(std::memory_order_acquire)){assembledReady=false;break;}
            }
            if(!assembledReady){++clipsWaiting;continue;}
            if(loaded->contributionPeaksEntry!=entry.get())
            {
                const auto clipStartMs=juce::Time::getMillisecondCounterHiRes();
                loaded->contributionPeaks.reset();
                if(const auto cached=contributionPeakCache.find(loaded->nativeWaveformHash);cached!=contributionPeakCache.end()&&cached->second.entry.lock()==entry)
                    loaded->contributionPeaks=cached->second.peaks.lock();
                if(!loaded->contributionPeaks)
                {
                ++clipsComputed;
                const auto origin=loaded->clip.startSeconds+entry->timelineOffsetSeconds;
                const auto originSamples=origin*entry->sampleRate;
                const bool onGrid=std::isfinite(originSamples)&&std::abs(originSamples-std::round(originSamples))<1.e-7;
                auto composite=entry->buffer;
                int branch=0;double branchBegin=trace?juce::Time::getMillisecondCounterHiRes():0.0;
                const auto rollBranch=[&](int next)
                {
                    if(!trace||next==branch)return;
                    const auto now=juce::Time::getMillisecondCounterHiRes();
                    if(branch==0)plainMs+=now-branchBegin;else if(branch==1)mixMs+=now-branchBegin;else assemblyMs+=now-branchBegin;
                    branch=next;branchBegin=now;
                };
                for(int sample=0;sample<composite.getNumSamples();++sample)
                {
                    const auto absolute=onGrid?(std::round(originSamples)+sample)/entry->sampleRate:origin+sample/entry->sampleRate;
                    const auto local=absolute-loaded->clip.startSeconds;
                    const auto* binding=virtualBindingAt(*loaded,local,absolute);if(!binding)continue;
                    if(binding->route==NativeVirtualRoute::processedOwnerMix)
                    {
                        ++mixSamples;
                        if(trace)rollBranch(1);
                        const auto weight=virtualContribution(*loaded,local,absolute);
                        for(int ch=0;ch<composite.getNumChannels();++ch)
                            composite.setSample(ch,sample,composite.getSample(ch,sample)*weight);
                        continue;
                    }
                    ++assemblySamples;
                    if(trace)rollBranch(2);
                    const auto id="__virtual-source-assembly/"+binding->plan->members.front().noteId;
                    const auto output=std::find_if(loadedClips.begin(),loadedClips.end(),[&](const auto& value){return value->clip.id==id;});
                    const auto& assembled=*(*output)->rendered;
                    const auto position=(absolute-(*output)->clip.startSeconds)*assembled.sampleRate;
                    float partition=0,total=0;
                    for(std::size_t i=0;i<binding->plan->members.size();++i)
                    {
                        const auto weight=float(nativeVirtualMemberContribution(*binding->plan,i,absolute));total+=weight;
                        if(i==binding->member)partition=weight;
                    }
                    partition=total>1.e-9f?partition/total:0.f; // display-only shares sum to one
                    for(int ch=0;ch<composite.getNumChannels();++ch)
                    {
                        float value=0;
                        if(position>=0&&position<assembled.buffer.getNumSamples())
                        {
                            const auto a=int(position),b=std::min(a+1,assembled.buffer.getNumSamples()-1);
                            const auto c=std::min(ch,assembled.buffer.getNumChannels()-1);
                            value=std::lerp(assembled.buffer.getSample(c,a),assembled.buffer.getSample(c,b),float(position-a));
                        }
                        composite.setSample(ch,sample,value*partition);
                    }
                }
                if(trace)
                {
                    const auto now=juce::Time::getMillisecondCounterHiRes();
                    if(branch==0)plainMs+=now-branchBegin;else if(branch==1)mixMs+=now-branchBegin;else assemblyMs+=now-branchBegin;
                }
                const auto peaksBegin=juce::Time::getMillisecondCounterHiRes();
                loaded->contributionPeaks=measureWeightedNativeRenderedPeaks(composite,entry->sampleRate,[](int){return 1.f;},true);
                peaksMs+=juce::Time::getMillisecondCounterHiRes()-peaksBegin;
                if(trace)
                {
                    const auto clipMs=juce::Time::getMillisecondCounterHiRes()-clipStartMs;
                    if(clipMs>maxClipMs){maxClipMs=clipMs;maxClipSamples=composite.getNumSamples();slowestClip=loaded->clip.id;}
                }
                contributionPeakCache[loaded->nativeWaveformHash]={entry,loaded->contributionPeaks};
                }
                else ++clipsFromCache;
                loaded->contributionPeaksEntry=entry.get();
            }
            collected->push_back({loaded->nativeWaveformHash,loaded->contributionPeaks});
        }
    }
    std::erase_if(contributionPeakCache,[](const auto& item){return item.second.entry.expired()||item.second.peaks.expired();});
    // Same digest the sliced path prints, so the two rebuilds can be compared.
    // Trace-only, so the historic path below stays exactly as expensive as it was.
    const auto tracing=trace&&tracePath.isNotEmpty();
    const auto digest=tracing?nativeWaveformSnapshotDigest(*collected):juce::String{};
    const auto elapsedMs=juce::Time::getMillisecondCounterHiRes()-refreshStart;
    const juce::ScopedLock guard(nativeWaveformLock);nativeWaveformSnapshot=std::move(collected);
    if(tracing)
        juce::File(tracePath).appendText("wave-refresh gen="+juce::String(static_cast<juce::int64>(generation))
            +" total_ms="+juce::String(elapsedMs,3)
            +" clips="+juce::String(clipsSeen)+" plain="+juce::String(clipsPlain)
            +" waiting="+juce::String(clipsWaiting)+" skipped="+juce::String(clipsSkipped)
            +" computed="+juce::String(clipsComputed)+" cached="+juce::String(clipsFromCache)
            +" plain_samples="+juce::String(plainSamples)+" mix_samples="+juce::String(mixSamples)
            +" assembly_samples="+juce::String(assemblySamples)
            +" plain_ms="+juce::String(plainMs,3)+" mix_ms="+juce::String(mixMs,3)
            +" assembly_ms="+juce::String(assemblyMs,3)+" peaks_ms="+juce::String(peaksMs,3)
            +" slowest_clip="+slowestClip+" slowest_samples="+juce::String(maxClipSamples)
            +" slowest_ms="+juce::String(maxClipMs,3)
            +" sliced=0 slices=1 capture_ms=0.000 compute_ms="+juce::String(elapsedMs,3)
            +" max_slice_ms="+juce::String(elapsedMs,3)
            +" publish_ms=0.000 publishes=1"
            +" peaks_digest="+digest+"\n");
}

std::vector<std::vector<const ClipData*>> AudioEngine::glideChains(
    const std::vector<const ClipData*>& orderedClips)
{
    const auto count = orderedClips.size();
    const auto usable = [](const ClipData& clip)
    {
        return !clip.muted && !clip.notes.empty() && clip.sourceFile.existsAsFile();
    };
    std::vector<std::vector<const ClipData*>> chains;
    std::vector<bool> taken(count, false);
    for (std::size_t index = 0; index < count; ++index)
    {
        if (taken[index]) continue;
        const auto& start = *orderedClips[index];
        if (!start.glideConnectedToNext || !usable(start)) continue;
        std::vector<const ClipData*> chain { &start };
        taken[index] = true;
        const auto* cursor = &start;
        for (;;)
        {
            // The successor need not be the next clip in start order: it is
            // the one whose own preceding join says it is glide-connected and
            // whose source range continues this clip's, on the same recording.
            const ClipData* found = nullptr;
            std::size_t foundAt = 0;
            for (std::size_t other = 0; other < count; ++other)
                if (!taken[other] && usable(*orderedClips[other])
                    && orderedClips[other]->sourceFile == cursor->sourceFile
                    && orderedClips[other]->glideConnectedFromPrevious
                    && std::abs(orderedClips[other]->sourceOffsetSeconds
                        - (cursor->sourceOffsetSeconds + cursor->sourceDurationSeconds)) <= 0.01)
                {
                    found = orderedClips[other];
                    foundAt = other;
                    break;
                }
            if (found == nullptr) break;
            chain.push_back(found);
            taken[foundAt] = true;
            cursor = found;
            if (!cursor->glideConnectedToNext) break;
        }
        // One clip on its own is not a phrase, so it goes down the ordinary
        // per-clip path instead; release it so a later chain may still take it.
        if (chain.size() >= 2)
            chains.push_back(std::move(chain));
        else
            taken[index] = false;
    }
    return chains;
}

int AudioEngine::diagnosticMergedPhraseCount() const
{
    return mergedPhraseCount.load(std::memory_order_acquire);
}

juce::var AudioEngine::diagnosticMld5SourceSessions() const
{
    const juce::ScopedReadLock guard(renderLock);return juce::var(mld5SourceSessionTrace);
}
std::optional<std::uint64_t> AudioEngine::diagnosticLoadedNativeWaveformHash(const juce::String& clipId) const
{
    const juce::ScopedReadLock guard(renderLock);
    // LoadedClip intentionally drops NoteData after request creation. Its actual
    // physical clip id remains the stable lookup, without retaining contours.
    for(const auto& loaded:loadedClips)if(loaded&&loaded->clip.id==clipId)return loaded->nativeWaveformHash;
    return std::nullopt;
}

std::vector<float> AudioEngine::diagnosticNativeTargetMidi(
    const ProjectData& project, int trackIndex, int clipIndex)
{
    if (trackIndex < 0 || trackIndex >= static_cast<int>(project.tracks.size()))
        return {};
    const auto& track = project.tracks[static_cast<std::size_t>(trackIndex)];
    if (clipIndex < 0 || clipIndex >= static_cast<int>(track.clips.size()))
        return {};
    const auto& clip = track.clips[static_cast<std::size_t>(clipIndex)];
    if(std::any_of(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[](const auto& group){return group.enabled;}))
    {
        ProjectData projected;std::vector<NativeVirtualRenderGroup> groups;juce::String error;
        if(!prepareNativeVirtualRender(project,projected,groups,error))return {};
        const auto& renderTrack=projected.tracks[static_cast<std::size_t>(trackIndex)];
        const auto& renderClip=renderTrack.clips[static_cast<std::size_t>(clipIndex)];
        auto lines=sharedPitchLines(renderTrack,projected.nativeConnections);
        lines=overlayResolvedConnectionPitchCurves(renderTrack,std::move(lines),nativeVirtualResolvedPitchCurves(groups,renderTrack.id));
        std::vector<ResolvedConnectionPitchCurve> continuity;
        for(const auto& group:groups)if(group.trackId==renderTrack.id)
        {auto curves=nativeVirtualContinuityCurves(renderTrack,group.id,group.plan,lines);continuity.insert(continuity.end(),curves.begin(),curves.end());}
        if(!continuity.empty())lines=overlayResolvedConnectionPitchCurves(renderTrack,std::move(lines),continuity);
        for(const auto& group:groups)if(group.trackId==renderTrack.id)bindNativeVirtualSinglePitch(lines,renderTrack,group.id,group.plan);
        return makeRenderRequest(renderClip,renderTrack,{}, {},false,false,&lines).targetMidi;
    }
    const auto lines = sharedPitchLines(track, project.nativeConnections);
    const auto request = makeRenderRequest(clip, track, juce::File{},
                                           backend::OrtExecutionConfig{}, false, false, &lines);
    return request.targetMidi;
}
std::vector<std::pair<double,float>> AudioEngine::diagnosticPreparedNativeTargetMidi(
    const ProjectData& project, const juce::String& noteId)
{
    if (noteId.isEmpty()) return {};
    // ONE authority: this probe must report exactly the request that
    // diagnosticPreparedNativeTargetsAll (and therefore the renderer) builds.
    // A second, parallel preparation here previously disagreed with that path
    // by up to 28 cents on the same note, so a "measured" target was not
    // reproducible. Locate the owning clip, then slice the shared result.
    auto expanded=project;expandProjectClipParts(expanded);
    juce::String ownerId;int matches=0;
    for(const auto& track:expanded.tracks)for(const auto& clip:track.clips)
        for(const auto& note:clip.notes)if(note.id==noteId){ownerId=clip.id;++matches;}
    if(matches!=1||ownerId.isEmpty())return {};
    juce::String error;
    for(const auto& entry:diagnosticPreparedNativeTargetsAll(project,error))
        if(entry.ownerId==ownerId)return entry.frames;
    return {};
}
#if 0
std::vector<std::pair<double,float>> AudioEngine::diagnosticPreparedNativeTargetMidiLegacy(
    const ProjectData& project, const juce::String& noteId)
{
    if (noteId.isEmpty()) return {};
    ProjectData sourceProject;std::vector<NativeVirtualRenderGroup> groups;juce::String error;
    // Deliberately omit the optional media-availability filter: this probe inspects
    // request construction without requiring recordings or invoking a decoder.
    if (!prepareNativeVirtualRender(project,sourceProject,groups,error)) return {};
    auto contentProject=sourceProject;
    normalizeNativeRenderContent(contentProject);
    const TrackData* track=nullptr;const ClipData* owner=nullptr;
    for (const auto& candidate : contentProject.tracks)
        for (const auto& clip : candidate.clips)
            for (const auto& note : clip.notes) if (note.id==noteId)
            {
                if (owner) return {}; // stable identity must be unique
                track=&candidate;owner=&clip;
            }
    if (!owner || track->scoreReferenceOnly || !trackShowsAllNativeRegions(*track)) return {};
    const auto original=std::find_if(sourceProject.tracks.begin(),sourceProject.tracks.end(),
        [&](const auto& candidate){return candidate.id==track->id;});
    if (original==sourceProject.tracks.end()) return {};
    std::vector<ResolvedNativeOverlapBoundary> boundaries;std::set<juce::String> assemblyClips;
    if (!resolveNativeRenderOverlaps(*original,sourceProject.nativeConnections,boundaries,assemblyClips,error)) return {};
    const auto& authority=boundaries.empty()?*track:*original;
    auto lines=sharedPitchLines(authority,contentProject.nativeConnections);
    auto curves=nativeVirtualResolvedPitchCurves(groups,track->id);
    applyNativeVirtualPitchStages(authority,groups,lines,curves);
    const auto envelopes=nativeSharedEnvelopes(*track);
    const auto request=makeRenderRequest(*owner,*track,{}, {},false,false,&lines,&envelopes);
    std::vector<std::pair<double,float>> samples;samples.reserve(request.targetMidi.size());
    for (std::size_t frame=0;frame<request.targetMidi.size();++frame)
        samples.emplace_back(owner->startSeconds+std::min(request.targetDurationSeconds,
            frame*request.framePeriodMs/1000.0),request.targetMidi[frame]);
    return samples;
}
#endif

std::vector<AudioEngine::PreparedOwnerTargets> AudioEngine::diagnosticPreparedNativeTargetsAll(
    const ProjectData& project, juce::String& error)
{
    ProjectData sourceProject;std::vector<NativeVirtualRenderGroup> groups;
    if (!prepareNativeVirtualRender(project,sourceProject,groups,error)) return {};
    auto contentProject=sourceProject;
    normalizeNativeRenderContent(contentProject);
    std::vector<PreparedOwnerTargets> out;
    for (const auto& track : contentProject.tracks)
    {
        if (track.scoreReferenceOnly || !trackShowsAllNativeRegions(track) || track.clips.empty()) continue;
        const auto original=std::find_if(sourceProject.tracks.begin(),sourceProject.tracks.end(),
            [&](const auto& candidate){return candidate.id==track.id;});
        if (original==sourceProject.tracks.end()) continue;
        std::vector<ResolvedNativeOverlapBoundary> boundaries;std::set<juce::String> assemblyClips;
        if (!resolveNativeRenderOverlaps(*original,sourceProject.nativeConnections,boundaries,assemblyClips,error)) return {};
        const auto& authority=boundaries.empty()?track:*original;
        auto lines=sharedPitchLines(authority,contentProject.nativeConnections);
        auto curves=nativeVirtualResolvedPitchCurves(groups,track.id);
        applyNativeVirtualPitchStages(authority,groups,lines,curves);
        const auto envelopes=nativeSharedEnvelopes(track);
        for (const auto& owner : track.clips)
        {
            const auto request=makeRenderRequest(owner,track,{}, {},false,false,&lines,&envelopes);
            PreparedOwnerTargets entry{track.id,owner.id,{}, {}};
            entry.noteIds.reserve(owner.notes.size());
            for(const auto& note:owner.notes)entry.noteIds.push_back(note.id);
            entry.frames.reserve(request.targetMidi.size());
            for (std::size_t frame=0;frame<request.targetMidi.size();++frame)
                entry.frames.emplace_back(owner.startSeconds+std::min(request.targetDurationSeconds,
                    frame*request.framePeriodMs/1000.0),request.targetMidi[frame]);
            out.push_back(std::move(entry));
        }
    }
    return out;
}

backend::Mld5FileRenderRequest AudioEngine::diagnosticNativeRequest(const ClipData& clip,const TrackData& track)
{return makeRenderRequest(clip,track,{},{});}

void AudioEngine::syncProject(const ProjectData& project, bool diffSingerExport,
                              WavExportComponent component)
{
    if(utauResamplerDisappeared())setUtauResamplerFile({});
    PreparationRequest request { std::make_shared<const ProjectData>(project), diffSingerExport, component, 0 };
    {
        const std::scoped_lock lock(preparationRequestMutex);
        request.generation = requestedPreparation.fetch_add(1, std::memory_order_acq_rel) + 1;
        pendingPreparation.reset();
        cancelledPreparation.store(0, std::memory_order_release);
    }
    prepareProject(request);
}

std::uint64_t AudioEngine::syncProjectAsync(ProjectData project, bool diffSingerExport,
                                            WavExportComponent component)
{
    return queueSnapshot(std::make_shared<const ProjectData>(std::move(project)),diffSingerExport,component);
}

void AudioEngine::previewTrackFader(const juce::String& id,bool pan,float value,std::uint64_t document)
{
    if(!document||isolatedExport||!std::isfinite(value))return;
    const std::lock_guard guard(liveMixMutex);
    if(document!=mixDocument)return;
    const auto it=liveMix.find(id.toStdString());
    if(it==liveMix.end()||!it->second)return;
    mixSequence.fetch_add(1);
    if(pan)it->second->pan.store(std::clamp(value,-1.f,1.f));
    else it->second->volume.store(std::clamp(value,0.f,2.f));
    mixSequence.fetch_add(1);
}

void AudioEngine::updateTrackMix(const ProjectData& data,std::uint64_t document)
{
    if(!document||isolatedExport)return;
    const bool solo=std::any_of(data.tracks.begin(),data.tracks.end(),[](const auto& t){return !t.scoreReferenceOnly&&t.solo;});
    const std::lock_guard guard(liveMixMutex);
    if(document!=mixDocument){liveMix.clear();mixDocument=document;}
    std::vector<std::pair<LiveMix*,MixValues>> writes;
    writes.reserve(data.tracks.size());
    for(const auto& t:data.tracks)if(!t.scoreReferenceOnly){
        const MixValues value{t.volume,std::clamp(t.pan,-1.f,1.f),!t.muted&&(!solo||t.solo)};
        auto& slot=liveMix[t.id.toStdString()];
        if(!slot){slot=std::make_shared<LiveMix>();slot->block=value;}
        writes.emplace_back(slot.get(),value);
    }
    // No allocation or locking between the two sequence markers.
    mixSequence.fetch_add(1);
    for(const auto& [slot,value]:writes){
        slot->volume.store(value.volume);slot->pan.store(value.pan);slot->audible.store(value.audible);
    }
    mixSequence.fetch_add(1);
}

std::uint64_t AudioEngine::queueSnapshot(std::shared_ptr<const ProjectData> project,bool diffSingerExport,
                                         WavExportComponent component,std::uint64_t document)
{
    if(!project)return 0;
    if(!diffSingerExport&&component==WavExportComponent::full)updateTrackMix(*project,document);
    std::optional<PreparationRequest> retired;
    std::uint64_t generation = 0;
    {
        const std::scoped_lock lock(preparationRequestMutex);
        if (preparationStopping) return 0;
        generation = requestedPreparation.fetch_add(1, std::memory_order_acq_rel) + 1;
        retired.swap(pendingPreparation);
        cancelledPreparation.store(0, std::memory_order_release);
        pendingPreparation.emplace(PreparationRequest { std::move(project), diffSingerExport, component, generation });
        pendingPreparation->document=document;
        if (!preparationThread.joinable()) preparationThread = std::thread([this] { preparationLoop(); });
    }
    // Do not destroy a superseded large snapshot while holding the mailbox lock.
    preparationChanged.notify_one();
    return generation;
}

void AudioEngine::preparationLoop()
{
    for (;;)
    {
        std::optional<PreparationRequest> request;
        {
            std::unique_lock lock(preparationRequestMutex);
            preparationChanged.wait(lock, [this] { return preparationStopping || pendingPreparation.has_value(); });
            if (preparationStopping) return;
            request.swap(pendingPreparation);
        }
        try
        {
            // A cancel performs the same lane hand-off a project request does,
            // so it cannot be observed half-done by anything that holds the lane.
            if (request->cancelOnly) settleCancelledPreparation(request->generation);
            else prepareProject(*request);
        }
        catch (const std::exception& error)
        {
            const std::scoped_lock requestLock(preparationRequestMutex);
            if (request->generation == requestedPreparation.load(std::memory_order_acquire))
            {
                const juce::ScopedWriteLock lock(renderLock);
                nativeSourceEdgeError = "Audio preparation failed: " + juce::String(error.what());
                completedPreparation.store(request->generation, std::memory_order_release);
            }
            // A failure is still a completed generation: a queued export must
            // wake up and report the warning instead of waiting forever.
            preparationCompletion.notify_all();
            sendChangeMessage();
        }
        catch (...)
        {
            const std::scoped_lock requestLock(preparationRequestMutex);
            if (request->generation == requestedPreparation.load(std::memory_order_acquire))
            {
                const juce::ScopedWriteLock lock(renderLock);
                nativeSourceEdgeError = "Audio preparation failed";
                completedPreparation.store(request->generation, std::memory_order_release);
            }
            preparationCompletion.notify_all();
            sendChangeMessage();
        }
    }
}

void AudioEngine::diagnosticHoldRenderQueue(bool hold)
{
    const std::scoped_lock lane(preparationMutex);
    if(hold){renderService.beginUpdate();return;}
    std::unordered_set<std::string> keys;for(auto& [key,state]:renderCache)keys.insert(key);
    renderService.endUpdate(keys);
}

void AudioEngine::prepareProject(const PreparationRequest& request)
{
    bool published = false;
    {
        const std::scoped_lock lane(preparationMutex);
        // A setting changed during compute: retry against its new immutable snapshot.
        // A newer project request instead supersedes this one and is coalesced by the mailbox.
        while (request.generation == requestedPreparation.load(std::memory_order_acquire))
            if (rebuildLoadedClips(*request.project, request.diffSingerExport, request.component, request.generation,request.document))
            { published = true; break; }
    }
    if (published)
    {
        // Signal completion only after queue update/reclamation and lane release.
        // Another synchronous caller may have acquired the lane in between.
        auto previous = completedPreparation.load(std::memory_order_acquire);
        while (previous < request.generation && !completedPreparation.compare_exchange_weak(
            previous, request.generation, std::memory_order_release, std::memory_order_acquire)) {}
        // A queued export waits on this signal, never on the lane: it can only
        // proceed once a complete snapshot exists for the generation it asked
        // for. The waiter reads the atomic, so the wakeup needs no lock.
        preparationCompletion.notify_all();
        sendChangeMessage();
    }
}

bool AudioEngine::cancelPreparationAsync()
{
    {
        const std::scoped_lock lock(preparationRequestMutex);
        if (preparationStopping || !preparationThread.joinable()) return false;
        // Nothing is preparing AND no clip is still unfinished: this click has
        // nothing to stop, and pretending otherwise would print "cancelled"
        // over a render that actually completed.
        if (!preparationPending() && !renderProgress().has_value()) return false;
        const auto generation = requestedPreparation.load(std::memory_order_acquire);
        if (generation == 0) return false;
        // Supersedes whatever project request was queued: it belongs to the pass
        // the user is stopping, so it must not run after the cancel.
        pendingPreparation.emplace(
            PreparationRequest { {}, false, WavExportComponent::full, generation, true });
    }
    preparationChanged.notify_one();
    return true;
}

void AudioEngine::settleCancelledPreparation(std::uint64_t generation)
{
    // A cancelled render never calls its completion, so the clips it owned would
    // stay unfinished for ever and the window would keep reporting a preparation
    // that can never reach 100%. Drain the workers first (this is the preparation
    // thread, never the message thread), then make every clip the abandoned pass
    // left behind TERMINAL and explicitly not ready: a caller must never play or
    // export a half-measured result as if it were the song.
    renderService.cancelAll();
    {
        const juce::ScopedWriteLock guard(renderLock);
        for (auto& loaded : loadedClips)
        {
            const auto& rendered = loaded->rendered;
            if (rendered == nullptr || rendered->finished.load(std::memory_order_acquire)) continue;
            rendered->warning = "Render cancelled";
            rendered->progress.store(1.0f, std::memory_order_release);
            rendered->ready.store(false, std::memory_order_release);
            rendered->finished.store(true, std::memory_order_release);
        }
    }
    cancelledPreparation.store(generation, std::memory_order_release);
    // Resolve the generation the waiters asked for: "preparing" has to end with
    // the cancel, or a queued export would wait out its whole timeout for a pass
    // that will never publish.
    auto previous = completedPreparation.load(std::memory_order_acquire);
    while (previous < generation && !completedPreparation.compare_exchange_weak(
        previous, generation, std::memory_order_release, std::memory_order_acquire)) {}
    preparationCompletion.notify_all();
    sendChangeMessage();
}

bool AudioEngine::trackIsAudible(bool muted, bool solo, bool anySolo,
                                 bool referenceOnly, bool beingWorkedOn)
{
    if (muted) return false;
    if (anySolo && !solo) return false;
    // A material track is there to be worked against, not to be part of the
    // piece: it sounds while it is the one in hand and never when anything
    // else is playing.
    if (referenceOnly && !beingWorkedOn) return false;
    return true;
}

void AudioEngine::setAuditionTrack(const juce::String& trackId)
{
    bool stoppedLocalPlayback=false;
    {
        const juce::ScopedWriteLock guard(renderLock);
        if (auditionTrackId == trackId) return;
        auditionTrackId = trackId;
        ++settingsGeneration;
        // A track switch is not a new local audition request. Stop the old
        // local session rather than playing its mix against the new editor.
        if(editingMixTrackId.isNotEmpty()&&editingMixTrackId!=trackId)
        {
            editingMixTrackId.clear();
            stoppedLocalPlayback=editingMixPlayback.exchange(false,std::memory_order_relaxed);
            if(stoppedLocalPlayback)playing.store(false);
        }
    }
    if(stoppedLocalPlayback)sendChangeMessage();
}

void AudioEngine::setEditingMixTrack(const juce::String& trackId)
{
    bool stopped = false;
    {
        const juce::ScopedWriteLock guard(renderLock);
        if (editingMixTrackId == trackId) return;
        editingMixTrackId = trackId;
        ++settingsGeneration;
        // Never fall through to the complete song when local focus changes.
        if (editingMixPlayback.exchange(false, std::memory_order_relaxed))
        {
            playing.store(false);
            editingMixLimiterGain.store(1.0f, std::memory_order_relaxed);
            stopped = true;
        }
    }
    if (stopped) sendChangeMessage();
}

void AudioEngine::setEditingMixPosition(float position01) noexcept
{
    if (std::isfinite(position01))
        editingMixPosition.store(std::clamp(position01, 0.0f, 1.0f), std::memory_order_relaxed);
}

std::vector<AudioEngine::LoadedClip> AudioEngine::prepareEditingReference(
    const TrackData& track, juce::AudioFormatManager& formats)
{
    // Bounded dry reference only. A missing, pitched, warped, compound or
    // overlap-processed source must not be substituted with guessed dry PCM.
    if (track.compose || track.scoreReferenceOnly || trackUsesVoicebankSynthesis(track)
        || track.smoothOverlaps || !std::isfinite(track.volume) || !std::isfinite(track.pan)) return {};
    std::vector<LoadedClip> clips;
    constexpr juce::int64 byteBudget = 128 * 1024 * 1024;
    juce::int64 bytesUsed = 0;
    for (const auto& clip : track.clips)
    {
        if (clip.muted) continue;
        if (!clip.parts.empty() || !clip.notes.empty() || clip.materialSourceAnalysisPending
            || !std::isfinite(clip.startSeconds) || !std::isfinite(clip.durationSeconds)
            || clip.durationSeconds <= 0.0 || !std::isfinite(clip.sourceOffsetSeconds)
            || clip.sourceOffsetSeconds < 0.0 || !std::isfinite(clip.sourceDurationSeconds)
            || (!track.accompaniment && clip.sourceDurationSeconds > 1.e-9
                && std::abs(clip.sourceDurationSeconds - clip.durationSeconds) > 1.e-9)
            || std::any_of(clip.sourceTimeMap.begin(), clip.sourceTimeMap.end(), [](const auto& p)
            { return !std::isfinite(p.targetSeconds) || p.targetSeconds != p.sourceSeconds; })) return {};
        auto reader=backend::openProjectReader(formats,clip.sourceFile);
        if (!reader || !std::isfinite(reader->sampleRate) || reader->sampleRate <= 0.0
            || reader->numChannels == 0 || reader->lengthInSamples <= 0) return {};
        const auto rate = reader->sampleRate;
        const auto exactStart = clip.sourceOffsetSeconds * rate;
        const auto exactEnd = (clip.sourceOffsetSeconds + clip.durationSeconds) * rate;
        if (!std::isfinite(exactEnd) || exactStart >= static_cast<double>(reader->lengthInSamples)
            || exactEnd > static_cast<double>(reader->lengthInSamples) + 0.5) return {};
        const auto first = std::floor(exactStart);
        const auto wanted = std::ceil(exactEnd) - first + 1.0; // one interpolation guard
        const auto channels = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
        if (wanted < 1 || wanted > static_cast<double>((byteBudget - bytesUsed) / (channels * static_cast<int>(sizeof(float))))) return {};
        const auto samples = static_cast<int>(wanted);
        bytesUsed += static_cast<juce::int64>(samples) * channels * sizeof(float);
        auto pcm = std::make_shared<RenderedClip>();
        pcm->buffer.setSize(channels, samples);
        pcm->buffer.clear();
        if (!reader->read(&pcm->buffer, 0, samples, static_cast<juce::int64>(first), true, channels > 1)) return {};
        pcm->sampleRate = rate;
        pcm->timelineOffsetSeconds = (first - exactStart) / rate;
        pcm->ready.store(true, std::memory_order_release);
        pcm->finished.store(true, std::memory_order_release);
        LoadedClip loaded;
        loaded.clip = clip;
        loaded.trackId = track.id.toStdString();
        loaded.trackGain = track.volume;
        loaded.trackPan = track.pan;
        loaded.rendered = std::move(pcm);
        clips.push_back(std::move(loaded));
    }
    return clips;
}

void AudioEngine::setUtauRenderNoteSelection(const std::vector<juce::String>& noteIds)
{
    const juce::ScopedWriteLock guard(renderLock);
    // A normal marquee is an exact audition scope.  Keeping old IDs here made
    // every later marquee silently accumulate historical notes and caused the
    // rendered phrase to disagree with the visible selection.  Shift-marquee
    // is already represented by noteIds containing both old and new notes.
    ++utauRenderRequestGeneration;
    ++settingsGeneration;
    renderedHistoryPlayback=false;
    utauRenderNoteSelection.clear();
    for (const auto& id : noteIds)
        if (id.isNotEmpty())
        {
            utauRenderNoteSelection.insert(id.toStdString());
            utauRenderedNoteHistory.insert(id.toStdString());
        }
}

int AudioEngine::selectEveryUtauNote(const ProjectData& project)
{
    std::vector<juce::String> everyNote;
    for (const auto& track : project.tracks)
        if (!track.accompaniment && track.pitchAlgorithm == PitchAlgorithm::utau)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes) everyNote.push_back(note.id);
    if (everyNote.empty()) return 0;
    setUtauRenderNoteSelection(everyNote);
    return static_cast<int>(everyNote.size());
}

static bool blankPianoEligible(const TrackData& track,const ClipData& clip,const NoteData& note)
{
    return track.utauPianoPreview&&track.compose&&!track.scoreReferenceOnly&&!track.accompaniment
        &&!clip.muted&&!note.nativeUnpitched&&note.id.isNotEmpty()&&note.label.trim().isEmpty()
        &&trackUsesVoicebankSynthesis(track)&&!trackIsDiffSinger(track);
}

bool AudioEngine::selectAllRenderedUtauNotes(const ProjectData* score)
{
    std::unordered_set<std::string> blanks;
    if(score)for(const auto& track:score->tracks)
        if(trackUsesVoicebankSynthesis(track)&&!trackIsDiffSinger(track))
            for(const auto& clip:track.clips)for(const auto& note:clip.notes)
                if(blankPianoEligible(track,clip,note))blanks.insert(note.id.toStdString());
    const juce::ScopedWriteLock guard(renderLock);
    ++utauRenderRequestGeneration;
    ++settingsGeneration;
    utauRenderNoteSelection = utauRenderedNoteHistory;
    utauRenderNoteSelection.merge(blanks);
    renderedHistoryPlayback=true;
    return !utauRenderNoteSelection.empty()||!diffSingerPlaybackHistory.empty();
}

#include "DiffSingerHistory.inc"

void AudioEngine::setHifiganModelDirectory(const juce::File& directory)
{
    const juce::ScopedWriteLock guard(renderLock);
    if (hifiganModelDirectory == directory) return;
    hifiganModelDirectory = directory;
    ++settingsGeneration;
    ++cacheInvalidationGeneration;
}

juce::File AudioEngine::bundledUtauResampler(const juce::File& executableDirectory)
{
    if (executableDirectory == juce::File{}) return {};
    // The engine this application is built to drive, in the two places a
    // portable copy would carry it.  Named outright rather than "any exe
    // here" -- the folder is full of DLLs, and guessing would be worse than
    // nothing.
    for (const auto* relative : { "engines/WCSNDM.exe", "WCSNDM.exe" })
    {
        const auto bundled = executableDirectory.getChildFile(relative);
        if (configuredUtauResampler(bundled.getFullPathName())!=juce::File{}) return bundled;
    }
    return {};
}

juce::File AudioEngine::resolveUtauResampler(const juce::String& configured,
                                             const juce::File& executableDirectory)
{
    // What the caller names wins, so a chosen engine is never quietly swapped.
    // Quotes and padding are tolerated because this often arrives pasted.
    const auto chosen=configuredUtauResampler(configured);
    if (chosen!=juce::File{}) return chosen;
    return bundledUtauResampler(executableDirectory);
}

juce::File AudioEngine::configuredUtauResampler(const juce::String& value)
{
    const auto path=value.trim().unquoted().trim();
    if(!juce::File::isAbsolutePath(path))return {};
    const juce::File file(path);
    if(!file.hasFileExtension("exe;bat;cmd")||file.getFileName().equalsIgnoreCase("WCSNDM-CS.exe")
       ||file==juce::File::getSpecialLocation(juce::File::currentExecutableFile)
       ||!file.existsAsFile()||file.getSize()<=0)return {};
    return file;
}

void AudioEngine::applyUtauOutputPreferences(const juce::PropertySet& settings)
{
    const auto path=settings.getValue("algorithm.utauWavtool").trim().unquoted().trim();
    configureUtauOutput(configuredUtauResampler(settings.getValue("algorithm.utauResampler")),
        parseUtauOutputEngine(settings.getValue("algorithm.utauOutputEngine")),
        juce::File::isAbsolutePath(path)?juce::File(path):juce::File{});
}

bool AudioEngine::utauResamplerDisappeared() const
{
    juce::File path;
    {
        const juce::ScopedReadLock guard(renderLock);
        if(defaultUtauOutputEngine!=UtauOutputEngine::resampler)return false;
        path=configuredResampler;
    }
    return configuredUtauResampler(path.getFullPathName())==juce::File{};
}

void AudioEngine::configureUtauOutput(const juce::File& configured,UtauOutputEngine engine,const juce::File& wavtool)
{
    const auto selected=configured==juce::File{}||engine==UtauOutputEngine::pcNsfHifigan
        ?UtauOutputEngine::pcNsfHifigan:UtauOutputEngine::resampler;
    // Discovery supplies a per-track tool, never an implicit global preference.
    const auto external=configured!=juce::File{}?configured:bundledUtauResampler(
        juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory());
    const juce::ScopedWriteLock guard(renderLock);
    if(defaultUtauOutputEngine==selected&&utauWavtoolFile==wavtool&&utauResamplerFile==external&&configuredResampler==configured)return;
    configuredResampler=configured;
    utauResamplerFile=external;
    defaultUtauOutputEngine = selected;
    utauWavtoolFile = wavtool;
    ++settingsGeneration;
    ++cacheInvalidationGeneration;
}

void AudioEngine::setUtauOutputDefaults(UtauOutputEngine engine,const juce::File& wavtool)
{
    configureUtauOutput(configuredUtauResampler(configuredResampler.getFullPathName()),engine,wavtool);
}

juce::String AudioEngine::outputEngineDisplayName(const TrackData& track) const
{
    const juce::ScopedReadLock guard(renderLock);
    if (track.accompaniment || !trackUsesVoicebankSynthesis(track)) return {};
    if (trackIsDiffSinger(track)) return "DiffSinger";
    if (effectiveUtauOutputEngine(track, defaultUtauOutputEngine) == UtauOutputEngine::pcNsfHifigan)
        return juce::String::fromUTF8("HiFisampler（PC-NSF-HiFiGAN）");
    const auto engine = effectiveUtauResampler(track, utauResamplerFile);
    return engine == juce::File{} ? juce::String::fromUTF8("重采样器未配置") : engine.getFileNameWithoutExtension();
}

void AudioEngine::setUtauResamplerFile(const juce::File& executable)
{
    configureUtauOutput(configuredUtauResampler(executable.getFullPathName()),UtauOutputEngine::resampler,utauWavtoolFile);
}

void AudioEngine::setInferenceConfiguration(backend::InferenceBackend inference, int deviceIndex)
{
    const backend::OrtExecutionConfig next {
        inference, deviceIndex, std::max(1, juce::SystemStats::getNumCpus() - 1)
    };
    const juce::ScopedWriteLock guard(renderLock);
    if (inferenceConfiguration.requested == next.requested
        && inferenceConfiguration.deviceIndex == next.deviceIndex
        && inferenceConfiguration.intraOpThreads == next.intraOpThreads)
        return;
    inferenceConfiguration = next;
    ++settingsGeneration;
    ++cacheInvalidationGeneration;
}

bool AudioEngine::rebuildLoadedClips(const ProjectData& submitted, bool diffSingerExport,
                                     WavExportComponent renderComponent, std::uint64_t generation,std::uint64_t document)
{
    // Splice dry lanes belong to the parent mix, not the pitch planner. Split
    // them out before building any virtual routes or shared source sessions.
    std::optional<ProjectData> pitched;
    std::map<juce::String,std::vector<const ClipData*>> dry;
    for(const auto& t:submitted.tracks)if(trackShowsAllNativeRegions(t))
        for(const auto& c:t.clips)if(isRawSpliceClip(t,c))dry[t.id].push_back(&c);
    if(!dry.empty())
    {
        pitched=submitted;
        for(auto& t:pitched->tracks)if(dry.contains(t.id))
            std::erase_if(t.clips,[&](const auto& c){return isRawSpliceClip(t,c);});
    }
    const auto& originalProject=pitched?*pitched:submitted;
    // All expensive work below owns fresh playback objects. renderLock protects
    // only input capture and final publication, never projection, IO or hashing.
    juce::File hifiganModelDirectory, utauResamplerFile, utauWavtoolFile;
    backend::OrtExecutionConfig inferenceConfiguration;
    UtauOutputEngine defaultUtauOutputEngine;
    juce::String auditionTrackId, requestedEditingTrack;
    std::unordered_set<std::string> utauRenderNoteSelection, utauRenderedNoteHistory;
    DsHistoryMap histories;
    bool useHistory=false;
    const bool preview=!diffSingerExport&&renderComponent==WavExportComponent::full;
    std::uint64_t utauRenderRequestGeneration = 0, capturedSettings = 0, capturedInvalidation = 0;
    std::vector<std::pair<std::string, std::shared_ptr<RenderedClip>>> previousReady;
    NativeUpdateReport update;
    using PreviewId=std::pair<std::string,juce::String>;
    struct PreviewSource{juce::String identity;std::shared_ptr<const RenderedClip> audio;};
    std::map<PreviewId,PreviewSource> prior;
    const auto epoch=previewEpoch.load();
    {
        const juce::ScopedReadLock lock(renderLock);
        hifiganModelDirectory = this->hifiganModelDirectory;
        utauResamplerFile = this->utauResamplerFile;
        utauWavtoolFile = this->utauWavtoolFile;
        inferenceConfiguration = this->inferenceConfiguration;
        defaultUtauOutputEngine = this->defaultUtauOutputEngine;
        auditionTrackId = this->auditionTrackId;
        if (!diffSingerExport && renderComponent == WavExportComponent::full)
            requestedEditingTrack = editingMixTrackId;
        utauRenderNoteSelection = this->utauRenderNoteSelection;
        utauRenderedNoteHistory = this->utauRenderedNoteHistory;
        if(preview&&document==publishedDocument)histories=diffSingerPlaybackHistory;
        if(document!=publishedDocument){
            utauRenderedNoteHistory.clear();
            if(renderedHistoryPlayback)utauRenderNoteSelection.clear();
            else utauRenderedNoteHistory=utauRenderNoteSelection;
        }
        useHistory=preview&&renderedHistoryPlayback;
        utauRenderRequestGeneration = this->utauRenderRequestGeneration;
        capturedSettings = settingsGeneration;
        capturedInvalidation = cacheInvalidationGeneration;
        const bool monitor=document&&document==publishedDocument&&playing.load()&&!offlineRendering.load()&&!auditionMode.load()
            &&!editingMixPlayback.load()&&!diffSingerExport&&renderComponent==WavExportComponent::full&&this->renderComponent==renderComponent;
        previousReady.reserve(this->loadedClips.size());
        for (const auto& loaded : this->loadedClips)
        {
            auto ready = loaded->rendered && loaded->rendered->ready.load(std::memory_order_acquire)
                ? loaded->rendered : loaded->fallbackRendered;
            if (ready && ready->ready.load(std::memory_order_acquire))
                previousReady.emplace_back(loaded->clip.id.toStdString(), std::move(ready));
            if(monitor&&!loaded->previewIdentity.isEmpty()&&loaded->rendered){
                auto current=loaded->rendered;
                std::shared_ptr<const RenderedClip> audible=current->ready.load(std::memory_order_acquire)?current:
                    (!current->finished.load(std::memory_order_acquire)&&loaded->previewEpoch==epoch?loaded->previousPreview:nullptr);
                if(audible&&audible->warning.isEmpty()&&!audible->contributionNormalization&&audible->timelineOffsetSeconds==0&&audible->buffer.getNumSamples()>0){
                    auto [it,unique]=prior.emplace(PreviewId{loaded->trackId,loaded->clip.id},PreviewSource{loaded->previewIdentity,audible});
                    if(!unique)it->second.audio.reset();}
            }
        }
    }
    if (cacheSettingsGeneration != capturedInvalidation)
    {
        renderCache.clear();
        cacheSettingsGeneration = capturedInvalidation;
    }
    std::vector<std::unique_ptr<LoadedClip>> loadedClips;
    std::unordered_map<std::string, std::shared_ptr<std::atomic<float>>> trackMeters;
    juce::Array<juce::var> mld5SourceSessionTrace;
    juce::String nativeSourceEdgeError;
    double nativeScorePrerollStart = 0.0;
    const auto componentExportError = renderComponent == WavExportComponent::full ? juce::String{}
        : componentExportIssue(originalProject, utauResamplerFile, {},
            std::vector<juce::String>(utauRenderNoteSelection.begin(), utauRenderNoteSelection.end()),
            {}, auditionTrackId, defaultUtauOutputEngine);
    // This manager is preparation-local; source audition/probing can concurrently
    // use the engine's manager without sharing mutable format/reader setup.
    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();
    const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_NATIVE_REQUEST_TRACE",{});
    const auto traceStart=tracePath.isNotEmpty()?juce::Time::getMillisecondCounterHiRes():0.;
    const auto trace=[&](const juce::String& stage){if(tracePath.isNotEmpty())juce::File(tracePath).appendText("engine: "+stage+" elapsed_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-traceStart,3)+"\n");};
    trace("rebuild begin");
    nativeSourceEdgeError.clear();
    // UI and render must identify the AUTHORING waveform, not the ephemeral
    // projection which suppresses internal connected/fade flags. Expand only
    // affected tracks through the existing part authority, never the project.
    std::map<juce::String,std::uint64_t> authorWaveformHashes;
    NativePreparationStats preparationStats;
    std::map<juce::String,TrackData> expandedAuthorTracks;
    // Resolve author hashes after track-cache hits, before either consumer:
    // the displayed owner peaks and the virtual assembly must agree.
    std::set<juce::String> authorHashesFilled;
    const auto ensureAuthorHashes=[&](const juce::String& trackId)
    {
        if(!authorHashesFilled.insert(trackId).second)return;
        const auto author=expandedAuthorTracks.find(trackId);
        if(author==expandedAuthorTracks.end())return;
        const auto ownsInGroup=[&](const ClipData& clip)
        {
            for(const auto& group:originalProject.nativeVirtualGroups)if(group.enabled&&group.trackId==trackId)
                for(const auto& note:clip.notes)if(std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),note.id)!=group.orderedNoteIds.end())return true;
            return false;
        };
        NativePreparationContext authorPreparation(author->second,&preparationStats);
        for(const auto& clip:author->second.clips)if(ownsInGroup(clip))
        {
            const auto hash=nativeClipWaveformHashPrepared(clip,author->second,&originalProject.nativeVirtualGroups,&authorPreparation);
            for(const auto& note:clip.notes)authorWaveformHashes.emplace(note.id,hash);
        }
    };
    for(const auto& track:originalProject.tracks)
    {
        const auto owns=[&](const ClipData& clip)
        {
            for(const auto& group:originalProject.nativeVirtualGroups)if(group.enabled&&group.trackId==track.id)
                for(const auto& note:clip.notes)if(std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),note.id)!=group.orderedNoteIds.end())return true;
            return false;
        };
        if(std::none_of(track.clips.begin(),track.clips.end(),owns))continue;
        ProjectData oneTrack;oneTrack.tracks.push_back(track);expandProjectClipParts(oneTrack);
        expandedAuthorTracks.emplace(track.id,std::move(oneTrack.tracks.front()));
    }
    trace("author waveform hashes ready");
    std::optional<ProjectData> virtualProjection;
    std::vector<NativeVirtualRenderGroup> virtualGroups;
    if(std::any_of(originalProject.nativeVirtualGroups.begin(),originalProject.nativeVirtualGroups.end(),[](const auto& group){return group.enabled;}))
    {
        virtualProjection.emplace();juce::String error;juce::StringArray unavailable;
        if(!prepareNativeVirtualRender(originalProject,*virtualProjection,virtualGroups,error,&unavailable))
        {
            // An unresolved route must never erase unrelated song audio. Keep
            // the authoring snapshot and expose the error; export remains
            // blocked by the existing render-warning gate until it is fixed.
            nativeSourceEdgeError="Invalid virtual connection: "+error;
            virtualProjection.reset();virtualGroups.clear();
        }
        else if(!unavailable.isEmpty())nativeSourceEdgeError=unavailable.joinIntoString("; ");
    }
    trace("virtual render projection ready");
    const auto& sourceProject=virtualProjection?*virtualProjection:originalProject;
    std::map<juce::String,NativeVirtualBinding> virtualBindings;
    for(auto& group:virtualGroups)
    {
        // Loaded bindings outlive this rebuild. Keep the validated planning
        // value available below too: moving it here erased every member before
        // the common target F0 could be prepared (diagnostics did not move it).
        auto mixPlan=std::make_shared<NativeVirtualConnectionPlan>(group.plan);
        vocal::bindSpliceFades(*mixPlan);
        const auto track=std::find_if(sourceProject.tracks.begin(),sourceProject.tracks.end(),[&](const auto& t){return t.id==group.trackId;});
        const bool processOwners=track!=sourceProject.tracks.end()&& (track->renderOrder==RenderOrder::processThenSplice
            || track->pitchAlgorithm==PitchAlgorithm::psola || trackIsSpeech(*track));
        const auto route=processOwners?NativeVirtualRoute::processedOwnerMix:NativeVirtualRoute::assemblyReplace;
        // An incoming VC can already be dry before its full-C peer starts.
        // Share the first part of that overlap with the outgoing voiced tail,
        // instead of switching completely to the bridge before C even starts.
        // This is mix geometry only; do not rewrite pitch windows or source P.
        if(processOwners&&(track->pitchAlgorithm==PitchAlgorithm::mld5||track->pitchAlgorithm==PitchAlgorithm::mld3
            ||track->pitchAlgorithm==PitchAlgorithm::mld3Smooth)
            &&juce::SystemStats::getEnvironmentVariable("HACHI_MLD_VC_SHARE",{}).trim()=="1"
            &&mixPlan->contributionRanges.empty()&&mixPlan->contributionMembers.empty()
            &&mixPlan->members.size()==mixPlan->handovers.size()+1)
        {
            for(std::size_t j=1;j<mixPlan->handovers.size();++j)
            {
                const auto& left=mixPlan->members[j-1];const auto& vc=mixPlan->members[j];
                const auto& right=mixPlan->members[j+1];auto& entry=mixPlan->handovers[j-1];
                const auto& exit=mixPlan->handovers[j];
                if(left.transition||!vc.transition||right.transition||entry.reverseTime||exit.reverseTime
                    ||entry.leftNoteId!=left.noteId||entry.rightNoteId!=vc.noteId||exit.leftNoteId!=vc.noteId
                    ||exit.rightNoteId!=right.noteId||entry.from>=entry.to||std::abs(entry.to-exit.from)>1.e-7
                    ||exit.to-exit.from<.025||entry.to-entry.from>.020)continue;
                const double until=std::min({left.to,vc.to,exit.from+std::min(.018,.33*(exit.to-exit.from))});
                if(until>entry.to)entry.to=until;
            }
        }
        const std::shared_ptr<const NativeVirtualConnectionPlan> plan=std::move(mixPlan);
        for(std::size_t i=0;i<plan->members.size();++i)virtualBindings.emplace(plan->members[i].noteId,NativeVirtualBinding{plan,i,route});
    }
    std::optional<ProjectData> contentProject;
    for (const auto& track : sourceProject.tracks)
        if (std::any_of(track.clips.begin(), track.clips.end(), [](const auto& clip)
            { return clip.audioDurationSeconds >= 0.0 || !clip.parts.empty(); })) { contentProject = sourceProject; break; }
    if (contentProject) normalizeNativeRenderContent(*contentProject);
    const auto& project = contentProject ? *contentProject : sourceProject;
    const auto dsOptions = backend::DiffSingerRenderer::inferenceOptions(diffSingerExport);
    std::unordered_set<std::string> projectNoteIds;
    std::unordered_set<std::string> projectClipIds;
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
        {
            projectClipIds.insert(clip.id.toStdString());
            for (const auto& note : clip.notes){
                projectNoteIds.insert(note.id.toStdString());
                if(trackIsDiffSinger(track)){
                    utauRenderedNoteHistory.erase(note.id.toStdString());
                    if(useHistory)utauRenderNoteSelection.erase(note.id.toStdString());
                }
                else if(useHistory&&trackUsesVoicebankSynthesis(track)&&note.label.trim().isEmpty()){
                    // Recompute on the prepared snapshot: first Play can race a
                    // document replacement or an edit to the per-track switch.
                    if(blankPianoEligible(track,clip,note))utauRenderNoteSelection.insert(note.id.toStdString());
                    else utauRenderNoteSelection.erase(note.id.toStdString());
                }
            }
        }
    std::unordered_set<std::string> activeHistory;
    std::erase_if(utauRenderNoteSelection, [&projectNoteIds](const auto& id)
    {
        return !projectNoteIds.contains(id);
    });
    std::erase_if(utauRenderedNoteHistory, [&projectNoteIds](const auto& id)
    {
        return !projectNoteIds.contains(id);
    });
    std::erase_if(playbackFallbackByClip, [&projectClipIds](const auto& item)
    {
        return !projectClipIds.contains(item.first);
    });
    for (auto& [id, ready] : previousReady)
        playbackFallbackByClip[id] = std::move(ready);
    if (generation != requestedPreparation.load(std::memory_order_acquire)) return false;
    std::unordered_map<std::string, std::shared_ptr<juce::AudioFormatReader>> readers;
    std::unordered_set<std::string> activeRenderKeys;
    backend::PlaybackRenderQueue::Placements placements;
    // Submit the complete snapshot before any worker picks its next task, so
    // the first track in project order cannot jump ahead of the playhead.
    renderService.setPlaybackPosition(static_cast<double>(auditionMode.load()
        ? projectTimelineSample.load() : timelineSample.load()) / outputSampleRate.load());
    renderService.beginUpdate();
    bool published = false;
    struct QueueUpdateScope
    {
        std::function<void()> finish;
        ~QueueUpdateScope() { finish(); }
    };
    const QueueUpdateScope queueUpdate { [&]
    {
        // Superseded preparation must not cancel work still used by the live
        // snapshot. The next accepted update prunes the obsolete queue/cache.
        if (!published)
            for (const auto& [key, state] : renderCache) activeRenderKeys.insert(key);
        if(published)renderService.endUpdate(activeRenderKeys,std::move(placements));
        else renderService.endUpdate(activeRenderKeys);
    } };
    // Hand one clip its span of a decoded phrase.  The audible range is found
    // here rather than copied from the phrase, because it is asked per clip.
    const auto sliceInto = [generation=nativeWaveformGeneration](const RenderedClip& phrase,
                              const RenderedClip::SliceTarget& target)
    {
        if (target.clip == nullptr || phrase.buffer.getNumSamples() <= 0) return;
        const auto channels = phrase.buffer.getNumChannels();
        const auto copied = std::min(target.sampleCount,
            std::max(0, phrase.buffer.getNumSamples() - target.startSample));
        target.clip->buffer.setSize(channels, std::max(1, target.sampleCount));
        target.clip->buffer.clear();
        for (int channel = 0; channel < channels; ++channel)
            target.clip->buffer.copyFrom(channel, 0, phrase.buffer, channel,
                                         target.startSample, copied);
        target.clip->contributionNormalization=target.contributionNormalization;
        target.clip->timelineOffsetSeconds=target.timelineOffsetSeconds;
        auto firstAudible = target.clip->buffer.getNumSamples();
        auto lastAudible = -1;
        target.clip->sampleRate = phrase.sampleRate;
        target.clip->nativePeaks = measureNativeRenderedPeaks(
            target.clip->buffer, phrase.sampleRate, &firstAudible, &lastAudible);
        target.clip->firstAudibleSample = firstAudible;
        target.clip->lastAudibleSample = lastAudible;
        target.clip->backend = phrase.backend;
        target.clip->warning = phrase.warning;
        target.clip->progress.store(1.0f, std::memory_order_release);
        target.clip->ready.store(true, std::memory_order_release);
        target.clip->finished.store(true, std::memory_order_release);
        generation->fetch_add(1, std::memory_order_release);
    };
    mld5SourceSessionTrace.clear();
    // Tracks sharing a bank share one metadata scan in this update.
    std::unordered_map<std::string, std::string> updateBankStamps;
    std::unordered_set<std::string> changedBanks;
    const auto anySolo = std::any_of(project.tracks.begin(), project.tracks.end(),
                                     [](const auto& track) { return !track.scoreReferenceOnly&&track.solo; });
    const bool liveTransport=document&&preview&&!isolatedExport;
    const auto prepareTrack=[&](const TrackData& t){
        return trackIsAudible(!liveTransport&&t.muted,t.solo,!liveTransport&&anySolo,t.referenceOnly,t.id==auditionTrackId);
    };
    unsigned reusedTracks = 0, builtTracks = 0;
    // Reuse at the track boundary, not at an individual note boundary: shared
    // pitch, overlap proof, source sessions and virtual peers read the complete
    // track. The Model codec is the authority for authoring + late analysis.
    std::map<const void*,juce::String> sourceReferenceDigests;
    // File::existsAsFile on Windows may populate the path String's UTF-16
    // conversion buffer. Do not race that lazy conversion on shared File
    // objects from the per-track workers. Keep the cache byte order intact.
    const auto stampFile=[](juce::MemoryOutputStream& bytes,const juce::File& file){
        bytes.writeString(file.getFullPathName());
        bytes.writeBool(file.existsAsFile());
        bytes.writeInt64(file.getLastModificationTime().toMilliseconds());
        bytes.writeInt64(file.getSize());
    };
    juce::MemoryOutputStream commonFiles;
    stampFile(commonFiles,utauResamplerFile);stampFile(commonFiles,utauWavtoolFile);
    auto modelRoot=hifiganModelDirectory.existsAsFile()?hifiganModelDirectory.getParentDirectory():hifiganModelDirectory;
    if(!modelRoot.getChildFile("pc_nsf_hifigan.onnx").existsAsFile()){
        const auto env=juce::SystemStats::getEnvironmentVariable("HACHISHIFTER_NSF_HIFIGAN_MODEL_DIR",{});
        if(env.isNotEmpty())modelRoot=juce::File(env);
        else if(hifiganModelDirectory==juce::File{})modelRoot=juce::File::getSpecialLocation(
            juce::File::currentExecutableFile).getParentDirectory().getChildFile("models/nsf_hifigan");
    }
    for(const auto* file:{"pc_nsf_hifigan.onnx","config.json","hifisampler.json","hnsep/model.onnx","hnsep/config.json"})
        stampFile(commonFiles,modelRoot.getChildFile(file));
    std::once_flag wcsStampOnce;
    juce::MemoryOutputStream wcsFiles;
    // The F0 payload memo is per request, not per track: the same immutable
    // reference is usually shared by hundreds of CVs. It is passed in so a
    // worker preparing one track cannot race another worker's memo; the caller
    // merges the results afterwards (identical values either way).
    const auto preparationKey = [&](const TrackData& author, std::map<const void*,juce::String>& referenceDigests,
        double* referencesMs=nullptr,double* canonicalMs=nullptr,double* stampMs=nullptr,double* hashMs=nullptr,bool auditionIdentity=false)
    {
        ProjectData scope;
        scope.tracks.push_back(author);
        if(liveTransport){auto& t=scope.tracks.back();t.volume=1.f;t.pan=0.f;t.muted=t.solo=false;}
        const auto referencesBeginMs=juce::Time::getMillisecondCounterHiRes();
        const auto digestSource=[](const auto& source){
            juce::MemoryOutputStream bytes(4+source.size()*17);bytes.writeInt(static_cast<int>(source.size()));
            for(const auto& p:source){bytes.writeDouble(p.sourceSeconds);bytes.writeFloat(p.midi);bytes.writeFloat(p.withoutVibratoMidi);bytes.writeBool(p.voiced);}
            return juce::SHA256(bytes.getData(),bytes.getDataSize()).toHexString();
        };
        // Only fan out for a small track count. Each worker writes a
        // distinct digest, never the map; merge in traversal order before the
        // existing byte writer. No identity survives across mutable requests.
        const auto workers=perfTrackPreparationWorkers();
        if(workers>1&&originalProject.tracks.size()<=4)
        {
            std::vector<const ClipData*> refs;
            std::function<void(const ClipData&)> collect=[&](const ClipData& c){
                if(c.nativeSourcePitch&&referenceDigests.try_emplace(c.nativeSourcePitch.get()).second)refs.push_back(&c);
                for(const auto& child:c.parts)collect(child);
            };
            for(const auto& c:author.clips)collect(c);
            std::vector<juce::String> digests(refs.size());
            perfParallelFor(refs.size(),refs.size()<16?1:std::min(4,workers),[&](size_t i){
                digests[i]=digestSource(*refs[i]->nativeSourcePitch);
            });
            for(size_t i=0;i<refs.size();++i)referenceDigests.at(refs[i]->nativeSourcePitch.get())=std::move(digests[i]);
        }
        juce::MemoryOutputStream rawReferences;
        std::function<void(ClipData&)> factorReference=[&](ClipData& clip)
        {
            // Dense points dominate ValueTree allocation. Factor ALL fields,
            // lengths and list boundaries out of this private cache projection.
            // The project serializer, source points and DSP inputs stay intact.
            rawReferences.writeInt64(static_cast<juce::int64>(clip.notes.size()));
            for(auto& n:clip.notes)
            {
                if(auditionIdentity){
                    // Only pitch and tone may be stale. Preserve source F0,
                    // note/clip mutes, timing, envelopes, topology and kernel.
                    n.midiNote=60;n.modulation=n.drift=1;n.formantSemitones=n.breath=n.tension=0;
                    n.wcsTone={};n.pitchControlPoints.clear();n.pitchUserAuthored=false;n.nativePitchHandlesPlaced=false;
                    for(auto& p:n.contour){p.hasManualTarget=false;p.manualTargetCents=0;}
                }
                rawReferences.writeInt64(static_cast<juce::int64>(n.contour.size()));
                for(const auto& p:n.contour)
                {
                    rawReferences.writeDouble(p.timeSeconds);rawReferences.writeFloat(p.relativeCents);
                    rawReferences.writeFloat(p.withoutVibratoCents);rawReferences.writeBool(p.voiced);
                    rawReferences.writeFloat(p.manualTargetCents);rawReferences.writeBool(p.hasManualTarget);
                }
                n.contour.clear();
                for(auto* points:{&n.pitchControlPoints,&n.nativeAuthorPitchBaseline})
                {
                    rawReferences.writeInt64(static_cast<juce::int64>(points->size()));
                    for(const auto& p:*points)
                    {
                        rawReferences.writeDouble(p.timeSeconds);rawReferences.writeFloat(p.targetMidi);
                        rawReferences.writeInt(static_cast<int>(p.shape));rawReferences.writeFloat(p.bezierX1);rawReferences.writeFloat(p.bezierY1);
                        rawReferences.writeFloat(p.bezierX2);rawReferences.writeFloat(p.bezierY2);
                        rawReferences.writeBool(p.diffSingerRestoreSupport);rawReferences.writeBool(p.highPrecisionBezier);
                    }
                    points->clear();
                }
            }
            rawReferences.writeBool(clip.nativeSourcePitch!=nullptr);
            rawReferences.writeBool(clip.nativeSourcePitchComplete);
            if(clip.nativeSourcePitch)
            {
                const auto [at,fresh]=referenceDigests.try_emplace(clip.nativeSourcePitch.get());
                if(fresh)
                {
                    // Exactly the persisted full-file F0 payload, read once per
                    // immutable reference in THIS request, never a pointer/size
                    // cache across edits. Hundreds of CVs often share it.
                    at->second=digestSource(*clip.nativeSourcePitch);
                }
                rawReferences.writeString(at->second);
                // Factor the same bytes out of the codec only in this private
                // key projection. Playback/source data is never changed.
                clip.nativeSourcePitch.reset();
            }
            rawReferences.writeInt(static_cast<int>(clip.parts.size()));
            for(auto& part:clip.parts)factorReference(part);
        };
        for(auto& clip:scope.tracks.front().clips)factorReference(clip);
        std::set<juce::String> noteIds;
        for(const auto& clip:author.clips)for(const auto& note:clip.notes)noteIds.insert(note.id);
        // Connections may be malformed/cross-track: either endpoint touching
        // this track is a dependency. Unrelated tracks' groups must NOT defeat
        // reuse when a material swap adds one local VC or regenerates a hop.
        for(const auto& edge:originalProject.nativeConnections)
            if(noteIds.count(edge.leftNoteId)||noteIds.count(edge.rightNoteId))scope.nativeConnections.push_back(edge);
        for(const auto& group:originalProject.nativeVirtualGroups)
            if(group.trackId==author.id||std::any_of(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),
                [&](const auto& id){return noteIds.count(id)!=0;}))scope.nativeVirtualGroups.push_back(group);
        for(const auto& logical:originalProject.logicalTransitions)
            if(noteIds.count(logical.evidence.frontNoteId)||noteIds.count(logical.evidence.backNoteId))scope.logicalTransitions.push_back(logical);
        for(const auto& merge:originalProject.consonantMerges)
            if(merge.trackId==author.id||noteIds.count(merge.mergedNoteId)||noteIds.count(merge.onsetNoteId))scope.consonantMerges.push_back(merge);
        juce::MemoryOutputStream bytes;
        const auto canonicalBeginMs=juce::Time::getMillisecondCounterHiRes();        if(referencesMs!=nullptr)*referencesMs=canonicalBeginMs-referencesBeginMs;
        bytes.writeString(ProjectModel::canonicalStateFingerprint(scope));
        if(canonicalMs!=nullptr)*canonicalMs=juce::Time::getMillisecondCounterHiRes()-canonicalBeginMs;
        bytes.write(rawReferences.getData(),rawReferences.getDataSize());
        bytes.writeInt64(static_cast<juce::int64>(capturedInvalidation));
        bytes.writeBool(!liveTransport&&anySolo);
        bytes.writeBool(diffSingerExport);
        bytes.writeInt(static_cast<int>(renderComponent));
        bytes.writeString(juce::JSON::toString(dsOptions));
        bytes.writeBool(diagnosticNsfIncrementalRender.value_or(true));
        bytes.writeBool(diagnosticNsfIncrementalRender.has_value());
        bytes.writeBool(diagnosticLegacyUvCarrier.value_or(false));
        bytes.writeBool(diagnosticLegacyUvCarrier.has_value());
        bytes.writeBool(diagnosticSkipSharedPitch.value_or(false));
        bytes.writeString(juce::SystemStats::getEnvironmentVariable("HACHI_NSF_ASSEMBLY_CONTEXT_MS",{}));
        bytes.writeString(juce::SystemStats::getEnvironmentVariable("HACHISHIFTER_NSF_HIFIGAN_MODEL_DIR",{}));
        std::function<void(const ClipData&)> source = [&](const ClipData& clip)
        {
            const auto file=clip.sourceFile;
            stampFile(bytes,file);
            // Runtime expansion/analysis flags are intentionally not all saved
            // by the project codec. Preserve those too, including empty refs.
            bytes.writeString(clip.nativePitchGroupId);
            bytes.writeBool(clip.materialNonlinearStretch);
            bytes.writeBool(clip.nativeSourcePitchComplete);
            bytes.writeBool(clip.nativeSourcePitchPending);
            bytes.writeBool(clip.nativeSourcePitch != nullptr);
            for (const auto& part : clip.parts) source(part);
        };
        for (const auto& clip : author.clips) source(clip);
        bytes.write(commonFiles.getData(),commonFiles.getDataSize());
        if(isWcsPitch(author.pitchAlgorithm)){
            std::call_once(wcsStampOnce,[&]{
                wcsFiles.writeString(backend::wcs_neural::identity(hifiganModelDirectory,false));
                wcsFiles.writeString(backend::wcs_neural::identity(hifiganModelDirectory,true));
            });
            bytes.write(wcsFiles.getData(),wcsFiles.getDataSize());
        }
        const auto hashBeginMs=juce::Time::getMillisecondCounterHiRes();
        if(stampMs!=nullptr)*stampMs=hashBeginMs-canonicalBeginMs-(canonicalMs?*canonicalMs:0.);
        const auto digest=juce::SHA256(bytes.getData(),bytes.getDataSize()).toHexString();
        if(hashMs!=nullptr)*hashMs=juce::Time::getMillisecondCounterHiRes()-hashBeginMs;
        return digest;
    };
    // Per-track dependency keys are pure functions of this immutable request:
    // each one builds its own key projection and its own F0 reference memo.
    // Preparing them on one thread made a multi-track project pay one whole
    // track serialisation + hashes after another before the first render could
    // even be scheduled. They are computed here on fixed workers; the serial
    // loop below still decides reuse, publishes in the original track order and
    // falls back to the inline computation whenever a slot is missing.
    struct TrackPreparationPrescan
    {
        bool keyReady = false;
        juce::String dependencyKey;
        double referencesMs = 0.0, canonicalMs = 0.0, stampMs = 0.0, hashMs = 0.0;
    };
    std::vector<TrackPreparationPrescan> trackPrescan(project.tracks.size());
    const auto preparationWorkers = perfTrackPreparationWorkers();
    if (preparationWorkers > 1)
    {
        const auto prescanBeginMs = juce::Time::getMillisecondCounterHiRes();
        juce::CriticalSection digestMerge;
        perfParallelFor(project.tracks.size(), preparationWorkers, [&](std::size_t index)
        {
            const auto& track = project.tracks[index];
            if (!prepareTrack(track))
                return;
            if (track.scoreReferenceOnly || track.clips.empty()) return;
            const auto author = std::find_if(originalProject.tracks.begin(), originalProject.tracks.end(),
                [&](const auto& candidate) { return candidate.id == track.id; });
            if (trackUsesVoicebankSynthesis(track) || trackIsDiffSinger(track)
                || author == originalProject.tracks.end())
                return;
            std::map<const void*,juce::String> localDigests;
            trackPrescan[index].dependencyKey = preparationKey(*author, localDigests,
                &trackPrescan[index].referencesMs,&trackPrescan[index].canonicalMs,
                &trackPrescan[index].stampMs,&trackPrescan[index].hashMs);
            trackPrescan[index].keyReady = true;
            if (!localDigests.empty())
            {
                const juce::ScopedLock lock(digestMerge);
                for (const auto& [pointer, digest] : localDigests)
                    sourceReferenceDigests.try_emplace(pointer, digest);
            }
        });
        trace("per-track preparation keys ready workers=" + juce::String(preparationWorkers)
            + " tracks=" + juce::String(static_cast<int>(project.tracks.size()))
            + " elapsed_ms=" + juce::String(juce::Time::getMillisecondCounterHiRes() - prescanBeginMs, 3));
    }
    // Fine-grained attribution for the per-clip preparation loop (HACHI_PREP_TRACE=1).
    // Every mark is a pure clock read; with the gate off nothing but one predictable
    // branch per mark is executed, so the measured build is otherwise the same code.
    const auto prepTrace = juce::SystemStats::getEnvironmentVariable("HACHI_PREP_TRACE",{}).trim()=="1";
    enum PrepClipSlot : int
    {
        SegReader=0, SegClipCopy, SegLeadProbe, SegBindings, SegVirtualOnly, SegWaveHash,
        SegDeclick, SegNeighbourFade, SegRenderKey, SegMakeRequest, SegPreserveCheck,
        SegRenderClipCopy, SegRequestClipCopy, SegCacheLookup, SegSubmit, SegNotesClear,
        SegCacheKeyCopy, SegCacheKeySets, SegCacheMapLookup,
        SegSlotCount
    };
    static const char* const prepClipSlotNames[SegSlotCount] = {
        "reader-lookup","clipdata-copy","leading-silence-probe","virtual-bindings","virtual-only-check",
        "waveform-hash","declick-handover","neighbour-fades","render-key","make-request","preserve-check",
        "render-clip-copy","request-clip-copy","cache-lookup","submit-render","notes-clear",
        "cache-key-build","cache-key-set-inserts","cache-key-map-lookup" };
    double prepClipSegMs[SegSlotCount] = {};
    long long prepClipProbeClips = 0, prepClipProbeMs = 0;
    std::size_t prepClipKeyBytesMax = 0;
    unsigned long long prepClipKeyBytesTotal = 0;
    const auto segMark = [prepTrace] { return prepTrace ? juce::Time::getMillisecondCounterHiRes() : 0.0; };
    const auto segAdd = [prepTrace,&prepClipSegMs](int slot, double from)
    { if(prepTrace) prepClipSegMs[slot]+=juce::Time::getMillisecondCounterHiRes()-from; };
    for (std::size_t trackIndex = 0; trackIndex < project.tracks.size(); ++trackIndex)
    {
        const auto& track = project.tracks[trackIndex];
        auto meter = std::make_shared<std::atomic<float>>(0.0f);
        trackMeters[track.id.toStdString()] = meter;
        if (!prepareTrack(track))
            continue;
        // A score reference lane is drawn only; it must never render, meter or
        // be auditioned, whatever its mute/solo state happens to say.
        if(track.scoreReferenceOnly)continue;
        const bool vocalTrack=trackShowsAllNativeRegions(track);
        std::set<juce::String> routedNotes;
        for(const auto& g:project.nativeVirtualGroups)if(g.trackId==track.id)routedNotes.insert(g.orderedNoteIds.begin(),g.orderedNoteIds.end());
        for(const auto& e:project.nativeConnections){routedNotes.insert(e.leftNoteId);routedNotes.insert(e.rightNoteId);}
        const auto autoFades=vocal::automatic(track,routedNotes);
        const auto applyLevel=[&](ClipData& c){
            if(!vocalTrack)return;
            if(track.normalizeVolume)c.gain*=nativeLevelGain(c,true);
            vocal::applyAutomatic(c,autoFades);
        };
        if(const auto it=dry.find(track.id);it!=dry.end()&&renderComponent==WavExportComponent::full)
            for(const auto* clip:it->second)
            {
                if(clip->muted)continue;
                auto& reader=readers[clip->sourceFile.getFullPathName().toStdString()];
                if(!reader)reader=backend::openProjectReader(formatManager,clip->sourceFile);
                if(!reader){nativeSourceEdgeError+="Unreadable splice audio: "+clip->sourceFile.getFileName()+"; ";continue;}
                auto direct=std::make_unique<LoadedClip>();direct->clip=*clip;
                direct->rawSpliceEnvelope=std::any_of(clip->notes.begin(),clip->notes.end(),[](const auto& n){
                    return !n.amplitudeEnvelope.empty()||n.gain!=1.f||n.amplitudeEnvelopeBasePercent!=100.f||n.nativeEnvelope.mode!=0;});
                applyLevel(direct->clip);
                direct->prepareSpliceFades();
                direct->reader=reader;direct->accompaniment=true;direct->trackId=track.id.toStdString();
                direct->trackGain=track.volume;direct->trackPan=juce::jlimit(-1.f,1.f,track.pan);direct->meter=meter;
                loadedClips.push_back(std::move(direct));
            }
        if(track.clips.empty())continue;
        const auto trackCacheId = track.id.toStdString();
        const auto author = std::find_if(originalProject.tracks.begin(), originalProject.tracks.end(),
            [&](const auto& candidate) { return candidate.id == track.id; });
        const bool reusableNative = !trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track)
            && author != originalProject.tracks.end();
        const auto dependencyKeyBeginMs = juce::Time::getMillisecondCounterHiRes();
        const auto dependencyKey = !reusableNative ? juce::String{}
            : trackPrescan[trackIndex].keyReady ? trackPrescan[trackIndex].dependencyKey
            : preparationKey(*author, sourceReferenceDigests);
        if (reusableNative)
            trace("track " + track.id + " preparation key done ms="
                + juce::String(juce::Time::getMillisecondCounterHiRes() - dependencyKeyBeginMs, 3)
                + (trackPrescan[trackIndex].keyReady ? " prescan=1" : " prescan=0")
                + " profile references=" + juce::String(trackPrescan[trackIndex].referencesMs, 3)
                + " canonical=" + juce::String(trackPrescan[trackIndex].canonicalMs, 3)
                + " stamps=" + juce::String(trackPrescan[trackIndex].stampMs, 3)
                + " sha=" + juce::String(trackPrescan[trackIndex].hashMs, 3));
        const auto cachedTrack = preparedTracks.find(trackCacheId);
        if (reusableNative && cachedTrack != preparedTracks.end() && cachedTrack->second.dependencyKey == dependencyKey
            && std::all_of(cachedTrack->second.renders.begin(), cachedTrack->second.renders.end(), [&](const auto& item)
            {
                const auto live = renderCache.find(item.first);
                return live != renderCache.end() && live->second == item.second
                    && (item.second->ready.load(std::memory_order_acquire)
                        || (item.second->scheduled.load(std::memory_order_acquire)
                            && !item.second->finished.load(std::memory_order_acquire)));
            }))
        {
            const auto& cached = cachedTrack->second;
            for(auto& [key,spans]:cached.placements)placements[key].insert(placements[key].end(),spans.begin(),spans.end());
            update.reused+=unsigned(cached.placements.size());
            // Attribution probes for the template copy (HACHI_PREP_TRACE=1). The probe
            // performs one extra throwaway ClipData copy per template so the share of
            // the copy that is really the score payload can be read directly; it is
            // never allocated with the gate off.
            double reuseCopyMs = 0.0, reuseClipDataMs = 0.0;
            long long reuseNotes = 0, reuseParts = 0, reuseScratchSamples = 0, reuseMaps = 0;
            for (const auto& entry : cached.clips)
            {
                if (prepTrace)
                {
                    ++prepClipProbeClips;
                    reuseNotes += static_cast<long long>(entry.clip.notes.size());
                    reuseParts += static_cast<long long>(entry.clip.parts.size());
                    reuseScratchSamples += entry.scratch.getNumSamples();
                    reuseMaps += static_cast<long long>(entry.clip.sourceTimeMap.size()
                        + entry.clip.nativeTrimClock.size() + entry.clip.gainEnvelope.size());
                    const auto probeBegin = juce::Time::getMillisecondCounterHiRes();
                    const ClipData probe(entry.clip);
                    reuseClipDataMs += juce::Time::getMillisecondCounterHiRes() - probeBegin;
                    juce::ignoreUnused(probe);
                }
                const auto copyBegin = juce::Time::getMillisecondCounterHiRes();
                auto loaded = std::make_unique<LoadedClip>(entry);
                reuseCopyMs += juce::Time::getMillisecondCounterHiRes() - copyBegin;
                loaded->meter = meter;
                if (loaded->nativeScoreMaterial) nativeScorePrerollStart = std::min(nativeScorePrerollStart, loaded->clip.startSeconds);
                loadedClips.push_back(std::move(loaded));
            }
            if (prepTrace)
            {
                prepClipProbeMs += static_cast<long long>(reuseClipDataMs);
                trace("reuse copy breakdown clips=" + juce::String(static_cast<int>(cached.clips.size()))
                    + " total_ms=" + juce::String(reuseCopyMs, 3)
                    + " clipdata_copy_ms=" + juce::String(reuseClipDataMs, 3)
                    + " notes=" + juce::String(static_cast<int>(reuseNotes))
                    + " parts=" + juce::String(static_cast<int>(reuseParts))
                    + " source_and_trim_points=" + juce::String(static_cast<int>(reuseMaps))
                    + " scratch_samples=" + juce::String(static_cast<int>(reuseScratchSamples)));
            }
            const auto reuseRendersBegin = juce::Time::getMillisecondCounterHiRes();
            for (const auto& [key, state] : cached.renders) activeRenderKeys.insert(key);
            const auto reuseTraceBeginMs = juce::Time::getMillisecondCounterHiRes();
            for (const auto& row : cached.sourceTrace) mld5SourceSessionTrace.add(row);
            nativeSourceEdgeError += cached.warning;
            ++reusedTracks;
            trace("track " + track.id + " preparation reused");
            trace("track " + track.id + " reuse non-copy stages ms: renderKeys="
                + juce::String(reuseTraceBeginMs - reuseRendersBegin, 3)
                + " sourceTrace=" + juce::String(juce::Time::getMillisecondCounterHiRes() - reuseTraceBeginMs, 3)
                + " total=" + juce::String(juce::Time::getMillisecondCounterHiRes() - dependencyKeyBeginMs, 3));
            trace("track " + track.id + " reuse artifacts copied ms="
                + juce::String(juce::Time::getMillisecondCounterHiRes() - dependencyKeyBeginMs, 3));
            continue;
        }
        ++builtTracks;
        const auto trackLoadedBegin = loadedClips.size();
        const auto trackTraceBegin = mld5SourceSessionTrace.size();
        const auto trackWarningBegin = nativeSourceEdgeError.length();
        std::unordered_set<std::string> trackRenderKeys;
        backend::PlaybackRenderQueue::Placements trackPlacements;
        const auto place=[&](const std::string& key,double a,double b,bool reuse){
            if(!reusableNative)return;
            trackPlacements[key].emplace_back(a,b);placements[key].emplace_back(a,b);
            if(reuse)++update.reused;else ++update.submitted;
        };
        const auto nativeEnvelopes = nativeSharedEnvelopes(track);
        std::vector<const ClipData*> orderedClips;
        orderedClips.reserve(track.clips.size());
        for (const auto& clip : track.clips) orderedClips.push_back(&clip);
        // Empty tracks have no render requests or OTO dependencies to stamp.
        if (orderedClips.empty()) continue;
        std::stable_sort(orderedClips.begin(), orderedClips.end(), [](const auto* left, const auto* right)
        {
            return left->startSeconds < right->startSeconds;
        });
        std::map<juce::String,std::vector<NativeSourceEdgeSpan>> sourceEdgeSpans;
        std::vector<backend::SilentPhrasePlan::Span> occupied;
        if(trackShowsAllNativeRegions(track)&&(track.pitchAlgorithm==PitchAlgorithm::mld5
            ||track.pitchAlgorithm==PitchAlgorithm::mld3||track.pitchAlgorithm==PitchAlgorithm::mld3Smooth
            ||track.pitchAlgorithm==PitchAlgorithm::psola||trackIsSpeech(track)
            ||track.pitchAlgorithm==PitchAlgorithm::nsfHifigan||isWcsPitch(track.pitchAlgorithm)))
        {
            for(const auto* c:orderedClips)if(!c->muted)
            {
                // An unbound score container can cover the entire song. It
                // contributes only its notes, not audio throughout its extent.
                if(c->sourceFile!=juce::File{}&&!c->sourceFile.hasFileExtension("ust;ustx;mid;midi"))
                    occupied.emplace_back(c->startSeconds,c->startSeconds+c->durationSeconds);
                for(const auto& n:c->notes)occupied.emplace_back(c->startSeconds+n.startSeconds,c->startSeconds+n.startSeconds+n.durationSeconds);
            }
            for(const auto& group:virtualGroups)if(group.trackId==track.id&&!group.plan.members.empty())
            {
                auto a=group.plan.members.front().from,b=group.plan.members.front().to;
                for(const auto& m:group.plan.members){a=std::min(a,m.from);b=std::max(b,m.to);}
                occupied.emplace_back(a,b);
            }
        }
        const backend::SilentPhrasePlan phrases(std::move(occupied));
        const auto phraseTrack=track.id.toStdString();
        const auto original=std::find_if(sourceProject.tracks.begin(),sourceProject.tracks.end(),[&](const auto& candidate){return candidate.id==track.id;});
        std::vector<ResolvedNativeOverlapBoundary> overlapBoundaries;
        std::set<juce::String> explicitAssemblyClips;
        juce::String overlapIssue;
        if(original!=sourceProject.tracks.end()&&!resolveNativeRenderOverlaps(*original,sourceProject.nativeConnections,
            overlapBoundaries,explicitAssemblyClips,overlapIssue))
        {nativeSourceEdgeError+="Invalid native overlap assembly ["+track.id+"]: "+overlapIssue+"; ";continue;}
        // Native-overlap edges require the true compound/source proof, which
        // rendering's expanded child track intentionally no longer contains.
        // Keep the legacy path exact unless an explicit physical assembly exists.
        const auto& pitchAuthority=overlapBoundaries.empty()?track:*original;
        NativePreparationContext renderPreparation(track,&preparationStats),physicalPreparation(pitchAuthority,&preparationStats);
        auto* keyPreparation=(&pitchAuthority==&track)?&renderPreparation:&physicalPreparation;
        const auto trackBeginMs=juce::Time::getMillisecondCounterHiRes();
        trace("track "+track.id+" shared pitch BEGIN");
        auto nativePitchLines=trackShowsAllNativeRegions(track)?sharedPitchLines(pitchAuthority,project.nativeConnections):SharedPitchLines{};
        trace("track "+track.id+" shared pitch END");
        auto virtualPitchCurves=nativeVirtualResolvedPitchCurves(virtualGroups,track.id);
        trace("track "+track.id+" virtual pitch curves ready elapsed_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-trackBeginMs,3)
            +" track="+track.id+" clips="+juce::String(static_cast<int>(orderedClips.size())));
        // Same resolved target authority as the offline prepared-request probe.
        applyNativeVirtualPitchStages(pitchAuthority,virtualGroups,nativePitchLines,virtualPitchCurves);
        ensureAuthorHashes(track.id);
        // One note-id -> curve map for the whole track, built after the stages
        // above have finished rewriting the curves.
        const auto virtualPitchSuffixIndex=prepIndexVirtualPitchSuffix()
            ?std::make_optional(buildNativeVirtualPitchSuffixIndex(virtualPitchCurves))
            :std::optional<NativeVirtualPitchSuffixIndex>();
        const auto* virtualPitchSuffixIndexPtr=virtualPitchSuffixIndex?&*virtualPitchSuffixIndex:nullptr;
        trace("track "+track.id+" virtual pitch suffix index curves="
            +juce::String(static_cast<int>(virtualPitchCurves.size()))
            +" indexed="+(virtualPitchSuffixIndexPtr!=nullptr?"1":"0")
            +" affectedIds="+juce::String(static_cast<juce::int64>(std::accumulate(
                virtualPitchCurves.begin(),virtualPitchCurves.end(),std::size_t{0},
                [](std::size_t sum,const auto& curve){return sum+curve.affectedNoteIds.size();})))
            +" curvePoints="+juce::String(static_cast<juce::int64>(std::accumulate(
                virtualPitchCurves.begin(),virtualPitchCurves.end(),std::size_t{0},
                [](std::size_t sum,const auto& curve){return sum+curve.points.size();}))));
        const bool hasSourceEdges=trackShowsAllNativeRegions(track)&&std::any_of(orderedClips.begin(),orderedClips.end(),[](const auto* clip)
        {return !clip->muted&&std::any_of(clip->notes.begin(),clip->notes.end(),[](const auto& note){return note.nativePronunciationEdges.has_value();});});
        if(hasSourceEdges)
        {
            std::vector<juce::String> actualIds;
            for(const auto* clip:orderedClips)if(!clip->muted&&clip->sourceFile.existsAsFile())for(const auto& note:clip->notes)
                if(note.nativeScoreMaterialAligned||(note.startSeconds<clip->durationSeconds&&note.startSeconds+note.durationSeconds>0))actualIds.push_back(note.id);
            NativeSourceEdgePlan plan;juce::String error;
            bool valid=original!=sourceProject.tracks.end()&&!actualIds.empty()&&resolveNativeSourceEdgePlan(*original,actualIds,plan,error);
            std::set<std::size_t> suppressedEntries,suppressedExits;
            if(valid)for(const auto& boundary:overlapBoundaries)
            {
                const auto a=std::find_if(plan.members.begin(),plan.members.end(),[&](const auto& member){return member.noteId==boundary.leftNoteId;});
                const auto b=std::find_if(plan.members.begin(),plan.members.end(),[&](const auto& member){return member.noteId==boundary.rightNoteId;});
                if(a!=plan.members.end())suppressedExits.insert(a->component);
                if(b!=plan.members.end())suppressedEntries.insert(b->component);
            }
            if(valid)for(const auto& member:plan.members)
            {
                const auto owner=std::find_if(orderedClips.begin(),orderedClips.end(),[&](const auto* clip){return clip->id==member.expandedClipId;});
                if(owner==orderedClips.end()||(*owner)->sourceFile!=member.sourceFile){valid=false;error="Source-edge expanded owner changed";break;}
                const auto& clip=**owner;
                const auto note=std::find_if(clip.notes.begin(),clip.notes.end(),[&](const auto& value){return value.id==member.noteId&&value.materialAudioId==member.audioId&&value.materialRegionId==member.regionId;});
                if(note==clip.notes.end()){valid=false;error="Source-edge note binding changed";break;}
                NativeSourceEdgeSpan span;span.begin=member.supportFromTargetSeconds-clip.startSeconds;span.end=member.supportToTargetSeconds-clip.startSeconds;
                span.entryWindowActive=member.entryWindowActive&&!suppressedEntries.count(member.component);
                span.exitWindowActive=member.exitWindowActive&&!suppressedExits.count(member.component);
                span.entryFrom=member.entryFromTargetSeconds-clip.startSeconds;span.entryTo=member.entryToTargetSeconds-clip.startSeconds;
                span.exitFrom=member.exitFromTargetSeconds-clip.startSeconds;span.exitTo=member.exitToTargetSeconds-clip.startSeconds;
                span.termination=member.terminationTargetSeconds-clip.startSeconds;
                // Activated component windows can cross retained source slices.
                // Their anchors remain on the common component clock, including
                // negative local time in a later child. Only this member's real
                // coverage must lie within the expanded owner.
                if(span.begin< -1.e-7||span.end>clip.durationSeconds+1.e-7
                    ||(span.entryWindowActive&&(!std::isfinite(span.entryFrom)||!std::isfinite(span.entryTo)||span.entryTo<=span.entryFrom))
                    ||(span.exitWindowActive&&(!std::isfinite(span.exitFrom)||!std::isfinite(span.exitTo)||!std::isfinite(span.termination)||span.exitTo<=span.exitFrom)))
                {valid=false;error="Invalid source-edge component window binding";break;}
                sourceEdgeSpans[clip.id].push_back(span);
            }
            if(valid)for(auto& [id,spans]:sourceEdgeSpans)
            {
                std::sort(spans.begin(),spans.end(),[](const auto& a,const auto& b){return a.begin<b.begin;});
                for(std::size_t i=1;i<spans.size();++i)if(spans[i].begin<spans[i-1].end-1.e-7)
                {valid=false;error="Overlapping source-edge ownership in one physical clip";break;}
            }
            if(!valid)
            {
                if(nativeSourceEdgeError.isNotEmpty())nativeSourceEdgeError+="; ";
                nativeSourceEdgeError+="Native source edges ["+track.id+"]: "+error;
                continue; // explicit invalid opt-in never silently renders with legacy guessed edges
            }
        }
        const auto bankPath = trackUsesVoicebankSynthesis(track)
            ? track.voicebankDirectory.getFullPathName().toStdString() : std::string{};
        auto [updateStamp, firstTrack] = updateBankStamps.try_emplace(bankPath);
        if (firstTrack) {
            updateStamp->second = voicebankRenderStamp(track);
            if (trackUsesVoicebankSynthesis(track)) {
                auto [it, inserted] = voicebankRenderStamps.try_emplace(bankPath, updateStamp->second);
                if (!inserted && it->second != updateStamp->second) {
                    it->second = updateStamp->second;
                    changedBanks.insert(bankPath);
                    backend::UtauRenderer::recheckVoicebankFiles(track.voicebankDirectory);
                }
            }
        }
        const auto& bankStamp = updateStamp->second;
        std::optional<VoicebankPitchPlan> pitchPlan;
        const auto bankChanged = changedBanks.contains(bankPath);
        const auto count = orderedClips.size();
        // stretchSpliceThenPitch: a chain of clips joined by Melodyne pitch
        // joins is decoded in one pass instead of being spliced afterwards.
        // The native WCS carrier also spans a continuous same-source phrase.
        struct PendingGroup
        {
            std::vector<const ClipData*> clips;
            std::vector<std::shared_ptr<RenderedClip>> rendered;
            std::vector<std::shared_ptr<LoadedClip>> loaded;
            std::optional<backend::Mld5FileRenderRequest> mld5Request;
        };
        std::vector<PendingGroup> pendingGroups;
        std::vector<bool> inGlideGroup(count, false),mld5InnerStart(count,false),mld5InnerEnd(count,false),mld5TouchIn(count,false),mld5TouchOut(count,false);
        const auto mergedMode = track.compose && !track.accompaniment
            && (track.renderOrder == RenderOrder::stretchSpliceThenPitch || track.mergeContiguousSource)
            && (track.pitchAlgorithm == PitchAlgorithm::nsfHifigan || (isWcsPitch(track.pitchAlgorithm)&&trackShowsAllNativeRegions(track)
                &&(renderComponent==WavExportComponent::full||backend::wcsHasComponents(wcsBackend(track.pitchAlgorithm)))));
        if (mergedMode)
            for (auto& chain : glideChains(orderedClips))
            {
                // Explicit virtual assembly always owns its support, regardless
                // of the legacy per-clip/merged rendering preference.
                if(std::any_of(chain.begin(),chain.end(),[&](const auto* clip)
                    {return std::any_of(clip->notes.begin(),clip->notes.end(),[&](const auto& n){return virtualBindings.count(n.id)!=0;});}))continue;
                PendingGroup group;
                for (const auto* member : chain)
                {
                    group.clips.push_back(member);
                    for (std::size_t index = 0; index < count; ++index)
                        if (orderedClips[index] == member) { inGlideGroup[index] = true; break; }
                }
                pendingGroups.push_back(std::move(group));
            }
        if(track.compose&&!track.accompaniment&&usesMldSourceSession(track)
            &&(track.mergeContiguousSource||track.renderOrder==RenderOrder::stretchSpliceThenPitch))
        {
            // MLD5 owns a continuous physical source session, not NSF's legacy
            // concatenated-duration glide phrase. Overlaps retain timeline time.
            std::map<juce::String,juce::String> owners;
            if(original!=sourceProject.tracks.end())for(const auto& parent:original->clips)
            {
                if(parent.parts.empty())owners[parent.id]=track.id+":"+parent.id;
                else for(const auto& part:parent.parts)owners[parent.id+":"+part.id]=track.id+":"+parent.id+(parent.nativeAudioLinked?juce::String{}:":"+part.id); // explicit shared-warp parent is source-use proof
            }
            struct Bucket{std::vector<const ClipData*> clips;std::vector<backend::Mld5FileRenderRequest> requests;Mld5ContinuousSourcePlan plan;};
            std::vector<Bucket> buckets;std::map<juce::String,double> rates;
            std::map<juce::String,juce::StringArray> rejectedCandidates;
            for(const auto* clip:orderedClips)
            {
                if(clip->muted||clip->notes.empty()||!clip->sourceFile.existsAsFile()||std::any_of(clip->notes.begin(),clip->notes.end(),[&](const auto& n){return virtualBindings.count(n.id)!=0;}))continue;
                const auto path=clip->sourceFile.getFullPathName();if(!rates.count(path)){std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(clip->sourceFile));rates[path]=reader?reader->sampleRate:48000.;}
                auto request=makeRenderRequest(*clip,track,hifiganModelDirectory,inferenceConfiguration,false,false,&nativePitchLines,&nativeEnvelopes);request.exportComponent=renderComponent;
                bool appended=false;
                for(auto bucket=buckets.rbegin();bucket!=buckets.rend();++bucket)
                {
                    if(bucket->clips.front()->sourceFile!=clip->sourceFile)continue;
                    auto clips=bucket->clips;auto requests=bucket->requests;clips.push_back(clip);requests.push_back(request);
                    auto plan=planMld5ContinuousSource(clips,requests,owners,rates[path]);if(!plan.ready){rejectedCandidates[clip->id].addIfNotAlreadyThere(bucket->clips.front()->id+" -> "+clip->id+": "+plan.error);continue;}
                    bucket->clips=std::move(clips);bucket->requests=std::move(requests);bucket->plan=std::move(plan);appended=true;break;
                }
                if(!appended)buckets.push_back({{clip},{std::move(request)},{}});
            }
            for(const auto& bucket:buckets)for(const auto* member:bucket.clips)
            {
                auto* row=new juce::DynamicObject();row->setProperty("track",track.id);row->setProperty("clip",member->id);row->setProperty("file",member->sourceFile.getFullPathName());
                row->setProperty("physicalOwner",owners[member->id]);row->setProperty("sourceUse",member->materialSourceUsageGroupId);
                row->setProperty("session",track.id+":"+bucket.clips.front()->id);row->setProperty("continuous",bucket.plan.ready);row->setProperty("members",int(bucket.clips.size()));
                row->setProperty("assignment",bucket.plan.ready?"continuous-source-session":"standalone-source-request");
                row->setProperty("mld5UseNativeGrid",track.mld5UseNativeGrid);
                row->setProperty("rendererIdentity",track.pitchAlgorithm==PitchAlgorithm::psola ? juce::String(backend::PsolaRenderer::implementationId)
                    :trackIsSpeech(track) ? juce::String(backend::speechRendererId) :track.pitchAlgorithm==PitchAlgorithm::mld5
                    ?juce::String(backend::Mld5Renderer::implementationIdFor(track.mld5UseNativeGrid))
                    :juce::String(track.pitchAlgorithm==PitchAlgorithm::mld3?"mld3-crisp":"mld3-smooth"));
                row->setProperty("targetStart",member->startSeconds);row->setProperty("targetEnd",member->startSeconds+member->durationSeconds);
                row->setProperty("sourceStart",member->sourceOffsetSeconds);row->setProperty("sourceEnd",member->sourceOffsetSeconds+member->sourceDurationSeconds);
                row->setProperty("queueStateKnown",false);row->setProperty("componentIdentityOrigin","Hachi source-use; original Melodyne component queue not reconstructed");
                juce::Array<juce::var> rejected;for(const auto& why:rejectedCandidates[member->id])rejected.add(why);row->setProperty("rejectedCandidates",juce::var(rejected));
                juce::Array<juce::var> notes;for(const auto& note:member->notes)notes.add(note.id);row->setProperty("notes",juce::var(notes));
                if(member==bucket.clips.front())
                {
                    const auto& request=bucket.plan.ready?bucket.plan.merged:bucket.requests.front();auto* control=new juce::DynamicObject();
                    control->setProperty("sourceOffset",request.sourceOffsetSeconds);control->setProperty("sourceDuration",request.sourceDurationSeconds);control->setProperty("targetDuration",request.targetDurationSeconds);control->setProperty("framePeriodMs",request.framePeriodMs);
                     control->setProperty("diagnosticPiecewisePitch",bool(request.diagnosticPiecewisePitch));
                    const auto lane=[](const std::vector<float>& values){juce::Array<juce::var> result;for(float value:values)result.add(value);return juce::var(result);};
                    control->setProperty("sourceMidi",lane(request.sourceMidi));control->setProperty("targetMidi",lane(request.targetMidi));control->setProperty("formant",lane(request.formantSemitones));control->setProperty("gain",lane(request.noteGain));control->setProperty("robust",lane(request.robustPitchCurve));control->setProperty("sourceMidiHint",lane(request.mld5SourceMidiHint));control->setProperty("targetMidiIntent",lane(request.mld5TargetMidiIntent));
                    juce::Array<juce::var> clock;for(const auto& p:request.timeMap){juce::Array<juce::var> pair;pair.add(p.targetSeconds);pair.add(p.sourceSeconds);clock.add(juce::var(pair));}control->setProperty("timeMap",juce::var(clock));row->setProperty("request",juce::var(control));
                }
                mld5SourceSessionTrace.add(juce::var(row));
            }
            for(auto& bucket:buckets)if(bucket.plan.ready)
            {
                PendingGroup group;group.clips=bucket.plan.clips;group.mld5Request=std::move(bucket.plan.merged);
                for(const auto* member:group.clips)for(std::size_t i=0;i<count;++i)if(orderedClips[i]==member)
                {inGlideGroup[i]=true;mld5InnerStart[i]=member->startSeconds>bucket.plan.startSeconds+1.e-9;mld5InnerEnd[i]=member->startSeconds+member->durationSeconds<bucket.plan.endSeconds-1.e-9;}
                for(std::size_t edge=1;edge<group.clips.size();++edge)
                {
                    const auto* left=group.clips[edge-1];const auto* right=group.clips[edge];
                    if(left->crossfadeOutSeconds<=1.e-9||right->crossfadeInSeconds<=1.e-9||std::abs(left->startSeconds+left->durationSeconds-right->startSeconds)>1.e-7)continue;
                    // The SAME rendered stream already owns this touching join.
                    // Applying two disjoint halves of a successive-join crossfade
                    // would fade to zero twice, not crossfade two overlapping voices.
                    // Only join weights are redundant; explicit author fades remain.
                    for(std::size_t i=0;i<count;++i){if(orderedClips[i]==left)mld5TouchOut[i]=true;if(orderedClips[i]==right)mld5TouchIn[i]=true;}
                }
                pendingGroups.push_back(std::move(group));
            }
        }
        const auto clipLoopBeginMs=juce::Time::getMillisecondCounterHiRes();
        if(prepTrace) for(int slot=0;slot<SegSlotCount;++slot) prepClipSegMs[slot]=0.0;
        for (std::size_t clipIndex = 0; clipIndex < count; ++clipIndex)
        {
            const auto& clip = *orderedClips[clipIndex];
            // A voicebank track drives synthesis from note labels + OTO rather
            // than a placed recording.  It may synthesise through the classic
            // resampler (PitchAlgorithm::utau) or natively through the one
            // NSF-HiFiGAN renderer (nsfHifigan + a voicebank directory).  Both
            // need the same note-driven request path; only the final render
            // call differs.
            const auto classicUtau = !track.accompaniment && track.pitchAlgorithm == PitchAlgorithm::utau;
            const auto nsfVoicebank = trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track)
                && effectiveUtauOutputEngine(track, defaultUtauOutputEngine) == UtauOutputEngine::pcNsfHifigan;
            const auto utauTrack = classicUtau || nsfVoicebank;
            if (clip.muted || (!utauTrack && !clip.sourceFile.existsAsFile())) continue;
            const auto segReaderBegin = segMark();
            std::shared_ptr<juce::AudioFormatReader> reader;
            if (!utauTrack)
            {
                const auto sourceKey = clip.sourceFile.getFullPathName().toStdString();
                reader = readers[sourceKey];
                if (reader == nullptr)
                {
                    reader=backend::openProjectReader(formatManager,clip.sourceFile);
                    if (reader == nullptr) continue;
                    readers[sourceKey] = reader;
                }
            }
            segAdd(SegReader, segReaderBegin);
            const auto segClipCopyBegin = segMark();
            auto loaded = std::make_unique<LoadedClip>();
            loaded->clip = clip;
            // Independent onset gains would keep the PSOLA stems from summing
            // back to the full mix. Speech also retains its original dynamics.
            loaded->preserveSourceDynamics = track.pitchAlgorithm==PitchAlgorithm::psola || trackIsSpeech(track);
            segAdd(SegClipCopy, segClipCopyBegin);
            // The request, virtual handovers and PCM all use the original
            // clip's clock. Advancing just the mixer copy exhausts rendered
            // PCM early. Keep the old probe for explicit A/B diagnosis only.
            const auto segLeadBegin = segMark();
            // HACHI_PREP_LEAD_PROBE=0 restores the historic probe: a fresh
            // AudioFormatManager per clip, a reopen of the source file that
            // bypasses the preparation-local reader cache, the per-clip
            // environment reads and the unconditional stderr "preshift" print
            // (its formatting cost is paid even when stderr is discarded).
            // The measurement itself is unchanged: the cached reader decodes the
            // same immutable file with the same JUCE code into the same buffer,
            // so the resulting shift is bit-for-bit the same.
            static const bool leadProbeReuse=juce::SystemStats::getEnvironmentVariable(
                "HACHI_PREP_LEAD_PROBE",{}).trim()!="0";
            static const bool leadProbeAlignOn=juce::SystemStats::getEnvironmentVariable(
                "HACHI_MLD5_TEST_ALIGN_LEAD",{}).trim()=="1";
            static const double leadProbeAlignCapMs=juce::SystemStats::getEnvironmentVariable(
                "HACHI_MLD5_TEST_ALIGN_LEAD_MAX_MS",{}).getDoubleValue();
            const bool shiftLeadingSilence = !clip.notes.empty() && !track.accompaniment && !inGlideGroup[clipIndex]
                &&(track.pitchAlgorithm==PitchAlgorithm::mld5||track.pitchAlgorithm==PitchAlgorithm::mld3)
                &&(leadProbeReuse?leadProbeAlignOn
                    :juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_ALIGN_LEAD",{}).trim()=="1")
                &&clip.sourceFile.existsAsFile();
            if(shiftLeadingSilence)
            {
                juce::AudioFormatReader* leadReader=nullptr;
                std::unique_ptr<juce::AudioFormatManager> leadFormats;
                std::unique_ptr<juce::AudioFormatReader> leadOwned;
                if(leadProbeReuse)
                {
                    const auto sourceKey=clip.sourceFile.getFullPathName().toStdString();
                    if(const auto found=readers.find(sourceKey);found!=readers.end())
                        leadReader=found->second.get();
                    else
                    {
                        std::shared_ptr<juce::AudioFormatReader> created=backend::openProjectReader(formatManager,clip.sourceFile);
                        if(created!=nullptr)
                        {
                            leadReader=created.get();
                            readers[sourceKey]=std::move(created);
                        }
                    }
                }
                else
                {
                    leadFormats=std::make_unique<juce::AudioFormatManager>();
                    leadFormats->registerBasicFormats();
                    leadOwned=backend::openProjectReader(*leadFormats,clip.sourceFile);
                    leadReader=leadOwned.get();
                }
                if(leadReader!=nullptr)
                {
                    const auto rate=leadReader->sampleRate;
                    const auto from=juce::int64(std::llround(clip.sourceOffsetSeconds*rate));
                    const auto count=std::min<juce::int64>(juce::int64(rate*0.06),
                        std::max<juce::int64>(0,leadReader->lengthInSamples-from));
                    if(count>8)
                    {
                        juce::AudioBuffer<float> probe(1,int(count));
                        leadReader->read(&probe,0,int(count),from,true,false);
                        const auto* p=probe.getReadPointer(0);
                        double total=0.;for(int i=0;i<int(count);++i)total+=std::abs(double(p[i]));
                        const auto mean=total/int(count);
                        int leadSamples=-1;
                        const auto gateLevel=0.25*mean;
                        for(int i=0;i<int(count);++i)
                            if(std::abs(double(p[i]))>gateLevel){leadSamples=i;break;}
                        const auto minLeadMs=8.0;
                        if(leadSamples>0&&double(leadSamples)/rate>=minLeadMs/1000.0)
                        {
                            const auto leadCapMs=leadProbeReuse?leadProbeAlignCapMs
                                :juce::SystemStats::getEnvironmentVariable(
                                    "HACHI_MLD5_TEST_ALIGN_LEAD_MAX_MS",{}).getDoubleValue();
                            const auto capMs=std::isfinite(leadCapMs)&&leadCapMs>0.0
                                ?std::clamp(leadCapMs,1.0,60.0):50.0;
                            auto lead=std::clamp(double(leadSamples)/rate,0.0,capMs/1000.0);
                            // The crop head must also carry the extra time. Extending
                            // only the target would rescale the whole owner: a 150 ms
                            // owner with a 20 ms head becomes 11.8% slower. Take the
                            // same amount of source ahead of the crop instead, so the
                            // read rate is unchanged and the audible part still lands
                            // on the score time.
                            lead=std::min(lead,std::max(0.0,loaded->clip.sourceOffsetSeconds));
                            if(lead<=0.0)lead=0.0;
                            else
                            {
                            loaded->clip.startSeconds=std::max(0.0,loaded->clip.startSeconds-lead);
                            loaded->clip.durationSeconds+=lead;
                            loaded->clip.sourceOffsetSeconds-=lead;
                            loaded->clip.sourceDurationSeconds+=lead;
                            // Clip-local audible start is unchanged (both the clip
                            // origin and the read origin moved by the same lead);
                            // only the tail keeps its absolute end.
                            loaded->clip.audioDurationSeconds+=lead;
                            }
                            if(!leadProbeReuse)
                            {
                                std::fprintf(stderr,"preshift %s lead=%.4f\n",
                                    clip.sourceFile.getFileName().toRawUTF8(),lead);
                                std::fflush(stderr);
                            }
                        }
                    }
                }
            }
            segAdd(SegLeadProbe, segLeadBegin);
            const auto segBindingsBegin = segMark();
            for(const auto& note:clip.notes)if(const auto binding=virtualBindings.find(note.id);binding!=virtualBindings.end())
            {loaded->virtualBindings.push_back(binding->second);}
            segAdd(SegBindings, segBindingsBegin);
            // A VC recording may carry a silent stretch inside its own region. While
            // that stretch plays the owner contributes nothing, so the handover that
            // brings it in must run to the end of the silence: the previous owner
            // keeps sounding and the summed energy does not drop.
            if(juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_LEAD_EXTEND",{})=="1"
                &&!loaded->virtualBindings.empty()&&clip.sourceFile.existsAsFile())
            {
                juce::AudioFormatManager formats;formats.registerBasicFormats();
                if(auto reader=backend::openProjectReader(formats,clip.sourceFile))
                {
                    const auto rate=reader->sampleRate;
                    const auto from=juce::int64(std::llround(clip.sourceOffsetSeconds*rate));
                    const auto span=std::min<juce::int64>(juce::int64(rate*clip.sourceDurationSeconds),
                        std::max<juce::int64>(juce::int64(0),reader->lengthInSamples-from));
                    if(span>rate*0.02)
                    {
                        juce::AudioBuffer<float> probe(1,int(span));
                        reader->read(&probe,0,int(span),from,true,false);
                        const auto* p=probe.getReadPointer(0);
                        const auto frame=int(std::max(1LL,static_cast<long long>(std::lround(rate*0.005))));
                        const auto frames=int(span/frame);
                        std::vector<float> rms(std::size_t(frames),0.f);
                        double total=0.;
                        for(int f=0;f<frames;++f)
                        {
                            double sum=0.;
                            for(int i=0;i<frame;++i){const auto v=double(p[f*frame+i]);sum+=v*v;}
                            rms[std::size_t(f)]=float(std::sqrt(sum/frame));total+=rms[std::size_t(f)];
                        }
                        const auto mean=float(total/std::max(1,frames));
                        if(mean>1.e-4f)
                        {
                            const auto threshold=0.2f*mean;
                            int bestRun=0,bestEnd=0,run=0;
                            for(int f=0;f<frames;++f)
                            {
                                if(rms[std::size_t(f)]<=threshold){++run;if(run>bestRun){bestRun=run;bestEnd=f+1;}}
                                else run=0;
                            }
                            // A loud tail means the owner still has material when its
                            // planned crossfade would already have silenced it. Hold the
                            // outgoing owner until its own support ends instead.
                            const auto tailCount=std::min(frames,5);
                            double tailSum=0.;
                            for(int f=frames-tailCount;f<frames;++f)tailSum+=rms[std::size_t(f)];
                            const auto tailMean=float(tailSum/std::max(1,tailCount));
                            const auto loudTail=tailMean>0.5f*mean;
                            if(loudTail||(bestRun>=6&&bestEnd>0&&bestEnd<frames))
                            {
                                const auto silenceEndSeconds=loudTail
                                    ?double(frames)*double(frame)/rate
                                    :double(bestEnd)*double(frame)/rate;
                                for(const auto& binding:loaded->virtualBindings)
                                {
                                    if(!binding.plan)continue;
                                    auto& plan=*binding.plan;
                                    if(binding.member>=plan.members.size())continue;
                                    const auto note=plan.members[binding.member].noteId;
                                    auto store=std::make_shared<std::vector<double>>(
                                        plan.handoverExtendSeconds?*plan.handoverExtendSeconds
                                        :std::vector<double>(plan.handovers.size(),0.));
                                    if(store->size()!=plan.handovers.size())store->assign(plan.handovers.size(),0.);
                                    bool any=false;
                                    for(std::size_t i=0;i<plan.handovers.size();++i)
                                        if(plan.handovers[i].leftNoteId==note)
                                        {
                                            const auto absoluteSilenceEnd=clip.startSeconds+silenceEndSeconds;
                                            const auto memberEnd=plan.members[binding.member].to;
                                            const auto wanted=std::clamp(
                                                std::min(memberEnd,absoluteSilenceEnd)-plan.handovers[i].to,0.0,0.05);
                                            if(wanted>1.e-4&&std::abs((*store)[i]-wanted)>1.e-4)
                                            {(*store)[i]=std::max((*store)[i],wanted);any=true;}
                                        }
                                    if(any)plan.handoverExtendSeconds=store;
                                }
                            }
                        }
                    }
                }
            }
            const auto segVirtualOnlyBegin = segMark();
            bool virtualOnly=false;
            if(!loaded->virtualBindings.empty()
                &&std::all_of(loaded->virtualBindings.begin(),loaded->virtualBindings.end(),[](const auto& b){return b.route==NativeVirtualRoute::assemblyReplace;}))
            {
                const auto commonPlan=loaded->virtualBindings.front().plan;
                std::vector<std::pair<double,double>> supports;
                bool oneGroup=true;
                for(const auto& binding:loaded->virtualBindings)
                {oneGroup&=binding.plan==commonPlan;const auto& m=binding.plan->members[binding.member];supports.push_back({m.from,m.to});}
                std::sort(supports.begin(),supports.end());double covered=clip.startSeconds;
                for(const auto& span:supports){if(span.first>covered+1.e-9)break;covered=std::max(covered,span.second);}
                virtualOnly=oneGroup&&covered>=clip.startSeconds+clip.durationSeconds-1.e-9;
            }
            segAdd(SegVirtualOnly, segVirtualOnlyBegin);
            loaded->nativeScoreMaterial=std::any_of(clip.notes.begin(),clip.notes.end(),[](const auto& note){return note.nativeScoreMaterialAligned;});
            if(loaded->nativeScoreMaterial&&clip.startSeconds<0)
                nativeScorePrerollStart = std::min(nativeScorePrerollStart, clip.startSeconds);
            if(const auto found=sourceEdgeSpans.find(clip.id);found!=sourceEdgeSpans.end())loaded->sourceEdges=found->second;
            const bool profiledStart=sourceEdgeAt(*loaded,0.0)!=nullptr;
            const bool profiledEnd=sourceEdgeAt(*loaded,std::max(0.0,clip.durationSeconds-1.e-9))!=nullptr;

            loaded->trackId = track.id.toStdString();
            const auto segWaveHashBegin = segMark();
            if(track.compose && !track.accompaniment && !trackUsesVoicebankSynthesis(track))
            {
                bool authorFound=false;
                for(const auto& note:clip.notes)if(const auto author=authorWaveformHashes.find(note.id);author!=authorWaveformHashes.end())
                {loaded->nativeWaveformHash=author->second;authorFound=true;break;}
                // Do not serialize/hash a projected waveform that will be
                // unconditionally replaced by this exact authoring identity.
                if(!authorFound)loaded->nativeWaveformHash=nativeClipWaveformHashPrepared(clip,track,&project.nativeVirtualGroups,&renderPreparation);
            }
            segAdd(SegWaveHash, segWaveHashBegin);
            const bool explicitAssembly=explicitAssemblyClips.count(clip.id)!=0;
            loaded->smoothOverlaps = track.smoothOverlaps&&!explicitAssembly&&loaded->virtualBindings.empty()
                &&!(clip.notes.size()==1&&autoFades.contains(clip.notes.front().id));
            const auto joinedStart = clipIndex > 0
                && clipsJoinAt(clip, *orderedClips[clipIndex - 1], false);
            const auto joinedEnd = clipIndex + 1 < orderedClips.size()
                && clipsJoinAt(clip, *orderedClips[clipIndex + 1], true);
            std::optional<backend::Mld5FileRenderRequest> nativeRequest;
            std::optional<std::string> nativeCacheKey;
            const bool processedVirtualOwner=std::any_of(loaded->virtualBindings.begin(),loaded->virtualBindings.end(),
                [](const auto& b){return b.route==NativeVirtualRoute::processedOwnerMix;});
            auto preservesSource = false;
            if (reader && trackShowsAllNativeRegions(track) && !inGlideGroup[clipIndex] && !virtualOnly)
            {
                if (!clip.notes.empty() || trackIsSpeech(track))
                {
                    const auto renderKeyBeginMs = juce::Time::getMillisecondCounterHiRes();
                    const auto keyProfileOn=prepKeyProfileOn();
                    const bool local=usesMldSourceSession(track)&&!processedVirtualOwner;
                    auto keyMaterial=renderKey(clip, pitchAuthority, hifiganModelDirectory, inferenceConfiguration,
                        utauResamplerFile, dsOptions, defaultUtauOutputEngine, utauWavtoolFile, &bankStamp, &project.nativeConnections, keyPreparation,local);
                    if(local){
                        nativeRequest=makeRenderRequest(clip,track,hifiganModelDirectory,inferenceConfiguration,joinedStart,joinedEnd,&nativePitchLines,&nativeEnvelopes);
                        juce::MemoryOutputStream controls;writeResolvedControls(controls,*nativeRequest);
                        controls.writeInt64(clip.sourceFile.getSize());
                        const auto adjacent=[](const ClipData& a,const ClipData& b){return a.sourceFile==b.sourceFile&&std::abs(a.sourceOffsetSeconds+a.sourceDurationSeconds-b.sourceOffsetSeconds)<=1.e-4;};
                        controls.writeBool((clipIndex&&adjacent(*orderedClips[clipIndex-1],clip))||(clipIndex+1<count&&adjacent(clip,*orderedClips[clipIndex+1])));
                        keyMaterial+=juce::SHA256(controls.getData(),controls.getDataSize()).toHexString().toStdString();
                    }
                    const auto materialDoneMs=keyProfileOn?juce::Time::getMillisecondCounterHiRes():0.0;
                    auto pitchSuffix=nativeVirtualPitchCacheSuffix(virtualPitchCurves,clip,virtualPitchSuffixIndexPtr);
                    const auto suffixDoneMs=keyProfileOn?juce::Time::getMillisecondCounterHiRes():0.0;
                    nativeCacheKey = compactRenderKey(std::move(keyMaterial) + pitchSuffix
                        + (renderComponent == WavExportComponent::full ? std::string{}
                            : "|export-component=" + std::to_string(static_cast<int>(renderComponent))));
                    if(keyProfileOn)
                    {
                        prepKeyProfile.loopKey+=materialDoneMs-renderKeyBeginMs;
                        prepKeyProfile.loopSuffix+=suffixDoneMs-materialDoneMs;
                        prepKeyProfile.loopCompact+=juce::Time::getMillisecondCounterHiRes()-suffixDoneMs;
                        prepKeyProfile.suffixBytes+=static_cast<long long>(pitchSuffix.size());
                        ++prepKeyProfile.suffixCalls;
                    }
                    segAdd(SegRenderKey, renderKeyBeginMs);
                    trace("clip "+clip.id+" native renderKey ms="
                        + juce::String(juce::Time::getMillisecondCounterHiRes() - renderKeyBeginMs, 3));
                }
                if(processedVirtualOwner)
                {
                    const auto segMakeRequestBegin = segMark();
                    // A peer/hop edit may change this owner's FINAL target even
                    // when none of its own stored note fields changed. Stamp the
                    // actual existing request controls, not a second pitch plan.
                    nativeRequest=makeRenderRequest(clip,track,hifiganModelDirectory,inferenceConfiguration,
                        joinedStart,joinedEnd,&nativePitchLines,&nativeEnvelopes);
                    nativeRequest->exportComponent=renderComponent;
                     nativeRequest->observeMld5PeriodicFrames=true;
                    if(juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_VOICED_OVERLAP",{})=="1"
                        && clip.nativeSourcePitchComplete&&clip.notes.size()==1&&loaded->virtualBindings.size()==1)
                    {
                        const auto& note=clip.notes.front();const auto& binding=loaded->virtualBindings.front();
                        const auto& plan=*binding.plan;const auto index=binding.member;
                        const auto* pitch=nativePitchLines.memberFor(note.id);
                        const auto n=nativeRequest->sourceMidi.size();
                        if(pitch&&pitch->line&&pitch->virtualSinglePitch&&!note.nativeUnpitched&&note.nativeScoreMaterialAligned
                            &&note.pronunciationKind==PronunciationKind::normal&&index>0&&index<plan.members.size()
                            &&plan.contributionRanges.empty()&&plan.contributionMembers.empty()&&plan.handovers.size()+1==plan.members.size()
                            &&nativeRequest->mld5SourceMidiHint.size()==n&&nativeRequest->mld5TargetMidiIntent.size()==n)
                        {
                            const auto& handover=plan.handovers[index-1];const auto& peer=plan.members[index-1];
                            const auto clock=nativeClipClock(clip);const auto dt=nativeRequest->framePeriodMs*.001;
                            const auto at=[&](double t){return nativeReferencePitchAt(clip,clip.sourceOffsetSeconds+nativeSourceTimeAt(clock,t));};
                            for(std::size_t i=1;i+1<n;++i)
                            {
                                const auto t=i*dt,absolute=clip.startSeconds+t;
                                if(absolute<handover.from||absolute>=handover.to||absolute<peer.from||absolute>=peer.to
                                    ||nativeRequest->sourceMidi[i]!=0.f||nativeRequest->targetMidi[i]!=0.f)continue;
                                const auto a=at(t-dt),f=at(t),b=at(t+dt);
                                if(!a||!f||!b||!a->voiced||!f->voiced||!b->voiced||f->midi<30.f||f->midi>100.f
                                    ||std::abs(a->midi-f->midi)>1.f||std::abs(b->midi-f->midi)>1.f)continue;
                                const auto target=pitch->line->midiAt(absolute);
                                if(!(target>0.f&&std::abs(target-f->midi)<8.f))continue;
                                nativeRequest->mld5SourceMidiHint[i]=f->midi;
                                nativeRequest->mld5TargetMidiIntent[i]=target;
                            }
                            if(nativeCacheKey)*nativeCacheKey+="|diagnostic-overlap-recovery-v1";
                        }
                    }
                    if(nativeCacheKey)
                    {
                        juce::MemoryOutputStream controls;
                        for(const auto& lane:{&nativeRequest->targetMidi,&nativeRequest->mld5TargetMidiIntent})
                        {controls.writeInt64(static_cast<juce::int64>(lane->size()));for(float value:*lane)controls.writeFloat(value);}
                        *nativeCacheKey+="|mld5-virtual-processed-owner-mix-v1|final-target="
                            +juce::SHA256(controls.getData(),controls.getDataSize()).toHexString().toStdString();
                    }
                    segAdd(SegMakeRequest, segMakeRequestBegin);
                }
                const auto cached = nativeCacheKey ? renderCache.find(*nativeCacheKey) : renderCache.end();
                if (cached != renderCache.end() && cached->second)
                    preservesSource = cached->second->preservesNativeSource;
                else
                {
                    const auto segPreserveBegin = segMark();
                    if(!nativeRequest)nativeRequest = makeRenderRequest(clip, track, hifiganModelDirectory,
                        inferenceConfiguration, joinedStart, joinedEnd, &nativePitchLines, &nativeEnvelopes);
                    // A same-source contiguous neighbour means the two slices are
                    // one continuous decode: keep it bit-identical by skipping the
                    // boundary diagnostics inside the renderer.
                    if(count>1)
                    {
                        const auto contiguousSame=[&](const ClipData& a,const ClipData& b)
                        {
                            return a.sourceFile==b.sourceFile
                                &&std::abs(a.sourceOffsetSeconds+a.sourceDurationSeconds-b.sourceOffsetSeconds)<=1.e-4;
                        };
                        const auto continuousNeighbour=(clipIndex>0&&contiguousSame(*orderedClips[clipIndex-1],clip))
                            ||(clipIndex+1<count&&contiguousSame(clip,*orderedClips[clipIndex+1]));
                        if(continuousNeighbour)nativeRequest->diagnosticContinuousSession=true;
                    }
                    nativeRequest->exportComponent = renderComponent;
                    nativeRequest->offlineExportMix = true;
                    const auto sourceStart = juce::jlimit<juce::int64>(0, reader->lengthInSamples - 1,
                        static_cast<juce::int64>(std::llround(clip.sourceOffsetSeconds * reader->sampleRate)));
                    const auto sourceSamples = static_cast<int>(std::max<juce::int64>(1,
                        std::min(static_cast<juce::int64>(std::llround(
                            std::max(0.001, nativeRequest->sourceDurationSeconds) * reader->sampleRate)),
                            reader->lengthInSamples - sourceStart)));
                    const auto targetSamples = std::max(1, static_cast<int>(std::llround(
                        std::max(0.001, clip.durationSeconds) * reader->sampleRate)));
                    const auto segPreserveCheckBegin = segMark();
                    preservesSource = backend::canPreserveNativeSource(*nativeRequest,
                        reader->sampleRate, sourceSamples, targetSamples);
                    segAdd(SegPreserveCheck, segPreserveCheckBegin);
                    segAdd(SegMakeRequest, segPreserveBegin);
                }
            }
            if(processedVirtualOwner&&nativeRequest)
            {
                auto* row=new juce::DynamicObject();row->setProperty("track",track.id);row->setProperty("clip",clip.id);
                row->setProperty("file",clip.sourceFile.getFullPathName());row->setProperty("assignment","virtual-processed-owner-mix");
                row->setProperty("renderer",pitchAlgorithmName(track.pitchAlgorithm));row->setProperty("singleDecoderAssembly",false);
                row->setProperty("mld5UseNativeGrid",nativeRequest->mld5UseNativeGrid);
                row->setProperty("rendererIdentity",track.pitchAlgorithm==PitchAlgorithm::psola ? backend::PsolaRenderer::implementationId : trackIsSpeech(track) ? backend::speechRendererId : backend::Mld5Renderer::implementationIdFor(nativeRequest->mld5UseNativeGrid));
                row->setProperty("targetStart",clip.startSeconds);row->setProperty("targetEnd",clip.startSeconds+clip.durationSeconds);
                row->setProperty("sourceStart",clip.sourceOffsetSeconds);row->setProperty("sourceEnd",clip.sourceOffsetSeconds+clip.sourceDurationSeconds);
                row->setProperty("virtualBindingCount",int(loaded->virtualBindings.size()));
                juce::Array<juce::var> source,target;
                for(float value:nativeRequest->sourceMidi)source.add(value);
                for(float value:nativeRequest->targetMidi)target.add(value);
                row->setProperty("sourceMidi",juce::var(source));row->setProperty("targetMidi",juce::var(target));
                mld5SourceSessionTrace.add(juce::var(row));
            }
            // A raw native recording already carries its original attack and
            // release. Only processed audio needs an implicit boundary guard;
            // explicitly authored clip fades still apply in either case.
            const auto segDeclickBegin = segMark();
            if (!preservesSource)
            {
                const auto compactDeclick = std::min(0.0025, loaded->clip.durationSeconds * 0.5);
                const auto touchingHandover = [&](bool entry)
                {
                    if(loaded->virtualBindings.size()!=1)return false;
                    const auto& binding=loaded->virtualBindings.front();
                    if(binding.route!=NativeVirtualRoute::processedOwnerMix)return false;
                    const auto& plan=*binding.plan;
                    const auto i=binding.member;
                    if(!plan.contributionRanges.empty()||!plan.contributionMembers.empty()
                        ||plan.handovers.size()+1!=plan.members.size()||(entry?i==0:i+1==plan.members.size()))return false;
                    const auto& handover=plan.handovers[entry?i-1:i];
                    const auto& left=plan.members[entry?i-1:i];const auto& right=plan.members[entry?i:i+1];
                    const auto edge=entry?clip.startSeconds:clip.startSeconds+clip.durationSeconds;
                    return std::abs(left.to-edge)<1.e-8&&std::abs(right.from-edge)<1.e-8
                        &&std::abs(handover.from-edge)<1.e-8&&std::abs(handover.to-edge)<1.e-8;
                };
                const auto edgeDeclick=[&](bool entry){return touchingHandover(entry)?std::min(compactDeclick,.0006):compactDeclick;};
                const auto handoverAlreadyTapers = [&](bool entry)
                {
                    if(loaded->virtualBindings.size()!=1)return false;
                    const auto& binding=loaded->virtualBindings.front();
                    if(binding.route!=NativeVirtualRoute::processedOwnerMix)return false;
                    const auto& plan=*binding.plan;
                    const auto& member=plan.members[binding.member];
                    const auto edge=entry?clip.startSeconds:clip.startSeconds+clip.durationSeconds;
                    if(std::abs(edge-(entry?member.from:member.to))>1.e-8)return false;
                    const auto t=edge+(entry?1.:-1.)*1.e-9;
                    if(nativeVirtualMemberContribution(plan,binding.member,t)>1.e-7)return false;
                    double peerWeight=0.;
                    for(std::size_t i=0;i<plan.members.size();++i)if(i!=binding.member)
                        peerWeight+=nativeVirtualMemberContribution(plan,i,t);
                    return peerWeight>.999;
                };
                // Do not multiply a proven smooth handover by a second taper.
                // Exposed edges and zero-width cuts still need their declick,
                // and author fades are untouched in all cases.
                // Diagnostic: a cross-source handover already tapers through the
                // virtual contribution, so a second edge declick is redundant.
                const bool skipGroupDeclick=juce::SystemStats::getEnvironmentVariable(
                    "HACHI_MLD5_TEST_NO_EDGE_DECLICK",{})=="1"&&!loaded->virtualBindings.empty();
                if(!mld5InnerStart[clipIndex]&&!profiledStart&&!handoverAlreadyTapers(true)&&!(explicitAssembly&&clip.crossfadeInSeconds>1.e-6)
                    &&!skipGroupDeclick)loaded->clip.fadeInSeconds = std::max(loaded->clip.fadeInSeconds, edgeDeclick(true));
                if(!mld5InnerEnd[clipIndex]&&!profiledEnd&&!handoverAlreadyTapers(false)&&!(explicitAssembly&&clip.crossfadeOutSeconds>1.e-6)
                    &&!skipGroupDeclick)loaded->clip.fadeOutSeconds = std::max(loaded->clip.fadeOutSeconds, edgeDeclick(false));
            }
            segAdd(SegDeclick, segDeclickBegin);
            const auto segNeighbourBegin = segMark();
            if(mld5TouchIn[clipIndex])loaded->clip.crossfadeInSeconds=0;
            if(mld5TouchOut[clipIndex])loaded->clip.crossfadeOutSeconds=0;
            if(juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_POWER_JOIN",{})=="1"
                &&track.pitchAlgorithm==PitchAlgorithm::mld5)
            {
                // Zero-width joins between neighbouring owners (merged session or
                // independent requests) are the ones that dip to silence.
                constexpr double touch=1.e-6;
                const auto end=clip.startSeconds+clip.durationSeconds;
                const auto* prev=clipIndex>0?orderedClips[clipIndex-1]:nullptr;
                const auto* next=clipIndex+1<count?orderedClips[clipIndex+1]:nullptr;
                if(prev&&std::abs(prev->startSeconds+prev->durationSeconds-clip.startSeconds)<=touch)
                    loaded->powerJoinIn=true;
                if(next&&std::abs(end-next->startSeconds)<=touch)loaded->powerJoinOut=true;
                if(loaded->powerJoinIn)loaded->clip.fadeInSeconds=0.;
                if(loaded->powerJoinOut)loaded->clip.fadeOutSeconds=0.;
                loaded->powerJoinMs=std::clamp(juce::SystemStats::getEnvironmentVariable(
                    "HACHI_MLD5_TEST_POWER_JOIN_MS",{}).getDoubleValue(),0.6,20.);
            }
            // A seam inside a decoded phrase was never cut, so there is nothing
            // there to fade across; the mixer must lay these buffers down flat.
            if (inGlideGroup[clipIndex])
            {
                loaded->smoothOverlaps = false;
                if(!isWcsPitch(track.pitchAlgorithm)&&!usesMldSourceSession(track)&&loaded->sourceEdges.empty()&&!explicitAssemblyClips.count(clip.id)) // Shared sessions retain authored fades.
                {
                    loaded->clip.fadeInSeconds = 0.0;
                    loaded->clip.fadeOutSeconds = 0.0;
                    loaded->clip.crossfadeInSeconds = 0.0;
                    loaded->clip.crossfadeOutSeconds = 0.0;
                }
            }
            if(track.pitchAlgorithm==PitchAlgorithm::mld5)
            {
                // Diagnostic: expose the rendered post-roll to the mixer through
                // a tail-only window, so the authored envelope keeps its place.
                const auto rollMs=juce::SystemStats::getEnvironmentVariable(
                    "HACHI_MLD5_TEST_POSTROLL_MS",{}).getDoubleValue();
                if(std::isfinite(rollMs)&&rollMs>0.0)
                    loaded->tailReadSeconds=std::clamp(rollMs/1000.0,0.0,0.03);
            }
            if (loaded->smoothOverlaps && !inGlideGroup[clipIndex] && !profiledStart && clipIndex > 0)
            {
                const auto& previous = *orderedClips[clipIndex - 1];
                const auto overlap = previous.startSeconds + previous.durationSeconds - clip.startSeconds;
                if (overlap > 1.0e-6)
                    loaded->clip.fadeInSeconds = std::max(loaded->clip.fadeInSeconds,
                        std::min({ overlap, 0.1, loaded->clip.durationSeconds }));
                else if (joinedStart && clip.crossfadeInSeconds <= 1.0e-6)
                    loaded->clip.fadeInSeconds = std::max(loaded->clip.fadeInSeconds,
                        std::min(0.006, loaded->clip.durationSeconds * 0.5));
            }
            if (loaded->smoothOverlaps && !inGlideGroup[clipIndex] && !profiledEnd
                && clipIndex + 1 < orderedClips.size())
            {
                const auto& next = *orderedClips[clipIndex + 1];
                const auto overlap = clip.startSeconds + clip.durationSeconds - next.startSeconds;
                if (overlap > 1.0e-6)
                    loaded->clip.fadeOutSeconds = std::max(loaded->clip.fadeOutSeconds,
                        std::min({ overlap, 0.1, loaded->clip.durationSeconds }));
                else if (joinedEnd && clip.crossfadeOutSeconds <= 1.0e-6)
                    loaded->clip.fadeOutSeconds = std::max(loaded->clip.fadeOutSeconds,
                        std::min(0.006, loaded->clip.durationSeconds * 0.5));
            }
            // Adjacent pieces of the same unprocessed recording already have
            // continuous samples. A fresh de-click on each cut would make a dip.
            const auto continuousRawSeam = [&](const ClipData& a, const ClipData& b)
            {
                if ((!track.accompaniment && track.compose) || a.muted || b.muted
                    || a.sourceFile != b.sourceFile || std::abs(a.gain - b.gain) > 1.0e-6f
                    || a.fadeOutSeconds > 0.0 || b.fadeInSeconds > 0.0
                    || a.crossfadeOutSeconds > 0.0 || b.crossfadeInSeconds > 0.0
                    || std::abs(a.startSeconds + a.durationSeconds - b.startSeconds) > 1.0e-8) return false;
                const auto rate = [&](const ClipData& c)
                {
                    return track.accompaniment || c.sourceDurationSeconds <= 1.0e-9 ? 1.0
                        : c.sourceDurationSeconds / std::max(0.001, c.durationSeconds);
                };
                return std::abs(rate(a) - rate(b)) < 1.0e-8
                    && std::abs(a.sourceOffsetSeconds + a.durationSeconds * rate(a) - b.sourceOffsetSeconds) < 1.0e-8;
            };
            if (clipIndex > 0 && continuousRawSeam(*orderedClips[clipIndex - 1], clip))
                loaded->clip.fadeInSeconds = 0.0;
            if (clipIndex + 1 < count && continuousRawSeam(clip, *orderedClips[clipIndex + 1]))
                loaded->clip.fadeOutSeconds = 0.0;
            segAdd(SegNeighbourFade, segNeighbourBegin);
            loaded->trackGain = track.volume;
            loaded->trackPan = juce::jlimit(-1.0f, 1.0f, track.pan);
            loaded->diffSinger = trackIsDiffSinger(track);
            DiffSingerPlaybackHistory* dsHistory=nullptr;
            std::string dsContextSuffix;
            if(loaded->diffSinger){
                // Unlike reusable native PCM, these pictures carry absolute
                // timestamps and note identities, even for identical scores.
                juce::MemoryOutputStream identity;
                identity.writeInt64(static_cast<juce::int64>(document));
                identity.writeString(track.id);identity.writeString(clip.id);identity.writeDouble(clip.startSeconds);
                for(const auto& n:clip.notes)identity.writeString(n.id);
                dsContextSuffix="|ds-scope="+juce::SHA256(identity.getData(),identity.getDataSize()).toHexString().toStdString();
            }
            if(loaded->diffSinger&&preview){
                const auto id=clip.id.toStdString();activeHistory.insert(id);
                dsHistory=&histories[id];
                const auto key=compactRenderKey(renderKey(clip,track,hifiganModelDirectory,inferenceConfiguration,
                    utauResamplerFile,dsOptions,defaultUtauOutputEngine,utauWavtoolFile,&bankStamp,&project.nativeConnections,keyPreparation)+dsContextSuffix);
                if(dsHistory->contextKey!=key){dsHistory->renders.clear();dsHistory->contextKey=key;}
                const auto completed=diffSingerHistoryAudio(*dsHistory,clip.startSeconds);
                if(useHistory)loaded->rendered=completed;
            }
            loaded->accompaniment = track.accompaniment;
            loaded->meter = meter;
            loaded->reader = reader;
            loaded->suppressDryFallback = !utauTrack && track.compose && !track.accompaniment
                && std::any_of(clip.notes.begin(), clip.notes.end(), [](const auto& note) { return note.isAmplitudeMuted(); });
            if (const auto fallback = playbackFallbackByClip.find(clip.id.toStdString());
                fallback != playbackFallbackByClip.end())
                // Do not audition an earlier backend's cached output while a
                // newly selected backend is pending or unavailable.
                loaded->fallbackRendered.reset();
            const auto segRenderClipCopyBegin = segMark();
            auto renderClip = clip;
            const auto hasUtauSelection = utauTrack && !utauRenderNoteSelection.empty();
            // UTAU rendering is explicitly selection-driven.  Rendering every
            // MIDI note while the selection is empty can occupy the worker with
            // a whole song before a subsequently marquee-selected phrase gets
            // a chance to render.  An empty selection therefore schedules no
            // new UTAU work; previously completed audio remains available via
            // fallbackRendered/playbackFallbackByClip.
            const auto dsContext = (trackIsDiffSinger(track)
                || (track.chineseCvvc && track.utauMode == UtauMode::classic)) && hasUtauSelection
                && std::any_of(clip.notes.begin(),clip.notes.end(),[&utauRenderNoteSelection](const auto& note)
                    {return utauRenderNoteSelection.contains(note.id.toStdString());});
            if (dsContext)
            {
                // Keep phonemizer context identical to the timing editor;
                // unselected notes condition the model but their owned audio is muted.
                for (auto& note:renderClip.notes)
                    if (!utauRenderNoteSelection.contains(note.id.toStdString())) note.gain=0;
            }
            else if (utauTrack)
                std::erase_if(renderClip.notes, [&utauRenderNoteSelection](const auto& note)
                {
                    return !utauRenderNoteSelection.contains(note.id.toStdString());
                });
            std::stable_sort(renderClip.notes.begin(), renderClip.notes.end(),
                [](const auto& left, const auto& right)
                {
                    if (left.startSeconds != right.startSeconds)
                        return left.startSeconds < right.startSeconds;
                    // On the same beat, the shorter note leads into the longer
                    // one: a note with no length of its own is nothing but a
                    // lead-in to the note beside it.  Deciding this by id, as
                    // the last resort below does, decides it by a uuid -- so
                    // which of the two crossfaded into the other came out
                    // differently from one note to the next.
                    if (left.durationSeconds != right.durationSeconds)
                        return left.durationSeconds < right.durationSeconds;
                    if (left.midiNote != right.midiNote) return left.midiNote < right.midiNote;
                    return left.id < right.id;
                });
            // A fallback belongs to an older selection.  It is valid only for
            // a clip that also contains at least one note in the current render
            // scope; otherwise an unrelated old phrase leaks into the mix.
            //
            // A scope of nothing but rests is that same case: there is nothing
            // to sound, so the render comes back silent, a silent render never
            // becomes ready, and playback falls back to the last one that was
            // -- which is the phrase these notes used to be.  Typing RR over a
            // note that had already been played went on playing it.
            const auto anythingSounds = std::any_of(
                renderClip.notes.begin(), renderClip.notes.end(),
                [&utauRenderNoteSelection, dsContext](const auto& note) {
                    return (!dsContext || utauRenderNoteSelection.contains(note.id.toStdString()))
                        && !backend::isRestLyric(note.label);
                });
            if (utauTrack && !anythingSounds)
                loaded->fallbackRendered.reset();
            segAdd(SegRenderClipCopy, segRenderClipCopyBegin);
            const auto segRequestClipCopyBegin = segMark();
            auto requestClip = renderClip;
            const auto renderTimelineOffset = hasUtauSelection
                ? startRequestAtSelection(requestClip, trackIsDiffSinger(track) || (track.chineseCvvc && track.utauMode == UtauMode::classic)) : 0.0;
            segAdd(SegRequestClipCopy, segRequestClipCopyBegin);
            // Every compose path must use a duration-preserving, formant-preserving render.
            // Until a selected external engine is present, the native mld5 renderer is the
            // deterministic model-free fallback rather than device-rate resampling, which
            // shifts both F0 and formants and creates the "old/child voice" failure mode.
            if(dsHistory&&useHistory){ /* empty history stays silent; never resynthesise visited IDs */ }
            else if(virtualOnly)
            {
                loaded->displaySliceOnly=true;
                // A waveform-only slice of the one group decode. No per-source
                // neural render is scheduled for a fully bound physical owner.
                loaded->rendered=std::make_shared<RenderedClip>();
            }
            else if (!track.accompaniment && track.compose && !renderClip.notes.empty() && inGlideGroup[clipIndex])
            {
                // Filled from the phrase once it is decoded, below.  It is not
                // a renderCache entry: the phrase is what the cache holds, and
                // this buffer is only ever a copy out of it.
                auto slice = std::make_shared<RenderedClip>();
                loaded->rendered = slice;
                for (auto& group : pendingGroups)
                    for (const auto* member : group.clips)
                        if (member == &clip)
                        {
                            group.rendered.push_back(std::move(slice));
                            if(group.mld5Request){auto window=std::make_shared<LoadedClip>();window->clip=loaded->clip;window->sourceEdges=loaded->sourceEdges;window->virtualBindings=loaded->virtualBindings;group.loaded.push_back(std::move(window));}
                            break;
                        }
            }
            else if (!track.accompaniment && track.compose && (!renderClip.notes.empty() || trackIsSpeech(track)))
            {
                const auto segCacheLookupBegin = segMark();
                const auto segCacheKeyCopyBegin = segMark();
                auto cacheKey = nativeCacheKey ? *nativeCacheKey : compactRenderKey(renderKey(
                    renderClip, track, hifiganModelDirectory, inferenceConfiguration,
                    utauResamplerFile, dsOptions, defaultUtauOutputEngine, utauWavtoolFile, &bankStamp, &project.nativeConnections, keyPreparation)
                    + nativeVirtualPitchCacheSuffix(virtualPitchCurves,renderClip,virtualPitchSuffixIndexPtr)
                    + (renderComponent == WavExportComponent::full ? std::string{}
                        : "|export-component=" + std::to_string(static_cast<int>(renderComponent))));
                bool forceNative = false;
                if (nsfVoicebank) {
                    forceNative = backend::HifisamplerFlags::parse(track.utauGlobalFlags).force;
                    for (const auto& note : renderClip.notes) {
                        forceNative |= backend::HifisamplerFlags::parse(note.utauFlags).force;
                        if (note.utauFlagSplit) for (const auto& text : { note.utauRegionFlags1, note.utauRegionFlags2, note.utauRegionFlags3, note.utauRegionFlags4 })
                            forceNative |= backend::HifisamplerFlags::parse(text).force;
                    }
                }
                // G bypasses the phrase cache once per explicit selection/export.
                // Rebuilding the UI for the same request must not queue it again.
                const bool hasBlanks=utauTrack&&!loaded->diffSinger&&std::any_of(renderClip.notes.begin(),renderClip.notes.end(),
                    [](const auto& n){return !n.nativeUnpitched&&n.label.trim().isEmpty();});
                const bool piano=hasBlanks&&track.utauPianoPreview&&preview;
                if(hasBlanks)cacheKey+=piano?"|empty-lyrics=piano":"|empty-lyrics=silent";
                if(loaded->diffSinger)cacheKey+=dsContextSuffix;
                if (forceNative) cacheKey += "|G-request="+std::to_string(utauRenderRequestGeneration);
                if (bankChanged || forceNative) {
                    loaded->fallbackRendered.reset();
                    playbackFallbackByClip.erase(clip.id.toStdString());
                }
                segAdd(SegCacheKeyCopy, segCacheKeyCopyBegin);
                const auto segCacheKeySetsBegin = segMark();
                activeRenderKeys.insert(cacheKey);
                trackRenderKeys.insert(cacheKey);
                segAdd(SegCacheKeySets, segCacheKeySetsBegin);
                const auto segCacheMapBegin = segMark();
                auto& state = renderCache[cacheKey];
                if (state == nullptr || (state->finished.load(std::memory_order_acquire)
                    && !state->ready.load(std::memory_order_acquire)))
                {
                    // A failed render may be retried, but its live warning/status
                    // must not be rewritten while another thread is reading it.
                    state = std::make_shared<RenderedClip>();
                    state->preservesNativeSource = !utauTrack && preservesSource;
                    state->hasEmptyLyricPreview=piano;
                    state->timelineOffsetSeconds = renderTimelineOffset;
                }
                // Published entries are immutable: the callback may still be
                // reading this cached buffer while the next snapshot is built.
                loaded->rendered = state;
                if(dsHistory&&std::find(dsHistory->renders.begin(),dsHistory->renders.end(),state)==dsHistory->renders.end())
                    dsHistory->renders.push_back(state);
                if(!utauTrack)place(cacheKey,clip.startSeconds,clip.startSeconds+clip.durationSeconds,state->scheduled.load());
                segAdd(SegCacheLookup, segCacheLookupBegin);
                segAdd(SegCacheMapLookup, segCacheMapBegin);
                if(prepTrace)
                {
                    prepClipKeyBytesTotal += cacheKey.size();
                    if(cacheKey.size() > prepClipKeyBytesMax)
                    {
                        prepClipKeyBytesMax = cacheKey.size();
                        trace("clip "+clip.id+" cacheKey bytes="+juce::String(static_cast<int>(prepClipKeyBytesMax)));
                    }
                }
                if (!state->scheduled.exchange(true))
                {
                    const auto segSubmitBegin = segMark();
                    backend::RenderSchedule schedule;
                    schedule.key = cacheKey;
                    schedule.startSeconds = requestClip.startSeconds;
                    schedule.endSeconds = requestClip.startSeconds + requestClip.durationSeconds;
                    if (utauTrack)
                    {
                        auto first = std::numeric_limits<double>::infinity();
                        auto last = -std::numeric_limits<double>::infinity();
                        for (const auto& note : renderClip.notes)
                            if (!dsContext || utauRenderNoteSelection.contains(note.id.toStdString()))
                            {
                                first = std::min(first, clip.startSeconds + note.startSeconds);
                                last = std::max(last, clip.startSeconds + note.startSeconds + note.durationSeconds);
                            }
                        if (std::isfinite(first))
                        { schedule.startSeconds = first; schedule.endSeconds = last; }
                    }
                    schedule.discarded = [state] { state->scheduled.store(false, std::memory_order_release); };
                    const auto publish = [this, state, native=!utauTrack, allowSilent=loaded->suppressDryFallback || loaded->preserveSourceDynamics,
                                          generation=nativeWaveformGeneration](backend::RenderedAudio result) mutable
                    {
                         if (result.buffer.getNumSamples() <= 0 || result.sampleRate <= 0.0)
                         {
                             state->warning = result.warning.isNotEmpty() ? result.warning
                                 : "Selected backend returned no audio";
                             state->backend = result.backend;
                            state->progress.store(1.0f, std::memory_order_release);
                            state->finished.store(true, std::memory_order_release);
                            return;
                        }
                                                 auto firstAudible = result.buffer.getNumSamples();
                         auto lastAudible = -1;
                         if (native)
                             state->nativePeaks = profiledNativeRenderedPeaks(
                                 result.buffer, result.sampleRate, &firstAudible, &lastAudible);
                         else
                             measureWeightedNativeRenderedPeaks(result.buffer, result.sampleRate,
                                 [](int){ return 1.f; }, false, &firstAudible, &lastAudible);if (!allowSilent && lastAudible < firstAudible && !result.backend.contains("+breath")
                            && !result.backend.contains("+non-breath"))
                        {
                            state->progress.store(1.0f, std::memory_order_release);
                            state->finished.store(true, std::memory_order_release);
                            return;
                        }
                        state->buffer = std::move(result.buffer);
                        state->sampleRate = result.sampleRate;
                        state->mld5PeriodicFrames = std::move(result.mld5PeriodicFrames);
                        state->mld5PeriodicFrameSeconds = result.mld5PeriodicFrameSeconds;
                        state->firstAudibleSample = firstAudible;
                        state->lastAudibleSample = lastAudible;
                        // 5 ms RMS profile of this owner, for the diagnostic
                        // equal-loudness crossfade only. Never alters the PCM.
                        {
                            const auto n = state->buffer.getNumSamples();
                            const auto channels = state->buffer.getNumChannels();
                            const auto frame = std::max(1, int(std::llround(state->sampleRate * 0.005)));
                            const auto frames = n / frame;
                            state->rmsFrames.assign(std::size_t(std::max(0, frames)), 0.0f);
                            double total = 0.0;
                            long long counted = 0;
                            for (int i = 0; i < frames; ++i)
                            {
                                double sum = 0.0;
                                for (int c = 0; c < channels; ++c)
                                {
                                    const auto* p = state->buffer.getReadPointer(c, i * frame);
                                    for (int k = 0; k < frame; ++k) sum += double(p[k]) * double(p[k]);
                                }
                                const auto rms = float(std::sqrt(sum / std::max(1, frame * channels)));
                                state->rmsFrames[std::size_t(i)] = rms;
                                total += double(rms);
                                ++counted;
                            }
                            state->meanRms = counted > 0 ? float(total / double(counted)) : 0.0f;
                            {
                                const auto threshold = 0.15f * state->meanRms;
                                state->leadSeconds = 0.0;
                                for (std::size_t i = 0; i < state->rmsFrames.size(); ++i)
                                    if (state->rmsFrames[i] > threshold)
                                    {
                                        state->leadSeconds = std::clamp(double(i) * 0.005, 0.0, 0.05);
                                        break;
                                    }
                            }
                            publishOwnerHandoverHold(state.get(),state->rmsFrames,state->meanRms);
                        }
                        state->backend = std::move(result.backend);
                        state->warning = std::move(result.warning);
                        
                        state->ready.store(true, std::memory_order_release);
                        state->progress.store(1.0f, std::memory_order_release);
                        state->finished.store(true, std::memory_order_release);
                        if(native) generation->fetch_add(1,std::memory_order_release);
                    };
                    if (utauTrack)
                    {
                        // What each note will occupy in the buffer that comes
                        // back, and what the note looked like when it was sent.
                        struct PendingNote
                        {
                            std::size_t requestIndex;
                            juce::String id;
                            std::uint64_t hash;
                            std::uint64_t audio;
                            double startInBuffer;
                            double durationSeconds;
                            double timelineStart;
                            std::uint64_t layout;
                        };
                        auto pending = std::make_shared<std::vector<PendingNote>>();
                        // The hash has to be of the note as the project holds
                        // it, which is renderClip's copy.  requestClip is the
                        // same notes with their starts shifted back to the
                        // beginning of the trimmed buffer, and hashing those
                        // would never match what the roll asks about -- so
                        // nothing would ever be drawn for a selection that
                        // begins more than a second into the song.
                        for (std::size_t index = 0; index < requestClip.notes.size()
                                                     && index < renderClip.notes.size(); ++index)
                        {
                            const auto& sent = requestClip.notes[index];
                            const auto& asHeld = renderClip.notes[index];
                            if (backend::isRestLyric(sent.label)
                                || (dsContext && !utauRenderNoteSelection.contains(asHeld.id.toStdString()))) continue;
                            pending->push_back({ index, asHeld.id, noteRenderHash(asHeld),
                                                 utauNoteAudioHash(asHeld),
                                                 sent.startSeconds, sent.durationSeconds,
                                                 clip.startSeconds + asHeld.startSeconds, utauNotePhonemeHash(asHeld) });
                        }
                        // Each note's own audio is measured as the renderer
                        // hands it over, one at a time and before any of it is
                        // mixed.  Measuring the finished mix instead read a
                        // stretch that holds two notes wherever they overlap,
                        // and put a note's consonant -- which sounds ahead of
                        // the beat -- in the row of the note before it.
                        auto pieces = std::make_shared<std::vector<UtauNoteWaveform>>();
                        auto pieceLock = std::make_shared<juce::CriticalSection>();
                        struct PrefixWindow {juce::String left,right;double start,from,to;};
                        std::vector<PrefixWindow> windows;
                        if(effectiveTrackType(track)==TrackType::utau&&!track.chineseCvvc){
                            const auto marked=[](const NoteData& n,backend::AutoFadeSide side){
                                return std::count_if(n.amplitudeEnvelope.begin(),n.amplitudeEnvelope.end(),
                                    [side](const auto& p){return p.autoFade==side;})>=2;
                            };
                            for(size_t i=1;i<requestClip.notes.size();++i){
                                const auto& left=requestClip.notes[i-1];const auto& right=requestClip.notes[i];
                                if(left.durationSeconds>1.e-9||right.durationSeconds<=1.e-9
                                    ||std::abs(left.startSeconds-right.startSeconds)>1.e-9||std::abs(left.midiNote-right.midiNote)>1.e-4f
                                    ||!marked(left,backend::AutoFadeSide::tail)||!marked(right,backend::AutoFadeSide::head))continue;
                                const auto& in=right.amplitudeEnvelope.front();const auto& out=left.amplitudeEnvelope.back();
                                if(out.timeSeconds>in.timeSeconds&&in.gainDb<=-59.9f&&out.gainDb<=-59.9f)
                                    windows.push_back({left.id,right.id,right.startSeconds,in.timeSeconds,out.timeSeconds});
                            }
                        }
                        const auto measure = [state, pieces, pieceLock, engine = this, windows=std::move(windows)]
                            (const backend::RenderedAudio& result)
                        {
                            std::vector<UtauNoteWaveform> measured;
                            {
                                const juce::ScopedLock pieceGuard(*pieceLock);
                                measured = *pieces;
                            }
                            if(!windows.empty()){
                                std::map<juce::String,UtauNoteWaveform*> index;
                                for(auto& piece:measured)index.emplace(piece.noteId,&piece);
                                for(const auto& w:windows){
                                    auto a=index.find(w.left),b=index.find(w.right);
                                    if(a==index.end()||b==index.end())continue;
                                    auto& left=*a->second;auto& right=*b->second;
                                    const auto from=std::max({w.from,-w.start,-left.leadInSeconds,-right.leadInSeconds});
                                    const auto to=std::min({w.to,left.durationSeconds-left.leadInSeconds,right.durationSeconds-right.leadInSeconds,
                                        result.buffer.getNumSamples()/result.sampleRate-w.start});
                                    if(to<=from)continue;
                                    auto peaks=measureNoteWaveform(result.buffer,result.sampleRate,w.start+from,to-from);
                                    auto mix=std::make_shared<UtauNoteWaveform::PrefixMix>();
                                    mix->from=from;mix->duration=to-from;mix->minima=std::move(peaks.minima);mix->maxima=std::move(peaks.maxima);
                                    left.prefixMix=right.prefixMix=mix;
                                }
                            }
                            {
                                const juce::ScopedLock sliceGuard(state->sliceLock);
                                state->utauWaveforms = std::move(measured);
                            }
                            engine->utauWaveformGeneration.fetch_add(
                                1, std::memory_order_release);
                        };
                        auto request = makeUtauRequest(requestClip, track,
                            effectiveUtauResampler(track, utauResamplerFile), project,
                            diagnosticUtauOwnPitch, diagnosticUtauNominalBridge,&pitchPlan);
                        request.wavtoolExecutable = effectiveUtauWavtool(track, utauWavtoolFile);
                        request.requireExternalResampler = track.outputResampler != juce::File{};
                        request.timelineStartSeconds = requestClip.startSeconds;
                        request.diffSingerInference = dsOptions;
                        request.silenceEmptyLyrics=!preview;
                        request.exportComponent = renderComponent;
                        auto phonemes=std::make_shared<std::map<std::size_t,std::vector<backend::UtauPhonemeSpan>>>();
                        request.notePhonemes=[phonemes](std::size_t i,const auto& spans){(*phonemes)[i]=spans;};
                        auto parameters=std::make_shared<std::map<std::size_t,std::vector<FlagCurve>>>();
                        request.noteParameters=[parameters](std::size_t i,const juce::var& values) {
                            for (const auto& kind:diffSingerParameterKinds()) {
                                const auto code=juce::String(kind.flag).substring(7);
                                if (const auto* points=values[juce::Identifier(code)].getArray()) {
                                    FlagCurve curve{"DS:AUTO:"+code,{}};
                                    for (const auto& p:*points) if(p.isArray() && p.size()==2)
                                        curve.points.push_back({(double)p[0],(float)p[1]});
                                    if (!curve.points.empty()) (*parameters)[i].push_back(std::move(curve));
                                }
                            }
                        };
                        request.notePiece = [pending, pieces, pieceLock, phonemes, parameters,
                            mixContext = utauPhonemeMixContextHash(track)]
                            (std::size_t index, const juce::AudioBuffer<float>& piece,
                             double sampleRate, double leadInSeconds,
                             const std::function<float(double)>& gainAt,
                             const std::function<float(double)>& fadesAt)
                        {
                            for (const auto& note : *pending)
                            {
                                if (note.requestIndex != index) continue;
                                const auto seconds = sampleRate > 0.0
                                    ? piece.getNumSamples() / sampleRate : 0.0;
                                auto waveform = measureNoteWaveform(piece, sampleRate,
                                                                    0.0, seconds,
                                                                    gainAt, leadInSeconds,
                                                                    fadesAt);
                                waveform.noteId = note.id;
                                waveform.renderHash = note.hash;
                                waveform.audioHash = note.audio;
                                waveform.phonemeLayoutHash = note.layout;
                                waveform.phonemeMixContextHash = mixContext;
                                waveform.startSeconds = note.timelineStart;
                                waveform.leadInSeconds = leadInSeconds;
                                if (const auto found=phonemes->find(index);found!=phonemes->end()) waveform.phonemes=found->second;
                                if (const auto found=parameters->find(index);found!=parameters->end()) waveform.diffSingerParameters=found->second;
                                const juce::ScopedLock pieceGuard(*pieceLock);
                                pieces->push_back(std::move(waveform));
                                return;
                            }
                        };
                        std::weak_ptr<RenderedClip> weakState(state);
                        request.progress = [weakState](double value)
                        {
                            if (const auto current = weakState.lock())
                                current->progress.store(static_cast<float>(
                                    juce::jlimit(0.0, 1.0, value)),
                                    std::memory_order_release);
                        };
                        // publish is declared const, and a copy captured from a
                        // const variable stays const however mutable this is.
                        auto forwardMeasured = [forward = publish, measure]
                            (backend::RenderedAudio result) mutable
                        {
                            // Measured before publishing, so a roll that sees
                            // the audio become ready finds the peaks already
                            // there.
                            if (result.buffer.getNumSamples() > 0
                                && result.sampleRate > 0.0)
                                measure(result);
                            forward(std::move(result));
                        };
                        if (!diagnosticUtauTimelinePitch)
                            for (auto& note : request.notes) note.timelinePitchCents = {};
                        if (nsfVoicebank) {
                            scheduledNsfUtauRenders.fetch_add(1, std::memory_order_relaxed);
                            // A voicebank track on NSF-HiFiGAN synthesises
                            // natively through the one NSF-HiFiGAN renderer,
                            // not the classic resampler.
                            renderService.renderNsfUtau(std::move(request),
                                hifiganModelDirectory, inferenceConfiguration,
                                std::move(forwardMeasured), std::move(schedule));
                        } else
                            renderService.renderUtau(std::move(request),
                                std::move(forwardMeasured), std::move(schedule));
                    }
                    else
                    {
                        auto request = nativeRequest ? std::move(*nativeRequest)
                            : makeRenderRequest(clip, track, hifiganModelDirectory,
                                inferenceConfiguration, joinedStart, joinedEnd, &nativePitchLines, &nativeEnvelopes);
                        request.exportComponent = renderComponent;
                        request.nsfIncrementalRender = diagnosticNsfIncrementalRender.value_or(request.nsfIncrementalRender);
                        renderService.renderMld5File(std::move(request), publish, phrases.tag(std::move(schedule),phraseTrack));
                    }
                    segAdd(SegSubmit, segSubmitBegin);
                }
            }
            // Playback only needs clip timing/gain after the render request is
            // created.  Drop duplicated contours here so large MPD projects do
            // not keep a second full copy of every analysis point per clip.
            const auto segNotesClearBegin = segMark();
            for(auto& n:loaded->clip.notes)if(auto it=virtualBindings.find(n.id);it!=virtualBindings.end()){
                auto edge=vocal::remaining(n,it->second.plan.get());n.spliceFadeIn=edge.in;n.spliceFadeOut=edge.out;
            }
            applyLevel(loaded->clip);
            loaded->prepareSpliceFades();
            loaded->clip.notes.clear();
            loaded->clip.notes.shrink_to_fit();
            segAdd(SegNotesClear, segNotesClearBegin);
            loadedClips.push_back(std::move(loaded));
        }
        trace("track "+track.id+" clip preparation ready elapsed_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-clipLoopBeginMs,3)
            +" clips="+juce::String(static_cast<int>(count)));
        if(prepTrace)
        {
            double attributedMs=0.0;
            for(int slot=0;slot<SegSlotCount;++slot)
            {
                attributedMs+=prepClipSegMs[slot];
                trace("clip segments "+track.id+" "+juce::String(prepClipSlotNames[slot])+" ms="
                    +juce::String(prepClipSegMs[slot],3));
            }
            trace("clip segments "+track.id+" ATTRIBUTED ms="+juce::String(attributedMs,3)
                +" LOOP ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-clipLoopBeginMs,3)
                +" UNATTRIBUTED ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-clipLoopBeginMs-attributedMs,3)
                +" key_bytes_total="+juce::String(static_cast<juce::int64>(prepClipKeyBytesTotal))
                +" key_bytes_max="+juce::String(static_cast<juce::int64>(prepClipKeyBytesMax)));
            trace("render key profile "+track.id+" calls="+juce::String(static_cast<juce::int64>(prepKeyProfile.calls))
                +" bytes="+juce::String(static_cast<juce::int64>(prepKeyProfile.bytes))
                +" pitch="+juce::String(prepKeyProfile.pitch,3)
                +" session="+juce::String(prepKeyProfile.session,3)
                +" connections="+juce::String(prepKeyProfile.connections,3)
                +" sourceStamp="+juce::String(prepKeyProfile.sourceStamp,3)
                +" modelStamp="+juce::String(prepKeyProfile.modelStamp,3)
                +" notes="+juce::String(prepKeyProfile.notes,3)
                +" hash="+juce::String(prepKeyProfile.hash,3)
                +" loopKey="+juce::String(prepKeyProfile.loopKey,3)
                +" loopSuffix="+juce::String(prepKeyProfile.loopSuffix,3)
                +" loopCompact="+juce::String(prepKeyProfile.loopCompact,3)
                +" suffixCalls="+juce::String(static_cast<juce::int64>(prepKeyProfile.suffixCalls))
                +" suffixBytes="+juce::String(static_cast<juce::int64>(prepKeyProfile.suffixBytes)));
            trace("waveform hash profile "+track.id+" calls="+juce::String(static_cast<juce::int64>(prepKeyProfile.waveCalls))
                +" pitch="+juce::String(prepKeyProfile.wavePitch,3)
                +" session="+juce::String(prepKeyProfile.waveSession,3)
                +" base="+juce::String(prepKeyProfile.waveBase,3)
                +" groups="+juce::String(prepKeyProfile.waveGroups,3)
                +" hash="+juce::String(prepKeyProfile.waveHash,3));
            prepKeyProfile=PrepKeyProfileBlock{};
        }
        // Each template belongs to this immutable expanded track and its final
        // lines/envelopes. Never reused for another sync/analysis snapshot.
        NativeAssemblyRequestCache assemblyOwnerRequests;
        std::unordered_map<juce::String,const ClipData*> ownerByNote;
        for(const auto* indexed:orderedClips)for(const auto& n:indexed->notes)ownerByNote.try_emplace(n.id,indexed);
        std::unordered_map<juce::String,const ClipData*> authorByNote;
        if(const auto source=expandedAuthorTracks.find(track.id);source!=expandedAuthorTracks.end())
            for(const auto& original:source->second.clips)for(const auto& n:original.notes)authorByNote.try_emplace(n.id,&original);
        // Obtain the actual model window once for this preparation snapshot.
        // No NN inference and no extra audible support: only the source PCM
        // needed to analyse the first/last owned frame without zero padding.
        const auto sourceAnalysisContext=track.pitchAlgorithm==PitchAlgorithm::nsfHifigan
            ?backend::NsfHifiganRenderer::sourceAnalysisContextSeconds(hifiganModelDirectory):0.;
        // Splice-first NSF/WORLD replace bound supports with ONE source-assembly
        // decode. Process-first (and MLD5) uses already scheduled processed
        // owners, the same final F0 and the original contribution law.
        // Never create an assembly which suppresses the requested owner route.
        for(const auto& group:virtualGroups)if(group.trackId==track.id&&!group.plan.members.empty()
            &&virtualBindings.at(group.plan.members.front().noteId).route==NativeVirtualRoute::assemblyReplace)
        {
            const auto plan=virtualBindings.at(group.plan.members.front().noteId).plan;
            double from=std::numeric_limits<double>::infinity(),to=-from;
            for(const auto& member:plan->members){from=std::min(from,member.from);to=std::max(to,member.to);}
            juce::String issue;
            const bool mldAssemblyTrial=track.pitchAlgorithm==PitchAlgorithm::mld3||track.pitchAlgorithm==PitchAlgorithm::mld3Smooth||track.pitchAlgorithm==PitchAlgorithm::mld5;
            const bool wcs=isWcsPitch(track.pitchAlgorithm);
            if((track.pitchAlgorithm!=PitchAlgorithm::nsfHifigan&&track.pitchAlgorithm!=PitchAlgorithm::world&&!mldAssemblyTrial&&!wcs)||trackUsesVoicebankSynthesis(track)
                ||track.stretchAlgorithm==StretchAlgorithm::wcsNonLoop || static_cast<int>(track.stretchAlgorithm)==5
                ||(renderComponent!=WavExportComponent::full&&(!wcs||!backend::wcsHasComponents(wcsBackend(track.pitchAlgorithm)))))
                issue="Virtual source assembly is unsupported for this backend or export component";
            auto parts=std::make_shared<backend::NsfHifiganSourceAssembly>();
            backend::Mld5FileRenderRequest request;
            const bool worldAssembly=track.pitchAlgorithm==PitchAlgorithm::world;
            request.pitchBackend=mldAssemblyTrial?(track.pitchAlgorithm==PitchAlgorithm::mld3
                ?backend::PitchRenderBackend::mld3:track.pitchAlgorithm==PitchAlgorithm::mld3Smooth?backend::PitchRenderBackend::mld3Smooth:backend::PitchRenderBackend::mld5)
                :wcs?wcsBackend(track.pitchAlgorithm):worldAssembly?backend::PitchRenderBackend::world:backend::PitchRenderBackend::nsfHifigan;
            request.mld5UseNativeGrid=mldAssemblyTrial&&track.mld5UseNativeGrid;
            request.targetDurationSeconds=to-from;request.framePeriodMs=5.;request.stretchAlgorithm=(worldAssembly||mldAssemblyTrial||wcs)?0:1;
            request.referencePitchHz=std::clamp(track.referencePitchHz,300.0,600.0);
            request.hifiganModelDirectory=hifiganModelDirectory;request.inference=inferenceConfiguration;
            request.nsfNoiseProtection=track.nsfNoiseProtection;request.nsfSmoothPitchTransitions=track.nsfSmoothPitchTransitions;
            request.nsfHnsepEnabled=track.nsfHnsepEnabled;
            request.nsfIncrementalRender=diagnosticNsfIncrementalRender.value_or(track.nsfNoiseProtection);
            request.neuralGuardStartSeconds=request.neuralGuardEndSeconds=0;
            // Spectral analysis needs the real neighbouring PCM up to half
            // the configured window. Ownership/gain and the original source
            // clock stay EXACTLY unchanged. The bounded environment override
            // exists only for controlled no-context/context comparisons.
            const auto contextText=juce::SystemStats::getEnvironmentVariable("HACHI_NSF_ASSEMBLY_CONTEXT_MS",{}).trim();
            const auto assemblyContextSeconds=wcs?.025:worldAssembly?0.:contextText.isNotEmpty()
                ?std::clamp(contextText.getDoubleValue(),0.,200.)/1000.:sourceAnalysisContext;
            std::string key="native-source-assembly-v5|"+group.id.toStdString()+"|analysis-context="+std::to_string(assemblyContextSeconds);
            if(wcs&&renderComponent!=WavExportComponent::full){request.exportComponent=renderComponent;key+="|component="+std::to_string(int(renderComponent));}
            const auto* pitch=nativePitchLines.memberFor(plan->members.front().noteId);
            const bool hasGroupTarget=pitch&&pitch->line&&pitch->virtualSinglePitch;
            const auto appendOwnerKey=[&](std::string& dst,const ClipData& owner,const juce::String& noteId){
                dst+="|"+renderKey(owner,pitchAuthority,hifiganModelDirectory,inferenceConfiguration,utauResamplerFile,dsOptions,
                    defaultUtauOutputEngine,utauWavtoolFile,&bankStamp,&project.nativeConnections,keyPreparation,mldAssemblyTrial);
                if(!mldAssemblyTrial)if(const auto hash=authorWaveformHashes.find(noteId);hash!=authorWaveformHashes.end())dst+="|author="+std::to_string(hash->second);
            };
            const auto appendTarget=[&](std::string& dst){
                const auto frames=std::max(2,int(std::ceil((to-from)/.005))+1);
                request.targetMidi.reserve(std::size_t(frames));
                for(int i=0;i<frames;++i)request.targetMidi.push_back(hasGroupTarget?pitch->line->midiAt(std::min(to,from+i*.005)):0.f);
                if(mldAssemblyTrial){request.mld5SpliceBeforePitch=true;dst+="|mld-native-assembly-v2";}
                juce::MemoryOutputStream targetStamp;for(float value:request.targetMidi)targetStamp.writeFloat(value);
                dst+="|target="+juce::SHA256(targetStamp.getData(),targetStamp.getDataSize()).toHexString().toStdString();
            };
            // Resolve the complete identity BEFORE opening the PCM windows.
            // Only a finished exact hit may bypass member preparation.
            juce::MemoryOutputStream geometry;
            for(auto& m:plan->members){
                const auto found=ownerByNote.find(m.noteId);
                if(found==ownerByNote.end()||!found->second){issue="Virtual source assembly lost its expanded source owner";break;}
                appendOwnerKey(key,*found->second,m.noteId);
                if(vocalTrack&&track.normalizeVolume)geometry.writeFloat(nativeLevelGain(*found->second,true));
                if(mldAssemblyTrial){
                    const auto& owner=*found->second;
                    const auto& controls=preparedAssemblyOwnerRequest(assemblyOwnerRequests,owner,track,hifiganModelDirectory,
                        inferenceConfiguration,nativePitchLines,nativeEnvelopes,preparationStats);
                    writeResolvedControls(geometry,controls);
                    auto original=authorByNote.find(m.noteId);const auto& a=original==authorByNote.end()?owner:*original->second;
                    geometry.writeDouble(owner.startSeconds);geometry.writeDouble(a.startSeconds);geometry.writeFloat(a.gain);
                    for(double v:{a.fadeInSeconds,a.fadeOutSeconds,a.crossfadeInSeconds,a.crossfadeOutSeconds})geometry.writeDouble(v);
                    juce::ValueTree gain("AssemblyAuthorGain");writeClipGainEnvelope(gain,a);gain.writeToStream(geometry);
                    const auto spans=sourceEdgeSpans.find(owner.id);
                    geometry.writeInt64(spans==sourceEdgeSpans.end()?0:juce::int64(spans->second.size()));
                    if(spans!=sourceEdgeSpans.end())for(auto& s:spans->second){
                        geometry.writeBool(s.entryWindowActive);geometry.writeBool(s.exitWindowActive);
                        for(double v:{s.begin,s.end,s.entryFrom,s.entryTo,s.exitFrom,s.exitTo,s.termination})geometry.writeDouble(v);}
                }
                geometry.writeString(m.noteId);geometry.writeDouble(m.from);geometry.writeDouble(m.to);geometry.writeDouble(m.middle);geometry.writeBool(m.transition);
                geometry.writeDouble(m.sourceFromSeconds);geometry.writeDouble(m.sourceToSeconds);
                geometry.writeBool(found->second->muted);geometry.writeInt64(found->second->sourceFile.getSize());
            }
            geometry.writeBool(hasGroupTarget);geometry.writeDouble(plan->splitMiddleTargetSeconds);
            for(auto& h:plan->handovers){geometry.writeString(h.leftNoteId);geometry.writeString(h.rightNoteId);geometry.writeDouble(h.from);geometry.writeDouble(h.to);geometry.writeBool(h.reverseTime);
                if(h.usesSplice()){geometry.writeString("splice-edges");geometry.writeDouble(h.outDuration);geometry.writeDouble(h.inDuration);}}
            for(auto& m:plan->contributionMembers){geometry.writeString(m.noteId);geometry.writeDouble(m.from);geometry.writeDouble(m.to);geometry.writeDouble(m.middle);geometry.writeBool(m.transition);}
            for(auto [a,b]:plan->contributionRanges){geometry.writeInt64(a);geometry.writeInt64(b);}
            key+="|geometry="+juce::SHA256(geometry.getData(),geometry.getDataSize()).toHexString().toStdString();
            appendTarget(key);key=compactRenderKey(std::move(key));
            const auto old=renderCache.find(key);
            const bool exact=issue.isEmpty()&&old!=renderCache.end()&&old->second&&old->second->ready.load(std::memory_order_acquire)
                &&old->second->warning.isEmpty()&&old->second->assemblySliceRate>0;
            if(exact){request.sourceRate=old->second->assemblySliceRate;++update.skippedAssemblies;}
            for(std::size_t index=0;!exact&&index<plan->members.size()&&issue.isEmpty();++index)
            {
                const auto& member=plan->members[index];
                // Build the note -> owning clip index once per track; the former
                // per-member scan was quadratic in (members x clips x notes).
                const auto ownerAt=ownerByNote.find(member.noteId);
                const ClipData* owner=ownerAt==ownerByNote.end()?nullptr:ownerAt->second;
                if(!owner){issue="Virtual source assembly lost its expanded source owner";break;}
                auto memberRequest=preparedAssemblyOwnerRequest(assemblyOwnerRequests,*owner,track,hifiganModelDirectory,
                    inferenceConfiguration,nativePitchLines,nativeEnvelopes,preparationStats); // copy; per-part moves never consume the template
                const auto neutral=[&](const auto& values)
                {for(std::size_t i=0;i<values.size();++i)if(owner->startSeconds+i*.005>=member.from-1.e-9&&owner->startSeconds+i*.005<=member.to+1.e-9&&std::abs(values[i])>=1.e-6f)return false;return true;};
                if(!mldAssemblyTrial&&!wcs&&std::any_of(memberRequest.robustPitchCurve.begin(),memberRequest.robustPitchCurve.end(),[](float v){return v>0.f;}))
                {issue="Virtual source assembly does not yet support robust pitch controls";break;}
                if(!mldAssemblyTrial&&!wcs&&(!neutral(memberRequest.tension)||!neutral(memberRequest.breath)))
                {issue="Virtual source assembly does not yet support non-neutral tension or breath controls";break;}
                const auto sourceKey=owner->sourceFile.getFullPathName().toStdString(); auto readerIt=readers.find(sourceKey); if(readerIt==readers.end()||!readerIt->second){auto opened=backend::openProjectReader(formatManager,owner->sourceFile);if(opened){readers[sourceKey]=std::move(opened);readerIt=readers.find(sourceKey);}}
                if(readerIt==readers.end()||!readerIt->second){issue="Virtual source recording is unavailable";break;}
                const auto& reader=*readerIt->second;
                const auto begin=juce::jlimit<juce::int64>(0,reader.lengthInSamples,
                    static_cast<juce::int64>(std::floor((member.sourceFromSeconds-assemblyContextSeconds)*reader.sampleRate)));
                const auto end=juce::jlimit<juce::int64>(begin,reader.lengthInSamples,
                    static_cast<juce::int64>(std::ceil((member.sourceToSeconds+assemblyContextSeconds)*reader.sampleRate)));
                const auto length=end-begin;
                if(length<=0||length>std::numeric_limits<int>::max())
                {issue="Virtual source assembly has invalid physical source coverage";break;}
                auto pcm=std::make_shared<juce::AudioBuffer<float>>(juce::jlimit(1,2,int(reader.numChannels)),int(length));
                pcm->clear();readerIt->second->read(pcm.get(),0,int(length),begin,true,pcm->getNumChannels()>1);
                auto author=std::make_shared<LoadedClip>();author->clip=*owner;
                // Recover AUTHOR fades/envelopes, not the projected internal
                // legacy-join suppression or newly added per-owner de-click.
                if(const auto found=authorByNote.find(member.noteId);found!=authorByNote.end())
                    {
                        const auto& original=*found->second;
                        author->clip.gain=original.gain;author->clip.fadeInSeconds=original.fadeInSeconds;author->clip.fadeOutSeconds=original.fadeOutSeconds;
                        author->clip.crossfadeInSeconds=original.crossfadeInSeconds;author->clip.crossfadeOutSeconds=original.crossfadeOutSeconds;
                        author->clip.gainEnvelope=original.gainEnvelope;author->clip.inheritedGainEnvelopes=original.inheritedGainEnvelopes;
                        shiftClipGainEnvelopes(author->clip,original.startSeconds-owner->startSeconds);
                    }
                if(const auto spans=sourceEdgeSpans.find(owner->id);spans!=sourceEdgeSpans.end())author->sourceEdges=spans->second;
                applyLevel(author->clip);
                for(auto& n:author->clip.notes){auto edge=vocal::remaining(n,plan.get());n.spliceFadeIn=edge.in;n.spliceFadeOut=edge.out;}
                author->prepareSpliceFades();
                author->clip.notes.clear();
                const auto origin=owner->startSeconds;
                auto gain=std::make_shared<const std::vector<float>>(std::move(memberRequest.noteGain));
                auto sourceMidi=std::make_shared<const std::vector<float>>(std::move(memberRequest.sourceMidi));
                auto formant=std::make_shared<const std::vector<float>>(std::move(memberRequest.formantSemitones));
                const bool mutedSource=owner->muted;
                // Same piecewise-linear frame-control sampling as RenderService.
                const auto sample=[](const std::vector<float>& values,double position,float fallback)
                {if(values.empty())return fallback;position=std::clamp(position,0.,double(values.size()-1));const auto i=std::size_t(position),j=std::min(i+1,values.size()-1);return values[i]+float(position-i)*(values[j]-values[i]);};
                backend::NsfHifiganSourcePart part;part.source=pcm;part.sampleRate=reader.sampleRate;
                part.supportFrom=member.from-from;part.supportTo=member.to-from;
                for(const auto& point:memberRequest.timeMap)part.timeMap.push_back({origin+point.targetSeconds-from,
                    owner->sourceOffsetSeconds+point.sourceSeconds-double(begin)/reader.sampleRate});
                part.gainDefinesSupport=true;
                if(wcs){
                    const auto n=std::find_if(owner->notes.begin(),owner->notes.end(),[&](const auto& note){return note.id==member.noteId;});
                    const auto mode=n!=owner->notes.end()&&!n->nativeUnpitched&&n->wcsKernel&&isWcsPitch(*n->wcsKernel)?wcsBackend(*n->wcsKernel):request.pitchBackend;
                    request.wcsPartKernels.push_back(mode);
                }
                if(wcs)request.wcsPartTone.emplace_back([tone=std::move(memberRequest.wcsTone),tension=std::move(memberRequest.tension),
                    breath=std::move(memberRequest.breath),from,origin,sample](double t){
                    const auto frame=(from+t-origin)/.005;
                    auto values=backend::sampleTone(tone,frame);
                    values[5]=std::clamp(values[5]+100.f*sample(tension,frame,0.f),-100.f,100.f);
                    values[6]=std::clamp(values[6]+100.f*sample(breath,frame,0.f),-100.f,100.f);
                    return values;
                });
                if(mldAssemblyTrial&&(!neutral(memberRequest.tension)||!neutral(memberRequest.breath)||!neutral(memberRequest.robustPitchCurve)))
                {
                    // Project the same musical owners as the PCM onto the
                    // group clock. Do not silently discard expression edits.
                    const auto frames=std::size_t(std::ceil((to-from)/.005))+1;
                    request.tension.resize(frames);request.breath.resize(frames);request.robustPitchCurve.resize(frames);
                    for(auto k=std::size_t(std::max(0.,std::floor((member.from-from)/.005)));k<frames;++k)
                    {
                        const auto time=from+k*.005;if(time>=member.to)break;
                        const auto w=float(nativeVirtualMemberContribution(*plan,index,time));if(w<=0.f)continue;
                        const auto frame=(time-origin)/.005;
                        request.tension[k]+=w*sample(memberRequest.tension,frame,0.f);
                        request.breath[k]+=w*sample(memberRequest.breath,frame,0.f);
                        if(w>=.5f&&sample(memberRequest.robustPitchCurve,frame,0.f)>0.f)request.robustPitchCurve[k]=float(index+1);
                    }
                }
                part.gainAt=[author,plan,index,from,origin,gain,sample,mutedSource](double seconds)
                {
                    if(mutedSource)return 0.f;
                    const auto absolute=from+seconds,local=absolute-origin;
                    return vocal::owner(author->clip,local,fadeEnvelope(*author,local,absolute))
                        *float(nativeVirtualMemberContribution(*plan,index,absolute))*sample(*gain,local/.005,1.f);
                };
                part.formantAt=[formant,from,origin](double seconds)
                {
                    if(formant->empty())return 0.f;
                    const auto pos=std::clamp((from+seconds-origin)/.005,0.,double(formant->size()-1));
                    const auto i=std::size_t(pos),j=std::min(i+1,formant->size()-1);
                    return (*formant)[i]+float(pos-i)*((*formant)[j]-(*formant)[i]);
                };
                if (!memberRequest.repairedSourceMidi.empty())
                    part.repairedSourceAt=[lane=std::move(memberRequest.repairedSourceMidi),from,origin](double seconds)
                    {
                        const auto pos=std::llround((from+seconds-origin)/.005);
                        return pos>=0 && std::size_t(pos)<lane.size()?lane[std::size_t(pos)]:0.f;
                    };
                part.sourceMidiAt=[sourceMidi,from,origin](double seconds)
                {
                    if(sourceMidi->empty())return 0.f;
                    const auto pos=std::clamp((from+seconds-origin)/.005,0.,double(sourceMidi->size()-1));
                    // Never interpolate a voiced frame through a source UV hole.
                    const auto i=std::size_t(pos),j=std::min(i+1,sourceMidi->size()-1);
                    if((*sourceMidi)[i]<=0||(*sourceMidi)[j]<=0)return 0.f;
                    return (*sourceMidi)[i]+float(pos-i)*((*sourceMidi)[j]-(*sourceMidi)[i]);
                };
                for(const auto& handover:plan->handovers)if(handover.rightNoteId==member.noteId&&std::abs(handover.to-handover.from)<=1.e-7)
                    part.sourceSpliceSeconds.push_back(handover.from-from);
                parts->push_back(std::move(part));
            }
             if(issue.isEmpty()&&!hasGroupTarget)
             {
                 bool voicedSource=false;for(const auto& part:*parts)for(double t=part.supportFrom;t<part.supportTo;t+=.005)if(part.sourceMidiAt&&part.sourceMidiAt(t)>0){voicedSource=true;break;}
                 if(voicedSource)
                 {
                     issue="Virtual source assembly has no authoritative single target";
                     for(const auto& curve:virtualPitchCurves)if(curve.connectionId==group.id+"/single-target"&&curve.issue.isNotEmpty())issue+=": "+curve.issue;
                 }
             }
            if(issue.isEmpty()&&!exact)
            {
                request.sourceAssembly=parts;request.sourceBuffer=parts->front().source;request.sourceRate=parts->front().sampleRate;
                request.sourceDurationSeconds=request.sourceBuffer->getNumSamples()/request.sourceRate;
            }
            if(issue.isNotEmpty())nativeSourceEdgeError+="Virtual group ["+group.id+"]: "+issue+"; ";
            if(issue.isNotEmpty())key+="|failed="+issue.toStdString();
            activeRenderKeys.insert(key);trackRenderKeys.insert(key);auto& state=renderCache[key];
            if(!state||(state->finished.load(std::memory_order_acquire)&&!state->ready.load(std::memory_order_acquire)))state=std::make_shared<RenderedClip>();
            if(issue.isEmpty())
            {
                const juce::ScopedLock sliceGuard(state->sliceLock);
                if(!state->scheduled.load())state->assemblySliceRate=request.sourceRate;
                for(const auto& owner:loadedClips)if(owner->trackId==track.id.toStdString()&&!owner->virtualBindings.empty()
                    &&owner->virtualBindings.front().plan==plan&&owner->rendered&&!owner->rendered->scheduled.exchange(true))
                {
                    RenderedClip::SliceTarget target{owner->rendered,
                        int(std::llround((owner->clip.startSeconds-from)*request.sourceRate)),
                        std::max(1,int(std::llround(owner->clip.durationSeconds*request.sourceRate)))};
                    if(state->ready.load(std::memory_order_acquire))sliceInto(*state,target);
                    else state->pendingSlices.push_back(std::move(target));
                }
            }
            else for(const auto& owner:loadedClips)if(owner->trackId==track.id.toStdString()&&!owner->virtualBindings.empty()
                &&owner->virtualBindings.front().plan==plan&&owner->rendered&&!owner->rendered->scheduled.load())
                {owner->rendered->warning=issue;owner->rendered->finished.store(true,std::memory_order_release);}
            auto output=std::make_unique<LoadedClip>();
            output->clip.id="__virtual-source-assembly/"+plan->members.front().noteId;
            output->clip.startSeconds=from;output->clip.durationSeconds=to-from;output->clip.gain=1.f;
            output->trackId=track.id.toStdString();output->trackGain=track.volume;output->trackPan=juce::jlimit(-1.f,1.f,track.pan);output->meter=meter;output->rendered=state;
            loadedClips.push_back(std::move(output));
            if(issue.isNotEmpty()){state->warning=issue;state->finished.store(true,std::memory_order_release);continue;}
            place(key,from,to,state->scheduled.load());
            if(!state->scheduled.exchange(true))
                renderService.renderMld5File(std::move(request),[state,sliceInto,generation=nativeWaveformGeneration](backend::RenderedAudio result)
                {
                    if(result.buffer.getNumSamples()>0&&result.sampleRate>0)
                    {
                        state->buffer=std::move(result.buffer);state->sampleRate=result.sampleRate;
                        state->firstAudibleSample=0;state->lastAudibleSample=state->buffer.getNumSamples()-1;
                        state->nativePeaks=measureNativeRenderedPeaks(state->buffer,state->sampleRate);
                        state->backend=std::move(result.backend);state->warning=std::move(result.warning);state->ready.store(true,std::memory_order_release);
                    }
                    else state->warning=result.warning.isNotEmpty()?result.warning:"Virtual source assembly returned no audio";
                    {
                        const juce::ScopedLock sliceGuard(state->sliceLock);
                        for(const auto& target:state->pendingSlices)
                            if(state->ready.load(std::memory_order_acquire))sliceInto(*state,target);
                            else {target.clip->warning=state->warning;target.clip->finished.store(true,std::memory_order_release);}
                        state->pendingSlices.clear();
                    }
                    state->progress.store(1.f,std::memory_order_release);state->finished.store(true,std::memory_order_release);generation->fetch_add(1,std::memory_order_release);
                },phrases.tag({key,from,to,[state]{state->scheduled.store(false,std::memory_order_release);}},phraseTrack));
        }
        trace("track "+track.id+" assembly groups ready elapsed_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-trackBeginMs,3));
        for (auto& group : pendingGroups)
        {
            // A clip may have been dropped between grouping and loading (an
            // unreadable source), which would leave the slices misaligned.
            if (group.clips.size() < 2 || group.rendered.size() != group.clips.size()) continue;
            const auto mergedKey = compactRenderKey(mergedRenderKey(group.clips, pitchAuthority,
                hifiganModelDirectory, inferenceConfiguration, &project.nativeConnections,keyPreparation)
                +(isWcsPitch(track.pitchAlgorithm)&&renderComponent!=WavExportComponent::full
                    ?"|component="+std::to_string(int(renderComponent)):std::string{}));
            activeRenderKeys.insert(mergedKey);
            trackRenderKeys.insert(mergedKey);
            auto& phrase = renderCache[mergedKey];
            if (phrase == nullptr || (phrase->finished.load(std::memory_order_acquire)
                && !phrase->ready.load(std::memory_order_acquire)))
                phrase = std::make_shared<RenderedClip>();
            const auto sourceKey = group.clips.front()->sourceFile.getFullPathName().toStdString();
            const auto readerIt = readers.find(sourceKey);
            const auto fileRate = readerIt != readers.end() && readerIt->second != nullptr
                ? readerIt->second->sampleRate : outputSampleRate.load();
            std::vector<RenderedClip::SliceTarget> targets;
            targets.reserve(group.clips.size());
            auto targetOffset = 0.0;
            for (std::size_t index = 0; index < group.clips.size(); ++index)
            {
                if(group.mld5Request)
                {
                    const auto origin=group.clips.front()->startSeconds;const auto* clip=group.clips[index];
                    const auto start=int(std::llround((clip->startSeconds-origin)*fileRate));
                    RenderedClip::SliceTarget target{group.rendered[index],start,std::max(1,int(std::ceil(clip->durationSeconds*fileRate))+2)};
                    target.timelineOffsetSeconds=origin+start/fileRate-clip->startSeconds;
                    target.contributionNormalization=[members=group.loaded](double absolute)
                    {
                        float windows=0;
                        for(const auto& member:members){const auto t=absolute-member->clip.startSeconds;if(t>=0&&t<member->clip.durationSeconds)windows+=fadeEnvelope(*member,t,absolute);}
                        // One shared phase/audio may overlap itself in several
                        // retained owners. Never sum it twice; author gains and
                        // envelopes still apply exactly once in the mixer.
                        return 1.f/std::max(1.f,windows);
                    };
                    targets.push_back(std::move(target));
                }
                else
                {
                    const auto start = static_cast<int>(std::llround(targetOffset * fileRate));
                    targetOffset += group.clips[index]->durationSeconds;
                    const auto end = static_cast<int>(std::llround(targetOffset * fileRate));
                    targets.push_back({ group.rendered[index], start, std::max(1, end - start) });
                }
            }
            {
                const juce::ScopedLock sliceGuard(phrase->sliceLock);
                if (phrase->ready.load(std::memory_order_acquire))
                    for (const auto& target : targets)
                        sliceInto(*phrase, target);
                else
                    for (auto& target : targets)
                        phrase->pendingSlices.push_back(std::move(target));
            }
            place(mergedKey,group.clips.front()->startSeconds,group.clips.back()->startSeconds+group.clips.back()->durationSeconds,phrase->scheduled.load());
            if (!phrase->scheduled.exchange(true))
            {
                auto request = group.mld5Request?std::move(*group.mld5Request):mergedRequestFor(group.clips, track, hifiganModelDirectory,
                    inferenceConfiguration, diagnosticLegacyUvCarrier, diagnosticSkipSharedPitch.value_or(false), &nativePitchLines);
                if(isWcsPitch(track.pitchAlgorithm))request.exportComponent=renderComponent;
                // A merged same-source session must stay bit-identical to one-shot
                // decoding, so the boundary diagnostics are skipped here.
                request.diagnosticContinuousSession = true;
                request.nsfIncrementalRender = diagnosticNsfIncrementalRender.value_or(request.nsfIncrementalRender);
                renderService.renderMld5File(std::move(request),
                    [phrase, sliceInto](backend::RenderedAudio result) mutable
                    {
                        if (result.buffer.getNumSamples() <= 0 || result.sampleRate <= 0.0)
                        {
                            const juce::ScopedLock sliceGuard(phrase->sliceLock);
                            phrase->warning = result.warning.isNotEmpty() ? result.warning
                                : "Continuous native source render returned no audio";
                            for (const auto& target : phrase->pendingSlices)
                            {
                                target.clip->warning = phrase->warning;
                                target.clip->progress.store(1.0f, std::memory_order_release);
                                target.clip->finished.store(true, std::memory_order_release);
                            }
                            phrase->pendingSlices.clear();
                            phrase->finished.store(true, std::memory_order_release);
                            return;
                        }
                        phrase->buffer = std::move(result.buffer);
                        phrase->sampleRate = result.sampleRate;
                        phrase->backend = std::move(result.backend);
                        phrase->warning = std::move(result.warning);
                        const juce::ScopedLock sliceGuard(phrase->sliceLock);
                        phrase->ready.store(true, std::memory_order_release);
                        phrase->finished.store(true, std::memory_order_release);
                        for (const auto& target : phrase->pendingSlices)
                            sliceInto(*phrase, target);
                        phrase->pendingSlices.clear();
                    }, phrases.tag({ mergedKey, group.clips.front()->startSeconds,
                         group.clips.back()->startSeconds + group.clips.back()->durationSeconds,
                         [phrase] { phrase->scheduled.store(false, std::memory_order_release); } },phraseTrack));
            }
        }
        // Only link unambiguous physical peers in the same resolved plan. An
        // edited clip must not consult the next clip in incidental track order.
        if((track.pitchAlgorithm==PitchAlgorithm::mld5||track.pitchAlgorithm==PitchAlgorithm::mld3
            ||track.pitchAlgorithm==PitchAlgorithm::mld3Smooth)
            &&juce::SystemStats::getEnvironmentVariable("HACHI_MLD_PEER_RESCUE",{}).trim()=="1")
        {
            using PeerKey=std::pair<const NativeVirtualConnectionPlan*,juce::String>;
            std::map<PeerKey,std::pair<LoadedClip*,std::size_t>> peers;
            for(auto k=trackLoadedBegin;k<loadedClips.size();++k)
                for(const auto& b:loadedClips[k]->virtualBindings)if(b.plan&&b.route==NativeVirtualRoute::processedOwnerMix)
                {
                    const auto key=PeerKey{b.plan.get(),b.plan->members[b.member].noteId};
                    const auto [it,unique]=peers.try_emplace(key,loadedClips[k].get(),b.member);
                    if(!unique)it->second.first=nullptr;
                }
            for(auto k=trackLoadedBegin;k<loadedClips.size();++k)
                for(auto& b:loadedClips[k]->virtualBindings)if(b.plan&&b.route==NativeVirtualRoute::processedOwnerMix)
                    for(const auto& h:b.plan->handovers)if(h.leftNoteId==b.plan->members[b.member].noteId)
                    {
                        const auto it=peers.find({b.plan.get(),h.rightNoteId});
                        if(it==peers.end())continue;
                        const auto* peer=it->second.first;
                        if(!peer||peer==loadedClips[k].get()||peer->clip.muted||!peer->rendered||peer->clip.gain<=0)continue;
                        b.incoming=peer->rendered;b.incomingStart=peer->clip.startSeconds;b.incomingMember=it->second.second;
                    }
        }
        trace("track "+track.id+" prepared total_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-trackBeginMs,3)
            +" clips="+juce::String(static_cast<int>(count)));
        if (reusableNative)
        {
            PreparedTrack cached;
            cached.dependencyKey = dependencyKey;
            cached.placements=std::move(trackPlacements);
            if(document&&!diffSingerExport&&renderComponent==WavExportComponent::full&&trackShowsAllNativeRegions(*author)&&nativeSourceEdgeError.length()==trackWarningBegin){
                cached.previewIdentity=preparationKey(*author,sourceReferenceDigests,nullptr,nullptr,nullptr,nullptr,true);
                for(auto i=trackLoadedBegin;i<loadedClips.size();++i){
                    auto& l=*loadedClips[i];
                    if(l.rendered&&!l.clip.muted&&!l.suppressDryFallback&&!l.accompaniment&&!l.displaySliceOnly&&l.phaseTrialWindows.empty())
                        l.previewIdentity=cached.previewIdentity;
                }
            }
            cached.clips.reserve(loadedClips.size() - trackLoadedBegin);
            for (auto i = trackLoadedBegin; i < loadedClips.size(); ++i) cached.clips.push_back(*loadedClips[i]);
            for (const auto& key : trackRenderKeys) cached.renders.emplace_back(key, renderCache.at(key));
            for (auto i = trackTraceBegin; i < mld5SourceSessionTrace.size(); ++i) cached.sourceTrace.add(mld5SourceSessionTrace[i]);
            cached.warning = nativeSourceEdgeError.substring(trackWarningBegin);
            preparedTracks[trackCacheId] = std::move(cached);
        }
    }
    // Templates never retain the previous generation. A monitored take may
    // bridge only a continuous run of live playback, not a later play/seek.
    if(!prior.empty()&&nativeSourceEdgeError.isEmpty())for(auto& l:loadedClips){
        if(l->previewIdentity.isEmpty()||!l->rendered||l->rendered->ready.load(std::memory_order_acquire)||l->rendered->finished.load(std::memory_order_acquire))continue;
        const auto it=prior.find({l->trackId,l->clip.id});
        if(it==prior.end()||!it->second.audio||it->second.identity!=l->previewIdentity)continue;
        l->previousPreview=it->second.audio;l->previewEpoch=epoch;++update.bridged;
    }
    // Prepare only the exact requested relationship, never change the normal
    // per-track admission/keys/warnings. The excluded dry reference has its
    // own bounded PCM sidecar and no mutable callback reader.
    std::string localEditId, localReferenceId;
    std::vector<LoadedClip> localReferenceClips;
    const auto findUniqueTrack = [&](const juce::String& id) -> const TrackData*
    {
        if (id.isEmpty()) return nullptr;
        const TrackData* found = nullptr;
        for (const auto& track : originalProject.tracks)
            if (track.id == id) { if (found) return nullptr; found = &track; }
        return found;
    };
    const auto hasNormalAudio = [&](const std::string& id)
    {
        return std::any_of(loadedClips.begin(), loadedClips.end(), [&](const auto& clip)
        { return clip->trackId == id && !clip->clip.muted && (clip->rendered || clip->reader); });
    };
    bool usedReferenceCache = false;
    if (const auto* edit = findUniqueTrack(requestedEditingTrack);
        edit && !edit->scoreReferenceOnly && !edit->referenceOnly && !edit->accompaniment
        && edit->compose && hasNormalAudio(edit->id.toStdString()))
    {
        localEditId = edit->id.toStdString();
        const auto* ref = findUniqueTrack(edit->referenceTrackId);
        if (ref && ref != edit && !ref->scoreReferenceOnly && (liveTransport||(!ref->muted&&(!anySolo||ref->solo)))
            && !trackUsesVoicebankSynthesis(*ref))
        {
            const auto refId = ref->id.toStdString();
            if (hasNormalAudio(refId)) localReferenceId = refId;
            else if (ref->referenceOnly && ref->id != auditionTrackId && !ref->compose)
            {
                ProjectData keyedTrack;
                keyedTrack.tracks.push_back(*ref);
                juce::MemoryOutputStream key;
                key.writeString(ProjectModel::canonicalStateFingerprint(keyedTrack));
                for (const auto& clip : ref->clips)
                {
                    key.writeInt64(clip.sourceFile.getSize());
                    key.writeInt64(clip.sourceFile.getLastModificationTime().toMilliseconds());
                    key.writeBool(clip.sourceFile.existsAsFile());
                }
                const auto digest = juce::SHA256(key.getData(), key.getDataSize()).toHexString();
                if (digest != editingReferenceCacheKey || editingReferenceCache.empty())
                {
                    editingReferenceCache = prepareEditingReference(*ref, formatManager);
                    editingReferenceCacheKey = digest;
                }
                if (!editingReferenceCache.empty())
                {
                    localReferenceId = refId;
                    localReferenceClips = editingReferenceCache;
                    usedReferenceCache = true;
                }
            }
        }
    }
    if (!usedReferenceCache)
    {
        editingReferenceCache.clear();
        editingReferenceCacheKey.clear();
    }
    // Keep only current native tracks; this is a one-snapshot reuse cache, not
    // an unbounded history of projects, analyses or old rendered buffers.
    std::erase_if(preparedTracks, [&](const auto& entry)
    {
        return std::none_of(originalProject.tracks.begin(), originalProject.tracks.end(),
            [&](const auto& track) { return track.id.toStdString() == entry.first; });
    });
    std::erase_if(histories,[&](const auto& pair){return !activeHistory.contains(pair.first)||pair.second.renders.empty();});
    auto contentDuration = 0.0;
    for (const auto& track : submitted.tracks)if(!track.scoreReferenceOnly)
        for (const auto& clip : track.clips)
            if (!clip.muted) contentDuration = std::max(contentDuration, clip.startSeconds + clip.durationSeconds);
    auto phrases = 0;
    for (const auto& key : activeRenderKeys) if (key.rfind("merged|", 0) == 0) ++phrases;
    // Resolve every clip to its track's overlap-normalisation slot here, on the
    // preparation lane. HACHI_RT_SCRATCH_INDEXED=0 keeps the audio thread on the
    // previous per-clip std::string hash + find + size-check/assign path.
    std::unordered_map<std::string, int> overlapTrackIndex;
    std::vector<std::vector<float>> overlapSumsNext;
    std::vector<std::vector<unsigned short>> overlapCountsNext;
    {
        const auto reserveSamples = static_cast<std::size_t>(
            std::max(1, expectedBlockSamples.load(std::memory_order_relaxed)));
        // prepareTrack already excludes other material tracks. Apply the reverse
        // gate to the final graph, including reused tracks, without dropping
        // normal audio needed by export or the explicit editing mix.
        const auto* focus = preview && !isolatedExport ? findUniqueTrack(auditionTrackId) : nullptr;
        const auto materialId = focus && focus->referenceOnly && !focus->scoreReferenceOnly
            ? focus->id.toStdString() : std::string{};
        for (auto& loaded : loadedClips)
        {
            loaded->hiddenByMaterialAudition = !materialId.empty() && loaded->trackId != materialId;
            const auto [slot, inserted] = overlapTrackIndex.try_emplace(
                loaded->trackId, static_cast<int>(overlapSumsNext.size()));
            if (inserted)
            {
                overlapSumsNext.emplace_back(reserveSamples, 0.0f);
                overlapCountsNext.emplace_back(reserveSamples, static_cast<unsigned short>(0));
            }
            loaded->overlapScratchIndex = slot->second;
        }
    }
    if (juce::SystemStats::getEnvironmentVariable("HACHI_MIX_BLOCK_GAIN", {}).trim() != "0")
    {
        // Size the mixer's per-clip block scratch here so the first block after
        // this publish already has capacity and the audio thread only fills it.
        const auto reserveSamples = static_cast<std::size_t>(
            std::max(1, expectedBlockSamples.load(std::memory_order_relaxed)));
        for (auto& loaded : loadedClips)
        {
            loaded->blockEnvelopeScratch.assign(reserveSamples, 0.0f);
            loaded->blockRouteScratch.assign(reserveSamples, 0);
            loaded->blockGainScratch.assign(reserveSamples, 0.0f);
        }
        // The bounded dry reference is mixed through the same path and must not
        // have to size its scratch on the audio thread either.
        for (auto& loaded : localReferenceClips)
        {
            loaded.blockEnvelopeScratch.assign(reserveSamples, 0.0f);
            loaded.blockRouteScratch.assign(reserveSamples, 0);
            loaded.blockGainScratch.assign(reserveSamples, 0.0f);
        }
    }
    std::vector<std::shared_ptr<LiveMix>> nextMix;
    if(liveTransport){
        const std::lock_guard guard(liveMixMutex);
        if(document!=mixDocument)return false;
        for(const auto& t:submitted.tracks)if(!t.scoreReferenceOnly){
            const auto it=liveMix.find(t.id.toStdString());
            if(it!=liveMix.end())nextMix.push_back(it->second);
        }
        const auto bind=[&](LoadedClip& c){const auto it=liveMix.find(c.trackId);if(it!=liveMix.end())c.mix=it->second;};
        for(auto& c:loadedClips)bind(*c);
        for(auto& c:localReferenceClips)bind(c);
    }
    {
        const std::scoped_lock requestLock(preparationRequestMutex);
        const juce::ScopedWriteLock lock(renderLock);
        if (generation != requestedPreparation.load(std::memory_order_acquire)
            || capturedSettings != settingsGeneration) return false;
        this->loadedClips.swap(loadedClips);
        publishedMix.swap(nextMix);
        lastNativeUpdate=update;publishedDocument=diffSingerExport?0:document;
        this->overlapScratchIndex.swap(overlapTrackIndex);
        this->overlapEnvelopeSumScratch.swap(overlapSumsNext);
        this->overlapCountScratch.swap(overlapCountsNext);
        this->trackMeters.swap(trackMeters);
        editingMixExtraClips.swap(localReferenceClips);
        preparedEditingTrack.swap(localEditId);
        preparedEditingReference.swap(localReferenceId);
        if (preparedEditingTrack.empty() && editingMixPlayback.exchange(false, std::memory_order_relaxed))
        {
            playing.store(false);
            editingMixLimiterGain.store(1.0f, std::memory_order_relaxed);
        }
        this->mld5SourceSessionTrace.swapWith(mld5SourceSessionTrace);
        this->nativeSourceEdgeError = std::move(nativeSourceEdgeError);
        this->renderComponent = renderComponent;
        this->componentExportError = componentExportError;
        this->utauRenderNoteSelection.swap(utauRenderNoteSelection);
        this->utauRenderedNoteHistory.swap(utauRenderedNoteHistory);
        diffSingerPlaybackHistory.swap(histories);
        nativeScorePrerollStartSeconds.store(nativeScorePrerollStart, std::memory_order_release);
        projectDurationSeconds.store(contentDuration, std::memory_order_release);
        mergedPhraseCount.store(phrases, std::memory_order_release);
        reusedPreparationTracks.store(reusedTracks, std::memory_order_release);
        builtPreparationTracks.store(builtTracks, std::memory_order_release);
        published = true;
    }
    // Large old snapshots/readers/keys are reclaimed on the preparation lane,
    // after renderLock is released, never on the callback or message thread.
    std::erase_if(renderCache, [&](const auto& item)
    {
        return renderComponent == WavExportComponent::full && !activeRenderKeys.contains(item.first);
    });
    trace("preparation counts expanded_parents="+juce::String(static_cast<int>(preparationStats.expandedParents))
        +" pitch_serializations="+juce::String(static_cast<int>(preparationStats.pitchSerializations))
        +" pitch_reuses="+juce::String(static_cast<int>(preparationStats.pitchHits))
        +" group_serializations="+juce::String(static_cast<int>(preparationStats.groupSerializations))
        +" group_reuses="+juce::String(static_cast<int>(preparationStats.groupHits))
        +" assembly_request_builds="+juce::String(static_cast<int>(preparationStats.assemblyRequestBuilds))
        +" assembly_request_reuses="+juce::String(static_cast<int>(preparationStats.assemblyRequestHits)));
    // Which entries are current has changed, so which notes have peaks has too.
    nativeWaveformGeneration->fetch_add(1, std::memory_order_release);
    utauWaveformGeneration.fetch_add(1, std::memory_order_release);
    return true;
}

void AudioEngine::refreshUtauWaveforms()
{
    // Nothing has landed and no clip has moved: the snapshot in hand is still
    // the answer, and rebuilding it would copy every note's peaks for nothing.
    if (utauWaveformGeneration.load(std::memory_order_acquire)
        == utauWaveformSnapshotGeneration)
        return;
    utauWaveformSnapshotGeneration = utauWaveformGeneration.load(std::memory_order_acquire);
    refreshUtauWaveformSnapshot();
}

float AudioEngine::fadeEnvelope(const ClipData& clip, double localSeconds)
{
    return vocal::clipEdges(clip,localSeconds);
}

const AudioEngine::NativeSourceEdgeSpan* AudioEngine::sourceEdgeAt(const LoadedClip& loaded,double local)
{
    const auto found=std::upper_bound(loaded.sourceEdges.begin(),loaded.sourceEdges.end(),local,[](double time,const auto& span){return time<span.begin;});
    if(found==loaded.sourceEdges.begin())return nullptr;
    const auto& span=*std::prev(found);return local>=span.begin&&local<span.end?&span:nullptr;
}
const AudioEngine::NativeVirtualBinding* AudioEngine::virtualBindingAt(const LoadedClip& loaded,double local,double absolute)
{
    const auto time=std::isfinite(absolute)?absolute:loaded.clip.startSeconds+local;
    for(const auto& binding:loaded.virtualBindings)
    {
        const auto& member=binding.plan->members[binding.member];
        if(time>=member.from&&time<member.to)return &binding;
    }
    return nullptr;
}
void AudioEngine::publishOwnerHandoverHold(const void* renderedKey,const std::vector<float>& frames,float meanRms)
{
    const auto holdMode=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_LEAD_HOLD",{});
    const auto extendMode=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_LEAD_EXTEND",{});
    if(holdMode!="1"&&extendMode!="1")return;
    if(frames.empty()||meanRms<=0.f)return;
    const auto threshold=0.15f*meanRms;int leadFrames=-1;
    for(std::size_t i=0;i<frames.size();++i)
        if(frames[i]>threshold){leadFrames=int(i);break;}
    // Interior silence: a VC recording can carry a silent stretch inside its own
    // region. While that stretch plays, the owner contributes nothing, so the
    // previous owner must keep sounding. Report the end of the longest such run.
    int silentRunEnd=-1;
    {
        std::size_t best=0,bestEnd=0,runStart=0;bool inRun=false;
        for(std::size_t i=0;i<frames.size();++i)
        {
            const bool quiet=frames[i]<=threshold;
            if(quiet&&!inRun){inRun=true;runStart=i;}
            else if(!quiet&&inRun){inRun=false;const auto len=i-runStart;
                if(len>best&&runStart>0){best=len;bestEnd=i;}}
        }
        if(inRun){const auto len=frames.size()-runStart;
            if(len>best&&runStart>0){best=len;bestEnd=frames.size();}}
        if(best>=6&&bestEnd>0&&bestEnd<frames.size())silentRunEnd=int(bestEnd);
    }
    if(leadFrames<=0&&silentRunEnd<=0)return;
    const auto hold=std::clamp(double(std::max(leadFrames,silentRunEnd))*0.005,0.0,0.05);
    const juce::ScopedWriteLock guard(renderLock);
    for(auto& loaded:loadedClips)
    {
        if(!loaded->rendered||loaded->rendered.get()!=renderedKey)continue;
        for(const auto& binding:loaded->virtualBindings)
        {
            if(!binding.plan)continue;
            const auto& plan=*binding.plan;
            if(binding.member>=plan.members.size())continue;
            auto store=std::make_shared<std::vector<double>>(
                plan.handoverHoldSeconds?*plan.handoverHoldSeconds:std::vector<double>(plan.handovers.size(),0.));
            if(store->size()!=plan.handovers.size())store->assign(plan.handovers.size(),0.);
            const auto note=plan.members[binding.member].noteId;bool changed=false;
            for(std::size_t i=0;i<plan.handovers.size();++i)
                if(plan.handovers[i].rightNoteId==note&&std::abs((*store)[i]-hold)>1.e-4)
                {
                    (*store)[i]=std::max((*store)[i],hold);changed=true;
                }
            if(holdMode=="1"&&changed){plan.handoverHoldSeconds=store;
                std::fprintf(stderr,"handover-hold note=%s hold=%.4f\n",note.toRawUTF8(),hold);
                std::fflush(stderr);}
            // Extend the handover instead of delaying its ramp: the OUTGOING owner
            // keeps sounding while the incoming owner is still ramp-silent, so the
            // summed energy does not drop into a hole.
            if(extendMode=="1")
            {
                auto ext=std::make_shared<std::vector<double>>(
                    plan.handoverExtendSeconds?*plan.handoverExtendSeconds:std::vector<double>(plan.handovers.size(),0.));
                if(ext->size()!=plan.handovers.size())ext->assign(plan.handovers.size(),0.);
                bool any=false;
                for(std::size_t i=0;i<plan.handovers.size();++i)
                    if(plan.handovers[i].rightNoteId==note&&std::abs((*ext)[i]-hold)>1.e-4)
                    {
                        (*ext)[i]=std::max((*ext)[i],hold);any=true;
                    }
                if(any){plan.handoverExtendSeconds=ext;
                    std::fprintf(stderr,"handover-extend note=%s ext=%.4f\n",note.toRawUTF8(),hold);
                    std::fflush(stderr);}
            }
            // Post-roll: as the OUTGOING side, extend this handover's end so the
            // rendered tail is faded out instead of cut. Same snapshot for both
            // sides keeps the contribution law normalised.
            const auto rollMs=juce::SystemStats::getEnvironmentVariable(
                "HACHI_MLD5_TEST_POSTROLL_MS",{}).getDoubleValue();
            if(std::isfinite(rollMs)&&rollMs>0.0&&plan.handovers.size()==plan.members.size()-1
                ||(std::isfinite(rollMs)&&rollMs>0.0))
            {
                const auto roll=std::clamp(rollMs/1000.0,0.0,0.03);
                auto ext=std::make_shared<std::vector<double>>(
                    plan.handoverExtendSeconds?*plan.handoverExtendSeconds:std::vector<double>(plan.handovers.size(),0.));
                if(ext->size()!=plan.handovers.size())ext->assign(plan.handovers.size(),0.);
                bool any=false;
                for(std::size_t i=0;i<plan.handovers.size();++i)
                    if(plan.handovers[i].leftNoteId==note&&std::abs((*ext)[i]-roll)>1.e-4)
                    {
                        (*ext)[i]=roll;any=true;
                    }
                if(any)plan.handoverExtendSeconds=ext;
            }
        }
    }
}
AudioEngine::VirtualContributionContext AudioEngine::VirtualContributionContext::fromEnvironment()
{
    // Read once per snapshot, never per sample: a GetEnvironmentVariableW plus
    // a juce::String allocation per sample cost more than the whole weighting
    // law (measured 3.14 s for 6.98 M samples before this was hoisted).
    VirtualContributionContext context;
    const auto ms=juce::SystemStats::getEnvironmentVariable(
        "HACHI_MLD5_TEST_LEAD_SHIFT_MS",{}).getDoubleValue();
    context.leadShiftMs=std::isfinite(ms)?ms:0.0;
    return context;
}

float AudioEngine::virtualContribution(const LoadedClip& loaded,double local,double absolute)
{
    static const auto context=VirtualContributionContext::fromEnvironment();
    return virtualContribution(loaded,local,absolute,context);
}

float AudioEngine::virtualContribution(const LoadedClip& loaded,double local,double absolute,
    const VirtualContributionContext& context)
{
    // Source-assembly routes suppress only the replaced physical support.
    // MLD5's route instead mixes the existing per-owner processed PCM with the
    // SAME group partition. Summing physical bindings is safe for split logical
    // roles: nativeVirtualMemberContribution selects only their incoming half.
    // A physical owner is emitted once, never once per note/binding.
    const auto time=std::isfinite(absolute)?absolute:loaded.clip.startSeconds+local;
    // Diagnostic: a member's rendered PCM often starts with a short digital
    // silence; delaying the handover schedule by that lead keeps the outgoing
    // owner audible until the incoming one actually has signal.
    const auto leadShiftMs=context.leadShiftMs;
    const auto planTime=leadShiftMs>0.0&&std::isfinite(leadShiftMs)?time-leadShiftMs*.001:time;
    bool bound=false;double weight=0;
    for(const auto& binding:loaded.virtualBindings)
    {
        const auto& member=binding.plan->members[binding.member];
        if(planTime<member.from||planTime>=member.to)continue;
        if(binding.route==NativeVirtualRoute::assemblyReplace)return 0.f;
        bound=true;weight+=nativeVirtualMemberContribution(*binding.plan,binding.member,planTime);
    }
    // Outside exact selected support, da in da_re keeps its original owner PCM.
    if(!bound)return 1.f;
    const auto& trial=loaded.handoverTrial;
    if(trial.length>0&&time>=trial.start&&time<trial.start+trial.length/48000.)
    {
        const auto w=NativeMld5HandoverSupport{trial.length}.outgoingShare(int(std::llround((time-trial.start)*48000.)));
        weight=weight*(1.-w)+(trial.outgoing?w:0.f);
    }
    // Tail rescue: an outgoing owner can be faded to zero by the plan while it
    // still has plenty of material and its own support has not ended. If the mix
    // is left with only silent/quiet owners there, the song drops into a hole.
    // Keep this owner audible, decaying to its own support end.
    static const bool tailRescue=[]{
        const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_TAIL_RESCUE",{});
        // Default ON: the rescue never regressed a measured metric and it removes
        // the silent holes an outgoing owner left behind. Set 0 to restore.
        return text.trim()!="0";
    }();
    if(tailRescue&&bound&&loaded.rendered&&!loaded.rendered->rmsFrames.empty()
        &&loaded.rendered->meanRms>0.f)
    {
        for(const auto& binding:loaded.virtualBindings)
        {
            if(!binding.plan||binding.member>=binding.plan->members.size())continue;
            const auto& member=binding.plan->members[binding.member];
            if(planTime<member.from||planTime>=member.to)continue;
            const auto& plan=*binding.plan;
            for(std::size_t i=0;i<plan.handovers.size();++i)
            {
                if(plan.handovers[i].leftNoteId!=member.noteId)continue;
                const auto fadeEnd=std::max(plan.handovers[i].to,plan.handovers[i].from);
                const auto span=member.to-fadeEnd;
                if(span<1.e-4)continue;
                // Join the rescue floor to the existing fade BEFORE it reaches
                // zero. Switching it on at the first zero sample creates a step.
                const auto attack=std::min({.003,span,fadeEnd-member.from});
                if(attack<=0.||planTime<=fadeEnd-attack)continue;
                const auto smooth=[](double u){u=std::clamp(u,0.,1.);return u*u*(3.-2.*u);};
                const auto phase=std::clamp((member.to-planTime)/span,0.0,1.0);
                const auto& frames=loaded.rendered->rmsFrames;
                const auto pos=std::clamp(local/.005-.5,0.,double(frames.size()-1));
                const auto idx=std::size_t(pos);
                const auto rms=frames[idx]+(frames[std::min(idx+1,frames.size()-1)]-frames[idx])*(pos-double(idx));
                // Continuous eligibility, rather than a binary 5 ms RMS gate.
                const auto eligible=smooth((rms/loaded.rendered->meanRms-.25)/.10);
                double rescue=.45*phase*phase*eligible*smooth(1.+(planTime-fadeEnd)/attack);
                if(rescue>weight&&binding.incoming&&binding.incoming->ready.load(std::memory_order_acquire))
                {
                    const auto& peer=*binding.incoming;
                    const auto dt=time-binding.incomingStart-peer.timelineOffsetSeconds;
                    if(!peer.rmsFrames.empty()&&peer.sampleRate>0.&&dt>=0.&&dt*peer.sampleRate<peer.buffer.getNumSamples())
                    {
                        const auto p=std::clamp(dt*peer.sampleRate/std::max(1.,std::round(peer.sampleRate*.005))-.5,
                                                0.,double(peer.rmsFrames.size()-1));
                        const auto j=std::size_t(p);
                        const auto level=peer.rmsFrames[j]+(peer.rmsFrames[std::min(j+1,peer.rmsFrames.size()-1)]-peer.rmsFrames[j])*(p-j);
                        const auto audible=level*nativeVirtualMemberContribution(plan,binding.incomingMember,planTime);
                        // Reduce only the extra tail, never the planned overlap.
                        // Keep the full historical fill when the receiver is silent.
                        rescue*=1.-smooth((audible/std::max(.001,double(loaded.rendered->meanRms))-.10)/.40);
                    }
                }
                weight=std::max(weight,rescue);
            }
        }
    }
    // A zero-width join cuts the outgoing owner with a step while the incoming
    // owner starts softly, which reads as a click. Taper the outgoing owner over
    // the last few milliseconds so the two meet smoothly.
    static const double zeroJoinFadeMs=[]{
        const auto text=juce::SystemStats::getEnvironmentVariable(
            "HACHI_MLD5_TEST_ZEROJOIN_FADE_MS",{});
        const auto ms=text.getDoubleValue();
        return std::isfinite(ms)&&ms>0.0?std::clamp(ms,2.0,30.0):0.0;
    }();
    if(zeroJoinFadeMs>0.0&&bound)
    {
        for(const auto& binding:loaded.virtualBindings)
        {
            if(!binding.plan||binding.member>=binding.plan->members.size())continue;
            const auto& member=binding.plan->members[binding.member];
            if(planTime<member.from||planTime>=member.to)continue;
            const auto& plan=*binding.plan;
            for(std::size_t i=0;i<plan.handovers.size();++i)
            {
                if(plan.handovers[i].leftNoteId!=member.noteId)continue;
                if(plan.handovers[i].to>plan.handovers[i].from+1.e-6)continue;
                const auto fadeStart=member.to-zeroJoinFadeMs*.001;
                if(planTime<=fadeStart)continue;
                const auto phase=std::clamp((member.to-planTime)/(zeroJoinFadeMs*.001),0.0,1.0);
                weight*=phase*phase*(3.0-2.0*phase);
            }
        }
    }
    return float(std::clamp(weight,0.,1.));
}
void AudioEngine::LoadedClip::prepareSpliceFades()
{
    spliceFades.clear();
    if(std::none_of(clip.notes.begin(),clip.notes.end(),[](const auto& n){return n.spliceFadeIn>0.||n.spliceFadeOut>0.;}))return;
    const auto clock=nativeClipClock(clip);
    for(const auto& n:clip.notes)if(n.spliceFadeIn>0.||n.spliceFadeOut>0.)
    {
        const auto span=nativeNoteVisualSpan(n,clip,&clock);
        const auto length=span.to-span.from;if(length<=0)continue;
        spliceFades.push_back({span.from-clip.startSeconds,span.to-clip.startSeconds,std::min(length,n.spliceFadeIn),std::min(length,n.spliceFadeOut)});
    }
}

float AudioEngine::fadeEnvelope(const LoadedClip& loaded,double local,double absolute)
{
    auto gain=fadeEnvelope(loaded.clip,local)*virtualContribution(loaded,local,absolute); // author fades stay separately multiplicative
    if(loaded.rawSpliceEnvelope)for(const auto& note:loaded.clip.notes){
        const auto t=local-note.startSeconds;
        if(t>=0.&&t<note.durationSeconds){gain*=vocal::noteLevel(note,t,amplitudeGainAt(note.amplitudeEnvelope,t,note.amplitudeEnvelopeBasePercent));break;}
    }
    for(const auto& fade:loaded.spliceFades)if(local>=fade.from&&local<fade.to)
    {
        gain*=vocal::edges(local-fade.from,fade.to-fade.from,fade.in,fade.out);
    }
    // Onset lift: a recording can begin far below its own mean, so an incoming
    // owner meets a loud tail with a nearly silent attack. Lift only the first
    // few milliseconds of its OWN audio (never borrowed material).
    static const double onsetLiftMs=[]{
        const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_ONSET_LIFT_MS",{});
        if(text.trim()=="0")return 0.0;
        const auto ms=text.isEmpty()?20.0:text.getDoubleValue();
        return std::isfinite(ms)&&ms>0.0?std::clamp(ms,2.0,40.0):0.0;
    }();
    if(!loaded.preserveSourceDynamics&&onsetLiftMs>0.0&&gain>0.f&&local>=0.0&&local<onsetLiftMs*.001
        &&loaded.rendered&&!loaded.rendered->rmsFrames.empty()&&loaded.rendered->meanRms>0.f)
    {
        const auto idx=std::size_t(local/.005);
        if(idx<loaded.rendered->rmsFrames.size())
        {
            const auto localRms=loaded.rendered->rmsFrames[idx];
            if(localRms<0.6f*loaded.rendered->meanRms)
            {
                const auto phase=float(1.0-local/(onsetLiftMs*.001));
                const auto target=std::min(2.5f,0.6f*loaded.rendered->meanRms/std::max(1.e-4f,localRms));
                gain*=1.f+(target-1.f)*phase*phase;
            }
        }
    }
    // Diagnostic: report every owner's weight at one instant, so a silent spot can
    // be explained by the weights alone instead of guessing.
    {
        static const double traceAt=[]{
            const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TRACE_AT",{});
            const auto value=text.getDoubleValue();
            return std::isfinite(value)&&value>0.0?value:0.0;
        }();
        static bool traced=false;
        if(traceAt>0.0&&std::abs(absolute-traceAt)<1.1e-5)
        {
            std::fprintf(stderr,"trace t=%.6f clip=%s local=%.6f gain=%.5f bindings=%d duration=%.4f\n",
                absolute,loaded.clip.sourceFile.getFileName().toRawUTF8(),local,double(gain),
                int(loaded.virtualBindings.size()),loaded.clip.durationSeconds);
            std::fflush(stderr);
        }
    }
    if(loaded.tailReadSeconds>0.0&&local>loaded.clip.durationSeconds)
    {
        // Only the diagnostic post-roll is faded here; everything up to the
        // authored duration keeps the exact author/mixer envelope.
        const auto phase=std::clamp((loaded.clip.durationSeconds+loaded.tailReadSeconds-local)
            /loaded.tailReadSeconds,0.0,1.0);
        gain*=float(phase*phase*(3.0-2.0*phase));
    }
    // Diagnostic equal-loudness crossfade: only while this owner is inside its
    // ramp (0<w<1), pull both sides toward their own mean level, so a quiet
    // consonant onset cannot make the summed power collapse mid-handover.
    static const bool levelMatch=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_LEVEL_MATCH",{})=="1";
    if(levelMatch
        &&!loaded.virtualBindings.empty()&&absolute>-1.e30)
    {
        const auto w=virtualContribution(loaded,local,absolute);
        if(w>0.02f&&w<0.98f&&loaded.rendered&&!loaded.rendered->rmsFrames.empty()
            &&loaded.rendered->meanRms>0.f)
        {
            const auto idx=std::size_t(std::max(0.,local)/.005);
            if(idx<loaded.rendered->rmsFrames.size())
            {
                const auto local_rms=std::max(1e-4f,loaded.rendered->rmsFrames[idx]);
                // The dip at a handover is a level mismatch between two owners.
                // Allow a wider, still bounded correction for controlled tests.
                const auto capDb=[]{
                    const auto text=juce::SystemStats::getEnvironmentVariable(
                        "HACHI_MLD5_TEST_LEVEL_MATCH_DB",{});
                    const auto db=text.getDoubleValue();
                    return std::isfinite(db)&&db>0.0?std::clamp(db,1.0,24.0):6.0;
                }();
                const auto cap=float(std::pow(10.0,capDb/20.0));
                const auto c=std::clamp(loaded.rendered->meanRms/local_rms,1.f/cap,cap);
                const auto bell=std::sin(juce::MathConstants<float>::pi*w);
                gain*=1.f+(c-1.f)*bell*bell;
            }
        }
    }
    if(loaded.powerJoinIn||loaded.powerJoinOut)
    {
        // 1/sqrt(2) on both sides of a zero-width join keeps the summed power
        // flat; the shape is the same smoothstep the declick used.
        constexpr double floorGain=0.7071067811865476;
        const auto curve=[](double phase){const auto x=std::clamp(phase,0.0,1.0);return x*x*(3.0-2.0*x);};
        const auto span=std::max(1.e-6,loaded.powerJoinMs*.001);
        if(loaded.powerJoinIn)gain*=float(floorGain+(1.-floorGain)*curve(local/span));
        if(loaded.powerJoinOut)gain*=float(floorGain+(1.-floorGain)*curve((loaded.clip.durationSeconds-local)/span));
    }
    const auto state=loaded.rendered&&loaded.rendered->ready.load(std::memory_order_acquire)?loaded.rendered:loaded.fallbackRendered;
    if(state&&state->contributionNormalization)gain*=state->contributionNormalization(std::isfinite(absolute)?absolute:loaded.clip.startSeconds+local);
    const auto* span=sourceEdgeAt(loaded,local);if(!span)return gain;
    const auto curve=[](double phase){const auto x=static_cast<float>(juce::jlimit(0.0,1.0,phase));return x*x*(3.0f-2.0f*x);};
    if(span->entryWindowActive)
        gain*=span->entryTo>span->entryFrom?curve((local-span->entryFrom)/(span->entryTo-span->entryFrom)):(local>=span->entryTo?1.0f:0.0f);
    if(span->exitWindowActive)
    {
        if(local>=span->termination)return 0.0f;
        gain*=span->exitTo>span->exitFrom?curve((span->exitTo-local)/(span->exitTo-span->exitFrom)):(local<span->exitTo?1.0f:0.0f);
    }
    return gain; // internal members stay flat: their termination metadata is not an exposed end
}
std::optional<float> AudioEngine::diagnosticNativeSourceEdgeGain(const juce::String& clipId,double local) const
{
    const juce::ScopedReadLock guard(renderLock);
    const auto found=std::find_if(loadedClips.begin(),loadedClips.end(),[&](const auto& loaded){return loaded->clip.id==clipId;});
    if(found==loadedClips.end())return {};return fadeEnvelope(**found,local);
}

std::vector<std::pair<double,int>> AudioEngine::diagnosticInstallAllMld5HandoverSupport()
{
    struct Trio { double time; juce::String a,b,c; };
    std::vector<Trio> pending;
    {
        const juce::ScopedReadLock guard(renderLock);
        std::map<const NativeVirtualConnectionPlan*,std::map<std::size_t,juce::String>> owners;
        for(const auto& clip:loadedClips)
            if(clip->virtualBindings.size()==1)
            {
                const auto& b=clip->virtualBindings.front();
                if(b.plan&&b.route==NativeVirtualRoute::processedOwnerMix)
                {
                    auto& group=owners[b.plan.get()];
                    if(!group.emplace(b.member,clip->clip.id).second)group[b.member].clear();
                }
            }
        for(const auto& [plan,group]:owners)
        {
            if(plan->members.size()<3||plan->handovers.size()+1!=plan->members.size()||!plan->contributionRanges.empty())continue;
            for(std::size_t i=1;i+1<plan->members.size();++i)
            {
                if(!plan->members[i].transition||plan->members[i-1].transition||plan->members[i+1].transition
                    ||!group.count(i-1)||!group.count(i)||!group.count(i+1))continue;
                if(group.at(i-1).isEmpty()||group.at(i).isEmpty()||group.at(i+1).isEmpty())continue;
                if(std::abs(plan->handovers[i-1].to-plan->handovers[i].from)>1.e-8)continue;
                pending.push_back({plan->handovers[i-1].to,group.at(i-1),group.at(i),group.at(i+1)});
            }
        }
    }
    std::sort(pending.begin(),pending.end(),[](const auto& a,const auto& b){return std::tie(a.time,a.a)<std::tie(b.time,b.a);});
    std::vector<std::pair<double,int>> installed;
    for(const auto& p:pending)
        if(const auto n=diagnosticInstallMld5HandoverSupport(p.a,p.b,p.c,p.time);n>0)installed.emplace_back(p.time,n);
    return installed;
}

int AudioEngine::diagnosticInstallMld5HandoverSupport(const juce::String& outgoing,const juce::String& bridge,const juce::String& incoming,double at)
{
    if(!std::isfinite(at)||at<0.||at>86400.||outgoing==bridge||bridge==incoming||outgoing==incoming)return 0;
    const double start=std::ceil(at*48000.-1.e-7)/48000.;
    const auto a=diagnosticWeightedOwnerWindow(outgoing,start,2880,false);
    const auto b=diagnosticWeightedOwnerWindow(bridge,start,2880,false);
    const auto c=diagnosticWeightedOwnerWindow(incoming,start,2880,false);
    const auto support=planNativeMld5HandoverSupport(a,b,c);
    if(!support.endSample)return 0;
    const juce::ScopedWriteLock guard(renderLock);
    const auto lookup=[&](const auto& id)->LoadedClip*
    {
        for(const auto& clip:loadedClips)if(clip->clip.id==id)return clip.get();
        return nullptr;
    };
    auto* left=lookup(outgoing);auto* middle=lookup(bridge);auto* right=lookup(incoming);
    const auto end=start+support.endSample/48000.;
    for(const auto* clip:{left,middle,right})
    {
        if(!clip||clip->virtualBindings.size()!=1||clip->handoverTrial.length||clip->clip.muted)return 0;
        const auto& bind=clip->virtualBindings.front();
        const auto& member=bind.plan->members[bind.member];
        if(bind.route!=NativeVirtualRoute::processedOwnerMix||member.from>start||member.to<end)return 0;
    }
    const auto& x=left->virtualBindings.front();const auto& y=middle->virtualBindings.front();const auto& z=right->virtualBindings.front();
    if(x.plan!=y.plan||x.plan!=z.plan||x.member+1!=y.member||y.member+1!=z.member)return 0;
    for(auto* clip:{left,middle,right})clip->handoverTrial={start,support.endSample,clip==left};
    return support.endSample;
}

bool AudioEngine::diagnosticInstallMld5PhasePair(const juce::String& left,const juce::String& right,double from,double to)
{
    if(left==right||!std::isfinite(from)||!std::isfinite(to)||to<=from||to-from>.1)return false;
    const auto start=std::ceil(from*48000.)/48000.;
    const auto count=int(std::floor((to-start)*48000.));
    if(count<900||count>4800)return false;
    const auto l=diagnosticWeightedOwnerWindow(left,start,count,false),r=diagnosticWeightedOwnerWindow(right,start,count,false);
    const auto lp=diagnosticPeriodicOwnerWindow(left,start,count),rp=diagnosticPeriodicOwnerWindow(right,start,count);
    const auto lw=diagnosticWeightedOwnerWindow(left,start,count),rw=diagnosticWeightedOwnerWindow(right,start,count);
    if(l.size()!=std::size_t(count)||r.size()!=l.size()||lw.size()!=l.size()||rw.size()!=l.size())return false;
    std::vector<float> lg(l.size()),rg(l.size());
    const auto gain=[](float a,float b,float previous){return std::abs(a)>.001f?std::clamp(b/a,0.f,4.f):previous;};
    for(std::size_t i=0;i<l.size();++i){lg[i]=gain(l[i],lw[i],i?lg[i-1]:0.f);rg[i]=gain(r[i],rw[i],i?rg[i-1]:0.f);}
    const auto plan=backend::planMld5OverlapPhase(l,r,lp,rp,lg,rg);
    if(plan.knots.empty())return false;
    std::vector<float> lo(l.size()),ro(l.size());
    const bool fixed=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_FIXED_PHASE",{})=="1";
    float fixedLeft=0.f,fixedRight=0.f;
    std::size_t next=1;
    for(int i=1;i<count-1;++i)
    {
        while(i>plan.knots[next].sample)++next;
        const auto a=plan.knots[next-1],b=plan.knots[next];
        const auto lag=a.lag+(b.lag-a.lag)*float(i-a.sample)/float(b.sample-a.sample);
        const auto span=int(std::ceil(std::abs(lag)))+1;
        if(lag==0||i-span<0||i+span>=count||lg[i]<.02f||rg[i]<.02f)continue;
        bool wet=true;for(int j=i-span;j<=i+span;++j)wet=wet&&lp[j]&&rp[j];
        if(!wet)continue;
        const auto w=rg[i]/(lg[i]+rg[i]);lo[i]=-w*lag;ro[i]=(1.f-w)*lag;
    }
    if(fixed)
    {
        // Unlike wavtool's whole-segment placement, keep authored clocks.
        // Blend two fixed-rate reads locally, only inside certified wet support.
        const auto peak=std::max_element(ro.begin(),ro.end(),[](float a,float b){return std::abs(a)<std::abs(b);});
        const auto at=std::size_t(peak-ro.begin());
        fixedLeft=lo[at];fixedRight=ro[at];
        const auto span=int(std::ceil(std::max(std::abs(fixedLeft),std::abs(fixedRight))))+2;
        for(int i=0;i<count;++i)
        {
            bool admitted=i-span>=0&&i+span<count;
            for(int j=i-span;admitted&&j<=i+span;++j)admitted=lp[j]&&rp[j];
            const auto mix=admitted&&fixedRight!=0.f?std::clamp(ro[i]/fixedRight,0.f,1.f):0.f;
            lo[i]=ro[i]=mix;
        }
        // No hard switch at the edge of a certified run (48 samples each side).
        int distance=0;
        for(int i=0;i<count;++i){distance=lo[i]>0.f?distance+1:0;ro[i]*=std::min(1.f,distance/48.f);}
        distance=0;
        for(int i=count-1;i>=0;--i){distance=lo[i]>0.f?distance+1:0;lo[i]=ro[i]*std::min(1.f,distance/48.f);ro[i]=lo[i];}
    }
    // Offset slope is instantaneous playback-rate modulation. The planner's
    // knot slew alone does not bound it after gain splitting and UV gating.
    // Bound each fully evaluated owner trajectory, not the fitted pair lag.
    if(!fixed&&juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_PHASE_PITCH_GUARD",{})=="1")
    {
        constexpr float maxRateDeviation=.017f; // about 30 cents in either direction
        float steepest=0.f;
        for(const auto* offsets:{&lo,&ro})
            for(std::size_t i=1;i<offsets->size();++i)
                steepest=std::max(steepest,std::abs((*offsets)[i]-(*offsets)[i-1]));
        if(steepest>maxRateDeviation)
        {
            const auto scale=maxRateDeviation/steepest;
            for(auto* offsets:{&lo,&ro})for(auto& offset:*offsets)offset*=scale;
        }
    }
    if(std::none_of(lo.begin(),lo.end(),[](float x){return x!=0.f;}))return false;
    // Diagnostic only: compensate destructive interference, not quiet phones.
    // Measure AFTER the candidate shift; require both wet paths for the whole
    // 6 ms window. No makeup outside that support or across UV boundaries.
    const bool recoverEnergy=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_LOCAL_ENERGY",{})=="1";
    std::vector<float> recovery;
    // Audition the candidate with the same interpolation and owner gains before
    // publishing it. A local rise in energy is not enough if a new step or
    // a deeper neighbouring notch is introduced. Work stays off the audio thread.
    const auto read=[](const std::vector<float>& pcm,float position)
    {
        const auto i=std::size_t(position);
        const auto next=std::min(i+1,pcm.size()-1);
        return pcm[i]+(pcm[next]-pcm[i])*(position-float(i));
    };
    std::vector<double> beforePower(l.size()+1),afterPower(l.size()+1);
    constexpr int window=192;
    const auto passesPairGuard=[&](float strength)
    {
        if(recoverEnergy)
        {
            recovery.assign(count,0.f);
            double sum=0.,reference=0.;int run=0;
            std::array<double,288> energies{},powers{};
            for(int i=0;i<count;++i)
            {
                if(!lp[i]||!rp[i]||lg[i]<.08f||rg[i]<.08f||(!lo[i]&&!ro[i]))
                {run=0;sum=reference=0.;continue;}
                const auto shifted=[&](const auto& pcm,float offset,float delay){
                    if(offset==0.f)return 0.f;
                    return fixed?offset*strength*(read(pcm,float(i)+delay)-pcm[i])
                        :read(pcm,float(i)+offset*strength)-pcm[i];};
                const double x=lw[i]+lg[i]*shifted(l,lo[i],fixedLeft);
                const double y=rw[i]+rg[i]*shifted(r,ro[i],fixedRight);
                const int slot=run%288;
                if(run>=288){sum-=energies[slot];reference-=powers[slot];}
                sum+=energies[slot]=(x+y)*(x+y);reference+=powers[slot]=x*x+y*y;
                if(++run<288||reference<.03||sum<.02*reference)continue;
                // A Hann envelope bounds edge slew; max boost 1.5 dB.
                const float lift=float(std::clamp(std::sqrt(reference/sum)-1.06,0.,.1885));
                if(lift>0.f&&run%24==0)for(int j=0;j<288;++j)
                {
                    auto& g=recovery[i-287+j];
                    g=std::max(g,lift*float(.5-.5*std::cos(juce::MathConstants<double>::twoPi*j/287.)));
                }
            }
        }
        float beforeStep=0,afterStep=0,lastBefore=lw.front()+rw.front(),lastAfter=lastBefore;
        for(int i=0;i<count;++i)
        {
            const auto before=lw[i]+rw[i];
            const auto correction=[&](const auto& pcm,float offset,float fixedOffset)
            {
                if(offset==0.f)return 0.f;
                return fixed?offset*strength*(read(pcm,float(i)+fixedOffset)-pcm[i])
                    :read(pcm,float(i)+offset*strength)-pcm[i];
            };
            const auto after=(before+lg[i]*correction(l,lo[i],fixedLeft)+rg[i]*correction(r,ro[i],fixedRight))
                *(recovery.empty()?1.f:1.f+recovery[i]);
            if(!std::isfinite(before)||!std::isfinite(after))return false;
            beforeStep=std::max(beforeStep,std::abs(before-lastBefore));
            afterStep=std::max(afterStep,std::abs(after-lastAfter));lastBefore=before;lastAfter=after;
            beforePower[i+1]=beforePower[i]+double(before)*before;
            afterPower[i+1]=afterPower[i]+double(after)*after;
        }
        if(afterStep>beforeStep*1.05f+.003f||afterPower.back()<beforePower.back()*.95)return false;
        for(int i=0;i+window<=count;i+=48)
        {
            const auto before=beforePower[i+window]-beforePower[i],after=afterPower[i+window]-afterPower[i];
            if(before>.0001&&after<before*.631)return false;
        }
        return true;
    };
    // The diagnostic command owns an isolated, stopped engine. Run one bounded
    // block through the real mixer, so third owners, stereo and final gain are
    // included in this guard. This is not a live playback entry point.
    if(playing.load()||auditionMode.load()||offlineRendering.load()||deviceManager.getCurrentAudioDevice()!=nullptr)return false;
    constexpr int contextSamples=402;
    const auto startSample=juce::int64(std::llround(start*48000.));
    const int lead=fixed?int(std::clamp(startSample,juce::int64(0),juce::int64(contextSamples))):0;
    const int captureCount=count+lead+(fixed?contextSamples:0);
    const auto capture=[&](juce::AudioBuffer<float>& pcm)
    {
        const auto position=timelineSample.exchange(startSample-lead);
        const auto rate=outputSampleRate.exchange(48000.);
        const auto end=playUntilSeconds.exchange(0.);
        const auto limiter=masterLimiterGain.exchange(1.f);
        offlineRendering.store(true);playing.store(true);
        juce::AudioSourceChannelInfo info(&pcm,0,captureCount);getNextAudioBlock(info);
        playing.store(false);offlineRendering.store(false);
        masterLimiterGain.store(limiter);playUntilSeconds.store(end);outputSampleRate.store(rate);timelineSample.store(position);
    };
    juce::AudioBuffer<float> mixBefore(2,captureCount),mixAfter(2,captureCount);
    capture(mixBefore);
    const auto setOffsets=[&](float strength)
    {
        const juce::ScopedWriteLock guard(renderLock);
        LoadedClip* a=nullptr;LoadedClip* b=nullptr;
        for(const auto& clip:loadedClips){if(clip->clip.id==left)a=clip.get();if(clip->clip.id==right)b=clip.get();}
        if(!a||!b||a->trackId!=b->trackId)return false;
        if(strength>0.f)
        {
            // The full-mix guard certifies a single interval. Do not stack
            // corrections on that interval, even for a different owner pair.
            const auto end=start+count/48000.;
            for(const auto& clip:loadedClips)
                for(const auto& window:clip->phaseTrialWindows)
                    if(window.start<end&&start<window.start+window.offsets48k.size()/48000.)return false;
            a->phaseTrialWindows.push_back({start,lo,fixedLeft,recovery});
            b->phaseTrialWindows.push_back({start,ro,fixedRight,recovery});
            for(auto* clip:{a,b})for(auto& offset:clip->phaseTrialWindows.back().offsets48k)offset*=strength;
        }
        else {a->phaseTrialWindows.pop_back();b->phaseTrialWindows.pop_back();}
        return true;
    };
    // A half-strength path retains timing bounds and can pass where the full
    // correction creates a new transient. Retest actual stereo at each step.
    const auto backoff=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_PHASE_BACKOFF",{})=="1";
    for(const float strength:{1.f,.5f,.25f})
    {
    if(!backoff&&strength<1.f)break;
    if(!passesPairGuard(strength))continue;
    if(!setOffsets(strength))return false;
    capture(mixAfter);
    float actualBeforeStep=0,actualAfterStep=0;
    for(int c=0;c<2;++c)for(int i=1;i<count;++i)
    {
        actualBeforeStep=std::max(actualBeforeStep,std::abs(mixBefore.getSample(c,lead+i)-mixBefore.getSample(c,lead+i-1)));
        actualAfterStep=std::max(actualAfterStep,std::abs(mixAfter.getSample(c,lead+i)-mixAfter.getSample(c,lead+i-1)));
    }
    bool accepted=actualAfterStep<=actualBeforeStep*1.05f+.003f;
    for(int i=0;accepted&&i+window<=count;i+=48)
    {
        double before=0.,after=0.;
        for(int j=i;j<i+window;++j)for(int c=0;c<2;++c)
        {
            const double x=mixBefore.getSample(c,lead+j),y=mixAfter.getSample(c,lead+j);
            before+=x*x;after+=y*y;
        }
        accepted=before<=.0001||after>=before*.631;
    }
    if(accepted&&fixed)
    {
        // Fixed-rate reads can still exchange the dominant mixed period.
        // Compare the same windows in the actual before/after stereo mix;
        // ambiguous or unsupported frames are not inferred to be pitch.
        const auto period=[](const juce::AudioBuffer<float>& pcm,int i)->double
        {
            constexpr int half=240;
            std::array<double,322> scores{};
            for(int lag=88;lag<322;++lag)
            {
                double x=0,y=0,xx=0,yy=0,xy=0;
                for(int j=i-half;j<i+half;++j)
                {
                    const int a=j-lag/2,b=a+lag;
                    const double u=.5*(pcm.getSample(0,a)+pcm.getSample(1,a));
                    const double v=.5*(pcm.getSample(0,b)+pcm.getSample(1,b));
                    x+=u;y+=v;xx+=u*u;yy+=v*v;xy+=u*v;
                }
                xx-=x*x/(2*half);yy-=y*y/(2*half);
                if(std::min(xx,yy)>1.e-4)scores[lag]=(xy-x*y/(2*half))/std::sqrt(xx*yy);
            }
            const auto peak=[&](int k){return scores[k]>scores[k-1]&&scores[k]>=scores[k+1];};
            double best=.8;
            for(int k=89;k<=320;++k)if(peak(k))best=std::max(best,scores[k]);
            for(int k=89;k<=320;++k)if(peak(k)&&scores[k]>=.8&&scores[k]>=best-.025)
            {
                const auto d=scores[k-1]-2*scores[k]+scores[k+1];
                return k+(d< -1.e-9 ? .5*(scores[k-1]-scores[k+1])/d : 0.);
            }
            return 0.;
        };
        double previousBefore=0.,previousAfter=0.;
        for(int i=lead;i<lead+count;i+=96)
        {
            if(i<401||i+401>=captureCount)continue;
            const auto before=period(mixBefore,i),after=period(mixAfter,i);
            if(before>0.&&after>0.&&previousBefore>0.&&previousAfter>0.)
            {
                const auto originalJump=1200.*std::abs(std::log2(before/previousBefore));
                const auto candidateJump=1200.*std::abs(std::log2(after/previousAfter));
                if(candidateJump>80.&&candidateJump>originalJump+40.){accepted=false;break;}
            }
            previousBefore=before;previousAfter=after;
        }
    }
    if(accepted)return true;
    if(!setOffsets(0.f))return false;
    }
    return false;
}

std::vector<unsigned char> AudioEngine::diagnosticPeriodicOwnerWindow(const juce::String& clipId,double start,int samples) const
{
    const juce::ScopedReadLock guard(renderLock);
    if(!std::isfinite(start)||samples<=0||samples>4800)return {};
    for(const auto& loaded:loadedClips) if(loaded->clip.id==clipId)
    {
        const auto state=loaded->rendered;
        if(!state||!state->ready.load(std::memory_order_acquire))return {};
        std::vector<unsigned char> result(static_cast<std::size_t>(samples),0);
        const auto dt=state->mld5PeriodicFrameSeconds;
        const auto& frames=state->mld5PeriodicFrames;
        if(!(dt>0)||frames.size()<2)return result;
        for(int i=0;i<samples;++i)
        {
            const auto local=start+i/48000.-loaded->clip.startSeconds;
            const auto frame=(local-state->timelineOffsetSeconds)/dt;
            if(local<0||local>=loaded->clip.durationSeconds||frame<0||frame>=double(frames.size()-1))continue;
            const auto at=static_cast<std::size_t>(frame);
            result[std::size_t(i)]=frames[at]&&frames[at+1];
        }
        return result;
    }
    return {};
}

#include "NativeOwnerDump.inc"

std::vector<float> AudioEngine::diagnosticWeightedOwnerWindow(const juce::String& clipId,double start,int samples,bool weighted) const
{
    const juce::ScopedReadLock guard(renderLock);
    if(!std::isfinite(start)||samples<=0||samples>4800)return {};
    for(const auto& loaded:loadedClips) if(loaded->clip.id==clipId)
    {
        const auto state=loaded->rendered;
        if(!state||!state->ready.load(std::memory_order_acquire)||!(state->sampleRate>0)||state->buffer.getNumChannels()<1)return {};
        const auto& clip=loaded->clip;
        const auto count=state->buffer.getNumSamples();
        std::vector<float> result(static_cast<std::size_t>(samples),0.f);
        for(int i=0;i<samples;++i)
        {
            const auto time=start+i/48000.;const auto local=time-clip.startSeconds;
            const auto position=(local-state->timelineOffsetSeconds)*state->sampleRate;
            if(local<0||local>=clip.durationSeconds||position<0||position>=count)continue;
            const auto left=int(std::floor(position)),right=std::min(count-1,left+1);
            const auto a=state->buffer.getSample(0,left),b=state->buffer.getSample(0,right);
            const auto sample=a+(b-a)*float(position-left);
            result[std::size_t(i)]=weighted?sample*fadeEnvelope(*loaded,local,time)
                *clip.gain*clipGainEnvelopeAt(clip,local):sample;
        }
        return result;
    }
    return {};
}

std::optional<float> AudioEngine::diagnosticRenderedOwnerRms(const juce::String& clipId,double fromLocal,double toLocal) const
{
    const juce::ScopedReadLock guard(renderLock);
    if(!std::isfinite(fromLocal)||!std::isfinite(toLocal)||toLocal<=fromLocal)return {};
    for(const auto& loaded:loadedClips) if(loaded->clip.id==clipId)
    {
        const auto state=loaded->rendered;
        if(!state||!state->ready.load(std::memory_order_acquire)||state->sampleRate<=0||state->buffer.getNumChannels()<1)return {};
        const auto count=state->buffer.getNumSamples();
        const auto index=[&](double t){return int(std::clamp(std::ceil((t-state->timelineOffsetSeconds)*state->sampleRate),0.,double(count)));};
        const auto first=index(fromLocal),last=index(toLocal);
        if(last<=first)return {};
        return state->buffer.getRMSLevel(0,first,last-first);
    }
    return {};
}

void AudioEngine::getNextAudioBlock(const juce::AudioSourceChannelInfo& requested)
{
    outputPulls.fetch_add(1,std::memory_order_relaxed);
    if (requested.buffer == nullptr || requested.numSamples <= 0) return;
    requested.clearActiveBufferRegion();
    if (!playing.load()) return;
    auto info=requested;

    const auto sampleRate = outputSampleRate.load();
    const auto blockStartSample = timelineSample.load();
    if(!offlineRendering.load()&&!auditionMode.load()) {
        const auto limit=playUntilSeconds.load();
        if(limit>0.) {
            const auto remaining=std::ceil(limit*sampleRate-1.e-7)-static_cast<double>(blockStartSample);
            if(remaining<=0.) {playing.store(false);editingMixPlayback.store(false);return;}
            if(remaining<info.numSamples)info.numSamples=static_cast<int>(remaining);
        }
    }
    const auto blockStart = static_cast<double>(blockStartSample) / sampleRate;
    const auto blockEnd = static_cast<double>(blockStartSample + info.numSamples) / sampleRate;
    if (!auditionMode.load(std::memory_order_relaxed) && !offlineRendering.load(std::memory_order_relaxed))
        renderService.setPlaybackPosition(blockStart);
    struct CallbackReadLock
    {
        const juce::ReadWriteLock& lock;
        bool held;
        CallbackReadLock(const juce::ReadWriteLock& value, bool offline) : lock(value), held(false)
        {
            if (offline) { lock.enterRead(); held = true; }
            else held = lock.tryEnterRead();
        }
        ~CallbackReadLock() { if (held) lock.exitRead(); }
    } guard(renderLock, offlineRendering.load(std::memory_order_relaxed));
    if (!guard.held)
    {
        // A writer holds renderLock (selection change, publish, export). The
        // output buffer was already cleared, so returning here dropped to
        // silence in the middle of a phrase: an audible gap and a click. Repeat
        // the immediately preceding block instead -- but only when it really is
        // the preceding block, so a seek can never replay old-position audio.
        if (info.buffer != nullptr
            && !offlineRendering.load(std::memory_order_relaxed)
            && !editingMixPlayback.load(std::memory_order_relaxed) && !lastLiveBlockWasEditingMix
            && lastLiveBlock.getNumSamples() > 0
            && lastLiveBlockStart + lastLiveBlock.getNumSamples() == blockStartSample)
        {
            const auto samples = std::min(info.numSamples, lastLiveBlock.getNumSamples());
            const auto channels = std::min(info.buffer->getNumChannels(),
                                           lastLiveBlock.getNumChannels());
            for (int channel = 0; channel < channels; ++channel)
                info.buffer->copyFrom(channel, info.startSample, lastLiveBlock, channel, 0, samples);
        }
        return;
    }
    // Export-only renders must never become the ordinary transport's voice.
    // The offline writer enables offlineRendering before requesting blocks.
    if (renderComponent != WavExportComponent::full && !offlineRendering.load()
        && !auditionMode.load()) return;

    for (const auto& [_, meter] : trackMeters)
        meter->store(meter->load(std::memory_order_relaxed) * 0.88f, std::memory_order_relaxed);

    if (auditionMode.load() && auditionReader != nullptr)
    {
        if(backend::audioReaderPending(*auditionReader)){mediaWaits.fetch_add(1,std::memory_order_relaxed);return;}
        if(backend::audioReaderFailed(*auditionReader)){playing.store(false);return;}
        const auto readerRate = auditionReader->sampleRate;
        const auto firstSourcePosition = blockStart * readerRate;
        if (firstSourcePosition >= static_cast<double>(auditionReader->lengthInSamples))
        {
            playing.store(false);
            return;
        }
        // Raw source audition obeys the SAME transport endpoint as project
        // playback. This branch returns before the normal mix endpoint check.
        // Use the half-open output sample grid and leave the remaining block
        // zeroed (clearActiveBufferRegion above), never a timer-based overshoot.
        const auto physicalEnd = static_cast<double>(auditionReader->lengthInSamples) / readerRate;
        const auto requestedEnd = playUntilSeconds.load();
        const auto auditionEnd = requestedEnd > 0 ? std::min(physicalEnd, requestedEnd) : physicalEnd;
        const auto endSample = static_cast<juce::int64>(std::ceil(auditionEnd * sampleRate - 1.e-7));
        if (blockStartSample >= endSample) { timelineSample.store(endSample); playing.store(false); return; }
        const auto outputCount = static_cast<int>(std::min<juce::int64>(info.numSamples, endSample - blockStartSample));
        const auto lastSourcePosition = firstSourcePosition
            + static_cast<double>(std::max(0, outputCount - 1)) * readerRate / sampleRate;
        const auto sourceBase = static_cast<juce::int64>(std::floor(firstSourcePosition));
        const auto sourceCount = std::max(2, static_cast<int>(std::ceil(lastSourcePosition))
                                            - static_cast<int>(sourceBase) + 2);
        const auto sourceChannels = juce::jlimit(1, 2, static_cast<int>(auditionReader->numChannels));
        auditionScratch.setSize(sourceChannels, sourceCount, false, false, true);
        auditionScratch.clear();
        auditionReader->read(&auditionScratch, 0, sourceCount, sourceBase, true, sourceChannels > 1);
        for (int outputOffset = 0; outputOffset < outputCount; ++outputOffset)
        {
            const auto sourcePosition = firstSourcePosition
                + static_cast<double>(outputOffset) * readerRate / sampleRate - static_cast<double>(sourceBase);
            const auto leftIndex = juce::jlimit(0, sourceCount - 1, static_cast<int>(std::floor(sourcePosition)));
            const auto rightIndex = juce::jmin(sourceCount - 1, leftIndex + 1);
            const auto fraction = static_cast<float>(sourcePosition - std::floor(sourcePosition));
            const auto interpolate = [&, leftIndex, rightIndex, fraction](int channel)
            {
                const auto* samples = auditionScratch.getReadPointer(channel);
                return samples[leftIndex] + (samples[rightIndex] - samples[leftIndex]) * fraction;
            };
            const auto left = interpolate(0);
            const auto right = sourceChannels > 1 ? interpolate(1) : left;
            info.buffer->setSample(0, info.startSample + outputOffset, left);
            if (info.buffer->getNumChannels() > 1)
                info.buffer->setSample(1, info.startSample + outputOffset, right);
        }
        timelineSample.fetch_add(outputCount);
        outputAdvances.fetch_add(1,std::memory_order_relaxed);
        if (blockStartSample + outputCount >= endSample) playing.store(false);
        if (!offlineRendering.load(std::memory_order_relaxed)) sendChangeMessage();
        return;
    }

    // A not-yet-rendered voice must not let the accompaniment run ahead. Keep
    // the common transport stationary, without waiting on this audio thread.
    const bool offline = offlineRendering.load(std::memory_order_relaxed);
    const bool localMix = !offline && editingMixPlayback.load(std::memory_order_relaxed);
    const float localFader = localMix ? editingMixPosition.load(std::memory_order_relaxed) : 1.0f;
    // Use one coherent mix for readiness, overlaps and all voices. Never
    // spin or lock if publication overlaps the callback: retain the prior mix.
    if(!publishedMix.empty()){
        const auto seq=mixSequence.load();
        if(!(seq&1)){
            for(const auto& slot:publishedMix)slot->next={slot->volume.load(),slot->pan.load(),slot->audible.load()};
            if(seq==mixSequence.load())for(const auto& slot:publishedMix)slot->block=slot->next;
        }
    }
    if (!offline && pendingAudioInRange(blockStart, blockEnd, localMix, localFader,true)) {
        mediaWaits.fetch_add(1,std::memory_order_relaxed);return;
    }

    // HACHI_MIX_BLOCK_GAIN=0 restores evaluating the author fade, the source
    // edge, the virtual binding and the clip gain curve separately in both the
    // overlap pass and the mix loop. The default evaluates them once per output
    // sample, caches the value on the clip and leaves the mix loop a multiply.
    static const bool mixBlockGain = juce::SystemStats::getEnvironmentVariable(
        "HACHI_MIX_BLOCK_GAIN", {}).trim() != "0";
    // Reused, not reconstructed: building two maps and assigning a zeroed vector
    // per track here allocated on every audio block (operator new + string copies
    // ~100 times a second at 512/48k). Zeroing in place keeps the same values.
    auto& overlapEnvelopeSums = overlapEnvelopeSumScratch;
    auto& overlapCounts = overlapCountScratch;
    // HACHI_RT_SCRATCH_INDEXED=0 restores the previous per-clip std::string key
    // lookup (and its on-demand vector sizing) on this thread.
    static const bool rtScratchIndexed = juce::SystemStats::getEnvironmentVariable(
        "HACHI_RT_SCRATCH_INDEXED", {}).trim() != "0";
    const auto overlapSlotFor = [&](const LoadedClip& loaded) -> int
    {
        if (rtScratchIndexed) return loaded.overlapScratchIndex;
        if (loaded.trackId.empty()) return -1;
        const auto found = overlapScratchIndex.find(loaded.trackId);
        return found != overlapScratchIndex.end() ? found->second : -1;
    };
    const auto blockSamples = static_cast<std::size_t>(info.numSamples);
    for (auto& values : overlapEnvelopeSums)
        if (values.size() != blockSamples) values.assign(blockSamples, 0.0f);
        else std::fill(values.begin(), values.end(), 0.0f);
    for (auto& values : overlapCounts)
        if (values.size() != blockSamples) values.assign(blockSamples, 0);
        else std::fill(values.begin(), values.end(), static_cast<unsigned short>(0));
    // Both ends use the same half-open sample boundary. floor(start) and
    // ceil(end) otherwise count a shared seam twice, even at an exact sample
    // time when subtraction from blockStart introduces rounding error.
    const auto blockOffsetAt = [&](double seconds)
    {
        return static_cast<int>(juce::jlimit(0.0, static_cast<double>(info.numSamples),
            std::ceil(seconds * sampleRate - 1.0e-7) - static_cast<double>(blockStartSample)));
    };
    const auto edgeLocalTime = [&](const LoadedClip& loaded,double legacyLocal,int blockOffset)
    {
        if(loaded.sourceEdges.empty())return legacyLocal; // legacy arithmetic stays bit-identical
        auto origin=loaded.clip.startSeconds*sampleRate;
        const auto grid=std::round(origin);
        if(std::abs(origin-grid)<=1.e-7)origin=grid;
        // Use the same absolute sample grid as PCM reads. Adding two seconds
        // fractions can put the first child sample one ULP before its start,
        // miss its edge span and emit one full-volume sample at the seam.
        return (static_cast<double>(blockStartSample+blockOffset)-origin)/sampleRate;
    };
    for (const auto& loaded : loadedClips)
    {
        if (!exportTrackFilter.empty() && loaded->trackId != exportTrackFilter) continue;
        if (!loaded->smoothOverlaps || !loaded->audibleInBlock(offline, localMix)) continue;
        // Clear this block's cached span before any early exit, so the mix pass
        // can never read an envelope left over from an earlier block (a
        // diffSinger owner may mix from before its clip start, where this pass
        // has nothing to contribute).
        loaded->blockEnvelopeBegin = 0;
        loaded->blockEnvelopeEnd = 0;
        const auto& clip = loaded->clip;
        const auto clipEnd = clip.startSeconds + clip.durationSeconds + loaded->tailReadSeconds;
        const auto overlapStart = std::max(blockStart, clip.startSeconds);
        const auto overlapEnd = std::min(blockEnd, clipEnd);
        if (overlapEnd <= overlapStart) continue;
        const auto overlapSlot = overlapSlotFor(*loaded);
        if (overlapSlot < 0 || static_cast<std::size_t>(overlapSlot) >= overlapEnvelopeSums.size()) continue;
        auto& sums = overlapEnvelopeSums[static_cast<std::size_t>(overlapSlot)];
        auto& counts = overlapCounts[static_cast<std::size_t>(overlapSlot)];
        // A key first used on this block arrives empty; a size change means the
        // device buffer length changed. Both need fresh zeros, a reused vector is
        // already zeroed above.
        if (sums.size() != blockSamples) sums.assign(blockSamples, 0.0f);
        if (counts.size() != blockSamples) counts.assign(blockSamples, static_cast<unsigned short>(0));
        const auto begin = blockOffsetAt(overlapStart);
        const auto end = blockOffsetAt(overlapEnd);
        const auto cacheEnvelope = mixBlockGain
            && loaded->blockEnvelopeScratch.size() == blockSamples
            && loaded->blockRouteScratch.size() == blockSamples;
        for (auto output = begin; output < end; ++output)
        {
            const auto absoluteSeconds = blockStart + static_cast<double>(output) / sampleRate;
            const auto local = edgeLocalTime(*loaded,absoluteSeconds-clip.startSeconds,output);
            const auto virtualTime=static_cast<double>(blockStartSample+output)/sampleRate;
            const bool explicitRoute = sourceEdgeAt(*loaded,local)!=nullptr
                || virtualBindingAt(*loaded,local,virtualTime)!=nullptr;
            // An explicit source does not contribute to the overlap divisor,
            // but the block cache below still feeds its audible samples.
            const auto envelope = fadeEnvelope(*loaded,local,virtualTime);
            if (cacheEnvelope)
            {
                loaded->blockEnvelopeScratch[static_cast<std::size_t>(output)] = envelope;
                loaded->blockRouteScratch[static_cast<std::size_t>(output)] = explicitRoute ? 1 : 0;
            }
            if (explicitRoute) continue;
            sums[static_cast<std::size_t>(output)] += envelope;
            ++counts[static_cast<std::size_t>(output)];
        }
        if (cacheEnvelope) { loaded->blockEnvelopeBegin = begin; loaded->blockEnvelopeEnd = end; }
    }

    const auto smoothedGain = [&](const LoadedClip& loaded, double localSeconds,
                                  int blockOffset,
                                  const float* overlapSumsForClip,
                                  const unsigned short* overlapCountsForClip)
    {
        localSeconds=edgeLocalTime(loaded,localSeconds,blockOffset);
        const auto virtualTime=static_cast<double>(blockStartSample+blockOffset)/sampleRate;
        auto envelope = fadeEnvelope(loaded, localSeconds,virtualTime);
        // The caller resolved this clip's overlap vectors once. Doing the two
        // string-keyed map lookups here ran them twice per sample.
        if (loaded.smoothOverlaps && overlapSumsForClip != nullptr && overlapCountsForClip != nullptr
            && sourceEdgeAt(loaded,localSeconds)==nullptr
            && virtualBindingAt(loaded,localSeconds,virtualTime)==nullptr)
        {
            if (overlapCountsForClip[static_cast<std::size_t>(blockOffset)] > 1)
            {
                const auto total = overlapSumsForClip[static_cast<std::size_t>(blockOffset)];
                if (total > 1.0e-6f) envelope /= std::max(0.5f, total);
            }
        }
        return vocal::owner(loaded.clip,localSeconds,envelope);
    };

    const auto mixClip = [&](LoadedClip* loaded, float monitorGain)
    {
        if ((loaded->displaySliceOnly && !offline) || !loaded->audibleInBlock(offline, localMix)) return;
        const auto trackGain = monitorGain*(loaded->mix?loaded->mix->block.volume:loaded->trackGain);
        const auto trackPan=loaded->mix?loaded->mix->block.pan:loaded->trackPan;
        const auto& clip = loaded->clip;
        auto renderedState = loaded->rendered != nullptr
                && loaded->rendered->ready.load(std::memory_order_acquire)
            ? loaded->rendered : loaded->fallbackRendered;
        const auto clipEnd = clip.startSeconds + clip.durationSeconds + loaded->tailReadSeconds;
        const auto soundStart = loaded->diffSinger && renderedState != nullptr
            ? std::min(clip.startSeconds,clip.startSeconds+renderedState->timelineOffsetSeconds) : clip.startSeconds;
        const auto overlapStart = std::max(blockStart, soundStart);
        const auto overlapEnd = std::min(blockEnd, clipEnd);
        if (overlapEnd <= overlapStart) return;

        const auto outputBegin = blockOffsetAt(overlapStart);
        const auto outputEnd = blockOffsetAt(overlapEnd);
        const auto outputCount = outputEnd - outputBegin;
        if (outputCount <= 0) return;

        // Never publish a stale entry as current. The callback only borrows
        // immutable buffers; reclamation happens with the preparation snapshot.
        const auto* old=(!offline&&!localMix&&loaded->previewEpoch==previewEpoch.load(std::memory_order_relaxed))
            ?loaded->previousPreview.get():nullptr;
        const RenderedClip* playback=renderedState.get();
        if(old&&!playback&&loaded->rendered){
            if(!loaded->rendered->finished.load(std::memory_order_acquire)){
                playback=old;loaded->previewFade=0;
            }else if(loaded->rendered->ready.load(std::memory_order_acquire))playback=loaded->rendered.get();
        }
        const int fadeSamples=std::max(1,int(sampleRate*.006));
        const bool blending=old&&playback&&playback!=old&&loaded->previewFade>=0&&loaded->previewFade<fadeSamples
            &&old->sampleRate==playback->sampleRate&&old->timelineOffsetSeconds==playback->timelineOffsetSeconds
            &&old->buffer.getNumSamples()==playback->buffer.getNumSamples()&&old->buffer.getNumChannels()==playback->buffer.getNumChannels();

        // Resolve this clip's overlap-scratch vectors once per clip. Both loops
        // above already ran, so no insertion can happen while these pointers are
        // live (and unordered_map is node-based, so addresses survive rehash).
        const float* overlapSumsForClip = nullptr;
        const unsigned short* overlapCountsForClip = nullptr;
        if (loaded->smoothOverlaps)
        {
            // Resolved to an integer slot at publish time. Both loops above have
            // already run, so the slot vectors cannot be resized while these
            // pointers are live.
            const auto overlapSlot = overlapSlotFor(*loaded);
            const auto slotIndex = static_cast<std::size_t>(std::max(0, overlapSlot));
            if (overlapSlot >= 0 && slotIndex < overlapEnvelopeSums.size()
                && overlapEnvelopeSums[slotIndex].size() == blockSamples)
                overlapSumsForClip = overlapEnvelopeSums[slotIndex].data();
            if (overlapSlot >= 0 && slotIndex < overlapCounts.size()
                && overlapCounts[slotIndex].size() == blockSamples)
                overlapCountsForClip = overlapCounts[slotIndex].data();
        }

        // Pre-process this clip's gain for the whole block once. The overlap
        // pass above already evaluated the author fade at these exact integer
        // samples, so it is reused rather than recomputed; only offsets outside
        // the span it covered (a diffSinger owner whose render starts before its
        // clip) fall back to the same per-sample evaluation the mix loop used.
        // The expression, and the order of every multiply and divide, is the
        // one smoothedGain used, so the mixed samples stay bit-identical.
        const float* blockGainBuffer = nullptr;
        if (mixBlockGain)
        {
            if (loaded->blockGainScratch.size() != blockSamples)
                loaded->blockGainScratch.assign(blockSamples, 0.0f);
            const auto envelopeCached = loaded->blockEnvelopeScratch.size() == blockSamples
                && loaded->blockRouteScratch.size() == blockSamples;
            for (auto offset = outputBegin; offset < outputEnd; ++offset)
            {
                const auto absoluteSeconds = blockStart + static_cast<double>(offset) / sampleRate;
                auto localSeconds = edgeLocalTime(*loaded, absoluteSeconds - clip.startSeconds, offset);
                const auto virtualTime = static_cast<double>(blockStartSample + offset) / sampleRate;
                float envelope;
                bool explicitRoute;
                if (envelopeCached && offset >= loaded->blockEnvelopeBegin
                    && offset < loaded->blockEnvelopeEnd)
                {
                    envelope = loaded->blockEnvelopeScratch[static_cast<std::size_t>(offset)];
                    explicitRoute = loaded->blockRouteScratch[static_cast<std::size_t>(offset)] != 0;
                }
                else
                {
                    explicitRoute = sourceEdgeAt(*loaded, localSeconds) != nullptr
                        || virtualBindingAt(*loaded, localSeconds, virtualTime) != nullptr;
                    envelope = fadeEnvelope(*loaded, localSeconds, virtualTime);
                }
                if (loaded->smoothOverlaps && overlapSumsForClip != nullptr && overlapCountsForClip != nullptr
                    && !explicitRoute)
                {
                    if (overlapCountsForClip[static_cast<std::size_t>(offset)] > 1)
                    {
                        const auto total = overlapSumsForClip[static_cast<std::size_t>(offset)];
                        if (total > 1.0e-6f) envelope /= std::max(0.5f, total);
                    }
                }
                loaded->blockGainScratch[static_cast<std::size_t>(offset)] =
                    vocal::owner(loaded->clip,localSeconds,envelope);
            }
            blockGainBuffer = loaded->blockGainScratch.data();
        }

        if (playback && playback->ready.load(std::memory_order_acquire) && playback->buffer.getNumSamples() > 0)
        {
            const auto& rendered = playback->buffer;
            const auto renderedRate = playback->sampleRate;
            const auto renderedChannels = juce::jlimit(1, 2, rendered.getNumChannels());
            const auto sourceOrigin = (clip.startSeconds + playback->timelineOffsetSeconds) * sampleRate;
            const auto sourceIsOnGrid = std::abs(renderedRate - sampleRate) <= 1.0e-9
                && std::isfinite(sourceOrigin) && std::abs(sourceOrigin - std::round(sourceOrigin)) <= 1.0e-7;
            // Same-rate clips placed on the sample grid must read exact PCM.
            // Subtracting large seconds first otherwise creates tiny fractional
            // interpolation at exact zeros in repeated placements.
            const auto firstPosition = sourceIsOnGrid
                ? static_cast<double>(blockStartSample + outputBegin) - std::round(sourceOrigin)
                : (blockStart + static_cast<double>(outputBegin) / sampleRate
                    - clip.startSeconds - playback->timelineOffsetSeconds) * renderedRate;
            const auto [leftPan, rightPan] = panGains(trackPan, renderedChannels == 1);
            for (int outputOffset = 0; outputOffset < outputCount; ++outputOffset)
            {
                auto position = firstPosition + (sourceIsOnGrid
                    ? static_cast<double>(outputOffset)
                    : static_cast<double>(outputOffset) * renderedRate / sampleRate);
                double fixedRead=0.;float fixedMix=0.f,trialGain=1.f;
                if(!loaded->phaseTrialWindows.empty()&&renderedState==loaded->rendered)
                {
                    const auto time=double(blockStartSample+outputBegin+outputOffset)/sampleRate;
                    for(const auto& window:loaded->phaseTrialWindows)
                    {
                        const auto& trial=window.offsets48k;
                        const auto at=(time-window.start)*48000.;
                        if(at<0.||at>=double(trial.size()-1))continue;
                        const auto i=std::size_t(at);
                         const auto value=trial[i]+(trial[i+1]-trial[i])*(at-double(i));
                         if(!window.recovery48k.empty())
                         {
                             const auto& g=window.recovery48k;
                             trialGain+=float(g[i]+(g[i+1]-g[i])*(at-double(i)));
                         }
                         if(window.fixedOffset48k!=0.f)
                         {
                             fixedMix=float(value);fixedRead=position+window.fixedOffset48k*renderedRate/48000.;
                         }
                         else position+=value*renderedRate/48000.;
                        break;
                    }
                }
                if (position < 0.0 || position >= static_cast<double>(rendered.getNumSamples()))
                    continue;
                const auto leftIndex = juce::jlimit(0, rendered.getNumSamples() - 1,
                                                     static_cast<int>(std::floor(position)));
                const auto rightIndex = std::min(rendered.getNumSamples() - 1, leftIndex + 1);
                const auto fraction = static_cast<float>(position - std::floor(position));
                const auto interpolate = [&](int channel)
                {
                    const auto* samples = rendered.getReadPointer(channel);
                    const auto original=fraction==0.f?samples[leftIndex]:samples[leftIndex]+(samples[rightIndex]-samples[leftIndex])*fraction;
                    if(blending&&loaded->previewFade+outputOffset<fadeSamples){
                        const auto* prior=old->buffer.getReadPointer(channel);
                        const auto before=prior[leftIndex]+(prior[rightIndex]-prior[leftIndex])*fraction;
                        const float u=float(loaded->previewFade+outputOffset)/fadeSamples;
                        return before+(original-before)*(u*u*(3.f-2.f*u));
                    }
                    if(fixedMix<=0.f||fixedRead<0.||fixedRead>=rendered.getNumSamples()-1)return original;
                    const auto i=int(fixedRead);
                    const auto shifted=samples[i]+(samples[i+1]-samples[i])*float(fixedRead-i);
                    return original+fixedMix*(shifted-original);
                };
                const auto sourceLeft = interpolate(0)*trialGain;
                const auto sourceRight = renderedChannels > 1 ? interpolate(1)*trialGain : sourceLeft;
                const auto absoluteSeconds = blockStart
                    + static_cast<double>(outputBegin + outputOffset) / sampleRate;
                const auto gain = (blockGainBuffer != nullptr
                    ? blockGainBuffer[static_cast<std::size_t>(outputBegin + outputOffset)]
                    : smoothedGain(*loaded,
                        absoluteSeconds - clip.startSeconds, outputBegin + outputOffset,
                        overlapSumsForClip, overlapCountsForClip))
                    * trackGain;
                const auto destination = info.startSample + outputBegin + outputOffset;
                const auto renderedLeft = sourceLeft * gain * leftPan;
                const auto renderedRight = sourceRight * gain * rightPan;
                info.buffer->addSample(0, destination, renderedLeft);
                if (info.buffer->getNumChannels() > 1)
                    info.buffer->addSample(1, destination, renderedRight);
                if (loaded->meter != nullptr)
                {
                    const auto peak = std::max(std::abs(renderedLeft), std::abs(renderedRight));
                    loaded->meter->store(std::max(loaded->meter->load(std::memory_order_relaxed), peak),
                                         std::memory_order_relaxed);
                }
            }
            if(blending)loaded->previewFade=std::min(fadeSamples,loaded->previewFade+outputCount);
            return;
        }
        if(old)return;

        // MIDI-backed UTAU clips have no AudioFormatReader.  Until their
        // asynchronous phrase render is ready they are intentionally silent.
        if (loaded->reader == nullptr || loaded->suppressDryFallback) return;
        if(!offline&&backend::audioReaderPending(*loaded->reader))return;

        const auto readerRate = loaded->reader->sampleRate;
        const auto sourceDuration = clip.sourceDurationSeconds > 1.0e-9
            ? clip.sourceDurationSeconds : clip.durationSeconds;
        const auto playbackRate = loaded->accompaniment ? 1.0
            : sourceDuration / std::max(0.001, clip.durationSeconds);
        const auto firstSourcePosition = clip.sourceOffsetSeconds * readerRate
            + (blockStart + static_cast<double>(outputBegin) / sampleRate - clip.startSeconds)
                * playbackRate * readerRate;
        const auto lastSourcePosition = firstSourcePosition
            + static_cast<double>(outputCount - 1) * playbackRate * readerRate / sampleRate;
        const auto sourceBase = static_cast<juce::int64>(std::floor(firstSourcePosition));
        const auto sourceCount = static_cast<int>(std::ceil(lastSourcePosition))
            - static_cast<int>(sourceBase) + 2;
        if (sourceBase < 0 || sourceCount <= 1) return;

        const auto sourceChannels = juce::jlimit(1, 2, static_cast<int>(loaded->reader->numChannels));
        loaded->scratch.setSize(sourceChannels, sourceCount, false, false, true);
        loaded->scratch.clear();
        loaded->reader->read(&loaded->scratch, 0, sourceCount, sourceBase, true, sourceChannels > 1);

        const auto [leftPan, rightPan] = panGains(trackPan, sourceChannels == 1);
        for (int outputOffset = 0; outputOffset < outputCount; ++outputOffset)
        {
            const auto sourcePosition = firstSourcePosition
                + static_cast<double>(outputOffset) * playbackRate * readerRate / sampleRate
                - static_cast<double>(sourceBase);
            const auto leftIndex = juce::jlimit(0, sourceCount - 1, static_cast<int>(std::floor(sourcePosition)));
            const auto rightIndex = juce::jmin(sourceCount - 1, leftIndex + 1);
            const auto fraction = static_cast<float>(sourcePosition - std::floor(sourcePosition));
            const auto interpolate = [&, leftIndex, rightIndex, fraction](int channel)
            {
                const auto* samples = loaded->scratch.getReadPointer(channel);
                return samples[leftIndex] + (samples[rightIndex] - samples[leftIndex]) * fraction;
            };
            const auto sourceLeft = interpolate(0);
            const auto sourceRight = sourceChannels > 1 ? interpolate(1) : sourceLeft;
            const auto absoluteSeconds = blockStart + static_cast<double>(outputBegin + outputOffset) / sampleRate;
            const auto gain = smoothedGain(*loaded,
                absoluteSeconds - clip.startSeconds, outputBegin + outputOffset,
                overlapSumsForClip, overlapCountsForClip)
                * trackGain;
            const auto destination = info.startSample + outputBegin + outputOffset;
            const auto renderedLeft = sourceLeft * gain * leftPan;
            const auto renderedRight = sourceRight * gain * rightPan;
            info.buffer->addSample(0, destination, renderedLeft);
            if (info.buffer->getNumChannels() > 1)
                info.buffer->addSample(1, destination, renderedRight);
            if (loaded->meter != nullptr)
            {
                const auto peak = std::max(std::abs(renderedLeft), std::abs(renderedRight));
                loaded->meter->store(std::max(loaded->meter->load(std::memory_order_relaxed), peak),
                                     std::memory_order_relaxed);
            }
        }
    };
    for (const auto& loaded : loadedClips)
    {
        // Export and the ordinary transport see only the canonical mix.
        if (!exportTrackFilter.empty() && loaded->trackId != exportTrackFilter) continue;
        const auto gain = localMix ? editingMixGain(*loaded, localFader) : 1.0f;
        if (gain > 0.0f) mixClip(loaded.get(), gain);
    }
    if (localMix)
    {
        const auto referenceGain = std::min(2.0f * localFader, 1.0f);
        if (referenceGain > 0.0f)
            for (auto& clip : editingMixExtraClips) mixClip(&clip, referenceGain);
    }

    // A Melodyne project may contain several overlapping elements whose
    // individual gains are valid but whose sum exceeds full scale.  Apply one
    // linked sample envelope (fast attack, slow release) after mixing so block
    // boundaries cannot become gain steps or digital crack/burst artefacts.
    auto& limiter = localMix ? editingMixLimiterGain : masterLimiterGain;
    auto limiterGain = limiter.load(std::memory_order_relaxed);
    const auto attackMemory = std::exp(-1.0f / static_cast<float>(
        std::max(1.0, sampleRate) * 0.0005));
    const auto releaseMemory = std::exp(-1.0f / static_cast<float>(
        std::max(1.0, sampleRate) * 0.18));
    for (int index = 0; index < info.numSamples; ++index)
    {
        auto linkedPeak = 0.0f;
        for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel)
            linkedPeak = std::max(linkedPeak, std::abs(info.buffer->getSample(
                channel, info.startSample + index)));
        const auto target = linkedPeak > 0.98f ? 0.98f / linkedPeak : 1.0f;
        const auto memory = target < limiterGain ? attackMemory : releaseMemory;
        limiterGain = target + (limiterGain - target) * memory;
        for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel)
        {
            auto value = info.buffer->getSample(channel, info.startSample + index) * limiterGain;
            const auto magnitude = std::abs(value);
            if (magnitude > 0.98f)
                value = std::copysign(0.98f + 0.02f
                    * std::tanh((magnitude - 0.98f) / 0.02f), value);
            info.buffer->setSample(channel, info.startSample + index, value);
        }
    }
    limiter.store(limiterGain, std::memory_order_relaxed);

    const auto nextSample = timelineSample.fetch_add(info.numSamples) + info.numSamples;
    if(!offline)outputAdvances.fetch_add(1,std::memory_order_relaxed);
    const auto reached = static_cast<double>(nextSample) / sampleRate;
    const auto until = playUntilSeconds.load();
    if (reached >= projectDurationSeconds.load() || (until > 0.0 && reached >= until))
    {
        playing.store(false);
        if (localMix) editingMixPlayback.store(false, std::memory_order_relaxed);
    }
    // Keep the finished live block (post-limiter, so a repeat is level-correct)
    // for the lock-writer stall path above. Allocation only happens when the
    // device buffer length or channel count changes.
    // Never seed the global stall-replay buffer with a local mix, and do not
    // grow or copy that buffer for the extra monitor path.
    if (localMix) lastLiveBlockWasEditingMix = true;
    else if (!offlineRendering.load(std::memory_order_relaxed) && !auditionMode.load())
    {
        const auto channels = juce::jlimit(1, 2, info.buffer->getNumChannels());
        if (lastLiveBlock.getNumSamples() != info.numSamples
            || lastLiveBlock.getNumChannels() != channels)
            lastLiveBlock.setSize(channels, info.numSamples, false, false, true);
        for (int channel = 0; channel < channels; ++channel)
            lastLiveBlock.copyFrom(channel, 0, *info.buffer, channel, info.startSample,
                                   info.numSamples);
        lastLiveBlockStart = blockStartSample;
        lastLiveBlockWasEditingMix = localMix;
    }
    if (!offlineRendering.load(std::memory_order_relaxed)) sendChangeMessage();
}

float AudioEngine::editingMixGain(const LoadedClip& clip,float position01) const noexcept
{
    if (clip.trackId == preparedEditingTrack) return 1.0f;
    if (clip.trackId == preparedEditingReference) return std::min(position01 * 2.0f, 1.0f);
    return std::max(0.0f, position01 * 2.0f - 1.0f);
}

void AudioEngine::play()
{
    (void) startPlayback(false);
}

bool AudioEngine::playEditingMix()
{
    return startPlayback(true);
}

bool AudioEngine::startPlayback(bool localMix)
{
    {
        const juce::ScopedReadLock guard(renderLock);
        if (localMix && (offlineRendering.load() || auditionMode.load() || preparationPending()
            || renderComponent != WavExportComponent::full || preparedEditingTrack.empty()
            || preparedEditingTrack != editingMixTrackId.toStdString())) return false;
        auto duration = projectDurationSeconds.load();
        if (auditionMode.load() && auditionReader != nullptr)
            duration = static_cast<double>(auditionReader->lengthInSamples) / auditionReader->sampleRate;
        if (duration > 0.0 && position() >= duration)
            setPosition(0.0);
        if(!auditionMode.load()&&nativeScorePrerollStartSeconds.load()<0&&std::abs(position())<.5/outputSampleRate.load())
            setPosition(nativeScorePrerollStartSeconds.load());
        if (localMix && !editingMixPlayback.load(std::memory_order_relaxed))
            editingMixLimiterGain.store(1.0f, std::memory_order_relaxed);
        editingMixPlayback.store(localMix, std::memory_order_relaxed);
        if(!playing.load()){++previewEpoch;++playGeneration;}
        playing.store(true);
    }
    sendChangeMessage();
    return true;
}

void AudioEngine::setPlayUntil(double seconds)
{
    playUntilSeconds.store(std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0);
}

void AudioEngine::stop()
{
    ++previewEpoch;
    playing.store(false);
    editingMixPlayback.store(false, std::memory_order_relaxed);
    editingMixLimiterGain.store(1.0f, std::memory_order_relaxed);
    masterLimiterGain.store(1.0f, std::memory_order_relaxed);
    {
        const juce::ScopedReadLock guard(renderLock);
        for (const auto& [_, meter] : trackMeters)
            meter->store(0.0f, std::memory_order_relaxed);
    }
    sendChangeMessage();
}

void AudioEngine::setPosition(double seconds)
{
    ++previewEpoch;
    const auto minimum=auditionMode.load()?0.0:nativeScorePrerollStartSeconds.load();
    timelineSample.store(static_cast<juce::int64>(std::max(minimum,std::isfinite(seconds)?seconds:0.0) * outputSampleRate.load()));
    if (!auditionMode.load()) renderService.setPlaybackPosition(position());
    sendChangeMessage();
}

double AudioEngine::position() const
{
    return static_cast<double>(timelineSample.load()) / outputSampleRate.load();
}

float AudioEngine::trackPeak(const juce::String& trackId) const
{
    const juce::ScopedReadLock guard(renderLock);
    if (const auto found = trackMeters.find(trackId.toStdString()); found != trackMeters.end())
        return found->second->load(std::memory_order_relaxed);
    return 0.0f;
}

bool AudioEngine::pendingAudioInRange(double start, double end, bool localMix, float mixPosition,bool useBlockMix) const
{
    const auto until = playUntilSeconds.load(std::memory_order_relaxed);
    if (until > start) end = std::min(end, until);
    for (const auto& loaded : loadedClips)
    {
        if (!localMix && loaded->hiddenByMaterialAudition) continue;
        if (loaded->mix&&!(useBlockMix?loaded->mix->block.audible:loaded->audible()))continue;
        if (localMix && editingMixGain(*loaded, mixPosition) <= 0.0f) continue;
        const auto& state = loaded->rendered;
        if(loaded->displaySliceOnly)continue;
        if(!loaded->clip.muted&&!loaded->suppressDryFallback&&loaded->reader
            &&(!state||!state->ready.load(std::memory_order_acquire))
            &&loaded->clip.startSeconds<end&&loaded->clip.startSeconds+loaded->clip.durationSeconds>start
            &&backend::audioReaderPending(*loaded->reader))return true;
        if(!localMix&&playing.load(std::memory_order_relaxed)&&!offlineRendering.load(std::memory_order_relaxed)
            &&loaded->previousPreview&&loaded->previewEpoch==previewEpoch.load(std::memory_order_relaxed))continue;
        if (loaded->clip.muted || state == nullptr
            || state->ready.load(std::memory_order_acquire)
            || state->finished.load(std::memory_order_acquire)) continue;
        const auto from = loaded->clip.startSeconds + state->timelineOffsetSeconds;
        const auto to = loaded->clip.startSeconds + loaded->clip.durationSeconds;
        if (from < end && to > start) return true;
    }
    return false;
}

bool AudioEngine::playbackNeedsRender(double lookAheadSeconds) const
{
    if (preparationPending() && !auditionMode.load(std::memory_order_acquire)) return true;
    const juce::ScopedReadLock guard(renderLock);
    if (auditionMode.load()) return false;
    return pendingAudioInRange(position(), position() + std::max(0.001, lookAheadSeconds));
}

std::optional<double> AudioEngine::renderProgress() const
{
    if (preparationPending()) return 0.0;
    const juce::ScopedReadLock guard(renderLock);
    int total = 0;
    auto completed = 0.0;
    auto anyUnfinished = false;
    for(const auto& loaded:loadedClips)if(loaded->reader&&!loaded->suppressDryFallback&&!loaded->rendered
        &&backend::audioReaderPending(*loaded->reader))return 0.;
    for (const auto& loaded : loadedClips)
        if (loaded->rendered != nullptr)
        {
            ++total;
            const auto done = loaded->rendered->finished.load(std::memory_order_acquire);
            if (!done) anyUnfinished = true;
            completed += done ? 1.0 : static_cast<double>(loaded->rendered->progress.load(
                std::memory_order_acquire));
        }
    // Reporting no progress means finished, so a clip whose progress reached
    // 1.0 before its result was published must not count: callers that wait
    // for this and then export were told to go ahead too early and failed
    // with "pre-render is still running".
    if (total == 0 || (!anyUnfinished && completed >= static_cast<double>(total)))
        return std::nullopt;
    return juce::jlimit(0.0, 0.999, completed / static_cast<double>(total));
}

bool AudioEngine::hasPlayableRenderedAudio() const
{
    const juce::ScopedReadLock guard(renderLock);
    for (const auto& loaded : loadedClips)
        for (const auto& rendered : { loaded->rendered, loaded->fallbackRendered })
            if (rendered != nullptr
                && rendered->ready.load(std::memory_order_acquire)
                && rendered->buffer.getNumSamples() > 0)
                return true;
    return false;
}

bool AudioEngine::hasCurrentRenderedAudio() const
{
    const juce::ScopedReadLock guard(renderLock);
    for (const auto& loaded : loadedClips)
        if (loaded->rendered != nullptr
            && loaded->rendered->ready.load(std::memory_order_acquire)
            && loaded->rendered->buffer.getNumSamples() > 0
            && loaded->rendered->lastAudibleSample >= loaded->rendered->firstAudibleSample)
            return true;
    return false;
}

bool AudioEngine::rewindToFirstPlayableRenderedAudio(double leadInSeconds)
{
    std::optional<double> firstAudibleSeconds;
    {
        const juce::ScopedReadLock guard(renderLock);
        for (const auto& loaded : loadedClips)
        {
            const auto rendered = loaded->rendered != nullptr
                    && loaded->rendered->ready.load(std::memory_order_acquire)
                ? loaded->rendered : loaded->fallbackRendered;
            if (rendered == nullptr
                || !rendered->ready.load(std::memory_order_acquire)
                || rendered->sampleRate <= 0.0
                || rendered->lastAudibleSample < rendered->firstAudibleSample)
                continue;
            const auto absolute = loaded->clip.startSeconds
                + rendered->timelineOffsetSeconds
                + static_cast<double>(rendered->firstAudibleSample) / rendered->sampleRate;
            firstAudibleSeconds = firstAudibleSeconds
                ? std::min(*firstAudibleSeconds, absolute) : absolute;
        }
    }
    if (!firstAudibleSeconds) return false;
    setPosition(std::max(0.0, *firstAudibleSeconds - std::max(0.0, leadInSeconds)));
    return true;
}

juce::String AudioEngine::activeRenderBackends() const
{
    const juce::ScopedReadLock guard(renderLock);
    juce::StringArray names;
    for (const auto& loaded : loadedClips)
        if (loaded->rendered != nullptr
            && loaded->rendered->ready.load(std::memory_order_acquire)
            && loaded->rendered->backend.isNotEmpty())
            names.addIfNotAlreadyThere(loaded->rendered->backend);
    names.sort(true);
    return names.joinIntoString(" + ");
}

juce::String AudioEngine::activeRenderWarnings() const
{
    const juce::ScopedReadLock guard(renderLock);
    juce::StringArray warnings;
    if(nativeSourceEdgeError.isNotEmpty())warnings.add(nativeSourceEdgeError);
    for(const auto& loaded:loadedClips)if(loaded->reader&&backend::audioReaderFailed(*loaded->reader))
        warnings.addIfNotAlreadyThere("Cannot decode source: "+loaded->clip.sourceFile.getFileName());
    for (const auto& loaded : loadedClips)
        if (loaded->rendered != nullptr
            && loaded->rendered->finished.load(std::memory_order_acquire)
            && loaded->rendered->warning.isNotEmpty())
            warnings.addIfNotAlreadyThere(loaded->rendered->warning);
    return warnings.joinIntoString("; ");
}

juce::StringArray AudioEngine::renderCapabilityWarnings(const ProjectData& project, UtauOutputEngine defaultEngine)
{
    // Native NSF voicebank synthesis shares OTO timing, velocity and STP.
    // HiFisampler implements its own FLAG catalogue; WCSNDM-only names warn.
    // Audio-source backends keep their common pitch/amplitude parameters.
    juce::StringArray warnings;
    for (const auto& track : project.tracks)
    {
        const auto nativeOto = trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track)
            && effectiveUtauOutputEngine(track, defaultEngine) == UtauOutputEngine::pcNsfHifigan;
        if (track.accompaniment || (track.pitchAlgorithm == PitchAlgorithm::utau && !nativeOto)) continue;
        auto usesFlags = track.utauGlobalFlags.trim().isNotEmpty();
        auto usesFlagCurve = false;
        auto usesConsonantVelocity = false;
        auto usesTimingOverride = false;
        auto usesStp = false;
        auto usesRegionFlags = false;
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
            {
                usesFlags = usesFlags || note.utauFlags.trim().isNotEmpty();
                usesFlagCurve = usesFlagCurve || note.utauFlagCurveEnabled;
                usesConsonantVelocity = usesConsonantVelocity
                    || (note.utauConsonantVelocity != inheritedUtauConsonantVelocity
                        && note.utauConsonantVelocity != 100);
                // Material P/overlap snapshots are also the canonical native
                // source geometry, not an unsupported UTAU-only override. Only
                // suppress a warning when the stored source markers AGREE;
                // independently edited protocol values still need a warning.
                // GUI198: in-memory Melodyne conversions carry the same native
                // source snapshot without a published material binding; other
                // unbound protocol overrides are still reported.
                const auto boundTiming = ((note.materialAudioId.isNotEmpty() && note.materialRegionId.isNotEmpty())
                        || note.nativeProvenance == "melodyne")
                    && note.nativeSourceStartSeconds >= 0 && note.nativeSourceEndSeconds > note.nativeSourceStartSeconds
                    && !note.nativeSegments.empty();
                const auto sourceOrigin = note.materialSourceStartSeconds >= 0
                    ? note.materialSourceStartSeconds : note.nativeSourceStartSeconds;
                const auto sourceLength = std::max(0.0, note.nativeSourceEndSeconds - note.nativeSourceStartSeconds);
                const auto projectedP = juce::jlimit(0.0, sourceLength,
                    sourceOrigin + note.utauPreutteranceSeconds - note.nativeSourceStartSeconds);
                const auto pIsSnapshot = boundTiming && std::all_of(note.nativeSegments.begin(),note.nativeSegments.end(),
                    [&](const auto& segment){return std::abs(segment.alignmentSeconds-projectedP)<=1.0e-6;});
                const auto overlapIsSnapshot = boundTiming && std::all_of(note.nativeSegments.begin(),note.nativeSegments.end(),
                    [&](const auto& segment){return std::abs(segment.overlapSeconds-note.utauOverlapSeconds)<=1.0e-6;});
                usesTimingOverride = usesTimingOverride
                    || (note.utauPreutteranceOverrideEnabled && std::abs(note.utauPreutteranceSeconds) > 1.0e-6 && !pIsSnapshot)
                    || (note.utauOverlapOverrideEnabled && std::abs(note.utauOverlapSeconds) > 1.0e-6 && !overlapIsSnapshot);
                usesStp = usesStp || std::abs(note.utauStpSeconds) > 1.0e-6;
                usesRegionFlags = usesRegionFlags || note.utauFlagSplit
                    || note.utauRegionFlags1.isNotEmpty()
                    || note.utauRegionFlags2.isNotEmpty()
                    || note.utauRegionFlags3.isNotEmpty()
                    || note.utauRegionFlags4.isNotEmpty();
            }
        const auto note = [&](const juce::String& feature)
        {
            warnings.addIfNotAlreadyThere("[" + track.name + "] " + feature);
        };
        if (nativeOto) {
            juce::StringArray ignored;
            const auto inspect = [&](const juce::String& text) {
                ignored.addArray(backend::HifisamplerFlags::parse(text).unsupported);
            };
            inspect(track.utauGlobalFlags);
            for (const auto& clip : track.clips) for (const auto& n : clip.notes) {
                inspect(n.utauFlags);
                if (n.utauFlagSplit) for (const auto* value : { &n.utauRegionFlags1, &n.utauRegionFlags2, &n.utauRegionFlags3, &n.utauRegionFlags4 }) inspect(*value);
                if (n.utauFlagCurveEnabled) for (const auto& c : n.utauFlagCurves) {
                    if(c.flag.startsWith("WCS:"))continue;
                    const auto name = c.flag.startsWith("HIFI:") ? c.flag.substring(5) : c.flag;
                    if (!backend::hifiDefinition(name)) ignored.addIfNotAlreadyThere(c.flag);
                }
            }
            ignored.removeDuplicates(false);
            if (!ignored.isEmpty()) note(I18n::uiText("engine.hifiUnsupportedFlags") + ignored.joinIntoString(", "));
        }
        else if (usesFlags || usesFlagCurve)
            note(I18n::uiText("engine.flagsUtauOnly"));

        if (usesConsonantVelocity && !nativeOto)
            note(I18n::uiText("engine.velocityUtauOnly"));
        if (usesTimingOverride && !nativeOto)
            note(I18n::uiText("engine.timingOverrideUtauOnly"));
        if (usesStp && !nativeOto)
            note(I18n::uiText("engine.stpUtauOnly"));
        if (usesRegionFlags && !nativeOto)
            note(I18n::uiText("engine.regionFlagsUtauOnly"));
    }
    return warnings;
}

juce::String AudioEngine::componentExportIssue(const ProjectData& project,
    const juce::File& engine, const juce::String& trackId,
    const std::vector<juce::String>& noteIds, juce::Range<double> range,
    const juce::String& auditionTrack, UtauOutputEngine defaultEngine)
{
    const auto anySolo = std::any_of(project.tracks.begin(), project.tracks.end(),
        [](const auto& track) { return !track.scoreReferenceOnly&&track.solo; });
    bool hasSound = false;
    for (const auto& track : project.tracks)
    {
        if (trackId.isNotEmpty() && track.id != trackId) continue;
        if (!trackIsAudible(track.muted, track.solo, anySolo, track.referenceOnly, track.id == auditionTrack)) continue;
        if (track.scoreReferenceOnly) continue; // reference lane is visual only
        for (const auto& clip : track.clips)
        {
            if (clip.muted || (range.getLength() > 0 &&
                (clip.startSeconds >= range.getEnd() || clip.startSeconds + clip.durationSeconds <= range.getStart()))) continue;
            if (track.accompaniment && clip.sourceFile.existsAsFile())
                return track.name + ": 伴奏轨道直接播放原音，不提供气声 / 非气声合成分量。";
            if (track.pitchAlgorithm == PitchAlgorithm::utau)
            {
                for (const auto& note : clip.notes)
                {
                    if (!noteIds.empty() && std::find(noteIds.begin(), noteIds.end(), note.id) == noteIds.end()) continue;
                    if (backend::isRestLyric(note.label)||(!trackIsDiffSinger(track)&&note.label.trim().isEmpty())) continue;
                    hasSound = true;
                    if (!track.compose || backend::DiffSingerRenderer::isVoicebank(track.voicebankDirectory) || note.label.trim().isEmpty()
                        || effectiveUtauOutputEngine(track, defaultEngine) == UtauOutputEngine::pcNsfHifigan
                        || !backend::UtauRenderer::supportsComponentExport(effectiveUtauResampler(track, engine), note.utauFlags + track.utauGlobalFlags))
                        return track.name + ": UTAU 分量导出需要 WCSNDM 的纯 K2 内核（无 u / Mm 混合）；DS 暂不支持。";
                }
            }
            else
            {
                if(isWcsPitch(track.pitchAlgorithm))for(const auto& n:clip.notes)
                    if(n.wcsKernel&&!n.nativeUnpitched&&!backend::wcsHasComponents(wcsBackend(*n.wcsKernel)))
                        return track.name+": "+pitchAlgorithmName(*n.wcsKernel)+" 不支持分量导出。";
                if (!clip.sourceFile.existsAsFile()) continue;
                hasSound = true;
                if (!track.compose || clip.notes.empty() ||
                    (track.pitchAlgorithm!=PitchAlgorithm::world&&track.pitchAlgorithm!=PitchAlgorithm::psola&&(!isWcsPitch(track.pitchAlgorithm)||!backend::wcsHasComponents(wcsBackend(track.pitchAlgorithm)))))
                    return track.name + ": 当前调音方式不提供气声 / 非气声分量（支持 WCSNDM K1、K2、PK、V1、V2、WORLD、PSOLA）。";
            }
        }
    }
    return hasSound ? juce::String{} : juce::String("当前导出范围没有可分离的人声。");
}

bool AudioEngine::exportQueuesForPreparation()
{
    // Default: queue the export behind the preparation already in flight.
    // HACHI_EXPORT_PREP_QUEUE=0 restores the historic immediate refusal, which
    // is what the refusal-window diagnostics assert and what must stay runnable.
    static const bool enabled = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable("HACHI_EXPORT_PREP_QUEUE", {});
        return !(value == "0" || value.equalsIgnoreCase("false") || value == "off");
    }();
    return enabled;
}

static double exportPreparationWaitLimitSeconds()
{
    static const double limit = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable(
            "HACHI_EXPORT_PREP_QUEUE_TIMEOUT_S", {});
        const auto seconds = value.getDoubleValue();
        return seconds > 0.0 ? seconds : 600.0;
    }();
    return limit;
}

bool AudioEngine::exportWav(const juce::File& file, juce::String& error,
                            const juce::String& trackId,
                            double fromSeconds, double toSeconds, WavExportOptions options,
                            ExportWait wait)
{
    error.clear();
    // Pin one prepared snapshot throughout the offline pass.
    //
    // The invariant this file has always kept -- never wait for the preparation
    // LOCK, never mix two project generations -- is unchanged. What changed is
    // what a caller does when preparation is in flight: it now waits for the
    // COMPLETION SIGNAL of the generation it asked for (a condition variable on
    // completedPreparation, preparationMutex NOT held across the wait), and only
    // then takes the lane and exports. Taking the lane can only succeed when no
    // preparation pass is running, and it is only taken when a finished snapshot
    // for that generation exists, so a half-prepared project is never read.
    if (!exportQueuesForPreparation())
    {
        // Legacy path, exactly as before: try the lane, refuse if preparation
        // is running. HACHI_EXPORT_PREP_QUEUE=0 keeps this reachable.
        std::unique_lock<std::mutex> lane(preparationMutex, std::try_to_lock);
        if (!lane.owns_lock() || preparationPending())
        {
            error = "Project audio preparation is still running";
            return false;
        }
        return exportWavPinned(lane, file, error, trackId, fromSeconds, toSeconds, options, &wait);
    }
    // Wait for the generation this export was built from -- the one the caller
    // handed over, or the one current at entry. Waiting for "nothing pending"
    // would spin against every later edit; waiting for an exact generation (or
    // any newer completed one) is the event the caller needs. A newer
    // generation publishing satisfies it too: that snapshot is complete and
    // newer, never a mixture.
    const auto target = wait.generation != 0
        ? wait.generation : requestedPreparation.load(std::memory_order_acquire);
    const auto waitStartMs = juce::Time::getMillisecondCounterHiRes();
    const auto deadlineMs = waitStartMs + exportPreparationWaitLimitSeconds() * 1000.0;
    for (;;)
    {
        if (wait.cancelled != nullptr && wait.cancelled())
        {
            error = "Export cancelled while waiting for the project audio";
            return false;
        }
        std::unique_lock<std::mutex> lane(preparationMutex, std::try_to_lock);
        if (lane.owns_lock())
        {
            if (completedPreparation.load(std::memory_order_acquire) >= target)
                return exportWavPinned(lane, file, error, trackId, fromSeconds, toSeconds, options, &wait);
            // The lane was free because the previous pass had just released it
            // before publishing its generation; wait for that publication.
            lane.unlock();
        }
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (now > deadlineMs)
        {
            error = "Project audio preparation did not finish within "
                + juce::String(exportPreparationWaitLimitSeconds(), 1) + " s";
            return false;
        }
        if (wait.waited != nullptr) wait.waited((now - waitStartMs) / 1000.0);
        std::unique_lock<std::mutex> completion(preparationCompletionMutex);
        preparationCompletion.wait_for(completion, std::chrono::milliseconds(20));
    }
}

bool AudioEngine::exportWavPinned(std::unique_lock<std::mutex>& lane, const juce::File& file,
                                  juce::String& error, const juce::String& trackId,
                                  double fromSeconds, double toSeconds, WavExportOptions options,
                                  const ExportWait* wait)
{
    juce::ignoreUnused(lane); // held for the whole pass; never released early
    // A caller that allowed cancellation during the write (the window's writer
    // does; headless callers do not) must not even create the temporary file
    // once it has already asked to stop.
    const auto stopRequested = [wait]
    {
        return wait != nullptr && wait->cancelDuringWrite && wait->cancelled != nullptr
            && wait->cancelled();
    };
    if (stopRequested())
    {
        error = "Export cancelled";
        return false;
    }
    if (!options.isValid())
    {
        error = "Invalid WAV export settings";
        return false;
    }
    if (options.component != renderComponent || componentExportError.isNotEmpty())
    {
        error = componentExportError.isNotEmpty() ? componentExportError
            : "Export component does not match the prepared audio";
        return false;
    }
    const auto failure = activeRenderWarnings();
    if (failure.isNotEmpty())
    {
        error = failure;
        return false;
    }
    {
        const juce::ScopedReadLock guard(renderLock);
        for (const auto& loaded : loadedClips)
        {
            if (trackId.isNotEmpty() && loaded->trackId != trackId.toStdString()) continue;
            if(loaded->rendered&&loaded->rendered->hasEmptyLyricPreview){
                error="Empty-lyric piano preview is not export audio; prepare with syncProject(project, true)";
                return false;
            }
            if (options.component != WavExportComponent::full
                && (loaded->rendered == nullptr || !loaded->rendered->ready.load(std::memory_order_acquire)))
            {
                // Empty UTAU selection/rest-only clips have no reader or sound.
                if (loaded->reader == nullptr && loaded->rendered == nullptr) continue;
                error = "Separated audio is unavailable; complete voice cannot be substituted";
                return false;
            }
            if (loaded->rendered != nullptr
                && !loaded->rendered->finished.load(std::memory_order_acquire))
            {
                error = "Pre-render is still running";
                return false;
            }
        }
    }

    // A direct export can also originate on the live engine. Pin the prepared
    // inputs, never the callback's mutable scratch, meters or file cursors.
    // The preparation lane already protects this generation against replacement.
    if(!isolatedExport && (publishedDocument||playing.load() || deviceManager.getCurrentAudioDevice()!=nullptr)) {
        auto offline=createExportSession();
        std::vector<LoadedClip*> reopen;
        {
            const juce::ScopedReadLock guard(renderLock);
            offline->renderComponent=renderComponent;
            offline->projectDurationSeconds.store(projectDurationSeconds.load());
            offline->nativeScorePrerollStartSeconds.store(nativeScorePrerollStartSeconds.load());
            offline->overlapScratchIndex=overlapScratchIndex;
            offline->overlapEnvelopeSumScratch.resize(overlapScratchIndex.size());
            offline->overlapCountScratch.resize(overlapScratchIndex.size());
            const std::lock_guard mixGuard(liveMixMutex);
            for(const auto& src:loadedClips) {
                if(!src->audible())continue;
                if(trackId.isNotEmpty()&&src->trackId!=trackId.toStdString())continue;
                auto dest=std::make_unique<LoadedClip>();
                dest->clip=src->clip;dest->spliceFades=src->spliceFades;dest->virtualBindings=src->virtualBindings;
                dest->rawSpliceEnvelope=src->rawSpliceEnvelope;
                dest->preserveSourceDynamics=src->preserveSourceDynamics;
                dest->sourceEdges=src->sourceEdges;dest->phaseTrialWindows=src->phaseTrialWindows;
                dest->handoverTrial=src->handoverTrial;dest->powerJoinIn=src->powerJoinIn;
                dest->powerJoinOut=src->powerJoinOut;dest->powerJoinMs=src->powerJoinMs;
                dest->tailReadSeconds=src->tailReadSeconds;dest->trackId=src->trackId;
                dest->smoothOverlaps=src->smoothOverlaps;dest->diffSinger=src->diffSinger;
                dest->accompaniment=src->accompaniment;dest->nativeScoreMaterial=src->nativeScoreMaterial;
                dest->suppressDryFallback=src->suppressDryFallback;
                dest->trackGain=src->mix?src->mix->volume.load():src->trackGain;
                dest->trackPan=src->mix?src->mix->pan.load():src->trackPan;
                dest->rendered=src->rendered;dest->fallbackRendered=src->fallbackRendered;
                dest->displaySliceOnly=src->displaySliceOnly;dest->overlapScratchIndex=src->overlapScratchIndex;
                if(src->reader && !src->suppressDryFallback && !(src->rendered&&src->rendered->ready.load()))
                    reopen.push_back(dest.get());
                offline->loadedClips.push_back(std::move(dest));
            }
        }
        for(auto* dest:reopen) {
            dest->reader=backend::openProjectReader(offline->formatManager,dest->clip.sourceFile);
            if(!dest->reader){error="Cannot reopen offline source: "+dest->clip.sourceFile.getFileName();return false;}
        }
        std::unique_lock<std::mutex> offlineLane(offline->preparationMutex);
        return offline->exportWavPinned(offlineLane,file,error,trackId,fromSeconds,toSeconds,options,wait);
    }

    // Reopening an offline source may start a new decoder generation. Await
    // its final identity check before writing; never publish failed PCM as silence.
    for(const auto& loaded:loadedClips){
        if(!loaded->reader||loaded->suppressDryFallback||loaded->clip.muted
            ||(trackId.isNotEmpty()&&loaded->trackId!=trackId.toStdString()))continue;
        while(backend::audioReaderPending(*loaded->reader)){
            if(stopRequested()){error="Export cancelled";return false;}
            juce::Thread::sleep(10);
        }
        if(backend::audioReaderFailed(*loaded->reader)){
            error="Cannot decode source: "+loaded->clip.sourceFile.getFileName();return false;
        }
    }
    // Replace an existing export only after its replacement was fully written.
    juce::TemporaryFile temporary(file);
    auto stream = temporary.getFile().createOutputStream();
    if (stream == nullptr || !stream->openedOk())
    {
        error = "Could not create " + file.getFullPathName();
        return false;
    }
    const auto sampleRate = options.sampleRate > 0 ? static_cast<double>(options.sampleRate)
        : juce::jlimit(8'000.0, 192'000.0, outputSampleRate.load());
    juce::WavAudioFormat format;
    auto writer = std::unique_ptr<juce::AudioFormatWriter>(format.createWriterFor(
        stream.get(), sampleRate, static_cast<unsigned int>(options.channels), options.bitDepth, {}, 0));
    if (writer == nullptr)
    {
        error = "Could not create WAV writer";
        return false;
    }
    auto* outputStream = stream.release(); // The writer now owns the stream.

    stop();
    {
        const juce::ScopedWriteLock guard(renderLock);
        exportTrackFilter = trackId.toStdString();
    }
    if(!isolatedExport)deviceManager.removeAudioCallback(&sourcePlayer);
    const auto previousPosition = timelineSample.load();
    // The mixer resamples source audio using this rate, not just the WAV header.
    const auto previousSampleRate = outputSampleRate.exchange(sampleRate);
    const auto previousAudition = auditionMode.exchange(false);
    // Playing a selection leaves a stop-here mark behind, and the offline pass
    // runs through the same block callback that honours it: past that moment
    // the transport switched itself off and every remaining block came out
    // empty, so the file was full length with only its opening filled in.
    // An export is not playback and has no business stopping early.
    const auto previousPlayUntil = playUntilSeconds.exchange(0.0);
    offlineRendering.store(true, std::memory_order_release);
    const auto songSeconds = projectDurationSeconds.load();
    double scoreOrigin=0.0;
    if(nativeScorePrerollStartSeconds.load()<0)
    {
        const juce::ScopedReadLock guard(renderLock);
        for(const auto& loaded:loadedClips)
            if(loaded->nativeScoreMaterial&&(trackId.isEmpty()||loaded->trackId==trackId.toStdString()))
                scoreOrigin=std::min(scoreOrigin,loaded->clip.startSeconds);
    }
    // Full/default export keeps explicit native pre-P audio before beat zero.
    // The file gains a preroll; the imported musical score is never shifted.
    const auto requestedFrom=fromSeconds==0.0&&scoreOrigin<0?scoreOrigin:fromSeconds;
    const auto fromClamped = juce::jlimit(scoreOrigin, std::max(0.0, songSeconds), requestedFrom);
    // An explicit end is judged against the caller's own range, not the derived
    // preroll start: the default (0,0) must still export to the end of the song.
    const auto rangeReference=scoreOrigin<0?fromSeconds:fromClamped; // preserve legacy clamped-range semantics
    const auto toClamped = toSeconds > rangeReference
        ? std::min(toSeconds, songSeconds) : songSeconds;
    timelineSample.store(static_cast<juce::int64>(std::llround(fromClamped * sampleRate)));
    masterLimiterGain.store(1.0f, std::memory_order_relaxed);
    playing.store(true);

    constexpr int blockSize = 2048;
    // Always mix in stereo, then average both channels for mono export.
    // Reading only the left channel would lose right-panned instruments.
    juce::AudioBuffer<float> block(2, blockSize);
    const auto totalSamples = static_cast<juce::int64>(std::ceil(
        std::max(0.0, toClamped - fromClamped) * sampleRate));
    auto written = juce::int64(0);
    auto ok = true;
    while (written < totalSamples)
    {
        // Checked per block, never per sample. A cancelled pass keeps its work
        // in the TemporaryFile, which is discarded below, so the target file is
        // either the previous one or the complete new one -- never a fragment.
        if (stopRequested())
        {
            ok = false;
            error = "Export cancelled";
            break;
        }
        const auto count = static_cast<int>(std::min<juce::int64>(blockSize, totalSamples - written));
        block.clear();
        juce::AudioSourceChannelInfo info(&block, 0, count);
        getNextAudioBlock(info);
        if (options.channels == 1)
        {
            block.applyGain(0, 0, count, 0.5f);
            block.addFrom(0, 0, block, 1, 0, count, 0.5f);
        }
        if (!writer->writeFromAudioSampleBuffer(block, 0, count))
        {
            ok = false;
            error = "WAV write failed";
            break;
        }
        written += count;
    }

    ok = writer->flush() && ok;
    outputStream->flush();
    ok = outputStream->getStatus().wasOk() && ok;
    if (!ok && error.isEmpty()) error = "WAV flush failed";
    writer.reset();
    playing.store(false);
    {
        const juce::ScopedWriteLock guard(renderLock);
        exportTrackFilter.clear();
    }
    outputSampleRate.store(previousSampleRate);
    timelineSample.store(previousPosition);
    playUntilSeconds.store(previousPlayUntil);
    auditionMode.store(previousAudition);
    offlineRendering.store(false, std::memory_order_release);
    if(!isolatedExport)deviceManager.addAudioCallback(&sourcePlayer);
    if (ok && !temporary.overwriteTargetFileWithTemporary())
    {
        ok = false;
        error = "Could not replace " + file.getFullPathName();
    }
    sendChangeMessage();
    renderStageReport();
    return ok;
}
}
