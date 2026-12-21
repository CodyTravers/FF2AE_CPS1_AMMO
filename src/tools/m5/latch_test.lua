-- Milestone 5 driver test: writes sound commands to the 68000's sound latch ($800180) at set
-- frames (M5_CMDS = "frame:value,..." in hex values), lets MAME run M5_FRAMES frames, exits.
-- The audio goes to MAME's -wavwrite file.
local last = tonumber(os.getenv("M5_FRAMES") or "900")
local cmds = {}
for f, v in string.gmatch(os.getenv("M5_CMDS") or "", "(%d+):(%x+)") do cmds[tonumber(f)] = tonumber(v, 16) end
local sp = manager.machine.devices[":maincpu"].spaces["program"]
local frame = 0
emu.register_frame_done(function()
  frame = frame + 1
  if cmds[frame] then sp:write_u16(0x800180, cmds[frame]) end
  if frame >= last then manager.machine:exit() end
end)
