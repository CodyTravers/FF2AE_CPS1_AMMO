-- Who touches an object slot: same inputs as capture_stage1.lua.
-- From TRACE_FIRST to TRACE_LAST logs (frame, slot offset, value, PC) for every
-- write to the slot at SLOT (hex WRAM offset, 0xB7 bytes), and (frame, PC) for
-- every read of the player's x ($7E1011-$7E1012). Watches use work-RAM
-- offsets so accesses through any mirror (bank $00 etc.) are caught.
-- Output: CAP_OUT/slot_writes.tsv, CAP_OUT/px_reads.tsv
local out = os.getenv("CAP_OUT")
local first = tonumber(os.getenv("TRACE_FIRST") or "1600")
local last = tonumber(os.getenv("TRACE_LAST") or "1900")
local slot = tonumber(os.getenv("SLOT") or "1170", 16)  -- work RAM offset
local n, tracing = 0, false
local function padFor(i)
  local pad = {}
  if i > 120 and i <= 726 and (i % 90) < 6 then pad.start = true end
  if i >= 790 and i < 796 then pad.right = true end
  if i >= 830 and i < 836 then pad.start = true end
  if i >= 1000 then pad.right = true; if (i % 12) < 3 then pad.y = true end end
  return pad
end
emu.addEventCallback(function() n = n + 1; emu.setInput(padFor(n), 0) end, emu.eventType.inputPolled)
local function pc(s) return (s["cpu.k"] or 0) * 65536 + (s["cpu.pc"] or 0) end
local sw = io.open(out .. "/slot_writes.tsv", "w"); sw:write("frame\toff\tvalue\tpc\n")
emu.addMemoryCallback(function(addr, value)
  if not tracing then return end
  local s = emu.getState()
  sw:write(string.format("%d\t%02x\t%02x\t%06x\n", s.frameCount, addr - slot, value, pc(s)))
end, emu.callbackType.write, slot, slot + 0xB6, emu.cpuType.snes, emu.memType.snesWorkRam)
local pr = io.open(out .. "/px_reads.tsv", "w"); pr:write("frame\taddr\tpc\n")
emu.addMemoryCallback(function(addr, value)
  if not tracing then return end
  local s = emu.getState()
  pr:write(string.format("%d\t%06x\t%06x\n", s.frameCount, addr, pc(s)))
end, emu.callbackType.read, 0x1011, 0x1012, emu.cpuType.snes, emu.memType.snesWorkRam)
emu.addEventCallback(function()
  local f = emu.getState().frameCount
  tracing = (f >= first and f < last)
  if f >= last then sw:close(); pr:close(); emu.stop(0) end
end, emu.eventType.endFrame)
