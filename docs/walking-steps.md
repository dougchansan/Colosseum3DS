# What walking does to the party

`proc1Step` (hero_move.c) runs three callbacks for every whole 7.0 units the
hero walks under control. The port runs them in the same order from
`walk_steps` in `platform/3ds/field_scene.c`. Flag 0x8AE skips all three.

| Callback | Every | Effect | Port |
|---|---|---|---|
| `cbPoison` | 4 steps | each member with HP and condition 3 or 4 loses 1 HP | `c3_walk_poison` |
| `cbTsureFriend` | 0x100 steps | friendship filter 5, one time in two | `c3_walk_friendship` |
| `fn_801ED3B8` | step | Heart Gauge and Day Care | `c3_heart_step` |

The two counters are not saved: they start at 0 when the game starts, and a
change of floor keeps them.

## Poison

- Bad poison takes the same 1 HP as poison. The condition stays when the
  member faints.
- Each time HP is lost the picture glows and sound 0x54 plays. The glow is
  the colour (31, 8, 8) added to the whole picture for half a second:
  up over the first eighth of a second, held to the quarter, then down
  (`c3_walk_poison_glow`, `c3_stage_renderer_set_glow`). A glow that still
  shows is not restarted. Its clock moves at most 1/20 s per frame, so the
  wait for the sound and the lines from the card cannot skip it.
- A member that faints loses friendship (filter 7). The hero stops and
  message 0x444E names each one.
- With nobody left, 0x444F follows. Half the money goes, the party is
  restored, Hyper Mode (0x3E) ends and the hero goes to the whiteout point,
  the same one a lost battle uses. Unlike a lost battle this neither sets
  flag 0x0E05 nor runs the fade script.

The messages are in the P*DA pack, not in the story packs, so the scene
renders them and hands the lines to `c3_field_story_poison`.

## Friendship

`c3_inventory_friendship` is the sum of
`pokemonGetFriendFormPokemonFriendFilterId`, shared with TMs and items:

- the row's change for friendship below 100, below 200, or above (P*DA pack
  entry 18/2, nine rows of three signed bytes);
- a gain is x1.5 with a Soothe Bell, and 1 more from a Luxury Ball;
- a Shadow Pokemon keeps the gain at +0xE4, and only once its gauge is below
  60%;
- Eggs and records marked as illegal (+0xCD) never change, and walking does
  not raise a fainted member's.

In battle (`befriend` in `src/battle_general.c`) the hero's Pokemon change it
too, when the fight kind allows (kind byte 11); the change is live, so Return
and Frustration see it, and goes to the record with the other results:

- filter 3 when the battle begins, only for the kinds with byte 18 set, for
  every party member that has not fainted;
- filter 0 at each level its EXP. Points reach, and at each level gained by
  purification (`c3_battle_pack_recover_exp`);
- filter 6 when it faints while a foe on the field, fainted or not, has a
  higher level; filter 8 instead when that is 30 levels or more.

Filters 1 and 2 have no caller in the code read so far.
