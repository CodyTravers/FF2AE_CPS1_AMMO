-- Scripted FF2 session for AI recordings.
--
-- Menus: Start through the title; PLAYERS=2 picks "2P START" (Down, Start).
-- Character select: in 1P mode P1 moves right once (Maki); in 2P mode P1 keeps
-- Haggar and P2 keeps its default, Maki. Confirm with Start + B + Y. After PLAY_FROM input polls a seeded bot plays each
-- player (BOT_SEED): it walks right toward the action, wanders in depth,
-- attacks in bursts, jumps now and then and sometimes stands still so the
-- enemies get to decide and attack.
--
-- Records (from TRACE_FIRST to LAST frame):
--   calls.txt : every thug AI call, as tools/capture/capture_ai_calls.lua
--   shots/    : a screenshot every SHOT_EVERY frames
--   states.tsv: per frame, (slot, state, sub) of every active thug-AI object
-- Work RAM is read by offset (emu.memType.snesWorkRam). Two-player runs need a
-- controller on Mesen's port 2: run with XDG_CONFIG_HOME pointing at a private
-- copy of the Mesen config (see README); never edit the user's own settings.
local out = os.getenv("CAP_OUT")
local players = tonumber(os.getenv("PLAYERS") or "1")
local seed = tonumber(os.getenv("BOT_SEED") or "1")
local first = tonumber(os.getenv("TRACE_FIRST") or "960")
local last = tonumber(os.getenv("LAST") or "6000")
local shot_every = tonumber(os.getenv("SHOT_EVERY") or "60")
local play_from = tonumber(os.getenv("PLAY_FROM") or "1000")
-- save-state chaining past Mesen's ~100 s test-runner limit:
-- SAVE_AT/SAVE_FILE write a state at that frame; LOAD_FILE resumes from one
-- (the bot then plays from the first input poll).
local save_at = tonumber(os.getenv("SAVE_AT") or "0")
local save_file = os.getenv("SAVE_FILE")
local load_file = os.getenv("LOAD_FILE")
local W = emu.memType.snesWorkRam
-- KEEP_ALIVE=1: each frame, active players' health (+6D) is set back to their
-- maximum (+6B) and the stage time ($D864) to 99, so a bot session can reach
-- the end of a stage. Only the players' health and the clock change; enemy
-- logic runs as it would.
local keep_alive = os.getenv("KEEP_ALIVE") == "1"
local keep_armed = os.getenv("KEEP_ARMED") == "1"
-- The refill runs at the end of the PPU frame, which can fall inside the game's
-- frame logic (a long frame); while a recorded call (CALL_ENTRY) is open it
-- waits for that call's exit, so no recorded call sees health change under it.
local call_open, refill_due = false, false
-- CHAIN_REFILL=1: refill as the later-stage chain had it (captures/record_stages_chain.sh: its
-- recorder of $80:DAD5 had no exits, so its call stayed open and the refill waited from the first
-- game frame on): no refill once $80:DAD5 has run while recording. A replay of the chain with
-- another recorder then plays the chain's game.
local chain_refill, refill_held = os.getenv("CHAIN_REFILL") == "1", false
local function refill()
  if refill_held then return end
  for _, b in ipairs({ 0x1000, 0x10B8 }) do
    if emu.read(b, W) & 0x80 ~= 0 and emu.read(b + 0x6D, W) | (emu.read(b + 0x6E, W) << 8) ~= 0 then
      emu.write(b + 0x6D, emu.read(b + 0x6B, W), W)
      emu.write(b + 0x6E, emu.read(b + 0x6C, W), W)
    end
    -- KEEP_ARMED=1 (with KEEP_ALIVE): a player holding a weapon is kept invulnerable (+0A back to 8 below 4; it
    -- counts down every other frame), so enemies' hits do not make it drop the weapon (its swings reach enemies)
    if keep_armed and emu.read(b, W) & 0x80 ~= 0 and emu.read(b + 0xB1, W) < 0x80 and emu.read(b + 0x0A, W) < 4 then
      emu.write(b + 0x0A, 8, W)
    end
  end
  emu.write(0xD864, 0x99, W)
end
-- optional video dumps for background/sprite extraction (stitch_bg.py, rip_sprites.py)
local dump_every = tonumber(os.getenv("DUMP_EVERY") or "0")
local dump_from = tonumber(os.getenv("DUMP_FROM") or "0")
local dump_to = tonumber(os.getenv("DUMP_TO") or "0")
os.execute("mkdir -p '" .. out .. "/shots'")
if dump_every > 0 then os.execute("mkdir -p '" .. out .. "/video'") end

