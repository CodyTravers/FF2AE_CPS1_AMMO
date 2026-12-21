-- The board's inputs for the sandbox's MAME scripts (sandbox.lua, p3_play.lua), the same on
-- every set (ffightae, megaman):
-- * Player 3 at $800176 (CPS-B-21 register $36, game/arcade/hw_inputs.h). ffightae's CPS-B
--   config reads it from its :IN2 port (P3 Right .. Button 2, Coin 3, 3 Players Start, bits
--   0-7); megaman's config has no in2, so MAME returns $FFFF there. A read tap on $800176 then
--   supplies the player 3 byte with a zero upper byte (as ffightae's port reads), built from shim
--   fields with ffightae's names and set_value / clear_value, active low. The tap is installed
--   when the set has no :IN2 port, or on any set with P3_TAP=1.
-- * The DIP banks ($80001A/C/E, the switches in bits 8-15, On = 0) pinned by a read tap to every
--   switch Off (A $FF, B $FF, C $FF), which the game reads as the factory settings (1 coin 1
--   credit, Difficulty 1 Normal, Difficulty 2 Normal, extra life 100k, 2 lives, Demo Sounds On,
--   Allow Continue Yes; game/arcade/shell.c dsw_factory), since megaman's own defaults (B $FE)
--   would move a difficulty switch. SANDBOX_DSW=aa,bb,cc (hex, the bytes as read, On = 0) pins
--   others; dip_set changes the pinned bytes by setting name (Lives).
-- * Switch C5 (Players, bank C bit $10): Off, as pinned, is the 2-player cabinet (the game takes
--   coin 3, Start 3 and player 3's pad as released). FF2AE_PLAYERS=3 sets it On, the 3-player
--   cabinet (as the ff2ae plugin's FF2AE_PLAYERS); FF2AE_PLAYERS=2 leaves it Off. Unset, a replay
--   (SANDBOX_PLAY=replay) whose recording presses coin 3 or Start 3 sets it On: a 3-player game.
-- * The test switch (IN0 bit 6, $800018 bit 14): ffightae's "Service Mode" is a toggle, megaman's
--   a momentary button; service(on) holds it by a read tap on $800018 on either set (installed
--   at the first call only).
-- The taps are kept in the returned table (and in _G) for the whole run: a tap object that Lua
-- collects removes its tap.
local M = {}
local space = manager.machine.devices[":maincpu"].spaces["program"]
local ports = manager.machine.ioport.ports

M.set = emu.romname()
M.p3_by_tap = ports[":IN2"] == nil or os.getenv("P3_TAP") == "1"
M.p3 = 0xFF                                        -- player 3's byte, active low
M.taps = {}

local P3_BITS = { ["P3 Right"] = 0x01, ["P3 Left"] = 0x02, ["P3 Down"] = 0x04, ["P3 Up"] = 0x08,
  ["P3 Button 1"] = 0x10, ["P3 Button 2"] = 0x20, ["Coin 3"] = 0x40, ["3 Players Start"] = 0x80 }
local shims = {}
local function shim(name, bit)
  local s = { name = name, mask = bit }
  function s:set_value(v) if v ~= 0 then M.p3 = M.p3 & ~bit else M.p3 = M.p3 | bit end end
  function s:clear_value() M.p3 = M.p3 | bit end
  return s
end
if M.p3_by_tap then
  for n, b in pairs(P3_BITS) do shims[n] = shim(n, b) end
  M.taps.p3 = space:install_read_tap(0x800176, 0x800177, "board_p3", function(offset, data, mask) return M.p3 end)
end

-- a field by name: the shims for player 3 when the tap drives it, else the set's own port fields
function M.field(name)
  if shims[name] then return shims[name] end
  for _, port in pairs(ports) do
    for k, f in pairs(port.fields) do
      if k == name and not (M.p3_by_tap and port.tag == ":IN2") then return f end
    end
  end
  return nil
end

M.dsw = { 0xFF, 0xFF, 0xFF }
if os.getenv("SANDBOX_DSW") then
  local i = 1
  for x in string.gmatch(os.getenv("SANDBOX_DSW"), "%x+") do M.dsw[i] = tonumber(x, 16); i = i + 1 end
end
M.players = os.getenv("FF2AE_PLAYERS")
if not M.players and os.getenv("SANDBOX_PLAY") == "replay" and os.getenv("REPLAY") then
  for line in io.lines(os.getenv("REPLAY")) do
    local c, s = line:match("^%d+\t(%d+)\t(%d+)\t")
    if c and ((tonumber(c) & 4) ~= 0 or (tonumber(s) & 4) ~= 0) then M.players = "3"; break end
  end
end
if M.players == "3" then M.dsw[3] = M.dsw[3] & ~0x10 end    -- C5 On: the 3-player cabinet
M.taps.dsw = space:install_read_tap(0x80001A, 0x80001F, "board_dsw", function(offset, data, mask)
  return (M.dsw[((offset - 0x80001A) >> 1) + 1] << 8) | (data & 0xFF)
end)

-- DIP settings by name: bank, mask, value (the bits as read; Lives, C1-2, is Final Fight's)
local DIPS = { Lives = { 3, 0x03, { ["1"] = 0x00, ["2"] = 0x03, ["3"] = 0x02, ["4"] = 0x01 } } }
function M.dip_set(name, setting)
  local d = DIPS[name]
  local v = d and d[3][setting]
  if not v then return false end
  M.dsw[d[1]] = (M.dsw[d[1]] & ~d[2]) | v
  return true
end

M.test = false
function M.service(on)
  M.test = on
  if not M.taps.sys then
    M.taps.sys = space:install_read_tap(0x800018, 0x800019, "board_test", function(offset, data, mask)
      if M.test then return data & ~0x4000 end
    end)
  end
end

_G.board_taps = M.taps
return M
