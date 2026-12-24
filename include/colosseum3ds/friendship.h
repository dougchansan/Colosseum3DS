#ifndef COLOSSEUM3DS_FRIENDSHIP_H
#define COLOSSEUM3DS_FRIENDSHIP_H

/* pokemonGetFriendFormPokemonFriendFilterId's sum (0x80122370). `own` is the
 * friendship (PokemonBios +0xB0), `pool` what a Shadow Pokemon stores up
 * instead (+0xE4). `change` is a pokemonFriendFilterData row: signed bytes
 * for a friendship below 100, below 200 and above. A gain is x1.5 with a
 * Soothe Bell (held effect 0x1B) and 1 more from a Luxury Ball. Returns the
 * new pool of a Shadow Pokemon, else the new friendship, 0..255. Who may
 * change at all is the caller's to check. */
static inline unsigned c3_friendship_after(unsigned own, unsigned pool, int shadow, int bell, int luxury,
                                           const unsigned char change[3])
{
    const unsigned sum = own + (shadow ? pool : 0u);
    int delta = (signed char)change[sum < 100u ? 0 : sum < 200u ? 1 : 2];
    int next = (int)(shadow ? pool : own);
    if (delta > 0) {
        if (bell) delta = delta * 150 / 100;
        if (luxury) ++delta;
    }
    next += delta;
    return next < 0 ? 0u : next > 255 ? 255u : (unsigned)next;
}

/* The rows battles and purification use (DOL 0x8035F988). */
enum { C3_FRIEND_LEVEL = 0, C3_FRIEND_ENTRY = 3, C3_FRIEND_FAINT = 6, C3_FRIEND_FAINT_FAR = 8 };
#define C3_FRIEND_LUXURY_BALL 11u
#define C3_FRIEND_SOOTHE_BELL 184u

#endif
