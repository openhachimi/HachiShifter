// Included inside hachi. Only document identities change; recording paths,
// annotation IDs, measured source clocks and splice handles remain untouched.
juce::String ProjectModel::duplicateTrack(const juce::String& trackId,
    std::map<juce::String,juce::String>* copiedIds,juce::String* error)
{
    const juce::ScopedLock guard(lock);
    return duplicateGraphLocked(trackId,copiedIds,error,nullptr,nullptr,0.);
}

juce::String ProjectModel::duplicateGraphLocked(const juce::String& trackId,
    std::map<juce::String,juce::String>* copiedIds,juce::String* error,
    const std::vector<ClipData>* selection,TrackData* destination,double shift,ProjectData* staged)
{
    if(copiedIds)copiedIds->clear();
    if(error)error->clear();
    const auto fail=[&](const char* reason){if(error)*error=reason;return juce::String{};};
    const auto source=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==trackId;});
    if(source==project.tracks.end()||trackId.isEmpty())return fail("Track no longer exists");
    if(std::count_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==trackId;})!=1)return fail("Ambiguous track identity");
    if(source->scoreReferenceOnly)return fail("Duplicate the tuning track to include its reference score");
    std::vector<TrackData> copies(1);
    if(selection)copies[0].clips=*selection;else copies[0]=*source;
    const auto newId=selection?destination->id:makeId("track");copies[0].id=newId;
    std::set<juce::String> keepLeft,keepRight;
    if(selection&&selection->size()>1){
        std::set<juce::String> chosen;for(const auto& c:*selection)chosen.insert(c.id);
        std::vector<const ClipData*> ordered;for(const auto& c:source->clips)ordered.push_back(&c);
        std::stable_sort(ordered.begin(),ordered.end(),[](auto* a,auto* b){return a->startSeconds<b->startSeconds;});
        for(size_t i=1;i<ordered.size();++i)if(chosen.contains(ordered[i-1]->id)&&chosen.contains(ordered[i]->id)){
            keepLeft.insert(ordered[i]->id);keepRight.insert(ordered[i-1]->id);
        }
    }
    if(selection)for(auto& c:copies[0].clips){
        c.startSeconds+=shift;
        if(!keepLeft.contains(c.id))c.glideConnectedFromPrevious=false;
        if(!keepRight.contains(c.id))c.glideConnectedToNext=false;
        if(!c.notes.empty()){
            if(!keepLeft.contains(c.id))std::min_element(c.notes.begin(),c.notes.end(),[](const auto& a,const auto& b){return a.startSeconds<b.startSeconds;})->connectedToPrevious=false;
            if(!keepRight.contains(c.id))std::max_element(c.notes.begin(),c.notes.end(),[](const auto& a,const auto& b){return a.startSeconds+a.durationSeconds<b.startSeconds+b.durationSeconds;})->connectedToNext=false;
        }
    }
    // Sharing one score between two tuning tracks makes projection ambiguous.
    if(!selection)for(const auto& ref:project.tracks)if(ref.scoreReferenceOnly&&ref.id==source->referenceTrackId){
        copies.push_back(ref);copies.back().id=makeId("track");copies[0].referenceTrackId=copies.back().id;
        break;
    }
    using Map=std::map<juce::String,juce::String>;
    Map notes,clips,usage,pitch,proofIds,mergeIds;
    const auto included=[&](const auto& record){return record.trackId==trackId&&(!selection||std::any_of(selection->begin(),selection->end(),[&](const auto& c){return c.id==record.mergedClipId;}));};
    for(const auto& record:project.consonantMerges)if(included(record))
        mergeIds.emplace(record.id,makeId("consonant-merge"));
    const auto fresh=[](Map& map,const juce::String& old,const char* type){
        if(old.isEmpty())return juce::String{};
        auto& id=map[old];if(id.isEmpty())id=makeId(type);return id;
    };
    const auto linked="reference-linked:"+trackId+":";
    const auto target="reference-target:"+trackId+":";
    const auto parent="reference-target-clip:"+trackId+":";
    const auto allocate=[&](auto&& self,ClipData& c,bool top)->bool{
        if(top&&(c.id.isEmpty()||!clips.emplace(c.id,makeId("clip")).second))return false;
        for(auto& n:c.notes){
            if(n.id.isEmpty()||(n.consonantMergeId.isNotEmpty()&&!mergeIds.contains(n.consonantMergeId)))return false;
            fresh(notes,n.id,"note");
        }
        for(auto& p:c.parts)if(!self(self,p,false))return false;
        return true;
    };
    for(auto& t:copies)for(auto& c:t.clips)if(!allocate(allocate,c,true))
        return fail("Missing or ambiguous clip identity or consonant archive");
    for(const auto& record:project.consonantMerges)if(included(record)){
        if(!clips.contains(record.mergedClipId)||!notes.contains(record.mergedNoteId)
           ||!clips.emplace(record.onsetClipId,makeId("clip")).second
           ||!notes.emplace(record.onsetNoteId,makeId("note")).second)return fail("Conflicting consonant archive identities");
    }
    for(auto& [id,mapped]:notes)if(id.startsWith(linked)){
        const auto it=notes.find(id.substring(linked.length()));
        if(it!=notes.end())mapped="reference-linked:"+newId+":"+it->second;
    }
    for(auto& [id,mapped]:notes)if(id.startsWith(target)){
        const auto it=notes.find(id.substring(target.length()));
        if(it!=notes.end())mapped="reference-target:"+newId+":"+it->second;
    }
    for(auto& [id,mapped]:clips)if(id.startsWith(parent)){
        const auto it=clips.find(id.substring(parent.length()));
        if(it!=clips.end())mapped="reference-target-clip:"+newId+":"+it->second;
    }
    const auto mapNote=[&](juce::String& id){auto it=notes.find(id);if(it==notes.end())return false;id=it->second;return true;};
    const auto rewrite=[&](auto&& self,ClipData& c,const juce::String& next)->bool{
        const auto old=c.id;c.id=next;
        c.materialSourceUsageGroupId=fresh(usage,c.materialSourceUsageGroupId,"usage");
        c.nativePitchGroupId=fresh(pitch,c.nativePitchGroupId,"pitch");
        Map children;
        for(auto& p:c.parts){
            const auto child=makeId("part");
            if(!children.emplace(p.id,child).second||!self(self,p,child))return false;
        }
        for(auto& n:c.notes){
            if(!mapNote(n.id))return false;
            if(n.consonantMergeId.isNotEmpty()){
                if(!mergeIds.contains(n.consonantMergeId))return false;
                n.consonantMergeId=mergeIds.at(n.consonantMergeId);
            }
            if(n.clipPartId.isNotEmpty()){
                if(auto it=children.find(n.clipPartId);it!=children.end())n.clipPartId=it->second;
                else if(n.clipPartId==old)n.clipPartId=c.id;
                else return false;
            }
            for(auto* id:{&n.melodyneVowelNoteId,&n.originallySoftPreviousNoteId,&n.originallySoftNextNoteId})
                if(!mapNote(*id))id->clear();
        }
        return true;
    };
    for(auto& t:copies){
        for(auto& c:t.clips)if(!rewrite(rewrite,c,clips.at(c.id)))return fail("Unresolved merged clip owner");
        if(!selection)backend::ustexchange::remapBaselineNotes(t,notes);
    }
    std::vector<NativeConsonantMergeRecord> archives;
    for(const auto& record:project.consonantMerges)if(included(record)){
        juce::MemoryBlock bytes;
        if(!bytes.fromBase64Encoding(record.originalStateBase64))return fail("Invalid consonant archive");
        ProjectModel original;
        original.project=fromValueTree(juce::ValueTree::readFromData(bytes.getData(),bytes.getSize()),{});
        if(original.project.tracks.size()!=1)return fail("Invalid archived track");
        auto& fragments=original.project.tracks.front();fragments.id=newId;
        if(fragments.clips.size()!=2||fragments.clips[0].id!=record.onsetClipId||fragments.clips[1].id!=record.mergedClipId)
            return fail("Invalid archived clip pair");
        for(auto& c:fragments.clips){
            c.startSeconds+=shift;
            if(c.startSeconds<0.||!rewrite(rewrite,c,clips.at(c.id)))return fail("Unresolved archive member");
        }
        auto& out=archives.emplace_back(record);out.id=mergeIds.at(record.id);out.trackId=newId;
        if(selection){out.onsetIndex=int(destination->clips.size()+std::distance(selection->begin(),std::find_if(selection->begin(),selection->end(),[&](const auto& c){return c.id==record.mergedClipId;})));out.vowelIndex=out.onsetIndex+1;}
        out.mergedClipId=clips.at(record.mergedClipId);out.onsetClipId=clips.at(record.onsetClipId);
        out.mergedNoteId=notes.at(record.mergedNoteId);out.onsetNoteId=notes.at(record.onsetNoteId);
        juce::MemoryOutputStream encoded;original.toValueTree({},true).writeToStream(encoded);
        out.originalStateBase64=encoded.getMemoryBlock().toBase64Encoding();
        // Never bless edits already made to the merged vowel as an untouched merge.
        for(size_t i=0;i<source->clips.size();++i)if(source->clips[i].id==record.mergedClipId
            &&consonantMergeClipFingerprint(source->clips[i])==record.mergedFingerprint)
            out.mergedFingerprint=consonantMergeClipFingerprint(copies[0].clips[selection?size_t(out.onsetIndex)-destination->clips.size():i]);
        NativeConsonantMergeRecord checked;juce::String reason;
        if(!nativeConsonantMergeFromTree(nativeConsonantMergeTree(out),checked,reason))return fail("Copied archive failed validation");
    }
    std::vector<NativeConnection> edges;
    std::vector<NativeVirtualGroup> groups;
    std::vector<NativeLogicalTransition> transitions;
    const auto edgeIds=[&](auto& edge){return mapNote(edge.leftNoteId)&&mapNote(edge.rightNoteId);};
    const auto proof=[&](auto& link){
        link.logicalId=fresh(proofIds,link.logicalId,"logical");
        return mapNote(link.frontNoteId)&&mapNote(link.backNoteId);
    };
    for(const auto& edge:project.nativeConnections)if(notes.contains(edge.leftNoteId)&&notes.contains(edge.rightNoteId)){
        auto& out=edges.emplace_back(edge);out.id=makeId("connection");edgeIds(out);out.boundarySeconds+=shift;
    }
    for(const auto& g:project.nativeVirtualGroups)if(g.trackId==trackId){
        if(selection&&(g.orderedNoteIds.empty()||!std::all_of(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),[&](const auto& id){return notes.contains(id);})))continue;
        auto& out=groups.emplace_back(g);out.id=makeId("virtual");out.trackId=newId;
        for(auto& id:out.orderedNoteIds)if(!mapNote(id))return fail("Missing virtual group member");
        for(auto& hop:out.hopPitchCurves)if(!edgeIds(hop))return fail("Missing virtual pitch endpoint");
        for(auto& window:out.handoverWindows)if(!edgeIds(window))return fail("Missing handover endpoint");
        if(out.splitTransition&&!proof(*out.splitTransition))return fail("Missing split transition endpoint");
        for(auto& link:out.extraSplitTransitions)if(!proof(link))return fail("Missing transition endpoint");
    }
    for(const auto& link:project.logicalTransitions)if(notes.contains(link.evidence.frontNoteId)&&notes.contains(link.evidence.backNoteId))
        proof(transitions.emplace_back(link).evidence);
    if(!staged)pushUndoLocked();
    const auto result=selection?copies.front().clips.front().id:newId;
    if(staged)staged->tracks.push_back(std::move(copies.front()));
    else if (selection)
    {
        auto& clip = copies.front().clips.front();
        if (destination != &*source && hasRecordedNotes(clip)) enableMaterialTuningOnInsert(*destination);
        destination->clips.push_back(std::move(clip));
    }
    else{
        if(auto it=project.trackEditorViews.find(trackId);it!=project.trackEditorViews.end())project.trackEditorViews.emplace(newId,it->second);
        project.tracks.insert(std::next(source),std::make_move_iterator(copies.begin()),std::make_move_iterator(copies.end()));
    }
    const auto append=[](auto& into,auto& items){into.insert(into.end(),std::make_move_iterator(items.begin()),std::make_move_iterator(items.end()));};
    auto& output=staged?*staged:project;
    append(output.nativeConnections,edges);append(output.nativeVirtualGroups,groups);append(output.logicalTransitions,transitions);
    append(output.consonantMerges,archives);
    if(copiedIds){*copiedIds=std::move(clips);copiedIds->merge(notes);}
    if(!staged)sendChangeMessage();return result;
}
