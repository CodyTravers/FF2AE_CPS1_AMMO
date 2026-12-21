-- Log register values at chosen code addresses (jump-table dispatches):
-- same inputs as capture_stage1.lua. DISPATCH = space-separated hex CPU
-- addresses. From TRACE_FIRST to TRACE_LAST each hit logs frame, pc, A, X, Y,
-- D and P. Output: CAP_OUT/dispatch.tsv
local out = os.getenv("CAP_OUT")
local first = tonumber(os.getenv("TRACE_FIRST") or "1400")
local last = tonumber(os.getenv("TRACE_LAST") or "2400")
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
local g = io.open(out .. "/dispatch.tsv", "w")
g:write("frame\tpc\ta\tx\ty\td\tp\n")
for a in string.gmatch(os.getenv("DISPATCH") or "", "%x+") do
  local addr = tonumber(a, 16)
  emu.addMemoryCallback(function()
    if not tracing then return end
    local s = emu.getState()
    g:write(string.format("%d\t%06x\t%04x\t%04x\t%04x\t%04x\t%02x\n", s.frameCount, addr,
      s["cpu.a"], s["cpu.x"], s["cpu.y"], s["cpu.d"], s["cpu.ps"]))
  end, emu.callbackType.exec, addr, addr)
end
emu.addEventCallback(function()
  local f = emu.getState().frameCount
  tracing = (f >= first and f < last)
  if f >= last then g:close(); emu.stop(0) end
end, emu.eventType.endFrame)
