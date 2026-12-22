#include "ManualMaterialJoinGeometry.h"

namespace hachi
{
namespace
{
using Entry = MaterialPronunciationCatalog::Entry;
using Edge = std::pair<juce::String, juce::String>;
using manual_join::Endpoint;

bool names(const SampleRegionSetting& row, const juce::String& alias)
{ return row.name == alias || row.additionalAliases.contains(alias); }

struct Donor
{
    Entry entry;
    std::vector<SampleRegionSetting> rows;
};

// A matching entry must be an actual typed, audible VC, attested either by
// CV -> VC -> CV row identities, or by explicit phoneme labels at both ends.
std::optional<Donor> findJoin(const Endpoint& left, const Endpoint& right, const std::vector<Entry>& entries,
                              automatic_selection::Audibility& audible, const MaterialPronunciationCatalog::Cancel& cancel)
{
    auto alias=[](const NoteData& n) { return n.materialBoundAlias.isNotEmpty()?n.materialBoundAlias:n.label; };
    const auto a=alias(*left.note), b=alias(*right.note);
    if(a.isEmpty()||b.isEmpty())return {};
    const auto terminal=[](const NoteData& n,bool last)
    {
        const auto& segments=n.nativeSegments;
        for(size_t i=0;i<segments.size();++i)
        {
            const auto& seg=segments[last?segments.size()-1-i:i];
            if (seg.role!=(last?NativeSegmentRole::vowel:NativeSegmentRole::consonant)) continue;
            const auto symbol=seg.alias.trim();
            if (symbol=="C"||symbol=="V"||symbol=="-"||symbol.isEmpty())return juce::String{};
            return symbol;
        }
        return juce::String{};
    };
    const auto vowel=terminal(*left.note,true), onset=terminal(*right.note,false);
    std::set<juce::String> roots;
    for(const auto& e:entries)
        if((e.audio==left.owner->sourceFile && e.audioId==left.note->materialAudioId && e.regionId==left.note->materialRegionId)
        ||(e.audio==right.owner->sourceFile && e.audioId==right.note->materialAudioId && e.regionId==right.note->materialRegionId))
            roots.insert(e.root.getFullPathName());
    std::vector<const Entry*> candidates;
    std::set<automatic_selection::RowId> nextToLeft, rightIds;
    for(const auto& e:entries)if(roots.contains(e.root.getFullPathName()))
    {
        if(e.row.pronunciationKind==PronunciationKind::transition && e.alias==e.row.name)candidates.push_back(&e);
        if(e.row.pronunciationKind!=PronunciationKind::normal)continue;
        if(e.alias==a && e.row.connectedNextRegionId.isNotEmpty())nextToLeft.insert(automatic_selection::rowId(e,e.row.connectedNextRegionId));
        if(e.alias==b)rightIds.insert(automatic_selection::rowId(e,e.regionId));
    }
    const auto locality=[&](const Entry* e){return int(e->audio!=left.owner->sourceFile)+int(e->audio!=right.owner->sourceFile);};
    std::stable_sort(candidates.begin(),candidates.end(),[&](auto* x,auto* y){return locality(x)<locality(y);});
    std::map<std::pair<juce::String,juce::String>,std::vector<SampleRegionSetting>> variants;
    for(const auto* e:candidates)
    {
        if(cancel&&cancel())return {};
        const auto matchesPhones=[&](const SampleRegionSetting& row){return vowel.isNotEmpty()&&onset.isNotEmpty()
            && (names(row,vowel+"_"+onset)||names(row,vowel+" "+onset));};
        if(!(nextToLeft.contains(automatic_selection::rowId(*e,e->regionId))
            && rightIds.contains(automatic_selection::rowId(*e,e->row.connectedNextRegionId))) && !matchesPhones(e->row))continue;
        auto [it,fresh]=variants.try_emplace({e->audio.getFullPathName(),e->audioId});
        if(fresh){ Entry current; juce::String why; if(!MaterialPronunciationCatalog::resolve(*e,current,why,&it->second))continue; }
        const auto& rows=it->second;
        const auto vc=std::find_if(rows.begin(),rows.end(),[&](const auto& row){return row.materialRegionId==e->regionId;});
        if(vc==rows.end()||vc->pronunciationKind!=PronunciationKind::transition||!names(*vc,e->alias))continue;
        const auto joinable=[](const auto& l,const auto& r){return l.connectedNextRegionId==r.materialRegionId
            && std::abs(l.regionEndSeconds-r.regionStartSeconds)<=OttoMaterialIO::connectionToleranceSeconds+1.e-12;};
        const bool previous=std::any_of(rows.begin(),rows.end(),[&](const auto& r){return names(r,a)&&joinable(r,*vc);});
        const bool next=std::any_of(rows.begin(),rows.end(),[&](const auto& r){return names(r,b)&&joinable(*vc,r);});
        if(!(previous&&next)&&!matchesPhones(*vc))continue;
        auto entry=*e;entry.row=*vc;
        if(audible.audible(entry))return Donor{std::move(entry),rows};
    }
    return {};
}

void rememberAnalysis(const ClipData& clip,std::map<juce::String, NativeSourcePitchReference>& saved)
{
    saved[clip.id]=clip.nativeSourcePitch;
    for(const auto& p:clip.parts)saved[clip.id+":"+p.id]=p.nativeSourcePitch;
}
}

bool NativeAutomaticMaterial::prepareManual(ProjectData before,std::uint64_t revision,const juce::String& id,
    const Catalog::Entry& chosen,const std::vector<SampleRegionSetting>& rows,const std::vector<Catalog::Entry>& entries,
    ManualEdit& output,juce::String& error,Catalog::Cancel cancel)
{
    output={};output.revision=revision;
    ProjectModel stage;
    stage.suppressNestedUndo=true;
    const auto trackIt=std::find_if(before.tracks.begin(),before.tracks.end(),[&](const auto& t){
        return std::any_of(t.clips.begin(),t.clips.end(),[&](const auto& c){return std::any_of(c.notes.begin(),c.notes.end(),[&](const auto& n){return n.id==id;});});
    });
    if(trackIt==before.tracks.end())return automatic_selection::stale(error);
    const auto index=manual_join::endpoints(*trackIt);
    std::set<Edge> edges, virtualEdges;
    const auto add=[&](const juce::String& a,const juce::String& b){
        if(a!=id&&b!=id)return;
        const auto l=index.find(a),r=index.find(b);
        if(l!=index.end()&&r!=index.end()&&l->second.note->pronunciationKind==PronunciationKind::normal
            &&r->second.note->pronunciationKind==PronunciationKind::normal)edges.emplace(a,b);
    };
    // The force-portamento graph owns pitch only. Real row continuity or
    // explicit virtual routing may independently supply an audio connection.
    for(const auto& c:before.nativeConnections)
        if(c.type!="pitch-portamento")add(c.leftNoteId,c.rightNoteId);
    for(const auto& c:trackIt->clips)if(manual_join::bridge(c)&&!c.notes.front().materialBridgeVirtualOnly)
        add(c.notes.front().materialBridgeLeft,c.notes.front().materialBridgeRight);
    if(const auto pick=index.find(id);pick!=index.end())
    {
        const auto& target=pick->second;
        const auto continuous=[&](const Endpoint& a,const Endpoint& b){
            if(a.owner->sourceFile!=b.owner->sourceFile||a.note->materialAudioId.isEmpty()
                ||a.note->materialAudioId!=b.note->materialAudioId||a.note->materialConnectedNextRegionId.isEmpty()
                ||std::abs(a.end()-b.start())>.001)return false;
            if(a.note->materialConnectedNextRegionId==b.note->materialRegionId)
                return std::abs(a.note->nativeSourceEndSeconds-b.note->nativeSourceStartSeconds)<=.001;
            // The local automatic selector can store the actual VC as an extension of its left source.
            if(a.note->nativeSourceEndSeconds<=a.note->materialSourceEndSeconds+.0001
                ||std::abs(a.note->nativeSourceEndSeconds-b.note->nativeSourceStartSeconds)>.001)return false;
            return std::any_of(entries.begin(),entries.end(),[&](const auto& e){return e.audio==a.owner->sourceFile
                &&e.audioId==a.note->materialAudioId&&e.regionId==a.note->materialConnectedNextRegionId
                &&e.row.pronunciationKind==PronunciationKind::transition&&e.row.connectedNextRegionId==b.note->materialRegionId;});
        };
        for(const auto& [key,other]:index)if(key!=id)
        {
            if(continuous(other,target))add(key,id);
            if(continuous(target,other))add(id,key);
        }
    }
    const auto initial=index.find(id);
    if(initial==index.end())return automatic_selection::stale(error);
    const auto oldAlias=initial->second.note->materialBoundAlias.isNotEmpty()?initial->second.note->materialBoundAlias:initial->second.note->label;
    const bool selectedBridge=initial->second.note->materialBridgeLeft.isNotEmpty();
    const auto physicalEdges=edges;
    for(const auto& g:trackIt->nativeVirtualGroups)if(g.enabled)
        for(size_t i=1;i<g.orderedNoteIds.size();++i)
        {
            const auto& a=g.orderedNoteIds[i-1];const auto& b=g.orderedNoteIds[i];
            add(a,b);virtualEdges.emplace(a,b);
            if(i>=2)
                if(const auto mid=index.find(a);mid!=index.end()&&mid->second.note->materialBridgeLeft==g.orderedNoteIds[i-2]
                    &&mid->second.note->materialBridgeRight==b)
                { add(g.orderedNoteIds[i-2],b);virtualEdges.emplace(g.orderedNoteIds[i-2],b); }
        }
    // Even an inactive route must shed an obsolete automatic donor when the
    // selected syllable changes, so re-enabling it cannot replay the old VC.
    for(const auto& c:trackIt->clips)if(manual_join::bridge(c)&&oldAlias!=chosen.alias)
        add(c.notes.front().materialBridgeLeft,c.notes.front().materialBridgeRight);
    rememberAnalysis(*initial->second.parent,output.pendingState);
    stage.project.nativeConnections=std::move(before.nativeConnections);
    auto& track=stage.project.tracks.emplace_back(std::move(*trackIt));
    const auto replaced=stage.replaceNoteMaterialSourceVerified(id,chosen.audio,rows,chosen.audioId,chosen.regionId,chosen.alias,error,true,{},true);
    if(replaced.rejected)return false;
    const auto remember=[&](const Entry& e){
        if(e.manifest.existsAsFile())output.materialFiles[e.manifest.getFullPathName()]=MaterialSourceAnalysisCache::sourceSignature(e.manifest);
        output.materialFiles[e.audio.getFullPathName()]=MaterialSourceAnalysisCache::sourceSignature(e.audio);};
    remember(chosen);
    if(replaced.pendingAnalysis)output.tickets.push_back(replaced.ticket);
    output.changed=replaced.changed;
    if(!replaced.changed){output.track.id=track.id;return true;}
    output.changedClips.insert(replaced.clipId);
    if(selectedBridge)for(auto& clip:track.clips)for(auto& n:clip.notes)if(n.id==id)
    {
        if(n.pronunciationKind==PronunciationKind::transition)n.materialBridgeUserSelected=true;
        else {n.materialBridgeLeft.clear();n.materialBridgeRight.clear();n.materialBridgeVirtualOnly=n.materialBridgeUserSelected=false;}
    }
    automatic_selection::Audibility audible;
    for(const auto& [a,b]:edges)
    {
        if(cancel&&cancel())return automatic_selection::stale(error);
        auto bound=manual_join::endpoints(track);
        auto l=bound.find(a),r=bound.find(b);
        if(l==bound.end()||r==bound.end()||l->second.note->pronunciationKind!=PronunciationKind::normal
            ||r->second.note->pronunciationKind!=PronunciationKind::normal)continue;
        const Edge pair{a,b};
        const bool active=physicalEdges.contains(pair)||virtualEdges.contains(pair);
        std::optional<Donor> donor;
        if(oldAlias!=chosen.alias)
        {
            donor=findJoin(l->second,r->second,entries,audible,cancel);
            std::erase_if(track.clips,[&](const auto& clip){
                if(!manual_join::bridge(clip))return false;
                const auto& n=clip.notes.front();
                if(n.materialBridgeLeft!=a||n.materialBridgeRight!=b||n.materialBridgeUserSelected)return false;
                if(donor&&clip.sourceFile==donor->entry.audio&&n.materialAudioId==donor->entry.audioId
                    &&n.materialRegionId==donor->entry.regionId)return false;
                output.removedClips.insert(clip.id);
                for(auto& g:track.nativeVirtualGroups)std::erase(g.orderedNoteIds,n.id);
                return true;
            });
            bound=manual_join::endpoints(track);l=bound.find(a);r=bound.find(b);
        }
        if(!active)continue;
        bool routed=false;
        for (const auto& c:track.clips)for(const auto& n:c.notes)
        {
            if(n.materialBridgeLeft==a && n.materialBridgeRight==b) routed=true;
            if(n.pronunciationKind!=PronunciationKind::transition)continue;
            const auto edge=[&](const auto& left,const auto& right){return std::any_of(stage.project.nativeConnections.begin(),
                stage.project.nativeConnections.end(),[&](const auto& c){return c.leftNoteId==left&&c.rightNoteId==right;});};
            if(edge(a,n.id)&&edge(n.id,b))routed=true;
        }
        for(const auto& g:track.nativeVirtualGroups)for(size_t i=2;i<g.orderedNoteIds.size();++i)
            if(g.orderedNoteIds[i-2]==a&&g.orderedNoteIds[i]==b)
            {
                const auto mid=bound.find(g.orderedNoteIds[i-1]);
                if(mid!=bound.end()&&mid->second.note->pronunciationKind==PronunciationKind::transition)routed=true;
            }
        if(routed)continue;
        if(oldAlias==chosen.alias)donor=findJoin(l->second,r->second,entries,audible,cancel);
        if(!donor){output.missingBridge=true;continue;}
        const auto& e=donor->entry;
        remember(e);
        // A previously included left tail remains the exact same physical VC.
        if(l->second.owner->sourceFile==e.audio && l->second.note->materialAudioId==e.audioId
            &&l->second.note->materialConnectedNextRegionId==e.regionId
            &&std::abs(l->second.note->nativeSourceEndSeconds-e.row.regionEndSeconds)<1.e-6)continue;
        const auto span=e.row.regionEndSeconds-e.row.regionStartSeconds;
        const auto marker=e.row.alignmentSeconds-e.row.regionStartSeconds;
        const auto fraction=marker>0&&marker<span?marker/span:.5;
        auto extent=manual_join::window(l->second,r->second,span,fraction);
        if(!extent){output.missingBridge=true;continue;}
        if(std::any_of(bound.begin(),bound.end(),[&](const auto& other){
            return other.first!=a&&other.first!=b&&other.second.start()<extent->getEnd()-1.e-6&&other.second.end()>extent->getStart()+1.e-6;}))
        {output.missingBridge=true;continue;}
        const auto newId=stage.addMaterialPronunciations(e.audio,donor->rows,{e.regionId},extent->getStart(),track.id,error,e.alias);
        if(newId.isEmpty()){output.missingBridge=true;error.clear();continue;}
        auto& clip=track.clips.back();auto& n=clip.notes.front();
        n.id="auto-vc-"+n.id;
        clip.startSeconds=extent->getStart();n.durationSeconds=clip.durationSeconds=extent->getLength();
        clip.sourceTimeMap={{0,0},{clip.durationSeconds,span}};
        n.materialBridgeLeft=a;n.materialBridgeRight=b;
        n.materialBridgeVirtualOnly=!physicalEdges.contains(pair);
        n.utauPreutteranceSeconds=span*fraction;
        clip.materialSourceFingerprint=MaterialSourceAnalysisCache::sourceSignature(e.audio);
        clip.muted=clip.materialSourceAnalysisPending=clip.nativeSourcePitchPending=true;
        clip.materialSourceResumeMuted=false;
        n.materialTargetPitchLocked=true;
        output.tickets.push_back({n.id,clip.id,clip.id,e.audio,clip.materialSourceFingerprint});
        output.changedClips.insert(clip.id);
        for(auto& g:track.nativeVirtualGroups)
            for(size_t i=1;i<g.orderedNoteIds.size();++i)
                if(g.orderedNoteIds[i-1]==a&&g.orderedNoteIds[i]==b)
                {g.orderedNoteIds.insert(g.orderedNoteIds.begin()+i,n.id);break;}
    }
    output.track=std::move(track);
    return !(cancel&&cancel());
}

bool NativeAutomaticMaterial::commitManual(ProjectModel& model,ManualEdit& edit,juce::String& error)
{
    const juce::ScopedLock lock(model.lock);
    if(model.revision!=edit.revision)return automatic_selection::stale(error);
    const auto t=std::find_if(model.project.tracks.begin(),model.project.tracks.end(),[&](const auto& t){return t.id==edit.track.id;});
    if(t==model.project.tracks.end())return automatic_selection::stale(error);
    for(const auto& [path,hash]:edit.materialFiles)
        if(hash.isEmpty()||MaterialSourceAnalysisCache::sourceSignature(juce::File(path))!=hash)return automatic_selection::stale(error);
    if(!edit.changed)return true;
    std::map<juce::String,NativeSourcePitchReference> current;
    for(const auto& c:t->clips)if(edit.changedClips.contains(c.id))rememberAnalysis(c,current);
    if(current!=edit.pendingState)return automatic_selection::stale(error);
    model.pushUndoLocked();
    t->nativeVirtualGroups=std::move(edit.track.nativeVirtualGroups);
    std::erase_if(t->clips,[&](const auto& clip){return edit.removedClips.contains(clip.id);});
    for(auto& staged:edit.track.clips)if(edit.changedClips.contains(staged.id))
    {
        const auto old=std::find_if(t->clips.begin(),t->clips.end(),[&](const auto& c){return c.id==staged.id;});
        if(old==t->clips.end())t->clips.push_back(std::move(staged));else *old=std::move(staged);
    }
    model.sendChangeMessage();
    return true;
}
}
