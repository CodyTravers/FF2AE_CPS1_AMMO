-- Milestone 5 sound test: lets the machine run M5_FRAMES frames (the sound driver plays at
-- power-on), then exits; the audio goes to MAME's -wavwrite file.
local last = tonumber(os.getenv("M5_FRAMES") or "5700")
local frame = 0
emu.register_frame_done(function()
  frame = frame + 1
  if frame >= last then manager.machine:exit() end
end)
