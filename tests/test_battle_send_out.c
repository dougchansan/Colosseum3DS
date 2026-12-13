#include "colosseum3ds/battle_send_out.h"
#include "colosseum3ds/wzx_index.h"
#include "colosseum3ds/wzx_player.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Host checks for the ball send-out (include/colosseum3ds/battle_send_out.h).
 * Synthetic: the growth curve against the carrier joint's scale sampled from
 * the disc's wzx_*ball_out.fsys DATs, and the ball special ids. With a
 * prepared battle3d directory (PRIVATE): every ball's open sequence hides
 * the Pokemon at tick 0, and every out sequence shows it and starts its
 * drive carrier at tick 0, which is where the stage starts the growth. */
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

/* Carrier joint 1 scale at model frames 0..11 (all twelve balls). */
static const float sampled[12] = {0.0000f, 0.0233f, 0.0872f, 0.1826f, 0.3005f, 0.4320f,
                                  0.5680f, 0.6995f, 0.8174f, 0.9128f, 0.9767f, 1.0000f};

static void synthetic(void)
{
    CHECK(C3_SEND_OUT_EMERGE_TICKS == 22u);
    for (unsigned f = 0; f < 12; ++f) {
        /* model frame f is sequence tick 2f */
        float t = (float)(2u * f) / (float)C3_SEND_OUT_EMERGE_TICKS;
        CHECK(fabsf(c3_send_out_emerge(t) - sampled[f]) < 5e-4f);
    }
    CHECK(c3_send_out_emerge(-1.0f) == 0.0f && c3_send_out_emerge(0.0f) == 0.0f);
    CHECK(c3_send_out_emerge(1.0f) == 1.0f && c3_send_out_emerge(3.0f) == 1.0f);
    CHECK(c3_send_out_emerge(NAN) == 0.0f);
    for (float t = 0.0f; t < 1.0f; t += 0.01f) CHECK(c3_send_out_emerge(t + 0.01f) >= c3_send_out_emerge(t));
    /* Ball k: in, open, out at 3k-2, 3k-1, 3k; nothing else is a ball open or out. */
    for (unsigned k = 1; k <= 12; ++k) {
        CHECK(!c3_send_out_is_ball_out(3 * k - 2) && !c3_send_out_is_ball_open(3 * k - 2));
        CHECK(c3_send_out_is_ball_open(3 * k - 1) && !c3_send_out_is_ball_out(3 * k - 1));
        CHECK(c3_send_out_is_ball_out(3 * k) && !c3_send_out_is_ball_open(3 * k));
    }
    for (unsigned id = 37; id < 0x1000; ++id) CHECK(!c3_send_out_is_ball_out(id) && !c3_send_out_is_ball_open(id));
    CHECK(!c3_send_out_is_ball_out(0) && !c3_send_out_is_ball_open(0));
}

typedef struct { const C3WzxPlayer *pl; int32_t hide, show, carrier; } Watch;
static int be_start(void *u, uint32_t i, const C3WzxNode *n)
{
    Watch *w = u; (void)i;
    if (n->kind == C3_WZX_ACTION) {
        uint32_t a = c3_wzx_payload_u32(n, 0);
        if (a == 2 && w->hide < 0) w->hide = w->pl->time;
        if (a == 3 && w->show < 0) w->show = w->pl->time;
    }
    if (n->kind == C3_WZX_MODEL && c3_wzx_payload_u32(n, 0x10) && c3_wzx_payload_u32(n, 0x14) == 1 && w->carrier < 0)
        w->carrier = w->pl->time;
    return 1;
}
static int be_update(void *u, uint32_t i, const C3WzxNode *n, uint32_t t, int32_t l) { (void)u; (void)i; (void)n; (void)t; (void)l; return -1; }

static int play(const char *root, const C3WzxIndex *x, unsigned special, Watch *w)
{
    static uint8_t data[1 << 20];
    char path[512], error[160];
    const char *name = c3_wzx_index_special(x, (uint16_t)special);
    if (!name) { printf("special %#x: not indexed\n", special); return 0; }
    snprintf(path, sizeof path, "%s/%s", root, name);
    FILE *f = fopen(path, "rb"); if (!f) { printf("special %#x: no %s\n", special, name); return 0; }
    size_t n = fread(data, 1, sizeof data, f); fclose(f);
    static C3WzxPlayer pl; C3WzxPack pack;
    int32_t owner[16] = {0};
    w->pl = &pl; w->hide = w->show = w->carrier = -1;
    C3WzxBackend be = {w, be_start, be_update, NULL};
    if (!c3_wzx_pack_decode(&pack, data, n, error, sizeof error) || !c3_wzx_player_begin(&pl, &pack, 4, owner, &be, error, sizeof error)) {
        printf("special %#x: %s\n", special, error); return 0;
    }
    for (unsigned t = 0; t < 6000 && c3_wzx_player_step(&pl, 1); ++t) {}
    return 1;
}

int main(int argc, char **argv)
{
    synthetic();
    if (argc > 1) {
        char path[512], error[160];
        C3WzxIndex x;
        snprintf(path, sizeof path, "%s/wzx.c3n", argv[1]);
        if (!c3_wzx_index_load(&x, path, error, sizeof error)) { printf("send-out: %s\n", error); return 1; }
        unsigned balls = 0;
        for (unsigned k = 1; k <= 12; ++k) {
            Watch open, out;
            CHECK(play(argv[1], &x, 3 * k - 1, &open));
            CHECK(play(argv[1], &x, 3 * k, &out));
            /* The open hides the Pokemon at once; the out shows it and starts
             * the carrier in the same tick (the growth's tick 0). */
            if (open.hide != 0 || out.show != 0 || out.carrier != 0) {
                printf("ball %u: open hide %ld, out show %ld carrier %ld\n", k, (long)open.hide, (long)out.show, (long)out.carrier);
                return 1;
            }
            ++balls;
        }
        c3_wzx_index_free(&x);
        printf("send-out: %u balls hide at open tick 0, show and grow at out tick 0\n", balls);
    }
    puts("battle send-out checks passed");
    return 0;
}
