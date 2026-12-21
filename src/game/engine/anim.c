/*
 * FF2 animation system, rewritten from $82:E043-$82:E0E9.
 * Records are 4 bytes: frame entry (16-bit), duration (0 = jump to the
 * 16-bit address), flags (low nibble: draw priority, bit 7: last frame).
 * The draw-order list FF2 keeps through +4F/+51 is not reproduced: the
 * renderer sorts by `prio` itself.
 */
#include "anim.h"
#include "../ai/engine.h"

uint16_t anim_serial;

static uint32_t at(const Anim *a, uint16_t offset)
{
    return ((uint32_t)a->bank << 16) | (uint16_t)(a->ptr + offset);
}

#if defined(FF2_FLAT_DATA) && !defined(DATA_MASKED) && !defined(FRAME_DATA_AT)
#define ANIM_BANK_END 1
/* data_at's bank end from a table: (f >> 1) & $38000 is (bank & 7) << 15 for any 16-bit offset; -DFRAME_DATA_AT:
 * data_at */
static const uint8_t *const bank_end[8] = {
    ff2_data + 0x08000, ff2_data + 0x10000, ff2_data + 0x18000, ff2_data + 0x20000,
    ff2_data + 0x28000, ff2_data + 0x30000, ff2_data + 0x38000, ff2_data + 0x40000 };
#endif

/* the record at the animation's ptr from one pointer: its bank's end plus the offset with bit 15 set as a signed word,
 * as data8 reads each byte; record byte k there equals data8(at(a, k)) for k = 0-3 when the offset's low 15 bits are
 * under $7FFC (no + k carries into bit 15 or past $FFFF); 0 for any other offset (the reads then go through data8).
 * -DLOAD_FRAME_READS: always data8 / data16 */
#if defined(ANIM_BANK_END) && !defined(LOAD_FRAME_READS)
static inline const uint8_t *record_at(const Anim *a)
{
    uint16_t p = a->ptr;
    return (p & 0x7FFF) < 0x7FFC ? bank_end[a->bank & 7] + (int16_t)(p | 0x8000) : 0;
}
#endif

/* $82:E0B8: follow jump records, then load the current one */
static void load_frame(Anim *a)
{
    uint8_t duration;
#if defined(ANIM_BANK_END) && !defined(LOAD_FRAME_READS)
    const uint8_t *q;
    while ((q = record_at(a)) != 0) {
        if (q[2]) {
            a->timer = q[2];
            a->prio = (uint8_t)(q[3] & 0x0F);
            uint16_t f = (uint16_t)(q[0] | (q[1] << 8));
            a->frame_bank = a->bank;
            a->frame = f;
#ifndef FRAME_FIELDS_READ
            {   /* anim_frame_ids */
                const uint8_t *r = bank_end[a->bank & 7] + (int16_t)(f | 0x8000);
                a->fbox = r[1];
                a->fatt = r[2];
            }
#endif
            return;
        }
        a->ptr = (uint16_t)(q[0] | (q[1] << 8));
    }
#endif
    while ((duration = data8(at(a, 2))) == 0)
        a->ptr = data16(at(a, 0));
    a->timer = duration;
    a->prio = (uint8_t)(data8(at(a, 3)) & 0x0F);
    a->frame_bank = a->bank;
    a->frame = data16(at(a, 0));
#ifndef FRAME_FIELDS_READ
    anim_frame_ids(a);
#endif
}

#if defined(FF2_FLAT_DATA) && !defined(DATA_MASKED) && !defined(FRAME_DATA_AT)
void anim_frame_ids(Anim *a)
{
    const uint8_t *q = bank_end[a->frame_bank & 7] + (int16_t)(a->frame | 0x8000);
    a->fbox = q[1];
    a->fatt = q[2];
}
#elif defined(FF2_FLAT_DATA)
void anim_frame_ids(Anim *a)
{
    const uint8_t *q = data_at(((uint32_t)a->frame_bank << 16) | a->frame);   /* +1, +2 from one address */
    a->fbox = q[1];
    a->fatt = q[2];
}
#else
void anim_frame_ids(Anim *a)
{
    uint32_t f = ((uint32_t)a->frame_bank << 16) | a->frame;
    a->fbox = data8(f + 1);
    a->fatt = data8(f + 2);
}
#endif

void anim_start(Anim *a, uint16_t record)
{
    a->ptr = record;
    a->bank = 0x83;
    a->flags |= 0x05;
    a->f8c = 0;
    a->flags33 &= (uint8_t)~0x04;
    if (++anim_serial == 0) anim_serial++;
    a->serial = anim_serial;
    load_frame(a);
}

#ifdef ANIM_CALL
void anim_advance(Anim *a)
{
    if (--a->timer == 0) {
        a->ptr += 4;
        load_frame(a);
    }
}
#endif

void anim_next(Anim *a)
{
    a->ptr += 4;
    load_frame(a);
}

uint8_t anim_record_flags(const Anim *a)
{
#if defined(ANIM_BANK_END) && !defined(LOAD_FRAME_READS)
    const uint8_t *q = record_at(a);
    if (q) return q[3];
#endif
    return data8(at(a, 3));
}

int anim_last_frame(const Anim *a)
{
    return (anim_record_flags(a) & 0x80) != 0;
}
