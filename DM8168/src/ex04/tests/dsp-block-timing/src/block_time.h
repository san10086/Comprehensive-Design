#ifndef E_BLOCK_TIME_H
#define E_BLOCK_TIME_H
#include <stdint.h>
/* Each positive code represents 2 us. Reject missing or out-of-range data.
   Unsigned subtraction handles a counter wrap for blocks shorter than one period. */
static int block_time_code(uint32_t start, uint32_t stop, uint32_t hz)
{
    uint32_t dt = stop - start;
    uint64_t units;
    if (!hz || !dt) return 0;
    units = ((uint64_t)dt * 500000u + hz / 2u) / hz;
    return units && units <= 32767u ? (int)units : 0;
}
#endif
