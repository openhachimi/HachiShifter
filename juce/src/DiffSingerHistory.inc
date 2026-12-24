std::shared_ptr<AudioEngine::RenderedClip> AudioEngine::diffSingerHistoryAudio(
    DiffSingerPlaybackHistory& history, double clipStart)
{
    // Preparation-local snapshot, outside renderLock. Only finished PCM enters
    // history playback; never synthesize the union of old selection IDs.
    std::erase_if(history.renders,[](const auto& entry){return (entry->finished.load(std::memory_order_acquire)||!entry->scheduled.load())
        && !entry->ready.load(std::memory_order_acquire);});
    std::vector<std::shared_ptr<RenderedClip>> ready;
    for(const auto& state:history.renders)
        if(state->ready.load(std::memory_order_acquire)) ready.push_back(state);
    if(ready.empty())return {};
    if(ready.size()==1)return ready.front();
    const auto rate=ready.back()->sampleRate;
    double from=ready.front()->timelineOffsetSeconds,to=from;int channels=1;
    for(const auto& state:ready)
    {
        if(state->sampleRate!=rate)return ready.back();
        from=std::min(from,state->timelineOffsetSeconds);
        to=std::max(to,state->timelineOffsetSeconds+state->buffer.getNumSamples()/rate);
        channels=std::max(channels,state->buffer.getNumChannels());
    }
    if(!(rate>0.)||!std::isfinite((to-from)*rate)||(to-from)*rate>std::numeric_limits<int>::max())return {};
    auto mixed=std::make_shared<RenderedClip>();mixed->sampleRate=rate;mixed->timelineOffsetSeconds=from;
    mixed->buffer.setSize(channels,std::max(1,(int)std::ceil((to-from)*rate)));mixed->buffer.clear();
    for(const auto& state:ready)
    {
        const juce::ScopedLock guard(state->sliceLock);
        if(state->utauWaveforms.empty())continue;
        auto waves=state->utauWaveforms;
        std::sort(waves.begin(),waves.end(),[](const auto& a,const auto& b){return a.startSeconds<b.startSeconds;});
        for(std::size_t i=0;i<waves.size();++i)
        {
            const auto& wave=waves[i];
            auto first=(int)std::llround((wave.startSeconds-wave.leadInSeconds-clipStart-state->timelineOffsetSeconds)*rate);
            auto last=first+(int)std::llround(wave.durationSeconds*rate);
            if(i==0)first=std::min(first,state->firstAudibleSample);
            if(i+1==waves.size())last=std::max(last,state->lastAudibleSample+1);
            first=juce::jlimit(0,state->buffer.getNumSamples(),first);last=juce::jlimit(first,state->buffer.getNumSamples(),last);
            const auto target=(int)std::llround((state->timelineOffsetSeconds-from)*rate)+first;
            const auto count=std::min(last-first,mixed->buffer.getNumSamples()-target);
            // Later completed selections replace their owned span, rather
            // than summing the same syllable twice when selections overlap.
            if(count>0)for(int ch=0;ch<channels;++ch)
                mixed->buffer.copyFrom(ch,target,state->buffer,std::min(ch,state->buffer.getNumChannels()-1),first,count);
            std::erase_if(mixed->utauWaveforms,[&](const auto& previous){return previous.noteId==wave.noteId;});
            mixed->utauWaveforms.push_back(wave);
        }
    }
    mixed->backend=ready.back()->backend;mixed->firstAudibleSample=0;mixed->lastAudibleSample=mixed->buffer.getNumSamples()-1;
    mixed->scheduled=true;mixed->ready=true;mixed->finished=true;mixed->progress=1;
    // Keep one accumulated PCM per clip, not a whole-song buffer for every
    // marquee ever made. Pending jobs remain separate until publication.
    std::erase_if(history.renders,[&](const auto& state){return std::find(ready.begin(),ready.end(),state)!=ready.end();});
    history.renders.insert(history.renders.begin(),mixed);return mixed;
}
