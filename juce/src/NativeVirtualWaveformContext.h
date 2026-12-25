#pragma once
#include "NativeVirtualGroupPlan.h"
#include <cmath>
namespace hachi
{
// HACHI_VIRTUAL_PEER_IDENTITY_TRANSLATION=0 restores the historic absolute peer
// bytes exactly; unset (or any other value) writes the translation-invariant form.
inline bool nativeVirtualPeerIdentityTranslation()
{
    static const bool enabled=juce::SystemStats::getEnvironmentVariable(
        "HACHI_VIRTUAL_PEER_IDENTITY_TRANSLATION",{}).trim()!="0";
    return enabled;
}
// `time` in the peer key's own frame: unchanged on the historic path, otherwise
// the quantised distance from the group anchor. 1 us is 1/21 of one sample at
// 48 kHz, so no audible edit can hide inside one step, and two different
// absolute origins of the same layout quantise to the same bits.
inline double nativeVirtualPeerRelativeSeconds(double time,double anchor)
{
    if(!nativeVirtualPeerIdentityTranslation())return time;
    return std::round((time-anchor)*1000000.0)/1000000.0;
}
// Serializes ONLY selected peers of this group. The parent/expanded render and
// read-only view representations therefore produce identical dependencies.
// No recursive hash/project clone.
//
// Identity frame: the historic form wrote ABSOLUTE target clocks, so sliding the
// group horizontally re-keyed every peer and discarded already rendered audio.
// What the peers can supply at a given source offset does not depend on where the
// group sits, so the invariant form writes each target time as its distance from
// the group's own anchor (the earliest note start the group owns -- the anchor
// itself is NEVER written, so it cannot leak an absolute position and two groups
// with the same relative layout stay distinguishable by the caller's group id).
// Source-domain values, durations and every note field stay byte-identical.
template<class WriteNote>
inline void writeNativeVirtualWaveformPeers(juce::MemoryOutputStream& stream,const TrackData& track,
    const NativeVirtualGroup& group,WriteNote&& writeNote)
{
    stream.writeString(nativeVirtualPeerIdentityTranslation()
        ?"virtual-peer-context-v2-group-relative":"virtual-peer-context-v1");
    stream.writeString("virtual-single-target-v1");
    // The anchor is the earliest ABSOLUTE target start among the peers this group
    // actually serialises, resolved by the SAME lookup the write loop below uses
    // (a note whose part does not exist writes nothing, so it must not move the
    // anchor). A group that resolves no peer writes no time at all, so its anchor
    // cannot matter; a group that owns peers in several clips resolves each one
    // against one common origin, so moving a single peer still changes the bytes.
    const auto resolveOwner=[](const ClipData& parent,const NoteData& note)->const ClipData*
    {
        const ClipData* owner=parent.parts.empty()?&parent:nullptr;
        for(const auto& part:parent.parts)if(part.id==note.clipPartId)owner=&part;
        return owner;
    };
    // One resolution pass, in exactly the order the historic loop wrote: id by id,
    // then clips in track order, then notes in clip order. The anchor needs it
    // before the first byte is written, so resolve once instead of scanning twice.
    struct PeerOwner {const ClipData* parent;const NoteData* note;const ClipData* owner;};
    std::vector<PeerOwner> resolved;
    double anchor=0.0;
    for(const auto& id:group.orderedNoteIds)
        for(const auto& parent:track.clips)
            for(const auto& original:parent.notes)
                if(original.id==id)
                {
                    const ClipData* owner=resolveOwner(parent,original);
                    if(!owner)continue; // writes nothing, so it cannot move the anchor
                    resolved.push_back({&parent,&original,owner});
                    const auto start=parent.startSeconds+original.startSeconds;
                    if(resolved.size()==1||start<anchor)anchor=start;
                }
    std::size_t next=0;
    for(const auto& id:group.orderedNoteIds)
    {
        stream.writeString(id);bool found=false;
        for(;next<resolved.size()&&resolved[next].note->id==id;++next)
        {
            const auto& parent=*resolved[next].parent;
            const auto& original=*resolved[next].note;
            const ClipData* owner=resolved[next].owner;
            found=true;
            const auto offset=parent.parts.empty()?0.:owner->startSeconds;
            const auto origin=parent.startSeconds+offset;
            stream.writeString(owner->sourceFile.getFullPathName());
            stream.writeInt64(owner->sourceFile.getSize());stream.writeInt64(owner->sourceFile.getLastModificationTime().toMilliseconds());
            stream.writeDouble(owner->sourceOffsetSeconds);stream.writeDouble(owner->sourceDurationSeconds);
            stream.writeDouble(nativeVirtualPeerRelativeSeconds(origin+owner->audioStartSeconds,anchor));
            stream.writeDouble(owner->audioLength());
            std::vector<SourceTimePoint> clock;
            if(parent.parts.empty())clock=nativeClipClock(*owner);
            else
            {
                auto clockOwner=*owner;clockOwner.notes.clear();
                for(auto note:parent.notes)if(note.clipPartId==owner->id){note.startSeconds-=offset;clockOwner.notes.push_back(std::move(note));}
                clock=nativeClipClock(clockOwner);
            }
            stream.writeInt(int(clock.size()));
            for(const auto& point:clock)
            {
                stream.writeDouble(nativeVirtualPeerRelativeSeconds(origin+point.targetSeconds,anchor));
                stream.writeDouble(owner->sourceOffsetSeconds+point.sourceSeconds);
            }
            stream.writeInt(int(original.pronunciationKind));stream.writeBool(original.nativeTransition.has_value());
            if(original.nativeTransition){stream.writeInt(original.nativeTransition->version);stream.writeDouble(original.nativeTransition->boundarySourceSeconds);}
            // The note's start is written by writeNoteRenderFields as
            // note.startSeconds + origin, so the origin must carry the relative
            // frame too or the peer's own position would stay absolute.
            writeNote(stream,original,nativeVirtualPeerRelativeSeconds(parent.startSeconds,anchor));
        }
        stream.writeBool(found);
    }
    for(const auto* proof:nativeVirtualSplitProofs(group))
    {
        stream.writeString(proof->logicalId);stream.writeString(proof->frontNoteId);stream.writeString(proof->backNoteId);
        stream.writeString(proof->sourceObjectIdentity);stream.writeString(proof->frontElementIdentity);stream.writeString(proof->backElementIdentity);
        stream.writeBool(proof->joinsPitches);stream.writeBool(proof->joinsAmplitudes);stream.writeBool(proof->joinsPhases);stream.writeBool(proof->transitionIdentified);
    }
}
}
