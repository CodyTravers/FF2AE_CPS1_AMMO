-- Capture FF2 stage 1 with Maki (same inputs as capture_stage1.lua) and dump
-- work RAM for object-table discovery.
-- Every frame from RAM_FIRST to RAM_LAST: low work RAM $7E0000-$7E1FFF (8 KiB)
-- and OAM; every 60 frames: all 128 KiB of work RAM. regs.tsv as before.
-- Output folder: CAP_OUT.
local out = os.getenv("CAP_OUT")
local first = tonumber(os.getenv("RAM_FIRST") or "960")
local last = tonumber(os.getenv("RAM_LAST") or "2400")
local n = 0

local function padFor(i)
  local pad = {}
  if i > 120 and i <= 726 and (i % 90) < 6 then pad.start = true end
  if i >= 790 and i < 796 then pad.right = true end
  if i >= 830 and i < 836 then pad.start = true end
  if i >= 1000 then
    pad.right = true
    if (i % 12) < 3 then pad.y = true end
  end
  return pad
end

emu.addEventCallback(function()
  n = n + 1
  emu.setInput(padFor(n), 0)
end, emu.eventType.inputPolled)

local function dump(name, memType, from, size)
  local t = {}
  for a = 0, size - 1 do t[a + 1] = string.char(emu.read(from + a, memType)) end
  local g = io.open(name, "wb"); g:write(table.concat(t)); g:close()
end

local regs = io.open(out .. "/regs.tsv", "w")
regs:write("frame\tinput_polls\tbg0_hs\tbg0_vs\tbg1_hs\toamMode\toamBase\toamOffset\n")

emu.addEventCallback(function()
  local s = emu.getState()
  local f = s.frameCount
  if f >= first and f <= last then
    local p = string.format("%s/f%05d", out, f)
    dump(p .. ".wram8k", emu.memType.snesWorkRam, 0, 8192)
    dump(p .. ".oam", emu.memType.snesSpriteRam, 0, 544)
    if f % 60 == 0 then
      dump(p .. ".wram", emu.memType.snesWorkRam, 0, 131072)
      dump(p .. ".vram", emu.memType.snesVideoRam, 0, 65536)
      dump(p .. ".cgram", emu.memType.snesCgRam, 0, 512)
    end
    regs:write(string.format("%d\t%d\t%s\t%s\t%s\t%s\t%s\t%s\n", f, n,
      tostring(s["ppu.layers[0].hscroll"]), tostring(s["ppu.layers[0].vscroll"]),
      tostring(s["ppu.layers[1].hscroll"]), tostring(s["ppu.oamMode"]),
      tostring(s["ppu.oamBaseAddress"]), tostring(s["ppu.oamAddressOffset"])))
  end
  if f >= last then regs:close(); emu.stop(0) end
end, emu.eventType.endFrame)
