#ifndef WCS_PK_PHASE_H
#define WCS_PK_PHASE_H

/* PK: replace only the source-relative glottal phase with the LF phase used
   by libllsm2's layer-1 decoder. No spectral compression or noise recoding.
   Call AFTER removing the source carrier and BEFORE Mv/Ms smoothing and
   output-frame edits. This keeps the entire K2 FLAG pipeline authoritative:
   Rd/Mt edit the output spectral model just as in K2; Mv smooths PK's source
   phase instead of being silently overwritten by a late replacement.
   The unmodified analysis cache is shared with K2 and is never rewritten. */
static int wcs_pk_source_phase(llsm_chunk* chunk) {
    int* count = chunk ? llsm_container_get(chunk->conf, LLSM_CONF_NFRM) : NULL;
    if (!count || *count < 0) return -1;
    int changed = 0;
    for (int i = 0; i < *count; ++i) {
        llsm_container* frame = chunk->frames[i];
        FP_TYPE* f0 = llsm_container_get(frame, LLSM_FRAME_F0);
        if (!f0 || !isfinite(*f0) || *f0 < 0) return -1;
        if (*f0 == 0) continue; /* Preserve unvoiced frames exactly. */
        FP_TYPE* rd = llsm_container_get(frame, LLSM_FRAME_RD);
        FP_TYPE* original = llsm_container_get(frame, LLSM_FRAME_VSPHSE);
        int nhar = original ? llsm_fparray_length(original) : 0;
        if (!rd || !isfinite(*rd) || *rd <= 0 || nhar < 1) return -1;
        FP_TYPE* freq = (FP_TYPE*)malloc(sizeof(FP_TYPE) * nhar);
        FP_TYPE* phase = llsm_create_fparray(nhar);
        if (!freq || !phase) { free(freq); llsm_delete_fparray(phase); return -1; }
        for (int h = 0; h < nhar; ++h) freq[h] = (h + 1) * *f0;
        lfmodel model = lfmodel_from_rd(*rd, 1.0 / *f0, 1.0);
        FP_TYPE* amplitude = lfmodel_spectrum(model, freq, nhar, phase);
        free(freq);
        if (!amplitude) { llsm_delete_fparray(phase); return -1; }
        free(amplitude);
        for (int h = 0; h < nhar; ++h)
            if (!isfinite(phase[h])) { llsm_delete_fparray(phase); return -1; }
        /* Same flow-derivative phase convention as coder.c: no extra pi/2
           shift, carrier subtraction, or harmonic-dependent rotation. */
        llsm_container_attach(frame, LLSM_FRAME_VSPHSE, phase,
            llsm_delete_fparray, llsm_copy_fparray);
        ++changed;
    }
    return changed;
}
#endif
