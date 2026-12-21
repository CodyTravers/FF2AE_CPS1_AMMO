-- FF2's continue and game over screens (docs/re/continue.md).
--
-- Boots FF2 (PLAYERS=1 or 2, the menu inputs of session.lua) or resumes a
-- save state (LOAD_FILE), then runs RUN frames with per-player inputs:
--   MODE_P1 / MODE_P2: "fight" (walk right, punch in bursts), "idle" (no
--     input: the enemies come and hit), "none" (not driven at all).
--   SWITCH: "rel:player:mode,..." changes a player's mode at that frame.
--   KEEP: player mask whose health is refilled each frame (the one that plays on),
--     until frame KEEP_TO (relative).
--   OUT: player mask; at frame OUT_AT (relative) their lives +A2 = 0 and
--     health +6D = 1, so the next hit is their last life's end.
--   PRESS: "rel:player:button:len,..." extra presses (player 1 or 2; button a b
--     x y l r start select up down left right), from rel for len frames.
--   PULSE: "player:button:from:to:period:len,..." a press of len frames every
--     period frames from rel `from` to `to`.
--   POKE: "rel:addr:value,..." (hex addr and value) work RAM byte writes.
--   SAVE_AT: "rel:name,..." save states (CAP_OUT/<name>.mss).
--   WRAM_AT: "rel,..." full work RAM dumps (CAP_OUT/video/fNNNNNN.wram, 128 KiB:
--     the continue screen's decompressed map in bank $7F, tools/convert/render_area_map.py).
-- Records (rel = frames since the load / boot):
--   CAP_OUT/log.tsv   per frame: players' +00 +05 +06 +07 +A2 +AB +6D, globals
--   CAP_OUT/wram.bin  per frame: work RAM $0000-$1FFF, $AD00-$AFFF, $D600-$DFFF
--   CAP_OUT/sound.tsv writes to APU port 0-1 ($2140/$2141)
--   CAP_OUT/shots/fNNNNNN.png every SHOT frames from SHOT_FROM (rel)
--   CAP_OUT/video/fNNNNNN.{vram,cgram,oam} + regs.tsv every DUMP frames from DUMP_FROM
--   CAP_OUT/exec.tsv  (EXEC=1) banks $80-$83 executed (dis65816.py format) and
--   CAP_OUT/first.tsv the frame each address first ran
local out = os.getenv("CAP_OUT")
local players = tonumber(os.getenv("PLAYERS") or "1")
local load_file = os.getenv("LOAD_FILE")
local run = tonumber(os.getenv("RUN") or "3000")
local play_from = 1000
local mode = { os.getenv("MODE_P1") or "fight", os.getenv("MODE_P2") or "fight" }
local keep = tonumber(os.getenv("KEEP") or "0")
local keep_to = tonumber(os.getenv("KEEP_TO") or "999999")
local outmask = tonumber(os.getenv("OUT") or "0")
local out_at = tonumber(os.getenv("OUT_AT") or "1")
local shot_every = tonumber(os.getenv("SHOT") or "0")
local shot_from = tonumber(os.getenv("SHOT_FROM") or "0")
local dump_every = tonumber(os.getenv("DUMP") or "0")
local dump_from = tonumber(os.getenv("DUMP_FROM") or "0")
local exec_on = os.getenv("EXEC") == "1"
local W = emu.memType.snesWorkRam
os.execute("mkdir -p '" .. out .. "/shots' '" .. out .. "/video'")

local presses = {}
for r, p, b, l in string.gmatch(os.getenv("PRESS") or "", "(%d+):(%d):(%a+):(%d+)") do
  presses[#presses + 1] = { tonumber(r), tonumber(p), b, tonumber(l) }
end
local pulses = {}
for p, b, f, t, per, l in string.gmatch(os.getenv("PULSE") or "", "(%d):(%a+):(%d+):(%d+):(%d+):(%d+)") do
  pulses[#pulses + 1] = { tonumber(p), b, tonumber(f), tonumber(t), tonumber(per), tonumber(l) }
end
local pokes = {}
for r, a, v in string.gmatch(os.getenv("POKE") or "", "(%d+):(%x+):(%x+)") do
  pokes[#pokes + 1] = { tonumber(r), tonumber(a, 16), tonumber(v, 16) }
end
local switches = {}
for r, p, m in string.gmatch(os.getenv("SWITCH") or "", "(%d+):(%d):(%a+)") do
  switches[#switches + 1] = { tonumber(r), tonumber(p), m }
end
local wram_at = {}
for r in string.gmatch(os.getenv("WRAM_AT") or "", "%d+") do wram_at[tonumber(r)] = true end
local saves = {}
for r, name in string.gmatch(os.getenv("SAVE_AT") or "", "(%d+):([%w_]+)") do saves[tonumber(r)] = name end

local function w16(a) return emu.read(a, W) | (emu.read(a + 1, W) << 8) end
local base = { 0x1000, 0x10B8 }

local rel = -1          -- frames since load / boot (endFrame count)
local loaded = false
local want_save = nil
emu.addMemoryCallback(function()
  if load_file and not loaded then
    local g = io.open(load_file, "rb"); local st = g:read("a"); g:close()
    emu.loadSavestate(st)
    loaded = true
  elseif want_save then
    local g = io.open(out .. "/" .. want_save .. ".mss", "wb"); g:write(emu.createSavestate()); g:close()
    want_save = nil
  end
end, emu.callbackType.exec, 0x008008, 0x008008)

-- inputs
local n = 0
local sel = { tonumber(os.getenv("SELECT_P1") or (players == 1 and "1" or "0")), tonumber(os.getenv("SELECT_P2") or "0") }
local function fight_pad(t)
  local pad = {}
  local c = t % 240
  if c < 60 then pad.right = true
  elseif c < 200 then if t % 8 < 2 then pad.y = true end
  else if t % 3 == 0 then pad.left = true end end
  return pad
end
emu.addEventCallback(function()
  n = n + 1
  local pads = { {}, {} }
  local started = load_file ~= nil or n >= play_from
  if not load_file then
    local p1 = pads[1]
    if n > 120 and n <= 630 and (n % 90) < 6 then p1.start = true end
    if players == 2 and n >= 700 and n < 706 then p1.down = true end
    if n >= 720 and n < 726 then p1.start = true end
    -- SELECT_P1 / SELECT_P2: right presses on the character select (1P default 1:
    -- Haggar -> Maki; 2P default 0, 0: Haggar and Maki; FF2's cursors skip the other's)
    if n >= 760 and n < 830 then
      local j, r = (n - 760) // 12, (n - 760) % 12
      if r < 6 and j < sel[1] then p1.right = true end
      if players == 2 and r < 6 and j < sel[2] then pads[2].right = true end
    end
    if n >= 830 and n < 836 then p1.start = true; p1.b = true; p1.y = true end
    if players == 2 and n >= 870 and n < 876 then pads[2].start = true; pads[2].b = true; pads[2].y = true end
  end
  if started then
    for k = 1, 2 do
      if mode[k] == "fight" then pads[k] = fight_pad(n) elseif mode[k] == "idle" then pads[k] = {} end
    end
  end
  for _, p in ipairs(presses) do
    if rel >= p[1] and rel < p[1] + p[4] then pads[p[2]][p[3]] = true end
  end
  for _, p in ipairs(pulses) do
    if rel >= p[3] and rel < p[4] and (rel - p[3]) % p[5] < p[6] then pads[p[1]][p[2]] = true end
  end
  emu.setInput(pads[1], 0)
  -- this Mesen build routes setInput(input, 1, 1) to joypad 2
  emu.setInput(pads[2], 1, 1)
end, emu.eventType.inputPolled)

-- sound commands
local snd = io.open(out .. "/sound.tsv", "w")
snd:write("rel\tport\tvalue\tpc\n")
emu.addMemoryCallback(function(addr, value)
  local s = emu.getState()
  snd:write(string.format("%d\t%d\t%02x\t%02x%04x\n", rel, addr - 0x2140, value, s["cpu.k"] or 0, s["cpu.pc"] or 0))
end, emu.callbackType.write, 0x2140, 0x2141)

-- execution coverage
local cover, pstate, first = {}, {}, {}
if exec_on then
  emu.addMemoryCallback(function(addr)
    local c = cover[addr]
    if c then cover[addr] = c + 1; return end
    cover[addr] = 1
    first[addr] = rel
    local s = emu.getState()
    pstate[addr] = string.format("%d\t%d\t%04x\t%02x", s["cpu.ps"] or -1, s["cpu.emulationMode"] and 1 or 0,
      s["cpu.d"] or 0, s["cpu.dbr"] or 0)
  end, emu.callbackType.exec, 0x800000, 0x83FFFF)
end

local log = io.open(out .. "/log.tsv", "w")
log:write("rel\tframe")
for k = 1, 2 do
  for _, f in ipairs({ "00", "05", "06", "07", "a2", "ab", "6d" }) do log:write(string.format("\tp%d_%s", k, f)) end
end
log:write("\tadc6\tadc3\tadc4\tadcf\tadd0\td60d\tb244a\tinidisp\n")
local wb = io.open(out .. "/wram.bin", "wb")
local vregs = io.open(out .. "/video/regs.tsv", "w")
vregs:write("rel\tbgMode\tmain\tsub")
for l = 0, 3 do vregs:write(string.format("\tbg%d_hs\tbg%d_vs\tbg%d_map\tbg%d_chr\tbg%d_dw\tbg%d_dh", l, l, l, l, l, l)) end
vregs:write("\toamBase\toamMode\n")
local function dump(name, memType, size)
  local t = {}
  for a = 0, size - 1 do t[a + 1] = string.char(emu.read(a, memType)) end
  local g = io.open(name, "wb"); g:write(table.concat(t)); g:close()
end
local function rng(a, len)
  local t = {}
  for i = 0, len - 1 do t[i + 1] = string.char(emu.read(a + i, W)) end
  return table.concat(t)
end

emu.addEventCallback(function()
  if load_file and not loaded then return end
  rel = rel + 1
  local s = emu.getState()
  local fr = s.frameCount
  -- players kept alive / sent out
  for k = 1, 2 do
    local b = base[k]
    if (keep >> (k - 1)) & 1 == 1 and rel < keep_to and emu.read(b, W) & 0x80 ~= 0 and w16(b + 0x6D) ~= 0 then
      emu.write(b + 0x6D, emu.read(b + 0x6B, W), W); emu.write(b + 0x6E, emu.read(b + 0x6C, W), W)
      emu.write(0xD864, 0x99, W)
    end
    if (outmask >> (k - 1)) & 1 == 1 and rel == out_at then
      emu.write(b + 0xA2, 0, W)
      emu.write(b + 0x6D, 1, W); emu.write(b + 0x6E, 0, W)
    end
  end
  for _, p in ipairs(pokes) do if rel == p[1] then emu.write(p[2], p[3], W) end end
  for _, p in ipairs(switches) do if rel == p[1] then mode[p[2]] = p[3] end end
  log:write(string.format("%d\t%d", rel, fr))
  for k = 1, 2 do
    local b = base[k]
    log:write(string.format("\t%02x\t%d\t%d\t%d\t%02x\t%d\t%d", emu.read(b, W), emu.read(b + 5, W), emu.read(b + 6, W),
      emu.read(b + 7, W), emu.read(b + 0xA2, W), emu.read(b + 0xAB, W), w16(b + 0x6D)))
  end
  log:write(string.format("\t%d\t%d\t%d\t%02x\t%02x\t%02x\t%d\t%s\n", emu.read(0xADC6, W), emu.read(0xADC3, W),
    emu.read(0xADC4, W), emu.read(0xADCF, W), emu.read(0xADD0, W), emu.read(0xD60D, W), emu.read(0x244A, W),
    tostring(s["ppu.screenBrightness"])))
  wb:write(rng(0, 0x2000) .. rng(0xAD00, 0x300) .. rng(0xD600, 0xA00))
  if saves[rel] then want_save = saves[rel] end
  if wram_at[rel] then
    local g = io.open(string.format("%s/video/f%06d.wram", out, rel), "wb"); g:write(rng(0, 0x20000)); g:close()
  end
  if shot_every > 0 and rel >= shot_from and (rel - shot_from) % shot_every == 0 then
    local g = io.open(string.format("%s/shots/f%06d.png", out, rel), "wb"); g:write(emu.takeScreenshot()); g:close()
  end
  if dump_every > 0 and rel >= dump_from and (rel - dump_from) % dump_every == 0 then
    local p = string.format("%s/video/f%06d", out, rel)
    dump(p .. ".vram", emu.memType.snesVideoRam, 65536)
    dump(p .. ".cgram", emu.memType.snesCgRam, 512)
    dump(p .. ".oam", emu.memType.snesSpriteRam, 544)
    vregs:write(string.format("%d\t%s\t%s\t%s", rel, tostring(s["ppu.bgMode"]), tostring(s["ppu.mainScreenLayers"]),
      tostring(s["ppu.subScreenLayers"])))
    for l = 0, 3 do
      local k = "ppu.layers[" .. l .. "]."
      vregs:write(string.format("\t%s\t%s\t%s\t%s\t%s\t%s", tostring(s[k .. "hscroll"]), tostring(s[k .. "vscroll"]),
        tostring(s[k .. "tilemapAddress"]), tostring(s[k .. "chrAddress"]), tostring(s[k .. "doubleWidth"]),
        tostring(s[k .. "doubleHeight"])))
    end
    vregs:write(string.format("\t%s\t%s\n", tostring(s["ppu.oamBaseAddress"]), tostring(s["ppu.oamMode"])))
  end
  if rel >= run then
    log:close(); wb:close(); snd:close(); vregs:close()
    if exec_on then
      local keys = {}
      for a in pairs(cover) do keys[#keys + 1] = a end
      table.sort(keys)
      local g = io.open(out .. "/exec.tsv", "w")
      local h = io.open(out .. "/first.tsv", "w")
      g:write("addr\tcount\tp\temu\td\tdbr\n")
      for _, a in ipairs(keys) do
        g:write(string.format("%06x\t%d\t%s\n", a, cover[a], pstate[a]))
        h:write(string.format("%06x\t%d\t%d\n", a, first[a], cover[a]))
      end
      g:close(); h:close()
    end
    emu.stop(0)
  end
end, emu.eventType.endFrame)
