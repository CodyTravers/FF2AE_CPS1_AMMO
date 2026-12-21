-- Sandbox run: drives player 1 (wait, walk right, punch, jump, walk left; with
-- SANDBOX_PLAY=long: both players walk right through the street fighting what
-- comes; with SANDBOX_PLAY=grab: both players walk right into the enemies,
-- which grabs one in FF2, let go of the stick for 1.5 s holding it, then knee
-- it; each player's first grab is logged; with SANDBOX_PLAY=hunt: each player
-- walks to the nearest fighting enemy (the sandbox exports its offset) and
-- punches it, else walks right; this reaches area 2's boss; with SANDBOX_PLAY=bot
-- the inputs stay released: a -DBOT build plays itself (game/sandbox/bot.c), and
-- the log notes each area's play, the boss's health, lives and the stage's end),
-- logs the Stats block at 0xFFF800 (game/sandbox/main.c) to SANDBOX_LOG every
-- 30 frames, snapshots at SNAP_FRAMES, exits after the last one; the log ends
-- with the CPU load per area (an area switch's frame and the next left out).
-- LOAD_LOG=n adds a line "load, MAME frame, sandbox frame, load, area, phase" for
-- every sandbox frame whose load (per mille) reached n. LAYER_LOG=1 adds "layer, MAME frame, area,
-- camera x, state" at each change of the layers' colour state (StageArea states, palette cycle).
-- A -DPLAYERS=3 build (game/sandbox/main.c) has player 3 on :IN2 ($800176):
-- the long play drives it a quarter cycle after player 1, the grab play as
-- the others, the bot play notes its lives; the log's last columns are
-- players, p3_x, p3_hp, p3_state, p3_lives.
-- SANDBOX_PLAY=shell (a -DBOT -DPLAYERS=3 build; SHELL_RUN=1, 2 or 3): from the boot CAPCOM and
-- FF2's story, the title's intro (its snapshots counted from the title's first frame), the steady
-- title, the demo play; a coin during the demo (the title, PUSH
-- START, CREDIT), the other coins, the starts and the picks from MAME's inputs, the bot playing
-- (Stats.bot_ctl). Run 1: player 1 Carlos, player 2 Haggar; player 3 joins, plays and is out
-- (Stats.kill_req: lives 0, health 1; the bot walks it without fighting): its panel's CONTINUE
-- and GAME OVER; player 2 out and over, then player 1: the continue screen with one counting.
-- Run 2: players 1 and 2 on Maki (sets 0 and 1) out at once; run 3: three Makis (sets 0-2).
-- On the screen: a coin, player 1's continue and PLAYER SELECT (right, left, button 1): the
-- area again, the others' panels count out; player 1 out again: the screen alone, counted out,
-- grey, GAME OVER, CAPCOM and the story. Each step, screen and continue-screen phase is a "# shell" log
-- line, each named point a snapshot ("# shell ... snap <n> <name>", tools/mame/contact_sheet.py).
-- SHELL_TAIL=n: n frames more of the attract after the game (10,000: the story, the title and its demo play to the end).
-- SANDBOX_PLAY=attract (a build without -DBOT, no input): the attract loop from the boot, CAPCOM and
-- FF2's story (Stats.intro_frame: the FF2 frame drawn), the title with the flame 2's intro, the demo,
-- the steady title, CAPCOM and the story again (to FF2 frame 700); a "# shell" line at each screen
-- and story scene (the boot frame it starts on against FF2's frame), a snapshot at each named FF2
-- frame and screen, the story's load (per mille, avg and max) and dropped vblanks at the end.
-- ATTRACT_COIN=b: at boot frame b Start with no credit (ignored), b + 40 a coin (the steady title,
-- PUSH START, CREDIT 1), b + 130 Start (the select screen); the run ends 250 frames after b.
-- INPUT_LOG=<file> (a -DBOT build): every boot frame's inputs as the hardware would give them (the
-- build's ring at $FFF400: coins, starts, the shell's pads, the game's pads), one line per frame with any
-- input: "boot frame, coins, starts, shell pads 1-3, game pads 1-3". SANDBOX_PLAY=replay REPLAY=<file>
-- (a build without -DBOT): those inputs on MAME's ports, the frame's coins, starts and each pad (shell |
-- game) set at each frame's end for the boot frame the build runs next, so it plays the bot's game step
-- for step with the hardware's inputs (and on the main loop's input latches: "the replay by the latch"
-- below); the log notes the area, lives and boss as with the bot play.
-- The shell play's DIP changes go into the input log too ("dip, boot frame, setting") and the replay
-- makes them at the same boot frame. PRES_LOG=<file> (a -DPRES_HASH build): each boot frame's
-- presentation hash (the build's ring at $FFF000), "boot frame, hash"; the log's end gives
-- Stats.pres_bad, and each rise of it a "# pres_bad_at <boot frame> <count>" line as it happens. SNAP_BOOT=<boot frames>: a snapshot once the build has run each listed boot
-- frame (a "# snapboot" line names it), so builds of any speed are pictured at the same game frame.
local want, last = {}, 0
for n in string.gmatch(os.getenv("SNAP_FRAMES") or "600", "%d+") do
  want[tonumber(n)] = true
  if tonumber(n) > last then last = tonumber(n) end
end
local log = io.open(os.getenv("SANDBOX_LOG"), "w")
-- PROF_SYMS=<tools/mame/prof_syms.py table>: profile (tools/mame/profile.lua)
local prof = nil
if os.getenv("PROF_SYMS") then
  prof = dofile(debug.getinfo(1, "S").source:sub(2):match("^(.*)/[^/]*$") .. "/profile.lua")
end
log:write("mame_frame\tmagic\tframe\tload_last\tload_max\tload_avg\tdropped\tobjects\tmissing\tdata_misses\tunported\tp1_x\tp1_hp\tthugs\tscore\tresult\ttime\tlevel\tcam_x\tscenery\tunported_line\thud_misses\tarea\tphase\tswitches\tcam_y" ..
  "\tp1_state\tp1_hold\tmissing_total\tmissing_key\tmissing_who\tgfx_misses\tpal_misses\toverlays\tp2_state\tp2_hold" ..
  "\tgame_steps\tlives\tboss_hp\tp2_x\tp2_hp\tplayers\tp3_x\tp3_hp\tp3_state\tp3_lives\n")
local long = os.getenv("SANDBOX_PLAY") == "long"
local grab = os.getenv("SANDBOX_PLAY") == "grab"
local hunt = os.getenv("SANDBOX_PLAY") == "hunt"
local replay = os.getenv("SANDBOX_PLAY") == "replay"
local bot = os.getenv("SANDBOX_PLAY") == "bot" or replay
local shell = os.getenv("SANDBOX_PLAY") == "shell"
local attract = os.getenv("SANDBOX_PLAY") == "attract"
local bot_area, bot_phase, bot_lives, bot_boss = -1, -1, -1, 0xFFFF
local boss_seen = false
local check_last = -1
local load_log = tonumber(os.getenv("LOAD_LOG") or "")
local load_seen = -1
local layer_seen = -1
local grabbed_at, hold_was = {}, {0, 0}
local bot_lives3 = -1
local S = 0xFFF800
local frame = 0
-- the board's inputs on any set (tools/mame/board.lua): player 3 through a read tap on $800176
-- where the set has no :IN2 port (megaman; P3_TAP=1 on ffightae too), the DIP banks pinned to
-- every switch Off, read as the factory settings (SANDBOX_DSW=aa,bb,cc for others), the test switch
local board = dofile(debug.getinfo(1, "S").source:sub(2):match("^(.*)/[^/]*$") .. "/board.lua")
local field = board.field
log:write(string.format("# board: set %s, player 3 %s, DIP banks pinned %02x %02x %02x\n", board.set,
  board.p3_by_tap and "by the read tap on $800176" or "on the set's :IN2 port", board.dsw[1], board.dsw[2], board.dsw[3]))
-- SERVICE_HOLD=a-b: the test switch held from MAME frame a to b ("# service" lines: $800018 as read)
local svc_a, svc_b = (os.getenv("SERVICE_HOLD") or ""):match("^(%d+)-(%d+)$")
svc_a, svc_b = tonumber(svc_a), tonumber(svc_b)
local dips_seen = -1
local right, left, b1, b2 = field("P1 Right"), field("P1 Left"), field("P1 Button 1"), field("P1 Button 2")
local right2, b1_2 = field("P2 Right"), field("P2 Button 1")
local pads = {
  {right = right, left = left, up = field("P1 Up"), down = field("P1 Down"), b1 = b1},
  {right = right2, left = field("P2 Left"), up = field("P2 Up"), down = field("P2 Down"), b1 = b1_2},
  {right = field("P3 Right"), left = field("P3 Left"), up = field("P3 Up"), down = field("P3 Down"), b1 = field("P3 Button 1")}}
local right3, b1_3 = pads[3].right, pads[3].b1
local function s16(v) return v >= 0x8000 and v - 0x10000 or v end
local function set(f, v) if f then f:set_value(v and 1 or 0) end end
-- the shell script (SANDBOX_PLAY=shell)
local function anyfield(...)
  for _, n in ipairs({...}) do local f = field(n); if f then return f, n end end
  return nil
end
local sh_in = {
  coin1 = anyfield("Coin 1"), coin2 = anyfield("Coin 2"), coin3 = anyfield("Coin 3"),
  start1 = anyfield("1 Player Start", "P1 Start"), start2 = anyfield("2 Players Start", "P2 Start"),
  start3 = anyfield("3 Players Start", "P3 Start"),
  b1_1 = field("P1 Button 1"), left1 = field("P1 Left"), b1_2 = field("P2 Button 1"), b1_3 = field("P3 Button 1"), left3 = field("P3 Left"),
  right1 = field("P1 Right"), left2 = field("P2 Left"), right2 = field("P2 Right"), right3 = field("P3 Right")}
local lives_dip = "Lives"                                -- a DIP by ffightae's name (board.dip_set)
-- INPUT_LOG / replay (see the header)
local input_log = os.getenv("INPUT_LOG") and io.open(os.getenv("INPUT_LOG"), "w")
local function dip_set(f, name, m)
  if input_log and m then input_log:write(string.format("dip\t%d\t%s\n", m:read_u32(S + 276), name)) end
  board.dip_set(f, name)
end
local input_logged = -1
local rp, rp_dip = {}, {}
if replay then
  for line in io.lines(os.getenv("REPLAY")) do
    local b, name = line:match("^dip\t(%d+)\t(.*)$")
    if b then rp_dip[tonumber(b)] = name
    else
      local v = {}
      for x in string.gmatch(line, "%d+") do v[#v + 1] = tonumber(x) end
      if #v == 9 then rp[v[1]] = {v[2], v[3], v[4] | v[7], v[5] | v[8], v[6] | v[9]} end
    end
  end
end
local pres_log = os.getenv("PRES_LOG") and io.open(os.getenv("PRES_LOG"), "w")
local pres_logged = -1
local pres_bad_last = 0
local function pres_log_to(m, upto)
  for b = math.max(pres_logged + 1, upto - 250), upto do
    pres_log:write(string.format("%d\t%08x\n", b, m:read_u32(0xFFF000 + (b % 256) * 4)))
  end
  if upto > pres_logged then pres_logged = upto end
end
-- DUMP_BOOT=<from>[-<to>] DUMP_RANGES=<hex address>:<bytes>,...: those bytes logged once the build has run each boot frame
local dump_at, dump_to = nil, nil
if os.getenv("DUMP_BOOT") then
  local a, b = os.getenv("DUMP_BOOT"):match("^(%d+)-?(%d*)$")
  dump_at = tonumber(a); dump_to = tonumber(b ~= "" and b or a)
end
-- OVERLAY_LOG=<file>: every change of scroll1's cells over FF2's playfield (rows 8-27, columns 8-55: BG3 rows
-- 4-23 widened), the GO sign's cells every MAME frame and the others every 8th, "boot frame, area, row, column, code, attribute" (tools/mame/overlay_census.py)
local overlay_log = os.getenv("OVERLAY_LOG") and io.open(os.getenv("OVERLAY_LOG"), "w")
local overlay_cells, overlay_go = {}, {}
for _, rc in ipairs({{16, 47}, {24, 29}, {9, 29}}) do   -- the GO sign's three places (every frame; the rest every 8th)
  for r = rc[1], rc[1] + 2 do for c = rc[2], rc[2] + 5 do overlay_go[r * 64 + c] = true end end
end
-- LATCH_LOG=1: the raster line of every write of the sprite list's base (CPS-A $800100), as a histogram at the
-- end ("# latch line n: count"). MAME takes the base at the vblank's start (line 240); JTCPS1 about 20 lines
-- later (jtcps1_dma.v: vrender1 == 0). A write on lines 240-259 shows with the same frame on both; any other
-- line shows a frame later on JTCPS1 than in MAME.
local latch_hist = nil
LATCH_TAPS = {}                                      -- global: a tap object collected stops tapping
if os.getenv("LATCH_LOG") then
  latch_hist = {}
  LATCH_TAPS[1] = manager.machine.devices[":maincpu"].spaces["program"]:install_write_tap(0x800100, 0x800101, "latch_log",
    function(offset, data, mask)
      -- this MAME's screen has no vpos binding: the line from the time since the last frame's update, which
      -- MAME makes at the vblank's start (line 240 of 262; cps1.h CPS_VBSTART, CPS1 262 lines a frame)
      local ok, v = pcall(function()
        local dt = manager.machine.time:as_double() - (LATCH_T0 or 0)
        return (240 + math.floor(dt * 59.637 * 262)) % 262
      end)
      if not ok then LATCH_ERR = tostring(v); v = -1 end
      latch_hist[v] = (latch_hist[v] or 0) + 1
    end)
end
-- BASE_LOG=1: every value written to the CPS-A base registers ($800100 sprites, $102-$106 scroll1-3, $108 row
-- scroll, $10A palette), counted per register and value, at the end ("# base $8001xx = $vvvv: count").
local base_seen = nil
if os.getenv("BASE_LOG") then
  base_seen = {}
  LATCH_TAPS[2] = manager.machine.devices[":maincpu"].spaces["program"]:install_write_tap(0x800100, 0x80010B, "base_log",
    function(offset, data, mask)
      local k = string.format("$%06X = $%04X", offset & 0xFFFFFE, data & 0xFFFF)
      base_seen[k] = (base_seen[k] or 0) + 1
    end)
end
-- SCROLL_LOG=<file>: every write of the CPS-A and CPS-B registers ($800100-$80017F: the bases, scrolls, row
-- scroll, video control, layer control, palette control) as "MAME frame, boot frame, raster line, register
-- offset, value", the line as LATCH_LOG takes it (line 240 the vblank's start; 0-15 the top border, 16-239
-- shown). A write after line 15 is applied mid-picture by a model that draws line by line (JTCPS1, a board).
local scroll_log = os.getenv("SCROLL_LOG") and io.open(os.getenv("SCROLL_LOG"), "w")
if scroll_log then
  LATCH_TAPS[3] = manager.machine.devices[":maincpu"].spaces["program"]:install_write_tap(0x800100, 0x80017F, "scroll_log",
    function(offset, data, mask)
      local dt = manager.machine.time:as_double() - (LATCH_T0 or 0)
      local mm = manager.machine.devices[":maincpu"].spaces["program"]
      scroll_log:write(string.format("%d\t%d\t%d\t%02x\t%04x\n", frame, mm:read_u32(S + 276),
        (240 + math.floor(dt * 59.637 * 262)) % 262, offset & 0xFF, data & 0xFFFF))
    end)
end
-- GFX_WIN=<from>-<to> with SCROLL_LOG: in those boot frames every CPU write to GFX RAM $900000-$91FFFF too, as
-- "MAME frame, boot frame, raster line, 'g', address >> 12 (the 4 KB block), 0" (scroll1 $900-$903, scroll2
-- $904-$907, scroll3 $908-$90B, sprite lists $90C-$90F, palettes $910-$913, row scroll $914)
if scroll_log and os.getenv("GFX_WIN") then
  local g0, g1 = os.getenv("GFX_WIN"):match("^(%d+)-(%d+)$")
  g0, g1 = tonumber(g0), tonumber(g1)
  LATCH_TAPS[4] = manager.machine.devices[":maincpu"].spaces["program"]:install_write_tap(0x900000, 0x91FFFF, "gfx_log",
    function(offset, data, mask)
      local mm = manager.machine.devices[":maincpu"].spaces["program"]
      local b = mm:read_u32(S + 276)
      if b < g0 or b > g1 then return end
      local dt = manager.machine.time:as_double() - (LATCH_T0 or 0)
      scroll_log:write(string.format("%d\t%d\t%d\tg\t%03x\t0\n", frame, b, (240 + math.floor(dt * 59.637 * 262)) % 262, offset >> 12))
    end)
end
FAULT_AT = tonumber(os.getenv("FAULT_AT") or "")
local snap_boot, snap_boot_n = {}, 0
for n in string.gmatch(os.getenv("SNAP_BOOT") or "", "%d+") do snap_boot[#snap_boot + 1] = tonumber(n) end
table.sort(snap_boot)
local rp_bits = {"Right", "Left", "Down", "Up", "Button 1", "Button 2", "Button 3"}
local rp_pad = {}
for p = 1, 3 do
  rp_pad[p] = {}
  for b, n in ipairs(rp_bits) do rp_pad[p][b] = field("P" .. p .. " " .. n) end
end
local rp_coin = {anyfield("Coin 1"), anyfield("Coin 2"), anyfield("Coin 3")}
local rp_start = {anyfield("1 Player Start", "P1 Start"), anyfield("2 Players Start", "P2 Start"), anyfield("3 Players Start", "P3 Start")}
-- the ring's frames up to `upto` into the input log (the ring holds 128)
local function input_log_to(m, upto)
  for b = math.max(input_logged + 1, upto - 120), upto do
    local a = 0xFFF400 + (b % 128) * 8
    local v, any = {}, false
    for i = 0, 7 do v[i + 1] = m:read_u8(a + i); if v[i + 1] ~= 0 then any = true end end
    if any then input_log:write(string.format("%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", b, table.unpack(v))) end
  end
  if upto > input_logged then input_logged = upto end
end
-- the replay's inputs for boot frame b on MAME's ports
local function replay_set(b)
  local e = rp[b] or {0, 0, 0, 0, 0}
  if rp_dip[b] then dip_set(lives_dip, rp_dip[b]); rp_dip[b] = nil end
  for k = 1, 3 do
    set(rp_coin[k], e[1] & (1 << (k - 1)) ~= 0)
    set(rp_start[k], e[2] & (1 << (k - 1)) ~= 0)
    for i = 1, 7 do set(rp_pad[k][i], e[2 + k] & (1 << (i - 1)) ~= 0) end
  end
end
if replay then
  local miss = {}
  for k = 1, 3 do
    if not rp_coin[k] then miss[#miss + 1] = "coin " .. k end
    if not rp_start[k] then miss[#miss + 1] = "start " .. k end
    for i = 1, 6 do if not rp_pad[k][i] then miss[#miss + 1] = "P" .. k .. " " .. rp_bits[i] end end
  end
  log:write("# replay inputs not found: " .. (#miss > 0 and table.concat(miss, " ") or "none") .. "\n")
end
-- the replay by the latch: the vblank samples the inputs into in_sys / in_p12 / in_p3 and the main loop
-- copies them (interrupts off) at the top of the frame that runs on them, while Stats.boot_frame (S + 276)
-- is that frame's; a vblank inside coinop_frame (after the copy, before boot_frame++) samples for the next
-- frame, so ports set by boot frame land on the wrong frame once frames overrun. A read tap on the latches
-- answers the recording's inputs for the boot frame at the copy, the same frame at any build speed.
-- REPLAY_LATCH="<in_sys> <in_p12> <in_p3>" (hex addresses), else nm of REPLAY_ELF or of the ELF beside the
-- ROM folder (SANDBOX_ROMS .../r_<v> -> .../b_<v>/sandbox.elf); without them the ports alone, as before.
-- The DIP changes stay on the ports (in_dsw is not tapped).
local replay_latch_tap
if replay then
  local la, src = os.getenv("REPLAY_LATCH"), "REPLAY_LATCH"
  if not la then
    local roms = (os.getenv("SANDBOX_ROMS") or ""):gsub("/+$", "")
    local elf = os.getenv("REPLAY_ELF") or (roms:gsub("/r_([%w_]+)$", "/b_%1") .. "/sandbox.elf")
    local f = io.open(elf, "rb")
    if f then
      f:close()
      local p = io.popen("m68k-linux-gnu-nm '" .. elf .. "' 2>/dev/null")
      local sym = {}
      if p then
        for line in p:lines() do
          local a, n = line:match("^(%x+) %a (in_%w+)$")
          if a then sym[n] = a end
        end
        p:close()
      end
      if sym.in_sys and sym.in_p12 and sym.in_p3 then la, src = sym.in_sys .. " " .. sym.in_p12 .. " " .. sym.in_p3, elf end
    end
  end
  local a_sys, a_p12, a_p3
  if la then a_sys, a_p12, a_p3 = la:match("^(%x+)%s+(%x+)%s+(%x+)$") end
  if a_sys then
    a_sys, a_p12, a_p3 = tonumber(a_sys, 16), tonumber(a_p12, 16), tonumber(a_p3, 16)
    local sp = manager.machine.devices[":maincpu"].spaces["program"]
    -- each latch byte the recording sets: its address -> function(entry) giving {value, bits set} (active high)
    local bytes = {
      [a_sys] = function(e) return ((e[1] & 3) | ((e[2] & 3) << 4)), 0x33 end,   -- coins 1-2 $01/$02, starts 1-2 $10/$20 (bits 8-15)
      [a_p12] = function(e) return e[4] & 0x7F, 0x7F end,                       -- player 2 (high byte)
      [a_p12 + 1] = function(e) return e[3] & 0x7F, 0x7F end,                   -- player 1
      [a_p3] = function(e) return (e[5] & 0x3F) | ((e[1] & 4) << 4) | ((e[2] & 4) << 5), 0xFF end}  -- coin 3 $40, start 3 $80
    local lo = math.min(a_sys, a_p12, a_p3) & ~1
    local hi = math.max(a_sys + 1, a_p12 + 1, a_p3) | 1
    replay_latch_tap = sp:install_read_tap(lo, hi, "replay_latch", function(offset, data, mask)
      local e = rp[sp:read_u32(S) == 0x46463253 and sp:read_u32(S + 276) or 0] or {0, 0, 0, 0, 0}
      local w = offset & ~1
      for i = 0, 1 do
        local fn = bytes[w + i]
        local sh = i == 0 and 8 or 0
        if fn and (mask & (0xFF << sh)) ~= 0 then
          local v, m = fn(e)
          data = (data & ~(m << sh)) | ((v & m) << sh)
        end
      end
      return data
    end)
    _G.REPLAY_LATCH_TAP = replay_latch_tap
    log:write(string.format("# replay latch: in_sys $%06x in_p12 $%06x in_p3 $%06x (%s)\n", a_sys, a_p12, a_p3, src))
  else
    log:write("# replay latch: none (the ports set at each MAME frame's end)\n")
  end
end
if shell then
  local miss = {}
  for k, f in pairs(sh_in) do if not f then miss[#miss + 1] = k end end
  log:write("# shell inputs not found: " .. (#miss > 0 and table.concat(miss, " ") or "none") .. "\n")
end
local sh_step, sh_at, sh_snaps, sh_seen, sh_hold = 1, 0, 0, {}, {}
local function sh_note(m, what)
  log:write(string.format("# shell MAME frame %d (boot frame %d, game step %d, video %.2f s): %s\n",
    frame, m:read_u32(S + 276), m:read_u32(S + 154), frame / 59.637, what))
end
local function sh_snap(m, name)
  manager.machine.video:snapshot()
  sh_note(m, string.format("snap %d %s", sh_snaps, name))
  sh_snaps = sh_snaps + 1
end
local function sh_press(f, n) if f then sh_hold[#sh_hold + 1] = {f = f, n = n or 4} end end
local sh_state_names = { [0] = "idle", "select", "playing", "continue", "game over" }
local cs_names = { [0] = "off", "build", "count", "picked", "grey", "GAME OVER", "fade-out" }
-- SHELL_RUN=1|2|3: the players counting when everyone is out (see the header)
local run_n = tonumber(os.getenv("SHELL_RUN") or "1")
local shell_tail = tonumber(os.getenv("SHELL_TAIL") or "0")   -- frames more of the attract at the end (its demo)
local picks = ({ [1] = {"right2", "left1"}, [2] = {"right1", "none"}, [3] = {"right1", "none", "left1"} })[run_n]
-- SHELL_PICKS=a,b[,c]: each player's moves on the select screen instead (none, right1, right2, left1; the
-- cursors start on Haggar, Maki, Carlos: e.g. right2,right1,none puts all three on Carlos)
if os.getenv("SHELL_PICKS") then
  picks = {}
  for w in string.gmatch(os.getenv("SHELL_PICKS"), "[^,]+") do picks[#picks + 1] = w end
end
local sh_cs, sh_screen, sh_bot = -1, -1, 0x8003
local sh_title_at = nil                                  -- the boot frame the title first shows (after the story)
-- SHELL_TIMEOUT=1: everyone's going out at step 10 by the clock (kill_req bit 3: time 0 at the next step) instead of
-- by the enemies; SHELL_OUT_SNAPS=n: a snapshot every n frames from then until the continue screen (the area as
-- the players go out, for the frames before the continue in place)
local sh_timeout = os.getenv("SHELL_TIMEOUT") == "1"
local sh_out_snaps = tonumber(os.getenv("SHELL_OUT_SNAPS") or "")
local function kill(m, mask, clock)
  m:write_u16(S + 304, mask | (clock and 8 or 0))
  sh_note(m, string.format("players %x: lives 0, health 1%s", mask, clock and ", the clock out" or ""))
end
local function shell_play(m)
  -- releases first, then the held presses
  for _, k in pairs(sh_in) do if k then k:set_value(0) end end
  local keep = {}
  for _, h in ipairs(sh_hold) do
    if h.n > 0 then h.f:set_value(1); h.n = h.n - 1; keep[#keep + 1] = h end
  end
  sh_hold = keep
  if m:read_u32(S) ~= 0x46463253 then return end
  m:write_u16(S + 266, sh_bot)                          -- the bot: game pads of bot_mask, the shell's inputs from MAME
  local mode, layout = m:read_u16(S + 250), m:read_u16(S + 260)
  for k = 0, 2 do
    local st = m:read_u16(S + 254 + 2 * k)
    if sh_seen[k] ~= st >> 8 then
      sh_note(m, string.format("P%d %s (count %d), mode %d, credits %d, HUD layout %d", k + 1, sh_state_names[st >> 8] or "?",
        st & 0xFF, mode, m:read_u16(S + 252), layout))
      sh_seen[k] = st >> 8
    end
  end
  local csp = m:read_u16(S + 300)
  if (csp >> 8) ~= sh_cs then
    sh_note(m, string.format("continue screen %s (shown %x)", cs_names[csp >> 8] or "?", csp & 0xFF)); sh_cs = csp >> 8
  end
  local scr = m:read_u16(S + 302)
  if scr ~= sh_screen then
    sh_note(m, string.format("screen %d phase %d (1 title, 2 select, 3 game, 4 demo, 5 continue)", scr >> 8, scr & 0xFF)); sh_screen = scr
  end
  local ps = {}
  for k = 0, 2 do ps[k + 1] = m:read_u16(S + 254 + 2 * k) >> 8 end
  local boot = m:read_u32(S + 276)
  local t = frame - sh_at
  local cs = csp >> 8
  local function go(n) sh_step = n; sh_at = frame end
  local n = run_n == 3 and 3 or 2
  if sh_step == 1 then                                  -- CAPCOM and the story from the boot, then the title's intro
    if scr == 0x100 and not sh_title_at then sh_title_at = boot end
    boot = sh_title_at and boot - sh_title_at or -1
    if boot == 150 then sh_snap(m, "title intro: the flame 2 grows") end
    if boot == 300 then sh_snap(m, "title intro: the flames whiten, the metal 2 fades in under them") end
    if boot == 372 then sh_snap(m, "title intro: the flames die, FINAL FIGHT slides in") end
    if boot == 400 then sh_snap(m, "title intro: the bounce, the glint") end
    if boot == 480 then sh_snap(m, "title: INSERT COIN, copyright") end
    if boot == 497 then sh_snap(m, "title: INSERT COIN blinked off") end
    if scr >> 8 == 4 then go(2) end
  elseif sh_step == 2 then                              -- the demo play
    if t == 420 then sh_snap(m, "demo play (title card)") end
    if t == 900 then sh_snap(m, "demo play: INSERT COIN") end
    if t == 960 then sh_press(sh_in.coin1) end
    if t == 1000 then sh_snap(m, "coin: the title, PUSH START, CREDIT 1"); go(3) end
  elseif sh_step == 3 then                              -- the other coins, the starts, the picks
    if t == 10 then sh_press(sh_in.coin2) end
    if t == 20 and n == 3 then sh_press(sh_in.coin3) end
    if t == 50 then sh_snap(m, "title, credits") end
    if t == 60 then sh_press(sh_in.start1) end
    if t == 70 then sh_press(sh_in.start2) end
    if t == 80 and n == 3 then sh_press(sh_in.start3) end
    for k = 1, n do
      local pad = ({{sh_in.left1, sh_in.right1, sh_in.b1_1}, {sh_in.left2, sh_in.right2, sh_in.b1_2}, {sh_in.left3, sh_in.right3, sh_in.b1_3}})[k]
      local how = picks[k]
      if t == 100 + 10 * k then
        if how == "right1" or how == "right2" then sh_press(pad[2]) elseif how == "left1" then sh_press(pad[1]) end
      end
      if t == 140 + 10 * k and how == "right2" then sh_press(pad[2]) end
      if t == 200 + 10 * k then sh_press(pad[3]) end
    end
    if t == 180 then sh_snap(m, "select screen: the picks") end
    if mode == 2 then sh_note(m, "game start"); go(4) end
  elseif sh_step == 4 then                              -- play
    sh_bot = n == 3 and 0x8007 or 0x8003
    if t == 120 then sh_snap(m, "title card") end
    if t == 900 then sh_snap(m, "play"); go(run_n == 1 and 5 or 10) end
  elseif sh_step == 5 then                              -- run 1: player 3 joins, plays, is out: the panel's countdown
    if t == 10 then sh_press(sh_in.coin3) end
    if t == 40 then sh_press(sh_in.start3) end
    if t == 70 then sh_snap(m, "player 3 SELECT in its panel (3-player HUD)") end
    if t == 100 then sh_press(sh_in.b1_3) end
    if ps[3] == 2 and t > 100 then sh_bot = 0x8047; go(6) end
  elseif sh_step == 6 then
    if t == 300 then sh_snap(m, "player 3 in play"); kill(m, 4) end
    if ps[3] == 3 then go(7) end
  elseif sh_step == 7 then
    if t == 20 then sh_snap(m, "player 3 CONTINUE 10 in its panel") end
    if t == 400 then sh_snap(m, "player 3 CONTINUE in its panel later") end
    if ps[3] == 4 then go(8) end
  elseif sh_step == 8 then
    if t == 30 then sh_snap(m, "player 3 GAME OVER in its panel (240 frames)") end
    if ps[3] == 0 and t > 30 then sh_bot = 0x8003; go(9) end
  elseif sh_step == 9 then                              -- run 1: player 2 out and over first, then player 1: one counting
    if t == 30 then sh_snap(m, "player 3 out: two panels") end
    if t == 60 then sh_bot = 0x8023; kill(m, 2) end
    if ps[2] == 0 and t > 60 then go(10) end
  elseif sh_step == 10 then                             -- everyone out: the full screen with the players counting
    if t == 1 then
      local mask = 0
      for k = 1, 3 do if ps[k] == 2 then mask = mask | (1 << (k - 1)) end end
      sh_bot = 0x8000 | (mask << 4) | 7; kill(m, mask, sh_timeout)
    end
    if sh_out_snaps and cs == 0 and t % sh_out_snaps == 0 then sh_snap(m, string.format("everyone going out, %d frames after", t)) end
    if cs == 2 then go(11) end
  elseif sh_step == 11 then
    if t == 30 then sh_snap(m, "continue screen: CONTINUE 10, the heads, the waterfalls") end
    if t == 330 then sh_snap(m, "continue screen: the count at 5, the water risen") end
    if t == 360 then sh_press(sh_in.coin1) end
    if t == 390 then sh_snap(m, "continue screen: CREDIT 1") end
    if t == 400 then sh_press(sh_in.b1_1) end
    if t == 430 then sh_snap(m, "continue screen: player 1 continues, PLAYER SELECT, the relief") end
    if t == 470 then sh_press(sh_in.right1) end
    if t == 500 then sh_snap(m, "continue screen: PLAYER SELECT, another character") end
    if t == 520 then sh_press(sh_in.left1) end
    if t == 560 then sh_press(sh_in.b1_1) end
    if cs == 0 and t > 560 then sh_bot = 0x8003; go(12) end
  elseif sh_step == 12 then                             -- the area again; the others count in their panels
    if t == 70 then sh_snap(m, "after the continue: player 1 in where the players went out, the others CONTINUE 10 in their panels") end
    if t == 700 then sh_snap(m, "the others counted out: GAME OVER in their panels") end
    if t == 1000 then sh_bot = 0x8013; kill(m, 1) end
    if cs == 2 and t > 1000 then go(13) end
  elseif sh_step == 13 then                             -- player 1 alone, counted out: grey GAME OVER
    if t == 30 then sh_snap(m, "continue screen again, player 1 alone") end
    if cs == 4 and t > 30 then go(14) end
  elseif sh_step == 14 then
    if t == 60 then sh_snap(m, "count out: the grey fade") end
    if t == 200 then sh_snap(m, "GAME OVER over the grey picture") end
    if scr >> 8 == 1 then go(15) end
  elseif sh_step == 15 then
    if t == 200 then sh_snap(m, "the attract: CAPCOM and the story again") end
    if t == 260 + shell_tail then sh_note(m, "script done"); last = frame end
  end
end

-- the attract loop (SANDBOX_PLAY=attract)
local at_coin = tonumber(os.getenv("ATTRACT_COIN") or "")
local at_snap = { [380] = "CAPCOM fades in", [450] = "CAPCOM", [495] = "CAPCOM's glint",
  [800] = "A: Final Fight's ending", [1004] = "B: the photo in colour", [1120] = "B: the photo turning sepia",
  [1300] = "B: story text 1 rises", [1400] = "B: the fire fades in (opaque in front of the photo)",
  [1700] = "B: text over the photo and the fire", [2100] = "B: the end of text 1",
  [2412] = "C: lightning (a flash)", [2860] = "D: the gang over the green bands", [3300] = "D: story text 2",
  [3800] = "E: Haggar on the phone", [4008] = "E: Maki's circle opening (sprite step)", [4300] = "E: Maki speaks (orange)",
  [5000] = "E: Haggar answers (blue), mouths", [5870] = "F: Haggar and Maki slide in", [6100] = "F: Maki's line (FF2's blue)",
  [6432] = "F: the eyes ignite (opaque flame sprites)", [6540] = "F: the picture faded, the flames stay",
  [6600] = "F: the flames meet", [6611] = "F: the story's last frame (the flames at the title's place)" }
local at_scene, at_scr, at_loop, at_done = -1, -1, 0, false
local at_scr_at, at_load_sum, at_load_n, at_load_max, at_drop0, at_drop1 = 0, 0, 0, 0, nil, 0
local at_seen = {}
local at_names = { [0] = "CAPCOM", "A", "B", "C", "D", "E", "F" }
local function attract_play(m)
  for _, k in pairs(sh_in) do if k then k:set_value(0) end end
  local keep = {}
  for _, h in ipairs(sh_hold) do
    if h.n > 0 then h.f:set_value(1); h.n = h.n - 1; keep[#keep + 1] = h end
  end
  sh_hold = keep
  if m:read_u32(S) ~= 0x46463253 then return end
  local boot = m:read_u32(S + 276)
  local scr, fi, scene = m:read_u16(S + 302), m:read_u16(S + 306), m:read_u16(S + 308)
  if scr ~= at_scr then
    sh_note(m, string.format("attract screen %d phase %d (1 title: phase 0 its intro, 1 steady, 2 fade, 5 the story; 2 select, 4 demo); credits %d",
      scr >> 8, scr & 0xFF, m:read_u16(S + 252)))
    if scr == 0x105 then at_loop = at_loop + 1; at_seen = {} end
    at_scr = scr; at_scr_at = frame
  end
  if fi ~= 0 then
    if scene ~= at_scene then
      sh_note(m, string.format("attract story scene %s from FF2 frame %d (story frame %d)", at_names[scene] or "?", fi, fi - 368))
      at_scene = scene
    end
    if at_loop == 1 then
      local l = m:read_u16(S + 16)
      at_load_sum = at_load_sum + l; at_load_n = at_load_n + 1
      if l > at_load_max then at_load_max = l end
      if not at_drop0 then at_drop0 = m:read_u32(S + 24) end
      at_drop1 = m:read_u32(S + 24)
    end
    if at_snap[fi] and not at_seen[fi] and at_loop <= 1 then sh_snap(m, string.format("FF2 frame %d: %s", fi, at_snap[fi])); at_seen[fi] = true end
    if at_loop >= 2 and fi >= 700 and not at_done then
      sh_snap(m, "CAPCOM and the story again (A)"); at_done = true
      sh_note(m, string.format("attract story: %d frames, load avg %.1f max %d per mille, dropped %d during it",
        at_load_n, at_load_sum / math.max(1, at_load_n), at_load_max, at_drop1 - (at_drop0 or 0)))
      sh_note(m, "script done"); last = frame + 2
    end
  else
    at_scene = -1
    local t = frame - at_scr_at
    if scr == 0x100 and t == 1 then sh_snap(m, "title: its first frame (FF2 6612), the flames go on") end
    if scr == 0x100 and t == 60 then sh_snap(m, "title: the flame 2 grows (after the story's flames)") end
    if scr == 0x100 and t == 300 then sh_snap(m, "title: the flames whiten, the metal 2") end
    if scr == 0x100 and t == 400 then sh_snap(m, "title: FINAL FIGHT, the glint") end
    if scr == 0x101 and t == 30 then sh_snap(m, m:read_u16(S + 252) == 0 and "title: INSERT COIN" or "title: steady") end
    if scr == 0x403 and t == 600 then sh_snap(m, "demo play") end
  end
  if at_coin then
    if boot == at_coin then sh_note(m, "Start with no credit"); sh_press(sh_in.start1) end
    if boot == at_coin + 20 then sh_snap(m, string.format("Start with no credit: ignored (FF2 frame %d)", fi)) end
    if boot == at_coin + 40 then sh_note(m, "coin"); sh_press(sh_in.coin1) end
    if boot == at_coin + 100 then sh_snap(m, "coin: the steady title, PUSH START, CREDIT 1") end
    if boot == at_coin + 130 then sh_note(m, "Start"); sh_press(sh_in.start1) end
    if boot == at_coin + 230 then sh_snap(m, "Start: the select screen") end
    if boot == at_coin + 250 then sh_note(m, "script done"); last = frame + 2 end
  end
end

emu.register_frame_done(function()
  if latch_hist or scroll_log then LATCH_T0 = manager.machine.time:as_double() end
  frame = frame + 1
  local m = manager.machine.devices[":maincpu"].spaces["program"]
  if prof then   -- the frame's area while it plays (phase 0), for PROF_AREAS
    prof.frame(frame, m:read_u32(S) == 0x46463253 and m:read_u16(S + 62) == 0 and m:read_u16(S + 60) or nil)
  end
  if svc_a and (frame == svc_a or frame == svc_b + 1) then
    board.service(frame == svc_a)
    log:write(string.format("# service MAME frame %d: test switch %s\n", frame, frame == svc_a and "held" or "released"))
  end
  if svc_a and frame >= svc_a - 1 and frame <= svc_b + 2 then
    log:write(string.format("# service MAME frame %d: $800018 reads %04x\n", frame, m:read_u16(0x800018)))
  end
  if m:read_u32(S) == 0x46463253 and m:read_u16(S + 268) ~= dips_seen then
    dips_seen = m:read_u16(S + 268)
    log:write(string.format("# dips MAME frame %d: Stats.dips %04x (lives %d, free play %d, infinite time %d, friendly fire %d, continue %d)\n",
      frame, dips_seen, dips_seen & 15, (dips_seen >> 4) & 1, (dips_seen >> 5) & 1, (dips_seen >> 6) & 1, (dips_seen >> 7) & 1))
  end
  -- input script
  for p = 1, 2 do
    local hold = m:read_u16(S + (p == 1 and 100 or 120))
    if hold ~= 0 and hold_was[p] == 0 then
      log:write(string.format("# MAME frame %d (game frame %d, video %.2f s): player %d holds $%04x (state %04x)\n",
        frame, m:read_u32(S + 4), frame / 59.637, p, hold, m:read_u16(S + (p == 1 and 98 or 118))))
      if not grabbed_at[p] then grabbed_at[p] = frame end
    end
    hold_was[p] = hold
  end
  if not boss_seen and m:read_u32(S + 138) > 0 then
    boss_seen = true
    log:write(string.format("# MAME frame %d (game frame %d, video %.2f s): the boss (type $0A) is active\n",
      frame, m:read_u32(S + 4), frame / 59.637))
  end
  if shell then
    shell_play(m)
  elseif attract then
    attract_play(m)
  elseif bot then
    if replay then
      replay_set(m:read_u32(S) == 0x46463253 and m:read_u32(S + 276) or 0)
    else
      for _, k in ipairs(pads) do for _, f in pairs(k) do f:set_value(0) end end
      if b2 then b2:set_value(0) end
    end
    local area, phase, lives, boss = m:read_u16(S + 60), m:read_u16(S + 62), m:read_u16(S + 158), m:read_u16(S + 160)
    local function note(what)
      log:write(string.format("# MAME frame %d (game frame %d, game step %d, video %.2f s): %s\n",
        frame, m:read_u32(S + 4), m:read_u32(S + 154), frame / 59.637, what))
    end
    if m:read_u32(S) == 0x46463253 and m:read_u32(S + 4) > 30 then
      if area ~= bot_area or phase ~= bot_phase then
        note(string.format("area %d phase %d (0 play, 1 clear, 2 fade-out, 3 fade-in, 4 title, 5 stopped)", area, phase))
        bot_area, bot_phase = area, phase
      end
      local lives3 = m:read_u16(S + 240) == 3 and m:read_u16(S + 248) or -1
      if lives ~= bot_lives or lives3 ~= bot_lives3 then
        note(string.format("lives P1 %x P2 %x", lives >> 8, lives & 0xFF) ..
          (lives3 >= 0 and string.format(" P3 %x", lives3) or ""))
        bot_lives, bot_lives3 = lives, lives3
      end
      if boss ~= bot_boss then
        if bot_boss == 0xFFFF then note(string.format("the boss is in, health %d", boss))
        elseif boss == 0 then note("the boss's health is 0 (defeated)")
        elseif boss == 0xFFFF then note("the boss is gone") end
        bot_boss = boss
      end
    end
  elseif hunt then
    m:write_u16(S + 226, 1)   -- the sandbox fills the nearest-enemy offsets only when asked
    for p = 1, 2 do
      local k = pads[p]
      local dx, dy = s16(m:read_u16(S + 126 + 4 * p)), s16(m:read_u16(S + 128 + 4 * p))
      local go = frame > 60
      if dx == 0x7FFF then
        set(k.right, go and frame % 240 < 200); set(k.left, false); set(k.up, false); set(k.down, false)
        set(k.b1, go and frame % 240 >= 200 and frame % 16 < 2)
      else
        local far = math.abs(dx) > 36
        set(k.right, go and dx > (far and 0 or 24) and (far or frame % 16 == 15))
        set(k.left, go and dx < (far and 0 or -24) and (far or frame % 16 == 15))
        set(k.up, go and dy < -3); set(k.down, go and dy > 3)
        set(k.b1, go and not far and math.abs(dy) <= 6 and frame % 16 < 2)
      end
    end
    if b2 then b2:set_value(0) end
  elseif grab then
    local t1 = grabbed_at[1] and frame - grabbed_at[1] or -1
    local t2 = grabbed_at[2] and frame - grabbed_at[2] or -1
    if right then right:set_value((frame > 60 and not grabbed_at[1]) and 1 or 0) end
    if left then left:set_value(0) end
    if b1 then b1:set_value((t1 >= 90 and t1 < 240 and t1 % 20 < 2) and 1 or 0) end
    if b2 then b2:set_value(0) end
    if right2 then right2:set_value((frame > 60 and not grabbed_at[2]) and 1 or 0) end
    if b1_2 then b1_2:set_value((t2 >= 90 and t2 < 240 and t2 % 20 < 2) and 1 or 0) end
    if right3 then right3:set_value(frame > 60 and 1 or 0) end
  elseif long then
    -- 4 s cycles: 2.5 s walking right, 1.5 s punching
    local c = frame % 240
    if right then right:set_value((frame > 60 and c < 150) and 1 or 0) end
    if left then left:set_value(0) end
    if b1 then b1:set_value((frame > 60 and c >= 150 and frame % 16 < 2) and 1 or 0) end
    if b2 then b2:set_value(0) end
    -- player 2 the same, half a cycle later (FF2's camera waits for the trailing player)
    local c2 = (frame + 120) % 240
    if right2 then right2:set_value((frame > 60 and c2 < 150) and 1 or 0) end
    if b1_2 then b1_2:set_value((frame > 60 and c2 >= 150 and frame % 16 < 2) and 1 or 0) end
    -- player 3 (a -DPLAYERS=3 build) a quarter cycle after player 1
    local c3 = (frame + 60) % 240
    if right3 then right3:set_value((frame > 60 and c3 < 150) and 1 or 0) end
    if b1_3 then b1_3:set_value((frame > 60 and c3 >= 150 and frame % 16 < 2) and 1 or 0) end
  else
    if right then right:set_value((frame > 60 and frame < 200) and 1 or 0) end
    if left then left:set_value((frame > 700 and frame < 800) and 1 or 0) end
    if b1 then b1:set_value((frame >= 200 and frame < 650 and frame % 16 < 2) and 1 or 0) end
    if b2 then b2:set_value((frame >= 660 and frame < 664) and 1 or 0) end
  end
  if input_log and m:read_u32(S) == 0x46463253 then input_log_to(m, m:read_u32(S + 276) - 2) end
  if pres_log and m:read_u32(S) == 0x46463253 then pres_log_to(m, m:read_u32(S + 276) - 2) end
  if pres_log and m:read_u32(S) == 0x46463253 then                 -- each rise of Stats.pres_bad: "# pres_bad_at boot count"
    local pb = m:read_u16(S + 290)
    if pb ~= pres_bad_last then
      log:write(string.format("# pres_bad_at %d %d\n", m:read_u32(S + 276), pb)); pres_bad_last = pb
    end
  end
  if dump_at and m:read_u32(S) == 0x46463253 and m:read_u32(S + 276) > dump_at then   -- DUMP_BOOT / DUMP_RANGES
    for a, n in string.gmatch(os.getenv("DUMP_RANGES") or "", "(%x+):(%d+)") do
      local t = {}
      for i = 0, tonumber(n) - 1 do t[#t + 1] = string.format("%02x", m:read_u8(tonumber(a, 16) + i)) end
      log:write(string.format("# dump boot %d %s: %s\n", m:read_u32(S + 276) - 1, a, table.concat(t, " ")))
    end
    dump_at = dump_at + 1
    if dump_at > dump_to then dump_at = nil end
  end
  if overlay_log and m:read_u32(S) == 0x46463253 then   -- OVERLAY_LOG: scroll1's playfield cells as drawn
    local boot, area = m:read_u32(S + 276) - 1, m:read_u16(S + 60)
    local full = frame % 8 == 0
    for r = 8, 27 do
      for c = 8, 55 do
        if full or overlay_go[r * 64 + c] then
        local a = 0x900000 + (r + c * 32) * 4
        local v = m:read_u16(a) * 65536 + m:read_u16(a + 2)
        local k = r * 64 + c
        if overlay_cells[k] ~= v then
          overlay_cells[k] = v
          overlay_log:write(string.format("%d\t%d\t%d\t%d\t%04x\t%04x\n", boot, area, r, c, v >> 16, v & 0xFFFF))
        end
        end
      end
    end
    overlay_log:flush()                      -- the run may end without the script's own exit
  end
  if snap_boot_n < #snap_boot and m:read_u32(S) == 0x46463253 and m:read_u32(S + 276) > snap_boot[snap_boot_n + 1] then
    snap_boot_n = snap_boot_n + 1
    manager.machine.video:snapshot()
    log:write(string.format("# snapboot %d %d (MAME frame %d)\n", snap_boot_n - 1, snap_boot[snap_boot_n], frame))
  end
  if os.getenv("SANDBOX_CHECK") then   -- -DCHECK_HASH builds: the running hash by game frame (ring at $FFFA00)
    local cf = m:read_u32(S + 150)
    if m:read_u32(S) == 0x46463253 and cf < 0x10000000 then
      for f = check_last + 1, cf - 2 do
        log:write(string.format("check\t%d\t%08x\n", f, m:read_u32(0xFFFA00 + 4 * (f % 64))))
        check_last = f
      end
    end
  end
  if os.getenv("LAYER_LOG") and m:read_u32(S) == 0x46463253 then   -- LAYER_LOG=1: each change of the layers' colour state
    local ls = m:read_u16(S + 288)
    if ls ~= layer_seen then
      log:write(string.format("layer\t%d\t%d\t%d\t%d\n", frame, m:read_u16(S + 60), m:read_u16(S + 52), ls))
      layer_seen = ls
    end
  end
  if load_log then   -- LOAD_LOG=n: every sandbox frame whose load reached n per mille
    local f = m:read_u32(S + 4)
    if f ~= load_seen and m:read_u32(S) == 0x46463253 then
      local l = m:read_u16(S + 16)
      if l >= load_log then
        log:write(string.format("load\t%d\t%d\t%d\t%d\t%d\n", frame, f - 1, l, m:read_u16(S + 60), m:read_u16(S + 62)))
      end
      load_seen = f
    end
  end
  if frame % 30 == 0 or want[frame] then
    local f = m:read_u32(S + 4)
    local avg = f > 30 and m:read_u32(S + 20) / (f - 30) or 0
    log:write(string.format("%d\t%08x\t%d\t%d\t%d\t%.1f\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%08x\t%d\t%02x\t%d\t%d\t%04x\t%04x\t%d\t%d\t%d\t%d\t%d\t%04x\t%04x\t%d\t%08x\t%04x\t%d\t%d\t%d\t%04x\t%04x\n",
      frame, m:read_u32(S), f, m:read_u16(S + 16), m:read_u16(S + 18), avg, m:read_u32(S + 24),
      m:read_u16(S + 28), m:read_u16(S + 30), m:read_u16(S + 32), m:read_u16(S + 34),
      m:read_u16(S + 36), m:read_u16(S + 38), m:read_u16(S + 40), m:read_u32(S + 42),
      m:read_u16(S + 46), m:read_u16(S + 48), m:read_u16(S + 50),
      m:read_u16(S + 52), m:read_u16(S + 54), m:read_u16(S + 56), m:read_u16(S + 58),
      m:read_u16(S + 60), m:read_u16(S + 62), m:read_u16(S + 94), m:read_u16(S + 96),
      m:read_u16(S + 98), m:read_u16(S + 100), m:read_u32(S + 102), m:read_u32(S + 106), m:read_u16(S + 110),
      m:read_u16(S + 112), m:read_u16(S + 114), m:read_u16(S + 116), m:read_u16(S + 118), m:read_u16(S + 120)):sub(1, -2) ..
      string.format("\t%d\t%04x\t%d\t%d\t%d\t%d\t%d\t%d\t%04x\t%x\n", m:read_u32(S + 154), m:read_u16(S + 158), m:read_u16(S + 160),
        m:read_u16(S + 162), m:read_u16(S + 164), m:read_u16(S + 240), m:read_u16(S + 242), m:read_u16(S + 244),
        m:read_u16(S + 246), m:read_u16(S + 248)))
    log:flush()
  end
  if want[frame] then manager.machine.video:snapshot() end
  -- FAULT_AT=<boot frame>: a test of crt0's restart: once the build has run that boot frame, an ILLEGAL instruction
  -- ($4AFC) is put at $FFFE00 and the CPU sent there (vector 4); the log gets "# fault forced at MAME frame n"
  if FAULT_AT and not FAULT_DONE and m:read_u32(S) == 0x46463253 and m:read_u32(S + 276) >= FAULT_AT then
    FAULT_DONE = true
    m:write_u16(0xFFFE00, 0x4AFC)
    local st = manager.machine.devices[":maincpu"].state
    local pc = st["PC"] or st["GENPC"] or st["CURPC"]
    pc.value = 0xFFFE00
    log:write(string.format("# fault forced at MAME frame %d (boot frame %d)\n", frame, m:read_u32(S + 276)))
  end
  if frame >= last then
    if m:read_u16(0xFFFF00) ~= 0 then   -- crt0's fault record: vector, PC, access address
      log:write(string.format("# FAULT vector %d at PC %06x, address %08x, restarts %d\n", m:read_u16(0xFFFF00), m:read_u32(0xFFFF02),
        m:read_u32(0xFFFF06), m:read_u16(0xFFFF0A)))
    end
    log:write(string.format("# missing over the run: %d object frames (last key %08x, slot %04x); graphics addresses not converted: %d; palette ids not mapped: %d\n",
      m:read_u32(S + 102), m:read_u32(S + 106), m:read_u16(S + 110), m:read_u16(S + 112), m:read_u16(S + 114)))
    log:write(string.format("# held objects: %d frames with one, %d of them with every held object drawn\n",
      m:read_u32(S + 122), m:read_u32(S + 126)))
    log:write(string.format("# boss (type $0A): %d frames active, %d of them drawn\n", m:read_u32(S + 138), m:read_u32(S + 142)))
    for a = 0, 2 do
      local n = m:read_u32(S + 76 + 4 * a)
      log:write(string.format("# area %d: %d frames, load avg %.1f max %d (per mille)\n", a, n,
        n > 0 and m:read_u32(S + 64 + 4 * a) / n or 0, m:read_u16(S + 88 + 2 * a)))
    end
    log:write(string.format("# load max %d per mille at sandbox frame %d (MAME frame about %d)\n", m:read_u16(S + 18),
      m:read_u32(S + 228), m:read_u32(S + 228) + frame - m:read_u32(S + 4)))
    log:write(string.format("# block copies drawn %d, without a patch %d; parts culled piece by piece %d\n",
      m:read_u16(S + 236), m:read_u16(S + 238), m:read_u32(S + 232)))
    local names = { "play", "clear", "fade-out", "fade-in", "title", "stopped" }
    for ph = 0, 5 do
      local n = m:read_u32(S + 190 + 4 * ph)
      if n > 0 then
        log:write(string.format("# phase %s: %d frames, load avg %.1f max %d (per mille)\n", names[ph + 1], n,
          m:read_u32(S + 166 + 4 * ph) / n, m:read_u16(S + 214 + 2 * ph)))
      end
    end
    if m:read_u16(S + 296) ~= 0 then
      log:write(string.format("# demo play: world_digest %08x, %s the recording's\n", m:read_u32(S + 292),
        m:read_u16(S + 296) == 1 and "equal to" or "DIFFERENT from"))
    end
    log:write(string.format("# continue screens shown %d\n", m:read_u16(S + 298)))
    if input_log then input_log_to(m, m:read_u32(S + 276) - 1); input_log:close() end
    if pres_log then
      pres_log_to(m, m:read_u32(S + 276) - 1); pres_log:close()
      log:write(string.format("# pres_bad %d\n", m:read_u16(S + 290)))
    end
    if prof then local ok, e = pcall(prof.report); if not ok then log:write("# profile report failed: " .. tostring(e) .. "\n") end end
    if overlay_log then overlay_log:close() end
    if latch_hist then
      local ks, out_win = {}, 0
      for v in pairs(latch_hist) do ks[#ks + 1] = v end
      table.sort(ks)
      for _, v in ipairs(ks) do
        log:write(string.format("# latch line %d: %d\n", v, latch_hist[v]))
        if v < 240 or v >= 260 then out_win = out_win + latch_hist[v] end
      end
      log:write(string.format("# latch writes outside lines 240-259: %d%s\n", out_win, LATCH_ERR and (" (" .. LATCH_ERR .. ")") or ""))
    end
    if base_seen then
      local ks = {}
      for k in pairs(base_seen) do ks[#ks + 1] = k end
      table.sort(ks)
      for _, k in ipairs(ks) do log:write(string.format("# base %s: %d\n", k, base_seen[k])) end
    end
    log:close(); manager.machine:exit()
  end
end)
