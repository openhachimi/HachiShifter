#pragma once
#include "NativeSourceReplacementPlan.h"
#include "NativeVirtualConnectionPlan.h"
#include "NativeVirtualGroupPlan.h"
#include <map>

namespace hachi
{
// Read-only target-domain geometry/weight receipt, NOT a speech recognizer or
// listening acceptance. Reuses the clock budget and actual virtual contribution
// law; UV/whisper never becomes a missing note merely for lacking F0.
inline juce::var auditNativeTargetArticulation(const ProjectData& data)
{
    juce::Array<juce::var> rows;int normal=0,bound=0,missing=0,breaths=0,shortV=0,shortContribution=0,unknown=0;
    for(const auto& track:data.tracks)
    {
        if(!trackShowsAllNativeRegions(track)||track.scoreReferenceOnly)continue;
        std::map<juce::String,std::pair<std::shared_ptr<const NativeVirtualConnectionPlan>,std::size_t>> route;
        for(const auto& group:data.nativeVirtualGroups)if(group.enabled&&group.trackId==track.id)
        {
            NativeVirtualConnectionPlan plan;juce::String issue;
            if(!resolveNativeVirtualGroup(track,group,plan,issue))continue;
            auto shared=std::make_shared<const NativeVirtualConnectionPlan>(std::move(plan));
            for(std::size_t i=0;i<shared->members.size();++i)route.emplace(shared->members[i].noteId,std::make_pair(shared,i));
        }
        for(const auto& parent:track.clips)for(const auto& note:parent.notes)
        {
            if(note.pronunciationKind==PronunciationKind::transition)continue;
            if(note.pronunciationKind==PronunciationKind::breath||note.label.equalsIgnoreCase("br3")||note.label.equalsIgnoreCase("br2"))
            {++breaths;continue;}
            if(note.pronunciationKind!=PronunciationKind::normal||note.durationSeconds<=0)continue;
            ++normal;auto* row=new juce::DynamicObject;
            row->setProperty("track",track.name);row->setProperty("noteId",note.id);row->setProperty("label",note.label);
            const auto origin=parent.startSeconds+note.startSeconds;row->setProperty("start",origin);row->setProperty("duration",note.durationSeconds);
            const ClipData* owner=parent.parts.empty()?&parent:nullptr;
            for(const auto& part:parent.parts)if(part.id==note.clipPartId)owner=&part;
            if(!owner||owner->sourceFile==juce::File{}||note.materialAudioId.isEmpty()||note.materialRegionId.isEmpty())
            {++missing;row->setProperty("bound",false);row->setProperty("issue","No bound material source");rows.add(juce::var(row));continue;}
            ++bound;row->setProperty("bound",true);
            const auto ownerOrigin=parent.startSeconds+(owner==&parent?0.:owner->startSeconds);
            auto clock=nativeClipClock(*owner);
            for(auto& point:clock){point.targetSeconds+=ownerOrigin;point.sourceSeconds+=owner->sourceOffsetSeconds;}
            NativeScoreMaterialSource node;node.noteId=note.id;node.scoreStart=origin;node.scoreDuration=note.durationSeconds;
            node.row.regionStartSeconds=note.nativeSourceStartSeconds;node.row.regionEndSeconds=note.nativeSourceEndSeconds;
            node.row.alignmentSeconds=nativeSourceTimeAt(clock,origin);
            node.row.nativeUnpitched=note.nativeUnpitched;node.row.pronunciationKind=note.pronunciationKind;
            node.row.segments=note.nativeSegments;node.row.role=note.nativeRole;
            for(const auto& segment:node.row.segments)if(segment.role==NativeSegmentRole::consonant)
                node.row.fixedDurationSeconds=std::max(node.row.fixedDurationSeconds,segment.sourceEndSeconds);
            NativeScoreMaterialGroup actual;actual.clock=clock;
            const auto budget=nativeScoreArticulationBudget(node,actual);
            row->setProperty("known",budget.known);row->setProperty("supportMeasured",false);
            row->setProperty("targetVSeconds",budget.targetVSeconds);row->setProperty("longestTargetVSeconds",budget.longestTargetVSeconds);
            row->setProperty("requiredTargetVSeconds",budget.requiredTargetVSeconds);row->setProperty("shortfallSeconds",budget.shortfallSeconds);
            if(!budget.known)++unknown;else if(budget.shortfallSeconds>1.e-9)++shortV;
            double dominant=0,longest=0,run=0;
            const auto membership=route.find(note.id);
            for(double from=origin;from<origin+note.durationSeconds-1.e-9;)
            {
                const auto to=std::min(origin+note.durationSeconds,from+.0025),mid=(from+to)*.5;
                const auto source=nativeSourceTimeAt(clock,mid);
                const auto vowel=std::any_of(note.nativeSegments.begin(),note.nativeSegments.end(),[&](const auto& segment)
                    {return segment.role==NativeSegmentRole::vowel&&source>=note.nativeSourceStartSeconds+segment.sourceStartSeconds
                        &&source<note.nativeSourceStartSeconds+segment.sourceEndSeconds;});
                const auto weight=membership==route.end()?1.:nativeVirtualMemberContribution(*membership->second.first,membership->second.second,mid);
                if(vowel&&weight>=.5){dominant+=to-from;run+=to-from;longest=std::max(longest,run);}else run=0;
                from=to;
            }
            row->setProperty("dominantOwnVSeconds",dominant);row->setProperty("longestDominantOwnVSeconds",longest);
            if(budget.known&&longest+1.e-6<budget.requiredTargetVSeconds)++shortContribution;
            row->setProperty("consonantVelocity",note.automaticConsonantVelocity.value_or(double(note.utauConsonantVelocity)));
            rows.add(juce::var(row));
        }
    }
    auto* out=new juce::DynamicObject;out->setProperty("schema","hachi.target-articulation-geometry.v1");
    out->setProperty("normalNotes",normal);out->setProperty("boundNotes",bound);out->setProperty("missingNotes",missing);
    out->setProperty("expectedBreaths",breaths);out->setProperty("shortVGeometryNotes",shortV);out->setProperty("shortDominantOwnVNotes",shortContribution);out->setProperty("unknownBudgetNotes",unknown);
    out->setProperty("normalNotes",normal);out->setProperty("boundNotes",bound);
    out->setProperty("notes",juce::var(rows));
    out->setProperty("boundary","Actual clock and own-source contribution geometry only, not PCM intelligibility. Outgoing VC vowel contribution can also carry the same vowel; no F0 requirement and no listening acceptance.");
    return juce::var(out);
}
}
