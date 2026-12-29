// Portable versions of the ARM DSP instructions in core/libs/Audio/utility/dspinst.h.
// Each one returns exactly what the instruction returns (checked by tests/dspinst_test.cpp).
#ifndef DSPINST_PORTABLE_H_
#define DSPINST_PORTABLE_H_

#include <stdint.h>

static inline int32_t dsp_lo16(uint32_t v)
{
    return (int16_t)(v & 0xFFFF);
}
static inline int32_t dsp_hi16(uint32_t v)
{
    return (int16_t)(v >> 16);
}
static inline int32_t dsp_sat16(int32_t v)
{
    return v > 32767 ? 32767 : (v < -32768 ? -32768 : v);
}
static inline uint32_t dsp_pack(int32_t hi, int32_t lo)
{
    return ((uint32_t)hi << 16) | ((uint32_t)lo & 0xFFFF);
}
// 32-bit sums wrap around on the chip
static inline int32_t dsp_add32(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

// ssat with a shift
static inline int32_t signed_saturate_rshift(int32_t val, int bits, int rshift)
{
    int32_t out = val >> rshift;
    int32_t max = (int32_t)((1u << (bits - 1)) - 1);
    return out > max ? max : (out < -max - 1 ? -max - 1 : out);
}
// ssat #16
static inline int16_t saturate16(int32_t val)
{
    return (int16_t)dsp_sat16(val);
}
// smulwb, smulwt
static inline int32_t signed_multiply_32x16b(int32_t a, uint32_t b)
{
    return (int32_t)(((int64_t)a * dsp_lo16(b)) >> 16);
}
static inline int32_t signed_multiply_32x16t(int32_t a, uint32_t b)
{
    return (int32_t)(((int64_t)a * dsp_hi16(b)) >> 16);
}
// smmul, smmulr, smmlar, smmlsr
static inline int32_t multiply_32x32_rshift32(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a * b) >> 32);
}
static inline int32_t multiply_32x32_rshift32_rounded(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a * b + 0x80000000LL) >> 32);
}
static inline int32_t multiply_accumulate_32x32_rshift32_rounded(int32_t sum, int32_t a, int32_t b)
{
    uint64_t acc = ((uint64_t)(uint32_t)sum << 32) + (uint64_t)((int64_t)a * b) + 0x80000000ULL;
    return (int32_t)(acc >> 32);
}
static inline int32_t multiply_subtract_32x32_rshift32_rounded(int32_t sum, int32_t a, int32_t b)
{
    uint64_t acc = ((uint64_t)(uint32_t)sum << 32) - (uint64_t)((int64_t)a * b) + 0x80000000ULL;
    return (int32_t)(acc >> 32);
}
// pkhtb, pkhbt
static inline uint32_t pack_16t_16t(int32_t a, int32_t b)
{
    return ((uint32_t)a & 0xFFFF0000) | ((uint32_t)b >> 16);
}
static inline uint32_t pack_16t_16b(int32_t a, int32_t b)
{
    return ((uint32_t)a & 0xFFFF0000) | ((uint32_t)b & 0xFFFF);
}
static inline uint32_t pack_16b_16b(int32_t a, int32_t b)
{
    return ((uint32_t)a << 16) | ((uint32_t)b & 0xFFFF);
}
// qadd16, qsub16, shadd16, shsub16
static inline uint32_t signed_add_16_and_16(uint32_t a, uint32_t b)
{
    return dsp_pack(dsp_sat16(dsp_hi16(a) + dsp_hi16(b)), dsp_sat16(dsp_lo16(a) + dsp_lo16(b)));
}
static inline int32_t signed_subtract_16_and_16(int32_t a, int32_t b)
{
    return (int32_t)dsp_pack(dsp_sat16(dsp_hi16(a) - dsp_hi16(b)),
                             dsp_sat16(dsp_lo16(a) - dsp_lo16(b)));
}
static inline int32_t signed_halving_add_16_and_16(int32_t a, int32_t b)
{
    return (int32_t)dsp_pack((dsp_hi16(a) + dsp_hi16(b)) >> 1, (dsp_lo16(a) + dsp_lo16(b)) >> 1);
}
static inline int32_t signed_halving_subtract_16_and_16(int32_t a, int32_t b)
{
    return (int32_t)dsp_pack((dsp_hi16(a) - dsp_hi16(b)) >> 1, (dsp_lo16(a) - dsp_lo16(b)) >> 1);
}
// smlawb, smlawt
static inline int32_t signed_multiply_accumulate_32x16b(int32_t sum, int32_t a, uint32_t b)
{
    return dsp_add32(sum, signed_multiply_32x16b(a, b));
}
static inline int32_t signed_multiply_accumulate_32x16t(int32_t sum, int32_t a, uint32_t b)
{
    return dsp_add32(sum, signed_multiply_32x16t(a, b));
}
static inline uint32_t logical_and(uint32_t a, uint32_t b)
{
    return a & b;
}
// smuad, smuadx
static inline int32_t multiply_16tx16t_add_16bx16b(uint32_t a, uint32_t b)
{
    return dsp_add32(dsp_lo16(a) * dsp_lo16(b), dsp_hi16(a) * dsp_hi16(b));
}
static inline int32_t multiply_16tx16b_add_16bx16t(uint32_t a, uint32_t b)
{
    return dsp_add32(dsp_lo16(a) * dsp_hi16(b), dsp_hi16(a) * dsp_lo16(b));
}
// smlald, smlaldx
static inline int64_t multiply_accumulate_16tx16t_add_16bx16b(int64_t sum, uint32_t a, uint32_t b)
{
    return sum + (int64_t)(dsp_lo16(a) * dsp_lo16(b)) + (int64_t)(dsp_hi16(a) * dsp_hi16(b));
}
static inline int64_t multiply_accumulate_16tx16b_add_16bx16t(int64_t sum, uint32_t a, uint32_t b)
{
    return sum + (int64_t)(dsp_lo16(a) * dsp_hi16(b)) + (int64_t)(dsp_hi16(a) * dsp_lo16(b));
}
// smulbb, smulbt, smultb, smultt
static inline int32_t multiply_16bx16b(uint32_t a, uint32_t b)
{
    return dsp_lo16(a) * dsp_lo16(b);
}
static inline int32_t multiply_16bx16t(uint32_t a, uint32_t b)
{
    return dsp_lo16(a) * dsp_hi16(b);
}
static inline int32_t multiply_16tx16b(uint32_t a, uint32_t b)
{
    return dsp_hi16(a) * dsp_lo16(b);
}
static inline int32_t multiply_16tx16t(uint32_t a, uint32_t b)
{
    return dsp_hi16(a) * dsp_hi16(b);
}
// qsub
static inline int32_t substract_32_saturate(uint32_t a, uint32_t b)
{
    int64_t out = (int64_t)(int32_t)a - (int32_t)b;
    return out > INT32_MAX ? INT32_MAX : (out < INT32_MIN ? INT32_MIN : (int32_t)out);
}
// smull, then a shift left by z + 1
static inline int32_t multiply_32x32_rshift(int32_t x, int32_t y, int z)
{
    uint64_t product = (uint64_t)((int64_t)x * y);
    return (int32_t)(((uint32_t)(product >> 32) << (z + 1)) | ((uint32_t)product >> (31 - z)));
}

#endif /* DSPINST_PORTABLE_H_ */
