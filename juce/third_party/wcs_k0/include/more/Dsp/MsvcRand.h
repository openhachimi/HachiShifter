#pragma once

namespace more::dsp {

    inline unsigned int msvcRand(unsigned int *state) noexcept {
        *state = *state * 214013U + 2531011U;
        return (*state >> 16) & 0x7FFFU;
    }

    inline void msvcSrand(unsigned int *state, unsigned int seed) noexcept {
        *state = seed;
    }

    inline unsigned int &crtRandState() noexcept {
        static thread_local unsigned int state = 1U;
        return state;
    }

    inline unsigned int crtRand() noexcept {

        return msvcRand(&crtRandState());
    }

    inline void crtSrand(unsigned int seed) noexcept {
        crtRandState() = seed;
    }

}
