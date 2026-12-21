-- Check of the HBMAME ff2ae entry's own inputs (no board.lua, no plugin, no read taps):
--   hbmame ff2ae -rompath <dir holding ff2ae/> -cfg_directory <scratch> -autoboot_script tools/hbmame/p3_native_check.lua
-- * player 3 is the driver's :IN2 port (the "Input (this machine)" menu lists its fields): each of its 8 fields
--   (P3 Right .. P3 Button 2, Coin 3, 3 Players Start) is set through the field, $800176 must then read that bit
--   low in its low byte and only it (HBMAME's cps1_in2_r repeats the byte in the high byte), and its idle value
--   comes back after;
-- * the DIP banks :DSWA/B/C: each switch's name, factory default and settings are printed, the banks must read
--   $FF (every switch Off) at $80001A/C/E bits 8-15; C5 "Players" set to 3 (the factory setting, Off, is the
--   2-player cabinet, which ignores coin 3 and Start 3) must clear bit 12 of $80001E;
-- * then Coin 3 held 6 frames gives a credit (Stats + 252), 3 Players Start changes player 3's state (Stats + 258);
--   Players back to its default sets bit 12 again.
-- Prints "p3_native PASS" or "p3_native FAIL <n>" and exits.
local m = manager.machine
local space = m.devices[":maincpu"].spaces["program"]
local ports = m.ioport.ports
local S = 0xFFF800
local fails = {}
local function fail(s) fails[#fails + 1] = s; print("p3_native: " .. s) end

local P3 = { { "P3 Right", 0x01 }, { "P3 Left", 0x02 }, { "P3 Down", 0x04 }, { "P3 Up", 0x08 },
  { "P3 Button 1", 0x10 }, { "P3 Button 2", 0x20 }, { "Coin 3", 0x40 }, { "3 Players Start", 0x80 } }
local in2 = ports[":IN2"]
if not in2 then fail("no :IN2 port") end
local function field(name) return in2 and in2.fields[name] end

local function list_ports()
  print("p3_native: system " .. emu.romname() .. ", ports:")
  local tags = {}
  for tag in pairs(ports) do tags[#tags + 1] = tag end
  table.sort(tags)
  for _, tag in ipairs(tags) do
    local names = {}
    for name, f in pairs(ports[tag].fields) do names[#names + 1] = string.format("%s=%02X", name, f.mask) end
    table.sort(names)
    print(string.format("p3_native:   %s: %s", tag, table.concat(names, ", ")))
  end
  for _, e in ipairs(P3) do
    local f = field(e[1])
    if not f then fail("IN2 has no field " .. e[1])
    elseif f.mask ~= e[2] then fail(string.format("%s mask %02X, want %02X", e[1], f.mask, e[2])) end
  end
end

local function list_dips()
  for _, tag in ipairs({ ":DSWA", ":DSWB", ":DSWC" }) do
    local p = ports[tag]
    if not p then fail("no port " .. tag) else
      local fs = {}
      for name, f in pairs(p.fields) do fs[#fs + 1] = f end
      table.sort(fs, function(a, b) return a.mask < b.mask end)
      for _, f in ipairs(fs) do
        local set = {}
        for v, s in pairs(f.settings) do set[#set + 1] = { v, s } end
        table.sort(set, function(a, b) return a[1] < b[1] end)
        local t = {}
        for _, e in ipairs(set) do t[#t + 1] = string.format("%02X %s", e[1], e[2]) end
        print(string.format("p3_native:   %s %02X %-34s default %02X (%s): %s", tag, f.mask, f.name, f.defvalue,
          f.settings[f.defvalue] or "?", table.concat(t, ", ")))
        if f.defvalue ~= f.mask then fail(f.name .. " default is not every switch Off") end
      end
    end
  end
end

local frame, credits0, p3st0, players = 0
local T0 = 900
local T1 = T0 + 2 * #P3 + 2
emu.register_frame_done(function()
  frame = frame + 1
  if frame == T0 then
    list_ports()
    list_dips()
    if space:read_u32(S) ~= 0x46463253 then fail("no Stats block at $FFF800") end
    local idle = space:read_u16(0x800176)
    print(string.format("p3_native: $800176 idle $%04X; DSW $%04X $%04X $%04X; credits %d, player 3 state $%04X",
      idle, space:read_u16(0x80001A), space:read_u16(0x80001C), space:read_u16(0x80001E),
      space:read_u16(S + 252), space:read_u16(S + 258)))
    if idle & 0xFF ~= 0xFF then fail(string.format("idle read $%04X, want $xxFF", idle)) end
    for _, a in ipairs({ 0x80001A, 0x80001C, 0x80001E }) do
      if space:read_u16(a) >> 8 ~= 0xFF then fail(string.format("$%06X not every switch Off", a)) end
    end
  end
  local i = (frame - T0) // 2 + 1
  if frame >= T0 and frame < T0 + 2 * #P3 then
    local e, f = P3[i], field(P3[i][1])
    if f then
      if (frame - T0) % 2 == 0 then f:set_value(1) else
        local v = space:read_u16(0x800176)
        f:clear_value()
        local want = 0xFF & ~e[2]
        print(string.format("p3_native: %-16s held -> $800176 $%04X (low byte want $%02X)", e[1], v, want))
        if v & 0xFF ~= want then fail(e[1] .. " read wrong") end
      end
    end
  elseif frame == T0 + 2 * #P3 then
    players = ports[":DSWC"] and ports[":DSWC"].fields["Players"]
    if not players then fail("no DSWC field Players") else players.user_value = 0x00 end
  elseif frame == T1 then
    local w = space:read_u16(0x80001E)
    print(string.format("p3_native: Players set to %s -> $80001E $%04X", players and players.settings[0] or "?", w))
    if w & 0x1000 ~= 0 then fail("Players 3 did not clear $80001E bit 12") end
    if space:read_u16(0x800176) & 0xFF ~= 0xFF then fail("idle not restored") end
    credits0, p3st0 = space:read_u16(S + 252), space:read_u16(S + 258)
    field("Coin 3"):set_value(1)
  elseif frame == T1 + 6 then
    field("Coin 3"):clear_value()
  elseif frame == T1 + 60 then
    local c = space:read_u16(S + 252)
    print(string.format("p3_native: after Coin 3: credits %d (before %d)", c, credits0))
    if c ~= credits0 + 1 then fail("Coin 3 gave no credit") end
    field("3 Players Start"):set_value(1)
  elseif frame == T1 + 66 then
    field("3 Players Start"):clear_value()
  elseif frame == T1 + 180 then
    local st = space:read_u16(S + 258)
    print(string.format("p3_native: after 3 Players Start: player 3 state $%04X (before $%04X), credits %d, mode %d",
      st, p3st0, space:read_u16(S + 252), space:read_u16(S + 250)))
    if st == p3st0 then fail("3 Players Start: player 3 did not join") end
    if players then players.user_value = players.defvalue end
  elseif frame == T1 + 182 then
    local w = space:read_u16(0x80001E)
    print(string.format("p3_native: Players back to %s -> $80001E $%04X", players and players.settings[0x10] or "?", w))
    if w & 0x1000 == 0 then fail("Players 2 (the default) did not set $80001E bit 12") end
    print(#fails == 0 and "p3_native PASS" or ("p3_native FAIL " .. #fails))
    m:exit()
  end
end)
