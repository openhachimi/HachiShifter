// Undoable note edits, carrier alignment and the synthesis RNG never enter this model.
static void identifyK0(acache::Key& key, const Part& p, int rate,
                       const wave_analysis::AnalyzeOptions& o, const pitch::PitchRange& r) {
    key.add(rate); key.add(p.samples);
    key.add(o.hop); key.add(o.windowLength); key.add(o.maxHarmonics);
    key.add(o.maxHarmonicHz); key.add(o.noiseBins);
    key.add(r.f0Min); key.add(r.f0Max); key.add(r.mixTime); key.add(r.biasedMode);
    key.add(r.suppressSubharmonics); key.add(r.noiseThreshold); key.add(r.transitionScale);
    key.add(r.transitionWidth); key.add(r.subharmonicWeight); key.add(r.initialMean);
    key.add(r.initialVariance); key.add(r.refinementPasses); key.add(r.filterLengthDivisor);
    key.add(r.smoothingRadius);
    key.bytes(p.pcm, size_t(p.samples) * sizeof(float));
}

template<class IO>
bool k0Fields(IO io, llsm::Model& m, const wave_analysis::AnalyzeOptions& o, int rate, int expected) {
    using wcs_cache::array;
    using wcs_cache::number;
    // The fixed part of the model is determined by the analysis request, not by
    // dimensions in the cached file. The block count and spectral stride are fixed.
    auto& c = m.params;
    if (expected < 2 || !io.scalar(c.nfrm) || c.nfrm != expected) return false;
    const dsp::ResidualSettings settings;
    if constexpr (IO::reading) {
        if (size_t(expected) > io.input.remaining() / (o.noiseBins * sizeof(float))) return false;
        m.version = 524.f;
        c.nhop = o.hop; c.nhar = o.maxHarmonics; c.nhare = 4; c.nnos = o.noiseBins;
        c.p9 = 15000.f; c.p10 = float(o.maxHarmonicHz); c.p11 = 24000.f;
        c.timeStep = float(o.hop) / rate;
        c.bandBoundaries = settings.bandEdges;
        c.nbands = int(c.bandBoundaries.size()) + 1;
        m.frames.resize(size_t(expected));
    } else if (m.frames.size() != size_t(expected) || c.nhop != o.hop || c.nhar != o.maxHarmonics
               || c.nhare != 4 || c.nnos != o.noiseBins || c.nbands != int(settings.bandEdges.size()) + 1
               || c.bandBoundaries != settings.bandEdges || c.p9 != 15000.f || c.p11 != 24000.f
               || c.p10 != float(o.maxHarmonicHz) || c.timeStep != float(o.hop) / rate
               || m.version != 524.f || m.duration != 0.f) return false;
    for (auto& f : m.frames) {
        if (!number(io,f.f0,0.f,2000.f) || !io.scalar(f.nhar) || f.nhar < 0 || f.nhar > c.nhar
            || (f.f0 > 0) != (f.nhar > 0) || (f.f0 > 0 && f.f0 < 10.f)
            || !number(io,f.p8,-10.f,10.f) || !array(io,f.phase,f.nhar)
            || !array(io,f.logAmp,3*f.nhar,200.f)) return false;
        auto& r = f.residual;
        if constexpr (IO::reading) {
            f.ndim = 3; f.p12 = f.f0 / 3.f;
            r.nnos = c.nnos; r.nblk = c.nbands;
            r.blocks.resize(size_t(c.nbands)); r.blockLength.resize(size_t(c.nbands));
        } else if (f.ndim != 3 || f.p12 != f.f0 / 3.f || f.opt || f.p2b || f.p2d || f.sourceF0
                   || r.nnos != c.nnos || r.nblk != c.nbands || r.blocks.size() != size_t(c.nbands)
                   || r.blockLength.size() != r.blocks.size()) return false;
        if (!array(io,r.env,c.nnos,200.f) || !array(io,r.blockScale,c.nbands)) return false;
        for (int j=0; j<c.nbands; ++j) {
            auto& b = r.blocks[j];
            auto& length = r.blockLength[j];
            if (!io.scalar(length) || length < 0 || length > c.nhare
                || !array(io,b.amplitude,length) || !array(io,b.phase,length)) return false;
        }
    }
    return true;
}
