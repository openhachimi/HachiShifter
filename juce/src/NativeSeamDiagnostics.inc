// Compiled with AudioEngine.cpp to keep this optional offline probe on the production mixer.
#include "backend/Mld5OverlapPhase.h"
#include "backend/AudioFileReader.h"
#include "Mld5OriginalAnalysis.h"
#include "backend/MelodyneImporter.h"
#include "NativeMld5HandoverSupport.h"
#include <iostream>
#include <charconv>
namespace hachi
{
// Offline, after every request has completed. Only sample the three short
// windows at a proposed handover, never allocate a full-track diagnostic bus.
template<class Owners>
void NativeSeamTrace::planFullSupport(const Owners& loaded)
{
    using Owner=typename Owners::value_type::element_type;
    std::map<std::pair<juce::String,juce::String>,const Owner*> byNote;
    for(const auto& o:loaded)
    {
        if(o->virtualBindings.size()!=1||!o->rendered||!o->rendered->ready.load(std::memory_order_acquire)
            ||!o->rendered->backend.containsIgnoreCase("mld5"))continue;
        const auto& b=o->virtualBindings.front();
        if(b.processed)byNote[{o->trackId,b.plan->members[b.index].noteId}]=o.get();
    }
    for(const auto& [key,owner]:byNote)
    {
        const auto& binding=owner->virtualBindings.front();
        const auto& p=*binding.plan;
        const auto i=binding.index;
        if(!i||i+1>=p.members.size()||!p.members[i].transition||p.members[i-1].transition||p.members[i+1].transition
           ||p.handovers.size()+1!=p.members.size()||!p.contributionRanges.empty()
           ||std::abs(p.handovers[i-1].to-p.handovers[i].from)>=1.e-8)continue;
        const auto a=byNote.find({key.first,p.members[i-1].noteId}),b=byNote.find({key.first,p.members[i+1].noteId});
        if(a==byNote.end()||b==byNote.end())continue;
        const auto time=p.handovers[i].from;
        const Owner* group[]={a->second,owner,b->second};
        std::array<std::array<float,2880>,3> samples;
        bool available=true;
        for(int k=0;k<3&&available;++k)
        {
            const auto& o=*group[k];
            const auto& r=*o.rendered;
            if(o.virtualBindings.front().plan!=binding.plan||r.sampleRate<=0||!r.buffer.getNumChannels()
               ||lanes.contains({o.trackId,o.clip.id})){available=false;break;}
            for(int n=0;n<2880;++n)
            {
                const double pos=(time+n/double(rate)-o.clip.startSeconds-r.timelineOffsetSeconds)*r.sampleRate;
                if(pos<0||pos>=r.buffer.getNumSamples()){available=false;break;}
                const int j=int(pos),next=std::min(j+1,r.buffer.getNumSamples()-1);
                const auto read=[&](int ch){const auto* s=r.buffer.getReadPointer(ch);return s[j]+float(pos-j)*(s[next]-s[j]);};
                samples[k][n]=r.buffer.getNumChannels()==1?read(0):.5f*(read(0)+read(1));
            }
        }
        if(!available)continue;
        const int length=planNativeMld5HandoverSupport(samples[0],samples[1],samples[2]).endSample;
        if(length<=0)continue;
        for(auto* o:group)
        {
            auto& l=lanes[{o->trackId,o->clip.id}];
            l.supportTime=time;l.supportLength=length;l.outgoing=o==group[0];
        }
        std::cout<<"handover_support|time="<<juce::String(time,15)<<"|frames="<<length<<std::endl;
    }
    trialPass=!lanes.empty();
}

NativeSeamTrace::Lane* NativeSeamTrace::lane(const std::string& track,const ClipData& clip)
{
    if(fullSupport)
    {
        const auto found=lanes.find({track,clip.id});
        return found==lanes.end()?nullptr:&found->second;
    }
    const double end=clip.startSeconds+clip.durationSeconds;
    if(clip.startSeconds>=to || end<=from)return nullptr;
    auto [it,added]=lanes.try_emplace(std::make_pair(track,clip.id));
    auto& l=it->second;
    l.fadeIn=clip.fadeInSeconds;l.fadeOut=clip.fadeOutSeconds;
    if(!added)return &l;
    l.track=juce::String(track); l.id=clip.id;l.source=clip.sourceFile.getFullPathName();
    l.from=clip.startSeconds;l.to=end;l.sourceOffset=clip.sourceOffsetSeconds;
    l.start=int(std::llround((std::max(from,l.from)-from)*rate));
    const int n=std::max(0,int(std::llround((std::min(to,l.to)-from)*rate))-l.start);
    l.before.resize(n);l.after.resize(n);l.gain.resize(n);l.periodic.resize(n);
    return &l;
}

namespace
{
// Re-run only the requested short VC, never the user's whole source file.
juce::var compareVc(const backend::Mld5FileRenderRequest& r,const ClipData& clip,juce::String& error)
{
    const auto fail=[&](juce::String why)->juce::var{error=why;return {};};
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    auto reader = backend::createAudioReader(formats, clip.sourceFile);
    if(!reader||reader->sampleRate<=0||reader->sampleRate>384000)return fail("Cannot read VC factor source");
    const auto offset=juce::int64(std::llround(r.sourceOffsetSeconds*reader->sampleRate));
    if(r.sourceDurationSeconds<=0||r.sourceDurationSeconds>1||r.targetDurationSeconds<=0||r.targetDurationSeconds>1)
        return fail("VC factor duration outside limit");
    const int n=int(std::llround(r.sourceDurationSeconds*reader->sampleRate));
    if(offset<0||n<1||offset+n>reader->lengthInSamples||reader->numChannels>2||!reader->numChannels)
        return fail("VC factor source outside crop");
    juce::AudioBuffer<float> pcm(int(reader->numChannels),n);
    if(!reader->read(&pcm,0,n,offset,true,true))return fail("Cannot decode VC factor crop");
    backend::Mld5RenderRequest probe;probe.input=&pcm;probe.sampleRate=reader->sampleRate;
    probe.framePeriodMs=r.framePeriodMs;
    probe.sourceMidi=r.sourceMidi;probe.targetMidi=r.targetMidi;probe.timeMap=r.timeMap;
    probe.targetSamples=int(std::llround(r.targetDurationSeconds*probe.sampleRate));
    probe.mld5UseNativeGrid=r.mld5UseNativeGrid;
    if(probe.timeMap.empty())probe.timeMap={{0.,0.},{r.targetDurationSeconds,r.sourceDurationSeconds}};
    if(probe.timeMap.size()<2||probe.sourceMidi.empty()||probe.targetMidi.size()!=probe.sourceMidi.size())
        return fail("VC factor test requires pitch and time map");
    for(size_t i=1;i<probe.timeMap.size();++i)
        if(probe.timeMap[i].sourceSeconds<=probe.timeMap[i-1].sourceSeconds
           ||probe.timeMap[i].targetSeconds<=probe.timeMap[i-1].targetSeconds)return fail("Non-increasing VC clock");
    juce::var variants(new juce::DynamicObject());auto* v=variants.getDynamicObject();
    v->setProperty("rate",probe.sampleRate);v->setProperty("start",clip.startSeconds);
    for(const auto* mode:{"as-requested","unity-pitch","affine","remeasured-period"})
    {
        auto test=probe;
        if(juce::String(mode)=="unity-pitch")test.targetMidi=test.sourceMidi;
        if(juce::String(mode)=="affine")
        {
            test.timeMap={probe.timeMap.front(),probe.timeMap.back()};
            // Reproject measured source F0 to the affine clock; leave intended target unchanged.
            const auto* values=&probe.sourceMidi;
            for(std::size_t j=0;j<test.sourceMidi.size();++j)
            {
                const auto t=j*test.framePeriodMs*.001;
                const auto a=test.timeMap.front(),b=test.timeMap.back();
                const auto s=a.sourceSeconds+(t-a.targetSeconds)*(b.sourceSeconds-a.sourceSeconds)/(b.targetSeconds-a.targetSeconds);
                const auto next=std::upper_bound(probe.timeMap.begin(),probe.timeMap.end(),s,[](double x,const auto& k){return x<k.sourceSeconds;});
                const auto k=std::clamp(std::distance(probe.timeMap.begin(),next),std::ptrdiff_t(1),std::ptrdiff_t(probe.timeMap.size()-1));
                const auto x=probe.timeMap[std::size_t(k-1)],y=probe.timeMap[std::size_t(k)];
                const auto old=x.targetSeconds+(s-x.sourceSeconds)*(y.targetSeconds-x.targetSeconds)/(y.sourceSeconds-x.sourceSeconds);
                const auto index=std::clamp(old*1000./test.framePeriodMs,0.,double(values->size()-1));
                const int i=int(index),ii=std::min(i+1,int(values->size())-1);
                const auto lo=float((*values)[i]),hi=float((*values)[ii]);
                test.sourceMidi[j]=test.sourceMidi[j]>0.f&&lo>0.f&&hi>0.f?lo+float(index-i)*(hi-lo):0.f;
            }
        }
        if(juce::String(mode)=="remeasured-period")
        {
            juce::Array<juce::var> estimates;
            for(std::size_t j=0;j<test.sourceMidi.size();++j)
            {
                const auto original=test.sourceMidi[j];
                if(!(original>=20.f&&original<=120.f)||j>=test.targetMidi.size()||test.targetMidi[j]<=0.f){estimates.add(juce::var{});continue;}
                const auto t=j*test.framePeriodMs*.001;
                const auto next=std::upper_bound(test.timeMap.begin(),test.timeMap.end(),t,[](double x,const auto& k){return x<k.targetSeconds;});
                const auto k=std::clamp(next-test.timeMap.begin(),std::ptrdiff_t(1),std::ptrdiff_t(test.timeMap.size()-1));
                const auto a=test.timeMap[std::size_t(k-1)],b=test.timeMap[std::size_t(k)];
                const auto at=a.sourceSeconds+(t-a.targetSeconds)*(b.sourceSeconds-a.sourceSeconds)/(b.targetSeconds-a.targetSeconds);
                const int center=int(std::llround(at*test.sampleRate));
                const double expected=test.sampleRate/(440.*std::exp2((original-69.)/12.));
                const int low=std::max(2,int(expected*.88)),high=int(std::ceil(expected*1.14)),half=int(expected*1.5);
                if(center-half-high/2<0||center+half+(high+1)/2>=n){estimates.add(juce::var{});continue;}
                const auto score=[&](int lag)
                {
                    double sx=0,sy=0,xx=0,yy=0,xy=0;
                    for(int i=center-half;i<center+half;++i)
                    {
                        const int j0=i-lag/2;
                        const double x=pcm.getSample(0,j0),y=pcm.getSample(0,j0+lag);
                        sx+=x;sy+=y;xx+=x*x;yy+=y*y;xy+=x*y;
                    }
                    xx-=sx*sx/(2*half);yy-=sy*sy/(2*half);xy-=sx*sy/(2*half);
                    return std::min(xx,yy)>1.e-4?xy/std::sqrt(xx*yy):0.;
                };
                double best=0.;int lag=0;
                for(int i=low;i<=high;++i)if(const auto match=score(i);match>best){best=match;lag=i;}
                if(best<.94||lag<=low||lag>=high){estimates.add(juce::var{});continue;}
                const auto l=score(lag-1),right=score(lag+1),den=l+right-2*best;
                const auto period=lag+(den<-1.e-9?std::clamp(.5*(l-right)/den,-.5,.5):0.);
                test.sourceMidi[j]=original+float(12.*std::log2(expected/period));
                estimates.add(test.sourceMidi[j]);
            }
            v->setProperty("remeasuredSourceMidi",estimates);
        }
        juce::String dspError;
        const auto sound=backend::Mld5Renderer{}.render(test,&dspError);
        if(sound.getNumSamples()!=test.targetSamples)return fail("VC factor DSP: "+dspError);
        juce::Array<juce::var> mono;
        for(int i=0;i<sound.getNumSamples();++i)mono.add(sound.getSample(0,i));
        v->setProperty(mode,mono);
    }
    return variants;
}
}

void NativeSeamTrace::controls(const std::string& track,const ClipData& clip,
                               const backend::Mld5FileRenderRequest& r,
                               const juce::String& assignment,const juce::String& session)
{
    auto* l=lane(track,clip);
    const double dt=r.framePeriodMs*.001;
    if(!l||dt<=0)return;
    juce::var details(new juce::DynamicObject());
    auto* info=details.getDynamicObject();
    info->setProperty("frameMs",r.framePeriodMs);
    info->setProperty("sourceDuration",r.sourceDurationSeconds);
    info->setProperty("clipGain",clip.gain);
    info->setProperty("crossfadeIn",clip.crossfadeInSeconds);
    info->setProperty("crossfadeOut",clip.crossfadeOutSeconds);
    if(const auto& a=clip.mld5OriginalAnalysis)
    {
        juce::var original(new juce::DynamicObject());auto* o=original.getDynamicObject();
        o->setProperty("element",int(a->elementObject));o->setProperty("itemStart",juce::int64(a->sourceItemStartSample));
        o->setProperty("itemSamples",juce::int64(a->sourceItemSampleCount));o->setProperty("rate",a->sourceSampleRate);
        o->setProperty("resolution",a->periods.resolution);
        o->setProperty("rawStart",a->periods.rawStart?juce::var(*a->periods.rawStart):juce::var{});
        o->setProperty("periodCount",int(a->periods.values.size()));
        o->setProperty("mpdSha256",a->mpdSha256);o->setProperty("importedMediaSha256",a->resolvedMediaSha256);
        o->setProperty("sourceObject",int(a->sourceObject));o->setProperty("itemObject",int(a->sourceItemObject));
        if(a->periods.values.size()<=4096)
        {
            juce::Array<juce::var> periods;
            for(float v:a->periods.values)periods.add(v);
            o->setProperty("periods",periods);
        }
        info->setProperty("originalAnalysis",original);
    }
    l->details=details;
    l->session=session.isNotEmpty()?session:clip.id;
    l->assignment=assignment;
    l->nativeGrid=r.mld5UseNativeGrid;
    for(const auto& p:r.timeMap)
    {
        juce::Array<juce::var> row;row.add(p.targetSeconds);row.add(p.sourceSeconds);l->clock.add(row);
    }
    for(float f:r.mld5SourceMidiHint)if(f>0)++l->voicedHints;
    for(const auto& note:clip.notes)
    {
        juce::var v(new juce::DynamicObject());auto& props=*v.getDynamicObject();
        props.setProperty("note",note.id);props.setProperty("label",note.label);
        juce::Array<juce::var> envelope;
        for(const auto& point:note.amplitudeEnvelope)
        {
            juce::Array<juce::var> pair;pair.add(point.timeSeconds);pair.add(point.gainDb);envelope.add(pair);
        }
        props.setProperty("gain",note.gain);props.setProperty("gainEnvelope",envelope);
        props.setProperty("consonantSeconds",note.consonantSeconds);
        props.setProperty("from",clip.startSeconds+note.startSeconds);
        props.setProperty("to",clip.startSeconds+note.startSeconds+note.durationSeconds);
        const bool vc=note.pronunciationKind==PronunciationKind::transition;
        props.setProperty("transition",vc);l->notes.add(v);
        if(vc&&note.id.isNotEmpty()&&note.id==juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_VC_FACTOR_NOTE",{}))
            l->factor=compareVc(r,clip,factorError);
    }
    const auto first=std::size_t(std::max(0.,std::floor((from-clip.startSeconds)/dt)));
    for(auto n=first;n<r.targetMidi.size() && clip.startSeconds+n*dt<=to;++n)
    {
        const auto t=n*dt;
        double src=t*r.sourceDurationSeconds/std::max(.00001,r.targetDurationSeconds);
        if(r.timeMap.size()>1)
        {
            const auto end=std::upper_bound(r.timeMap.begin(),r.timeMap.end(),t,
                [](double a,const auto& p){return a<p.targetSeconds;});
            const auto right=std::clamp(end,r.timeMap.begin()+1,r.timeMap.end()-1);
            const auto& b=*right;
            const auto& a=*(right-1);
            const double f=std::clamp((t-a.targetSeconds)/std::max(1.e-12,b.targetSeconds-a.targetSeconds),0.,1.);
            src=a.sourceSeconds+(b.sourceSeconds-a.sourceSeconds)*f;
        }
        juce::Array<juce::var> row;
        row.add(clip.startSeconds+t);row.add(r.sourceOffsetSeconds+src);
        row.add(n<r.sourceMidi.size()?r.sourceMidi[n]:0.f);row.add(r.targetMidi[n]);
        row.add(n<r.noteGain.size()?r.noteGain[n]:1.f);
        const auto ref=nativeReferencePitchAt(clip,r.sourceOffsetSeconds+src);
        row.add(ref?juce::var(ref->voiced?ref->midi:0.f):juce::var{});
        l->controls.add(row);
    }
}

namespace
{
bool writeSeamTap(const juce::File& file,const NativeSeamTrace::Lane& l)
{
    juce::TemporaryFile temporary(file);
    auto stream=temporary.getFile().createOutputStream();
    if(!stream)return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(),48000,2,32,{},0));
    if(!writer)return false;
    stream.release();
    const float* channels[]={l.before.data(),l.after.data()};
    if(!writer->writeFromFloatArrays(channels,2,int(l.before.size())))return false;
    writer.reset();
    return temporary.overwriteTargetFileWithTemporary();
}
double seamRms(const std::vector<float>& pcm,int start,int end)
{
    start=std::max(0,start);end=std::min(int(pcm.size()),end);
    if(start>=end)return 0;
    double sum=0;for(int i=start;i<end;++i)sum+=double(pcm[i])*pcm[i];
    return std::sqrt(sum/(end-start));
}
}

