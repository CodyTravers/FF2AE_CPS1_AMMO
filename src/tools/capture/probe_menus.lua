-- Probe: step through FF2's title and menus with Start presses, saving a
-- screenshot every 120 frames, then list the SNES PPU state keys.
-- Output folder comes from the CAP_OUT environment variable.
local out = os.getenv("CAP_OUT")
local n = 0

emu.addEventCallback(function()
  n = n + 1
  local pad = {}
  -- 6-frame Start pulse every 90 frames
  if n > 120 and (n % 90) < 6 then pad.start = true end
  emu.setInput(pad, 0)
end, emu.eventType.inputPolled)

emu.addEventCallback(function()
  local f = emu.getState().frameCount
  if f % 120 == 0 then
    local g = io.open(string.format("%s/f%05d.png", out, f), "wb")
    g:write(emu.takeScreenshot()); g:close()
  end
  if f >= 2400 then
    local s = emu.getState()
    local keys = {}
    for k, v in pairs(s) do
      if string.find(k, "ppu") then keys[#keys + 1] = k .. " = " .. tostring(v) end
    end
    table.sort(keys)
    local g = io.open(out .. "/state_keys.txt", "w")
    g:write(table.concat(keys, "\n")); g:close()
    emu.stop(0)
  end
end, emu.eventType.endFrame)
