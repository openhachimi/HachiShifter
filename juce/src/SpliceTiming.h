#pragma once
#include "NativeSourceTimeMap.h"
namespace hachi::splice
{
// In physical-owner target time. P and the consonant are rigid; a VC's
// designated middle terminates its vowel. Never invent a vowel in C-only media.
inline juce::Range<double> vowelBody(const ClipData& owner,const NoteData& note,double localStart,
                                     const std::vector<SourceTimePoint>& clock)
{
    if(clock.size()<2)return {};
    // A score-only placeholder has no sampled consonant to time-stretch.
    // Legacy estimated markers may place P at its very end.
    if(owner.sourceFile==juce::File{}&&note.materialAudioId.isEmpty()&&!note.nativeScoreMaterialAligned)
        return {localStart,localStart+note.durationSeconds};
    const auto time=[&](double s){return nativeTargetTimeAt(clock,s-owner.sourceOffsetSeconds);};
    const auto sourceStart=note.nativeSourceStartSeconds>=0?note.nativeSourceStartSeconds:
        owner.sourceOffsetSeconds+nativeSourceTimeAt(clock,localStart);
    double lo=localStart+std::max(0.,note.consonantSeconds),hi=localStart+note.durationSeconds;
    if(!note.nativeScoreMaterialAligned&&(note.utauPreutteranceOverrideEnabled||note.utauPreutteranceSeconds>0.))
        lo=std::max(lo,time((note.materialSourceStartSeconds>=0?note.materialSourceStartSeconds:sourceStart)+note.utauPreutteranceSeconds));
    else if(!note.nativeScoreMaterialAligned&&!note.nativeSegments.empty()&&!note.nativeTransition)
    {
        const auto first=std::min_element(note.nativeSegments.begin(),note.nativeSegments.end(),[](const auto& a,const auto& b){return a.alignmentSeconds<b.alignmentSeconds;});
        lo=std::max(lo,time(sourceStart+first->alignmentSeconds));
    }
    if(note.nativeTransition)hi=std::min(hi,time(note.nativeTransition->boundarySourceSeconds));
    if(note.nativeSegments.empty())return {lo,std::max(lo,hi)};
    juce::Range<double> best;
    for(const auto& z:note.nativeSegments)
    {
        if(!z.stretchable||z.stretchWeight<=0.||!(z.role==NativeSegmentRole::vowel||(z.role==NativeSegmentRole::transition&&note.nativeTransition)))continue;
        const auto a=std::max(lo,time(sourceStart+z.sourceStartSeconds)),b=std::min(hi,time(sourceStart+z.sourceEndSeconds));
        if(b-a>best.getLength())best={a,b};
    }
    return best;
}
inline double warpVowel(double time,double from,double to,double delta)
{
    return time<=from?time:time>=to?time+delta:time+delta*(time-from)/(to-from);
}
}
