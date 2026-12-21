-- tools/m5/drv_check.lua on the game's own 68000 program with the DIP banks pinned by
-- tools/mame/board.lua (SANDBOX_DSW, required; FF,FF,DF is Demo Sounds off), so the attract sends
-- only its power-on $F0 and the latch carries M5_CMDS alone.
local here = debug.getinfo(1, "S").source:sub(2):match("^(.*)/[^/]*$")
if not os.getenv("SANDBOX_DSW") then
  -- board.lua reads SANDBOX_DSW from the environment; without it every switch is Off (Demo Sounds On)
  error("set SANDBOX_DSW (FF,FF,DF: Demo Sounds off)")
end
BOARD = dofile(here .. "/../mame/board.lua")
dofile(here .. "/drv_check.lua")
