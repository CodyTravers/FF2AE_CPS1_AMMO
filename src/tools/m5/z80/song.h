/* Song data layout for the milestone 5 driver: tools/m5/rompack.py writes each song as an
   M5Song (11 bytes, little-endian pointers, no padding) with its streams, init list and
   patches, and the song table at M5_TABLE. */
#ifndef M5_SONG_H
#define M5_SONG_H
#include <stdint.h>
#define M5_MAX_CHANS 12
#define M5_TABLE ((const uint8_t *)0x7F00)

typedef struct {
    uint8_t nchans;
    const uint8_t *chan;              /* nchans pairs: type (1 FM, 2 OKI), hardware channel */
    const uint8_t * const *ptr;       /* nchans byte-code streams */
    uint16_t tempo;                   /* 8.8 ticks per update */
    const uint8_t *init;              /* register, value pairs, $FF ends */
    const uint8_t (*patches)[27];     /* the song's YM2151 patches */
} M5Song;
#endif
