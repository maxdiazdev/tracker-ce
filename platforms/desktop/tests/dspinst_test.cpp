// Compares the portable DSP functions with the ARM instructions: dspinst_test.sh runs this program
// twice, once as ARM code in an emulator, and the output must be the same.
#include "dspinst.h"

#include <stdio.h>

static uint32_t next()
{
    static uint32_t state = 12345;
    static const uint32_t edges[] = { 0,          1,          0xFFFFFFFF, 0x7FFFFFFF, 0x80000000,
                                      0x7FFF7FFF, 0x80008000, 0x80007FFF, 0x7FFF8000, 0x00010001 };
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state % 5 == 0 ? edges[(state >> 8) % 10] : state % 5 == 1 ? state >> 12 : state;
}

int main()
{
    for (int i = 0; i < 20000; i++)
    {
        uint32_t a = next(), b = next(), s = next();
        int64_t wide = ((int64_t)(int32_t)next() << 20) + next();
        uint32_t r[] = {
            (uint32_t)signed_saturate_rshift(a, 16, 1),
            (uint32_t)signed_saturate_rshift(a, 16, 15),
            (uint32_t)signed_saturate_rshift(a, 24, 4),
            (uint32_t)saturate16(a),
            (uint32_t)signed_multiply_32x16b(a, b),
            (uint32_t)signed_multiply_32x16t(a, b),
            (uint32_t)multiply_32x32_rshift32(a, b),
            (uint32_t)multiply_32x32_rshift32_rounded(a, b),
            (uint32_t)multiply_accumulate_32x32_rshift32_rounded(s, a, b),
            (uint32_t)multiply_subtract_32x32_rshift32_rounded(s, a, b),
            pack_16t_16t(a, b),
            pack_16t_16b(a, b),
            pack_16b_16b(a, b),
            signed_add_16_and_16(a, b),
            (uint32_t)signed_subtract_16_and_16(a, b),
            (uint32_t)signed_halving_add_16_and_16(a, b),
            (uint32_t)signed_halving_subtract_16_and_16(a, b),
            (uint32_t)signed_multiply_accumulate_32x16b(s, a, b),
            (uint32_t)signed_multiply_accumulate_32x16t(s, a, b),
            logical_and(a, b),
            (uint32_t)multiply_16tx16t_add_16bx16b(a, b),
            (uint32_t)multiply_16tx16b_add_16bx16t(a, b),
            (uint32_t)multiply_16bx16b(a, b),
            (uint32_t)multiply_16bx16t(a, b),
            (uint32_t)multiply_16tx16b(a, b),
            (uint32_t)multiply_16tx16t(a, b),
            (uint32_t)substract_32_saturate(a, b),
            (uint32_t)multiply_32x32_rshift(a, b, 16),
            (uint32_t)multiply_accumulate_16tx16t_add_16bx16b(wide, a, b),
            (uint32_t)(multiply_accumulate_16tx16t_add_16bx16b(wide, a, b) >> 32),
            (uint32_t)multiply_accumulate_16tx16b_add_16bx16t(wide, a, b),
            (uint32_t)(multiply_accumulate_16tx16b_add_16bx16t(wide, a, b) >> 32),
        };
        printf("%08x %08x %08x:", a, b, s);
        for (uint32_t v : r)
        {
            printf(" %08x", v);
        }
        printf("\n");
    }
}
