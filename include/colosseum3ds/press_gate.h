#ifndef COLOSSEUM3DS_PRESS_GATE_H
#define COLOSSEUM3DS_PRESS_GATE_H
#include <stdint.h>

/* One button press acts in one UI layer. A layer that opens, or that has
 * just consumed a press, closes its gate: buttons down at that moment are
 * ignored until they are released, and only a fresh press (a new edge after
 * the release) reaches the layer. Without it a layer opened in the frame
 * of a press (or from a press replayed after a render wait) would act on a
 * press the player made for the layer before it, without ever having been
 * shown.
 *
 * Call c3_press_gate_take once every frame with that frame's held buttons
 * and edges; it returns the edges the layer may act on. */
typedef struct { uint16_t blocked; uint8_t unseen; } C3PressGate;

/* The layer opened: everything down now (this frame's edges included)
 * belongs to an earlier layer. */
static inline void c3_press_gate_close(C3PressGate *gate) { gate->blocked = 0xFFFFu; }
/* The layer was drawn but is not on screen yet: the bottom screen shows it
 * at the next poll's flush. The edges the next take reads, including those
 * a render wait deferred to it (c3_render_recover polls while the GPU is
 * busy, most of a ~11 fps battle frame), were made while the earlier layer
 * was still showing (#105), so that take closes the gate first. No one
 * reacts to a page within the frame it appears in, so no press meant for
 * it is lost. */
static inline void c3_press_gate_drawn(C3PressGate *gate) { gate->unseen = 1; }
/* The layer consumed these edges; they stay blocked until released. */
static inline void c3_press_gate_consume(C3PressGate *gate, uint16_t pressed) { gate->blocked |= pressed; }
static inline uint16_t c3_press_gate_take(C3PressGate *gate, uint16_t held, uint16_t pressed)
{
    if (gate->unseen) { gate->unseen = 0; c3_press_gate_close(gate); }
    uint16_t open = (uint16_t)(pressed & ~gate->blocked);
    gate->blocked &= held; /* a released button is free for its next press */
    return open;
}
#endif
