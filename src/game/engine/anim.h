/* FF2 animation system (docs/re/ff2_engine_notes.md, "Animation system"). */
#ifndef ANIM_H
#define ANIM_H

#include <stdint.h>

typedef struct {
    uint16_t ptr;        /* +2E: current animation record */
    uint8_t bank;        /* +30: bank of records and frame entries */
    uint8_t timer;       /* +31: frames left on this record */
    uint8_t flags;       /* +32 */
    uint8_t flags33;     /* +33 */
    uint8_t prio;        /* +35: draw priority (record flags, low nibble) */
    uint8_t fbox;        /* the frame entry's +1 (box id), set with frame (C only, in an alignment gap) */
    uint16_t frame;      /* +36: frame entry */
    uint8_t frame_bank;  /* +38 */
    uint8_t fatt;        /* the frame entry's +2 (attack id), set with frame (C only, in an alignment gap) */
    uint16_t serial;     /* +86: animation serial */
    uint8_t f8c;         /* +8C */
} Anim;

/* FF2's global animation serial ($DC81) */
extern uint16_t anim_serial;

void anim_start(Anim *a, uint16_t record);   /* $82:E043 */
/* $82:E0AF: step to the next record now (walk animation clock) */
void anim_next(Anim *a);
/* $82:E067: the record's timer counted down; at 0 the next record (anim_next). Inline: most calls only count, and
 * the call with its argument push cost several times the count. -DANIM_CALL: out of line in anim.c */
#ifdef ANIM_CALL
void anim_advance(Anim *a);
#else
static inline void anim_advance(Anim *a)
{
    if (--a->timer == 0) anim_next(a);
}
#endif
/* fbox / fatt from the frame entry at frame_bank:frame (load_frame sets them with the frame; a host that loads an
 * object's fields itself and runs game_frame calls it, tools/harness/sandbox_host.c); -DFRAME_FIELDS_READ: the frame fields read the entry each
 * frame (game/engine/frame.c) and nothing sets them */
void anim_frame_ids(Anim *a);
/* the current record's flags byte (high nibble: event marks) */
uint8_t anim_record_flags(const Anim *a);
/* Bit 7 of the current record's flags: last frame of the animation. */
int anim_last_frame(const Anim *a);

#endif
