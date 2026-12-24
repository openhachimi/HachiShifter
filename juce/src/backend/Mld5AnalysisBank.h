#pragma once
#include "NativeAnalysisCache.h"
#include "spectral_frame.hpp"
#include <juce_cryptography/juce_cryptography.h>
#include <map>
#include <atomic>
#include <array>
#include <mutex>
#include <list>

namespace hachi::backend {
// A voice can visit a different set of source windows after every retune.
// Match the exact window presented to the FFT, including its tail, not the
// output frame number. One bounded entry per source channel, no per-grain I/O.
class Mld5AnalysisBank final:public melodyne_re::SourceSpectra {
    using Digest=std::array<unsigned char,32>;
    struct Row{size_t offset,n;};
    struct Index{std::map<Digest,Row> rows;std::weak_ptr<const acache::Block> source;};
    std::shared_ptr<const Index> index;
    std::shared_ptr<const acache::Block> storage;
    struct Spectrum{std::vector<float> packed,magnitude;};
    acache::Key key{"mld5-spectrum-v1"};
    SourceSpectra* previous=active;
    std::map<Digest,Spectrum> spectra;
    Digest current{};
    bool changed=false,loaded=false;
    size_t bytes=0;
    static constexpr size_t limit=16u*1024*1024;
    void load(){
        loaded=true;acache::Reader in(key);if(!in||in.remaining()>limit)return;
        // The byte cache owns the only persistent copy. Reuse its validated
        // immutable index by object identity, never by a path or stale address.
        static std::mutex mutex;
        static std::list<std::shared_ptr<const Index>> recent;
        storage=in.storage();const auto length=in.remaining();
        {std::scoped_lock lock(mutex);
            for(auto i=recent.begin();i!=recent.end();){
                auto block=(*i)->source.lock();if(!block){i=recent.erase(i);continue;}
                if(block==storage){index=*i;recent.splice(recent.begin(),recent,i);bytes=length;in.skip(length);in.done();++indexHits;return;}++i;
            }}
        auto parsed=std::make_shared<Index>();parsed->source=storage;
        while(in.remaining()){
            Digest id;std::uint64_t n=0,m=0;
            if(!in.raw(id.data(),id.size())||!in.get(n)||n<16||n>4096||(n&(n-1)))return;
            const size_t offset=length-in.remaining();
            if(!in.skip(n*sizeof(float))||!in.get(m)||m!=n/2||!in.skip(m*sizeof(float)))return;
            if(!parsed->rows.emplace(id,Row{offset,size_t(n)}).second)return;
        }
        if(in.done()){
            index=parsed;bytes=length;std::scoped_lock lock(mutex);
            if(index->rows.size()<=8192){recent.push_front(index);while(recent.size()>96)recent.pop_back();}
        }
    }
public:
    inline static std::atomic<std::uint64_t> reused{0};
    inline static std::atomic<std::uint64_t> indexHits{0};
    Mld5AnalysisBank(const std::vector<float>& pcm,double rate){key.add(rate);key.add(pcm);active=key.enabled()?this:nullptr;}
    ~Mld5AnalysisBank() override{active=previous;}
    bool fetch(const std::vector<float>& input,std::vector<float>& packed,std::vector<float>& magnitude)override{
        if(!loaded)load();
        const auto hash=juce::SHA256(input.data(),input.size()*sizeof(float)).getRawData();
        std::memcpy(current.data(),hash.getData(),current.size());
        if(index){auto it=index->rows.find(current);if(it!=index->rows.end()&&it->second.n==input.size()){
            const auto* row=storage->data()+it->second.offset;const auto size=input.size()*sizeof(float);
            packed.resize(input.size());magnitude.resize(input.size()/2);
            std::memcpy(packed.data(),row,size);std::memcpy(magnitude.data(),row+size+8,size/2);
            if(std::all_of(packed.begin(),packed.end(),[](float v){return std::isfinite(v);})&&
               std::all_of(magnitude.begin(),magnitude.end(),[](float v){return std::isfinite(v)&&v>=0;})){
                reused.fetch_add(1,std::memory_order_relaxed);return true;}
            return false;
        }}
        auto i=spectra.find(current);if(i==spectra.end()||i->second.packed.size()!=input.size())return false;
        packed=i->second.packed;magnitude=i->second.magnitude;reused.fetch_add(1,std::memory_order_relaxed);return true;
    }
    void remember(const std::vector<float>& packed,const std::vector<float>& magnitude)override{
        const auto length=48+sizeof(float)*(packed.size()+magnitude.size());
        if(bytes+length<=limit){spectra.emplace(current,Spectrum{packed,magnitude});bytes+=length;changed=true;}
    }
    void commit(){
        if(!changed)return;acache::Writer w;
        if(index)w.raw(storage->data(),storage->size());
        for(auto& [digest,frame]:spectra){w.raw(digest.data(),digest.size());w.put(frame.packed);w.put(frame.magnitude);}w.save(key);
    }
};
}
