#pragma once
#include "l1_prefix.h"
#include "llsm.h"
#include "envelope.h"

// Return the relative-phase harmonic series for one part on the target clock.
int hachi_k1_harmonics(const llsm_layer1* layer, int index, int next, double fraction,
                       double source, double target, int count, float* axis,
                       const double* controls, double formant, float* amplitude, float* phase);
void hachi_k1_noise_edits(llsm_nosframe* noise, const llsm_frame* source, const float* axis,
                          const double* controls);
