"""FF2's areas after stage 1 for the CPS-1 sandbox: stage 2 (areas 3-5) and the car bonus stage
(area 6), converted as stage 1's areas (build_stage_assets.py) and added to an asset folder that
already holds the whole chain (tools/build/build_assets.sh), without changing anything in it.

usage: python3 -I build_later_areas.py <ff2 rom> - <assets dir> --moments [<moments table>]
           --recorded <later areas table> [--areas 3-6] [--copies <bgcopy log>...]
           [--scan <sprite_scan table>...] [--misses <bot_host log>...] [--preview <dir>]

The second argument is a placeholder (give -).

--moments: each area's map dump and its colour states are the recorded moments of
tools/rombuild/recorded/a_stage.tsv (or the table given), their work RAM, VRAM and CGRAM built from the ROM
(tools/rombuild/grp_a_stage.py); the characters at word 0 for both layers (PLAY_CHR), the band's BG1
registers from the table.

--recorded (tools/convert/recorded.py: tools/rombuild/recorded/later_areas.tsv): the camera ranges, the
colour states' camera x, the chain's block copies ($80:A340, in game order) and the mode-2 camera offsets.
The colour states are each new value of the colours the map draws, from the camera x where it first shows
(FF2's palette set loads, op $85, and area 4's palette object, which copies one of eight sets into BG
palette 7 as the camera passes 384, 512, ... 1283). Any --copies log (tools/bot/bot_host.c BGCOPY=1) adds
the copies the chain did not make.

Everything goes into the megaman profile's extension ranges (cps1_board.py: scroll2 codes from
0x8000, scroll3 from 0x3400, sprites from 0x4400), which no other builder uses, so the home
ranges, every earlier array and every earlier code stay as they are (stage 1's presentation and
its checks do not move). Output: later_assets.h / later_assets.c and the tiles in gfx.bin.

Backgrounds (per area, as stage 1's):
- both layers rendered from the dump's stage map (render_area_map.render) in each colour state,
  colours as CPS-1 shows them (quant), cut to what the cameras show (the area's camera ranges
  plus 16 pixels: copy sources and unused pages left out), widened 3/2;
- the street (scroll2, 16 x 16) by windows of 24 columns with 16 palettes each, each in the
  colours FF2 holds while the camera shows it; the back layer (scroll3, 32 x 32) whole with 32
  palettes, one tile set over the colour states (the pens that differ poked at each state's
  camera x: StageArea.state_pens / state_x);
- MERGE: a back layer that scrolls with the street ($AB5E = 2) has its high-priority pixels
  merged into the street as front pixels (they cover the street's low-priority pixels and the
  sprites on the SNES, which scroll3 cannot). Area 5's back layer moves at quarter speed first
  (mode 6: the airliner through the hangar's opening) and at full speed from camera 976 on, 576
  pixels behind the street (the hangar's shutter, high priority): the offset is the recorded
  table's mode-2 camera offset, not the map dump's (which is in mode 6);
- ORDER: the car (area 6) is drawn by FF2 on BG2 with high priority over BG1's garage (BG1 holds
  only its dark silhouette): the area's CPS-B layer order puts scroll3 (the car) above scroll2,
  below the sprites (FF2's players walk in front of it), and the car layer is converted without
  priority groups.

Block copies, exactly: FF2 copies a block of 8 x 8 map words from a source to a destination
(the VRAM tilemap, and the stage map when kept). Widened, FF2's 8-pixel tiles do not fall on
CPS-1's 16 / 32-pixel cells, so a cell can show parts of several copies, applied in any order
(the car's damage: one part's copies overlap another's, in the order the hits come), and a
cell's look is given by which copy last wrote each FF2 tile under it (its writers). Every cell a
copy touches gets a small state machine: its states are the writer tuples it can reach (copies
that are not kept: any order, any number of times; kept copies: in the chain's
order, so area 5's shutter of 76 kept one-row copies has one state per row), each state's cell
(code, attribute) converted with the area (appended to the window or the back layer before
conversion, so they share their palettes), and for each state and each copy touching it the
state it goes to. The sandbox keeps one state per cell for what the tilemap shows and one for the
stage map (kept copies only: a column streamed in again shows the map), so nothing is lost and
no order is assumed. A copy whose cells all stay the same is dropped (area 5's back-layer copies
of rows redrawn from the map). Copies of the back layer that MERGE moves into the street change
street cells.

Occluders: the street's front pixels as sprite tiles, for the objects FF2 draws behind them while the
level's sprite priority is 3 (main.c, later.c later_occlude: area 5's enemies behind the shutter). Each
(code, palette, group) a street cell with front pixels shows (the columns and every copy-cell state)
gets a sprite tile of its front pens (group 1: all, group 2: the split palette's pens 8-14) in their
colours, the other pixels transparent; the colours, a tuple over the area's colour states each, share
sprite palette 26 (one page a state). An area whose front pixels hold more than 15 colour tuples gets
none (area 7: 44) and keeps the piece rule. LaterArea.occ_key / occ_code / occ_pal.

Sprites: every (graphics address, frame entry) of the --scan tables (tools/rombuild/recorded: the
areas' recorded sprite scans), the entries between recorded ones (build_sandbox_assets.fill_tables) and
every frame the bosses' reaction animations show (REACTIONS: held, knees, thrown, swung over,
tossed, pile-driven, landing, getting up; reaction_frames) that the stage 1 frames do not have,
converted as build_sandbox_assets.build_sprites does, with codes from the sprite extension range
(the reaction frames' tiles after the recorded frames'): frames2 (sorted by key); a graphics address stage 1 has
no index for gets one from GFX_KEYS on (gfx_keys2), so stage 1's indexes (and FF2's +2C values
in the game) stay. Sprite palettes per area: FF2 draws 17-23 palette ids an area here (28 in
stage 2), the build has 26 id palettes: each area's map is stage 1's pal_map with the palettes of
ids the area does not draw (the three characters' ids and $43-$45 kept) given to the ids it draws
that stage 1 has none for.
"""
import os
import pickle
import re
import sys
from collections import Counter, defaultdict, deque

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "re"))
import build_m0_assets as m0  # noqa: E402
import build_stage_assets as bsa  # noqa: E402
import recorded  # noqa: E402
import render_area_map as ram  # noqa: E402
from PIL import Image  # noqa: E402
from snes_ppu import decode_tile, palette  # noqa: E402

BOARD = m0.BOARD
SC2_DIM, SC3_DIM, WIN = 16, 32, 24
MARGIN = 16                       # pixels around the camera ranges kept (the screen shake, rounding)
WIN_OVERLAP = 64                  # camera pixels a colour state must hold while a window is on screen
# colour states keyed by FF2's palette copies instead of the camera: area 4's palette object copies set
# n of $7F:8900 + $20 n into BG palette 7 ($7E:211E) as the camera passes 384, 512, ... 1283 (where the
# capture's camera states start); state n + 1 follows copy n (set 14's load comes with copy 5)
PCOPY = {4: (0x211E, 0x8900, 0x20)}
# colour states made from FF2's palette copies over the dump's colours (the captured camera states dropped):
# area 17's torches ($32) copy set n of $7F:9660 + $20 n (n = 0-4) into BG palette 7 every 4 frames; the
# cycle $31 of areas 20-21 copies 64 bytes at $7F:9980 (area 20) / $7F:9C80 (area 21) + $40 n (n = 0-2) into
# BG palettes 4 and 7 ($20BE, $211E), from the dump's $7F. State 0 is the first captured state, state n + 1 follows copy n (PCOPY keys
# the first destination); every street window takes every state (they are not tied to the camera)
PCYCLE = {17: (0x9660, 0x20, 5, (7,)), 20: (0x9980, 0x40, 3, (4, 7)), 21: (0x9C80, 0x40, 3, (4, 7))}
PCOPY.update({a: (0x203E + 32 * pals[0], base, step) for a, (base, step, _, pals) in PCYCLE.items()})
# area 10 (the train's roof): page row 1 holds both layers' pages, BG2's city in columns 0-1 and BG1's
# station in columns 7-8 (the street's camera goes down there at the area's end), so each layer takes
# its own; FF2 never streams BG2 during the ride, its 512-pixel tilemap holds the city and the camera
# runs through 4,096 pixels (back_loop: the back layer is those 512 pixels, its columns wrapped); BG1's
# lines 0-135 show the tilemap's rows 0-16 at $DC6F (the posts passing over the train: band), which
# are drawn as sprites (later.c later_band) and left out of the street. Area 9: FF2 shows BG2's lines 0-87
# (the skyline) at $DC6F, written by type $2D ($81:F47C) as half the second layer's x, and the lines below
# at the second layer's x; scroll3 has one x, so the whole back layer takes $DC6F while the object lives
# (back_desc; docs/m3_art.md: the skyline exact, the lower band at quarter speed instead of half)
# 11: bonus 2's camera runs to 1792 (the second layer 128 + x / 2 = 1024); the chain's recording ended the
# stage at 828 (its bonus budget), so its camera ranges stop there
# 17: BG2 is the rain, all high priority (its pens 1-5 cycled by type $32's palette copies), so in front of the
# street and of the priority-2 sprites (mode 1: BG2 high over OBJ 2; the area's level stays at $2000): scroll3 over
# the sprites (back_over_sprites), its low-priority pixels dropped. BG2's map is the two pages of page row 1 (512
# pixels, tilemap 64 wide), which FF2's second layer (x 256-1024) shows wrapped: back_loop
SPEC = {5: dict(merge=True), 6: dict(order="back_over_street"), 11: dict(cam_x1=(1792, 1024)),
        17: dict(order="back_over_sprites", back_loop=512),
        9: dict(back_desc=0xF47C, depart=dict(desc=0xF83D, frontier=1024, rows=10, src_dy=512, y0=16)),
        10: dict(drop_pages={0: [(1, 0), (1, 1)], 1: [(1, 7), (1, 8)]}, back_loop=512, band=136),
        # stage 6's mode-2 areas: BG2's high-priority tiles (area 21-22's fire pot) in front of the street
        # area 18: the chain's recording stalled on the climb (camera 768, 89; its forced end), so its camera
        # ranges stop there; the game's camera climbs to y 8, runs right to 1536 and down to 264 (the bot's,
        # out/m3f_s6_video), the second layer with it (mode 2, y + 512)
        18: dict(merge=True, cam_x1=(1536, 1536), cam_y0=(8, 520)), 21: dict(merge=True), 22: dict(merge=True),
        # area 19: type $30 ($81:F5D4, sub-type 1) shows BG2's lines 0-95 (map y 264-359 at the area's fixed
        # y) at $DC6F = $3D0 - ($3D0 - x) / 2 and the lines below at the second layer's x, which moves with the
        # street (mode 2, offset 0, 256): BG2 from map y 360 down goes into the street behind its pixels, and
        # scroll3 (the rows above) takes $DC6F while the object lives (back_desc)
        19: dict(merge=True, back_desc=0xF5D4, back_below=360),
        # area 20: BG2's only high-priority pixels are the staircase's banister and pillar at the area's start
        # (x 256-319), shown over BG1 while the layers move together (mode 2, offset 0, 256); the camera leaves
        # them before mode 4 scrolls BG2 apart: merged into the street there
        20: dict(merge=True),
        # area 8: the camera holds at 256 for the area's first 80 shown frames (fade-in, title), which the
        # inventory's ranges skip (they start 150 frames into the area: 291, cut at 275 with the margin), so the
        # street's x 256-274 shown then was missing; the second layer (320 there, 328 in the inventory) is inside
        # the margin and keeps its range
        8: dict(cam_x0=(256, None))}
