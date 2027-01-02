#pragma once
#include "NativeSourceTimeMap.h"
#include "ClipParts.h"
#include "NativeSharedEnvelope.h"
#include "SampleSettings.h"
#include "PronunciationTiming.h"
#include "NativeSourceSustain.h"
#include "NativePitchCurveTimeWarp.h"
#include "SpliceTiming.h"
#include <optional>
#include <limits>

namespace hachi
{
inline std::vector<SourceTimePoint> nativeClipClock(const ClipData& clip)
{
    const bool padded = clip.audioDurationSeconds >= 0.0;
    auto map = nativeSourceTimeMap(clip, padded ? clip.audioDurationSeconds : clip.durationSeconds,
                                   padded ? clip.audioStartSeconds : 0.0);
    for (auto& point : map) point.targetSeconds += clip.audioStartSeconds;
    return map;
}

// Score-aligned material has an audible source support independent of the
// nominal imported note rectangle. Source P remains in source segments; raw UST
// preutterance is a requested TARGET duration and is never a source coordinate.
struct NativeScoreMaterialSupport
{
    double sourceBegin=0,sourceEnd=0,alignmentSource=0;
    double targetBegin=0,targetEnd=0;
};
inline bool nativeScoreMaterialAudioSupportAt(const NoteData& note, double ownerLocalStart, const ClipData& owner,
    const std::vector<SourceTimePoint>& clock,NativeScoreMaterialSupport& output,juce::String& error)
{
    const auto fail=[&](const char* text){error=text;return false;};
    error.clear();
    if(!note.nativeScoreMaterialAligned||note.materialAudioId.isEmpty()||note.materialRegionId.isEmpty()
        ||clock.size()<2||note.nativeSegments.empty())return fail("Missing explicit score-aligned material support");
    const auto begin=note.nativeSourceStartSeconds,end=note.nativeSourceEndSeconds;
    if(!std::isfinite(begin)||!std::isfinite(end)||!std::isfinite(note.materialSourceStartSeconds)
        ||!std::isfinite(note.materialSourceEndSeconds)||begin<0||end<=begin
        ||begin<note.materialSourceStartSeconds-1.e-8||end>note.materialSourceEndSeconds+1.e-8)
        return fail("Invalid score-aligned source support identity");
    for(const auto& segment:note.nativeSegments)
        if(!std::isfinite(segment.alignmentSeconds))return fail("Invalid source P in score-aligned material");
    for(std::size_t i=0;i<clock.size();++i)
        if(!std::isfinite(clock[i].sourceSeconds)||!std::isfinite(clock[i].targetSeconds)
            ||(i&&(clock[i].sourceSeconds<=clock[i-1].sourceSeconds||clock[i].targetSeconds<=clock[i-1].targetSeconds)))
            return fail("Invalid score-aligned source clock");
    // The established clock at the musical score onset owns P. Internal
    // per-zone CVVC alignment values are not a second syllable P authority.
    const auto p=owner.sourceOffsetSeconds+nativeSourceTimeAt(clock,ownerLocalStart);
    if(begin<owner.sourceOffsetSeconds+clock.front().sourceSeconds-1.e-7
        ||end>owner.sourceOffsetSeconds+clock.back().sourceSeconds+1.e-7||p<begin-1.e-8||p>end+1.e-8)
        return fail("Score-aligned source support is outside its actual clock");
    const auto targetP=nativeTargetTimeAt(clock,p-owner.sourceOffsetSeconds);
    if(!std::isfinite(ownerLocalStart)||std::abs(targetP-ownerLocalStart)>1.e-6)
        return fail("Source P does not align with the imported score onset");
    NativeScoreMaterialSupport result{begin,end,p,nativeTargetTimeAt(clock,begin-owner.sourceOffsetSeconds),
        nativeTargetTimeAt(clock,end-owner.sourceOffsetSeconds)};
    if(result.targetEnd<=result.targetBegin)return fail("Empty score-aligned audible support");
    output=result;return true;
}

inline bool nativeScoreMaterialAudioSupport(const NoteData& note,const ClipData& owner,
    const std::vector<SourceTimePoint>& clock,NativeScoreMaterialSupport& output,juce::String& error)
{
    return nativeScoreMaterialAudioSupportAt(note, note.startSeconds, owner, clock, output, error);
}

// Bind each split to its own source interval. Older splits copied the whole
// syllable's segment metadata into both halves; the shared audio clock is truth.
inline void bindNativeNoteSource(NoteData& note, const ClipData& clip,
                                 const std::vector<SourceTimePoint>* clock = nullptr)
{
    const auto localMap = clock ? std::vector<SourceTimePoint>{} : nativeClipClock(clip);
    const auto& map = clock ? *clock : localMap;
    const auto start = clip.sourceOffsetSeconds + nativeSourceTimeAt(map, note.startSeconds);
    const auto end = clip.sourceOffsetSeconds + nativeSourceTimeAt(map, note.startSeconds + note.durationSeconds);
    const auto oldStart = note.nativeSourceStartSeconds >= 0 ? note.nativeSourceStartSeconds : start;
    std::vector<NativeSegment> segments;
    for (auto segment : note.nativeSegments)
    {
        const auto first = std::max(start, oldStart + segment.sourceStartSeconds);
        const auto last = std::min(end, oldStart + segment.sourceEndSeconds);
        if (last <= first + 1.0e-9) continue;
        segment.sourceStartSeconds = first - start;
        segment.sourceEndSeconds = last - start;
        segment.alignmentSeconds = juce::jlimit(start, end, oldStart + segment.alignmentSeconds) - start;
        segments.push_back(std::move(segment));
    }
    note.nativeSourceStartSeconds = start;
    note.nativeSourceEndSeconds = end;
    note.nativeSegments = std::move(segments);
}

// Project the physical source ownership into the one pronunciation service.
// No source identity or import format participates in this interpretation.
inline SampleRegionSetting nativeNoteSourceTiming(const NoteData& note, const ClipData& clip,
                                                  const std::vector<SourceTimePoint>& clock)
{
    SampleRegionSetting row;
    row.name=note.label;row.pronunciationKind=note.pronunciationKind;row.simplifiedConsonant=note.simplifiedConsonant;
    row.vowelSplitsExplicit=note.vowelSplitsExplicit;
    row.nativePronunciationEdges=note.nativePronunciationEdges;row.nativeTransition=note.nativeTransition;
    if(note.nativeScoreMaterialAligned)
    {
        row.regionStartSeconds=note.nativeSourceStartSeconds;row.regionEndSeconds=note.nativeSourceEndSeconds;
        // The score onset is the existing physical-clock P anchor. CVVC C
        // segments deliberately align at their own C start, while the vowel
        // aligns at P; taking their minimum moves P back to the C start.
        // Callers pass a child-local note for a clipPart physical owner.
        row.alignmentSeconds=clip.sourceOffsetSeconds+nativeSourceTimeAt(clock,note.startSeconds);
        double c=row.regionStartSeconds;
        const auto base=note.nativeSourceStartSeconds;
        for(auto segment:note.nativeSegments)
        {
            segment.sourceStartSeconds+=base;segment.sourceEndSeconds+=base;segment.alignmentSeconds+=base;
            if(segment.role==NativeSegmentRole::consonant)c=std::max(c,segment.sourceEndSeconds);
            row.segments.push_back(std::move(segment));
        }
        row.fixedDurationSeconds=std::max(0.0,c-row.regionStartSeconds);
        row.overlapSeconds=note.nativeSegments.empty()?0:note.nativeSegments.front().overlapSeconds;
        if(row.nativePronunciationEdges&&(row.regionStartSeconds!=note.materialSourceStartSeconds||row.regionEndSeconds!=note.materialSourceEndSeconds))
        {
            std::optional<NativePronunciationEdges> clipped;juce::String error;
            if(clipNativePronunciationEdges(row.nativePronunciationEdges,note.materialSourceStartSeconds,note.materialSourceEndSeconds,
                row.regionStartSeconds,row.regionEndSeconds,clipped,error))row.nativePronunciationEdges=std::move(clipped);
        }
        return row;
    }
    row.regionStartSeconds=clip.sourceOffsetSeconds+nativeSourceTimeAt(clock,note.startSeconds);
    row.regionEndSeconds=clip.sourceOffsetSeconds+nativeSourceTimeAt(clock,note.startSeconds+note.durationSeconds);
    if(note.nativePronunciationEdges)
    {
        // Independent score arithmetic (.1 + .7) can differ by one ULP from
        // the exact stored source annotation (.8). Prefer that known physical
        // anchor only when BOTH the profile and current clock already agree
        // within numerical tolerance. Never repair an actual crop or bad codec.
        const auto& edges=*note.nativePronunciationEdges;
        constexpr double anchorEpsilon=1.e-9;
        if(note.materialSourceStartSeconds>=0
            &&std::abs(note.materialSourceStartSeconds-edges.entryFromSourceSeconds)<=anchorEpsilon
            &&std::abs(row.regionStartSeconds-note.materialSourceStartSeconds)<=anchorEpsilon)
            row.regionStartSeconds=note.materialSourceStartSeconds;
        if(note.materialSourceEndSeconds>=0
            &&std::abs(note.materialSourceEndSeconds-edges.terminationSourceSeconds)<=anchorEpsilon
            &&std::abs(row.regionEndSeconds-note.materialSourceEndSeconds)<=anchorEpsilon)
            row.regionEndSeconds=note.materialSourceEndSeconds;
    }
    const auto base=note.nativeSourceStartSeconds>=0?note.nativeSourceStartSeconds:row.regionStartSeconds;
    const auto materialBase=note.materialSourceStartSeconds>=0?note.materialSourceStartSeconds:base;
    row.alignmentSeconds=row.regionStartSeconds;
    if(note.utauPreutteranceOverrideEnabled||std::abs(note.utauPreutteranceSeconds)>1.e-12)
        row.alignmentSeconds=materialBase+note.utauPreutteranceSeconds;
    else if(!note.nativeSegments.empty())
    {
        row.alignmentSeconds=std::numeric_limits<double>::infinity();
        for(const auto& segment:note.nativeSegments)
            row.alignmentSeconds=std::min(row.alignmentSeconds,base+segment.alignmentSeconds);
    }
    row.alignmentSeconds=juce::jlimit(row.regionStartSeconds,row.regionEndSeconds,row.alignmentSeconds);
    auto consonant=clip.sourceOffsetSeconds+nativeSourceTimeAt(clock,
        note.startSeconds+juce::jlimit(0.0,note.durationSeconds,note.consonantSeconds));
    for(auto segment:note.nativeSegments)
    {
        segment.sourceStartSeconds+=base;segment.sourceEndSeconds+=base;segment.alignmentSeconds+=base;
        segment.sourceStartSeconds=std::max(segment.sourceStartSeconds,row.regionStartSeconds);
        segment.sourceEndSeconds=std::min(segment.sourceEndSeconds,row.regionEndSeconds);
        if(segment.sourceEndSeconds>segment.sourceStartSeconds+1.e-9)row.segments.push_back(std::move(segment));
    }
    row.fixedDurationSeconds=juce::jlimit(0.0,std::max(0.0,row.regionEndSeconds-row.regionStartSeconds),consonant-row.regionStartSeconds);
    return row;
}

inline double nativeNotePreutteranceTarget(const NoteData& note,const ClipData& clip)
{
    if(!clip.parts.empty())
        for(const auto& part:clip.parts)if(part.id==note.clipPartId)
        {
            auto childNote=note;childNote.startSeconds-=part.startSeconds;
            return part.startSeconds+nativeNotePreutteranceTarget(childNote,part);
        }
    // A protocol score stores the actual post-P onset. Its requested lead-in
    // is target support BEFORE that onset, never a source marker after it.
    if(!note.nativeScoreMaterialAligned&&(clip.sourceFile==juce::File{}||clip.sourceFile.hasFileExtension("ust;ustx;mid;midi")))return note.startSeconds;
    const auto clock=nativeClipClock(clip);
    const auto row=nativeNoteSourceTiming(note,clip,clock);
    return nativeTargetTimeAt(clock,row.alignmentSeconds-clip.sourceOffsetSeconds);
}

enum class NativeNoteTimeEdit { move, leftEdge, rightEdge, sharedBoundary, scaleSelection };
struct NativeSelectionAxis {double anchor,span;};

struct NativeNoteMovePlan
{
    ClipData clip;
    double delta = 0;
};

// Diagnostic only (HACHI_PLAN_MOVE_TRACE=<file>): where one plan call spends
// its time. The drag preview plans a whole linked clip every frame, so the
// per-part/per-note sub-loops have to be attributable before anything is
// rewritten. Nothing here runs unless the variable names a file.
inline double nativePlanMoveNowSeconds() { return juce::Time::getMillisecondCounterHiRes(); }

struct NativePlanMoveTrace
{
    bool initialized=false,enabled=false;
    int depth=0;
    juce::String path;
    double total=0,setup=0,recurse=0,parts=0;
    // Linked-parts application loop.
    double lookup=0,partCopy=0,gather=0,clock=0,common=0,asort=0,trim=0,mapb=0,nbind=0;
    // Single-owner (leaf) pass.
    double lWarm=0,lEdges=0,lBoundary=0,lZones=0,lKnots=0,lShared=0,lNatural=0,lEnv=0,lTail=0,lWarp=0,lCorners=0;
    int noteCount=0,partCount=0,calls=0,envHits=0,naturalNotes=0;
    void reset()
    {
        total=setup=recurse=parts=lookup=partCopy=gather=clock=common=asort=trim=mapb=nbind=0;
        lWarm=lEdges=lBoundary=lZones=lKnots=lShared=lNatural=lEnv=lTail=lWarp=lCorners=0;
        noteCount=partCount=envHits=naturalNotes=0;
    }
    void flush(const int depthOfCall)
    {
        if(!enabled)return;
        if(depthOfCall>0)return; // the recursion reports into its parent's counters
        ++calls;
        const auto line="plan-move notes="+juce::String(noteCount)+" parts="+juce::String(partCount)
            +" total="+juce::String(total,3)+" setup="+juce::String(setup,3)
            +" recurse="+juce::String(recurse,3)
            +" | parts-apply="+juce::String(parts,3)+" (lookup="+juce::String(lookup,3)
            +" copy="+juce::String(partCopy,3)+" gather="+juce::String(gather,3)
            +" clock="+juce::String(clock,3)+" common="+juce::String(common,3)
            +" sort="+juce::String(asort,3)+" trim="+juce::String(trim,3)
            +" map="+juce::String(mapb,3)+" bind="+juce::String(nbind,3)+")"
            +" | leaf warm="+juce::String(lWarm,3)+" edges="+juce::String(lEdges,3)
            +" boundary="+juce::String(lBoundary,3)+" zones="+juce::String(lZones,3)
            +" knots="+juce::String(lKnots,3)+" shared="+juce::String(lShared,3)
            +" tail="+juce::String(lTail,3)+" warp="+juce::String(lWarp,3)
            +" corners="+juce::String(lCorners,3)+" natural="+juce::String(lNatural,3)
            +" env="+juce::String(lEnv,3)+" naturalNotes="+juce::String(naturalNotes)
            +" envHits="+juce::String(envHits);
        juce::File(path).appendText(line+"\n");
    }
};
inline NativePlanMoveTrace& nativePlanMoveTrace()
{
    static thread_local NativePlanMoveTrace state;
    if(!state.initialized)
    {
        state.initialized=true;
        state.path=juce::SystemStats::getEnvironmentVariable("HACHI_PLAN_MOVE_TRACE",{});
        state.enabled=state.path.isNotEmpty();
    }
    return state;
}
// One lap timer per instrumented region; disabled it is a plain conditional.
struct NativePlanMoveLap
{
    double* slot=nullptr;
    double began=0;
    double slice=0;
    NativePlanMoveLap(NativePlanMoveTrace& s,double& value)
    {
        if(!s.enabled)return;
        slot=&value;began=nativePlanMoveNowSeconds();slice=value;
    }
    ~NativePlanMoveLap(){if(slot)*slot=slice+(nativePlanMoveNowSeconds()-began);}
};

using NativeNaturalWarpSlices=std::map<juce::String,std::vector<PitchCurveEditPoint>>;

// Gesture-level reuse of the frozen shared natural spline.
//
// prepareNativeSharedNaturalWarp slices every shared line once per note, so a
// linked clip with 806 notes spends ~3.1 s per call, and a drag asks the
// identical question on every frame because it plans against ONE immutable
// baseline (the drag preview re-plans model.snapshot() at an unchanged
// revision). What it returns depends only on (clip, authoring lines): the clip
// identity, its note clocks and the lines' own content. The value stored here
// is exactly what the function returned, so a hit cannot change any result --
// it only stops recomputing it.
//
// The caller owns the key (document revision + track + clip + a content
// digest). The planner additionally refuses a memo whose note count/start/
// duration do not match the clip it is planning, so a stale or foreign memo can
// only cost a recomputation, never a different answer.
// HACHI_PLAN_MOVE_MEMO=0 restores the old path exactly (nothing is stored).
struct NativeSharedNaturalMemo
{
    // Key, written by the caller that knows which immutable baseline this is.
    juce::int64 revision=-1;
    juce::String trackId,clipId;
    juce::uint64 digest=0;
    // Value, written by the planner for exactly the key above.
    bool valid=false,rejected=false;
    std::size_t noteCount=0;
    double startSeconds=0,durationSeconds=0;
    std::shared_ptr<const NativeNaturalWarpSlices> slices;
    std::shared_ptr<const NativeSharedEnvelopes> envelopes;
    std::shared_ptr<const ClipData> linkedProxy;
    struct StationaryCurves
    {
        std::vector<double> corners;
        std::vector<PitchCurveEditPoint> controls,reference,offset;
        std::vector<PitchPoint> contour;
    };
    std::unordered_map<juce::String,StationaryCurves> stationary;
    bool spliceVowelsOnly=false;
    std::int64_t hits=0,misses=0;
    void resetKey(juce::int64 revisionNumber,const juce::String& track,const juce::String& clip,juce::uint64 contentDigest)
    {
        *this=NativeSharedNaturalMemo{};
        revision=revisionNumber;trackId=track;clipId=clip;digest=contentDigest;
    }
};
inline bool nativeSharedNaturalMemoEnabled()
{
    static const bool enabled=[]
    {
        const auto value=juce::SystemStats::getEnvironmentVariable("HACHI_PLAN_MOVE_MEMO",{});
        return !(value=="0"||value.equalsIgnoreCase("false")||value=="off");
    }();
    return enabled;
}
// Cheap content identity of the baseline a drag plans against. The revision
// already covers identity; this only makes an accidentally foreign memo cost a
// recomputation instead of an answer.
inline juce::uint64 nativeSharedNaturalDigest(const ClipData& clip)
{
    juce::uint64 hash=1469598103934665603ull;
    const auto mix=[&hash](juce::uint64 value){hash^=value;hash*=1099511628211ull;};
    const auto mixNumber=[&mix](double value)
    {
        juce::uint64 bits=0;
        std::memcpy(&bits,&value,sizeof(bits));
        mix(bits);
    };
    mix(static_cast<juce::uint64>(clip.notes.size()));
    mix(static_cast<juce::uint64>(clip.parts.size()));
    mixNumber(clip.startSeconds);
    mixNumber(clip.durationSeconds);
    for(const auto& note:clip.notes){mixNumber(note.startSeconds);mixNumber(note.durationSeconds);}
    return hash;
}

inline std::optional<NativeNoteMovePlan> planNativeNoteMoveImpl(
    const ClipData& original, const std::vector<juce::String>& ids,
    double requested, float pitch, NativeNoteTimeEdit edit,bool connectedSeams,
    const SharedPitchLines* authoringLines,int planDepth,NativeSharedNaturalMemo* naturalMemo,const NativeSelectionAxis* axis,
    const ClipData* linkedOwner=nullptr);

// The public entry point only owns the diagnostic accounting: the plan itself
// stays one function so every return path is the same code it always was.
inline std::optional<NativeNoteMovePlan> planNativeNoteMove(
    const ClipData& original, const std::vector<juce::String>& ids,
    double requested, float pitch, NativeNoteTimeEdit edit = NativeNoteTimeEdit::move,bool connectedSeams=false,
    const SharedPitchLines* authoringLines=nullptr,NativeSharedNaturalMemo* naturalMemo=nullptr,const NativeSelectionAxis* axis=nullptr)
{
    auto& trace=nativePlanMoveTrace();
    if(!trace.enabled)
        return planNativeNoteMoveImpl(original,ids,requested,pitch,edit,connectedSeams,authoringLines,0,naturalMemo,axis);
    const bool top=trace.depth==0;
    if(top)
    {
        trace.reset();
        trace.noteCount=static_cast<int>(original.notes.size());
        trace.partCount=static_cast<int>(original.parts.size());
    }
    ++trace.depth;
    std::optional<NativeNoteMovePlan> plan;
    {
        NativePlanMoveLap whole(trace,trace.total);
        plan=planNativeNoteMoveImpl(original,ids,requested,pitch,edit,connectedSeams,authoringLines,trace.depth,naturalMemo,axis);
    }
    --trace.depth;
    if(top)trace.flush(0);
    return plan;
}

inline std::optional<NativeNoteMovePlan> planNativeNoteMoveImpl(
    const ClipData& original, const std::vector<juce::String>& ids,
    double requested, float pitch, NativeNoteTimeEdit edit,bool connectedSeams,
    const SharedPitchLines* authoringLines,int planDepth,NativeSharedNaturalMemo* naturalMemo,const NativeSelectionAxis* axis,
    const ClipData* linkedOwner)
{
    juce::ignoreUnused(planDepth);
    auto& planTrace=nativePlanMoveTrace();
    connectedSeams=connectedSeams||original.nativeAudioLinked||std::any_of(original.notes.begin(),original.notes.end(),[](const auto& note){return note.connectedToPrevious||note.connectedToNext;});
    const auto moveTrace=juce::SystemStats::getEnvironmentVariable("HACHI_MOVE_TRACE",{});
    const auto moveLog=[&](const juce::String& m){if(moveTrace.isNotEmpty())juce::File(moveTrace).appendText(m+"\n");};
    moveLog("move-enter notes="+juce::String(static_cast<int>(original.notes.size()))+" ids="+juce::String(static_cast<int>(ids.size()))+" requested="+juce::String(requested,4)+" edit="+juce::String(static_cast<int>(edit)));
    if (!std::isfinite(requested) || !std::isfinite(pitch)) { moveLog("move-reject nonfinite"); return {}; }
    const auto selected = [&](const NoteData& note)
    { return std::find(ids.begin(), ids.end(), note.id) != ids.end(); };
    const bool leftLike=edit==NativeNoteTimeEdit::leftEdge;
    if (std::none_of(original.notes.begin(), original.notes.end(), selected)) { moveLog("move-reject no-selection"); return {}; }
    if (std::abs(requested)<1.e-9 && std::abs(pitch)<1.e-6f) return NativeNoteMovePlan {original,0};
    SharedPitchLines localAuthoringLines;
    if(!authoringLines)
    {
        // Expanded external groups require their complete authoring track.
        if(original.nativePitchGroupId.isNotEmpty())return {};
        TrackData authoring;authoring.trackType=TrackType::hachi;authoring.pitchAlgorithm=PitchAlgorithm::world;authoring.clips={original};
        localAuthoringLines=sharedPitchLines(authoring);authoringLines=&localAuthoringLines;
    }
    if (!original.parts.empty() && original.nativeAudioLinked)
    {
        // An identity clock describes the common editor time axis. Its warped
        // result maps NEW time back to OLD time, independently of source files.
        auto frozen=naturalMemo?naturalMemo->linkedProxy:nullptr;
        if(!frozen)
        {
        auto prepared=std::make_shared<ClipData>(original);
        auto& proxy=*prepared;
        // Resolve each child's physical markers BEFORE replacing its clock by
        // the common editor axis. Absolute source seconds are not proxy seconds.
        {
        NativePlanMoveLap setupLap(planTrace,planTrace.setup);
        std::unordered_map<juce::String,const ClipData*> parts;
        for(const auto& part:original.parts)parts.try_emplace(part.id,&part);
        for(auto& note:proxy.notes)
            if(auto found=parts.find(note.clipPartId);found!=parts.end())
            {
                const auto& part=*found->second;
                auto childNote=note;childNote.startSeconds-=part.startSeconds;
                const auto clock=nativeClipClock(part);
                const auto row=nativeNoteSourceTiming(childNote,part,clock);
                const auto placed=[&](double source){return part.startSeconds+nativeTargetTimeAt(clock,source-part.sourceOffsetSeconds);};
                const auto timing=pronunciationTimingFor(row);
                note.nativeSegments=pronunciationSegmentsFor(row);
                for(auto& segment:note.nativeSegments)
                {
                    segment.sourceStartSeconds=placed(row.regionStartSeconds+segment.sourceStartSeconds)-note.startSeconds;
                    segment.sourceEndSeconds=placed(row.regionStartSeconds+segment.sourceEndSeconds)-note.startSeconds;
                    segment.alignmentSeconds=placed(row.regionStartSeconds+segment.alignmentSeconds)-note.startSeconds;
                }
                // This proxy's source coordinates ARE editor time. A typed
                // middle is an absolute physical source marker too, so map it
                // through the child's clock rather than leaving it in WAV time.
                if(note.nativeTransition)note.nativeTransition->boundarySourceSeconds=placed(note.nativeTransition->boundarySourceSeconds);
                note.nativePronunciationEdges.reset(); // audible source profiles stay on the real child
                note.nativeSourceStartSeconds=note.startSeconds;
                note.nativeSourceEndSeconds=note.startSeconds+note.durationSeconds;
                note.materialSourceStartSeconds=note.startSeconds;
                note.materialSourceEndSeconds=note.startSeconds+note.durationSeconds;
                note.utauPreutteranceOverrideEnabled=true;
                note.utauPreutteranceSeconds=placed(timing.alignmentSeconds)-note.startSeconds;
                note.consonantSeconds=placed(timing.consonantEndSeconds)-note.startSeconds;
                note.nativeScoreMaterialAligned=false; // temporary editor-time proxy, not persisted source support
            }
        }
        proxy.parts.clear();proxy.nativeAudioLinked=false;
        proxy.audioStartSeconds=0;proxy.audioDurationSeconds=-1;
        proxy.sourceOffsetSeconds=0;proxy.sourceDurationSeconds=proxy.durationSeconds;
        proxy.sourceTimeMap={{0,0},{proxy.durationSeconds,proxy.durationSeconds}};
        frozen=std::move(prepared);
        if(naturalMemo)naturalMemo->linkedProxy=frozen;
        }
        std::optional<NativeNoteMovePlan> inner;
        {NativePlanMoveLap recurseLap(planTrace,planTrace.recurse);
         inner=planNativeNoteMoveImpl(*frozen,ids,requested,pitch,edit,true,authoringLines,0,naturalMemo,axis,&original);}
        if(!inner)return {};
        auto plan=std::move(inner);
        const auto commonClock=plan->clip.sourceTimeMap;
        const auto warp=[&](double t){return nativeTargetTimeAt(commonClock,t);};
        auto result=std::move(plan->clip);result.nativeAudioLinked=true;
        result.sourceOffsetSeconds=original.sourceOffsetSeconds;result.sourceDurationSeconds=original.sourceDurationSeconds;
        result.sourceTimeMap=original.sourceTimeMap;result.parts=original.parts;
        {NativePlanMoveLap partsLap(planTrace,planTrace.parts);
        std::unordered_map<juce::String,std::vector<const NoteData*>> originals;
        std::unordered_map<juce::String,std::vector<NoteData*>> proposed;
        std::unordered_map<juce::String,const ClipData*> originalParts;
        for(const auto& part:original.parts)originalParts.try_emplace(part.id,&part);
        for(const auto& n:original.notes)originals[n.clipPartId].push_back(&n);
        for(auto& n:result.notes)proposed[n.clipPartId].push_back(&n);
        for(auto& part:result.parts)
        {
            const ClipData* old=nullptr;
            {NativePlanMoveLap lap(planTrace,planTrace.lookup);
             old=originalParts.at(part.id);}
            ClipData source;
            {NativePlanMoveLap lap(planTrace,planTrace.partCopy);source=*old;}
            {NativePlanMoveLap lap(planTrace,planTrace.gather);
             for(const auto* note:originals[part.id])
             {auto placed=*note;placed.startSeconds-=old->startSeconds;source.notes.push_back(std::move(placed));}}
            std::vector<SourceTimePoint> clock;
            {NativePlanMoveLap lap(planTrace,planTrace.clock);clock=nativeClipClock(source);}
            const auto offset=old->startSeconds;
            const auto newStart=warp(offset);
            part.startSeconds=newStart;part.durationSeconds=warp(offset+old->durationSeconds)-newStart;
            part.audioStartSeconds=warp(offset+old->audioStartSeconds)-newStart;
            part.audioDurationSeconds=warp(offset+old->audioStartSeconds+old->audioLength())-newStart-part.audioStartSeconds;
            std::vector<SourceTimePoint> anchors;
            {NativePlanMoveLap lap(planTrace,planTrace.common);
             anchors=clock;
             // Include every common warp breakpoint inside this child's audio.
             for(const auto& point:commonClock)
                 if(point.sourceSeconds>offset+old->audioStartSeconds && point.sourceSeconds<offset+old->audioStartSeconds+old->audioLength())
                     anchors.push_back({point.sourceSeconds-offset,nativeSourceTimeAt(clock,point.sourceSeconds-offset)});}
            {NativePlanMoveLap lap(planTrace,planTrace.asort);
             std::stable_sort(anchors.begin(),anchors.end(),[](const auto& a,const auto& b){return a.targetSeconds<b.targetSeconds;});}
            part.sourceTimeMap.clear();
            {NativePlanMoveLap lap(planTrace,planTrace.trim);
             part.nativeTrimClock=old->nativeTrimClock;
             for(auto& point:part.nativeTrimClock)
             {
                 auto right=std::upper_bound(commonClock.begin(),commonClock.end(),offset+point.targetSeconds,
                     [](double t,const auto& p){return t<p.sourceSeconds;});
                 if(right==commonClock.begin())++right;if(right==commonClock.end())--right;
                 const auto& a=*std::prev(right);const auto& b=*right;
                 const auto span=b.sourceSeconds-a.sourceSeconds;
                 point.targetSeconds=a.targetSeconds+(b.targetSeconds-a.targetSeconds)
                     *(offset+point.targetSeconds-a.sourceSeconds)/std::max(1.e-12,span)-newStart;
             }}
            {NativePlanMoveLap lap(planTrace,planTrace.mapb);
             for(auto point:anchors)
             {
                 point.targetSeconds=warp(offset+point.targetSeconds)-newStart;
                 if(part.sourceTimeMap.empty()||point.targetSeconds>part.sourceTimeMap.back().targetSeconds+1.e-7)
                     part.sourceTimeMap.push_back(point);
             }}
            const auto gains=[&](auto& curve){for(auto& point:curve)point.timeSeconds=warp(offset+point.timeSeconds)-newStart;};
            gains(part.gainEnvelope);for(auto& layer:part.inheritedGainEnvelopes)gains(layer);
            {NativePlanMoveLap lap(planTrace,planTrace.nbind);
            for(auto* edited:proposed[part.id])
            {
                auto& note=*edited;
                auto bound=std::find_if(source.notes.begin(),source.notes.end(),[&](const auto& n){return n.id==note.id;});
                auto originalNote=*bound;
                // Score-aligned support includes pre-P audio outside the score
                // rectangle. A musical move warps its clock; it must not crop
                // that source support back to the nominal note interval.
                if(!bound->nativeScoreMaterialAligned)bindNativeNoteSource(originalNote,source,&clock);
                note.nativeScoreMaterialAligned=bound->nativeScoreMaterialAligned;
                note.nativeSourceStartSeconds=originalNote.nativeSourceStartSeconds;
                note.nativeSourceEndSeconds=originalNote.nativeSourceEndSeconds;note.nativeSegments=std::move(originalNote.nativeSegments);
                note.materialSourceStartSeconds=bound->materialSourceStartSeconds;note.materialSourceEndSeconds=bound->materialSourceEndSeconds;
                note.utauPreutteranceOverrideEnabled=bound->utauPreutteranceOverrideEnabled;
                note.utauPreutteranceSeconds=bound->utauPreutteranceSeconds;
                note.nativeTransition=bound->nativeTransition;note.nativePronunciationEdges=bound->nativePronunciationEdges;
            }}
        }}
        return NativeNoteMovePlan{std::move(result),plan->delta};
    }
    // Merged regions keep independent recordings and clocks. Edit each owned
    // source child, then put its notes back into the flat parent editor.
    if (!original.parts.empty())
    {
        auto result = original;
        std::vector<NativeNoteMovePlan> plans;
        double delta = requested;
        const auto children=expandedClipParts(original);
        for (const auto& child : children)if(std::any_of(child.notes.begin(),child.notes.end(),selected))
        {
            const auto plan=planNativeNoteMove(child,ids,delta,pitch,edit,false,authoringLines,nullptr,axis);
            if(!plan)return {};
            delta=requested<0?std::max(delta,plan->delta):std::min(delta,plan->delta);
        }
        double start = original.startSeconds, end = original.startSeconds + original.durationSeconds;
        for (const auto& child : children)if(std::any_of(child.notes.begin(),child.notes.end(),selected))
        {
            auto plan=planNativeNoteMove(child,ids,delta,pitch,edit,false,authoringLines,nullptr,axis);if(!plan)return {};
            start=std::min(start,plan->clip.startSeconds);
            end=std::max(end,plan->clip.startSeconds+plan->clip.durationSeconds);
            plans.push_back(std::move(*plan));
        }
        const auto shift = original.startSeconds - start;
        result.startSeconds = start; result.durationSeconds = end - start;
        for (auto& note : result.notes) note.startSeconds += shift;
        for (auto& part : result.parts) part.startSeconds += shift;
        shiftClipGainEnvelopes(result, shift);
        for (auto& plan : plans)
        {
            const auto part = std::find_if(result.parts.begin(), result.parts.end(),
                [&](const auto& child) { return original.id + ":" + child.id == plan.clip.id; });
            if (part == result.parts.end()) return {};
            const auto id = part->id;
            const auto offset = plan.clip.startSeconds - start;
            for (auto note : plan.clip.notes)
            {
                note.startSeconds += offset;
                const auto target = std::find_if(result.notes.begin(), result.notes.end(),
                    [&](const auto& value) { return value.id == note.id; });
                if (target != result.notes.end()) *target = std::move(note);
            }
            plan.clip.id = id; plan.clip.startSeconds = offset; plan.clip.notes.clear();
            // Parent gain layers are inherited during expansion, not stored
            // a second time in the source child.
            plan.clip.inheritedGainEnvelopes = part->inheritedGainEnvelopes;
            plan.clip.gain = part->gain; plan.clip.muted = part->muted;
            plan.clip.fadeInSeconds = part->fadeInSeconds; plan.clip.fadeOutSeconds = part->fadeOutSeconds;
            *part = std::move(plan.clip);
        }
        return NativeNoteMovePlan { std::move(result), delta };
    }

    // An edge stretch changes only the edited note's length. Propagate the
    // boundary displacement outwards through touching notes so its neighbors
    // move rigidly instead of losing part of their recording.
    std::vector<double> movingEdges;
    const auto edgeMoves = [&](double time)
    {
        return std::any_of(movingEdges.begin(), movingEdges.end(),
            [&](double value) { return std::abs(value - time) < 1.0e-7; });
    };
    if (edit != NativeNoteTimeEdit::move && !axis)
    {
        const bool shared=edit==NativeNoteTimeEdit::sharedBoundary;
        if(shared&&ids.size()!=2)return {};
        for (const auto& note : original.notes)
            if (selected(note))
                movingEdges.push_back((leftLike||(shared&&note.id==ids[1])) ? note.startSeconds
                    : note.startSeconds + note.durationSeconds);
        bool changed = !connectedSeams&&!shared;
        while (changed)
        {
            changed = false;
            for (const auto& note : original.notes)
            {
                if (selected(note)) continue;
                const auto start = note.startSeconds;
                const auto end = start + note.durationSeconds;
                const auto attached = leftLike ? end : start;
                const auto outer = leftLike ? start : end;
                if (edgeMoves(attached) && !edgeMoves(outer))
                { movingEdges.push_back(outer); changed = true; }
            }
        }
    }
    struct Boundary { double time; double coefficient; };
    std::vector<Boundary> edges;
    std::vector<SourceTimePoint> clock;
    std::vector<Boundary> endpointEdges;
    const auto endpointCoefficient=[&](double time)
    {
        const auto next=std::upper_bound(endpointEdges.begin(),endpointEdges.end(),time,
            [](double t,const auto& edge){return t<edge.time;});
        if(next==endpointEdges.begin())return endpointEdges.front().coefficient;
        if(next==endpointEdges.end())return endpointEdges.back().coefficient;
        const auto& prev=*std::prev(next);
        return prev.coefficient+(next->coefficient-prev.coefficient)*(time-prev.time)/(next->time-prev.time);
    };
    {
    NativePlanMoveLap boundaryLap(planTrace,planTrace.lBoundary);
    std::vector<Boundary> boundaries { {original.audioStartSeconds, false},
        {original.audioStartSeconds + original.audioLength(), false} };    for (const auto& note : original.notes)
    {
        boundaries.push_back({note.startSeconds, selected(note) && edit != NativeNoteTimeEdit::rightEdge ? 1.0 : 0.0});
        boundaries.push_back({note.startSeconds + note.durationSeconds, selected(note) && !leftLike ? 1.0 : 0.0});
    }
    if (edit != NativeNoteTimeEdit::move)
        for (auto& boundary : boundaries) boundary.coefficient = edgeMoves(boundary.time);
    // Analysis normally leaves a short piece of original audio outside the
    // first/last note. Those outer margins travel with their nearest edge;
    // treating them as fixed neighbors locks the whole recording in place.
    const auto first = std::min_element(original.notes.begin(), original.notes.end(),
        [](const auto& a, const auto& b) { return a.startSeconds < b.startSeconds; });
    const auto last = std::max_element(original.notes.begin(), original.notes.end(),
        [](const auto& a, const auto& b)
        { return a.startSeconds + a.durationSeconds < b.startSeconds + b.durationSeconds; });
    if (original.audioStartSeconds <= first->startSeconds + 1.0e-7)
        boundaries[0].coefficient = edit == NativeNoteTimeEdit::move ? selected(*first) : edgeMoves(first->startSeconds);
    if (original.audioStartSeconds + original.audioLength() >= last->startSeconds + last->durationSeconds - 1.0e-7)
        boundaries[1].coefficient = edit == NativeNoteTimeEdit::move ? selected(*last)
            : edgeMoves(last->startSeconds + last->durationSeconds);
    if(axis){
        if(!(axis->span>0.))return {};
        // A selected tail sets a single ratio in absolute score time, including
        // rests. A touching unselected run can translate but cannot be scaled.
        std::map<double,double> weights;
        std::vector<juce::Range<double>> fixed,chosen;
        for(const auto& n:original.notes){
            const auto a=n.startSeconds,b=a+n.durationSeconds;
            if(!selected(n)){fixed.emplace_back(a,b);continue;}
            chosen.emplace_back(a,b);
            for(auto t:{a,b})weights[t]=(original.startSeconds+t-axis->anchor)/axis->span;
        }
        const auto byStart=[](auto a,auto b){return a.getStart()<b.getStart();};
        std::sort(fixed.begin(),fixed.end(),byStart);std::sort(chosen.begin(),chosen.end(),byStart);
        for(size_t i=0,j=0;i<fixed.size();){
            const auto firstFixed=i;
            auto run=fixed[i++];
            while(i<fixed.size()&&fixed[i].getStart()<=run.getEnd()+1.e-8)run=run.getUnionWith(fixed[i++]);
            while(j<chosen.size()&&chosen[j].getEnd()<=run.getStart()+1.e-8)++j;
            if(j<chosen.size()&&chosen[j].getStart()<run.getEnd()-1.e-8)return {};
            std::optional<double> weight;
            for(auto t:{run.getStart(),run.getEnd()}){
                const auto it=weights.lower_bound(t-1.e-8);
                if(it==weights.end()||std::abs(it->first-t)>1.e-8)continue;
                if(weight&&std::abs(*weight-it->second)>1.e-8)return {};
                weight=it->second;
            }
            for(auto k=firstFixed;k<i;++k){
                weights[fixed[k].getStart()]=weight.value_or(0.);
                weights[fixed[k].getEnd()]=weight.value_or(0.);
            }
        }
        for(auto& edge:boundaries){
            const auto it=weights.lower_bound(edge.time-1.e-8);
            if(it!=weights.end()&&std::abs(it->first-edge.time)<1.e-8)edge.coefficient=it->second;
        }
        if(boundaries[0].time<first->startSeconds)boundaries[0].coefficient=boundaries[2+2*size_t(first-original.notes.begin())].coefficient;
        if(boundaries[1].time>last->startSeconds+last->durationSeconds)boundaries[1].coefficient=boundaries[3+2*size_t(last-original.notes.begin())].coefficient;
    }
    std::stable_sort(boundaries.begin(), boundaries.end(),
        [](const auto& a, const auto& b) { return a.time < b.time; });
    for (const auto& edge : boundaries)
        if (!edges.empty() && std::abs(edges.back().time - edge.time) < 1.0e-7)
            edges.back().coefficient = std::max(edges.back().coefficient,edge.coefficient);
        else edges.push_back(edge);
    clock = nativeClipClock(original);
    endpointEdges=edges;
    }
    {
    NativePlanMoveLap zonesLap(planTrace,planTrace.lZones);
    for(const auto& note:original.notes)
    {
        const auto from=note.startSeconds,to=from+note.durationSeconds;
        const auto gStart=endpointCoefficient(from),gEnd=endpointCoefficient(to);
        if(std::abs(gStart-gEnd)<1.e-12)continue; // old rigid-ripple semantics
        if(naturalMemo&&naturalMemo->spliceVowelsOnly)
        {
            const auto body=splice::vowelBody(original,note,from,clock);
            if(body.getLength()<.001)return {};
            edges.push_back({body.getStart(),gStart});edges.push_back({body.getEnd(),gEnd});
            continue;
        }
        auto row=nativeNoteSourceTiming(note,original,clock);
        // Only a material-aligned note depends on the row's source region. A
        // plain note has no row to be empty, and rejecting it here made any
        // stretch of a note sharing a track-wide pitch line fail outright.
        if(row.regionEndSeconds<=row.regionStartSeconds+1.e-12)
        {
            if(note.nativeScoreMaterialAligned||note.materialAudioId.isNotEmpty())return {};
            continue;
        }
        std::optional<NativeSustainEvidence> sustain;
        // Only preserve an already-derived canonical score clock. Unregistered
        // Melodyne/manual/custom maps continue through the old partitions with
        // no registration, evidence, or acoustic gate and no map replacement.
        if(note.nativeScoreMaterialAligned&&!note.vowelSplitsExplicit&&original.nativeSourcePitchComplete
            &&!original.nativeSourcePitchPending&&original.nativeSourcePitch&&nativeSustainSha256(original.materialSourceFingerprint))
        {
            row.materialAudioId=note.materialAudioId;row.materialRegionId=note.materialRegionId;
            auto evidence=deriveNativeSustainEvidence(row,*original.nativeSourcePitch,original.materialSourceFingerprint,"verified-native-source-pitch-v1");
            if(evidence&&nativeSustainClockIsCanonical(row,*evidence,clock,original.sourceOffsetSeconds))
            {
                const auto bodyLength=nativeTargetTimeAt(clock,evidence->bodyEnd-original.sourceOffsetSeconds)
                    -nativeTargetTimeAt(clock,evidence->bodyBegin-original.sourceOffsetSeconds);
                if(bodyLength+requested*(gEnd-gStart)>1.e-6)sustain=std::move(evidence);
            }
        }
        const auto zones=nativeSustainSegmentsFor(row,sustain);
        struct Zone {double from,to,weight;};std::vector<Zone> placed;double total=0;
        // Keep the existing source-evidence/author-zone policy. An arbitrary bell
        // warp is not a measured stable body and is not evidence of Melodyne's
        // behaviour; changing this clock requires separate audio/F0 validation.
        for(const auto& zone:zones)
        {
            const auto a=juce::jlimit(from,to,nativeTargetTimeAt(clock,row.regionStartSeconds+zone.sourceStartSeconds-original.sourceOffsetSeconds));
            const auto b=juce::jlimit(from,to,nativeTargetTimeAt(clock,row.regionStartSeconds+zone.sourceEndSeconds-original.sourceOffsetSeconds));
            if(b<=a+1.e-12)continue;
            const auto weight=(zone.role==NativeSegmentRole::vowel||zone.role==NativeSegmentRole::transition)&&zone.stretchable&&std::isfinite(zone.stretchWeight)
                ?(b-a)*std::max(0.0,zone.stretchWeight):0.0;
            placed.push_back({a,b,weight});total+=weight;
        }
        if(total<=1.e-12)
        {
            if(!connectedSeams)return NativeNoteMovePlan{original,0};
            // A connected fragment must not become immovable merely because
            // all of its inferred zones are fixed/unknown. Keep source markers
            // intact and warp this complete positive interval as one unit.
            placed={{from,to,to-from}};total=to-from;
        }
        double progress=0;
        for(const auto& zone:placed)
        {
            edges.push_back({zone.from,gStart+(gEnd-gStart)*progress/total});
            progress+=zone.weight;
            edges.push_back({zone.to,gStart+(gEnd-gStart)*progress/total});
        }
    }
    }
    double delta=0;
    {
    NativePlanMoveLap knotsLap(planTrace,planTrace.lKnots);
    std::stable_sort(edges.begin(),edges.end(),[](const auto& a,const auto& b){return a.time<b.time;});
    std::vector<Boundary> knots;
    for(const auto& edge:edges)
        if(!knots.empty()&&std::abs(knots.back().time-edge.time)<1.e-9)knots.back().coefficient=edge.coefficient;
        else knots.push_back(edge);
    edges=std::move(knots);
    double low = -std::numeric_limits<double>::infinity(), high = -low;
    for (const auto& edge : edges)
        if (edge.coefficient>1.e-12) low = std::max(low, (-original.startSeconds-edge.time)/edge.coefficient);
    for (std::size_t i = 1; i < edges.size(); ++i)
    {
        const auto length = edges[i].time - edges[i-1].time;
        // Only the temporary linked editor clock can collapse an empty
        // inter-child gap. Real source clocks must stay strictly increasing.
        const bool emptyGap=linkedOwner && (edit==NativeNoteTimeEdit::leftEdge||edit==NativeNoteTimeEdit::rightEdge)
            && edges[i].coefficient!=edges[i-1].coefficient
            && std::none_of(linkedOwner->parts.begin(),linkedOwner->parts.end(),[&](const auto& c){
                const auto from=c.startSeconds+c.audioStartSeconds;
                return from<edges[i].time-1.e-9 && from+c.audioLength()>edges[i-1].time+1.e-9;
            })
            && std::none_of(original.notes.begin(),original.notes.end(),[&](const auto& n){
                return n.startSeconds<edges[i].time-1.e-9 && n.startSeconds+n.durationSeconds>edges[i-1].time+1.e-9;
            });
        const auto minimum = emptyGap?0.:std::min(1.e-6, length);
        const auto slope = edges[i].coefficient - edges[i-1].coefficient;
        if (slope > 1.e-12) low = std::max(low, (minimum-length)/slope);
        if (slope < -1.e-12) high = std::min(high, (length-minimum)/-slope);
    }
    // Preserve the existing minimum musical note length independently of the
    // much finer source-zone/clock breakpoints introduced above.
    for(const auto& note:original.notes)
    {
        const auto slope=endpointCoefficient(note.startSeconds+note.durationSeconds)-endpointCoefficient(note.startSeconds);
        const auto minimum=std::min(.01,note.durationSeconds);
        if(slope>1.e-12)low=std::max(low,(minimum-note.durationSeconds)/slope);
        if(slope< -1.e-12)high=std::min(high,(note.durationSeconds-minimum)/-slope);
    }
    if(low>high){moveLog("move-reject low>high");return {};}
    delta=juce::jlimit(low, high, requested);
    }
    // Almost every note in a long linked clip is outside the displaced
    // interval. Its map is exactly identity, including its dense F0 frames.
    const auto firstMoving=std::find_if(edges.begin(),edges.end(),[](const auto& e){return e.coefficient!=0.;});
    const auto lastMoving=std::find_if(edges.rbegin(),edges.rend(),[](const auto& e){return e.coefficient!=0.;});
    const double warpFrom=firstMoving==edges.begin()?-std::numeric_limits<double>::infinity():std::prev(firstMoving)->time;
    const double warpTo=lastMoving==edges.rbegin()?std::numeric_limits<double>::infinity():std::prev(lastMoving)->time;
    const auto warp = [&](double time)
    {
        if(time<warpFrom||time>warpTo)return time;
        const auto next = std::upper_bound(edges.begin(), edges.end(), time,
            [](double t, const auto& edge) { return t < edge.time; });
        if (next == edges.begin()) return time + edges.front().coefficient*delta;
        if (next == edges.end()) return time + edges.back().coefficient*delta;
        const auto& prev = *(next-1);
        const auto amount = (time-prev.time)/(next->time-prev.time);
        return time + delta * (prev.coefficient*(1-amount) + next->coefficient*amount);
    };
    auto result = original;
    const auto audioStart = warp(original.audioStartSeconds);
    const auto audioEnd = warp(original.audioStartSeconds + original.audioLength());
    const auto rigid = std::all_of(edges.begin(), edges.end(), [](const auto& edge) { return std::abs(edge.coefficient-1.0)<1.e-9; });
    const auto origin = rigid ? delta : std::min(0.0, audioStart);
    result.startSeconds += origin;
    result.audioStartSeconds = audioStart - origin;
    result.audioDurationSeconds = audioEnd - audioStart;
    result.durationSeconds = std::max(.01, warp(original.durationSeconds) - origin);
    auto map = clock;
    for (const auto& edge : edges)
        if (edge.time >= original.audioStartSeconds - 1.0e-7
            && edge.time <= original.audioStartSeconds + original.audioLength() + 1.0e-7)
            map.push_back({edge.time, nativeSourceTimeAt(clock, edge.time)});
    std::stable_sort(map.begin(), map.end(), [](const auto& a, const auto& b) { return a.targetSeconds < b.targetSeconds; });
    result.sourceTimeMap.clear();
    for (auto point : map)
    {
        point.targetSeconds = warp(point.targetSeconds) - origin;
        if (result.sourceTimeMap.empty() || point.targetSeconds > result.sourceTimeMap.back().targetSeconds + 1.0e-7
            || (linkedOwner&&point.sourceSeconds>result.sourceTimeMap.back().sourceSeconds+1.e-7))
            result.sourceTimeMap.push_back(point);
    }
    const bool changesRelativeTime=std::abs(delta)>1.e-12&&std::any_of(edges.begin(),edges.end(),
        [&](const auto& edge){return std::abs(edge.coefficient-edges.front().coefficient)>1.e-12;});
    std::map<juce::String,std::vector<PitchCurveEditPoint>> naturalContext;
    const std::map<juce::String,std::vector<PitchCurveEditPoint>>* naturalSlices=&naturalContext;
    const auto sharedBegin=nativePlanMoveNowSeconds();
    const auto naturalBegin=nativePlanMoveNowSeconds();
    const bool validateNatural=!changesRelativeTime;
    bool naturalServed = false;
    if(naturalMemo!=nullptr&&!validateNatural&&naturalMemo->valid
        &&naturalMemo->noteCount==original.notes.size()
        &&naturalMemo->startSeconds==original.startSeconds
        &&naturalMemo->durationSeconds==original.durationSeconds)
    {
        naturalServed=true;++naturalMemo->hits;
        if(naturalMemo->rejected){moveLog("move-reject shared-natural");return {};}
        naturalSlices=naturalMemo->slices.get();
    }
    if(!naturalServed)
    {
        if(!prepareNativeSharedNaturalWarp(original,*authoringLines,naturalContext,validateNatural)){moveLog("move-reject shared-natural");return {};}
        if(naturalMemo!=nullptr&&!validateNatural)
        {
            ++naturalMemo->misses;
            naturalMemo->valid=true;naturalMemo->rejected=false;
            naturalMemo->noteCount=original.notes.size();
            naturalMemo->startSeconds=original.startSeconds;
            naturalMemo->durationSeconds=original.durationSeconds;
            naturalMemo->slices=std::make_shared<NativeNaturalWarpSlices>(naturalContext);
        }
    }
    if(planTrace.enabled){planTrace.lNatural+=nativePlanMoveNowSeconds()-naturalBegin;planTrace.naturalNotes+=static_cast<int>(naturalSlices->size());}
    const auto envBegin=nativePlanMoveNowSeconds();
    auto envelopeData=naturalMemo?naturalMemo->envelopes:nullptr;
    if(!envelopeData)
    {
        TrackData envelopeTrack;envelopeTrack.pitchAlgorithm=PitchAlgorithm::world;envelopeTrack.clips.push_back(original);
        envelopeData=std::make_shared<const NativeSharedEnvelopes>(nativeSharedEnvelopes(envelopeTrack));
        if(naturalMemo)naturalMemo->envelopes=envelopeData;
    }
    const auto& sharedEnvelopes=*envelopeData;
    if(planTrace.enabled)planTrace.lEnv+=nativePlanMoveNowSeconds()-envBegin;
    if(planTrace.enabled)planTrace.lShared+=nativePlanMoveNowSeconds()-sharedBegin;
    const auto warpLoopBegin=nativePlanMoveNowSeconds();
    // Slope changes belong to the common clock, not to individual envelopes.
    std::vector<double> envelopeSplits;
    const auto slope=[&](std::size_t a,std::size_t b)
    {return (warp(edges[b].time)-warp(edges[a].time))/(edges[b].time-edges[a].time);};
    for(std::size_t i=1;i+1<edges.size();++i)
        if(!(std::abs(slope(i-1,i)-slope(i,i+1))<1.e-9))envelopeSplits.push_back(edges[i].time);
    for (auto& note : result.notes)
    {
        // Fragment endpoints may only be storage cuts in one shared fade.
        // Materialize what was actually heard before warping the local slice.
        const auto shared=sharedEnvelopes.find(note.id);
        const auto defaultLevel=scaledEnvelopeGainDb(0,note.amplitudeEnvelopeBasePercent/100.0);
        if(shared!=sharedEnvelopes.end() && (!note.amplitudeEnvelope.empty()
            ||std::any_of(shared->second.points->begin(),shared->second.points->end(),
                [&](const auto& p){return std::abs(p.gainDb-defaultLevel)>1.e-6;})))
            {if(planTrace.enabled)++planTrace.envHits;materializeNativeSharedEnvelope(note,sharedEnvelopes);}
        bindNativeNoteSource(note, original, &clock);
        const auto start = warp(note.startSeconds);
        const auto duration = warp(note.startSeconds + note.durationSeconds) - start;
        const auto ratio = note.durationSeconds>1.e-9 ? duration/note.durationSeconds : 1.0;
        // Shared pitch/envelope handles can live outside this fragment. They
        // follow the recording's common clock, not this note's length ratio:
        // a handle in a rigidly moving neighbour must not be stretched twice.
        const auto local = [&](double t) { return warp(note.startSeconds + t) - start; };
        const auto noteWarpBegin=nativePlanMoveNowSeconds();
        if(changesRelativeTime)
        {
            if(const auto context=naturalSlices->find(note.id);context!=naturalSlices->end())note.pitchControlPoints=context->second;
            if(moveTrace.isNotEmpty())moveLog("move-warp-start note="+note.id+" dur="+juce::String(note.durationSeconds,4));
            // Only this note's own span may warp its own data. A corner outside
            // it belongs to a neighbouring note on the same shared line; passing
            // it here asked the contour to warp past its last sample and the
            // monotonic check rejected the whole move (a short note above a long
            // recording edge could not be stretched at all).
            std::vector<double> localCorners;
            auto edge=std::partition_point(edges.begin(),edges.end(),[&](const auto& e){return e.time-note.startSeconds< -1.e-9;});
            for(;edge!=edges.end()&&edge->time-note.startSeconds<=note.durationSeconds+1.e-9;++edge)
                localCorners.push_back(edge->time-note.startSeconds);
            if(localCorners.empty())localCorners={0.0};
            if(localCorners.back()<note.durationSeconds-1.e-9)localCorners.push_back(note.durationSeconds);
            if(!NativeF0Curve::warp(note.sourceF0,note.durationSeconds,localCorners,local))return {};
            // Even an identity warp may insert boundary knots. Cache its
            // exact result, never the unprocessed source. Check overhanging
            // controls as well as the note body and all interpolation cuts.
            NativeSharedNaturalMemo::StationaryCurves* fixed=nullptr;
            if(naturalMemo&&naturalMemo->linkedProxy.get()==&original&&original.notes.size()>64
                &&(note.startSeconds+note.durationSeconds<warpFrom||note.startSeconds>warpTo))
            {
                const bool left=note.startSeconds<warpFrom;
                const auto outside=[&](double t){const auto a=note.startSeconds+t;return left?a<warpFrom:a>warpTo;};
                const auto clear=[&](const auto& v){return v.empty()||(outside(v.front().timeSeconds)&&outside(v.back().timeSeconds));};
                if(clear(note.pitchControlPoints)&&clear(note.diffSingerPitchReference)&&clear(note.diffSingerPitchOffset)
                    &&clear(note.contour)&&outside(localCorners.front())&&outside(localCorners.back()))
                    fixed=&naturalMemo->stationary[note.id];
            }
            if(fixed&&fixed->corners==localCorners)
            {
                note.pitchControlPoints=fixed->controls;note.diffSingerPitchReference=fixed->reference;
                note.diffSingerPitchOffset=fixed->offset;note.contour=fixed->contour;
            }
            else
            {
            std::vector<PitchCurveEditPoint> warpedControls,warpedReference,warpedOffset;
            std::vector<PitchPoint> warpedContour;
            juce::String cs;if(moveTrace.isNotEmpty())for(const auto c:localCorners)cs+=" "+juce::String(c,4);
            if(!warpNativePitchCurveExact(note.pitchControlPoints,localCorners,local,warpedControls)){moveLog("move-fail controls"+cs);return {};}
            if(!warpNativePitchCurveExact(note.diffSingerPitchReference,localCorners,local,warpedReference)){moveLog("move-fail reference"+cs);return {};}
            if(!warpNativePitchCurveExact(note.diffSingerPitchOffset,localCorners,local,warpedOffset)){moveLog("move-fail offset"+cs);return {};}
            if(!warpNativeSourceContourExact(note,localCorners,local,warpedContour)){moveLog("move-fail contour"+cs);return {};}
            note.pitchControlPoints=std::move(warpedControls);note.diffSingerPitchReference=std::move(warpedReference);
            note.diffSingerPitchOffset=std::move(warpedOffset);note.contour=std::move(warpedContour);if(moveTrace.isNotEmpty())moveLog("move-warp-ok note="+note.id);
            if(fixed)*fixed={std::move(localCorners),note.pitchControlPoints,note.diffSingerPitchReference,note.diffSingerPitchOffset,note.contour};
            }
        }
        if(planTrace.enabled)planTrace.lCorners+=nativePlanMoveNowSeconds()-noteWarpBegin;
        for (auto& curve : note.utauFlagCurves) for (auto& point : curve.points) point.timeSeconds = local(point.timeSeconds);
        // A linear envelope may cross a change in warp slope without having a
        // handle there. Split that run before warping, retaining its level on
        // both sides instead of spreading the fade across the wrong material.
        const auto envelope = note.amplitudeEnvelope;
        if(envelope.size()>1)for(const auto split:envelopeSplits)
        {
            const auto t=split-note.startSeconds;
            const auto right=std::upper_bound(envelope.begin(),envelope.end(),t,
                [](double time,const auto& p){return time<p.timeSeconds;});
            const auto existing=std::find_if(note.amplitudeEnvelope.begin(),note.amplitudeEnvelope.end(),
                [&](const auto& p){return std::abs(p.timeSeconds-t)<1.e-7;});
            if(existing!=note.amplitudeEnvelope.end()){existing->nativeSeamAnchor=true;continue;}
            if(right==envelope.begin()||right==envelope.end())continue;
            note.amplitudeEnvelope.push_back({t,nativeEnvelopeDbAt(envelope,t),std::prev(right)->linearToNext,true});
        }
        std::stable_sort(note.amplitudeEnvelope.begin(),note.amplitudeEnvelope.end(),
            [](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
        for (auto& point : note.amplitudeEnvelope) point.timeSeconds = local(point.timeSeconds);
        for (auto& marker : note.sibilantMarkers) marker = local(marker);
        note.vibratoReferenceDurationSeconds *= ratio;
        note.vibratoTimeOffsetSeconds *= ratio;
        note.consonantSeconds = local(note.consonantSeconds);
        note.startSeconds = start - origin; note.durationSeconds = duration;
        if (selected(note))
        {
            note.midiNote = juce::jlimit(0.f, 127.f, note.midiNote + pitch);
            for (auto& point : note.pitchControlPoints) point.targetMidi = juce::jlimit(0.f,127.f,point.targetMidi + pitch);
        }
        result.durationSeconds = std::max(result.durationSeconds, note.startSeconds + note.durationSeconds);
    }
    if(planTrace.enabled)planTrace.lWarp+=nativePlanMoveNowSeconds()-warpLoopBegin;
    const auto gainTime = [&](auto& points) { for (auto& point : points) point.timeSeconds = warp(point.timeSeconds) - origin; };
    for(auto& point:result.nativeTrimClock)point.targetSeconds=warp(point.targetSeconds)-origin;
    gainTime(result.gainEnvelope);
    for (auto& layer : result.inheritedGainEnvelopes) gainTime(layer);
    return NativeNoteMovePlan { std::move(result), delta };
}
}
