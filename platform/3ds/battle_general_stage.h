#ifndef C3_BATTLE_GENERAL_STAGE_H
#define C3_BATTLE_GENERAL_STAGE_H
#include "stage_renderer.h"
#include "colosseum3ds/battle_presentation.h"
#include "colosseum3ds/battle3d_index.h"
#include "colosseum3ds/battle_general.h"
#include "colosseum3ds/particle.h"
#include "colosseum3ds/particle_pack.h"
#include "colosseum3ds/wzx_damage.h"
#include <stdio.h>

/* The 3D stage of a general story battle: any battle floor's arena, the
 * four battle positions' Pokemon and both trainers, composed at run time
 * from the private battle3d assets (tools/prepare_battle_stages.py).
 *
 * It plays the presentation events of src/battle_general_view.c: send-outs,
 * attack clips (PKX entry 2 physical / entry 1 special, by the move's type),
 * hit and faint clips, trainer win/loss clips. Every damaging hit plays the
 * original generic damage effect (WZX 04E32000: hit model, particles, floor
 * flash and sound 0x86) on its target when its private pack (boot/battle/
 * bite_damage.*) is present. Move-specific effects, the original battle
 * camera sequences and Pokemon cries are not part of this stage.
 * Switching species needs a reload (close, then load the new cast). */
#define C3_GSTAGE_MODELS 40u

typedef struct {
    uint16_t floor;
    uint16_t species[4];   /* battle positions 0,1 hero; 2,3 foe; 0 empty */
    uint16_t trainer[2];   /* hero, opponent trainer ids */
    uint8_t active_per_side;
    uint16_t intro_wzx;    /* the battle floor's appear special (0: none) */
    uint16_t ball_mask;    /* bit per ball item 1..12 in use (Poke Ball always) */
} C3BattleGeneralCast;

typedef struct {
    C3Title models[C3_GSTAGE_MODELS];
    const C3Title *draw[C3_GSTAGE_MODELS];
    uint32_t count;
    uint32_t slots[C3_GSTAGE_MODELS];      /* 0..3 Pokemon, 4..5 trainers, UINT32_MAX arena, UINT32_MAX-1 effect */
    uint32_t roles[C3_GSTAGE_MODELS][9];
    uint32_t clips[C3_GSTAGE_MODELS];
    float clocks[C3_GSTAGE_MODELS], transforms[C3_GSTAGE_MODELS][5], appear[C3_GSTAGE_MODELS];
    uint8_t immutable[C3_GSTAGE_MODELS], sampled[C3_GSTAGE_MODELS], hold[C3_GSTAGE_MODELS];
    char files[C3_GSTAGE_MODELS][C3_BATTLE3D_NAME];
    C3BattleGeneralCast cast;
    C3TitleCamera camera;
    C3BattlePresentation presentation;
    const C3BattlePack *pack;
    /* Generic damage effect. */
    C3WzxDamageProgram damage_program;
    C3WzxDamage damage;
    C3ParticlePack particle_pack;
    C3ParticleSystem particles;
    uint8_t *particle_bytes;
    uint32_t damage_model, damage_owner, damage_sequence, cue_serial;
    float damage_particle_local[3];
    uint8_t damage_available, particles_started, initialized;
    uint32_t message_ms, missing_sound;
    /* General WZX effects (battle_general_wzx.inc): per position the PKX
     * body-part bones, timing marks and entry clips from the index. */
    struct C3BattleWzxLayer *wzx;
    uint8_t part_bone[6][17];
    int8_t scale_selector[6]; /* the WZX camera scale selector (PKX header +0x0C) */
    float timing[6][C3_BATTLE3D_ENTRIES][4];
    uint32_t entry_clip[6][C3_BATTLE3D_ENTRIES];
    uint8_t wzx_attack_wait, wzx_move, particle_bind_logged;
    /* A target's half (C3BattlePreviewEvent.part_move) plays before its
     * event: PART_*; part_run while it plays. */
    uint8_t part_wait;
    /* A bit per position whose own charge form hid it (Dig, Dive): shown again
     * once the log has it back (C3BattlePreviewEvent.hidden). */
    uint8_t under;
    /* The same for one left in the air (Fly, Bounce), with its seat. */
    uint8_t aloft;
    float aloft_base[4][3];
    uint32_t part_wait_ms;
    /* An event that waits for the end of the target's half before it
     * (waitanimation 6), and how long one has played on. */
    C3BattlePreviewEvent tail_event;
    uint8_t tail_wait;
    uint32_t tail_ms;
    void *part_run;
    C3BattlePreviewEvent part_event;
    /* A move's attack pack ended: fightWazaDoEffect moves on to damage without
       waiting for the user's motion to finish. */
    uint8_t wzx_motion_free;
    uint32_t wzx_id; /* move id, or 0x1000|special, of the sequence being started */
    int (*sound_cue)(uint32_t, uint32_t, char *, size_t);
    int (*sound_cue_pan)(uint32_t sound, float pan); /* optional: panned playback */
    int sound_owner; /* position whose sound plays next (-1: centre) */
    /* The partner's cut-in (fn_8022E6F0): trainer sequence 0x32, loaded for
     * a batch that shows it, takes the hero trainer's grid place (and his
     * slot-4 body/timing/entry rows) while battle special 0xA0 plays on it;
     * then the trainer returns and the Shadow aura plays. */
    const C3Battle3dIndex *index;
    int32_t cutin_model, cutin_parked; /* model indices, -1: none */
    uint8_t cutin_active, cutin_part_bone[17];
    int8_t cutin_scale_selector;
    float cutin_timing[C3_BATTLE3D_ENTRIES][4];
    uint32_t cutin_entry_clip[C3_BATTLE3D_ENTRIES];
    C3BattlePreviewEvent cutin_event; /* its appearance event: the aura follows */
    /* A knockout (defect #118): the faint, its text included, waits for the
     * hit's damage sequence on the fainting Pokemon to end. */
    uint8_t faint_wait;
    uint32_t faint_wait_ms;
    C3BattlePreviewEvent faint_event;
    /* Move viewer (WazaViewer, wazaViewer.c): one Pokemon at its attacker
     * seat, no arena or trainers, playing one move's effect sequence on a
     * loop; viewer_move 0 leaves it idle. */
    uint8_t viewer, viewer_kind, viewer_role; /* role: the attack clip of a move with no sequence */
    uint16_t viewer_move;
    char viewer_name[48];
    uint32_t viewer_gap_ms, viewer_loops;
    char error[192];
    FILE *trace;
} C3BattleGeneralStage;

