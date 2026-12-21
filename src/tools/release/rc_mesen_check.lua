-- Mesen 2 test-runner check of the pack's SNES launcher: 600 frames emulated, then stop code 42.
--   "Play FF2 SNES.sh" --testRunner --timeout=120 <absolute path of this file>
local n = 0
emu.addEventCallback(function()
  n = n + 1
  if n == 600 then
    emu.log("rc_mesen: 600 frames")
    emu.stop(42)
  end
end, emu.eventType.endFrame)
