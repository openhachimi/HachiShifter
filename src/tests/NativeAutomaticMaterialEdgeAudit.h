#pragma once
#include "../ProjectModel.h"
#include "../NativeVirtualGroupPlan.h"
#include "../NativeSourceReplacementPlan.h"
#include "../NativeNoteTiming.h"
#include "../NativeContextMaterialViews.h"
#include "../NativeCvvcSyllablePlan.h"
#include "../NativeScoreLyric.h"
#include <map>

namespace hachi
{
// Read-only regression oracle for the production automatic path, including cold
// ProjectModel snapshots. Counts EACH edge of EACH track; a nonzero group total
// is never accepted as evidence for another edge. No bank/source writes or DSP.
struct NativeAutomaticMaterialEdgeAudit
{
    std::size_t tracks=0,notes=0,continuous=0,bridged=0,containedBridges=0,pureVowelExceptions=0,missing=0,unbridged=0;
    struct MissingBridge { juce::String trackId, leftId, rightId; bool operator==(const MissingBridge&) const = default; };
    std::vector<MissingBridge> missingBridges, verifiedBridges;
    juce::StringArray diagnostics;
    bool ok() const {return missing==0&&unbridged==0;}
};
inline NativeAutomaticMaterialEdgeAudit auditNativeAutomaticMaterialEdges(const ProjectData& project)
{
    NativeAutomaticMaterialEdgeAudit out;
    struct Use {const NoteData* note=nullptr;const ClipData* parent=nullptr;const ClipData* owner=nullptr;double start=0;};
    const auto barrier=[](const juce::String& label)
    {for(const auto* word:{"rest","SP","AP","EP","GS","cl","sil","br"})if(label.trim().equalsIgnoreCase(word))return true;return false;};
    const auto physical=[](const ClipData* owner)
    {return owner&&owner->sourceFile!=juce::File{}&&!owner->sourceFile.hasFileExtension("ust;ustx;mid;midi");};
    std::map<juce::String,std::shared_ptr<const OttoMaterialIO::Document>> documents;
    const auto declaredPureVowel=[&](const Use& use)
    {
        const auto& n=*use.note;const auto manifest=OttoMaterialIO::findManifest(use.owner->sourceFile);if(manifest==juce::File{})return false;
        const auto key=manifest.getFullPathName();auto doc=documents.find(key);juce::String error;
        if(doc==documents.end()){const auto loaded=OttoMaterialIO::sharedDocument(manifest,error);if(!loaded)return false;doc=documents.emplace(key,loaded).first;}
        for(const auto& source:doc->second->audio)if(source.id==n.materialAudioId&&manifest.getParentDirectory().getChildFile(source.relativePath)==use.owner->sourceFile)
        {
            const auto row=std::find_if(source.rows.begin(),source.rows.end(),[&](const auto& r){return r.materialRegionId==n.materialRegionId;});if(row==source.rows.end())return false;
            juce::String canonical;
            return NativeContextMaterialViews::validatePureVowelSource(source,n.materialRegionId,n.materialBoundAlias,doc->second->sourceProvenance,canonical,error);
        }
        return false;
    };
    const auto typedBodyRoute=[&](const Use& bridge,const Use& right,juce::String& error)
    {
        const auto load=[&](const Use& use,std::shared_ptr<const OttoMaterialIO::Document>& doc,const OttoMaterialIO::Audio*& source)->bool
        {
            const auto manifest=OttoMaterialIO::findManifest(use.owner->sourceFile);if(manifest==juce::File{})return false;
            const auto key=manifest.getFullPathName();auto found=documents.find(key);if(found==documents.end())
            {const auto value=OttoMaterialIO::sharedDocument(manifest,error);if(!value)return false;found=documents.emplace(key,value).first;}doc=found->second;
            for(const auto& audio:doc->audio)if(audio.id==use.note->materialAudioId&&manifest.getParentDirectory().getChildFile(audio.relativePath)==use.owner->sourceFile){source=&audio;return true;}return false;
        };
        std::shared_ptr<const OttoMaterialIO::Document> doc,bridgeDoc;const OttoMaterialIO::Audio* source=nullptr;const OttoMaterialIO::Audio* cSource=nullptr;
        if(!load(right,doc,source))return false;juce::String targetC,targetV;
        if(bridge.note->nativeProvenance=="native-auto-cvvc-full-syllable-v1"||bridge.note->nativeProvenance=="native-auto-cvvc-full-syllable-v2")
        {
            if(!load(bridge,bridgeDoc,cSource))return false;
            NativeCvvcConsonantMap correspondence;
            const bool independent=bridge.note->nativeProvenance=="native-auto-cvvc-full-syllable-v2";
            if(independent)
            {
                if(!validateNativeIndependentCvvcPair(*cSource,bridge.note->materialRegionId,*source,right.note->materialRegionId,
                    bridgeDoc->sourceProvenance,doc->sourceProvenance,correspondence,error))return false;
            }
            else if(bridge.owner->sourceFile!=right.owner->sourceFile
                ||!validateNativeCvvcSyllablePair(*cSource,bridge.note->materialRegionId,*source,right.note->materialRegionId,doc->sourceProvenance,error))return false;
            const auto absoluteClock=[](const Use& use)
            {
                auto clock=nativeClipClock(*use.owner);const auto origin=use.parent->startSeconds+(use.parent->parts.empty()?0.:use.owner->startSeconds);
                for(auto& p:clock){p.targetSeconds+=origin;p.sourceSeconds+=use.owner->sourceOffsetSeconds;}return clock;
            };
            const auto* cv=native_cvvc_syllable_detail::row(*source,right.note->materialRegionId);
            if(!cv)return false;
            if(independent?!nativeCvvcClockCorresponds(absoluteClock(bridge),absoluteClock(right),correspondence,error)
                :!nativeCvvcSharedClockEqual(absoluteClock(bridge),absoluteClock(right),cv->regionStartSeconds,cv->alignmentSeconds,error))return false;
            auto local=*right.note;if(!right.parent->parts.empty())local.startSeconds-=right.owner->startSeconds;
            const auto actual=nativeNoteSourceTiming(local,*right.owner,nativeClipClock(*right.owner));
            if(std::abs(actual.regionStartSeconds-cv->regionStartSeconds)>1.e-8||std::abs(actual.alignmentSeconds-cv->alignmentSeconds)>1.e-8
                ||std::abs(actual.regionEndSeconds-cv->regionEndSeconds)>1.e-8)
            {error="Cold full-CV source was cropped or its P changed";return false;}
            const auto* vc=native_cvvc_syllable_detail::row(*cSource,bridge.note->materialRegionId);
            const auto bridgeClock=absoluteClock(bridge);
            if(!vc||std::abs(bridge.owner->sourceOffsetSeconds-vc->regionStartSeconds)>1.e-8
                ||std::abs(bridge.owner->sourceDurationSeconds-(vc->regionEndSeconds-vc->regionStartSeconds))>1.e-8
                ||nativeTargetTimeAt(bridgeClock,vc->nativeTransition->boundarySourceSeconds)-bridgeClock.front().targetSeconds<.004-1.e-8)
            {error="Cold full-syllable VC lost its real donor prefix or source support";return false;}
            return true;
        }
        // Legacy projects without a captured target dictionary retain their
        // existing geometry audit. New cross-body routes require this proof.
        if(!NativeContextMaterialViews::declaredScorePhones(doc->sourceProvenance,right.note->label,targetC,targetV,error)){error.clear();return true;}
        if(targetC.isEmpty())return true;juce::String vowel,origin;
        if(!NativeContextMaterialViews::validateBridgeVowelBodySource(*source,right.note->materialRegionId,doc->sourceProvenance,vowel,origin,error)||vowel!=targetV)return false;
        auto local=*right.note;if(!right.parent->parts.empty())local.startSeconds-=right.owner->startSeconds;
        const auto actual=nativeNoteSourceTiming(local,*right.owner,nativeClipClock(*right.owner));
        if(std::abs(actual.regionStartSeconds-actual.alignmentSeconds)>1.e-8||std::abs(actual.fixedDurationSeconds)>1.e-8)return false;
        if(!load(bridge,bridgeDoc,cSource)||!NativeContextMaterialViews::validateFullConsonantBridge(*cSource,bridge.note->materialRegionId,bridgeDoc->sourceProvenance,error))return false;
        const auto values=cSource->sourceAnnotation.getProperty("viewRows",{});
        if(const auto* descriptions=values.getArray())for(const auto& d:*descriptions)if(d.getProperty("rowId",{}).toString()==bridge.note->materialRegionId)
            return d.getProperty("consonant",{}).toString()==targetC;
        return false;
    };
    for(const auto& track:project.tracks)
    {
        if(!trackShowsAllNativeRegions(track))continue;
        ++out.tracks;std::vector<Use> uses;std::map<juce::String,Use> all;
        for(const auto& parent:track.clips)for(const auto& n:parent.notes)
        {
            const ClipData* owner=parent.parts.empty()?&parent:nullptr;
            for(const auto& p:parent.parts)if(p.id==n.clipPartId)owner=&p;
            Use use{&n,&parent,owner,parent.startSeconds+n.startSeconds};all.emplace(n.id,use);
            if(n.pronunciationKind==PronunciationKind::transition)continue;
            uses.push_back(use);if(!barrier(n.label)){++out.notes;if(!physical(owner)){++out.missing;out.diagnostics.add("Missing source ["+track.id+"]: "+n.id);}}
        }
        std::stable_sort(uses.begin(),uses.end(),[](const auto& a,const auto& b){return a.start==b.start?a.note->id<b.note->id:a.start<b.start;});
        for(std::size_t i=1;i<uses.size();++i)
        {
            const auto& left=uses[i-1];const auto& right=uses[i];const auto& l=*left.note;const auto& r=*right.note;
            if(std::abs(left.start+l.durationSeconds-right.start)>1.e-8||barrier(l.label)||barrier(r.label)||l.label.trim().endsWith(" R"))continue;
            if(!physical(left.owner)||!physical(right.owner))continue; // already explicitly counted missing
            const auto edge="["+track.id+"] "+l.id+" -> "+r.id;
            if(left.parent==right.parent&&left.owner==right.owner&&l.materialAudioId.isNotEmpty()
                &&l.materialAudioId==r.materialAudioId&&l.materialConnectedNextRegionId==r.materialRegionId)
            {
                auto a=l,b=r;if(!left.parent->parts.empty()){a.startSeconds-=left.owner->startSeconds;b.startSeconds-=right.owner->startSeconds;}
                const auto clock=nativeClipClock(*left.owner);
                auto ar=nativeNoteSourceTiming(a,*left.owner,clock),br=nativeNoteSourceTiming(b,*right.owner,clock);
                ar.materialAudioId=l.materialAudioId;br.materialAudioId=r.materialAudioId;
                ar.materialRegionId=l.materialRegionId;br.materialRegionId=r.materialRegionId;ar.connectedNextRegionId=r.materialRegionId;
                juce::String why;
                if(MaterialPronunciationCatalog::continuousRows({ar,br},l.materialRegionId,r.materialRegionId,why)){++out.continuous;continue;}
                ++out.unbridged;out.diagnostics.add("Broken partial-cut source clock "+edge+": "+why);continue;
            }
            bool routed=false,contained=false;
            for(const auto& group:project.nativeVirtualGroups)if(group.trackId==track.id&&group.enabled&&group.automaticallyCreated)
                for(std::size_t j=0;j+2<group.orderedNoteIds.size();++j)
                {
                    if(group.orderedNoteIds[j]!=l.id||group.orderedNoteIds[j+2]!=r.id)continue;
                    const auto bridge=all.find(group.orderedNoteIds[j+1]);
                    if(bridge==all.end()||!physical(bridge->second.owner)||bridge->second.note->pronunciationKind!=PronunciationKind::transition
                        ||!bridge->second.note->nativeTransition||bridge->second.note->materialAudioId.isEmpty()||bridge->second.note->materialRegionId.isEmpty())continue;
                    NativeVirtualConnectionPlan geometry;juce::String why;
                    if(resolveNativeVirtualGroup(track,group,geometry,why)&&nativeVirtualOwnersIndependentlyRenderable(track,geometry,why)&&typedBodyRoute(bridge->second,right,why))
                    {
                        bool realOverlap=true;
                        if(bridge->second.note->nativeProvenance=="native-auto-cvvc-full-syllable-v1"
                            ||bridge->second.note->nativeProvenance=="native-auto-cvvc-full-syllable-v2")
                        {
                            const auto h=std::find_if(geometry.handovers.begin(),geometry.handovers.end(),[&](const auto& h)
                                {return h.leftNoteId==bridge->first&&h.rightNoteId==r.id;});
                            const auto prefix=std::find_if(geometry.handovers.begin(),geometry.handovers.end(),[&](const auto& h)
                                {return h.leftNoteId==l.id&&h.rightNoteId==bridge->first;});
                            realOverlap=h!=geometry.handovers.end()&&h->to-h->from>=.001
                                &&prefix!=geometry.handovers.end()&&prefix->to-prefix->from>=.004-1.e-8;
                        }
                        if(realOverlap)
                        {
                            const auto member=[&](const juce::String& id){return std::find_if(geometry.members.begin(),geometry.members.end(),[&](const auto& m){return m.noteId==id;});};
                            const auto vc=member(bridge->first);
                            if(vc!=geometry.members.end())for(const auto& endpoint:{l.id,r.id})
                            {
                                const auto cv=member(endpoint);
                                if(cv!=geometry.members.end()&&vc->from>=cv->from-1.e-7&&vc->to<=cv->to+1.e-7)contained=true;
                            }
                        }
                        routed|=realOverlap;
                    }
                    else out.diagnostics.add("Invalid exact bridge group "+edge+": "+why);
                }
            if(routed){++out.bridged;out.verifiedBridges.push_back({track.id,l.id,r.id});if(contained)++out.containedBridges;continue;}
            const auto label=r.label.trim();
            const bool explicitV=isNativeVowelExtension(label)||label.endsWith(" R");
            if(!r.nativeUnpitched&&(explicitV||declaredPureVowel(right))&&!r.nativeSegments.empty()&&std::all_of(r.nativeSegments.begin(),r.nativeSegments.end(),[](const auto& s){return s.role==NativeSegmentRole::vowel;}))
            {++out.pureVowelExceptions;out.diagnostics.add("Explicit pure-V exception, no new C "+edge);continue;}
            ++out.unbridged;
            out.missingBridges.push_back({track.id, l.id, r.id});
            out.diagnostics.add("Missing exact real-VC virtual group "+edge);
        }
    }
    return out;
}
}
