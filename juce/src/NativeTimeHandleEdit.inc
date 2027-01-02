// Adapted from HS-TimeHandles (see third_party/time_handles/LICENSE).
bool ProjectModel::editTimeHandle(const juce::String& id,double from,double to,bool release,
                                  std::uint64_t expected,juce::String& error,bool restore)
{
    error.clear();const auto fail=[&](const char* reason){error=reason;return false;};
    constexpr auto eps=TimeHandleRegion::eps;
    const juce::ScopedLock guard(lock);
    if(expected!=revision)return fail("The project changed. Try dragging again.");
    if(!std::isfinite(from)||!std::isfinite(to))return false;
    for(auto& track:project.tracks)if(trackShowsAllNativeRegions(track)&&!track.accompaniment&&!track.scoreReferenceOnly)
    for(auto& clip:track.clips)for(auto& note:clip.notes)if(note.id==id){
        const auto area=timeHandleRegion(clip,note);
        if(!area.owner)return fail("Time handles require an unambiguous native audio source.");
        auto& owner=clip.parts.empty()?clip:clip.parts[size_t(area.owner-clip.parts.data())];
        const double origin=area.origin;
        if(from<area.begin-eps||from>area.end+eps)return false;
        if(release&&!restore){
            for(auto& p:owner.sourceTimeMap)if(p.userHandle&&std::abs(p.targetSeconds-origin-from)<eps){
                pushUndoLocked();p.userHandle=false;p.handleRest=-1;
                for(auto& h:owner.nativeTrimClock)if(std::abs(h.targetSeconds-p.targetSeconds)<eps){h.userHandle=false;h.handleRest=-1;}
                sendChangeMessage();return true;}
            return false;
        }
        const auto [left,right]=area.bounds(from);
        const double lo=area.protectScore&&from>=0?std::max(0.,area.begin):area.begin;
        const double hi=area.protectScore&&from<0?std::min(0.,area.end):area.end;
        if(hi-lo<.002)return false;
        double l0=0,r0=1,rest=-1;
        for(auto& p:owner.sourceTimeMap)if(p.userHandle){
            const auto x=p.targetSeconds-origin;
            const auto phase=(p.handleRest>=0&&p.handleRest<=1)?p.handleRest:(x-lo)/(hi-lo);
            if(std::abs(x-left)<eps&&left>lo+eps)l0=phase;
            if(std::abs(x-right)<eps&&right<hi-eps)r0=phase;
            if(std::abs(x-from)<eps)rest=phase;
        }
        if(restore){if(rest<0)return false;
            to=rest>l0&&rest<r0?left+(right-left)*(rest-l0)/(r0-l0):from;}
        if(std::min({from-left,right-from,to-left,right-to})<TimeHandleRegion::margin-eps)
            return fail("Keep 1 ms clear of other handles, score onsets and audio boundaries.");
        auto physical=owner;
        if(!clip.parts.empty())physical.notes.clear();
        for(auto& n:clip.notes)if(clip.parts.empty()||n.clipPartId==note.clipPartId){
            if(n.id!=id&&std::min(right+note.startSeconds,n.startSeconds+n.durationSeconds)>std::max(left+note.startSeconds,n.startSeconds)+eps)
                return fail("Overlapping notes share this source clock.");
            if(!clip.parts.empty()){physical.notes.push_back(n);physical.notes.back().startSeconds-=owner.startSeconds;}}
        auto clock=nativeClipClock(physical);
        const auto invalid=[&]{return fail("Cannot edit this source time map.");};
        if(clock.size()<2||clock.front().targetSeconds>origin+left+eps||clock.back().targetSeconds<origin+right-eps)return invalid();
        const bool moving=std::abs(to-from)>eps;
        const auto attack=handleAttack(note,area,clock);
        for(const double local:{left,from,right}){
            const double t=origin+local;
            auto it=std::lower_bound(clock.begin(),clock.end(),t-eps,[](auto& p,double x){return p.targetSeconds<x;});
            if(it!=clock.end()&&std::abs(it->targetSeconds-t)<=eps){
                if(local==from&&it->userHandle&&!moving&&!restore)return false;
                continue;}
            const double source=nativeSourceTimeAt(clock,t);
            clock.insert(it,{t,source});
        }
        for(auto& p:clock)if(std::abs(p.targetSeconds-origin-from)<=eps){
            p.userHandle=!restore;
            p.handleRest=restore?-1.:rest>=0?rest:l0+(r0-l0)*(from-left)/(right-left);}
        const auto warp=[&](double t){
            if(t<=left||t>=right)return t;
            return t<=from?left+(t-left)*(to-left)/(from-left):right-(right-t)*(right-to)/(right-from);};
        if(moving)for(auto& p:clock){const double t=p.targetSeconds-origin;if(t>left&&t<right)p.targetSeconds=origin+warp(t);}
        for(size_t i=0;i<clock.size();++i){const auto& p=clock[i];
            if(!std::isfinite(p.targetSeconds)||!std::isfinite(p.sourceSeconds)||(i&&(p.targetSeconds-clock[i-1].targetSeconds<=eps||p.sourceSeconds-clock[i-1].sourceSeconds<=eps)))return invalid();}
        auto repaired=note.sourceF0;
        std::vector<PitchPoint> contour;
        if(moving){
            if(!NativeF0Curve::warp(repaired,note.durationSeconds,{left,from,right},warp))return invalid();
            if(!warpNativeSourceContourExact(note,{left,from,right},warp,contour))return invalid();
            rememberNativeTrimSource(physical);
        }
        physical.sourceTimeMap=std::move(clock);
        if(!physical.nativeTrimClock.empty())rememberNativeTrimSource(physical);
        pushUndoLocked();
        if(moving){
            note.sourceF0=std::move(repaired);
            note.contour=std::move(contour);for(auto& m:note.sibilantMarkers)m=warp(m);
            const double duration=warp(attack.end)-warp(attack.begin);
            if(attack.valid()&&duration>eps&&std::abs(duration-(attack.end-attack.begin))>eps){
                note.attackSpeed=float(attack.sourceLength/duration);
                note.utauConsonantVelocity=attack.velocity(duration);
                note.importedConsonantVelocity.reset();note.importedConsonantVelocityAmbiguous=false;
                if(!attack.envelopeOnly)note.consonantSeconds=std::max(0.,warp(attack.end));
            }
            owner.nativeSourcePitch=physical.nativeSourcePitch;
        }
        owner.sourceTimeMap=std::move(physical.sourceTimeMap);owner.nativeTrimClock=std::move(physical.nativeTrimClock);
        if(!suppressNestedUndo)sendChangeMessage();return true;
    }
    return fail("Time handles require an unambiguous native audio source.");
}

