-- Probe: same Start pulses as probe_menus up to input-poll 720, then no
-- input; screenshot every 8 frames from frame 700 to 1000.
local out = os.getenv("CAP_OUT")
local n = 0
emu.addEventCallback(function()
  n = n + 1
  local pad = {}
  if n > 120 and n <= 726 and (n % 90) < 6 then pad.start = true end
  emu.setInput(pad, 0)
end, emu.eventType.inputPolled)
emu.addEventCallback(function()
  local f = emu.getState().frameCount
  if f >= 700 and f % 8 == 0 then
    local g = io.open(string.format("%s/f%05d.png", out, f), "wb")
    g:write(emu.takeScreenshot()); g:close()
  end
  if f >= 1100 then emu.stop(0) end
end, emu.eventType.endFrame)
