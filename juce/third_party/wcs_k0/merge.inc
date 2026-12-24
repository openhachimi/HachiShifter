// Decode each source's own spectral grid before summing magnitudes. Aligned
// relative harmonic phases prevent arbitrary recording offsets cancelling the
// shared carrier. Noise envelopes and modulation remain in the K0 model.
static void mergeFrame(dsp::RuntimeFrame& a,const dsp::RuntimeFrame& b,double gain,double previous) {
    const double fraction=gain/(previous+gain);
    const size_t n=std::max(a.amplitude.size(),b.amplitude.size());
    a.amplitude.resize(n);a.phase.resize(n);
    for(size_t i=0;i<std::min(b.amplitude.size(),b.phase.size());i++) {
        const double old=a.amplitude[i], added=b.amplitude[i]*gain;
        const double weight=old+added>1e-20?old/(old+added):0;
        a.phase[i]=synth::blendPhase(a.phase[i],b.phase[i],weight);
        a.amplitude[i]=float(old+added);
    }
    if(b.f0>0)a.f0=b.f0;
    auto& r=a.residual;const auto& s=b.residual;
    r.env.resize(std::max(r.env.size(),s.env.size()),-70.f);r.nnos=int(r.env.size());
    for(size_t i=0;i<s.env.size();i++)
        r.env[i]=float(std::log(std::max(1e-30,std::exp(double(r.env[i]))+gain*std::exp(double(s.env[i])))));
    r.blockScale.resize(std::max(r.blockScale.size(),s.blockScale.size()));
    r.blocks.resize(std::max(r.blocks.size(),s.blocks.size()));r.nblk=int(r.blocks.size());
    r.blockLength.resize(r.blocks.size());
    for(size_t i=0;i<s.blockScale.size();i++)r.blockScale[i]+=float(fraction*(s.blockScale[i]-r.blockScale[i]));
    for(size_t i=0;i<s.blocks.size();i++) {
      auto& dst=r.blocks[i];const auto& src=s.blocks[i];
      const size_t length=std::max(dst.amplitude.size(),src.amplitude.size());
      dst.amplitude.resize(length);dst.phase.resize(length);r.blockLength[i]=int(length);
      for(size_t j=0;j<std::min(src.amplitude.size(),src.phase.size());j++) {
        dst.amplitude[j]+=float(fraction*(src.amplitude[j]-dst.amplitude[j]));
        dst.phase[j]=synth::blendPhase(dst.phase[j],src.phase[j],1-fraction);
      }
    }
}
