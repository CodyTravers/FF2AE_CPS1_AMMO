-- Every frame from FRAMES_FROM to FRAMES_TO (exclusive) at the end of the frame: all of work RAM, VRAM,
-- CGRAM, OAM and the PPU's layer registers, named and laid out as the stages chain's dumps
-- (FRAMES_OUT/a<area>_frame_f<frame>.{wram,vram,cgram,oam,ppu}: tools/mame/snap_compare.py reads them),
-- and the screen (FRAMES_OUT/f<frame>.png). Then POKE_INNER (the chain's wrapper, which runs session.lua).
local W = emu.memType.snesWorkRam
local out = os.getenv("FRAMES_OUT")
local from = tonumber(os.getenv("FRAMES_FROM") or "0")
local to = tonumber(os.getenv("FRAMES_TO") or "0")
os.execute("mkdir -p '" .. out .. "'")
local function vdump(name, memType, size)
  local t = {}
  for a = 0, size - 1 do t[a + 1] = string.char(emu.read(a, memType)) end
  local g = io.open(name, "wb"); g:write(table.concat(t)); g:close()
end
emu.addEventCallback(function()
  local s = emu.getState()
  local fr = s.frameCount
  if fr < from or fr >= to then return end
  local p = string.format("%s/a%02d_frame_f%06d", out, emu.read(0xADC6, W), fr)
  vdump(p .. ".wram", W, 131072)
  vdump(p .. ".vram", emu.memType.snesVideoRam, 65536)
  vdump(p .. ".cgram", emu.memType.snesCgRam, 512)
  vdump(p .. ".oam", emu.memType.snesSpriteRam, 544)
  local g = io.open(p .. ".ppu", "w")
  g:write(string.format("bgMode %s\n", tostring(s["ppu.bgMode"])))
  for l = 0, 2 do
    local k = "ppu.layers[" .. l .. "]."
    g:write(string.format("bg%d chr %s map %s hs %s vs %s dw %s dh %s\n", l, tostring(s[k .. "chrAddress"]),
      tostring(s[k .. "tilemapAddress"]), tostring(s[k .. "hscroll"]), tostring(s[k .. "vscroll"]),
      tostring(s[k .. "doubleWidth"]), tostring(s[k .. "doubleHeight"])))
  end
  g:write(string.format("oam base %s offset %s mode %s\n", tostring(s["ppu.oamBaseAddress"]),
    tostring(s["ppu.oamAddressOffset"]), tostring(s["ppu.oamMode"])))
  g:close()
  g = io.open(string.format("%s/f%06d.png", out, fr), "wb"); g:write(emu.takeScreenshot()); g:close()
end, emu.eventType.endFrame)
dofile(os.getenv("POKE_INNER"))
