-- A breaker run's wrapper (BONUS_INNER: captures/stages_2p_bonus/<run>/bonus_wrap.lua), then, so the
-- bonus stages' endings that the breaker never reaches run (tools/capture/record_bonus_calls.sh
-- CHEAT=1): in the car stage (area 6), 60 frames into the area, every car object (the car and its three
-- parts) gets health 0 and player 1 as its last hitter (+71 = $1000), so the parts' stages, the wreck,
-- its sinking and the tally run with player 1 credited; in bonus 2 (area 11) the count of breakables
-- left ($D8D9) is set to 1 once, 300 frames in, so the next one broken ends the stage. Written between
-- frames: each recorded call still starts from FF2's own state.
dofile(os.getenv("BONUS_INNER"))
local W = emu.memType.snesWorkRam
local area_was, t, done = -1, 0, false
emu.addEventCallback(function()
  local area = emu.read(0xADC6, W)
  if area ~= area_was then area_was, t, done = area, 0, false end
  t = t + 1
  if done then return end
  if area == 6 and t == 60 then
    for i = 0, 13 do
      local b = 0x1170 + i * 0xB7
      if emu.read(b, W) & 0x80 ~= 0 and emu.read(b + 1, W) == 0x8D and emu.read(b + 2, W) == 0xE0 then
        emu.write(b + 0x6D, 0, W); emu.write(b + 0x6E, 0, W)
        emu.write(b + 0x71, 0x00, W); emu.write(b + 0x72, 0x10, W)
      end
    end
    done = true
  elseif area == 11 and t == 300 and emu.read(0xD8D9, W) > 1 then
    emu.write(0xD8D9, 1, W)
    done = true
  end
end, emu.eventType.endFrame)
