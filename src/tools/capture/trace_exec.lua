-- Execution coverage for disassembly: same inputs as capture_stage1.lua.
-- From TRACE_FIRST to TRACE_LAST, records every executed CPU address once,
-- with the processor status (P, for the M/X register-size flags) and the
-- emulation flag, direct page and data bank at that point, plus how often it
-- ran. EXEC_LO/EXEC_HI (hex) limit the traced address range.
-- Also logs every write to the object slot pointer bytes (offsets 1-3) of the
-- slots listed in SLOTS (hex bases), with the writing PC.
-- Output: CAP_OUT/exec.tsv, CAP_OUT/ptrwrites.tsv
local out = os.getenv("CAP_OUT")
local first = tonumber(os.getenv("TRACE_FIRST") or "1700")
local last = tonumber(os.getenv("TRACE_LAST") or "1760")
local n = 0
local tracing = false

local function padFor(i)
  local pad = {}
  if i > 120 and i <= 726 and (i % 90) < 6 then pad.start = true end
  if i >= 790 and i < 796 then pad.right = true end
  if i >= 830 and i < 836 then pad.start = true end
  if i >= 1000 then
    pad.right = true
    if (i % 12) < 3 then pad.y = true end
  end
  return pad
end

emu.addEventCallback(function()
  n = n + 1
  emu.setInput(padFor(n), 0)
end, emu.eventType.inputPolled)

local seen, count = {}, {}
emu.addMemoryCallback(function(addr, value)
  if not tracing then return end
  local c = count[addr]
  if c then
    count[addr] = c + 1
  else
    count[addr] = 1
    local s = emu.getState()
    seen[addr] = string.format("%d\t%d\t%04x\t%02x", s["cpu.ps"] or -1, s["cpu.emulationMode"] and 1 or 0, s["cpu.d"] or 0, s["cpu.dbr"] or 0)
  end
end, emu.callbackType.exec, tonumber(os.getenv("EXEC_LO") or "0", 16), tonumber(os.getenv("EXEC_HI") or "ffffff", 16))

local pw = io.open(out .. "/ptrwrites.tsv", "w")
pw:write("frame\taddr\tvalue\tpc\n")
for base in string.gmatch(os.getenv("SLOTS") or "1170", "%x+") do
  local b = 0x7E0000 + tonumber(base, 16)
  emu.addMemoryCallback(function(addr, value)
    if not tracing then return end
    local s = emu.getState()
    pw:write(string.format("%d\t%06x\t%02x\t%06x\n", s.frameCount, addr, value,
      (s["cpu.k"] or 0) * 65536 + (s["cpu.pc"] or 0)))
  end, emu.callbackType.write, b + 1, b + 3)
end

emu.addEventCallback(function()
  local f = emu.getState().frameCount
  tracing = (f >= first and f < last)
  if f >= last then
    local g = io.open(out .. "/exec.tsv", "w")
    g:write("addr\tcount\tp\temu\td\tdbr\n")
    local keys = {}
    for a in pairs(count) do keys[#keys + 1] = a end
    table.sort(keys)
    for _, a in ipairs(keys) do
      g:write(string.format("%06x\t%d\t%s\n", a, count[a], seen[a]))
    end
    g:close(); pw:close()
    emu.stop(0)
  end
end, emu.eventType.endFrame)
