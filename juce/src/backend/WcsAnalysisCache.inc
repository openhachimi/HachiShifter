// Included at file scope after the C LLSM2 declarations by both WCS frontends.
// Cache *before* phase propagation, PK, pitch mapping, edits and synthesis.
#include "WcsAnalysisCache.h"
#include <algorithm>
#include <functional>
#include <limits>

namespace hachi::wcs_cache {
using K2Chunk = std::unique_ptr<llsm_chunk,decltype(&llsm_delete_chunk)>;

inline void identifyK2(acache::Key& key, const llsm_aoptions& o, const float* pcm, int samples,
                       float rate, const float* f0, int frames, int fft) {
    key.add(LLSM_VERSION_MAJOR); key.add(LLSM_VERSION_MINOR); key.add(LLSM_VERSION_REVISION);
    key.add(rate); key.add(samples); key.add(frames); key.add(fft);
    key.add(o.thop); key.add(o.maxnhar); key.add(o.maxnhar_e); key.add(o.npsd); key.add(o.nchannel);
    key.bytes(o.chanfreq,size_t(o.nchannel-1)*sizeof(float));
    key.add(o.lip_radius); key.add(o.f0_refine); key.add(o.hm_method); key.add(o.rel_winsize);
    key.bytes(f0,size_t(frames)*sizeof(float));
    key.bytes(pcm,size_t(samples)*sizeof(float));
}

template<class IO>
bool k2Array(IO io, llsm_container* frame, int index, int count, float limit) {
    if constexpr (IO::reading) {
        auto* values=llsm_create_fparray(count);
        if (!values) return false;
        llsm_container_attach(frame,index,values,llsm_delete_fparray,llsm_copy_fparray);
    }
    auto* values=static_cast<float*>(llsm_container_get(frame,index));
    if(!values||llsm_fparray_length(values)!=count)return false;
    if(index!=LLSM_FRAME_VTMAGN)return array(io,values,count,limit);
    // A zero-magnitude bin in the logarithmic tract envelope is -inf.
    // Preserve that exact representation; do not floor the cold or warm DSP.
    if(!io.raw(values,size_t(count)))return false;
    for(int i=0;i<count;++i)if(values[i]!=-std::numeric_limits<float>::infinity()&&
        (!std::isfinite(values[i])||std::abs(values[i])>limit))return false;
    return true;
}

template<class IO>
bool k2Harmonics(IO io, llsm_hmframe* h, int count) {
    return h && h->nhar==count && array(io,h->ampl,count) && array(io,h->phse,count);
}

// Dimensions and F0 come exclusively from the caller's source and options.
// The payload has no pointers, allocation sizes or type tags. Reconstruct all
// C ownership callbacks using the same library constructors as cold analysis.
template<class IO>
bool k2Fields(IO io, K2Chunk& chunk, llsm_aoptions* o, float rate, const float* f0,
              int frames, int fft) {
    const int bins=fft/2+1;
    if constexpr (IO::reading) {
        if (size_t(frames)>io.input.remaining()/(2*sizeof(float)*o->npsd)) return false;
        std::unique_ptr<llsm_container,decltype(&llsm_delete_container)> conf(
            llsm_aoptions_toconf(o,rate*.5f),llsm_delete_container);
        if (!conf) return false;
        *static_cast<int*>(llsm_container_get(conf.get(),LLSM_CONF_NFRM))=frames;
        llsm_container_attach(conf.get(),LLSM_CONF_NSPEC,llsm_create_int(bins),llsm_delete_int,llsm_copy_int);
        chunk.reset(llsm_create_chunk(conf.get(),0));
        if (!chunk || !chunk->frames) return false;
    }
    for (int i=0;i<frames;++i) {
        const float hz=f0[i];
        if (hz!=0 && !(hz>=40.f && hz<rate*.5f)) return false;
        const int harmonics=hz>0 ? int(std::floor((rate/hz)*.5)) : 0;
        const int nh=std::min(harmonics,o->maxnhar);
        const int ne=std::min(harmonics,o->maxnhar_e);
        auto*& f=chunk->frames[i];
        if constexpr (IO::reading) {
            f=llsm_create_frame(nh,o->nchannel,ne,o->npsd);
            if (!f) return false;
            *static_cast<float*>(llsm_container_get(f,LLSM_FRAME_F0))=hz;
            llsm_container_attach(f,LLSM_FRAME_RD,llsm_create_fp(0),llsm_delete_fp,llsm_copy_fp);
        }
        if (!f) return false;
        auto* pitch=static_cast<float*>(llsm_container_get(f,LLSM_FRAME_F0));
        auto* rd=static_cast<float*>(llsm_container_get(f,LLSM_FRAME_RD));
        auto* hm=static_cast<llsm_hmframe*>(llsm_container_get(f,LLSM_FRAME_HM));
        auto* nm=static_cast<llsm_nmframe*>(llsm_container_get(f,LLSM_FRAME_NM));
        if (!pitch || *pitch!=hz || !rd || !number(io,*rd,0.f,10.f) || (hz>0 && *rd<=0)
            || !k2Harmonics(io,hm,nh) || !nm || nm->npsd!=o->npsd || nm->nchannel!=o->nchannel
            || !array(io,nm->psd,o->npsd,1000.f) || !array(io,nm->edc,o->nchannel)
            || !k2Array(io,f,LLSM_FRAME_PSDRES,o->npsd,1000.f)) return false;
        for (int c=0;c<o->nchannel;++c)
            if (!k2Harmonics(io,nm->eenv[c],ne)) return false;
        if (hz>0 && (!k2Array(io,f,LLSM_FRAME_VTMAGN,bins,1000.f)
                     || !k2Array(io,f,LLSM_FRAME_VSPHSE,nh,1.e8f))) return false;
        if (!llsm_frame_checklayer1(f)) return false;
    }
    return true;
}

inline K2Chunk analyzeK2(llsm_aoptions* options, float* pcm, int samples, float rate,
                         float* f0, int frames, int fft, const std::function<void()>& check = {}) {
    auto& o=*options;
    acache::Key key("wcs-k2-v1");
    // With refinement enabled llsm_analyze also mutates its caller's pitch
    // buffer; that different API contract must not silently reuse these data.
    const bool cache=key.enabled() && !o.f0_refine && o.hm_method==LLSM_AOPTION_HMCZT
        && frames>0 && frames<=24000 && samples>0 && fft>=64 && fft<=16384
        && o.nchannel==4 && o.chanfreq && o.maxnhar>0 && o.maxnhar<=2048
        && o.maxnhar_e==4 && o.npsd>0 && o.npsd<=8193 && rate>=8000 && rate<=192000;
    if (cache) {
        identifyK2(key,o,pcm,samples,rate,f0,frames,fft);
        acache::Reader in(key);
        K2Chunk cached(nullptr,llsm_delete_chunk);
        if (in && k2Fields(Load{in},cached,options,rate,f0,frames,fft) && in.done()) return cached;
    }
    K2Chunk result(llsm_analyze(options,pcm,samples,rate,f0,frames,nullptr),llsm_delete_chunk);
    if (check) check();
    if (!result) return result;
    llsm_chunk_tolayer1(result.get(),fft);
    if (check) check();
    if (cache) {
        acache::Writer out;
        if (k2Fields(Store{out},result,options,rate,f0,frames,fft)) out.save(key);
    }
    return result;
}
}