float NativeSeamTrace::adjustedWeight(const Lane& l,double time,float weight) const
{
    if(!l.supportLength)return weight;
    const int n=int(std::llround((time-l.supportTime)*rate));
    const auto share=NativeMld5HandoverSupport{l.supportLength}.outgoingShare(n);
    return weight*(1.f-share)+(l.outgoing?share:0.f);
}

bool NativeSeamTrace::write(const juce::File& out,juce::DynamicObject& report)
{
    const auto phaseTrial=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_ENGINE_PHASE_TRIAL",{}).trim();
    const auto focus=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_OWNER_TAP_AT",{}).trim();
    const bool supportTrial=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_HANDOVER_SUPPORT",{})=="1";
    const auto factorId=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_VC_FACTOR_NOTE",{});
    const bool wantVc=factorId.isNotEmpty()||juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_VC_TAPS",{})=="1";
    juce::Array<juce::var> owners,edges,pairs,triples,vcTaps,installed,taps;
    std::vector<Lane*> active;
    for(auto& item:lanes)
        if(item.second.backend.isNotEmpty()&&!item.second.before.empty())active.push_back(&item.second);
    if(active.empty())return false;
    std::stable_sort(active.begin(),active.end(),[](const Lane* a,const Lane* b){
        return a->track==b->track?a->from<b->from:a->track<b->track;
    });
    for(const auto* lanePtr:active)
    {
        const auto& l=*lanePtr;
        auto* row=new juce::DynamicObject();owners.add(juce::var(row));
        const auto file=out.getChildFile("owner-"+juce::String(owners.size())+".wav");
        if(!writeSeamTap(file,l))return false;
        row->setProperty("track",l.track);row->setProperty("clip",l.id);row->setProperty("backend",l.backend);
        row->setProperty("source",l.source);row->setProperty("sourceOffset",l.sourceOffset);
        row->setProperty("renderRateHz",l.sourceRate);row->setProperty("from",l.from);row->setProperty("to",l.to);
        row->setProperty("tap",file.getFileName());row->setProperty("tapStartSample",l.start);
        row->setProperty("fadeIn",l.fadeIn); row->setProperty("fadeOut",l.fadeOut);
        row->setProperty("controls",l.controls);row->setProperty("hasPeriodicEvidence",l.hasPeriodic);
        if(const auto* props=l.details.getDynamicObject())
            for(const auto& p:props->getProperties())row->setProperty(p.name,p.value);
        row->setProperty("assignment",l.assignment);row->setProperty("session",l.session);
        row->setProperty("notes",l.notes);row->setProperty("clock",l.clock);
        row->setProperty("mld5UseNativeGrid",l.nativeGrid);row->setProperty("voicedHintFrames",l.voicedHints);
        if(wantVc)for(const auto& note:l.notes)
        {
            const double start=note["from"],end=note["to"];
            if(!bool(note["transition"])||start<from||end>to||end-start<.025-1.e-8||end-start>.1+1.e-8)continue;
            if(factorId.isNotEmpty()&&note["note"].toString()!=factorId)continue;
            if(vcTaps.size()>=16)break;
            const int lo=std::max(0,int(std::ceil((start-from)*rate))-l.start);
            const int hi=std::min(int(l.before.size()),int(std::floor((end-from)*rate))-l.start);
            if(lo>=hi)continue;
            juce::var item(new juce::DynamicObject());auto& tap=*item.getDynamicObject();
            tap.setProperty("note",note["note"]);tap.setProperty("start",from+(l.start+lo)/double(rate));tap.setProperty("end",end);
            juce::Array<juce::var> wet,periodic;
            for(int k=lo;k<hi;++k){wet.add(l.before[k]);periodic.add(int(l.periodic[k]));}
            tap.setProperty("wet",wet);tap.setProperty("periodic",periodic);
            tap.setProperty("request",owners.getLast());
            if(l.factor.isObject())tap.setProperty("factor",l.factor);
            vcTaps.add(item);
        }
        auto* edge=new juce::DynamicObject();edges.add(juce::var(edge));edge->setProperty("clip",l.id);
        juce::Array<juce::var> frames;
        for(int n=0;n<int(l.gain.size());n+=48)
        {
            juce::Array<juce::var> cols;
            cols.add(from+(l.start+n)/double(rate));cols.add(l.gain[n]);
            cols.add(seamRms(l.before,n,n+48));cols.add(seamRms(l.after,n,n+48));
            cols.add(l.hasPeriodic?int(l.periodic[n]):-1);frames.add(cols);
        }
        edge->setProperty("frames",frames);
    }
    for(std::size_t i=0;i<active.size();++i)for(std::size_t j=i+1;j<active.size();++j)
    {
        auto& a=*active[i];auto& b=*active[j];
        if(a.track!=b.track||b.from>a.to+.00001)break;
        const int off=b.start-a.start;
        const int count=std::min(int(a.after.size())-off,int(b.after.size()));
        if(count<0)continue;
        auto* pair=new juce::DynamicObject();pairs.add(juce::var(pair));
        pair->setProperty("left",a.id);pair->setProperty("right",b.id);
        pair->setProperty("from",from+b.start/double(rate));pair->setProperty("samples",count);
        pair->setProperty("sameMediaPath",a.source.isNotEmpty()&&a.source==b.source);
        pair->setProperty("beforeJoinRms",seamRms(a.after,off-240,off));
        pair->setProperty("afterJoinRms",seamRms(b.after,count,count+240));
        if(focus.isNotEmpty()&&focus.getDoubleValue()>=from+b.start/double(rate)
           &&focus.getDoubleValue()<from+(b.start+count)/double(rate)&&taps.size()<4)
        {
            const auto post=std::clamp(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_OWNER_TAP_POSTROLL_SECONDS",{}).getDoubleValue(),.004,.075);
            const int first=std::max(0,b.start-192);
            const int last=std::min({first+4800,b.start+count+int(std::ceil(post*rate)),int(std::llround((to-from)*rate))});
            auto* tap=new juce::DynamicObject();taps.add(juce::var(tap));
            tap->setProperty("start",from+first/double(rate));tap->setProperty("edge",pairs.getLast());
            tap->setProperty("sampleRate",rate);
            const auto capture=[&](const juce::String& prefix,const Lane& l){
                juce::Array<juce::var> raw,wet,periodic;
                for(int k=first;k<last;++k)
                {
                    const int n=k-l.start;const bool valid=n>=0&&n<int(l.before.size());
                    raw.add(valid?l.before[n]:0.f);wet.add(valid?l.after[n]:0.f);periodic.add(valid?int(l.periodic[n]):0);
                }
                tap->setProperty(prefix+"Raw",raw);tap->setProperty(prefix+"Weighted",wet);tap->setProperty(prefix+"Periodic",periodic);
            };
            capture("left",a);capture("right",b);
        }
        if(count==0)
        {
            pair->setProperty("edgeJump",std::abs(a.after.back()-b.after.front()));
            continue;
        }
        double aa=0,bb=0,ab=0;
        for(int n=0;n<count;++n)
        {
            const double u=a.after[off+n],v=b.after[n];
            aa+=u*u;bb+=v*v;ab+=u*v;
        }
        if(aa>1.e-16 && bb>1.e-16)
        {
            pair->setProperty("correlation",ab/std::sqrt(aa*bb));
            pair->setProperty("sumVsIncoherentDb",10.*std::log10(std::max(1.e-12,(aa+bb+2*ab)/(aa+bb))));
        }
        pair->setProperty("sumRms",std::sqrt(std::max(0.,aa+bb+2*ab)/count));
        if(a.hasPeriodic && b.hasPeriodic)
        {
            const auto part=[&](const auto& v,int pos){return std::span(v).subspan(pos,count);};
            const auto phase=backend::planMld5OverlapPhase(part(a.before,off),part(b.before,0),
                part(a.periodic,off),part(b.periodic,0),part(a.gain,off),part(b.gain,0));
            juce::Array<juce::var> knots;
            for(const auto& k:phase.knots){juce::Array<juce::var> p;p.add(k.sample);p.add(k.lag);knots.add(p);}
            pair->setProperty("candidatePhaseLagSamples",knots);
            const auto at=focus.getDoubleValue();
            const bool selected=phaseTrial=="all"||(phaseTrial=="1"&&focus.isNotEmpty()
                &&at>=from+b.start/double(rate)&&at<from+(b.start+count)/double(rate));
            if(selected&&phase.knots.size()>=2)
            {
                std::vector<float> left(count),right(count);
                std::size_t next=1;
                for(int n=1;n<count-1;++n)
                {
                    while(n>phase.knots[next].sample)++next;
                    const auto u=phase.knots[next-1],v=phase.knots[next];
                    const float lag=u.lag+(v.lag-u.lag)*float(n-u.sample)/float(v.sample-u.sample);
                    const int radius=int(std::ceil(std::abs(lag)))+1;
                    const auto lg=a.gain[off+n],rg=b.gain[n];
                    if(!lag||n<radius||n+radius>=count||lg<.02f||rg<.02f)continue;
                    bool wet=true;
                    for(int k=n-radius;k<=n+radius;++k)wet&=a.periodic[off+k]&&b.periodic[k];
                    if(wet){left[n]=-lag*rg/(lg+rg);right[n]=lag*lg/(lg+rg);}
                }
                float slope=0.f;
                for(int n=1;n<count;++n)slope=std::max({slope,std::abs(left[n]-left[n-1]),std::abs(right[n]-right[n-1])});
                const auto freeRegion=[&](const Lane& l,int start){
                    return l.phaseShift.empty()||std::all_of(l.phaseShift.begin()+start,l.phaseShift.begin()+start+count,[](float v){return v==0;});
                };
                if(slope>0&&freeRegion(a,off)&&freeRegion(b,0))
                {
                    const bool fixed=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_FIXED_PHASE",{})=="1";
                    const bool pitchGuard=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_PHASE_PITCH_GUARD","1")!="0";
                    const auto scale=fixed||!pitchGuard?1.f:std::min(1.f,.017f/slope);
                    a.phaseShift.resize(a.before.size());b.phaseShift.resize(b.before.size());
                    if(fixed)
                    {
                        const auto peak=std::size_t(std::max_element(right.begin(),right.end(),
                            [](float x,float y){return std::abs(x)<std::abs(y);})-right.begin());
                        const auto u=left[peak],v=right[peak];
                        if(v==0.f)continue;
                        const int radius=int(std::ceil(std::max(std::abs(u),std::abs(v))))+2;
                        a.fixedMix.resize(a.before.size());b.fixedMix.resize(b.before.size());
                        int run=0;
                        for(int n=0;n<count;++n)
                        {
                            bool wet=n>=radius&&n+radius<count;
                            for(int k=n-radius;wet&&k<=n+radius;++k)wet=a.periodic[off+k]&&b.periodic[k];
                            const float mix=wet?std::clamp(right[n]/v,0.f,1.f):0.f;
                            run=mix>0?run+1:0;
                            a.fixedMix[off+n]=mix*std::min(1.f,run/48.f);
                        }
                        run=0;
                        for(int n=count-1;n>=0;--n)
                        {
                            auto& mix=a.fixedMix[off+n];run=mix>0?run+1:0;
                            mix*=std::min(1.f,run/48.f);b.fixedMix[n]=mix;
                            if(mix>0){a.phaseShift[off+n]=u;b.phaseShift[n]=v;}
                        }
                        pair->setProperty("fixedPhase",true);
                    }
                    else for(int n=0;n<count;++n){a.phaseShift[off+n]=left[n]*scale;b.phaseShift[n]=right[n]*scale;}
                    pair->setProperty("trialPhaseScale",scale);installed.add(pairs.getLast());trialPrepared=true;
                }
            }
        }
        // Test only consecutive three-owner windows. Recommendations never alter the exported mix.
        if(j==i+1 && j+1<active.size())
        {
            auto& c=*active[j+1];
            if(a.track!=c.track||a.memberId!=b.precedingMember||c.memberId!=b.followingMember||b.bridgeTime<from||b.bridgeTime>=to||!a.hasPeriodic||!b.hasPeriodic||!c.hasPeriodic)continue;
            const auto cut=int(std::llround((b.bridgeTime-from)*rate));
            if(cut<std::max({a.start,b.start,c.start})||cut>=a.start+int(a.before.size())
               ||cut>=b.start+int(b.before.size())||cut>=c.start+int(c.before.size()))continue;
            const auto tail=[&](const Lane& l){return std::span(l.before).subspan(cut-l.start);};
            auto* triple=new juce::DynamicObject();triples.add(juce::var(triple));
            triple->setProperty("outgoing",a.id);triple->setProperty("bridge",b.id);triple->setProperty("incoming",c.id);
            const int length=planNativeMld5HandoverSupport(tail(a),tail(b),tail(c)).endSample;
            triple->setProperty("candidateSupportSamples",length);
            if(supportTrial&&length>0&&!a.supportLength&&!b.supportLength&&!c.supportLength)
            {
                for(auto* l:{&a,&b,&c}){l->supportTime=b.bridgeTime;l->supportLength=length;l->outgoing=l==&a;}
                if(!out.getChildFile("support-trial.txt").appendText(juce::String(b.bridgeTime,15)+"\n"+juce::String(length)+"\n"))return false;
                trialPrepared=true;
            }
        }
    }
    report.setProperty("owners",owners);report.setProperty("overlaps",pairs);report.setProperty("handoverCandidates",triples);
    report.setProperty("tapChannels","left=pre-mixer mono, right=post-gain mono before limiter");
    report.setProperty("controlsColumns","time, sourceTime, sourceMidi, targetMidi, noteGain, fileMidiAtSameClock");
    report.setProperty("edgeColumns","time, gain, beforeRms, afterRms, periodic (-1=unobserved)");
    const auto save=[&](const char* name,const juce::var& v){return out.getChildFile(name).replaceWithText(juce::JSON::toString(v));};
    if(wantVc&&!save("vc-owner-taps.json",vcTaps))return false;
    if(factorId.isNotEmpty()&&(vcTaps.size()!=1||!vcTaps[0].hasProperty("factor")))
    {factorError="Expected one VC owner of 25 to 100 ms within the diagnostic interval";return false;}
    if(phaseTrial.isNotEmpty()&&!save("installed-phase-pairs.json",installed))return false;
    return save("source-sessions.json",owners)&&save("mixer-owner-taps.json",focus.isNotEmpty()?taps:owners)&&save("mixer-edge-gains.json",edges)&&save("mixer-overlap-correlation.json",pairs);
}

// Validate the actual stereo export, including third owners, pan and limiter.
static bool verifySeamTrial(const juce::File& out,const juce::var& report)
{
    const auto pairs=report.getProperty("overlaps",{});
    if(!pairs.isArray())return false;
    juce::AudioFormatManager fm;fm.registerBasicFormats();
    const auto read=[&](const char* name,juce::AudioBuffer<float>& buf){
        std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(out.getChildFile(name)));
        if(!reader||reader->lengthInSamples<=0||reader->lengthInSamples>480002||reader->numChannels!=2||reader->sampleRate!=48000.)return false;
        buf.setSize(2,int(reader->lengthInSamples));return reader->read(&buf,0,buf.getNumSamples(),0,true,true);
    };
    juce::AudioBuffer<float> mixBefore,mixAfter;
    if(!read("render.wav",mixBefore)||!read("trial.wav",mixAfter)||mixBefore.getNumSamples()!=mixAfter.getNumSamples())return false;
    const int captureCount=mixBefore.getNumSamples();
    for(const auto& pair:*pairs.getArray())
    {
        if(!pair.hasProperty("trialPhaseScale"))continue;
        const int lead=int(std::llround((double(pair["from"])-double(report["rangeFrom"]))*48000.));
        const int count=int(pair["samples"]);
        if(lead<0||count<=0||lead+count>captureCount)return false;
        constexpr int window=192;
        bool accepted=true;
        for(int c=0;c<2;++c)
        {
            const auto* x=mixBefore.getReadPointer(c)+lead;const auto* y=mixAfter.getReadPointer(c)+lead;
            float a=0,b=0;
            for(int i=1;i<count;++i){a=std::max(a,std::abs(x[i]-x[i-1]));b=std::max(b,std::abs(y[i]-y[i-1]));}
            if(b>a*1.05f+.003f)return false;
        }
        for(int i=lead;i+window<=lead+count;i+=48)
        {
            double a=0,b=0;
            for(int n=i;n<i+window;++n)for(int c=0;c<2;++c)
            {
                const auto x=mixBefore.getSample(c,n),y=mixAfter.getSample(c,n);
                a+=x*x;b+=y*y;
            }
            if(a>.0001&&b<a*.631)return false;
        }
        if(!bool(pair.getProperty("fixedPhase",false)))continue;
        // Fixed-rate reads can still exchange the dominant mixed period.
        // Compare the same windows in the actual before/after stereo mix;
        // ambiguous or unsupported frames are not inferred to be pitch.
        const auto period=[](const juce::AudioBuffer<float>& pcm,int i)->double
        {
            constexpr int half=240;
            std::array<double,322> scores{};
            for(int lag=88;lag<322;++lag)
            {
                double x=0,y=0,xx=0,yy=0,xy=0;
                for(int j=i-half;j<i+half;++j)
                {
                    const int a=j-lag/2,b=a+lag;
                    const double u=.5*(pcm.getSample(0,a)+pcm.getSample(1,a));
                    const double v=.5*(pcm.getSample(0,b)+pcm.getSample(1,b));
                    x+=u;y+=v;xx+=u*u;yy+=v*v;xy+=u*v;
                }
                xx-=x*x/(2*half);yy-=y*y/(2*half);
                if(std::min(xx,yy)>1.e-4)scores[lag]=(xy-x*y/(2*half))/std::sqrt(xx*yy);
            }
            const auto peak=[&](int k){return scores[k]>scores[k-1]&&scores[k]>=scores[k+1];};
            double best=.8;
            for(int k=89;k<=320;++k)if(peak(k))best=std::max(best,scores[k]);
            for(int k=89;k<=320;++k)if(peak(k)&&scores[k]>=.8&&scores[k]>=best-.025)
            {
                const auto d=scores[k-1]-2*scores[k]+scores[k+1];
                return k+(d< -1.e-9 ? .5*(scores[k-1]-scores[k+1])/d : 0.);
            }
            return 0.;
        };
        double previousBefore=0.,previousAfter=0.;
        for(int i=lead;i<lead+count;i+=96)
        {
            if(i<401||i+401>=captureCount)continue;
            const auto before=period(mixBefore,i),after=period(mixAfter,i);
            if(before>0.&&after>0.&&previousBefore>0.&&previousAfter>0.)
            {
                const auto originalJump=1200.*std::abs(std::log2(before/previousBefore));
                const auto candidateJump=1200.*std::abs(std::log2(after/previousAfter));
                if(candidateJump>80.&&candidateJump>originalJump+40.){accepted=false;break;}
            }
            previousBefore=before;previousAfter=after;
        }
        if(!accepted)return false;
    }
    return true;
}