# stage 5's water (type $22, $81:ED2A): FF2's HDMA scrolls BG2's lines from the object's y ($50 / $70) down
# by one of eight sways a line in turn, line L (BG2's y copy $2038 = $107 in every dump: screen row r shows
# line $108 + r, so the first is 344 / 376, a multiple of 8) taking sway L & 7; the 16 patterns of 8 sways
# from $84:F265 (word (p + 4k) & 31 for phase p = (tick & $3E) / 2; pattern (p >> 2) * 2 + (p & 3 != 0)).
# Lines from the first, until where the street hides BG2 (area 13: rows 80-107; area 14: rows 112-215)
WATER = {13: (344, 372), 14: (376, 480)}
WATER_SWAY = 0x84F265
WATER_ALT = {}                    # main: the scroll3 range the water's tiles take (cps1_board EXT2)
WATER_TABLE = []                  # main: $84:F265's 32 sways
LAYERS_GAME = 0x12CE              # CPS-B layer control: scroll3, scroll2, sprites, scroll1 (main.c)
LAYERS_BACK_OVER = 0x138E         # scroll2, scroll3, sprites, scroll1
LAYERS_BACK_TOP = 0x1C8E          # scroll2, sprites, scroll3, scroll1 (order "back_over_sprites")
ORDER_LAYERS = {"back_over_street": LAYERS_BACK_OVER, "back_over_sprites": LAYERS_BACK_TOP}
KEPT_IDS = (0x00,)               # Maki's set-0 palette: her hair pieces' (main.c hair_pal, pal_map[$00])
FLASH_IDS = (0x24, 0x25)          # the hit flashes ($82:E211 shows +5B until the next frame): any area
LAST_IDS = (0x01, 0x02, 0x43, 0x44, 0x45)   # the characters' ids: a player in its own +2D takes its own
                                  # palette (27-29), so these slots go last to ids the area draws


def w16(b, a):
    return b[a] | (b[a + 1] << 8)


def ext(layer):
    """The layer's extension range (cps1_board.py EXT): (first, last) codes."""
    rs = BOARD.ranges[layer]
    if len(rs) < 2:
        raise SystemExit(f"CPS1_BOARD={BOARD.name}: no extension range for {layer} (the later areas need megaman)")
    return rs[1]


# ---------------------------------------------------------------- the capture

def read_frames(segs, area):
    """frames.tsv rows of the area in these segments: (frame, cam_x, cam_y, cam2_x, cam2_y, mode)"""
    out = []
    for d in segs:
        p = os.path.join(d, "frames.tsv")
        if not os.path.exists(p):
            continue
        with open(p) as f:
            head = f.readline().rstrip("\n").split("\t")
            ix = {k: i for i, k in enumerate(head)}
            for line in f:
                r = line.rstrip("\n").split("\t")
                if len(r) != len(head) or int(r[ix["adc6"]]) != area:
                    continue
                out.append((int(r[ix["frame"]]), int(r[ix["cam_x"]]), int(r[ix["cam_y"]]), int(r[ix["cam2_x"]]),
                            int(r[ix["cam2_y"]]), int(r[ix["ab5e"]])))
    return out


def read_copies(segs, area, logs, chain=None):
    """The area's block copies, distinct, in the order first made: (src_x, src_y, dst_x, dst_y, width,
    rows, layer, keep). The chain's bgcopy.tsv gives $80:A340's A (layer: its low byte not 0 = BG2),
    a bot_host BGCOPY log the layer itself. chain: the chain's copies from the recorded table instead."""
    seen, out = set(), []
    lines = []
    for d in segs if chain is None else ():
        p = os.path.join(d, "bgcopy.tsv")
        if os.path.exists(p):
            for line in open(p):
                f = line.split()
                if len(f) >= 11 and f[0] == "bgcopy" and int(f[1]) == area:
                    v = [int(x) for x in f[2:11]]
                    lines.append((v[8], (v[0], v[1], v[2], v[3], v[4], v[5], 1 if v[7] & 0xFF else 0, v[6])))
    lines.sort(key=lambda t: t[0])
    order = [c for _, c in lines] if chain is None else list(chain)
    for p in logs:
        for line in open(p):
            f = line.split()
            if len(f) >= 10 and f[0] == "bgcopy" and int(f[1]) == area:
                v = [int(x) for x in f[2:10]]
                order.append((v[0], v[1], v[2], v[3], v[4], v[5], v[7], v[6]))
    for c in order:
        if c not in seen:
            seen.add(c)
            out.append(c)
    return out


def kept_order_check(logs, area, copies, report):
    """The kept copies in a --copies log against the chain's order."""
    kept = [c for c in copies if c[7]]
    for p in logs:
        got = []
        for line in open(p):
            f = line.split()
            if len(f) >= 10 and f[0] == "bgcopy" and int(f[1]) == area and int(f[8]):
                v = [int(x) for x in f[2:10]]
                c = (v[0], v[1], v[2], v[3], v[4], v[5], v[7], v[6])
                if c not in got:
                    got.append(c)
        if got:
            same = [c for c in kept if c in got] == got
            report.append(f"area {area}: {len(got)} kept copies in {os.path.basename(p)}, "
                          f"{'in the chain order' if same else 'NOT in the chain order'}")


# ---------------------------------------------------------------- rendering

class Map:
    """The area's stage map (bank $7F pages, $AB67) with word overrides: map words by FF2 world
    tile (x >> 3, y >> 3); drop: (page row, page column) pairs left out (another layer's)."""
    def __init__(self, w, drop=()):
        self.w = w
        self.pages = [w16(w, 0xAB67 + 2 * i) for i in range(256)]
        for r, c in drop:
            self.pages[r * 32 + c] = 0xFFFF

    def addr(self, x, y):
        p = self.pages[((y >> 8) & 7) * 32 + ((x >> 8) & 31)]
        return None if p == 0xFFFF else 0x10000 + p + (((y & 255) >> 3) * 32 + ((x & 255) >> 3)) * 2

    def word(self, x, y):
        a = self.addr(x, y)
        return None if a is None else w16(self.w, a)


class Renderer:
    """Pixels of one layer (FF2 world coordinates) from map words, as render_area_map.render
    draws them: (r, g, b, 255) and priority 128 / 255, colours quantised (bsa.quant)."""
    def __init__(self, vram, chr_word):
        self.vram, self.chr, self.cache = vram, chr_word, {}

    def tile(self, word, pal):
        t, pn = word & 0x3FF, (word >> 10) & 7
        if t not in self.cache:
            self.cache[t] = decode_tile(self.vram, (self.chr * 2 + t * 32) & 0xFFFF, 4)
        rows = self.cache[t]
        prio, hf, vf = (word >> 13) & 1, (word >> 14) & 1, (word >> 15) & 1
        out = []
        for y in range(8):
            row = rows[7 - y if vf else y]
            line = []
            for x in range(8):
                c = row[7 - x if hf else x]
                if c:
                    r, g, b = pal[pn * 16 + c]
                    line.append(((r >> 4) * 17, (g >> 4) * 17, (b >> 4) * 17, 255, 255 if prio else 128))
                else:
                    line.append(None)
            out.append(line)
        return out


def in_box(box, x, y):
    return box is None or (box[0] <= x < box[2] and box[1] <= y < box[3])


# ---------------------------------------------------------------- the ROM mode's moments

PLAY_CHR = (0, 0)                 # BG1 / BG2 character bases of the play screens (every .ppu of play)


class RomMoments:
    """--moments: an area's map dump and colour states as recorded moments built from the ROM
    (tools/rombuild/grp_a_stage.py, tools/rombuild/recorded/a_stage.tsv)"""
    def __init__(self, rom_path, table=None):
        sys.path.insert(0, os.path.join(HERE, "..", "rombuild"))
        import ff2_image as fi
        import grp_a_stage as gs
        self.gs, self.rom, self.t = gs, fi.load_rom(rom_path), gs.load(table or gs.TABLE)

    def dump(self, a):
        """(name, work RAM, VRAM, CGRAM, band registers) of the area's map dump"""
        name = next(n for n, m in self.t.items() if m["area"] == a and m.get("cam"))
        mo, gs = self.t[name], self.gs
        return name, gs.wram(self.rom, mo), gs.vram(self.rom, mo), gs.cgram(self.rom, mo), mo["band"]

    def states(self, a):
        """the CGRAM of each colour state a<NN>.s<i>, in order"""
        out = []
        while "a%02d.s%d" % (a, len(out)) in self.t:
            out.append(self.gs.cgram(self.rom, self.t["a%02d.s%d" % (a, len(out))]))
        return out


# ---------------------------------------------------------------- one area