/* Which cast members lack prepared assets: 0 when the whole cast can be
 * shown, else a short reason (for the 2D fallback trace). */
const char *c3_battle_general_stage_missing(const C3Battle3dIndex *, const C3BattleGeneralCast *);
/* root: the battle3d directory; effects: the directory holding the generic
 * damage effect pack (optional, may be NULL). hp: per position at the
 * start of the first batch. */
/* Who is out of sight or in the air, kept over a rebuild of the stage. */
typedef struct { uint8_t under, aloft; float lift[4]; } C3BattleStageAway;
void c3_battle_general_stage_away(const C3BattleGeneralStage *, C3BattleStageAway *);
void c3_battle_general_stage_keep_away(C3BattleGeneralStage *, const C3BattleStageAway *);
int c3_battle_general_stage_load(C3BattleGeneralStage *, const C3Battle3dIndex *, const C3BattleGeneralCast *,
                                 const C3BattlePack *, const char *root, const char *effects,
                                 const uint16_t hp[4], FILE *, char *, size_t);
/* Whether a batch plays any effect sequence (a move, its target's half, a
 * battle special): only then is there something to prepare. */
int c3_battle_general_stage_plays(const C3BattlePreviewEvent *, uint32_t);
int c3_battle_general_stage_submit(C3BattleGeneralStage *, const C3BattlePreviewEvent *, uint32_t);
/* Put a different species at a Pokemon position without reloading the
 * stage: the caller drains the GPU first; only that position's pack is
 * loaded and the renderer restarts over the kept models. The position stays
 * hidden until its send-out plays. 0 (error set) when it cannot: reload. */
int c3_battle_general_stage_swap(C3BattleGeneralStage *, const C3Battle3dIndex *, unsigned slot, uint16_t species,
                                 const char *root, char *, size_t);
/* Load the effect sequences this batch's moves use (attack, damage and
 * special roots for the actual owners) and restart the renderer with them.
 * The caller drains the GPU first, unless the batch is prepared already.
 * Without a wzx.c3n nothing changes. */
