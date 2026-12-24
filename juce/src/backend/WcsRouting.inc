// Host routing runs on the native render worker, after shared F0 resolution.
namespace
{
const char* kernelKey(PitchRenderBackend k)
{
    switch(k){
        case PitchRenderBackend::wcsK0:return "wcsndm-k0";
        case PitchRenderBackend::wcsK1:return "wcsndm-k1";
        case PitchRenderBackend::wcsK2:return "wcsndm-k2";
        case PitchRenderBackend::wcsPK:return "wcsndm-pk";
        case PitchRenderBackend::wcsV1:return "wcsndm-v1";
        case PitchRenderBackend::wcsV2:return "wcsndm-v2";
        case PitchRenderBackend::wcsHF:return "wcsndm-hf";
        case PitchRenderBackend::wcsHN:return "wcsndm-hn";
        default:throw std::runtime_error("Invalid native WCS kernel");
    }
}
// Resolve disjoint control intervals, with later onsets owning overlaps and
// unassigned gaps inheriting the track. A pitch or duration is never rewritten.
std::vector<WcsKernelSpan> kernelIntervals(const Mld5FileRenderRequest& request,double duration)
{
    std::vector<double> knots{0,duration};
    for(auto& span:request.wcsSpans){
        if(!isWcsBackend(span.kernel)||!std::isfinite(span.from)||!std::isfinite(span.to)||span.to<=span.from)
            throw std::runtime_error("Invalid WCS kernel span");
        knots.push_back(std::clamp(span.from,0.,duration));knots.push_back(std::clamp(span.to,0.,duration));
    }
    std::sort(knots.begin(),knots.end());std::vector<WcsKernelSpan> result;
    for(size_t i=1;i<knots.size();++i){const auto from=knots[i-1],to=knots[i];if(from>=to)continue;
        auto kernel=request.pitchBackend;double onset=-std::numeric_limits<double>::infinity();
        for(auto& s:request.wcsSpans)if(s.from<=from&&from<s.to&&s.from>=onset){onset=s.from;kernel=s.kernel;}
        if(!result.empty()&&result.back().kernel==kernel)result.back().to=to;
        else result.push_back({from,to,kernel});
    }
    return result;
}
}

juce::AudioBuffer<float> WcsNativeRenderer::render(const juce::AudioBuffer<float>& source,int samples,double rate,
    const Mld5FileRenderRequest& request,juce::AudioBuffer<float>* noise,const std::function<bool()>& cancel,
    Components* evidence,juce::String* route)
{
    if(evidence)*evidence={};if(route)route->clear();if(noise)noise->setSize(0,0);
    if(!isWcsBackend(request.pitchBackend)||!(rate>=8000&&rate<=192000)||samples<1||(cancel&&cancel()))return {};
    const auto* parts=request.sourceAssembly.get();
    if((parts&&!request.wcsSpans.empty())||(!request.wcsPartKernels.empty()&&(!parts||request.wcsPartKernels.size()!=parts->size()))
        ||(!request.wcsPartTone.empty()&&(!parts||request.wcsPartTone.size()!=parts->size())))return {};
    std::set<PitchRenderBackend> kernels;
    std::vector<WcsKernelSpan> intervals;
    if(parts){kernels.insert(request.wcsPartKernels.begin(),request.wcsPartKernels.end());}
    else if(!request.wcsSpans.empty()){
        const double end=samples/rate;
        intervals=kernelIntervals(request,end);
        // A sub-sample rounding remainder is not an additional track-default
        // note, especially when the default is a neural engine.
        if(intervals.size()>1&&intervals.back().from>end-.5/rate){intervals.pop_back();intervals.back().to=end;}
        for(auto& s:intervals)kernels.insert(s.kernel);
    }
    if(kernels.empty())kernels.insert(request.pitchBackend);
    juce::StringArray labels;
    for(auto k:kernels){if(!isWcsBackend(k)||(noise&&!wcsHasComponents(k)))throw std::runtime_error("WCS selection cannot render this component");
        labels.add(kernelKey(k));if(evidence)evidence->kernels.push_back(k);}
    if(route)*route=labels.joinIntoString("+");
    if(kernels.size()==1&&*kernels.begin()==request.pitchBackend)return renderKernel(source,samples,rate,request,noise,cancel,evidence);
    int channels=source.getNumChannels();if(parts)for(auto& p:*parts)if(p.source)channels=std::max(channels,p.source->getNumChannels());
    if(channels<=0)return {};
    juce::AudioBuffer<float> mix(channels,samples);mix.clear();if(noise){noise->setSize(channels,samples);noise->clear();}
    for(auto k:kernels){
        if(cancel&&cancel())return {};
        auto sub=request;sub.pitchBackend=k;sub.wcsSpans.clear();sub.wcsPartKernels.clear();
        if(parts){
            // Keep the original absolute support, gain callbacks and pitch line.
            // Re-normalising the selected subset would amplify every handover.
            auto subset=std::make_shared<NsfHifiganSourceAssembly>();sub.wcsPartTone.clear();
            for(size_t i=0;i<parts->size();++i)if(request.wcsPartKernels.at(i)==k){
                subset->push_back((*parts)[i]);if(!request.wcsPartTone.empty())sub.wcsPartTone.push_back(request.wcsPartTone[i]);}
            sub.sourceAssembly=std::move(subset);
        }
        juce::AudioBuffer<float> stem;
        auto pcm=renderKernel(source,samples,rate,sub,noise?&stem:nullptr,cancel,evidence);
        if(pcm.getNumSamples()!=samples||pcm.getNumChannels()<1||(noise&&stem.getNumSamples()!=samples))return {};
        const auto add=[&](int i,float w){for(int c=0;c<channels;++c){const int j=std::min(c,pcm.getNumChannels()-1);
            mix.addSample(c,i,w*pcm.getSample(j,i));if(noise)noise->addSample(c,i,w*stem.getSample(j,i));}};
        if(parts){for(int i=0;i<samples;++i)add(i,1.f);continue;}
        // Same recording, multiple kernels: a symmetric complementary ramp of
        // at most 3 ms at each boundary, shortened on either side of tiny notes.
        const auto ramp=[&](size_t i){return .5*std::min({.003,intervals[i].to-intervals[i].from,intervals[i+1].to-intervals[i+1].from});};
        for(size_t i=0;i<intervals.size();++i){const auto& s=intervals[i];if(s.kernel!=k)continue;
            const double left=i?ramp(i-1):0.,right=i+1<intervals.size()?ramp(i):0.;
            const int start=std::max(0,int(std::floor((s.from-left)*rate))),end=std::min(samples,int(std::ceil((s.to+right)*rate)));
            for(int j=start;j<end;++j){const double t=j/rate;
                const double w=left>0&&t<s.from+left?(t-s.from+left)/(2*left):right>0&&t>s.to-right?(s.to+right-t)/(2*right):1.;
                add(j,float(std::clamp(w,0.,1.)));}
        }
    }
    return mix;
}
