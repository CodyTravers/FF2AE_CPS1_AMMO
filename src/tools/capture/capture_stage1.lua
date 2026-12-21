-- Capture FF2 stage 1 with Maki: menus by fixed input timing (found with
-- probe_menus.lua / probe_select.lua), then hold Right and tap attack.
-- Every 4 frames from gameplay start, dumps VRAM (64 KiB), CGRAM (512 B),
-- OAM (544 B) and a screenshot, and appends PPU registers to regs.tsv.
-- Output folder: CAP_OUT. Last frame: CAP_FRAMES (default 6000).
local out = os.getenv("CAP_OUT")
local last = tonumber(os.getenv("CAP_FRAMES") or "6000")
local n = 0

-- Input schedule, counted in input polls
local function padFor(i)
  local pad = {}
  if i > 120 and i <= 726 and (i % 90) < 6 then pad.start = true end -- title, 1P START
  if i >= 790 and i < 796 then pad.right = true end                   -- cursor to Maki
  if i >= 830 and i < 836 then pad.start = true end                   -- confirm Maki
  if i >= 1000 then
    pad.right = true                                                  -- walk right
    if (i % 12) < 3 then pad.y = true end                             -- tap attack
  end
  return pad
end

emu.addEventCallback(function()
  n = n + 1
  emu.setInput(padFor(n), 0)
end, emu.eventType.inputPolled)

local function dump(name, memType, size)
  local t = {}
  for a = 0, size - 1 do t[a + 1] = string.char(emu.read(a, memType)) end
  local g = io.open(name, "wb"); g:write(table.concat(t)); g:close()
end

local regs = io.open(out .. "/regs.tsv", "w")
regs:write("frame\tbgMode\tmainLayers\tsubLayers")
for l = 0, 2 do
  regs:write(string.format("\tbg%d_hs\tbg%d_vs\tbg%d_map\tbg%d_chr\tbg%d_dw\tbg%d_dh", l, l, l, l, l, l))
end
regs:write("\toamBase\toamOffset\toamMode\n")

emu.addEventCallback(function()
  local s = emu.getState()
  local f = s.frameCount
  if f >= 960 and f % 4 == 0 then
    local p = string.format("%s/f%05d", out, f)
    dump(p .. ".vram", emu.memType.snesVideoRam, 65536)
    dump(p .. ".cgram", emu.memType.snesCgRam, 512)
    dump(p .. ".oam", emu.memType.snesSpriteRam, 544)
    local g = io.open(p .. ".png", "wb"); g:write(emu.takeScreenshot()); g:close()
    regs:write(string.format("%d\t%s\t%s\t%s", f, tostring(s["ppu.bgMode"]),
      tostring(s["ppu.mainScreenLayers"]), tostring(s["ppu.subScreenLayers"])))
    for l = 0, 2 do
      local k = "ppu.layers[" .. l .. "]."
      regs:write(string.format("\t%s\t%s\t%s\t%s\t%s\t%s",
        tostring(s[k .. "hscroll"]), tostring(s[k .. "vscroll"]),
        tostring(s[k .. "tilemapAddress"]), tostring(s[k .. "chrAddress"]),
        tostring(s[k .. "doubleWidth"]), tostring(s[k .. "doubleHeight"])))
    end
    regs:write(string.format("\t%s\t%s\t%s\n", tostring(s["ppu.oamBaseAddress"]),
      tostring(s["ppu.oamAddressOffset"]), tostring(s["ppu.oamMode"])))
  end
  if f >= last then regs:close(); emu.stop(0) end
end, emu.eventType.endFrame)
