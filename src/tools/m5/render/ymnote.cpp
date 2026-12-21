// Renders single YM2151 notes for patch fitting (tools/m5/fmfit.py) on ymfm, the YM2151
// core MAME uses (BSD-3, built from the local MAME source tree). The patch is written the way
// the milestone 5 driver writes it (tools/m5/z80/driver.c fm_patch: registers $40-$F8 per
// operator, $20 = $C0 | FB/CON, $38 = PMS/AMS, $60 TLs with the attenuation added on carriers).
//
// stdin, one note per line: <patch: 27 bytes as hex> <MIDI note, may be fractional> <gate s>
// <length s> [attenuation]; stdout: each note's samples as int16 (left + right) / 2, mono,
// at 3579545 / 64 Hz, notes concatenated in input order.
#include "ymfm_opm.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

struct Intf : ymfm::ymfm_interface {};

static const int kcnote[12] = {0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14};

int main() {
    const double sr = 3579545.0 / 64.0;
    char line[512];
    Intf intf;
    ymfm::ym2151 ym(intf);
    std::vector<int16_t> out;
    auto w = [&](int r, int v) { ym.write_address(r); ym.write_data(v); };
    while (fgets(line, sizeof line, stdin)) {
        char hex[64];
        double midi, gate, len;
        int att = 0;
        if (sscanf(line, "%63s %lf %lf %lf %d", hex, &midi, &gate, &len, &att) < 4) continue;
        uint8_t p[27];
        for (int i = 0; i < 27; i++) { unsigned v; sscanf(hex + 2 * i, "%2x", &v); p[i] = v; }
        ym.reset();
        const int ch = 0;
        const uint8_t *q = p + 2;
        for (int r = 0; r < 6; r++)
            for (int op = 0; op < 4; op++, q++)
                if (r != 1) w(0x40 + (r << 5) + (op << 3) + ch, *q);
        w(0x20 + ch, 0xC0 | p[0]);
        w(0x38 + ch, p[26]);
        for (int op = 0; op < 4; op++) {
            int tl = p[6 + op];
            if (p[1] & (1 << op)) tl = std::min(127, tl + att);
            w(0x60 + (op << 3) + ch, tl);
        }
        double m = midi - 13.0;
        if (m < 0) m = 0;
        if (m > 95.98) m = 95.98;
        int n = (int)std::floor(m);
        int kf = (int)std::lrint((m - n) * 64);
        if (kf > 63) kf = 63;
        w(0x30 + ch, kf << 2);
        w(0x28 + ch, (n / 12) << 4 | kcnote[n % 12]);
        w(0x08, 0x78 | ch);
        size_t ns = (size_t)(len * sr), ng = (size_t)(gate * sr);
        size_t base = out.size();
        out.resize(base + ns);
        for (size_t i = 0; i < ns; i++) {
            if (i == ng) w(0x08, ch);
            ymfm::ym2151::output_data o;
            ym.generate(&o);
            out[base + i] = (int16_t)((o.data[0] + o.data[1]) / 2);
        }
        fwrite(out.data() + base, 2, ns, stdout);
        out.resize(base);
    }
    return 0;
}