int runNativeSeamDiagnostic(const juce::StringArray& args)
{
    if(args.size()<5||args.size()>8)return 4;
    const juce::File input(args[1].unquoted()),out(args[4].unquoted());
    if(!input.existsAsFile()||out.createDirectory().failed())return 4;
    const auto log=out.getChildFile("stages.txt");
    const auto fail=[&](juce::String error){log.appendText("FAILED: "+error+"\n");std::cerr<<error<<std::endl;return 4;};
    if(out.getChildFile("report.json").exists()||out.getChildFile("render.wav").exists()||out.getChildFile("trial.wav").exists())return 4;
    log.replaceWithText("Read-only native seam diagnostic\n");
    const auto seconds=[](juce::String text)
    {
        const auto s=text.unquoted().trim().toStdString();double v=0;
        const auto r=std::from_chars(s.data(),s.data()+s.size(),v);
        return r.ec==std::errc{}&&r.ptr==s.data()+s.size()&&std::isfinite(v)?v:-1.;
    };
    const auto begin=seconds(args[2]),end=seconds(args[3]);
    if(begin<0||end<=begin||end-begin>10.||end>1.e8)return fail("Expected a 0-10 s window with nonnegative start");
    const auto mode=args.size()>6?args[6].unquoted():"project";
    const auto hnsep=args.size()>5?args[5].unquoted():"project";
    if(hnsep!="project"&&hnsep!="off")return fail("HNSEP override unavailable on this build");
    if(mode!="project"&&mode!="world"&&mode!="mld5"&&mode!="mld3"&&mode!="mld3-smooth"&&mode!="nsf-owners"&&mode!="nsf-splice")
        return fail("Unknown native backend");
    // UI overrides are parsed only inside this dedicated command-line process.
    const auto flags=juce::StringArray::fromTokens(args[7].unquoted(),",","");
    if(args.size()==8)
    {
        if(!flags.contains("ui")||(flags.contains("native")&&flags.contains("legacy")))return fail("Invalid diagnostic options");
        const auto set=[](const char* key,const char* val){
           #if JUCE_WINDOWS
            return _putenv_s(key,val)==0;
           #else
            return setenv(key,val,1)==0;
           #endif
        };
        for(const auto& f:flags)
        {
            if(f=="ui")continue;
            const bool ok=f=="phase"?set("HACHI_SEAM_ENGINE_PHASE_TRIAL","all"):
                f=="support"?set("HACHI_SEAM_TEST_HANDOVER_SUPPORT","1"):
                f=="continuous"?set("HACHI_SEAM_TEST_CONTINUOUS","1"):
                f=="strict"?set("HACHI_MLD5_TEST_STRICT_UV","1"):
                f=="vc"?set("HACHI_SEAM_VC_TAPS","1")&&set("HACHI_MLD5_TEST_VOICED_OVERLAP","1"):
                f=="native"||f=="legacy"?set("HACHI_SEAM_MLD5_GRID",f.toRawUTF8()):false;
            if(!ok||mode!="mld5")return fail("Invalid MLD5 diagnostic option: "+f);
        }
    }
    const auto grid=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_MLD5_GRID",{}).trim();
    if(grid.isNotEmpty()&&grid!="native"&&grid!="legacy")return fail("MLD5 grid must be native or legacy");
    const auto only=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TRACK",{}).trim();
    const auto sha=juce::SHA256(input).toHexString();
    ProjectModel model;juce::String error;
    ProjectData data;
    if(input.hasFileExtension("mpd"))
    {
        auto imported=backend::MelodyneImporter::importProject(input,error);
        if(!imported)return fail(error);
        if(!imported->missingFiles.isEmpty())return fail("Missing MPD media: "+imported->missingFiles.joinIntoString(", "));
        data=std::move(imported->project);
        for(auto& track:data.tracks)if(track.compose)track.trackType=TrackType::hachi;
    }
    else
    {
        if(!model.load(input,error))return fail(error);
        data=model.snapshot();
    }
    std::erase_if(data.tracks,[&](const auto& t){
        return !trackShowsAllNativeRegions(t)||t.referenceOnly||
            (only.isNotEmpty()&&only!=t.id&&only!=t.name);});
    if(data.tracks.empty())return fail("No matching native track");
    for(auto& t:data.tracks)
    {
        if(only.isNotEmpty()){t.muted=false;t.solo=true;}
        if(mode!="project")
        {
            t.pitchAlgorithm=mode=="mld3"?PitchAlgorithm::mld3:mode=="mld3-smooth"?PitchAlgorithm::mld3Smooth:
                mode=="mld5"?PitchAlgorithm::mld5:mode=="world"?PitchAlgorithm::world:PitchAlgorithm::nsfHifigan;
            if(mode!="mld5"&&mode!="world")
                t.renderOrder=mode=="nsf-splice"?RenderOrder::stretchSpliceThenPitch:RenderOrder::processThenSplice;
            if(mode=="nsf-splice")t.stretchAlgorithm=StretchAlgorithm::variableMelHop;
        }
        if(t.pitchAlgorithm==PitchAlgorithm::mld5)
        {
            // A raw MPD has no Hachi track preferences yet. Initialise it once,
            // exactly as the editor does. A comparison over a saved track must
            // keep its actual scheduling choices through the scoped codec.
            if(input.hasFileExtension("mpd"))initialiseMld5RenderPolicy(t);
            t.mld5RenderPolicyInitialized=true;
            if(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_MLD5_PROCESS_FIRST",{})=="1")
                t.renderOrder=RenderOrder::processThenSplice;
            if(grid.isNotEmpty())t.mld5UseNativeGrid=grid=="native";
            if(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_CONTINUOUS",{})=="1")t.mergeContiguousSource=true;
        }
    }
    // Keep whole source owners and their linked peers. Never trim a request to the WAV window.
    std::set<juce::String> retained;
    const auto beginRange=begin,endRange=end;
    using Key=std::tuple<juce::String,juce::String,juce::String>;
    std::map<juce::String,Key> noteOwners;std::set<Key> selected;

    for(const auto& track:data.tracks)for(const auto& parent:track.clips)
    {
        const auto visit=[&](const ClipData& owner,bool compound)
        {
            const Key key{track.id,parent.id,owner.id};
            const auto origin=parent.startSeconds+(compound?owner.startSeconds:0.);
            const auto begin=origin+owner.audioStartSeconds,end=begin+owner.audioLength();
            if(begin<endRange&&end>beginRange)selected.insert(key);
            for(const auto& n:parent.notes)if(!compound||n.clipPartId==owner.id)
            {noteOwners[n.id]=key;}
        };
        if(parent.parts.empty())visit(parent,false);else for(const auto& p:parent.parts)visit(p,true);
    }
    // Include whole original virtual/source-owner closure, never a partial DSP
    // owner crop. A group outside the requested WAV interval may share an owner.
    bool changed=true;
    while(changed)
    {
        changed=false;
        for(const auto& track:data.tracks)for(const auto& group:track.nativeVirtualGroups)if(group.enabled)
        {
            bool include=false;
            for(const auto& id:group.orderedNoteIds)if(const auto n=noteOwners.find(id);n!=noteOwners.end())include|=selected.count(n->second)!=0;
            if(include)for(const auto& id:group.orderedNoteIds)if(const auto n=noteOwners.find(id);n!=noteOwners.end())changed|=selected.insert(n->second).second;
        }
        for(const auto& edge:data.nativeConnections)
        {
            const auto a=noteOwners.find(edge.leftNoteId),b=noteOwners.find(edge.rightNoteId);
            if(a!=noteOwners.end()&&b!=noteOwners.end()&&(selected.count(a->second)||selected.count(b->second)))
            {changed|=selected.insert(a->second).second;changed|=selected.insert(b->second).second;}
        }
    }
    for(auto& track:data.tracks)
    {
        std::erase_if(track.clips,[&](ClipData& parent){
            if(parent.parts.empty())return !selected.contains({track.id,parent.id,parent.id});
            std::erase_if(parent.parts,[&](const ClipData& part){return !selected.contains({track.id,parent.id,part.id});});
            std::erase_if(parent.notes,[&](const auto& n){return !selected.contains({track.id,parent.id,n.clipPartId});});
            return parent.parts.empty();
        });
        for(const auto& parent:track.clips)for(const auto& n:parent.notes)retained.insert(n.id);
    }
    std::erase_if(data.tracks,[](const auto& t){return t.clips.empty();});
    std::erase_if(data.nativeConnections,[&](const auto& e){return !retained.contains(e.leftNoteId)||!retained.contains(e.rightNoteId);});
    for(auto& track:data.tracks)std::erase_if(track.nativeVirtualGroups,[&](const auto& g){return std::any_of(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),[&](const auto& id){return !retained.contains(id);});});
    if(data.tracks.empty())return fail("No audio in requested interval");
    if(const auto id=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_NEUTRAL_NOTE_ENV",{}).trim();id.isNotEmpty())
    {
        int matched=0;
        for(auto& track:data.tracks)for(auto& clip:track.clips)for(auto& note:clip.notes)
            if(note.id==id){note.amplitudeEnvelope={{0.,0.f},{note.durationSeconds,0.f}};++matched;}
        if(matched!=1)return fail("Envelope ablation requires one exact note ID");
        log.appendText("Neutralised note "+id+"\n");
    }
    NativeSeamTrace trace;trace.from=std::round(begin*trace.rate)/trace.rate;trace.to=std::round(end*trace.rate)/trace.rate;
    if(trace.from>=trace.to)return fail("Window shorter than one sample");
    AudioEngine engine(false);engine.prepareToPlay(512,trace.rate);
    engine.setDiagnosticNativeSeamTrace(&trace);
    // Use a new evidence directory for each run. Never overwrite source media or a prior diagnosis.
    for(const auto& file:out.findChildFiles(juce::File::findFiles,false,"*.wav"))
        if(file.getFileName()=="render.wav"||file.getFileName().startsWith("owner-"))
            return fail("Choose a fresh diagnostic output folder");
    if(!flags.contains("ui")&&juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_EDGE_EVIDENCE",{})=="1")
    {
        const auto copy=out.getChildFile("scoped-diagnostic.hjpx");
        if(copy.exists()||!ProjectModel::saveRecoverySnapshot(data,copy,{},error))return fail("Cannot save scoped copy: "+error);
    }
    log.appendText("Preparing native owners\n");
    engine.syncProject(data,true);
    const auto deadline=juce::Time::getMillisecondCounterHiRes()+180000.;
    while(const auto progress=engine.renderProgress())
    {
        if(*progress>=.99999999)break;
        if(juce::Time::getMillisecondCounterHiRes()>deadline)return fail("Render timeout");
        juce::Thread::sleep(8);
    }
    log.appendText("Writing mixer evidence\n");
    if(!engine.exportWav(out.getChildFile("render.wav"),error,{},trace.from,trace.to,{48000,2,24}))return fail(error);
    auto* report=new juce::DynamicObject();const juce::var root(report);
    report->setProperty("options",flags.joinIntoString(","));
    report->setProperty("projectSHA256",sha);report->setProperty("backendOverride",mode);
    report->setProperty("backends",engine.activeRenderBackends());report->setProperty("sampleRate",trace.rate);
    report->setProperty("rangeFrom",trace.from);report->setProperty("rangeTo",trace.to);
    if(trace.factorError.isNotEmpty()||!trace.write(out,*report))
        return fail(trace.factorError.isNotEmpty()?trace.factorError:juce::String("No rendered owners in range or diagnostic write error"));
    if(trace.trialPrepared)
    {
        trace.trialPass=true;
        const bool backoff=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_PHASE_BACKOFF","1")!="0";
        const auto trial=out.getChildFile("trial.wav");
        bool accepted=false;
        for(int step=0;step<(backoff?3:1);++step)
        {
            if(step)for(auto& [id,l]:trace.lanes)
                for(auto& v:l.fixedMix.empty()?l.phaseShift:l.fixedMix)v*=.5f;
            if(!engine.exportWav(trial,error,{},trace.from,trace.to,{48000,2,24}))return fail(error);
            if(verifySeamTrial(out,root))
            {
                accepted=true;report->setProperty("experimentalMix","trial.wav");
                report->setProperty("phaseStrength",std::ldexp(1.,-step));break;
            }
            if(!trial.deleteFile())return fail("Could not clear rejected diagnostic mix");
        }
        if(!accepted)
        {
            report->setProperty("phaseRejected",true);
            if(!out.getChildFile("installed-phase-pairs.json").replaceWithText("[]"))return fail("Phase receipt failed");
        }
    }
    juce::var scope(new juce::DynamicObject());auto& scoped=*scope.getDynamicObject();
    scoped.setProperty("schema","hachi.native-seam-render.v1");
    scoped.setProperty("sourceProjectSHA256",sha);scoped.setProperty("backendOverride",mode);
    scoped.setProperty("rangeFrom",trace.from);scoped.setProperty("rangeTo",trace.to);
    scoped.setProperty("physicalOwners",int(selected.size()));scoped.setProperty("retainedNotes",int(retained.size()));
    juce::Array<juce::var> routes;
    for(const auto& t:data.tracks)
    {
        juce::var path(new juce::DynamicObject());auto& row=*path.getDynamicObject();
        row.setProperty("track",t.id);row.setProperty("trackGain",t.volume);row.setProperty("smoothOverlaps",t.smoothOverlaps);
        row.setProperty("normalizeVolume",t.normalizeVolume);row.setProperty("mergeContiguousSource",t.mergeContiguousSource);
        juce::Array<juce::var> groups;
        for(const auto& group:t.nativeVirtualGroups)if(group.enabled)
        {
            juce::Array<juce::var> ids;
            for(const auto& id:group.orderedNoteIds)ids.add(id);
            groups.add(ids);
        }
        row.setProperty("virtualGroups",groups);routes.add(path);
    }
    scoped.setProperty("routes",routes);
    scoped.setProperty("ownersInWindow",report->getProperty("owners"));
    if(!out.getChildFile("scope.json").replaceWithText(juce::JSON::toString(scope)))return fail("Scope receipt failed");
    if(juce::SHA256(input).toHexString()!=sha)return fail("Input project changed during diagnostic");
    if(!out.getChildFile("report.json").replaceWithText(juce::JSON::toString(root)))return fail("Report write error");
    log.appendText("OK\n");return 0;
}
}
