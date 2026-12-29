// Whole-number division as the Tracker+ does it: by zero gives zero. See tools/arm_division.js.
#include <emscripten.h>
#include <stdint.h>

#define DIVISION(type, S, U)                                                                       \
    EMSCRIPTEN_KEEPALIVE S arm_##type##_div_s(S a, S b)                                            \
    {                                                                                              \
        return b == 0 ? 0 : b == -1 ? (S)(0 - (U)a) : a / b;                                       \
    }                                                                                              \
    EMSCRIPTEN_KEEPALIVE U arm_##type##_div_u(U a, U b) { return b == 0 ? 0 : a / b; }             \
    EMSCRIPTEN_KEEPALIVE S arm_##type##_rem_s(S a, S b)                                            \
    {                                                                                              \
        return b == 0 ? a : b == -1 ? 0 : a % b;                                                   \
    }                                                                                              \
    EMSCRIPTEN_KEEPALIVE U arm_##type##_rem_u(U a, U b) { return b == 0 ? a : a % b; }

extern "C"
{
    DIVISION(i32, int32_t, uint32_t)
    DIVISION(i64, int64_t, uint64_t)
}
