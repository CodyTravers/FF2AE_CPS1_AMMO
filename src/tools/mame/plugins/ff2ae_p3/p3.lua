-- Player 3's byte for Final Fight 2 Arcade Edition, read from MAME's general input settings (shared by the
-- ff2ae_p3 plugin, init.lua, and tools/mame/p3_play.lua).
-- The game reads player 3 as the low byte of $800176 (CPS-B register $36, as kod / ffightae), active low:
-- right 01, left 02, down 04, up 08, button 1 10, button 2 20, coin 3 40, start 3 80. MAME's megaman driver
-- has no port there (cps1_v.cpp: no in2; the read returns $FFFF), so the byte is built from the input types
-- MAME's own "Input Assignments (general)" menu sets: Player 3 Controls (P3 Right .. P3 Button 2) and Other
-- Controls (Coin 3, 3 Players Start), with MAME's defaults (J / L / I / K, Right Ctrl, Right Shift, 7, 3, and
-- the third pad where MAME assigns one).
local M = {}

M.BITS = {
  { 0x01, "P3_JOYSTICK_RIGHT" }, { 0x02, "P3_JOYSTICK_LEFT" }, { 0x04, "P3_JOYSTICK_DOWN" },
  { 0x08, "P3_JOYSTICK_UP" }, { 0x10, "P3_BUTTON1" }, { 0x20, "P3_BUTTON2" }, { 0x40, "COIN3" }, { 0x80, "START3" },
}

-- the program's own text: tells this game's ROM set from Capcom's megaman
M.SIGNATURE = "CPS1 PORT BY AMMO"

-- each bit's input type and player (token_to_input_type: P3_* -> player index 2, COIN3 / START3 -> 0)
function M.types()
  local io = manager.machine.ioport
  local t = {}
  for _, b in ipairs(M.BITS) do
    local ty, pl = io:token_to_input_type(b[2])
    t[#t + 1] = { b[1], ty, pl, b[2] }
  end
  return t
end

-- the byte now, active low (bit cleared while its input type's assigned sequence is held)
function M.byte(types)
  local io = manager.machine.ioport
  local v = 0xFF
  for _, e in ipairs(types) do
    if io:type_pressed(e[2], e[3]) then v = v & ~e[1] end
  end
  return v
end

-- true when the running set is megaman holding this game's program (not Capcom's)
function M.is_ff2ae()
  if emu.romname() ~= "megaman" then return false end
  local cpu = manager.machine.devices[":maincpu"]
  if not cpu then return false end
  local s = cpu.spaces["program"]:read_range(0x000000, 0x17FFFF, 8)
  return s:find(M.SIGNATURE, 1, true) ~= nil
end

return M
