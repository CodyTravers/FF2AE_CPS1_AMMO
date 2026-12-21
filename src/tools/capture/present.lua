-- Presentation capture: runs tools/capture/session.lua (the seeded bot, save
-- states, video dumps: its own environment variables) and adds, from
-- PRES_FROM to PRES_TO, a screenshot every PRES_SHOT frames
-- (CAP_OUT/pres/fNNNNNN.png) and a row per frame of the screen effects'
-- state (CAP_OUT/pres/pres.tsv): INIDISP brightness and forced blank as the
-- PPU holds them, FF2's brightness shadow $244A, the HDMA enable shadow
-- $244D, the area $ADC6, the frame tick $ADC8, the cut-scene flags $D60D,
-- the effect's step $D744 / counters $D745 $D746, the wobble line value
-- $DC6F with the camera copy $2034, BG1 / BG3 scroll, and the effect's
-- HDMA table $D74C (BG3 vertical scroll, 3-byte entries, as hex).
-- PRES_SESSION: absolute path of session.lua.
local out = os.getenv("CAP_OUT")
local from = tonumber(os.getenv("PRES_FROM") or "0")
local to = tonumber(os.getenv("PRES_TO") or "0")
local step = tonumber(os.getenv("PRES_SHOT") or "1")
local W = emu.memType.snesWorkRam
os.execute("mkdir -p '" .. out .. "/pres'")
local t = io.open(out .. "/pres/pres.tsv", "w")
t:write("frame\tbright\tblank\tb244a\thdma\tadc6\tadc8\td60d\td744\td745\td746\tdc6f\tc2034\tbg1_vs\tbg3_vs\ttable\n")
local function w16(a) return emu.read(a, W) | (emu.read(a + 1, W) << 8) end
emu.addEventCallback(function()
  local s = emu.getState()
  local fr = s.frameCount
  if fr < from or fr >= to then return end
  local tab = {}
  for a = 0xD74C, 0xD74C + 0xF5 do tab[#tab + 1] = string.format("%02x", emu.read(a, W)) end
  t:write(string.format("%d\t%s\t%s\t%d\t%02x\t%d\t%d\t%02x\t%d\t%d\t%d\t%04x\t%04x\t%s\t%s\t%s\n", fr,
    tostring(s["ppu.screenBrightness"]), tostring(s["ppu.forcedBlank"]), emu.read(0x244A, W),
    emu.read(0x244D, W), emu.read(0xADC6, W), w16(0xADC8), emu.read(0xD60D, W), emu.read(0xD744, W),
    w16(0xD745), emu.read(0xD746, W), w16(0xDC6F), w16(0x2034), tostring(s["ppu.layers[0].vscroll"]),
    tostring(s["ppu.layers[2].vscroll"]), table.concat(tab)))
  t:flush()
  if (fr - from) % step == 0 then
    local g = io.open(string.format("%s/pres/f%06d.png", out, fr), "wb")
    g:write(emu.takeScreenshot()); g:close()
  end
end, emu.eventType.endFrame)
dofile(os.getenv("PRES_SESSION"))