int c3_battle_general_stage_prepare(C3BattleGeneralStage *, const C3BattlePreviewEvent *, uint32_t count,
                                    const char *root, char *, size_t);
/* 1 when every effect of the batch is loaded and needs no new model: prepare
 * then keeps the running renderer. c3_render_recover(DRAIN) shuts the renderer
 * down, so a caller asks this first and does not drain. */
int c3_battle_general_stage_prepared(const C3BattleGeneralStage *, const C3BattlePreviewEvent *, uint32_t count);
/* Command menu open (1) or turn playback (0): the original camera switches
 * to its simple mode and the stage shows the command view. */
void c3_battle_general_stage_command_phase(C3BattleGeneralStage *, int on);
/* Whether the partner's cut-in is playing (its page's text waits for it). */
int c3_battle_general_stage_cutin(const C3BattleGeneralStage *);
/* The batch event whose text the window shows: the presentation cursor, or
 * the event before it while a faint waits for its hit to end. */
uint32_t c3_battle_general_stage_shown(const C3BattleGeneralStage *);
/* Whether the submitted batch has been fully presented. */
int c3_battle_general_stage_idle(const C3BattleGeneralStage *);
int c3_battle_general_stage_step(C3BattleGeneralStage *, uint32_t ms, char *, size_t);
int c3_battle_general_stage_draw(C3BattleGeneralStage *, C3TitleRenderStats *, char *, size_t);
/* Poll until true before releasing storage (GPU work may be in flight). */
int c3_battle_general_stage_close(C3BattleGeneralStage *);

/* The move viewer (WazaViewer, wazaViewer.c fn_801D624C): `species` at the
 * attacker's seat (-grid distance, turned +90 degrees), no arena, no
 * trainers, no target, under the viewer's reset camera (mode 5 on the
 * attacker: rotation 0, height 30 : distance 70, the default 30-degree
 * lens; the distance here fits the model's idle loop, as the summary's
 * own model is fitted). The WZX layer (wzx.c3n) is optional: without it
 * the viewer only idles. Caller drains and closes its renderer first. */
int c3_battle_general_stage_load_viewer(C3BattleGeneralStage *, const C3Battle3dIndex *, uint16_t species,
                                        const char *root, FILE *, char *, size_t);
/* Calloc + root/index.c3n + load_viewer. On failure *out stays NULL,
 * unless the renderer could not be released: then *out is set and the
 * caller retries c3_battle_general_stage_free_viewer. */
int c3_battle_general_stage_open_viewer(C3BattleGeneralStage **out, const char *root, uint16_t species,
                                        FILE *, char *, size_t);
/* Close and free; false while the GPU still owns the models (retry). */
bool c3_battle_general_stage_free_viewer(C3BattleGeneralStage **);
/* Play `move` (its attack sequence for this Pokemon's PKX, else its
 * special root, as the battle chooses) and replay it after a pause until
 * another move is set. A move with no sequence plays its attack clip
 * instead, as the battle does: `role` 1 physical (PKX entry 2), 2 special
 * (entry 1), 0 none (c3_general_view_move_role). The previous move's
 * sequences, effect models and particle banks are released first; the
 * renderer restarts over the rest. The caller drains the GPU first.
 * 1 playing, 0 idle (move 0, or neither a sequence nor a clip), -1 error. */
int c3_battle_general_stage_viewer_move(C3BattleGeneralStage *, uint16_t move, unsigned role, const char *root, char *, size_t);
/* Whether a move is playing now (its sequence or clip, not between loops). */
int c3_battle_general_stage_viewer_playing(const C3BattleGeneralStage *);
/* The WZX layer's loaded sequences and particle banks, and the nodes its
 * finished runs started and skipped (all 0 without the layer). */
void c3_battle_general_stage_wzx_stats(const C3BattleGeneralStage *, unsigned *sequences, unsigned *banks,
                                       unsigned long *started, unsigned long *skipped);
/* #113: stages loaded from now on loop each arena record's alternate clip
 * (descriptor +64), as the battle floor's init script does under its story
 * flags; the caller decides and clears it (0) after the battle. */
void c3_battle_general_stage_set_arena_alternate(int on);

#endif
