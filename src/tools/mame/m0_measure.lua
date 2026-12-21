-- Milestone 0 measurement: reads the Stats block at 0xFFF800 written by
-- game/m0/main.c, logs it to M0_LOG every 30 frames, snapshots at SNAP_FRAMES,
-- exits after the last snapshot frame.
local want, last = {}, 0
for n in string.gmatch(os.getenv("SNAP_FRAMES") or "900", "%d+") do
  want[tonumber(n)] = true
  if tonumber(n) > last then last = tonumber(n) end
end
local log = io.open(os.getenv("M0_LOG"), "w")
log:write("mame_frame\tmagic\tframe\tvblanks\tphase\tidle_max\tidle_last\tload_last\t" ..
          "max1\tmax2\tavg1\tavg2\tdrop1\tdrop2\tobjects\tentities\n")
local S = 0xFFF800
local frame = 0
emu.register_frame_done(function()
  frame = frame + 1
  local m = manager.machine.devices[":maincpu"].spaces["program"]
  if frame % 30 == 0 or want[frame] then
    local f1, f2 = m:read_u32(S + 48), m:read_u32(S + 52)
    local a1 = f1 > 0 and m:read_u32(S + 36) / f1 or 0
    local a2 = f2 > 0 and m:read_u32(S + 40) / f2 or 0
    log:write(string.format("%d\t%08x\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%.1f\t%.1f\t%d\t%d\t%d\t%d\n",
      frame, m:read_u32(S), m:read_u32(S + 4), m:read_u32(S + 8), m:read_u16(S + 20),
      m:read_u32(S + 12), m:read_u32(S + 16), m:read_u16(S + 22),
      m:read_u16(S + 26), m:read_u16(S + 28), a1, a2,
      m:read_u32(S + 60), m:read_u32(S + 64), m:read_u16(S + 68), m:read_u16(S + 70)))
    log:flush()
  end
  if want[frame] then manager.machine.video:snapshot() end
  if frame >= last then log:close(); manager.machine:exit() end
end)