class Area:
    def __init__(self, a, inv, budget, report, rec=None, mom=None):
        self.a, self.report = a, report
        self.band_regs = None
        if mom is not None:                           # the ROM mode: the moments, the recorded table's cameras
            name, self.w, self.vram, self.cgram, self.band_regs = mom.dump(a)
            x = dict(rec["cam"], dump=name, chr0=PLAY_CHR[0], chr1=PLAY_CHR[1], segs=[])
        else:
            x = inv[str(a)]
            if rec is not None:                       # the recorded table's camera ranges
                x = dict(x, **rec["cam"])
            base = os.path.abspath(x["dump"]) if not os.path.isabs(x["dump"]) else x["dump"]
            self.w = open(base + ".wram", "rb").read()
            self.vram = open(base + ".vram", "rb").read()
            self.cgram = open(base + ".cgram", "rb").read()
        self.x = x
        self.segs = [os.path.abspath(s) if not os.path.isabs(s) else s for s in x["segs"]]
        self.chr = (x["chr0"], x["chr1"])
        w = self.w
        pages = [w16(w, 0xAB67 + 2 * i) for i in range(256)]
        m = MARGIN
        cx1, c2x1 = x["cam_x"][1], x["cam2_x"][1]
        ext = SPEC.get(a, {}).get("cam_x1")           # the camera's limit where the recordings stop short of it
        if ext:
            cx1, c2x1 = max(cx1, ext[0]), max(c2x1, ext[1])
        cx0, c2x0 = x["cam_x"][0], x["cam2_x"][0]
        ext = SPEC.get(a, {}).get("cam_x0")           # the camera's left where the recordings' ranges start late
        if ext:
            cx0 = min(cx0, ext[0])
            if ext[1] is not None:
                c2x0 = min(c2x0, ext[1])
        cy0, c2y0 = x["cam_y"][0], x["cam2_y"][0]
        ext = SPEC.get(a, {}).get("cam_y0")           # the same for the camera's top
        if ext:
            cy0, c2y0 = min(cy0, ext[0]), min(c2y0, ext[1])
        self.view = ((cx0 - m, cy0 - m, cx1 + 256 + m, x["cam_y"][1] + 224 + m),
                     (c2x0 - m, c2y0 - m, c2x1 + 256 + m, x["cam2_y"][1] + 224 + m))
        # each layer's page rows: those its camera shows (stage 3's street rises from page row 1 to row 0
        # and its back layer is shown from row 3, which the map dump's camera rows do not give)
        self.rows = tuple(list(range(max(0, v[1] + m) >> 8, min(7, (v[3] - 1) >> 8) + 1)) for v in self.view)
        self.y0, self.y1 = self.rows[0][0] * 256, self.rows[1][0] * 256
        self.spec = SPEC.get(a, {})
        self.loop = self.spec.get("back_loop")
        if self.loop:                                     # the back layer: its tilemap's width, wrapped
            v = self.view[1]
            self.view = (self.view[0], (0, v[1], self.loop, v[3]))
        self.band = self.spec.get("band", 0)
        if mom is not None:
            sts = [(0, 0, b) for b in mom.states(a)]
        else:
            sts = pickle.load(open(os.path.join(budget, "maps", f"area{a:02d}", "states.pickle"), "rb"))
        if rec is not None:                           # the states' camera from the recorded table
            if len(rec["states"]) != len(sts):
                raise SystemExit(f"area {a}: {len(rec['states'])} recorded colour states, {len(sts)} in states.pickle")
            sts = [(cx, cy, b) for (cx, cy), (_, _, b) in zip(rec["states"], sts)]
        if not sts:
            sts = [(0, 0, self.cgram)]
        # the first state holds from the area's start (states are found from 120 frames in)
        self.states = [(0 if i == 0 else cx, palette(b)) for i, (cx, cy, b) in enumerate(sts)]
        if a in PCYCLE:
            base, step, n, pals = PCYCLE[a]
            sts = [(0, 0, sts[0][2])]                     # the first captured state's colours
            for k in range(n):
                b = bytearray(sts[0][2])
                for i, pl in enumerate(pals):
                    o = 0x10000 + base + step * k + 32 * i
                    b[32 * pl:32 * pl + 32] = self.w[o:o + 32]
                sts.append((0, 0, bytes(b)))
            self.states = [(0, palette(b)) for _, _, b in sts]
            report.append(f"area {a}: {len(sts)} colour states from the palette copies at $7F:{base:04X} + ${step:X} n "
                          f"into BG palettes {list(pals)} (the first captured state's colours first)")
        self.spec = SPEC.get(a, {})
        self.merge = None
        if self.spec.get("merge"):
            if rec is not None:
                offs = Counter(rec["offsets"])
            else:
                offs = Counter((f[3] - f[1], f[4] - f[2]) for f in read_frames(self.segs, a) if f[5] == 2)
            (ox, oy), n = offs.most_common(1)[0]
            self.merge = (ox, oy + self.y0 - self.y1)      # merge_front's dx, dy (image coordinates)
            report.append(f"area {a}: back layer merged into the street at the mode-2 offset (camera "
                          f"difference {ox}, {oy}: {n} of {sum(offs.values())} mode-2 frames; offsets seen "
                          f"{dict(offs.most_common(4))})")
        self.map = Map(w)
        drop = self.spec.get("drop_pages", {})
        self.maps = (Map(w, drop.get(0, ())), Map(w, drop.get(1, ())))
        self.rend = (Renderer(self.vram, self.chr[0]), Renderer(self.vram, self.chr[1]))

    # world <-> image: a layer image's pixel (x, y) is world (x, y + layer y0); widened column X shows x 2X // 3
    def layer_pixel(self, L, wx, wy, words, pal, cache):
        """(r, g, b, a, prio) or None at world (wx, wy) of layer L, words: {(tx, ty): word} overrides"""
        if not in_box(self.view[L], wx, wy) or (L == 0 and wy < self.band):
            return None
        tx, ty = wx >> 3, wy >> 3
        word = words.get((L, tx, ty))
        if word is None:
            word = self.maps[L].word(wx, wy)
            if word is None:
                return None
        k = (L, word, id(pal))
        t = cache.get(k)
        if t is None:
            t = cache[k] = self.rend[L].tile(word, pal)
        return t[wy & 7][wx & 7]

    def street_pixel(self, wx, wy, words, pal, cache):
        """the street after the merge (back high-priority pixels in front of street low ones)"""
        p = self.layer_pixel(0, wx, wy, words, pal, cache)
        if self.merge and not (p and p[4] == 255):
            dx, dy = self.merge
            bx, by = wx + dx, wy - self.y0 + dy + self.y1
            q = self.layer_pixel(1, bx, by, words, pal, cache)
            if q and q[4] == 255:
                return q
            below = self.spec.get("back_below")
            if not p and q and below is not None and by >= below:
                return q[:4] + (128,)                    # the back layer's lower part, behind the street
        return p

    def back_pixel(self, wx, wy, words, pal, cache):
        p = self.layer_pixel(1, wx, wy, words, pal, cache)
        if p and self.merge and p[4] == 255:
            return None                                   # merged into the street
        if p and self.spec.get("back_below") is not None and wy >= self.spec["back_below"]:
            return None                                   # its lower part: in the street
        if p and self.spec.get("order") in ORDER_LAYERS and p[4] != 255:
            return None                                   # the car's layer: high-priority pixels only
        return p

    def cell_image(self, layer, col, row, words, pal, cache):
        """the widened cell (col, row) of scroll2 (layer 2) or scroll3 (3): RGBA and priority images"""
        dim = SC2_DIM if layer == 2 else SC3_DIM
        img = Image.new("RGBA", (dim, dim), (0, 0, 0, 0))
        pri = Image.new("L", (dim, dim), 0)
        px, pp = img.load(), pri.load()
        y0 = self.y0 if layer == 2 else self.y1
        get = self.street_pixel if layer == 2 else self.back_pixel
        for Y in range(dim):
            wy = row * dim + Y + y0
            for X in range(dim):
                wx = (2 * (col * dim + X)) // 3
                p = get(wx, wy, words, pal, cache)
                if p:
                    px[X, Y] = p[:4]
                    pp[X, Y] = p[4]
        return img, pri

    def water_image(self, col, row, sways, first, pal, cache):
        """the widened back-layer cell (col, row) with BG2's line wy at x + sways[wy & 7] from line `first` on"""
        img = Image.new("RGBA", (SC3_DIM, SC3_DIM), (0, 0, 0, 0))
        px = img.load()
        for Y in range(SC3_DIM):
            wy = row * SC3_DIM + Y + self.y1
            s = sways[wy & 7] if wy >= first else 0
            for X in range(SC3_DIM):
                p = self.back_pixel((2 * (col * SC3_DIM + X)) // 3 + s, wy, {}, pal, cache)
                if p:
                    px[X, Y] = p[:4]
        return img

    def layer_images(self, pal):
        """the widened street (RGBA, priority) and back layer of one colour state, as rendered whole"""
        w = self.w
        out = []
        for L in (0, 1):
            img, pri, _ = ram.render(w, self.vram, pal, self.maps[L].pages, self.rows[L], self.chr[L])
            img = bsa.quant(img)
            y0 = self.rows[L][0] * 256
            box = self.view[L]
            mask = Image.new("L", img.size, 0)
            mask.paste(255, (max(0, box[0]), max(0, box[1] - y0), min(img.width, box[2]), min(img.height, box[3] - y0)))
            if L == 0 and self.band > y0:
                mask.paste(0, (0, 0, img.width, self.band - y0))
            if L == 1 and self.loop:
                img, pri, mask = (im.crop((0, 0, self.loop, im.height)) for im in (img, pri, mask))
            img = Image.composite(img, Image.new("RGBA", img.size, (0, 0, 0, 0)), mask)
            pri = Image.composite(pri, Image.new("L", img.size, 0), mask)
            out += [img, pri]
        street, sp, back, bp = out
        if self.merge:
            dx, dy = self.merge
            bsa.merge_front(street, sp, back, bp, dx, dy)
            below = self.spec.get("back_below")
            if below is not None:                         # the back layer's lower part behind the street
                a, pa, b, pb = street.load(), sp.load(), back.load(), bp.load()
                for y in range(max(0, below - self.y1), back.height):
                    for x in range(back.width):
                        if not b[x, y][3]:
                            continue
                        X, Y = x - dx, y - dy
                        if 0 <= X < street.width and 0 <= Y < street.height and not a[X, Y][3]:
                            a[X, Y] = b[x, y]
                            pa[X, Y] = 128
                        b[x, y] = (0, 0, 0, 0)
                        pb[x, y] = 0
        return bsa.widen(street), bsa.widen(sp), bsa.widen(back), bsa.widen(bp)


def copy_tiles(area, c):
    """a copy's destination tiles {(L, tx, ty): source word} and its rectangle in world pixels"""
    sx, sy, dx, dy, wd, rw, L, keep = c
    base = area.y1 if L else area.y0
    if dy < base:                     # a destination above the layer's page rows: its tilemap's pixels
        dy += base
    if sy < base and area.map.addr(sx, sy) is None:   # a source page above the layer's rows is read as it
        sy += base                                     # stands ($80:A340 takes the page table's row; area 8's
                                                       # broken door at (176, 0), the boss's door blinking)
    out = {}
    for ty in range(rw):
        for tx in range(wd):
            s = area.map.word(sx + tx * 8, sy + ty * 8)
            if s is not None and area.maps[L].addr(dx + tx * 8, dy + ty * 8) is not None:
                out[(L, (dx >> 3) + tx, (dy >> 3) + ty)] = s
    return out, (dx, dy, dx + wd * 8, dy + rw * 8)


def cells_touched(area, L, rect):
    """(layer, col, row) cells whose widened footprint meets a world rectangle of FF2 layer L"""
    x0, y0, x1, y1 = rect
    out = []
    if L == 0:
        targets = [(2, 0, 0)]
    elif area.merge:                  # a back pixel (x, y) merged lies over street (x - dx, y - y1 - dy + y0)
        targets = [(2, -area.merge[0], area.y0 - area.y1 - area.merge[1]), (3, 0, 0)]
    else:
        targets = [(3, 0, 0)]
    for layer, ox, oy in targets:
        dim = SC2_DIM if layer == 2 else SC3_DIM
        ly0 = area.y0 if layer == 2 else area.y1
        X0, X1 = ((x0 + ox) * 3) // 2, ((x1 + ox) * 3 + 1) // 2
        Y0, Y1 = y0 + oy - ly0, y1 + oy - ly0
        for col in range(max(0, X0 // dim), (X1 + dim - 1) // dim):
            for row in range(max(0, Y0 // dim), (Y1 + dim - 1) // dim):
                out.append((layer, col, row))
    return out


def cell_footprint(area, layer, col, row, tiles):
    """the copied tiles (L, tx, ty) a cell shows a pixel of"""
    dim = SC2_DIM if layer == 2 else SC3_DIM
    y0 = area.y0 if layer == 2 else area.y1
    xs = {(2 * (col * dim + X)) // 3 for X in range(dim)}
    ys = range(row * dim + y0, row * dim + y0 + dim)
    want = set()
    for wy in ys:
        for wx in xs:
            if layer == 2:
                want.add((0, wx >> 3, wy >> 3))
                if area.merge:
                    dx, dy = area.merge
                    want.add((1, (wx + dx) >> 3, (wy - area.y0 + dy + area.y1) >> 3))
            else:
                want.add((1, wx >> 3, wy >> 3))
    return sorted(want & tiles)


def build_copies(area, copies, report):
    """The copies' cell state machines (module doc). Returns (copies kept, cells): copies as
    (params, [cell indexes]); cells as dict(layer, col, row, foot, copies, states, next, key_words)."""
    tiles_of, rect_of = [], []
    for c in copies:
        t, r = copy_tiles(area, c)
        tiles_of.append(t)
        rect_of.append(r)
    all_tiles = set()
    for t in tiles_of:
        all_tiles |= set(t)
    touched = defaultdict(list)                     # cell -> copy indexes
    for j, c in enumerate(copies):
        for cell in cells_touched(area, c[6], rect_of[j]):
            if j not in touched[cell]:
                touched[cell].append(j)
    kept = [j for j, c in enumerate(copies) if c[7]]
    cells, pal0 = [], area.states[0][1]
    cache = {}
    dropped_cells = 0
    for cell in sorted(touched):
        layer, col, row = cell
        foot = cell_footprint(area, layer, col, row, all_tiles)
        js = [j for j in touched[cell] if any(t in tiles_of[j] for t in foot)]
        if not foot or not js:
            continue
        kseq = [j for j in kept if j in js]
        free = [j for j in js if j not in kseq]
        start = (tuple(-1 for _ in foot), 0)
        index, order = {start: 0}, [start]
        nxt = {}
        q = deque([start])
        while q:
            st = q.popleft()
            own, kp = st
            for j in js:
                if j in kseq and (kp >= len(kseq) or kseq[kp] != j):
                    continue
                o2 = tuple(j if t in tiles_of[j] else o for t, o in zip(foot, own))
                st2 = (o2, kp + 1 if j in kseq else kp)
                if st2 not in index:
                    index[st2] = len(order)
                    order.append(st2)
                    q.append(st2)
                nxt[(index[st], j)] = index[st2]
            if len(order) > 250:
                raise SystemExit(f"area {area.a}: cell {cell} has over 250 states ({len(js)} copies)")
        # each state's words and look; states with one look share it
        looks = []
        for own, kp in order:
            words = {t: tiles_of[o][t] for t, o in zip(foot, own) if o >= 0}
            looks.append(words)
        imgs = []                                   # a state's look: its colours and priorities (area 7's
        for wd in looks:                            # barn block after the lift differs from the map in priority only)
            im, pr = area.cell_image(layer, col, row, wd, pal0, cache)
            imgs.append(im.tobytes() + pr.tobytes())
        if len(set(imgs)) == 1:
            dropped_cells += 1
            continue
        cells.append(dict(layer=layer, col=col, row=row, foot=foot, copies=js, states=order, looks=looks,
                          next=[[nxt.get((s, j), s) for j in js] for s in range(len(order))]))
    used = sorted({j for c in cells for j in c["copies"]})
    report.append(f"area {area.a}: {len(copies)} block copies ({sum(1 for c in copies if c[7])} kept, "
                  f"{sum(1 for c in copies if c[6])} on the back layer), {len(cells)} cells change "
                  f"({dropped_cells} touched cells never change), {sum(len(c['states']) for c in cells)} cell "
                  f"states; copies that change nothing: {len(copies) - len(used)}")
    return cells


# ---------------------------------------------------------------- conversion of an area

def water_patterns():
    """the 16 distinct 8-line sway patterns of $84:F265, pattern (p >> 2) * 2 + (p & 3 != 0) for phase p"""
    t = [WATER_TABLE[i] for i in range(32)]
    out = []
    for p in range(32):
        pt = tuple(t[(p + 4 * k) & 31] for k in range(8))
        if pt not in out:
            out.append(pt)
        assert out.index(pt) == (p >> 2) * 2 + (1 if p & 3 else 0)
    return out


def convert_area(area, gfx, sc2, sc3, report, preview=None):
    a = area.a
    cells = build_copies(area, area.copies, report)
    imgs = [area.layer_images(pal) for _, pal in area.states]
    street, sprio, back, bprio = imgs[0]
    order = area.spec.get("order")
    if order in ORDER_LAYERS:
        # the car's layer: low-priority pixels would cover the street wrongly once scroll3 is above it
        lo = sum(1 for v in bprio.getdata() if v == 128)
        hi = sum(1 for v in bprio.getdata() if v == 255)
        report.append(f"area {a}: scroll3 drawn above scroll2{' and the sprites' if order == 'back_over_sprites' else ''} "
                      f"(CPS-B layer control 0x{ORDER_LAYERS[order]:04x}); "
                      f"the back layer's pixels: {hi} high priority, {lo} low priority (dropped)")
        if lo:
            m = bprio.point(lambda v: 255 if v == 255 else 0)
            for k in range(len(imgs)):
                s, sp, b, bp = imgs[k]
                imgs[k] = (s, sp, Image.composite(b, Image.new("RGBA", b.size, (0, 0, 0, 0)), m), bp)
            street, sprio, back, bprio = imgs[0]
    n2, r2 = -(-street.width // SC2_DIM), -(-street.height // SC2_DIM)
    n3, r3 = -(-back.width // SC3_DIM), -(-back.height // SC3_DIM)
    cache = {}
    # sanity: every cell's first state drawn by the cell renderer equals the whole render
    for c in cells:
        dim = SC2_DIM if c["layer"] == 2 else SC3_DIM
        src = street if c["layer"] == 2 else back
        box = (c["col"] * dim, c["row"] * dim, c["col"] * dim + dim, c["row"] * dim + dim)
        mine = area.cell_image(c["layer"], c["col"], c["row"], {}, area.states[0][1], cache)[0]
        theirs = src.crop(box)
        if mine.tobytes() != theirs.tobytes():
            raise SystemExit(f"area {a}: cell {c['layer']}/{c['col']}/{c['row']}: the cell renderer differs from the layer")

    def state_at(x):
        return max([i for i, (c0, _) in enumerate(area.states) if c0 <= x] or [0])

    def window_states(wi):
        """the colour states a window shows: those holding for WIN_OVERLAP camera pixels or more while it is on
        screen (camera 256 (wi - 1) .. 256 (wi + 1)); a state on screen for less, at the window's edge, is left
        to the neighbouring state's colours (fewer colour tuples, a better palette fit)"""
        if a in PCYCLE:
            return list(range(len(area.states)))
        lo, hi = 256 * (wi - 1), 256 * (wi + 1)
        xs = [cx for cx, _ in area.states] + [1 << 20]
        vis = [i for i in range(len(area.states)) if min(hi, xs[i + 1]) - max(lo, xs[i]) >= WIN_OVERLAP]
        return vis or [state_at(256 * wi + 1)]
    # street windows with their cells' states appended (columns of r2 cells); a window that shows several
    # colour states is converted with each pixel's colour as the tuple of its colours in them (a palette
    # page per state, StageArea.win_pal: windows x states x 256)
    cols2, win_pals, win_pages = {}, [], []
    cell_codes = {}                                       # (cell index, state) -> (code, attr)
    for wi in range(-(-n2 // WIN)):
        w0, w1 = wi * WIN, min(n2, (wi + 1) * WIN)
        vis = window_states(wi)
        si = vis[0]
        simg, spri = imgs[si][0], imgs[si][1]
        extra = [(k, s) for k, c in enumerate(cells) if c["layer"] == 2 and w0 <= c["col"] < w1
                 for s in range(1, len(c["states"]))]
        ncol = -(-len(extra) // r2)
        win = Image.new("RGBA", ((w1 - w0 + ncol) * SC2_DIM, simg.height), (0, 0, 0, 0))
        wpr = Image.new("L", win.size, 0)
        win.paste(simg.crop((w0 * SC2_DIM, 0, w1 * SC2_DIM, simg.height)), (0, 0))
        wpr.paste(spri.crop((w0 * SC2_DIM, 0, w1 * SC2_DIM, simg.height)), (0, 0))
        where = {}
        for k, s in extra:
            cell_codes[(k, s)] = (m0.BLANK_SC2, 0)       # a state with nothing drawn in the cell
        for i, (k, s) in enumerate(extra):
            c = cells[k]
            im, pr = area.cell_image(2, c["col"], c["row"], c["looks"][s], area.states[si][1], cache)
            x, y = (w1 - w0 + i // r2) * SC2_DIM, (i % r2) * SC2_DIM
            win.paste(im, (x, y))
            wpr.paste(pr, (x, y))
            where[(w1 - w0 + i // r2, i % r2)] = (k, s)
        variants = []
        for st in vis[1:]:                                # the window in the other states it shows
            v = Image.new("RGBA", win.size, (0, 0, 0, 0))
            v.paste(imgs[st][0].crop((w0 * SC2_DIM, 0, w1 * SC2_DIM, simg.height)), (0, 0))
            for i, (k, s_) in enumerate(extra):
                c = cells[k]
                v.paste(area.cell_image(2, c["col"], c["row"], c["looks"][s_], area.states[st][1], cache)[0],
                        ((w1 - w0 + i // r2) * SC2_DIM, (i % r2) * SC2_DIM))
            variants.append(v)
        def trial(smax):                                  # pixels changed with smax split palettes (scratch state)
            rep = []
            m0.build_layer(win, SC2_DIM, 16, sc2["first"], sc2["last"], bytearray(gfx), m0.encode_16, m0.scan_sc2,
                           m0.BLANK_SC2, rep, "trial", prio=wpr, shared={"next": sc2["next"], "known": dict(sc2.get("known", {}))},
                           variants=variants or None, variant_pages=[], split_max=smax)
            return int(re.search(r"(\d+)/\d+ pixels changed", rep[-1]).group(1)), any("merged" in r for r in rep)
        smax = None                                       # a window whose split blocks need more than half its
        px, merged = trial(None)                          # palettes: the share that changes fewest pixels
        if merged:
            for k in (10, 12, 14):
                pk, _ = trial(k)
                if pk < px:
                    px, smax = pk, k
        wc, vpages = {}, []
        _, pg = m0.build_layer(win, SC2_DIM, 16, sc2["first"], sc2["last"], gfx, m0.encode_16, m0.scan_sc2,
                               m0.BLANK_SC2, report, f"area {a} scroll2 street window {wi} (states {vis})"
                               + (f", {smax} split palettes" if smax else ""),
                               prio=wpr, stage_cols=wc, shared=sc2, variants=variants or None, variant_pages=vpages,
                               split_max=smax)
        win_pals.append(pg[:256])
        by_state = dict(zip(vis, [pg] + vpages))
        win_pages.append([by_state[max([v_ for v_ in vis if v_ <= st] or [vis[0]])][:256]
                          for st in range(len(area.states))])
        half = 16 * (wi & 1)
        for col, rws in wc.items():
            for row, (code, attr) in rws.items():
                if col < w1 - w0:
                    cols2.setdefault(w0 + col, {})[row] = (code, attr + half)
                elif (col, row) in where:
                    cell_codes[where[(col, row)]] = (code, attr + half)
        for k, c in enumerate(cells):                  # each cell's first state: the street's own
            if c["layer"] == 2 and w0 <= c["col"] < w1:
                cell_codes[(k, 0)] = cols2.get(c["col"], {}).get(c["row"], (m0.BLANK_SC2, 0))
    # the back layer: one tile set over the colour states, its cells' states appended
    extra = [(k, s) for k, c in enumerate(cells) if c["layer"] == 3 for s in range(1, len(c["states"]))]
    ncol = -(-len(extra) // r3) if extra else 0
    def with_cells(st):
        b = imgs[st][2]
        if not ncol:
            return b, imgs[st][3]
        out = Image.new("RGBA", ((n3 + ncol) * SC3_DIM, b.height), (0, 0, 0, 0))
        op = Image.new("L", out.size, 0)
        out.paste(b, (0, 0))
        op.paste(imgs[st][3], (0, 0))
        for i, (k, s) in enumerate(extra):
            c = cells[k]
            im, pr = area.cell_image(3, c["col"], c["row"], c["looks"][s], area.states[st][1], cache)
            out.paste(im, ((n3 + i // r3) * SC3_DIM, (i % r3) * SC3_DIM))
            op.paste(pr, ((n3 + i // r3) * SC3_DIM, (i % r3) * SC3_DIM))
        return out, op
    water, wpats = [], water_patterns()
    if a in WATER:                                        # the cells whose shown lines the sways change
        first, end = WATER[a]
        pal0 = area.states[0][1]
        for col in range(n3):
            for row in range(r3):
                y0 = row * SC3_DIM + area.y1
                if y0 + SC3_DIM <= first or y0 >= end:
                    continue
                base = area.water_image(col, row, (0,) * 8, first, pal0, cache).tobytes()
                lines = range(max(0, first - y0) * SC3_DIM * 4, min(SC3_DIM, end - y0) * SC3_DIM * 4)
                for pt in wpats:
                    v = area.water_image(col, row, pt, first, pal0, cache).tobytes()
                    if v[lines.start:lines.stop] != base[lines.start:lines.stop]:
                        water.append((col, row))
                        break
    wcol0 = n3 + ncol                                     # the water's blocks: cell k, pattern q at block k * 16 + q
    def with_water(st, im):
        if not water:
            return im
        n = len(water) * len(wpats)
        out = Image.new("RGBA", ((wcol0 + -(-n // r3)) * SC3_DIM, im.height), (0, 0, 0, 0))
        out.paste(im, (0, 0))
        for k, (col, row) in enumerate(water):
            for q, pt in enumerate(wpats):
                j = k * len(wpats) + q
                out.paste(area.water_image(col, row, pt, WATER[a][0], area.states[st][1], cache),
                          ((wcol0 + j // r3) * SC3_DIM, (j % r3) * SC3_DIM))
        return out
    back0, bprio0 = with_cells(0)
    if water:
        back0 = with_water(0, back0)
        if bprio0 is not None:
            bp = Image.new("L", back0.size, 0)
            bp.paste(bprio0, (0, 0))
            bprio0 = bp
    variants = [with_water(st, with_cells(st)[0]) for st in range(1, len(area.states))]
    if all(v.tobytes() == back0.tobytes() for v in variants):
        variants = []                                     # the states change no colour of the back layer
    cols3, pages3 = {}, []
    prio3 = None if order in ORDER_LAYERS else bprio0
    if water:
        WATER_ALT["x0"] = wcol0
        WATER_ALT["fit_own"] = True                       # the palettes fitted to the area's own blocks
    _, page3 = m0.build_layer(back0, SC3_DIM, 32, sc3["first"], sc3["last"], gfx, m0.encode_32, m0.scan_sc3,
                              m0.BLANK_SC3, report, f"area {a} scroll3 back", prio=prio3, stage_cols=cols3,
                              shared=sc3, variants=variants or None, variant_pages=pages3,
                              alt=WATER_ALT if water else None)
    water_codes = {}                                      # (col, row) -> 16 (code, attribute)
    for k, cr in enumerate(water):
        water_codes[cr] = [cols3.get(wcol0 + j // r3, {}).get(j % r3, (m0.BLANK_SC3, 0))
                           for j in range(k * len(wpats), (k + 1) * len(wpats))]
    for cr in water:                                      # as cells: state 0 the map's own, 1 + q pattern q
        k = len(cells)
        cells.append(dict(layer=3, col=cr[0], row=cr[1], copies=[], next=[], states=[None] * (1 + len(wpats)),
                          water=True))
        cell_codes[(k, 0)] = cols3.get(cr[0], {}).get(cr[1], (m0.BLANK_SC3, 0))
        for q in range(len(wpats)):
            cell_codes[(k, 1 + q)] = water_codes[cr][q]
    if water:
        report.append(f"area {a}: water: {len(water)} cells in {len(wpats)} sway patterns, scroll3 codes to "
                      f"0x{WATER_ALT['next'] - 1:04x} (second range)")
    for i, (k, s) in enumerate(extra):
        cell_codes[(k, s)] = cols3.get(n3 + i // r3, {}).get(i % r3, (m0.BLANK_SC3, 0))
    for k, c in enumerate(cells):
        if c["layer"] == 3:
            cell_codes[(k, 0)] = cols3.get(c["col"], {}).get(c["row"], (m0.BLANK_SC3, 0))
    for k in list(cols3):                                   # the appended columns are not the area's
        if k >= n3:
            del cols3[k]
    if preview:
        os.makedirs(preview, exist_ok=True)
        street.save(os.path.join(preview, f"area{a}_street.png"))
        back.save(os.path.join(preview, f"area{a}_back.png"))
    return dict(cols2=cols2, cols3=cols3, n2=n2, r2=r2, n3=n3, r3=r3, win_pals=win_pals, win_pages=win_pages, page3=page3,
                pages3=pages3, cells=cells, cell_codes=cell_codes,
                layers=ORDER_LAYERS.get(order, LAYERS_GAME))


# ---------------------------------------------------------------- sprites and palettes

def parse_assets(path):
    c = open(path).read()
    keys = [int(v, 16) for v in re.findall(r"0x([0-9a-f]+)UL", re.search(r"gfx_keys\[GFX_KEYS\] = \{(.*?)\};", c, re.S).group(1))]
    fkeys = [int(v, 16) for v in re.findall(r"\{0x([0-9a-f]{8})UL, \d+, f\d+\}", c)]
    pal_map = [int(v) for v in re.search(r"pal_map\[256\] = \{(.*?)\};", c, re.S).group(1).replace("\n", "").split(",") if v.strip()]
    return keys, fkeys, pal_map


# (graphics set, reaction table) of the boss types $0A-$0F, as their inits set +2C and the reaction table: the
# shared reactions ($80:F783; held $82:B734, knees $82:B88F-$82:BA24, thrown $82:AF04, swung over $82:B145,
# tossed $82:B2F0, pile-driven $82:BD96) start the animation at the table's word + 0, 2, ... $1C (react.c
# reaction_anim)
REACTIONS = ((0xA1B000, 0x83F2F2),        # $0A: $81:B4AE
             (0xA2EE00, 0x83EFE2),        # $0B: $81:9CB5, $81:9CE2 ($83:EFDA's variant 0)
             (0xA3FC00, 0x83F34C),        # $0C: $81:BD69
             (0xA59800, 0x82F909),        # $0D: $81:C528
             (0xA68600, 0x83F435),        # $0E: $81:CB30
             (0xA6E400, 0x83F4D5))        # $0F: $81:D5FF
REACTION_SLOTS = range(0, 0x1E, 2)


def reaction_frames(rom):
    """{(graphics address, frame entry)} every REACTIONS animation shows: its records ($82:E0B8, bank $83: frame
    entry, duration, flags; duration 0 jumps to the word) followed until one repeats"""
    out = set()
    for addr, table in REACTIONS:
        for y in REACTION_SLOTS:
            p, seen = rom.r16((table & 0xFF0000) | ((table + y) & 0xFFFF)), set()
            while p not in seen:
                seen.add(p)
                q = 0x830000 | p
                if rom.r8(q + 2) == 0:
                    p = rom.r16(q)
                    continue
                out.add((addr, 0x830000 | rom.r16(q)))
                p = (p + 4) & 0xFFFF
    return out


def build_sprites(rom, gfx, scans, assets, report, misses=()):
    import build_sandbox_assets as bsx
    keys1, fkeys1, pal_map1 = parse_assets(os.path.join(assets, "assets.c"))
    have = {(keys1[k >> 24], 0x800000 | (k & 0xFFFFFF)) for k in fkeys1}
    seen = Counter()
    extra_ids = defaultdict(set)
    for p in misses:                     # bot_host MISSCHECK=1: "MISSING frame key <index << 24 | entry>"
        t = open(p).read()
        for m in re.finditer(r"MISSING palette id ([0-9a-f]{2}) in area (\d+)", t):
            extra_ids[int(m.group(2))].add(int(m.group(1), 16))
        for m in re.finditer(r"MISSING frame key ([0-9a-f]{8})", t):
            k = int(m.group(1), 16)
            if (k >> 24) < len(keys1):
                seen[(keys1[k >> 24], 0x800000 | (k & 0xFFFFFF))] += 1
    pals = Counter()
    for s in scans:
        for (addr, entry, kind), n in s["frames"].items():
            seen[(addr, entry)] += n
        pals.update(s["pals"])
    allk = Counter({k: 1 for k in have})
    allk.update(seen)
    bsx.fill_tables(rom, allk)
    react = {k for k in reaction_frames(rom) if k not in allk}
    for k in react:
        allk[k] = 0
    new = sorted(k for k in allk if k not in have)
    addrs2 = sorted({a for a, _ in new if a not in keys1})
    index = {a: i for i, a in enumerate(keys1)}
    index.update({a: len(keys1) + i for i, a in enumerate(addrs2)})
    first, last = ext("spr")
    code = first
    tiles = {}
    frames = []
    from ff2_sprites import Rom
    for addr, entry in sorted(new, key=lambda k: (k in react, k)):   # the reaction frames' tiles last
        if (addr & 0xFFFF) < 0x8000:
            continue
        try:
            src, _, _ = bsx.frame_pixels(rom, Rom.off(addr), entry)
        except IndexError:
            continue
        pieces = []
        if src:
            img = bsx.frame_image(src, None)
            b0, _ = bsx.cut_cells(img, img[0], img[1])
            best = None
            for py in range(16):
                for px in range(16):
                    b, _ = bsx.cut_cells(img, px, py)
                    if len(b) > len(b0):
                        continue
                    k = (len({t for _, _, t in b} - tiles.keys()), len(b), (py - img[1]) % 16, (px - img[0]) % 16)
                    if best is None or k < best[0]:
                        best = (k, b)
            for tx, ty, t in best[1]:
                if t not in tiles:
                    if code > last:
                        raise SystemExit("sprite extension range full")
                    BOARD.put(gfx, "spr", code, bsx.encode_16([list(t[r * 16:r * 16 + 16]) for r in range(16)]))
                    tiles[t] = code
                    code += 1
                pieces.append((tx, ty, tiles[t]))
        frames.append(((index[addr] << 24) | (entry & 0xFFFFFF), pieces))
    frames.sort()
    report.append(f"sprites: {len(new)} frames not in stage 1's table ({sum(1 for k in new if k in seen)} recorded, "
                  f"{len(react)} the bosses' reaction frames no recording shows, "
                  f"the rest between recorded entries), graphics addresses new to the table: "
                  f"{', '.join(f'${a:06X}' for a in addrs2) or 'none'}; {code - first} tiles (codes "
                  f"0x{first:04x}-0x{code - 1:04x})")
    # palettes by area
    by_area = defaultdict(set)
    for (kind, L, typ, ar), n in pals.items():
        if kind in (0, 1):
            by_area[ar].add(L)
    keep = set(KEPT_IDS)
    maps, pal_objs = {}, {}
    slot_ids = {s: L for L, s in enumerate(pal_map1) if s != 0xFF}
    for ar in sorted(by_area):
        drawn = by_area[ar]
        # the ids the area needs a palette for: those drawn (a character's own id only by Maki's hair, the
        # players draw in their own palettes), the flashes, ids a bot_host MISSCHECK run listed
        ids = (drawn - set(LAST_IDS)) | set(FLASH_IDS) | extra_ids.get(ar, set())
        want = sorted(L for L in ids if L < bsx.PAL_IDS and pal_map1[L] == 0xFF)
        free = sorted((s for s in slot_ids if slot_ids[s] not in ids and slot_ids[s] not in keep),
                      key=lambda s: (slot_ids[s] in LAST_IDS, s))
        if len(want) > len(free):                       # the rest take a palette as they are drawn (later.c)
            report.append(f"area {ar}: {len(want) - len(free)} ids left to the sandbox's palette cache: "
                          + ", ".join(f"${L:02X}" for L in want[len(free):]))
            want = want[:len(free)]
        pm = list(pal_map1)
        slot_id = dict(slot_ids)
        for L, s in zip(want, free):
            pm[slot_id[s]] = 0xFF
            pm[L] = s
            slot_id[s] = L
        obj = []
        for s in range(bsx.SPR_PALS):
            L = slot_id.get(s)
            obj += ([bsx.cps_colour(c) for c in bsx.rom_palette(rom, L)] + [0]) if L is not None else [0] * 16
        maps[ar], pal_objs[ar] = pm, obj
        odd = sorted(L for L in ids if L >= bsx.PAL_IDS)
        report.append(f"area {ar}: {len(drawn)} sprite palette ids drawn ({', '.join(f'${L:02X}' for L in sorted(drawn))}), "
                      f"{len(ids)} given a palette; "
                      f"new to stage 1's map: {', '.join(f'${L:02X}' for L in want) or 'none'} in slots "
                      f"{free[:len(want)]} (ids given up: {', '.join(f'${slot_ids[s]:02X}' for s in free[:len(want)]) or 'none'})"
                      + (f"; ids not from the table: {odd}" if odd else ""))
    return dict(addrs2=addrs2, frames=frames, maps=maps, pal_objs=pal_objs, code_end=code, nkeys1=len(keys1))


# ---------------------------------------------------------------- C output

OCC_PAL = 26                      # the occluders' sprite palette (main.c: pal_map 0-25, players 27-29, HUD 30-31)


def build_occluders(a, r, gfx, code, report):
    """The street's front pixels as sprite tiles (main.c's priority-2 objects under a level at 3, area
    5's enemies behind the shutter): for every (code, palette, group) a street cell with front pixels
    shows (the area's columns and the copy cells' states), its front pens (group 1: every pen; group
    2: pens 8-14, the split palette's front half) in the colours the cell shows, the others
    transparent. Their colours, a tuple over the colour states each, share one sprite palette
    (OCC_PAL, one page a state): an area whose front pixels hold more than 15 tuples gets none.
    Returns (keys sorted, sprite codes, palette pages, next code) or None."""
    looks = [(col, code_, attr) for col, rws in r["cols2"].items() for code_, attr in rws.values()]
    looks += [(r["cells"][k]["col"], code_, attr) for (k, s), (code_, attr) in r["cell_codes"].items()
              if r["cells"][k]["layer"] == 2]
    nst = len(r["win_pages"][0]) if r["win_pages"] else 1
    tuples, imgs = {}, {}
    for col, code_, attr in looks:
        g = (attr >> 7) & 3
        if not g:
            continue
        key = (code_ << 16) | (attr & 0x19F)
        wi = col // WIN
        P = (attr & 31) - 16 * (wi & 1)
        o = BOARD.gfx_offset("sc2", code_)
        img = []
        for y in range(16):
            for half in range(2):
                b = gfx[o + y * 8 + half * 4:o + y * 8 + half * 4 + 4]
                for x in range(8):
                    pen = sum(((b[pl] >> (7 - x)) & 1) << pl for pl in range(4))
                    if pen == 15 or (g == 2 and pen < 8):
                        img.append(None)
                    else:
                        img.append(tuple(r["win_pages"][wi][st][P * 16 + pen] for st in range(nst)))
        for t in img:
            if t is not None and t not in tuples:
                tuples[t] = len(tuples)
        if key in imgs and imgs[key] != img:
            report.append(f"area {a}: occluders: street code 0x{code_:04x} attribute 0x{attr:03x} shows two looks: none made")
            return None
        imgs[key] = img
    if not imgs:
        return None
    if len(tuples) > 15:
        report.append(f"area {a}: occluders: the front pixels hold {len(tuples)} colour tuples (> 15): none made")
        return None
    tiles, keys, codes = {}, sorted(imgs), []
    for k in keys:
        t = tuple(15 if v is None else tuples[v] for v in imgs[k])
        if t not in tiles:
            if code > ext("spr")[1]:
                raise SystemExit(f"area {a}: occluders: the sprite extension range is full")
            BOARD.put(gfx, "spr", code, m0.encode_16([list(t[y * 16:y * 16 + 16]) for y in range(16)]))
            tiles[t] = code
            code += 1
        codes.append(tiles[t])
    pages = [[0x0000] * 16 for _ in range(nst)]
    for t, i in tuples.items():
        for st in range(nst):
            pages[st][i] = t[st]
    report.append(f"area {a}: occluders: {len(keys)} front (code, palette, group) looks, {len(tiles)} sprite tiles, "
                  f"{len(tuples)} colours in sprite palette {OCC_PAL} over {nst} colour state(s)")
    return keys, codes, pages, code


def build_band(area, gfx, code, copies, report):
    """FF2's BG1 lines 0..band-1 shown at $DC6F (area 10's posts): the tilemap's rows above the band's
    bottom across its whole width, from the map dump's VRAM (FF2 streams no BG1 row there during the
    ride), widened, as 16 x 16 sprite tiles in sprite palette OCC_PAL (later.c later_band). Each run of
    columns with pixels is a group, gone after the block copy that overwrites it (FF2's posts taken
    away as the train brakes). Returns (pieces [(X, Y, code, group)], palette, period, erase copies,
    next code)."""
    m, ch, dw = area.band_regs[0], area.band_regs[1], bool(area.band_regs[2])   # the moment's recorded registers
    width = 512 if dw else 256
    pal = palette(area.cgram)
    rend = Renderer(area.vram, ch)
    src = [[None] * width for _ in range(area.band)]
    prio = set()
    for ty in range(-(-area.band // 8)):
        for tx in range(width // 8):
            a = ((m + (tx // 32) * 0x400 + ty * 32 + (tx % 32)) * 2) & 0xFFFF
            word = area.vram[a] | (area.vram[a + 1] << 8)
            t = rend.tile(word, pal)
            for y in range(8):
                if ty * 8 + y < area.band:
                    for x in range(8):
                        px = t[y][x]
                        if px:
                            src[ty * 8 + y][tx * 8 + x] = px[:3]
                            prio.add(px[4])
    W = width * 3 // 2
    cols = [any(src[y][(2 * X) // 3] for y in range(area.band)) for X in range(W)]
    groups, g = [], None
    for X in range(W):
        if cols[X] and g is None:
            g = [X, X]
            groups.append(g)
        elif cols[X]:
            g[1] = X
        else:
            g = None
    colours = sorted({p for row in src for p in row if p})
    if len(colours) > 15:
        raise SystemExit(f"area {area.a}: the band holds {len(colours)} colours (> 15)")
    pen = {c: i for i, c in enumerate(colours)}
    erase = []
    for gx0, gx1 in groups:                      # the copy that overwrites the group (FF2 x, layer 0, kept or not)
        x0, x1 = (2 * gx0) // 3, (2 * gx1) // 3
        hit = [j for j, c in enumerate(copies) if c[6] == 0 and c[3] == 0 and c[2] % width <= x0 and
               x1 < c[2] % width + c[4] * 8 and c[5] * 8 >= area.band]
        erase.append(hit[0] if hit else 0xFF)
    tiles, pieces = {}, []
    for gi, (gx0, gx1) in enumerate(groups):
        for X0 in range(gx0 - gx0 % 16, gx1 + 1, 16):
            for Y0 in range(0, area.band, 16):
                t = []
                for y in range(16):
                    for x in range(16):
                        X, Y = X0 + x, Y0 + y
                        p = src[Y][(2 * X) // 3] if Y < area.band and X < W and gx0 <= X <= gx1 else None
                        t.append(pen[p] if p else 15)
                if all(v == 15 for v in t):
                    continue
                t = tuple(t)
                if t not in tiles:
                    if code > ext("spr")[1]:
                        raise SystemExit(f"area {area.a}: band: the sprite extension range is full")
                    BOARD.put(gfx, "spr", code, m0.encode_16([list(t[y * 16:y * 16 + 16]) for y in range(16)]))
                    tiles[t] = code
                    code += 1
                pieces.append((X0, Y0, tiles[t], gi))
    words = [0xF000 | ((r >> 4) << 8) | ((g_ >> 4) << 4) | (b >> 4) for r, g_, b in colours] + [0] * (16 - len(colours))
    report.append(f"area {area.a}: band (BG1 lines 0-{area.band - 1} at $DC6F): {len(groups)} groups at widened x "
                  f"{[tuple(g) for g in groups]}, erased by copies {erase}, {len(pieces)} sprite pieces, {len(tiles)} tiles, "
                  f"{len(colours)} colours, priority {sorted(prio)}; period {W} pixels")
    return pieces, words, W, erase, code


def build_depart(area, gfx, sc2, report):
    """Area 9's departure (type $34): BG1's lines 0-151 shown at the object's x (FF2's $DC71 / $DC73) while
    it slides from the camera's x to $100, and each column it passes refreshed from the map 512 lines
    down (rows 2-19 of the 1 x 18-tile copies at (x, $210)): the band shows, at world x, that second train
    left of the camera's x where the slide began (frontier) and the street right of it. The band's columns
    left of the frontier are converted here (scroll2 rows 0..rows-1, 16 palettes for the half the
    departure does not show: later.c later_depart loads them into palettes 16-31); right of it the
    street's own columns. Returns (first column, columns, (code, attribute) words, palette page)."""
    d = area.spec["depart"]
    x0, x1 = 256 - MARGIN, d["frontier"]
    c0, c1 = (x0 * 3 // 2) // SC2_DIM, (x1 * 3 // 2) // SC2_DIM
    W, H = (c1 - c0) * SC2_DIM, d["rows"] * SC2_DIM
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    pri = Image.new("L", (W, H), 0)
    px, pp = img.load(), pri.load()
    pal, cache = area.states[-1][1], {}
    for Y in range(H):
        wy = Y + area.y0
        for X in range(W):
            wx = (2 * ((c0 * SC2_DIM) + X)) // 3
            if wy >= d["y0"]:
                word = area.map.word(wx, wy + d["src_dy"])
                if word is None:
                    continue
                k = (word, id(pal))
                t = cache.get(k)
                if t is None:
                    t = cache[k] = area.rend[0].tile(word, pal)
                p = t[(wy + d["src_dy"]) & 7][wx & 7]
            else:
                p = area.street_pixel(wx, wy, {}, pal, {})
            if p:
                px[X, Y] = p[:4]
                pp[X, Y] = p[4]
    # the wheels FF2 turns by kept 4 x 2-tile copies onto row $90 of the columns the band shows (type $34:
    # sources (0, $200 + n x 16)): in the second train's columns each cell they touch is a cell of layer 4
    # (the band's), its states the copy that wrote it last (0: none), drawn over the band's rows by later.c
    def band_pixel(wx, wy, words):
        if wy < d["y0"]:
            return area.street_pixel(wx, wy, {}, pal, {})
        word = words.get((wx >> 3, wy >> 3))
        if word is None:
            word = area.map.word(wx, wy + d["src_dy"])
        if word is None:
            return None
        k = (word, id(pal))
        t = cache.get(k)
        if t is None:
            t = cache[k] = area.rend[0].tile(word, pal)
        return t[wy & 7][wx & 7]
    wheel = defaultdict(list)                      # band cell (col, row) -> copy indexes
    tiles_of = {}
    for j, cp in enumerate(area.copies):
        sx, sy, dx, dy, wd, rw, L, keep = cp
        if L or dy >= d["rows"] * SC2_DIM or dx + wd * 8 > x1 or dx < x0 or sy < d["src_dy"]:
            continue
        tiles_of[j] = {(tx, ty): w for (_, tx, ty), w in copy_tiles(area, cp)[0].items()}
        for col in range((dx * 3 // 2) // SC2_DIM, ((dx + wd * 8) * 3 // 2 + SC2_DIM - 1) // SC2_DIM):
            for row in range((dy - area.y0) // SC2_DIM, (dy + rw * 8 - area.y0 + SC2_DIM - 1) // SC2_DIM):
                wheel[(col, row)].append(j)
    extra = []
    for (col, row), js in sorted(wheel.items()):
        for si, j in enumerate(js):
            im = Image.new("RGBA", (SC2_DIM, SC2_DIM), (0, 0, 0, 0))
            pr = Image.new("L", (SC2_DIM, SC2_DIM), 0)
            ip, iq = im.load(), pr.load()
            for Y in range(SC2_DIM):
                for X in range(SC2_DIM):
                    p = band_pixel((2 * (col * SC2_DIM + X)) // 3, row * SC2_DIM + Y + area.y0, tiles_of[j])
                    if p:
                        ip[X, Y] = p[:4]
                        iq[X, Y] = p[4]
            extra.append((col, row, si + 1, im, pr))
    R = d["rows"]
    ncol = -(-len(extra) // R)
    if ncol:
        big = Image.new("RGBA", (W + ncol * SC2_DIM, H), (0, 0, 0, 0))
        bpr = Image.new("L", big.size, 0)
        big.paste(img, (0, 0))
        bpr.paste(pri, (0, 0))
        for i, (_, _, _, im, pr) in enumerate(extra):
            big.paste(im, (W + (i // R) * SC2_DIM, (i % R) * SC2_DIM))
            bpr.paste(pr, (W + (i // R) * SC2_DIM, (i % R) * SC2_DIM))
        img, pri = big, bpr
    cols = {}
    _, pg = m0.build_layer(img, SC2_DIM, 16, sc2["first"], sc2["last"], gfx, m0.encode_16, m0.scan_sc2, m0.BLANK_SC2,
                           report, f"area {area.a} departure band", prio=pri, stage_cols=cols, shared=sc2)
    words = []
    for c in range(c1 - c0):
        for r in range(d["rows"]):
            code, attr = cols.get(c, {}).get(r, (m0.BLANK_SC2, 0))
            words += [code, attr + 16]
    cells, codes = [], {}
    for (col, row), js in sorted(wheel.items()):
        k = len(cells)
        look0 = cols.get(col - c0, {}).get(row, (m0.BLANK_SC2, 0))
        codes[(k, 0)] = (look0[0], look0[1] + 16)
        cells.append(dict(layer=4, col=col, row=row, copies=js, states=[None] * (len(js) + 1),
                          next=[[i + 1 for i in range(len(js))] for _ in range(len(js) + 1)]))
    for i, (col, row, si, _, _) in enumerate(extra):
        k = next(n for n, cl in enumerate(cells) if cl["col"] == col and cl["row"] == row)
        cd = cols.get(c1 - c0 + i // R, {}).get(i % R, (m0.BLANK_SC2, 0))
        codes[(k, si)] = (cd[0], cd[1] + 16)
    report.append(f"area {area.a}: departure band: {len(cells)} wheel cells, {len(extra)} cell states")
    return c0, c1 - c0, words, pg[:256], cells, codes


SHARED = {}                       # (type, contents) -> the first array's name (c_words)
SHARED_SAVED = []                 # (name, first name, bytes) of the arrays not emitted again


def c_words(name, vals, ctype="unsigned short"):
    """a const array; one whose type and contents equal an earlier one's is that one (a #define)"""
    key = (ctype, tuple(vals or [0]))
    if key in SHARED:
        size = {"unsigned char": 1, "signed char": 1, "unsigned short": 2, "short": 2}.get(ctype, 4)
        SHARED_SAVED.append((name, SHARED[key], len(key[1]) * size))
        return f"#define {name} {SHARED[key]}"
    SHARED[key] = name
    lines = [f"const {ctype} {name}[{max(1, len(vals))}] = {{"]
    vals = vals or [0]
    for i in range(0, len(vals), 16):
        lines.append("  " + ",".join(str(v) for v in vals[i:i + 16]) + ",")
    lines.append("};")
    return "\n".join(lines)


def main():
    args = sys.argv[1:]
    rom_path, _, assets = args[:3]
    opts, cur = {}, None
    for v in args[3:]:
        if v.startswith("--"):
            cur = opts.setdefault(v, [])
        elif cur is not None:
            cur.append(v)
    lo, hi = (int(t) for t in (opts.get("--areas") or ["3-6"])[0].split("-"))
    areas = list(range(lo, hi + 1))
    logs = opts.get("--copies", [])
    preview = (opts.get("--preview") or [None])[0]
    rec = recorded.load_later(opts["--recorded"][0]) if opts.get("--recorded") else None
    if "--moments" not in opts:
        raise SystemExit(__doc__)
    if rec is None:
        raise SystemExit("--moments needs --recorded")
    mom = RomMoments(rom_path, (opts["--moments"] or [None])[0])
    gfx_path = os.path.join(assets, "gfx.bin")
    gfx = BOARD.load_gfx(gfx_path)
    report = []
    f2, l2 = ext("sc2")
    f3, l3 = ext("sc3")
    w3 = BOARD.ranges["sc3"][2]
    WATER_ALT.update(next=w3[0], last=w3[1])
    rb = open(rom_path, "rb").read()
    o = ((WATER_SWAY >> 16) & 0x7F) * 0x8000 + (WATER_SWAY & 0x7FFF)
    WATER_TABLE[:] = [int.from_bytes(rb[o + 2 * i:o + 2 * i + 2], "little", signed=True) for i in range(32)]
    sc2 = {"next": f2, "first": f2, "last": l2}
    sc3 = {"next": f3, "first": f3, "last": l3}
    out, dep = {}, {}
    for a in areas:
        ar = Area(a, None, None, report, rec[a], mom)
        ar.copies = read_copies(ar.segs, a, logs, rec[a]["copies"])
        kept_order_check(logs, a, ar.copies, report)
        report.append(f"area {a}: dump {os.path.basename(ar.x['dump'])}, street rows {ar.rows[0]}, back rows "
                      f"{ar.rows[1]}, {len(ar.states)} colour states at camera x {[x for x, _ in ar.states]}, "
                      f"views {ar.view}")
        out[a] = (ar, convert_area(ar, gfx, sc2, sc3, report, preview))
        if ar.spec.get("depart"):
            dep[a] = build_depart(ar, gfx, sc2, report)
            r_ = out[a][1]
            for cl in dep[a][4]:                          # the band's wheel cells join the area's cells
                k0 = len(r_["cells"])
                r_["cells"].append(cl)
            base = len(r_["cells"]) - len(dep[a][4])
            for (k, st), v in dep[a][5].items():
                r_["cell_codes"][(base + k, st)] = v
        print("\n".join(report[-6:]), flush=True)
    from ff2_sprites import Rom
    rom = Rom(rom_path)
    scans = [recorded.load_scan(p) for p in opts.get("--scan", [])]
    spr = build_sprites(rom, gfx, scans, assets, report, opts.get("--misses", []))
    occ, band = {}, {}
    for a in areas:
        if out[a][0].band:                       # the band takes sprite palette OCC_PAL (FF2 keeps the level at $2000 there)
            band[a] = build_band(out[a][0], gfx, spr["code_end"], out[a][0].copies, report)
            spr["code_end"] = band[a][4]
            continue
        o = build_occluders(a, out[a][1], gfx, spr["code_end"], report)
        if o:
            occ[a] = o[:3]
            spr["code_end"] = o[3]
    open(gfx_path, "wb").write(gfx)

    # ---- C
    h = ["/* Generated by tools/convert/build_later_areas.py from your own FF2 ROM and captures. */",
         "#ifndef LATER_ASSETS_H", "#define LATER_ASSETS_H", '#include "assets.h"',
         "/* a cell some block copies change: its states (each a cell, code and attribute), the copies",
         " * touching it and, per state and copy, the state the copy leaves */",
         "typedef struct {",
         "    unsigned char layer, ncopies, nstates, pad;   /* layer 2: scroll2, 3: scroll3, 4: the departure band's rows */",
         "    unsigned short col, row;                      /* in the area's columns */",
         "    const unsigned char *copies;                  /* indexes into the area's copies */",
         "    const unsigned char *next;                    /* nstates x ncopies */",
         "    const unsigned short *look;                   /* nstates x (code, attribute) */",
         "} LaterCell;",
         "typedef struct {",
         "    unsigned short src_x, src_y, dst_x, dst_y;    /* as $80:A340 is called */",
         "    unsigned char width, rows, layer, keep;",
         "    unsigned short cell0, ncells;                 /* its cells: later_cell_ix[cell0..] */",
         "} LaterCopy;",
         "typedef struct {",
         "    StageArea s;                                  /* as stage 1's areas */",
         "    unsigned short layers;                        /* CPS-B layer control */",
         "    const unsigned char *pal_map;                 /* FF2 sprite palette id -> CPS-1 palette 0-25 */",
         "    const unsigned short *pal_obj;                /* sprite palettes 0-25 */",
         "    const LaterCopy *copies;",
         "    unsigned short ncopies, ncells;",
         "    const LaterCell *cells;                       /* sorted by layer, column */",
         "    const unsigned short *cell_ix;",
         "    unsigned short win_states;                    /* colour states of the street windows (0: one page a",
         "                                                     window, s.win_pal as stage 1's) */",
         "    const unsigned char *win_page;                /* windows x win_states: the page in s.win_pal */",
         "    unsigned short pc_dst, pc_src, pc_step;       /* colour states by FF2's palette copies: a copy from",
         "                                                     pc_src + pc_step n to pc_dst is state n + 1 (0: none) */",
         "    unsigned short nocc;                          /* street looks with front pixels as sprites (0: none) */",
         "    const unsigned long *occ_key;                 /* code << 16 | attribute & 0x19f, sorted */",
         "    const unsigned short *occ_code;               /* their sprite codes */",
         "    const unsigned short *occ_pal;                /* sprite palette LATER_OCC_PAL in each colour state */",
         "    unsigned short occ_code0, occ_span;           /* the street codes occ_ix covers */",
         "    const unsigned short *occ_ix;                 /* unused (0): the runtime searches occ_key */",
         "    unsigned short back_wrap;                     /* the back layer's columns repeat every back_wrap (0: no) */",
         "    unsigned short nband, band_period;            /* BG1's band at $DC6F as sprites: pieces, widened period */",
         "    const short *band;                            /* nband x (x, y, code, group) */",
         "    const unsigned short *band_pal;               /* sprite palette LATER_OCC_PAL */",
         "    const unsigned char *band_erase;              /* per group: the copy that takes it away (0xff none) */",
         "    unsigned short back_desc;                     /* while an object of this descriptor lives, scroll3's x is $DC6F */",
         "    unsigned short dep_desc, dep_c0, dep_n, dep_rows; /* the departure band (area 9): object, first column, columns, rows */",
         "    const unsigned short *dep_cols;               /* dep_n x dep_rows x (code, attribute) */",
         "    const unsigned short *dep_pal;                /* its palettes, loaded into scroll2 palettes 16-31 */",
         "    const unsigned short *sc2_ix, *sc3_ix;        /* per column its column in s.sc2 / s.sc3 (each distinct one once) */",
         "    /* palettes as indexes into later_pals (s.pal_sc2, s.pal_sc3, s.win_pal and pal_obj are 0) */",
         "    const unsigned short *pal_ix2, *pal_ix3;      /* the layers' pages: 32 palettes each */",
         "    const unsigned short *obj_ix;                 /* sprite palettes 0-25 */",
         "    const unsigned short *win_ix;                 /* each street window page: 16 palettes */",
         "    const unsigned char *cells_bix;               /* collision cells (s.cells 0): per 16 bytes a block of later_cell_blk */",
         "    unsigned short nwater;                        /* stage 5's water: cells in 17 states (0 the map's own, 1 + q",
         "                                                     its lines in sway pattern q) */",
         "    const unsigned short *water_cells;            /* their indexes in cells */",
         "} LaterArea;",
         f"#define LATER_OCC_PAL {OCC_PAL}",
         f"#define LATER_FIRST {areas[0]}",
         f"#define LATER_AREAS {len(areas)}",
         "extern const LaterArea later_areas[LATER_AREAS];",
         "#define LATER_PALS @PALS@",
         "extern const unsigned short later_pals[LATER_PALS * 16];   /* every later area's palettes, each distinct one once */",
         "#define LATER_CELL_BLKS @BLKS@",
         "extern const unsigned char later_cell_blk[LATER_CELL_BLKS * 16];   /* collision cells' 16-byte blocks, each once */",
         f"#define LATER_CELLS_MAX {max(max(1, len(r['cells'])) for _, r in out.values())}",
         f"#define GFX_KEYS2 {len(spr['addrs2'])}",
         "extern const unsigned long gfx_keys2[GFX_KEYS2 ? GFX_KEYS2 : 1];   /* graphics addresses from GFX_KEYS on */",
         f"#define FRAMES2 {len(spr['frames'])}",
         "extern const Frame frames2[FRAMES2 ? FRAMES2 : 1];   /* sorted by key */",
         f"#define LATER_SPR_END 0x{spr['code_end']:04x}",
         f"#define LATER_SC2_END 0x{sc2['next']:04x}",
         f"#define LATER_SC3_END 0x{sc3['next']:04x}",
         "#endif"]
    c = ['#include "later_assets.h"']
    entries = []
    # program ROM: the palettes (window pages, layer pages, sprite palettes) and the collision cells' 16-byte
    # blocks repeat within and between areas; each distinct one is stored once, the areas hold indexes
    pal_list, pal_at, blk_list, blk_at = [], {}, [], {}

    def pal_ix(words):
        ix_ = []
        for i in range(0, len(words), 16):
            pg = tuple(words[i:i + 16])
            if pg not in pal_at:
                pal_at[pg] = len(pal_list)
                pal_list.append(pg)
            ix_.append(pal_at[pg])
        return ix_

    def blk_ix(cells_):
        b = bytes(cells_) + bytes(-len(cells_) % 16)
        ix_ = []
        for i in range(0, len(b), 16):
            if b[i:i + 16] not in blk_at:
                blk_at[b[i:i + 16]] = len(blk_list)
                blk_list.append(b[i:i + 16])
            ix_.append(blk_at[b[i:i + 16]])
        return ix_
    for a in areas:
        ar, r = out[a]
        p = f"la{a}"
        col_ix = {}
        for lay, n_, r_, blank in (("sc2", r["n2"], r["r2"], m0.BLANK_SC2), ("sc3", r["n3"], r["r3"], m0.BLANK_SC3)):
            words = bsa.columns(r["cols2" if lay == "sc2" else "cols3"], n_, r_, blank)
            uniq, ix = {}, []                       # each distinct column once, and per column its index
            for k in range(n_):
                col = tuple(words[k * r_ * 2:(k + 1) * r_ * 2])
                ix.append(uniq.setdefault(col, len(uniq)))
            c.append(c_words(f"{p}_{lay}", [w for col in sorted(uniq, key=uniq.get) for w in col]))
            c.append(c_words(f"{p}_{lay}_ix", ix))
            col_ix[lay] = (len(uniq), n_)
        page2 = r["win_pals"][0] + (r["win_pals"][1] if len(r["win_pals"]) > 1 else [0] * 256)
        c.append(c_words(f"{p}_pal_ix2", pal_ix(page2)))
        c.append(c_words(f"{p}_pal_ix3", pal_ix(r["page3"])))
        nstates = len(ar.states) if len(ar.states) > 1 else 0
        # windows whose page is the same in every state (area 17: the torches are on the back layer) take
        # no per-state pages: a state change then reloads no window
        wstates = 0 if all(len(set(map(tuple, w))) == 1 for w in r["win_pages"]) else nstates
        if wstates:                                       # the distinct pages, and per window and state its page
            uniq, ix = [], []
            for w in r["win_pages"]:
                for pg in w:
                    if pg not in uniq:
                        uniq.append(pg)
                    ix.append(uniq.index(pg))
            c.append(c_words(f"{p}_win_ix", pal_ix([v for pg in uniq for v in pg])))
            c.append(c_words(f"{p}_winpage", ix, "unsigned char"))
        else:
            c.append(c_words(f"{p}_win_ix", pal_ix([v for pg in r["win_pals"] for v in pg])))
        pcopy = PCOPY.get(a)
        if nstates:
            pages3 = r["pages3"] or [r["page3"]] * (nstates - 1)
            pens = [(3, i) for i in range(512) if any(pg[i] != r["page3"][i] for pg in pages3)]
            words = [len(pens)] + [(pg << 9) | i for pg, i in pens]
            for k in range(nstates):
                words += [([r["page3"]] + pages3)[k][i] for pg, i in pens]
            c.append(c_words(f"{p}_state_pens", words))
            if not pcopy:
                c.append(c_words(f"{p}_state_x", [x for x, _ in ar.states]))
            report.append(f"area {a}: {nstates} colour states ({'by its palette copies' if pcopy else 'by the camera'}), "
                          f"{len(pens)} back-layer pens differ; street windows' states "
                          f"{[sorted(set(tuple(pg) for pg in w)).__len__() for w in r['win_pages']]}")
        cells = bsa.cells_of(ar.w)
        bix = blk_ix(cells)
        if max(bix) > 255:
            raise SystemExit("more than 256 distinct collision blocks: later_cell_blk needs a wider index")
        c.append(c_words(f"{p}_cells_bix", bix, "unsigned char"))
        # block copies and their cells (cells sorted by layer, column, row)
        cl = r["cells"]
        order = sorted(range(len(cl)), key=lambda k: (cl[k]["layer"], cl[k]["col"], cl[k]["row"]))
        newi = {k: i for i, k in enumerate(order)}
        used = list(range(len(ar.copies)))              # every copy (one that changes no cell: none listed)
        cmap = {j: i for i, j in enumerate(used)}
        lines = []
        for i, k in enumerate(order):
            cc = cl[k]
            ns = len(cc["states"])
            c.append(c_words(f"{p}_c{i}_cp", [cmap[j] for j in cc["copies"]], "unsigned char"))
            c.append(c_words(f"{p}_c{i}_nx", [v for row in cc["next"] for v in row], "unsigned char"))
            look = []
            for s in range(ns):
                look += list(r["cell_codes"][(k, s)])
            c.append(c_words(f"{p}_c{i}_lk", look))
            lines.append(f"  {{{cc['layer']}, {len(cc['copies'])}, {ns}, 0, {cc['col']}, {cc['row']}, "
                         f"{p}_c{i}_cp, {p}_c{i}_nx, {p}_c{i}_lk}},")
        c.append(f"const LaterCell {p}_lcells[{max(1, len(lines))}] = {{")
        c += lines or ["  {0}"]
        c.append("};")
        ix, cps = [], []
        for j in used:
            mine = [newi[k] for k in range(len(cl)) if j in cl[k]["copies"]]
            cp = ar.copies[j]
            cps.append(f"  {{{cp[0]}, {cp[1]}, {cp[2]}, {cp[3]}, {cp[4]}, {cp[5]}, {cp[6]}, {cp[7]}, {len(ix)}, {len(mine)}}},")
            ix += sorted(mine)
        c.append(c_words(f"{p}_cell_ix", ix))
        c.append(f"const LaterCopy {p}_copies[{max(1, len(cps))}] = {{")
        c += cps or ["  {0}"]
        c.append("};")
        pm = spr["maps"].get(a)
        if pm is None:
            raise SystemExit(f"area {a}: no sprite palette ids in the scans")
        c.append(c_words(f"{p}_pal_map", pm, "unsigned char"))
        c.append(c_words(f"{p}_obj_ix", pal_ix(list(spr["pal_objs"][a]))))
        st = (f"{{{p}_sc2, {p}_sc3, {r['n2']}, {r['r2']}, {r['n3']}, {r['r3']}, {ar.y0}, {ar.y1}, 0, "
              f"0, 0, {len(cells)}, 0, {len(r['win_pals'])}, "
              f"{f'{p}_state_pens' if nstates else '0'}, {f'{p}_state_x' if nstates and not pcopy else '0'}, {nstates}, 0}}")
        pc = pcopy or (0, 0, 0)
        entries.append(f"  {{{st}, 0x{r['layers']:04x}, {p}_pal_map, 0, {p}_copies, {len(used)}, "
                       f"{len(lines)}, {p}_lcells, {p}_cell_ix, {wstates}, {f'{p}_winpage' if wstates else '0'}, "
                       f"0x{pc[0]:04x}, 0x{pc[1]:04x}, {pc[2]}}},")
        if a in occ:
            c.append(c_words(f"{p}_occ_key", [f"0x{k:08x}UL" for k in occ[a][0]], "unsigned long"))
            c.append(c_words(f"{p}_occ_code", occ[a][1]))
            c.append(c_words(f"{p}_occ_pal", [v for pg in occ[a][2] for v in pg]))
            k0, k1 = occ[a][0][0] >> 16, occ[a][0][-1] >> 16
        # no occ_ix table (a code's first key is found by a binary search of occ_key: the table took 51 KB of
        # program ROM for areas 3-22)
        entries[-1] = entries[-1][:-2] + (f", {len(occ[a][0])}, {p}_occ_key, {p}_occ_code, {p}_occ_pal, 0x{k0:04x}, "
                                          f"{k1 - k0 + 1}, 0}}," if a in occ else ", 0, 0, 0, 0, 0, 0, 0},")
        wrap = (ar.loop * 3 // 2) // SC3_DIM if ar.loop else 0
        if a in band:
            pieces, bpal, period, erase, _ = band[a]
            c.append(c_words(f"{p}_band", [v for pc in pieces for v in pc], "short"))
            c.append(c_words(f"{p}_band_pal", bpal))
            c.append(c_words(f"{p}_band_erase", erase, "unsigned char"))
            extra_f = f", {wrap}, {len(pieces)}, {period}, {p}_band, {p}_band_pal, {p}_band_erase"
        else:
            extra_f = f", {wrap}, 0, 0, 0, 0, 0"
        extra_f += f", 0x{ar.spec.get('back_desc', 0):04x}"
        if ar.spec.get("depart"):
            dc0, dn, dw, dpal = dep[a][:4]
            c.append(c_words(f"{p}_dep_cols", dw))
            c.append(c_words(f"{p}_dep_pal", dpal))
            extra_f += f", 0x{ar.spec['depart']['desc']:04x}, {dc0}, {dn}, {ar.spec['depart']['rows']}, {p}_dep_cols, {p}_dep_pal}},"
            report.append(f"area {a}: departure band columns {dc0}-{dc0 + dn - 1}, {ar.spec['depart']['rows']} rows")
        else:
            extra_f += ", 0, 0, 0, 0, 0, 0},"
        wat = sorted(newi[k] for k in range(len(cl)) if cl[k].get("water"))
        if wat:
            c.append(c_words(f"{p}_water_cells", wat))
            wf = f", {len(wat)}, {p}_water_cells"
        else:
            wf = ", 0, 0"
        extra_f = extra_f[:-2] + (f", {p}_sc2_ix, {p}_sc3_ix, {p}_pal_ix2, {p}_pal_ix3, {p}_obj_ix, {p}_win_ix, "
                                  f"{p}_cells_bix{wf}}},")
        entries[-1] = entries[-1][:-2] + extra_f
        report.append(f"area {a}: distinct columns scroll2 {col_ix['sc2'][0]} of {col_ix['sc2'][1]}, "
                      f"scroll3 {col_ix['sc3'][0]} of {col_ix['sc3'][1]}")
        report.append(f"area {a}: scroll2 {r['n2']} x {r['r2']}, scroll3 {r['n3']} x {r['r3']}, {len(r['win_pals'])} "
                      f"street windows, {len(lines)} copy cells, collision cells {len(cells) - 2} bytes")
    c.append("const LaterArea later_areas[LATER_AREAS] = {")
    c += entries
    c.append("};")
    c.append(c_words("later_pals", [v for pg in pal_list for v in pg]))
    c.append(c_words("later_cell_blk", [v for b in blk_list for v in b], "unsigned char"))
    report.append(f"palettes: {len(pal_list)} distinct ({len(pal_list) * 32} bytes); collision blocks: "
                  f"{len(blk_list)} distinct")
    c.append(c_words("gfx_keys2", [f"0x{a:06x}UL" for a in spr["addrs2"]], "unsigned long"))
    gname, gfirst = [], {}              # frames with the same pieces share one array
    for i, (key, pieces) in enumerate(spr["frames"]):
        k = tuple(pieces)
        if k in gfirst:
            gname.append(gfirst[k])
            SHARED_SAVED.append((f"g{i}", gfirst[k], 6 * max(1, len(pieces))))
            continue
        gfirst[k] = f"g{i}"
        gname.append(f"g{i}")
        c.append(f"static const Piece g{i}[{max(1, len(pieces))}] = {{")
        c += [f"  {{{dx}, {dy}, 0x{cd:04x}}}," for dx, dy, cd in pieces] or ["  {0, 0, 0},"]
        c.append("};")
    c.append(f"const Frame frames2[{max(1, len(spr['frames']))}] = {{")
    c += [f"  {{0x{key:08x}UL, {len(p)}, {gname[i]}}}," for i, (key, p) in enumerate(spr["frames"])] or ["  {0, 0, 0},"]
    c.append("};")
    report.append(f"shared arrays (equal contents, not emitted again): {sum(b for _, _, b in SHARED_SAVED)} bytes in "
                  f"{len(SHARED_SAVED)}: " + "; ".join(f"{n} = {f}" for n, f, _ in SHARED_SAVED))
    report.append(f"extension ranges used: scroll2 0x{f2:04x}-0x{sc2['next'] - 1:04x} ({sc2['next'] - f2} codes), "
                  f"scroll3 0x{f3:04x}-0x{sc3['next'] - 1:04x} ({sc3['next'] - f3}), sprites "
                  f"{spr['code_end'] - ext('spr')[0]}")
    h = [ln.replace("@PALS@", str(len(pal_list))).replace("@BLKS@", str(len(blk_list))) for ln in h]
    open(os.path.join(assets, "later_assets.h"), "w").write("\n".join(h) + "\n")
    open(os.path.join(assets, "later_assets.c"), "w").write("\n".join(c) + "\n")
    open(os.path.join(assets, "later_report.txt"), "w").write("\n".join(report) + "\n")
    print("\n".join(report[-8:]))


if __name__ == "__main__":
    main()
