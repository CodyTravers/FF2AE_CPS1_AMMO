-- Milestone 5 driver check in MAME: writes sound commands to the 68000's sound latch
-- ($800180) at set frames (M5_CMDS = "frame:value,..." in hex values) and logs every write of
-- the sound CPU to the YM2151 ($F000/$F001), the OKI ($F002) and the bank latch ($F004) as
-- "frame<TAB>reg<TAB>value" (OKI as reg "oki", bank latch as "bank") to YM_LOG; exits after
-- M5_FRAMES frames. The audio goes to MAME's -wavwrite file.
-- GAP_LOG (optional): every read of the latch ($F008) by the sound CPU is timed (machine
-- time); at exit GAP_LOG gets the number of reads, the count of gaps between two reads over
-- 1, 2, 5 and 10 ms, and the 20 longest gaps (start time, frame, length).
local last = tonumber(os.getenv("M5_FRAMES") or "900")
local cmds = {}
for f, v in string.gmatch(os.getenv("M5_CMDS") or "", "(%d+):(%x+)") do cmds[tonumber(f)] = tonumber(v, 16) end
local log = io.open(os.getenv("YM_LOG"), "w")
local main = manager.machine.devices[":maincpu"].spaces["program"]
local snd = manager.machine.devices[":audiocpu"].spaces["program"]
local frame, addr = 0, 0
M5_TAP = snd:install_write_tap(0xf000, 0xf004, "m5chk", function(offset, data, mask)
  if offset == 0xf000 then addr = data
  elseif offset == 0xf001 then log:write(string.format("%d\t%02X\t%02X\n", frame, addr, data))
  elseif offset == 0xf002 then log:write(string.format("%d\toki\t%02X\n", frame, data))
  elseif offset == 0xf004 then log:write(string.format("%d\tbank\t%02X\n", frame, data)) end
end)
local gap_path = os.getenv("GAP_LOG")
local prev, nreads, top = nil, 0, {}
local limits = {0.001, 0.002, 0.005, 0.010}
local over = {0, 0, 0, 0}
if gap_path then
  M5_GAP = snd:install_read_tap(0xf008, 0xf008, "m5gap", function(offset, data, mask)
    local t = manager.machine.time:as_double()
    if prev then
      local g = t - prev
      for i, k in ipairs(limits) do if g > k then over[i] = over[i] + 1 end end
      if #top < 20 or g > top[#top][3] then
        top[#top + 1] = {prev, frame, g}
        table.sort(top, function(a, b) return a[3] > b[3] end)
        if #top > 20 then top[#top] = nil end
      end
    end
    prev = t
    nreads = nreads + 1
  end)
end
emu.register_frame_done(function()
  frame = frame + 1
  if cmds[frame] then
    main:write_u16(0x800180, cmds[frame])
    log:write(string.format("%d\tcmd\t%02X\n", frame, cmds[frame]))
  end
  if frame >= last then
    log:close()
    if gap_path then
      local g = io.open(gap_path, "w")
      g:write(string.format("reads\t%d\n", nreads))
      for i, k in ipairs(limits) do g:write(string.format("over_%gms\t%d\n", k * 1000, over[i])) end
      for _, e in ipairs(top) do g:write(string.format("gap\t%.6f\t%d\t%.3f ms\n", e[1], e[2], e[3] * 1000)) end
      g:close()
    end
    manager.machine:exit()
  end
end)
