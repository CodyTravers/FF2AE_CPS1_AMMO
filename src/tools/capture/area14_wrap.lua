-- Area 14's enemy script, reached by making the area scroll: FF2 never scrolls area 14 (its scenery
-- script sets section 0 and camera program 10, which takes the controls and ends in a stay), so its
-- 14 enemy-script commands (thresholds $60-$300) never run in play: the area ends 30 frames after the
-- program takes the controls (step 5). From that step on, while the progress is below $300, the
-- area's end count $D622 is held at 0 (the program's last walk, then the bots' walks from one group
-- to the next, take more than 30 frames). At the program's stay (step 8: the players at their
-- points), once, the progress $D618 is set to the first threshold, $60, and the section to 1 (scroll
-- right) with its end at $300 ($AB4F, $AB54), so FF2's own camera code moves the camera and the
-- progress as the players push right, and the camera program is switched to program 12's last step
-- ($ADDB = 12, $ADDC = 4: $82:8DAF, which releases the players' walk scripts and gives the camera
-- back to mode 0; program 10 never does: its stay holds them at their points); from then on the
-- held controls ($D60D bit 7) are released every frame so the bots fight and walk (also after a
-- state saved past the poke is loaded: section 1 in area 14 is the poke's). Events go to CAP_OUT/poke.txt. Then
-- POKE_INNER (the chain's wrapper, which runs session.lua).
local W = emu.memType.snesWorkRam
local out = os.getenv("CAP_OUT")
local log = io.open(out .. "/poke.txt", "a")
local started = false
local function rd(a) return emu.read(a, W) end
local function w16(a) return rd(a) | (rd(a + 1) << 8) end
local function wr16(a, v) emu.write(a, v & 0xFF, W); emu.write(a + 1, v >> 8, W) end
emu.addEventCallback(function()
  local fr = emu.getState().frameCount
  if rd(0xADC6) ~= 14 then return end
  if not started and rd(0xAB4F) == 1 then started = true end   -- resumed from a state saved after the poke
  if not started then
    if rd(0xADDB) ~= 10 or rd(0xADDC) < 10 then return end
    if w16(0xD618) < 0x300 then emu.write(0xD622, 0, W) end
    if rd(0xADDC) < 16 then return end
    wr16(0xD618, 0x60); emu.write(0xAB4F, 1, W); wr16(0xAB54, 0x300)
    emu.write(0xADDB, 12, W); emu.write(0xADDC, 4, W); emu.write(0xADDD, 0, W)
    log:write(string.format("%d progress 0060, section 1 to 0300, program 12 step 2 (cursor $D61C %04x)\n", fr, w16(0xD61C))); log:flush()
    started = true
  end
  if w16(0xD618) < 0x300 then emu.write(0xD622, 0, W) end
  if rd(0xD60D) & 0x80 ~= 0 then emu.write(0xD60D, rd(0xD60D) & 0x7F, W) end
end, emu.eventType.endFrame)
dofile(os.getenv("POKE_INNER"))