bool ProjectModel::editTimeHandles(std::vector<std::pair<juce::String,double>> pins,double delta,bool restore,
                                   std::uint64_t expected,juce::String& error)
{
    const juce::ScopedLock guard(lock);error.clear();
    if(pins.empty()||!std::isfinite(delta)||(!restore&&std::abs(delta)<1.e-7))return false;
    if(expected!=revision){error="The project changed. Try dragging again.";return false;}
    for(const auto& [id,x]:pins)if(id.isEmpty()||!std::isfinite(x))return false;
    std::sort(pins.begin(),pins.end());
    for(size_t i=1;i<pins.size();++i)if(pins[i].first==pins[i-1].first
        &&std::abs(pins[i].second-pins[i-1].second)<TimeHandleRegion::eps)return false;
    if(pins.size()==1)return editTimeHandle(pins.front().first,pins.front().second,pins.front().second+delta,false,expected,error,restore);
    // Apply the leading pin first so the following pins may enter its former
    // interval. Stage just the affected parents. No partial selection on failure.
    std::sort(pins.begin(),pins.end(),[&](auto& a,auto& b){return delta>0?a.second>b.second:a.second<b.second;});
    std::map<ClipData*,ClipData> before;
    for(auto& t:project.tracks)for(auto& c:t.clips)for(auto& n:c.notes)
        if(std::any_of(pins.begin(),pins.end(),[&](auto& p){return p.first==n.id;})){before.emplace(&c,c);break;}
    {
        juce::ScopedValueSetter<bool> staged(suppressNestedUndo,true);
        for(auto& [id,x]:pins)if(!editTimeHandle(id,x,x+delta,false,expected,error,restore)){
            for(auto& [p,c]:before)*p=std::move(c);return false;}
    }
    for(auto& [p,c]:before)std::swap(*p,c);
    pushUndoLocked();for(auto& [p,c]:before)*p=std::move(c);
    sendChangeMessage();return true;
}
