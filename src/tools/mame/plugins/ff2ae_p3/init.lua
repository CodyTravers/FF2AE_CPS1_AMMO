-- MAME plugin: Final Fight 2 Arcade Edition's player 3 on MAME's megaman driver.
-- Active only on the megaman set holding this game's program (p3.lua M.is_ff2ae); on every other set it does
-- nothing. Then:
-- * player 3 at $800176 from MAME's Player 3 controls (p3.lua), by a read tap (zero upper byte, as ffightae's
--   port reads);
-- * the DIP banks ($80001A/C/E, switches in bits 8-15, On = 0) read every switch Off (A $FF, B $FF, C $FF), the
--   game's factory settings: MAME's DIP menu shows Mega Man's sheet, whose defaults would move a switch.
--   SANDBOX_DSW=aa,bb,cc (hex, as read) pins others. FF2AE_PLAYERS=3 sets switch C5 On (bank C bit $10 low):
--   the 3-player cabinet (Off, the factory setting, is 2: coin 3, Start 3 and player 3's pad are ignored).
-- When tools/mame/board.lua is loaded (an -autoboot_script: p3_play.lua, sandbox.lua) its taps answer and these
-- return nothing (_G.board_taps), so scripted runs drive player 3 and the DIPs as before.
local exports = {
  name = "ff2ae_p3",
  version = "1.0",
  description = "Final Fight 2 Arcade Edition: player 3 from MAME's Player 3 controls",
  license = "GPL-2.0-or-later",
  author = { name = "AMMO" } }

local plugin = exports
local p3 = require("ff2ae_p3/p3")
local reset_sub, stop_sub
local state = { taps = {} }

local function install()
  state.taps = {}
  if not p3.is_ff2ae() then return end
  local space = manager.machine.devices[":maincpu"].spaces["program"]
  local types = p3.types()
  local dsw = { 0xFF, 0xFF, 0xFF }
  local env = os.getenv("SANDBOX_DSW")
  if env then
    local i = 1
    for x in string.gmatch(env, "%x+") do if i <= 3 then dsw[i] = tonumber(x, 16) end; i = i + 1 end
  end
  if os.getenv("FF2AE_PLAYERS") == "3" then dsw[3] = dsw[3] & ~0x10 end   -- C5 On: 3 players
  state.taps.p3 = space:install_read_tap(0x800176, 0x800177, "ff2ae_p3", function(offset, data, mask)
    if _G.board_taps then return end
    return p3.byte(types)
  end)
  state.taps.dsw = space:install_read_tap(0x80001A, 0x80001F, "ff2ae_dsw", function(offset, data, mask)
    if _G.board_taps then return end
    return (dsw[((offset - 0x80001A) >> 1) + 1] << 8) | (data & 0xFF)
  end)
  _G.ff2ae_p3_taps = state.taps
  emu.print_info("ff2ae_p3: player 3 from MAME's Player 3 controls; DIP banks " ..
    string.format("A $%02X B $%02X C $%02X", dsw[1], dsw[2], dsw[3]))
end

function plugin.startplugin()
  reset_sub = emu.add_machine_reset_notifier(function()
    if not state.done then state.done = true; install() end
  end)
  stop_sub = emu.add_machine_stop_notifier(function() state.done = false; state.taps = {}; _G.ff2ae_p3_taps = nil end)
end

return exports
