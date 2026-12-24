// Layer 0 contains relative harmonic phases and the measured noise model.
// Layer 1 contains the unedited tract, glottal source, and lip response.
struct SourceModel {
    Layer source{nullptr,llsm_delete_layer0};
    Tract layer{nullptr,llsm_delete_layer1};
};

void identifyK1(acache::Key& key, const Part& part, const llsm_parameters& p,
                int fs, const std::vector<float>& sourceHz) {
    key.add(fs); key.add(fft); key.add(part.samples);
    key.add(p.a_nhop); key.add(p.a_nhar); key.add(p.a_nhare); key.add(p.a_nnos);
    key.add(p.a_f0refine); key.add(p.a_wsize); key.add(p.a_noswarp); key.add(p.a_tfft);
    key.add(p.a_mvf); key.add(p.a_nosf); key.add(p.a_nnosband);
    key.bytes(p.a_nosbandf,size_t(p.a_nnosband-1)*sizeof(float));
    key.add(sourceHz);
    key.bytes(part.pcm,size_t(part.samples)*sizeof(float));
}

template<class T> T* k1Alloc(int n) {
    return static_cast<T*>(std::calloc(size_t(n),sizeof(T)));
}

bool allocateK1(SourceModel& dst, const llsm_parameters& p, int fs, int count) {
    llsm_conf c{};
    c.nfrm=count; c.nhop=p.a_nhop; c.thop=float(p.a_nhop)/fs;
    c.nhar=p.a_nhar; c.nhare=p.a_nhare; c.nnos=p.a_nnos; c.nosf=p.a_nosf;
    c.mvf=p.a_mvf; c.noswarp=p.a_noswarp;
    c.nnosband=p.a_nnosband; c.nosbandf=p.a_nosbandf;
    dst.source.reset(llsm_create_empty_layer0(c));
    dst.layer.reset(k1Alloc<llsm_layer1>(1));
    if (!dst.source || !dst.layer) return false;
    auto& l=*dst.layer;
    l.vt_resp_magn=k1Alloc<float*>(count);
    l.vs_har_ampl=k1Alloc<float*>(count);
    l.vs_har_phse=k1Alloc<float*>(count);
    // The C destructor traverses all three arrays for every published row.
    if (!l.vt_resp_magn || !l.vs_har_ampl || !l.vs_har_phse) return false;
    l.nfrm=count; l.nfft=fft; l.fnyquist=fs/2;
    l.vs_rd=k1Alloc<float>(count);
    l.lip_resp_magn=k1Alloc<float>(fft/2+1);
    l.lip_resp_phse=k1Alloc<float>(fft/2+1);
    return l.vs_rd && l.lip_resp_magn && l.lip_resp_phse;
}

template<class IO>
bool k1Fields(IO io, SourceModel& model, const llsm_parameters& p, int fs,
              const std::vector<float>& measured) {
    using wcs_cache::array;
    constexpr int bins=fft/2+1;
    const int count=int(measured.size());
    if constexpr (IO::reading) {
        if (size_t(count) > io.input.remaining() / (sizeof(float)*p.a_nnos)
            || !allocateK1(model,p,fs,count)) return false;
    }
    auto& layer=*model.layer;
    if (model.source->conf.nfrm!=count || layer.nfrm!=count || layer.nfft!=fft
        || !array(io,layer.lip_resp_magn,bins) || !array(io,layer.lip_resp_phse,bins)
        || !array(io,layer.vs_rd,count,10.f)) return false;
    for (int i=0;i<count;++i) {
        auto*& f=model.source->frames[i];
        float hz=0;
        int nh=0;
        if constexpr (!IO::reading) {
            if (!f || !f->sinu || !f->noise) return false;
            hz=f->f0; nh=f->sinu->nhar;
        }
        // f0 is refined by the analyzer. Never let a serialized dimension drive
        // allocations outside the known harmonic and noise bounds.
        if (!wcs_cache::number(io,hz,0,p.a_mvf) || !io.scalar(nh) || nh<0 || nh>p.a_nhar
            || (hz>0)!=(nh>0) || (nh && (hz<10 || measured[i]<=0 || hz*nh>p.a_mvf+1.f))) return false;
        if constexpr (IO::reading) {
            f=llsm_create_frame(nh,p.a_nhare,p.a_nnos,p.a_nnosband);
            if (!f) return false;
            f->f0=hz;
            if (nh) {
                layer.vt_resp_magn[i]=k1Alloc<float>(bins);
                layer.vs_har_ampl[i]=k1Alloc<float>(nh);
                layer.vs_har_phse[i]=k1Alloc<float>(nh);
            }
        }
        if (nh && (!array(io,f->sinu->ampl,nh) || !array(io,f->sinu->phse,nh)
            || !array(io,layer.vt_resp_magn[i],bins,200.f) || !array(io,layer.vs_har_ampl[i],nh)
            || !array(io,layer.vs_har_phse[i],nh))) return false;
        auto& noise=*f->noise;
        if (noise.nnos!=p.a_nnos || noise.nchannel!=p.a_nnosband
            || !array(io,noise.spec,p.a_nnos,200.f) || !array(io,noise.emin,p.a_nnosband)) return false;
        for (int j=0;j<p.a_nnosband;++j) {
            auto* env=noise.eenv[j];
            if (!env || env->nhar!=p.a_nhare || !array(io,env->ampl,p.a_nhare)
                || !array(io,env->phse,p.a_nhare)) return false;
        }
    }
    return true;
}
