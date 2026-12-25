#ifndef WCS_BREATH_GAIN_H
#define WCS_BREATH_GAIN_H
/* Keep the neutral and negative ranges; positive 100 now means +24 dB. */
static double wcs_breath_db(double value) {
    if (value < -100.0) value = -100.0;
    if (value > 100.0) value = 100.0;
    return value * (value > 0.0 ? 0.24 : 0.12);
}
#endif