-- small deterministic generator for the bot (independent of the game's)
local rs = seed
local function brand(n)
  rs = (rs * 1103515245 + 12345) % 2147483648
  return math.floor(rs / 65536) % n
end

-- per-player bot state
local bot = { {}, {} }
-- BOT_HUNT=1: while an enemy is fighting (+65 >= 3, health left), the bot
-- mostly walks to the nearest one on either side, lines up its depth and
-- attacks (stuck waves end); otherwise as below. Off by default, so older
-- runs replay the same.
local hunt = os.getenv("BOT_HUNT") == "1"
-- BOT_HUNT_ANY=1: any enemy with health is hunted, also one whose +65 is below 3 (the final boss
-- after its leap back keeps +65 at 2)
local hunt_any = os.getenv("BOT_HUNT_ANY") == "1"
local function w16(a) return emu.read(a, W) | (emu.read(a + 1, W) << 8) end
local function nearest_enemy(k)
  local pb = 0x1000 + k * 0xB8
  local px, py = w16(pb + 0x11), w16(pb + 0x15)
  local best, bx, by
  for i = 0, 13 do
    local b = 0x1170 + i * 0xB7
    if emu.read(b, W) & 0x80 ~= 0 and (hunt_any or emu.read(b + 0x65, W) >= 3) and w16(b + 0x6D) ~= 0 then
      local dx, dy = w16(b + 0x11) - px, w16(b + 0x15) - py
      if dx > 32767 then dx = dx - 65536 elseif dx < -32767 then dx = dx + 65536 end
      local d = math.abs(dx) + math.abs(dy)
      if not best or d < best then best, bx, by = d, dx, dy end
    end
  end
  return best, bx, by
end
-- BOT_KNIFE=1: player 1 plays for knives (FF2 item 0) instead of the bot below:
-- with a knife held it lines up with the nearest fighting enemy (or faces right)
-- and throws (KNIFE_AIM below); a knife lying on the ground (type $15 sub-type 0, settled) it
-- walks onto and picks up; a container (types $12, $14) it walks up to and
-- breaks, pressing no direction while it hits (a direction pressed on the
-- break frame turns the drop into points, $82:FB3B); otherwise it hunts.
-- KNIFE_SEARCH=1 (with KNIFE_SAVE): when a container that can drop a knife
-- appears a save state is taken; player 1 walks up to it and its first hit is
-- delayed by 0, 1, 2 ... frames (the state reloaded each time) until the
-- container drops a knife; once that has settled the state is saved to
-- KNIFE_SAVE, its frame number to KNIFE_SAVE.frame, and the run stops. While
-- searching, SAVE_AT and LAST wait. Only the hit's timing changes, by input.
local knife = os.getenv("BOT_KNIFE") == "1"
local knife_search = os.getenv("KNIFE_SEARCH") == "1"
local knife_save = os.getenv("KNIFE_SAVE")
-- KNIFE_AIM: near (default: throw when lined up with the nearest enemy), far
-- (only from 96 px or more), now (throw at once), hold (keep it and stand)
local knife_aim = os.getenv("KNIFE_AIM") or "near"
local knife_swing = os.getenv("KNIFE_SWING") == "1"
local kn = { skip = {}, stuck = 0, log = os.getenv("KNIFE_LOG") and io.open(os.getenv("KNIFE_LOG"), "w"), t = 0, delay = 0, placed = false, wait = 0, snap = nil, want_snap = false,
             want_reload = false, found = false, done = false, tries = 0 }
local function slot_list()
  local t = {}
  for i = 0, 13 do
    local b = 0x1170 + i * 0xB7
    if emu.read(b, W) & 0x80 ~= 0 then
      t[#t + 1] = { b = b, type = emu.read(b + 3, W), sub = emu.read(b + 4, W), state = emu.read(b + 5, W),
                    x = w16(b + 0x11), y = w16(b + 0x15), mode = emu.read(b + 0x65, W) }
    end
  end
  return t
end
local function sdiff(a, b)
  local d = a - b
  if d > 32767 then d = d - 65536 elseif d < -32767 then d = d + 65536 end
  return d
end
-- containers that can drop a knife: sub-type 0, or drop rows ($82:FABB) 9, 12-15
-- KNIFE_ITEMS (hex list, default 0): the items (FF2 sub-types) the bot picks up,
-- and the fixed-item containers it breaks, e.g. 1,2 (weapons) or 5 (food)
-- KNIFE_REACH=n: walk to an item across first, then in depth, and try the pickup
-- within n px of depth (items can lie deeper than the players can walk); a
-- container it cannot get to within 3 s is left alone
local knife_reach = tonumber(os.getenv("KNIFE_REACH") or "")
local want_item = {}
for a in string.gmatch(os.getenv("KNIFE_ITEMS") or "0", "%x+") do want_item[tonumber(a, 16)] = true end
local function knife_drop(sub)
  if sub < 0x20 then return want_item[sub] == true end
  local r = sub & 0x0F
  return want_item[0] == true and (r == 9 or r >= 12)
end
local function knife_pad(k)
  local pb = 0x1000 + k * 0xB8
  local px, py = w16(pb + 0x11), w16(pb + 0x15)
  local pad = {}
  kn.t = kn.t + 1
  local pulse = kn.t % 8 < 2
  local objs = slot_list()
  local held = emu.read(pb + 0xB1, W)
  if knife_swing and (held == 1 or held == 2) then
    -- KNIFE_SWING=1: a club held: onto the nearest fighting enemy's line, 20-34 px from it (walking into
    -- an enemy grabs it), facing it, and swing; enemies off screen (the players cannot follow) are left
    local cam, d, dx, dy = w16(0xAB3D)
    for i = 0, 13 do                                  -- the nearest fighting enemy on screen
      local b = 0x1170 + i * 0xB7
      local ex = w16(b + 0x11)
      if emu.read(b, W) & 0x80 ~= 0 and emu.read(b + 0x65, W) >= 3 and w16(b + 0x6D) ~= 0
         and ex - cam >= 24 and ex - cam <= 232 then
        local ddx, ddy = sdiff(ex, px), sdiff(w16(b + 0x15), py)
        if not d or math.abs(ddx) + math.abs(ddy) < d then d, dx, dy = math.abs(ddx) + math.abs(ddy), ddx, ddy end
      end
    end
    if not d then return pad end
    if dy > 3 then pad.down = true elseif dy < -3 then pad.up = true end
    if math.abs(dx) > 34 then pad[dx > 0 and "right" or "left"] = true
    elseif math.abs(dx) < 20 then pad[dx > 0 and "left" or "right"] = true
    elseif math.abs(dy) <= 3 and pulse then
      local facing = emu.read(pb + 0x0E, W)
      if (dx > 0) == (facing ~= 0) then pad[dx > 0 and "right" or "left"] = true else pad.y = true end
    end
    return pad
  end
  if held == 0 then
    if knife_aim == "hold" then return pad end
    if knife_aim == "now" then
      if pulse then pad.y = true end
      return pad
    end
    local d, dx, dy = nearest_enemy(k)
    if d then
      local far = knife_aim == "far"
      if dy > 3 then pad.down = true elseif dy < -3 then pad.up = true
      elseif far and math.abs(dx) < 96 then pad[dx > 0 and "left" or "right"] = true
      elseif pulse then pad[dx > 0 and "right" or "left"] = true; pad.y = true end
    elseif pulse then pad.y = true end
    return pad
  end
  for _, o in ipairs(objs) do
    if o.type == 0x15 and want_item[o.sub] and o.mode == 1 then
      local dx, dy = sdiff(o.x, px), sdiff(o.y, py)
      if knife_reach then
        -- across first, then in depth; pick up within knife_reach in depth
        if math.abs(dx) > 4 then pad[dx > 0 and "right" or "left"] = true
        elseif dy > knife_reach then pad.down = true elseif dy < -knife_reach then pad.up = true end
        if math.abs(dx) <= 8 and math.abs(dy) <= knife_reach and pulse then pad = { y = true } end
        return pad
      end
      if math.abs(dx) > 4 then pad[dx > 0 and "right" or "left"] = true end
      if dy > 2 then pad.down = true elseif dy < -2 then pad.up = true end
      if math.abs(dx) <= 8 and math.abs(dy) <= 4 and pulse then pad = { y = true } end
      return pad
    end
  end
  for _, o in ipairs(objs) do
    if ((o.type == 0x12 and o.state == 0) or (o.type == 0x14 and o.state == 2)) and knife_drop(o.sub) and not kn.skip[o.b] then
      if knife_search and not kn.found then
        if not kn.snap then kn.want_snap = true; return pad end
      end
      local ox, dy = sdiff(o.x, px), sdiff(o.y, py)
      local dx = 0
      if not knife_search then kn.wait = kn.t end
      if math.abs(ox) > 40 then dx = ox - (ox > 0 and 32 or -32) elseif math.abs(ox) < 20 then dx = ox > 0 and -8 or 8 end
      if dx ~= 0 or math.abs(dy) > 2 then
        kn.at = nil
        if dx ~= 0 then pad[dx > 0 and "right" or "left"] = true end
        if dy > 2 then pad.down = true elseif dy < -2 then pad.up = true end
        if knife_reach then
          -- out of reach (deeper than the floor or blocked): give up on it after 3 s
          kn.stuck = (kn.stuck_on == o.b) and kn.stuck + 1 or 0
          kn.stuck_on = o.b
          if kn.stuck > 180 then kn.skip[o.b] = true end
        end
        return pad
      end
      local fa = emu.read(pb + 0x0E, W)
      if (ox > 0 and fa ~= 0) or (ox < 0 and fa == 0) then
        kn.at = nil
        pad[ox > 0 and "right" or "left"] = true
        return pad
      end
      -- in place: the first hit after `delay` frames (KNIFE_SEARCH), then every 8
      kn.at = kn.at or kn.wait
      local t = kn.wait - kn.at - (knife_search and kn.delay or 0)
      if t >= 0 and t % 8 < 2 then pad.y = true end
      return pad
    end
  end
  kn.at = nil
  return nil
