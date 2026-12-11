#ifndef COLOSSEUM3DS_BATTLE_SEND_OUT_H
#define COLOSSEUM3DS_BATTLE_SEND_OUT_H

/* How a Pokemon comes out of its ball (fightOutPokemonDasuEffect,
 * fight_out_pokemon_suffix_80207C6C.c): the ball's open special (item field
 * 0x0E) runs to its end, then its out special (field 0x0F) with the cry.
 *
 * Every ball's open sequence hides the Pokemon at tick 0 (owner action 2,
 * fn_801DA4E8(owner, 0) in wazaSequenceEntryStart) and every out sequence
 * shows it at tick 0 (action 3). In the same tick the out sequence starts a
 * carrier model with drive = 1 (_wazaSequenceModelEntryStart attaches the
 * owner to the model's joint drive_part = 1). That joint's scale is the
 * Pokemon's growth out of the ball: 0 at frame 0 to 1 at frame 11, a Hermite
 * ease with flat ends (3t^2 - 2t^3), the same carrier for all twelve balls
 * (wzx_*ball_out.fsys sampled from the disc DATs). The model runs at 30
 * frames a second, so 11 frames are 22 sequence ticks.
 *
 * The prepared carrier pack keeps only its root: the converter drops joints
 * whose matrix is singular, and this one starts at scale 0. The battle stage
 * applies this curve to the owner when a ball's out special starts its
 * carrier. */

#define C3_SEND_OUT_EMERGE_TICKS 22u /* 60 Hz sequence ticks (11 model frames) */

/* The Pokemon's scale factor t of the way through its growth. */
static inline float c3_send_out_emerge(float t)
{
    if (!(t > 0.0f)) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

/* Battle special ids (lbl_803727C8 rows): ball item k (1 Master .. 12
 * Premier) has in, open, out at 3k-2, 3k-1, 3k. */
static inline int c3_send_out_is_ball_out(unsigned special)
{
    return special >= 3u && special <= 36u && special % 3u == 0u;
}

static inline int c3_send_out_is_ball_open(unsigned special)
{
    return special >= 2u && special <= 35u && special % 3u == 2u;
}

#endif
