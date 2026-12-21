-- Headless MAME helper: save a snapshot at each frame listed in SNAP_FRAMES
-- (comma separated), then exit after the last one.
local want = {}
local last = 0
for n in string.gmatch(os.getenv("SNAP_FRAMES") or "300", "%d+") do
  want[tonumber(n)] = true
  if tonumber(n) > last then last = tonumber(n) end
end
local frame = 0
emu.register_frame_done(function()
  frame = frame + 1
  if want[frame] then manager.machine.video:snapshot() end
  if frame >= last then manager.machine:exit() end
end)
