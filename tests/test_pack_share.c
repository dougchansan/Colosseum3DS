/* Which packs the second core may take (include/colosseum3ds/pack_share.h),
 * on the packs of the Realgam Colosseum (floor 118). */
#include "colosseum3ds/pack_share.h"
#include <assert.h>
#include <stdio.h>

static const uint64_t packs[] = {12269992, 10822344, 2536784, 2290112, 1760128, 1676752, 1449792, 1404544, 1354944,
                                 1354944, 1131952, 1101728, 1037552, 922656, 903392, 675392, 663912, 633504, 611928,
                                 579896, 567472, 499440, 267944, 58160, 58160, 58160, 58160, 52152};
enum { COUNT = sizeof packs / sizeof packs[0] };

/* Time to decode them all, in microseconds: main core 44 ns a byte, second
 * core ten times that. The reader brings them in this order, one every
 * read_us; second_first decides who gets a pack both cores wait for. */
static uint64_t load(int second_first, uint64_t read_us, uint64_t *largest_on_second)
{
    uint64_t busy[2] = {0, 0}, raw[2] = {0, 0}, free_at[2] = {0, 0}, now = 0;
    int taken[COUNT] = {0}, left = COUNT, on[2] = {-1, -1};
    *largest_on_second = 0;
    while (left || on[0] >= 0 || on[1] >= 0) {
        for (int c = 0; c < 2; ++c)
            if (on[c] >= 0 && free_at[c] <= now) { raw[c] += packs[on[c]]; busy[c] += packs[on[c]] * (c ? 440u : 44u) / 1000u; on[c] = -1; }
        for (int k = 0; k < 2; ++k) {
            int c = second_first ? !k : k, best = -1;
            uint64_t rest = 0;
            if (on[c] >= 0) continue;
            for (int i = 0; i < COUNT; ++i) {
                if (taken[i]) continue;
                rest += packs[i];
                if (read_us * (uint64_t)(i + 1) <= now && (best < 0 || c)) best = i; /* main: largest; second: smallest */
            }
            if (best < 0 || (c && !c3_pack_second_core_gains(packs[best], rest - packs[best], busy, raw))) continue;
            taken[best] = 1; --left; on[c] = best; free_at[c] = now + packs[best] * (c ? 440u : 44u) / 1000u;
            if (c && packs[best] > *largest_on_second) *largest_on_second = packs[best];
        }
        now += 1000;
    }
    return now;
}

int main(void)
{
    const uint64_t none[2] = {0, 0}, busy[2] = {1000, 4000}, raw[2] = {1000000, 1000000};
    /* Nothing measured yet: not the 12 MB pack, but a small one. */
    assert(!c3_pack_second_core_gains(12269992, 35000000, none, none));
    assert(c3_pack_second_core_gains(1354944, 45000000, none, none));
    /* Only one core measured is still not a comparison. */
    const uint64_t main_busy[2] = {541000, 0}, main_raw[2] = {12269992, 0};
    assert(!c3_pack_second_core_gains(10822344, 24000000, main_busy, main_raw));
    /* The last pack goes to the main core: waiting for it costs nothing. */
    assert(!c3_pack_second_core_gains(52152, 0, none, none) && !c3_pack_second_core_gains(52152, 0, busy, raw));
    /* Measured: its own rate counts (here 4 times slower). */
    assert(c3_pack_second_core_gains(1000000, 4000000, busy, raw) && !c3_pack_second_core_gains(1000001, 4000000 - 4000, busy, raw));

    uint64_t worst = 0, fastest = (uint64_t)-1, largest;
    for (int second_first = 0; second_first < 2; ++second_first)
        for (uint64_t read_us = 0; read_us <= 100000; read_us += 5000) {
            uint64_t us = load(second_first, read_us, &largest) - read_us * COUNT;
            assert(largest < 3000000); /* never one of the two people of 11-12 MB */
            if (read_us) continue;
            if (us > worst) worst = us;
            if (us < fastest) fastest = us;
        }
    assert(worst < 2400000 && worst - fastest < 300000);
    puts("pack share checks passed");
    return 0;
}
