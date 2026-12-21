-- Interactive play with player 3 on any set (an -autoboot_script; README "Play"):
--   mame megaman -rompath out/roms_sandbox -autoboot_script tools/mame/p3_play.lua
-- On a set without a player 3 port (megaman) board.lua's read tap on $800176 gives the game player 3's byte,
-- built here each frame from MAME's own Player 3 input settings (plugins/ff2ae_p3/p3.lua): Input Assignments
-- (general) -> Player 3 Controls (P3 Right .. P3 Button 2; both buttons: the special) and Other Controls (Coin 3,
-- 3 Players Start), MAME's defaults J / L / I / K, Right Ctrl, Right Shift, 7, 3 and the third pad. On ffightae
-- (its own :IN2 port) the same settings drive player 3 through the port and this script only pins the DIP banks.
-- The DIP banks read the factory settings (board.lua; SANDBOX_DSW=aa,bb,cc in the environment for others): MAME's
-- DIP menu does not change them while the script runs. The factory setting of the Players switch (C5 Off) is the
-- 2-player cabinet, which ignores player 3: FF2AE_PLAYERS=3 in the environment sets C5 On for three players. The ff2ae_p3 plugin does the same without this script;
-- with both, board.lua's taps answer.
local here = debug.getinfo(1, "S").source:sub(2):match("^(.*)/[^/]*$")
local board = dofile(here .. "/board.lua")
local p3 = dofile(here .. "/plugins/ff2ae_p3/p3.lua")
if board.p3_by_tap then
  local types = p3.types()
  emu.register_frame_done(function() board.p3 = p3.byte(types) end)
end
_G.p3_play_board = board
