// Offline preview renderer for milestone 5: plays a timed write log on ymfm's YM2151
// (the emulator MAME uses; BSD-3, built from the local MAME source tree) and an MSM6295
// model, mixed as MAME's CPS-1 config does (YM2151 L and R at 0.35 each and the OKI at 0.30
// into one mono speaker). The final check of a song is always the real Z80 driver in MAME.
//
// Log lines: "<seconds> y <reg> <val>" (YM2151 write) or "<seconds> o <byte>" (OKI write),
// values in hex. usage: ymrender <log> <oki rom 256 KB> <out.wav> [seconds]
#include "ymfm_opm.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

struct Intf : ymfm::ymfm_interface {};

struct Oki {
    std::vector<uint8_t> rom;
    struct V { bool on = false; uint32_t pos = 0, end = 0; int sig = 0, si = 0; double vol = 0; int nib = 0; };
    V v[4];
    int pend = -1;
    static int step(int i) { return (int)(16.0 * std::pow(1.1, i)); }
    void write(uint8_t b) {
        static const double vt[16] = {32 / 32., 22 / 32., 16 / 32., 11 / 32., 8 / 32., 6 / 32., 4 / 32.,
                                      3 / 32., 2 / 32., 0, 0, 0, 0, 0, 0, 0};
        if (pend >= 0) {
            int mask = b >> 4;
            uint32_t base = pend * 8;
            uint32_t s = (rom[base] << 16 | rom[base + 1] << 8 | rom[base + 2]) & 0x3ffff;
            uint32_t e = (rom[base + 3] << 16 | rom[base + 4] << 8 | rom[base + 5]) & 0x3ffff;
            for (int i = 0; i < 4; i++)
                if (mask & (1 << i) && !v[i].on && s < e) {
                    v[i].on = true; v[i].pos = s * 2; v[i].end = (e + 1) * 2;
                    v[i].sig = 0; v[i].si = 0; v[i].vol = vt[b & 15];
                }
            pend = -1;
        } else if (b & 0x80) {
            pend = b & 0x7f;
        } else {
            int mask = b >> 3;
            for (int i = 0; i < 4; i++)
                if (mask & (1 << i)) v[i].on = false;
        }
    }
    double clock() {
        static const int adj[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
        double out = 0;
        for (auto &x : v) {
            if (!x.on) continue;
            int n = rom[x.pos / 2] >> ((x.pos & 1) ? 0 : 4) & 15;
            int st = step(x.si);
            int d = ((2 * (n & 7) + 1) * st) / 8;
            x.sig += (n & 8) ? -d : d;
            if (x.sig > 2047) x.sig = 2047;
            if (x.sig < -2048) x.sig = -2048;
            x.si += adj[n & 7];
            if (x.si < 0) x.si = 0;
            if (x.si > 48) x.si = 48;
            out += x.sig * x.vol / 2048.0;
            if (++x.pos >= x.end) x.on = false;
        }
        return out;
    }
};

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: ymrender <log> <oki rom> <out.wav> [seconds]\n"); return 1; }
    struct Ev { double t; char k; int a, b; };
    std::vector<Ev> ev;
    FILE *f = fopen(argv[1], "r");
    char line[256];
    while (fgets(line, sizeof line, f)) {
        Ev e{}; char k; unsigned a = 0, b = 0;
        if (sscanf(line, "%lf %c %x %x", &e.t, &k, &a, &b) >= 3) { e.k = k; e.a = a; e.b = b; ev.push_back(e); }
    }
    fclose(f);
    Oki oki;
    oki.rom.resize(0x40000);
    FILE *r = fopen(argv[2], "rb");
    if (fread(oki.rom.data(), 1, 0x40000, r) != 0x40000) { fprintf(stderr, "short OKI ROM\n"); return 1; }
    fclose(r);
    double secs = argc > 4 ? atof(argv[4]) : (ev.empty() ? 1 : ev.back().t + 2);
    const double clk = 3579545.0;
    const double sr = clk / 64.0;
    const double okr = 1e6 / 132.0;
    Intf intf;
    ymfm::ym2151 ym(intf);
    ym.reset();
    size_t n = (size_t)(secs * sr), ei = 0;
    std::vector<int16_t> out(n);
    double okacc = 0, okv = 0, okprev = 0, peak = 0;
    long clipped = 0;
    for (size_t i = 0; i < n; i++) {
        double t = i / sr;
        while (ei < ev.size() && ev[ei].t <= t) {
            if (ev[ei].k == 'y') { ym.write_address(ev[ei].a); ym.write_data(ev[ei].b); }
            else oki.write(ev[ei].a);
            ei++;
        }
        ymfm::ym2151::output_data o;
        ym.generate(&o);
        okacc += okr / sr;
        while (okacc >= 1.0) { okprev = okv; okv = oki.clock(); okacc -= 1.0; }
        double ok = okprev + (okv - okprev) * okacc;
        double s = 0.35 * (o.data[0] + o.data[1]) / 32768.0 + 0.30 * ok;
        if (std::fabs(s) > peak) peak = std::fabs(s);
        if (s > 1) { s = 1; clipped++; }
        if (s < -1) { s = -1; clipped++; }
        out[i] = (int16_t)std::lrint(s * 32767);
    }
    FILE *w = fopen(argv[3], "wb");
    uint32_t rate = (uint32_t)std::lrint(sr), bytes = n * 2;
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, w); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, w); };
    fwrite("RIFF", 1, 4, w); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, w); u32(16); u16(1); u16(1);
    u32(rate); u32(rate * 2); u16(2); u16(16); fwrite("data", 1, 4, w); u32(bytes);
    fwrite(out.data(), 2, n, w);
    fclose(w);
    fprintf(stderr, "%zu samples at %u Hz, peak %.3f, clipped %ld\n", n, rate, peak, clipped);
    return 0;
}
