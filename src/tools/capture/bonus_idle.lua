-- The stage capture's wrapper (STAGES_WRAP, captures/stages_2p/stages_wrap.lua), then no pad input
-- in bonus areas ($84:C128 bit 5), so a bonus stage's clock runs out with nothing broken
-- (tools/capture/record_bonus_calls.sh IDLE=1).
dofile(os.getenv("STAGES_WRAP"))
local W = emu.memType.snesWorkRam
local CPU = emu.memType.snesMemory
emu.addEventCallback(function()
  local area = emu.read(0xADC6, W)
  if area > 0x16 or emu.read(0x84C128 + area, CPU) & 0x20 == 0 then return end
  emu.setInput({}, 0)
  emu.setInput({}, 1, 1)
end, emu.eventType.inputPolled)