end
-- KNIFE_SEARCH: after the save state, watch each try's drop
local function knife_watch()
  if not (knife_search and kn.snap) or kn.done then return end
  kn.wait = kn.wait + 1
  local dropped, knife_seen, box = false, false, false
  for _, o in ipairs(slot_list()) do
    if o.type == 0x15 and o.state < 6 then
      dropped = true
      if o.sub == 0 then knife_seen = true end
    end
    if o.type == 0x15 and o.sub == 0 and o.mode == 1 and kn.found then kn.done = true end
    if ((o.type == 0x12 and o.state == 0) or (o.type == 0x14 and o.state == 2)) and knife_drop(o.sub) then box = true end
  end
  if knife_seen then kn.found = true end
  if kn.found then return end
  if not box then kn.gone = (kn.gone or 0) + 1 else kn.gone = 0 end
  if kn.log and (kn.wait % 20 == 0 or kn.gone == 1) then
    local t = {}
    for _, o in ipairs(slot_list()) do t[#t + 1] = string.format("%02x/%02x/%02x@%04x,%04x", o.type, o.sub, o.state, o.x, o.y) end
    kn.log:write(string.format("  %d w%d p1 %04x,%04x st %02x %s\n", emu.getState().frameCount, kn.wait,
      w16(0x1011), w16(0x1015), emu.read(0x1005, W), table.concat(t, " ")))
  end
  if dropped or kn.gone > 60 or kn.wait > kn.delay + 1200 then
    if kn.log then kn.log:write(string.format("knife search: try %d delay %d: %s\n", kn.tries, kn.delay,
      dropped and "another drop" or kn.gone > 60 and "no drop" or "timeout")) kn.log:flush() end
    kn.tries = kn.tries + 1
    kn.delay = kn.delay + 1
    kn.gone = 0
    kn.want_reload = true
  end
end

-- BOT_THROW=1: a player holding an enemy (+05 = $1C) throws it: the stick forward (+0E: 1 = left)
-- with Y, pressed together every 8 frames (FF2's hold: Y with a direction held is a throw, Y alone
-- a knee). Off by default, so older runs replay the same.
local throw = os.getenv("BOT_THROW") == "1"
-- BOT_SECTION=1: with no enemy to hunt, in a vertical scroll section ($AB4F 3 / 7 down, 4 / 8 up)
-- the bot walks that way (a step left or right now and then), so the camera follows it
local section_walk = os.getenv("BOT_SECTION") == "1"
local vertical = { [3] = "down", [4] = "up", [7] = "down", [8] = "up" }
local function bot_pad(b, k)
  if throw and emu.read(0x1005 + k * 0xB8, W) == 0x1C then
    b.hold = (b.hold or 0) + 1
    local pad = {}
    if b.hold % 8 >= 4 and b.hold % 8 < 6 then
      pad[emu.read(0x100E + k * 0xB8, W) == 1 and "left" or "right"] = true
      pad.y = true
    end
    return pad
  end
  b.hold = 0
  if hunt and (b.mode == nil or b.mode == "hunt" or b.left <= 0) then
    local d, dx, dy = nearest_enemy(k)
    if d and (b.mode == "hunt" or brand(10) < 7) then
      if b.mode ~= "hunt" then b.mode = "hunt"; b.left = 60 + brand(120) end
      b.left = b.left - 1
      local pad = {}
      if math.abs(dx) > 36 then pad[dx > 0 and "right" or "left"] = true
      elseif b.left % 10 < 2 then pad[dx > 0 and "right" or "left"] = true end
      if dy > 4 then pad.down = true elseif dy < -4 then pad.up = true end
      if math.abs(dx) <= 48 and math.abs(dy) <= 8 and b.left % 8 < 2 then pad.y = true end
      return pad
    end
    if b.mode == "hunt" then b.mode = nil end
  end
  if section_walk and vertical[emu.read(0xAB4F, W)] then
    b.t = (b.t or 0) + 1
    local pad = {}
    pad[vertical[emu.read(0xAB4F, W)]] = true
    local q = (b.t // 40) % 6
    if q == 2 then pad.right = true elseif q == 5 then pad.left = true end
    return pad
  end
  if not b.mode or b.left <= 0 then
    local r = brand(100)
    if r < 35 then b.mode = "walk" elseif r < 60 then b.mode = "fight"
    elseif r < 75 then b.mode = "wander" elseif r < 90 then b.mode = "idle" else b.mode = "jump" end
    b.left = 20 + brand(90)
    b.vert = ({ "up", "down", nil })[brand(3) + 1]
    b.face = brand(4) == 0 and "left" or "right"
  end
  b.left = b.left - 1
  local pad = {}
  if b.mode == "walk" then
    pad.right = true
    if b.vert and brand(4) == 0 then pad[b.vert] = true end
  elseif b.mode == "fight" then
    if b.left % 40 < 2 then pad[b.face] = true end
    if b.left % 8 < 2 then pad.y = true end
  elseif b.mode == "wander" then
    if b.vert then pad[b.vert] = true end
    if b.left % 3 == 0 then pad[b.face] = true end
  elseif b.mode == "jump" then
    if b.left % 30 < 3 then pad.b = true end
    if b.left % 30 > 5 and b.left % 30 < 9 then pad.y = true end
    pad.right = true
  end
  return pad
end

local sel1 = tonumber(os.getenv("SELECT_P1") or "0")
local sel2 = tonumber(os.getenv("SELECT_P2") or "0")
local n = 0
local loaded = false
local want_save = false
-- Mesen only allows save states inside a main-CPU exec callback: use $00:8008,
-- which FF2 runs once per frame (frame interrupt).
emu.addMemoryCallback(function()
  if load_file and not loaded then
    local g = io.open(load_file, "rb"); local st = g:read("a"); g:close()
    emu.loadSavestate(st)
    loaded = true
  elseif kn.want_snap then
    kn.snap = emu.createSavestate(); kn.want_snap = false; kn.wait = 0
  elseif kn.want_reload then
    emu.loadSavestate(kn.snap); kn.want_reload = false; kn.wait = 0; kn.at = nil
  elseif kn.done and knife_save then
    local g = io.open(knife_save, "wb"); g:write(emu.createSavestate()); g:close()
    g = io.open(knife_save .. ".frame", "w"); g:write(emu.getState().frameCount .. "\n"); g:close()
    if kn.log then kn.log:write(string.format("knife search: knife after %d tries (delay %d), saved at frame %d\n",
      kn.tries, kn.delay, emu.getState().frameCount)) kn.log:close() end
    emu.stop(0)
  elseif want_save then
    local g = io.open(save_file, "wb"); g:write(emu.createSavestate()); g:close()
    want_save = false
  end
end, emu.callbackType.exec, 0x008008, 0x008008)
emu.addEventCallback(function()
  n = n + 1
  if load_file and loaded then n = math.max(n, play_from) end
  local p1, p2 = {}, {}
  if n > 120 and n <= 630 and (n % 90) < 6 then p1.start = true end
  if players == 2 and n >= 700 and n < 706 then p1.down = true end
  if n >= 720 and n < 726 then p1.start = true end
  if players == 1 and n >= 790 and n < 796 then p1.right = true end -- 1P: Haggar -> Maki
  -- SELECT_P1 / SELECT_P2 (2P mode): that many presses of right on the character select
  if players == 2 and n >= 760 and n < 830 then
    local j, r = (n - 760) // 12, (n - 760) % 12
    if r < 6 and j < sel1 then p1.right = true end
    if r < 6 and j < sel2 then p2.right = true end
  end
  if n >= 830 and n < 836 then p1.start = true; p1.b = true; p1.y = true end
  if players == 2 and n >= 870 and n < 876 then p2.start = true; p2.b = true; p2.y = true end
  if n >= play_from then
    p1 = knife and knife_pad(0) or bot_pad(bot[1], 0)
    if players == 2 then p2 = bot_pad(bot[2], 1) end
  end
  -- BOT_PAUSE_UNTIL (a global a poke wrapper may set): both pads empty until that frame
  if BOT_PAUSE_UNTIL and emu.getState().frameCount < BOT_PAUSE_UNTIL then p1, p2 = {}, {} end
  emu.setInput(p1, 0)
  -- this Mesen build routes setInput(input, 1, 1) to joypad 2; (input, 1) lands on joypad 1
  if players == 2 then emu.setInput(p2, 1, 1) end
end, emu.eventType.inputPolled)

local function hex(from, size)
  local t = {}
  for a = 0, size - 1 do t[#t + 1] = string.format("%02x", emu.read(from + a, W)) end
  return table.concat(t)
end
local GLOBALS = { {0xAB39, 2}, {0x202B, 1}, {0x202D, 2}, {0x2030, 2}, {0xAB4F, 1},
                  {0xAB3D, 2}, {0xAB41, 2}, {0xADC8, 1}, {0xD739, 1} }
local function globals()
  local t = {}
  for _, g in ipairs(GLOBALS) do t[#t + 1] = hex(g[1], g[2]) end
  return table.concat(t)
end

-- optional execution coverage (EXEC_COVER=1): count every executed address
local cover = {}
local covering = false
-- EXEC_COVER=2 also samples the direct page (the current object's slot) on the
-- first 8 executions of each address
local dsamples = {}
local cover_mode = os.getenv("EXEC_COVER")
-- EXEC_COVER=3: like tools/capture/trace_exec.lua, the processor status (M/X
-- register sizes), emulation flag, direct page and data bank at each address's
-- first execution, for the disassembler: exec.tsv (EXEC_LO/EXEC_HI, hex, limit
-- the range; default banks $80-$83)
local pstate = {}
if cover_mode == "3" then
  local lo = tonumber(os.getenv("EXEC_LO") or "800000", 16)
  local hi = tonumber(os.getenv("EXEC_HI") or "83FFFF", 16)
  emu.addMemoryCallback(function(addr)
    if not covering then return end
    local c = cover[addr]
    if c then cover[addr] = c + 1; return end
    cover[addr] = 1
    local s = emu.getState()
    pstate[addr] = string.format("%d\t%d\t%04x\t%02x", s["cpu.ps"] or -1, s["cpu.emulationMode"] and 1 or 0,
      s["cpu.d"] or 0, s["cpu.dbr"] or 0)
  end, emu.callbackType.exec, lo, hi)
end
if cover_mode == "1" or cover_mode == "2" then
  emu.addMemoryCallback(function(addr)
    if not covering then return end
    local c = (cover[addr] or 0) + 1
    cover[addr] = c
    if cover_mode == "2" and c <= 8 then
      local d = emu.getState()["cpu.d"]
      local t = dsamples[addr]
      if not t then t = {}; dsamples[addr] = t end
      t[d] = true
    end
  end, emu.callbackType.exec, 0x800000, 0xBFFFFF)
end

-- Generic call recorder (CALL_ENTRY set): for every execution of CALL_ENTRY
-- (hex CPU address) writes "C frame pc D A X Y <slot hex> <globals hex>"; at the
-- first execution of any CALL_EXITS address (hex list, e.g. the routine's RTL)
-- writes "P <slot hex> <globals hex>". The slot is CALL_SLOT bytes (hex,
-- default B8) from the direct page at entry; CALL_GLOBALS lists work-RAM ranges
-- as addr:len (hex) pairs. Output: calls_<entry>.txt
-- CALL_ENTRY may list several entries (hex, comma-separated): each records into the first's file
local call_entries = {}
for a in string.gmatch(os.getenv("CALL_ENTRY") or "", "%x+") do call_entries[#call_entries + 1] = tonumber(a, 16) end
local call_entry = call_entries[1]
local call_slot = tonumber(os.getenv("CALL_SLOT") or "B8", 16)
local call_globals = {}
for a, l in string.gmatch(os.getenv("CALL_GLOBALS") or "", "(%x+):(%x+)") do
  call_globals[#call_globals + 1] = { tonumber(a, 16), tonumber(l, 16) }
end

local tracing = false
local f = io.open(out .. "/calls.txt", "w")
local st = io.open(out .. "/states.tsv", "w")
st:write("frame\tslot\tstate\tsub\tstep\n")
local open, slot = false, 0
local seen_this_frame = {}

emu.addMemoryCallback(function()
  if not tracing then return end
  local s = emu.getState()
  slot = s["cpu.d"]
  f:write(string.format("C %d %04x %s %s %s %s\n", s.frameCount, slot, hex(slot, 0xB7),
    hex(0x1000, 0xB8), hex(0x10B8, 0xB8), globals()))
  st:write(string.format("%d\t%04x\t%d\t%d\t%d\n", s.frameCount, slot,
    emu.read(slot + 5, W), emu.read(slot + 6, W), emu.read(slot + 7, W)))
  open = true
end, emu.callbackType.exec, 0x818AF0, 0x818AF0)

emu.addMemoryCallback(function()
  if not (tracing and open) then return end
  local s = emu.getState()
  local p = emu.read(0x202D, W) | (emu.read(0x202E, W) << 8)
  f:write(string.format("M %02x %s %04x %02x\n", s["cpu.a"] & 0xFF, hex(slot + 0x0F, 8), p,
    emu.read(p + 3, W)))
end, emu.callbackType.exec, 0x81875B, 0x81875B)

-- CALL_WRAM_EVERY=n: also dump all 128 KiB of work RAM every n frames while
-- recording (wram_<frame>.bin), e.g. for stage collision maps
local wram_every = tonumber(os.getenv("CALL_WRAM_EVERY") or "0")
-- CALL_MULTI=entry:exit/exit,... records several routines in one run, each into its own
-- calls_<entry>.txt with the same slot size, globals and hooks (CALL_ENTRY / CALL_EXITS add one more)
local open_calls = 0
local function recorder(call_entry, exits)
  local cf = io.open(string.format("%s/calls_%06x.txt", out, call_entry), "w")
  -- first line: what was recorded, so a check knows which calls it can compare
  cf:write(string.format("# entry %06x globals %s hooks %s\n", call_entry, os.getenv("CALL_GLOBALS") or "",
    os.getenv("CALL_HOOKS") or ""))
  local copen, cbase = false, 0
  local function gl()
    local t = {}
    for _, g in ipairs(call_globals) do t[#t + 1] = hex(g[1], g[2]) end
    return table.concat(t)
  end
  local entries = (call_entry == call_entries[1]) and call_entries or { call_entry }
  for _, ce in ipairs(entries) do      -- CALL_ENTRY may list several entries (one file)
    emu.addMemoryCallback(function()
      if not tracing then return end
      local s = emu.getState()
      cbase = s["cpu.d"]
      cf:write(string.format("C %d %06x %04x %04x %04x %04x %s %s\n", s.frameCount, ce, cbase,
        s["cpu.a"] & 0xFFFF, s["cpu.x"] & 0xFFFF, s["cpu.y"] & 0xFFFF, hex(cbase, call_slot), gl()))
      if not copen then open_calls = open_calls + 1 end
      copen = true
      call_open = true
    end, emu.callbackType.exec, ce, ce)
  end
  -- CALL_HOOKS: hex list of routines called from inside the recorded routine;
  -- each call while one is open writes "H pc D A X Y <$AD80-$ADAF hex>"
  for a in string.gmatch(os.getenv("CALL_HOOKS") or "", "%x+") do
    local hk = tonumber(a, 16)
    emu.addMemoryCallback(function()
      if not (tracing and copen) then return end
      local s = emu.getState()
      cf:write(string.format("H %06x %04x %04x %04x %04x %s\n", hk, s["cpu.d"], s["cpu.a"] & 0xFFFF,
        s["cpu.x"] & 0xFFFF, s["cpu.y"] & 0xFFFF, hex(0xAD80, 0x30)))
    end, emu.callbackType.exec, hk, hk)
  end
  for a in string.gmatch(exits, "%x+") do
    local ex = tonumber(a, 16)
    emu.addMemoryCallback(function()
      if not (tracing and copen) then return end
      cf:write(string.format("P %s %s\n", hex(cbase, call_slot), gl()))
      copen = false
      open_calls = open_calls - 1
      call_open = open_calls > 0
      if not call_open and refill_due then refill(); refill_due = false end
    end, emu.callbackType.exec, ex, ex)
  end
end
if call_entry then recorder(call_entry, os.getenv("CALL_EXITS") or "") end
for e, x in string.gmatch(os.getenv("CALL_MULTI") or "", "(%x+):([%x/]+)") do recorder(tonumber(e, 16), x) end

if chain_refill then
  emu.addMemoryCallback(function() if tracing then refill_held = true end end, emu.callbackType.exec, 0x80DAD5, 0x80DAD5)
end

-- WATCH_WRITES=addr:len,... (hex work-RAM offsets): every write there while
-- recording, "W frame addr value pc" in watch.txt (pc: the instruction after the
-- store); WATCH_EXEC=pc,... (hex CPU addresses): "X frame pc A X Y" at each
-- execution, to place the writes
local watch_w, watch_x = os.getenv("WATCH_WRITES"), os.getenv("WATCH_EXEC")
if watch_w or watch_x then
  local wf = io.open(out .. "/watch.txt", "w")
  for a, l in string.gmatch(watch_w or "", "(%x+):(%x+)") do
    local lo = tonumber(a, 16)
    emu.addMemoryCallback(function(addr, value)
      if not tracing then return end
      local s = emu.getState()
      wf:write(string.format("W %d %04x %02x %02x%04x\n", s.frameCount, addr, value, s["cpu.k"] or 0, s["cpu.pc"] or 0))
    end, emu.callbackType.write, lo, lo + tonumber(l, 16) - 1, emu.cpuType.snes, W)
  end
  for a in string.gmatch(watch_x or "", "%x+") do
    local xpc = tonumber(a, 16)
    emu.addMemoryCallback(function()
      if not tracing then return end
      local s = emu.getState()
      wf:write(string.format("X %d %06x %04x %04x %04x\n", s.frameCount, xpc, s["cpu.a"] & 0xFFFF,
        s["cpu.x"] & 0xFFFF, s["cpu.y"] & 0xFFFF))
    end, emu.callbackType.exec, xpc, xpc)
  end
  emu.addEventCallback(function() wf:flush() end, emu.eventType.endFrame)
end

local function post()
  if not (tracing and open) then return end
  f:write(string.format("P %s %s\n", hex(slot, 0xB7), globals()))
  open = false
end
emu.addMemoryCallback(post, emu.callbackType.exec, 0x818B0C, 0x818B0C)
emu.addMemoryCallback(post, emu.callbackType.exec, 0x818AFC, 0x818AFC)

local vregs
if dump_every > 0 then
  vregs = io.open(out .. "/video/regs.tsv", "w")
  vregs:write("frame\tbgMode\tmainLayers\tsubLayers")
  for l = 0, 2 do
    vregs:write(string.format("\tbg%d_hs\tbg%d_vs\tbg%d_map\tbg%d_chr\tbg%d_dw\tbg%d_dh", l, l, l, l, l, l))
  end
  vregs:write("\toamBase\toamOffset\toamMode\tsection\n")
end
local function vdump(name, memType, size)
  local t = {}
  for a = 0, size - 1 do t[a + 1] = string.char(emu.read(a, memType)) end
  local g = io.open(name, "wb"); g:write(table.concat(t)); g:close()
end

emu.addEventCallback(function()
  local fr = emu.getState().frameCount
  if keep_alive and fr >= play_from then
    if call_open then refill_due = true else refill() end
  end
  local searching = kn.snap and not kn.done
  if save_file and save_at > 0 and fr == save_at and not searching then want_save = true end
  if dump_every > 0 and fr >= dump_from and fr < dump_to and fr % dump_every == 0 then
    local s = emu.getState()
    local p = string.format("%s/video/f%05d", out, fr)
    vdump(p .. ".vram", emu.memType.snesVideoRam, 65536)
    vdump(p .. ".cgram", emu.memType.snesCgRam, 512)
    vdump(p .. ".oam", emu.memType.snesSpriteRam, 544)
    vdump(p .. ".wram8k", emu.memType.snesWorkRam, 8192)   -- the object area (palette votes)
    vregs:write(string.format("%d\t%s\t%s\t%s", fr, tostring(s["ppu.bgMode"]),
      tostring(s["ppu.mainScreenLayers"]), tostring(s["ppu.subScreenLayers"])))
    for l = 0, 2 do
      local k = "ppu.layers[" .. l .. "]."
      vregs:write(string.format("\t%s\t%s\t%s\t%s\t%s\t%s", tostring(s[k .. "hscroll"]),
        tostring(s[k .. "vscroll"]), tostring(s[k .. "tilemapAddress"]), tostring(s[k .. "chrAddress"]),
        tostring(s[k .. "doubleWidth"]), tostring(s[k .. "doubleHeight"])))
    end
    vregs:write(string.format("\t%s\t%s\t%s\t%d\n", tostring(s["ppu.oamBaseAddress"]),
      tostring(s["ppu.oamAddressOffset"]), tostring(s["ppu.oamMode"]), emu.read(0xAB4F, W)))
    vregs:flush()
  end
  if knife then knife_watch() end
  tracing = (fr >= first and fr < last)
  covering = tracing
  if wram_every > 0 and tracing and (fr - first) % wram_every == 0 then
    local t = {}
    for a = 0, 131071 do t[a + 1] = string.char(emu.read(a, W)) end
    local g = io.open(string.format("%s/wram_%06d.bin", out, fr), "wb"); g:write(table.concat(t)); g:close()
  end
  if fr % shot_every == 0 and fr >= 600 then
    local g = io.open(string.format("%s/shots/f%06d.png", out, fr), "wb")
    g:write(emu.takeScreenshot()); g:close()
  end
  if fr >= last and not searching then
    f:close(); st:close()
    if next(cover) then
      local keys = {}
      for a in pairs(cover) do keys[#keys + 1] = a end
      table.sort(keys)
      if cover_mode == "3" then
        local g = io.open(out .. "/exec.tsv", "w")
        g:write("addr\tcount\tp\temu\td\tdbr\n")
        for _, a in ipairs(keys) do g:write(string.format("%06x\t%d\t%s\n", a, cover[a], pstate[a])) end
        g:close()
      end
      local g = io.open(out .. "/cover.tsv", "w")
      g:write("addr\tcount\tdirect_pages\n")
      for _, a in ipairs(keys) do
        local ds = {}
        for d in pairs(dsamples[a] or {}) do ds[#ds + 1] = string.format("%04x", d) end
        g:write(string.format("%06x\t%d\t%s\n", a, cover[a], table.concat(ds, ",")))
      end
      g:close()
    end
    emu.stop(0)
  end
end, emu.eventType.endFrame)
