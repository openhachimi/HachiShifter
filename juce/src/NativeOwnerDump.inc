// Included by AudioEngine.cpp. Explicit headless diagnostic only. Never called by playback.
bool AudioEngine::diagnosticDumpOwners(const juce::File& dir,const TrackData& sourceTrack,
                                       const juce::File& project,juce::String& error) const
{
    const auto& trackId=sourceTrack.id;
    // Playback drops its duplicate NoteData after synthesis. Recover labels/IDs
    // from the *same* physical owner expansion, not from a nearest-note guess.
    std::map<juce::String,juce::Array<juce::var>> ownerNotes;
    for(const auto& parent:sourceTrack.clips)for(const auto& part:expandedClipParts(parent))
    {
        auto& rows=ownerNotes[part.id];
        for(const auto& n:part.notes){auto* x=new juce::DynamicObject;juce::var v(x);x->setProperty("id",n.id);x->setProperty("label",n.label);x->setProperty("alias",n.materialBoundAlias);x->setProperty("midi",n.midiNote);x->setProperty("transition",n.pronunciationKind==PronunciationKind::transition);x->setProperty("localStartSeconds",n.startSeconds);x->setProperty("durationSeconds",n.durationSeconds);rows.add(v);}
    }
    const auto fail=[&](juce::String message){error=std::move(message);return false;};
    if(trackId.isEmpty()||!project.existsAsFile()||dir.createDirectory().failed()||dir.getNumberOfChildFiles(juce::File::findFilesAndDirectories)!=0)
        return fail("Owner dump needs an empty directory, source project and explicit track id");
    const juce::ScopedReadLock lock(renderLock);
    auto* root=new juce::DynamicObject;juce::var doc(root);juce::Array<juce::var> owners,skips;
    int ordinal=0,processed=0,direct=0;double first=0.;
    constexpr double mixRate=48000.;
    for(const auto& ptr:loadedClips)
    {
        if(ptr->trackId!=trackId.toStdString())continue;
        const auto& l=*ptr;const auto& c=l.clip;
        if(c.muted)return fail("Unexpected muted loaded owner: "+c.id);
        const auto state=l.rendered;
        if(state&&(!state->finished.load(std::memory_order_acquire)||!state->ready.load(std::memory_order_acquire)||!state->buffer.getNumSamples()))
            return fail("Unready/empty pre-render, refusing source substitution: "+c.id);
        if(!state&&(l.suppressDryFallback||!l.reader))
        {
            if(!l.suppressDryFallback&&!c.notes.empty())return fail("No ready render or direct reader: "+c.id);
            auto* o=new juce::DynamicObject;juce::var item(o);o->setProperty("id",c.id);o->setProperty("reason",l.suppressDryFallback?"suppressed-dry":"empty-no-reader");skips.add(item);continue;
        }
        if(l.diffSinger||l.accompaniment||!l.phaseTrialWindows.empty()||c.durationSeconds<=0.)return fail("Unsupported owner kind: "+c.id);
        if(std::any_of(l.virtualBindings.begin(),l.virtualBindings.end(),[](const auto& b){return b.route!=NativeVirtualRoute::processedOwnerMix;}))return fail("Unexpected assembly route: "+c.id);
        const auto support=c.durationSeconds+l.tailReadSeconds;
        juce::AudioBuffer<float> dry;
        double rate=0.,offset=0.;const juce::AudioBuffer<float>* pcm=nullptr;
        if(state)
        {
            ++processed;pcm=&state->buffer;rate=state->sampleRate;offset=state->timelineOffsetSeconds;
        }
        else
        {
            // Material-preserving direct owner: evaluate the same linear reader as mixClip
            // on the song's native 48k mix grid, but never apply any mixer gain here.
            ++direct;rate=mixRate;const auto sample0=std::floor(c.startSeconds*rate);
            offset=sample0/rate-c.startSeconds;
            const auto frames=int(std::ceil((support-offset)*rate));const auto rf=l.reader->sampleRate;
            const auto speed=(c.sourceDurationSeconds>1.e-9?c.sourceDurationSeconds:c.durationSeconds)/std::max(.001,c.durationSeconds);
            if(!(frames>0&&frames<=30*60*rate&&rf>0&&speed>0))return fail("Invalid direct owner: "+c.id);
            const auto pos0=(c.sourceOffsetSeconds+offset*speed)*rf;
            const auto begin=juce::int64(std::floor(pos0));const auto srcFrames=juce::int64(std::ceil(pos0+(frames-1)*speed*rf/rate))-begin+2;
            if(srcFrames<2||srcFrames>100000000)return fail("Invalid direct read count: "+c.id);
            const auto channels=juce::jlimit(1,2,int(l.reader->numChannels));juce::AudioBuffer<float> src(channels,int(srcFrames));src.clear();
            if(!l.reader->read(&src,0,int(srcFrames),begin,true,channels>1))return fail("Read failed: "+c.id);
            dry.setSize(channels,frames);
            for(int ch=0;ch<channels;++ch)for(int i=0;i<frames;++i){const auto pos=pos0-begin+i*speed*rf/rate;const int a=int(std::floor(pos));const auto* p=src.getReadPointer(ch);dry.setSample(ch,i,p[a]+float(pos-a)*(p[a+1]-p[a]));}
            pcm=&dry;
        }
        if(!pcm||!std::isfinite(rate)||rate<=0.||!std::isfinite(offset)||pcm->getNumChannels()<1||pcm->getNumChannels()>2)return fail("Invalid owner PCM: "+c.id);
        const auto file=dir.getChildFile("owner-"+juce::String(++ordinal).paddedLeft('0',5)+".wav");
        const auto frames=pcm->getNumSamples();const auto peak=pcm->getMagnitude(0,frames);
        if(!std::isfinite(peak)||peak>=1.)return fail("PCM outside lossless PCM24 range: "+c.id+" peak="+juce::String(peak));
        juce::WavAudioFormat fmt;auto stream=file.createOutputStream();if(!stream||!stream->openedOk())return fail("Cannot create WAV: "+file.getFileName());
        std::unique_ptr<juce::AudioFormatWriter> writer(fmt.createWriterFor(stream.get(),rate,unsigned(pcm->getNumChannels()),24,{},0));
        if(!writer)return fail("Cannot create owner writer");stream.release();if(!writer->writeFromAudioSampleBuffer(*pcm,0,frames))return fail("Owner WAV write failed");writer.reset();
        auto* o=new juce::DynamicObject;juce::var row(o);o->setProperty("file",file.getFileName());o->setProperty("id",c.id);o->setProperty("trackId",trackId);o->setProperty("source",c.sourceFile.getFullPathName());
        o->setProperty("startSeconds",c.startSeconds);o->setProperty("durationSeconds",support);o->setProperty("readOffsetSeconds",-offset);o->setProperty("timelineOffsetSeconds",offset);o->setProperty("rate",rate);o->setProperty("channels",pcm->getNumChannels());o->setProperty("frames",frames);o->setProperty("peak",peak);
        o->setProperty("gain",c.gain);o->setProperty("trackGain",l.trackGain);o->setProperty("pan",l.trackPan);o->setProperty("sourceOffsetSeconds",c.sourceOffsetSeconds);o->setProperty("sourceDurationSeconds",c.sourceDurationSeconds);o->setProperty("backend",state?state->backend:"native-direct-source");
        o->setProperty("fadeIn",c.fadeInSeconds);o->setProperty("fadeOut",c.fadeOutSeconds);o->setProperty("crossfadeIn",c.crossfadeInSeconds);o->setProperty("crossfadeOut",c.crossfadeOutSeconds);
        juce::Array<juce::var> notes,bindings,edges;
        if(const auto it=ownerNotes.find(c.id);it!=ownerNotes.end())notes=it->second;else return fail("No source owner identity: "+c.id);
        juce::Array<juce::var> layers;
        const auto layer=[&](const auto& points){juce::Array<juce::var> a;for(const auto& pt:points){auto* x=new juce::DynamicObject;juce::var v(x);x->setProperty("timeSeconds",pt.timeSeconds);x->setProperty("gainDb",pt.gainDb);a.add(v);}return juce::var(a);};
        for(const auto& a:c.inheritedGainEnvelopes)layers.add(layer(a));o->setProperty("clipGainEnvelope",layer(c.gainEnvelope));o->setProperty("inheritedGainEnvelopes",layers);
        for(const auto& b:l.virtualBindings){if(!b.plan||b.member>=b.plan->members.size())return fail("Invalid virtual binding: "+c.id);const auto& m=b.plan->members[b.member];auto* x=new juce::DynamicObject;juce::var v(x);x->setProperty("member",int(b.member));x->setProperty("noteId",m.noteId);x->setProperty("ownerId",m.ownerId);x->setProperty("parentId",m.parentId);x->setProperty("from",m.from);x->setProperty("to",m.to);bindings.add(v);
            for(const auto& h:b.plan->handovers)if(h.leftNoteId==m.noteId||h.rightNoteId==m.noteId){auto* e=new juce::DynamicObject;juce::var z(e);e->setProperty("left",h.leftNoteId);e->setProperty("right",h.rightNoteId);e->setProperty("from",h.from);e->setProperty("to",h.to);e->setProperty("reverseTime",h.reverseTime);edges.add(z);}}
        o->setProperty("notes",notes);o->setProperty("bindings",bindings);o->setProperty("handovers",edges);owners.add(row);if(l.nativeScoreMaterial)first=std::min(first,c.startSeconds);
    }
    if(ordinal==0||processed==0)return fail("No synthesized native owners on requested track");
    root->setProperty("schema","hachi.native-owner-pcm.v1");root->setProperty("projectSHA256",juce::SHA256(project).toHexString());root->setProperty("trackId",trackId);root->setProperty("outputRate",mixRate);root->setProperty("outputStartSeconds",first);root->setProperty("outputFrames",juce::int64(std::ceil((projectDurationSeconds.load()-first)*mixRate)));root->setProperty("processedCount",processed);root->setProperty("directCount",direct);root->setProperty("owners",owners);root->setProperty("skipped",skips);
    return dir.getChildFile("manifest.json").replaceWithText(juce::JSON::toString(doc))||fail("Manifest write failed");
}
