#pragma once
#include "NativeTrimSource.h"
#include "NativeSharedEnvelope.h"

namespace hachi
{
// A corrected source F0 is stored in normalised note time. Rebase each
// half separately so a join cannot stretch one correction over its neighbour.
inline bool joinNativeSourcePitch(const NoteData& first,const NoteData& second,NoteData& merged)
{
    if(!first.sourceF0&&!second.sourceF0)return true;
    if(!(first.durationSeconds>0 && second.durationSeconds>0 && merged.durationSeconds>0))return false;
    NativeF0Curve curve;
    curve.mode=first.sourceF0&&second.sourceF0&&first.sourceF0->mode==second.sourceF0->mode
        ?first.sourceF0->mode:NativeF0Mode::manual;
    curve.wasUnpitched=first.sourceF0&&first.sourceF0->wasUnpitched&&second.sourceF0&&second.sourceF0->wasUnpitched;
    const double split=first.durationSeconds/merged.durationSeconds;
    const auto add=[&](double x,float pitch){
        if(!curve.points.empty()&&x<=curve.points.back().x)return;
        curve.points.push_back({x,pitch});
    };
    for(const auto* note:{&first,&second})
    {
        const auto start=note==&first?0.:split;
        const auto end=note==&first?std::nextafter(split,0.):1.;
        if(note->sourceF0)
        {
            for(const auto& k:note->sourceF0->points)
                add(std::clamp(start+k.x*(end-start),start,end),k.midi);
        }
        else
        {
            const auto centre=note->sourceMidiCenter>=0?note->sourceMidiCenter:note->midiNote;
            const auto midi=[&](const auto& point){return point.voiced?std::clamp(centre+point.relativeCents*.01f,0.f,127.f):0.f;};
            add(start,note->contour.empty()?centre:midi(note->contour.front()));
            for(const auto& p:note->contour)if(p.timeSeconds>0&&p.timeSeconds<note->durationSeconds)
                add(start+(end-start)*p.timeSeconds/note->durationSeconds,midi(p));
            add(end,note->contour.empty()?centre:midi(note->contour.back()));
        }
    }
    if(!curve.valid())return false;
    merged.sourceF0=std::make_shared<const NativeF0Curve>(std::move(curve));
    return true;
}

// Keep only [from, to] of a note's curve, in note time.
inline bool cropNativeNotePitch(NoteData& note,double from,double to)
{
    std::vector<PitchCurveEditPoint> kept;
    if(!sliceNativePitchCurve(note.pitchControlPoints,from,to,kept)||kept.empty())
    {
        kept={{0.,evaluatePitchCurve(note.pitchControlPoints,from),PitchCurveShape::linear}};
        for(auto p:note.pitchControlPoints)if(p.timeSeconds>from+1.e-6&&p.timeSeconds<to-1.e-6){p.timeSeconds-=from;kept.push_back(p);}
        kept.push_back({to-from,evaluatePitchCurve(note.pitchControlPoints,to),PitchCurveShape::linear});
    }
    for(auto& p:kept)p.timeSeconds+=from;
    note.pitchControlPoints=std::move(kept);return true;
}

// Joining two pieces used to store the pitch line of the whole track in the
// joined note, which then fought with every other note's own pitch. A curve
// the user drew past the note carries pitchSupportAuthored and is left alone.
inline bool repairJoinedTrackPitch(TrackData& track)
{
    if(!trackShowsAllNativeRegions(track))return false;
    bool changed=false;
    for(auto& clip:track.clips)for(auto& note:clip.notes)
    {
        const auto& points=note.pitchControlPoints;
        if(note.pitchSupportAuthored||points.size()<34||note.durationSeconds<=0)continue;
        const auto outside=std::count_if(points.begin(),points.end(),[&](const auto& p){return p.timeSeconds< -1.e-6||p.timeSeconds>note.durationSeconds+1.e-6;});
        if(outside<32)continue;
        const auto start=clip.startSeconds+note.startSeconds,end=start+note.durationSeconds;
        const auto first=start+points.front().timeSeconds,last=start+points.back().timeSeconds;
        bool foreign=false;
        for(const auto& c:track.clips)for(const auto& n:c.notes)if(n.id!=note.id)
        {
            const auto a=c.startSeconds+n.startSeconds,b=a+n.durationSeconds;
            foreign|=(b<=start+1.e-4&&a>=first-1.e-4)||(a>=end-1.e-4&&b<=last+1.e-4);
        }
        if(foreign)changed|=cropNativeNotePitch(note,0.,note.durationSeconds);
    }
    return changed;
}

// Joining a seam is different from the lyric-less, flat UTAU note merge.
// The recording, its warp and its acoustic contour remain authoritative.
inline std::optional<ClipData> planNativeNoteJoin(const TrackData& track,const ClipData& original,
    const juce::String& firstId,const juce::String& secondId)
{
    if(!trackShowsAllNativeRegions(track)||firstId==secondId)return {};
    auto first=std::find_if(original.notes.begin(),original.notes.end(),[&](const auto& n){return n.id==firstId;});
    auto second=std::find_if(original.notes.begin(),original.notes.end(),[&](const auto& n){return n.id==secondId;});
    if(first==original.notes.end()||second==original.notes.end())return {};
    if(first->startSeconds>second->startSeconds)std::swap(first,second);
    const auto seam=first->startSeconds+first->durationSeconds;
    if(std::abs(seam-second->startSeconds)>1.e-7)return {};
    for(const auto& n:original.notes)if(n.id!=first->id&&n.id!=second->id
        &&n.startSeconds<second->startSeconds+second->durationSeconds-1.e-7
        &&n.startSeconds+n.durationSeconds>first->startSeconds+1.e-7)return {};
    // Reconstruct only the proven former join for this removal. Never alter
    // the live track or other hard boundaries while computing the plan.
    const auto lines=[&]{
        if(first->originallySoftNextNoteId!=second->id||second->originallySoftPreviousNoteId!=first->id
            ||first->connectedToNext||second->connectedToPrevious)return sharedPitchLines(track);
        auto draft=track;
        for(auto& c:draft.clips)if(c.id==original.id)for(auto& n:c.notes){
            if(n.id==first->id)n.connectedToNext=true;
            if(n.id==second->id)n.connectedToPrevious=true;
        }
        return sharedPitchLines(draft);
    }();
    const auto* a=lines.memberFor(first->id);const auto* b=lines.memberFor(second->id);
    if(!a||!b||!a->nativeSharedCurve||a->line!=b->line)return {};
    auto sources=expandedClipParts(original);
    const auto owner=[&](const auto& id){return std::find_if(sources.begin(),sources.end(),[&](const auto& c){
        return std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==id;});});};
    auto left=owner(first->id),right=owner(second->id);if(left==sources.end()||right==sources.end())return {};
    // A seam between successive ranges of the same original recording can be
    // removed without baking audio or losing access to the hidden source file.
    if(left->sourceFile!=right->sourceFile||!left->sourceFile.existsAsFile())return {};
    const auto absolute=original.startSeconds+seam;
    const auto sourceLeft=left->sourceOffsetSeconds+nativeSourceTimeAt(nativeClipClock(*left),absolute-left->startSeconds);
    const auto sourceRight=right->sourceOffsetSeconds+nativeSourceTimeAt(nativeClipClock(*right),absolute-right->startSeconds);
    if(std::abs(sourceLeft-sourceRight)>1.e-6)return {};
    if(std::abs(first->formantSemitones-second->formantSemitones)>1.e-6
        ||std::abs(first->tension-second->tension)>1.e-6||std::abs(first->breath-second->breath)>1.e-6)return {};

    auto merged=*first;merged.durationSeconds=second->startSeconds+second->durationSeconds-first->startSeconds;
    if(first->label!=second->label)merged.label=first->label+second->label;
    merged.connectedToNext=second->connectedToNext;merged.utauAutoPitchTransition=false;
    if(!joinNativeSourcePitch(*first,*second,merged))return {};
    merged.pitchUserAuthored=first->pitchUserAuthored||second->pitchUserAuthored;
    merged.pitchSupportAuthored=first->pitchSupportAuthored||second->pitchSupportAuthored;
    merged.originallySoftNextNoteId=second->originallySoftNextNoteId;
    merged.sourceMidiCenter=first->sourceMidiCenter>=0?first->sourceMidiCenter:first->midiNote;
    merged.sourcePitchMeasured=first->sourcePitchMeasured&&second->sourcePitchMeasured;
    merged.modulation=merged.drift=1;merged.contour.clear();merged.pitchControlPoints.clear();
    const auto origin=original.startSeconds+first->startSeconds;
    const auto vibrato=first->vibratoEnabled||second->vibratoEnabled;
    for(const auto* n:{&*first,&*second})for(auto p:n->contour)
    {
        const auto local=p.timeSeconds;const auto sourceCentre=n->sourceMidiCenter>=0?n->sourceMidiCenter:n->midiNote;
        const auto target=a->renderSharedCurve?a->line->midiAt(original.startSeconds+n->startSeconds+local)
            :n->midiNote+renderedPitchCents(*n,p)/100;
        p.manualTargetCents=(target-merged.midiNote)*100+static_cast<float>(vibratoCentsAt(*n,local));p.hasManualTarget=true;
        p.relativeCents+=(sourceCentre-merged.sourceMidiCenter)*100;p.withoutVibratoCents+=(sourceCentre-merged.sourceMidiCenter)*100;
        p.timeSeconds+=n->startSeconds-first->startSeconds;
        if(n==&*second&&std::abs(local)<1.e-7)continue;
        merged.contour.push_back(p);
    }
    if(!vibrato)
    {
        for(const auto& piece:a->line->pieces)for(auto p:piece.points){p.timeSeconds-=origin;merged.pitchControlPoints.push_back(p);}
        // The line runs through every note in reach on this track. The joined
        // note takes the stretch of its two pieces, nothing of the others.
        double from=0.,to=merged.durationSeconds;
        for(const auto* n:{&*first,&*second})if(!n->pitchControlPoints.empty())
        {
            const auto shift=n->startSeconds-first->startSeconds;
            from=std::min(from,shift+n->pitchControlPoints.front().timeSeconds);to=std::max(to,shift+n->pitchControlPoints.back().timeSeconds);
        }
        if(!merged.pitchControlPoints.empty()&&(merged.pitchControlPoints.front().timeSeconds<from-1.e-6||merged.pitchControlPoints.back().timeSeconds>to+1.e-6))
            cropNativeNotePitch(merged,from,to);
    }
    merged.vibratoEnabled=false;merged.vibratoReferenceDurationSeconds=merged.vibratoTimeOffsetSeconds=0;
    merged.nativeSegments=first->nativeSegments;
    const auto sourceShift=sourceRight-(first->nativeSourceStartSeconds>=0?first->nativeSourceStartSeconds:
        left->sourceOffsetSeconds+nativeSourceTimeAt(nativeClipClock(*left),origin-left->startSeconds));
    for(auto segment:second->nativeSegments)
    {segment.sourceStartSeconds+=sourceShift;segment.sourceEndSeconds+=sourceShift;segment.alignmentSeconds+=sourceShift;merged.nativeSegments.push_back(std::move(segment));}
    merged.nativeSourceEndSeconds=second->nativeSourceEndSeconds;
    merged.sibilantMarkers=first->sibilantMarkers;for(auto t:second->sibilantMarkers)merged.sibilantMarkers.push_back(t+first->durationSeconds);

    const auto envelopes=nativeSharedEnvelopes(track);const auto envelope=envelopes.find(first->id);
    if(envelope==envelopes.end())return {};
    merged.amplitudeEnvelopeBasePercent=100;merged.nativeEnvelope={};merged.gain=1;
    const auto shaped=first->nativeEnvelope.mode!=0||second->nativeEnvelope.mode!=0
        ||std::abs(first->gain-1)>1.e-6||std::abs(second->gain-1)>1.e-6;
    merged.amplitudeEnvelope=envelope->second.relativePoints();
    if(shaped)
    {
        auto points=merged.amplitudeEnvelope;merged.amplitudeEnvelope.clear();
        for(auto p:points)if(p.timeSeconds<0||p.timeSeconds>merged.durationSeconds)merged.amplitudeEnvelope.push_back(p);
        const auto add=[&](double t){const auto& n=t<=first->durationSeconds+1.e-9?*first:*second;
            const auto local=t-(n.startSeconds-first->startSeconds);
            const auto gain=n.gain*backend::nativeEnvelopeGain(n.nativeEnvelope,juce::jlimit(0.0,n.durationSeconds,local),n.durationSeconds);
            const auto db=nativeEnvelopeDbAt(*envelope->second.points,origin+t)+juce::Decibels::gainToDecibels(gain,-120.f);
            merged.amplitudeEnvelope.push_back({t,db,true,true});};
        for(double t=0;t<merged.durationSeconds;t+=.001)add(t);add(merged.durationSeconds);
        std::stable_sort(merged.amplitudeEnvelope.begin(),merged.amplitudeEnvelope.end(),[](const auto& x,const auto& y){return x.timeSeconds<y.timeSeconds;});
    }
    auto result=original;rememberNativeTrimSources(result);
    for(auto& n:result.notes)if(n.id==merged.originallySoftNextNoteId&&n.originallySoftPreviousNoteId==second->id)
        n.originallySoftPreviousNoteId=first->id;
    if(left==right)
    {
        std::erase_if(result.notes,[&](const auto& n){return n.id==first->id||n.id==second->id;});result.notes.push_back(std::move(merged));
        std::stable_sort(result.notes.begin(),result.notes.end(),[](const auto& x,const auto& y){return x.startSeconds<y.startSeconds;});return result;
    }
    if(!original.nativeAudioLinked)return {};
    // Source ranges split into separate children still form one recording.
    // Keep their original warp breakpoints when consolidating their owner.
    if(std::abs(left->startSeconds+left->audioStartSeconds+left->audioLength()-right->startSeconds-right->audioStartSeconds)>1.e-7
        ||std::abs(left->sourceOffsetSeconds+left->sourceDurationSeconds-right->sourceOffsetSeconds)>1.e-6
        ||std::abs(left->gain-right->gain)>1.e-6||left->muted!=right->muted
        ||!left->gainEnvelope.empty()||!right->gainEnvelope.empty()
        ||!left->inheritedGainEnvelopes.empty()||!right->inheritedGainEnvelopes.empty()
        ||left->fadeOutSeconds>0||right->fadeInSeconds>0||left->crossfadeOutSeconds>0||right->crossfadeInSeconds>0)return {};
    rememberNativeTrimSource(*left);rememberNativeTrimSource(*right);auto joined=*left;
    joined.durationSeconds=right->startSeconds+right->durationSeconds-joined.startSeconds;
    joined.audioDurationSeconds=right->startSeconds+right->audioStartSeconds+right->audioLength()-joined.startSeconds-joined.audioStartSeconds;
    joined.sourceDurationSeconds=right->sourceOffsetSeconds+right->sourceDurationSeconds-joined.sourceOffsetSeconds;
    joined.fadeOutSeconds=right->fadeOutSeconds;joined.crossfadeOutSeconds=right->crossfadeOutSeconds;joined.sourceTimeMap.clear();
    for(const auto* c:{&*left,&*right})for(auto p:nativeClipClock(*c))
    {p.targetSeconds+=c->startSeconds-joined.startSeconds;p.sourceSeconds+=c->sourceOffsetSeconds-joined.sourceOffsetSeconds;
        if(!joined.sourceTimeMap.empty()&&std::abs(joined.sourceTimeMap.back().targetSeconds-p.targetSeconds)<1.e-7)joined.sourceTimeMap.back()=p;
        else joined.sourceTimeMap.push_back(p);}
    joined.nativeTrimClock.clear();
    for(const auto& p:left->nativeTrimClock)if(p.targetSeconds<left->audioStartSeconds-1.e-8)joined.nativeTrimClock.push_back(p);
    for(auto p:joined.sourceTimeMap){p.sourceSeconds+=joined.sourceOffsetSeconds;joined.nativeTrimClock.push_back(p);}
    for(auto p:right->nativeTrimClock)if(p.targetSeconds>right->audioStartSeconds+right->audioLength()+1.e-8)
    {p.targetSeconds+=right->startSeconds-joined.startSeconds;joined.nativeTrimClock.push_back(p);}
    if(right->nativeSourcePitchComplete){joined.nativeSourcePitch=right->nativeSourcePitch;joined.nativeSourcePitchComplete=true;}
    joined.notes.clear();
    for(const auto* c:{&*left,&*right})for(auto n:c->notes)if(n.id!=first->id&&n.id!=second->id)
    {n.startSeconds+=c->startSeconds-joined.startSeconds;joined.notes.push_back(std::move(n));}
    merged.startSeconds+=original.startSeconds-joined.startSeconds;merged.clipPartId.clear();joined.notes.push_back(std::move(merged));
    const auto leftId=left->id,rightId=right->id;std::vector<ClipData> kept;
    for(auto c:sources)if(c.id!=leftId&&c.id!=rightId)kept.push_back(std::move(c));kept.push_back(std::move(joined));
    result=kept.size()==1?std::move(kept.front()):assembledLinkedAudio(kept);result.id=original.id;
    result.nativeAudioLinked=!result.parts.empty();result.showNoteHints=original.showNoteHints;result.showNormalDisplay=original.showNormalDisplay;
    return result;
}
}
