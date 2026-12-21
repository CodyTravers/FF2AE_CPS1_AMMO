-- MAME plugin: Final Fight 2 Arcade Edition on MAME's megaman driver (the game is built in Mega Man: The Power
-- Battle's ROM layout). Active only on the megaman set holding this game's program (the signature below); on every
-- other set, Capcom's megaman included, it installs nothing. Then three read taps on the 68000's program space:
-- * $800176 (CPS-B-21 register $36): player 3, active low in the low byte (right 01, left 02, down 04, up 08,
--   button 1 10, button 2 20, coin 3 40, start 3 80), upper byte zero as ffightae's IN2 reads. megaman's CPS-B
--   configuration has no in2 (the read returns $FFFF) and its ports have no player 3 fields, so the byte is built
--   from MAME's general input types (Input Settings -> Input Assignments (general): Player 3 Controls P3 Up / Down /
--   Left / Right, P3 Button 1 / 2; Other Controls Coin 3, 3 Players Start) through ioport:type_pressed, with MAME's
--   default assignments for them.
-- * $80001A / $80001C / $80001E: DIP banks A, B, C (the switches in bits 8-15, On = 0). Each switch reads Off ($FF
--   per bank: the game's factory settings) except the switches of a megaman DIP field whose setting differs from
--   the driver's default (a change in MAME's DIP menu): those read as the port has them. megaman's own defaults
--   (bank B $FE) would otherwise move a difficulty switch. SANDBOX_DSW=aa,bb,cc (hex, as read) replaces $FF.
--   FF2AE_PLAYERS=3 sets switch C5 On (bank C bit $10 low): the 3-player cabinet (Off, the factory setting, is 2).
-- * $800018 bit 14: the test switch. megaman's Service input is momentary; here each press of it (MAME's Service
--   key, F2 by default) flips a latch, and the bit reads the latch (low = on), as a cabinet's toggle switch.
-- When tools/mame/board.lua runs (an -autoboot_script) its own taps answer and these return nothing.
local exports = {
  name = "ff2ae",
  version = "1.0",
  description = "Final Fight 2 Arcade Edition on MAME's megaman: player 3, factory DIP switches, test switch toggle",
  license = "GPL-2.0-or-later",
  author = { name = "AMMO" } }

local plugin = exports

-- the program's own text: tells this game's ROM set from Capcom's megaman
local SIGNATURE = "CPS1 PORT BY AMMO"
local P3_BITS = {
  { 0x01, "P3_JOYSTICK_RIGHT" }, { 0x02, "P3_JOYSTICK_LEFT" }, { 0x04, "P3_JOYSTICK_DOWN" },
  { 0x08, "P3_JOYSTICK_UP" }, { 0x10, "P3_BUTTON1" }, { 0x20, "P3_BUTTON2" }, { 0x40, "COIN3" }, { 0x80, "START3" },
}
local DSW_PORTS = { ":DSWA", ":DSWB", ":DSWC" }

-- state.inject: a byte ANDed into player 3's byte (0xFF = none), for scripted checks
local state = { taps = {}, inject = 0xFF, test = false, service_held = false }
local subs = {}

local function is_ff2ae()
  if emu.romname() ~= "megaman" then return false end
  local cpu = manager.machine.devices[":maincpu"]
  if not cpu then return false end
  local s = cpu.spaces["program"]:read_range(0x000000, 0x17FFFF, 8)
  return s:find(SIGNATURE, 1, true) ~= nil
end

local function input_types()
  local io = manager.machine.ioport
  local t = {}
  for _, b in ipairs(P3_BITS) do
    local ty, pl = io:token_to_input_type(b[2])
    t[#t + 1] = { mask = b[1], type = ty, player = pl, token = b[2] }
  end
  return t
end

local function p3_byte()
  local io = manager.machine.ioport
  local v = 0xFF
  for _, e in ipairs(state.types) do
    if io:type_pressed(e.type, e.player) then v = v & ~e.mask end
  end
  return v & state.inject
end

-- each DIP bank's fields: mask and default value, in the port's bits 0-7
local function dip_fields()
  local ports = manager.machine.ioport.ports
  local banks = {}
  for i, tag in ipairs(DSW_PORTS) do
    banks[i] = {}
    local p = ports[tag]
    if p then
      for _, f in pairs(p.fields) do banks[i][#banks[i] + 1] = { mask = f.mask & 0xFF, def = f.defvalue & 0xFF } end
    end
  end
  return banks
end

local function dip_byte(i, port_byte)
  local v = state.dsw[i]
  for _, f in ipairs(state.banks[i]) do
    local cur = port_byte & f.mask
    if cur ~= f.def then v = (v & ~f.mask) | cur end
  end
  return v
end

local function poll_service()
  local held = manager.machine.ioport:type_pressed(state.service_type, 0)
  if held and not state.service_held then state.test = not state.test end
  state.service_held = held
end

local function install()
  state.taps = {}
  state.active = false
  if not is_ff2ae() then return end
  local space = manager.machine.devices[":maincpu"].spaces["program"]
  state.types = input_types()
  state.service_type = manager.machine.ioport:token_to_input_type("SERVICE")
  state.banks = dip_fields()
  state.dsw = { 0xFF, 0xFF, 0xFF }
  local env = os.getenv("SANDBOX_DSW")
  if env then
    local i = 1
    for x in string.gmatch(env, "%x+") do if i <= 3 then state.dsw[i] = tonumber(x, 16) end; i = i + 1 end
  end
  if os.getenv("FF2AE_PLAYERS") == "3" then state.dsw[3] = state.dsw[3] & ~0x10 end   -- C5 On: 3 players
  state.taps.p3 = space:install_read_tap(0x800176, 0x800177, "ff2ae_p3", function(offset, data, mask)
    if _G.board_taps then return end
    return p3_byte()
  end)
  state.taps.dsw = space:install_read_tap(0x80001A, 0x80001F, "ff2ae_dsw", function(offset, data, mask)
    if _G.board_taps then return end
    local i = ((offset - 0x80001A) >> 1) + 1
    return (dip_byte(i, (data >> 8) & 0xFF) << 8) | (data & 0xFF)
  end)
  state.taps.test = space:install_read_tap(0x800018, 0x800019, "ff2ae_test", function(offset, data, mask)
    if _G.board_taps then return end
    if state.test then return data & ~0x4000 end
    return data | 0x4000
  end)
  state.active = true
  _G.ff2ae_plugin = state
  emu.print_info(string.format("ff2ae: player 3 from MAME's Player 3 controls; DIP banks A $%02X B $%02X C $%02X " ..
    "unless changed in the DIP menu; test switch toggles", state.dsw[1], state.dsw[2], state.dsw[3]))
end

local function frame()
  if state.active then poll_service() end
end

function plugin.startplugin()
  subs.reset = emu.add_machine_reset_notifier(function()
    if not state.done then state.done = true; install() end
  end)
  subs.stop = emu.add_machine_stop_notifier(function()
    state.done = false; state.active = false; state.taps = {}; state.test = false; _G.ff2ae_plugin = nil
  end)
  if emu.add_machine_frame_notifier then
    subs.frame = emu.add_machine_frame_notifier(frame)
  else
    emu.register_frame_done(frame)
  end
end

return exports
