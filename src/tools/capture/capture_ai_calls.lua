-- Per-call record of the thug AI for the C frame-by-frame check.
-- Same inputs as capture_stage1.lua. From TRACE_FIRST to TRACE_LAST, every
-- time the thug AI entry ($81:8AF0) runs, writes one record to calls.txt:
--   C <frame> <slot> <pre slot hex> <P1 slot hex> <P2 slot hex> <globals hex>
--   M <A after move> <slot bytes $0F-$16 after move> <$202D> <byte at [$202D]+3>
--      (one line per call of the shared physics step $80:F058 inside the AI)
--   P <post slot hex> <post globals hex>
-- The P line is taken just before the animation step ($81:8B0C) or at the
-- off-screen exit ($81:8AFC).
-- globals = $AB39-$AB3A seed, $202B, $202D-$202E, $2030-$2031, $AB4F,
--           $AB3D-$AB3E, $AB41-$AB42, $ADC8, $D739
-- Work RAM is read by offset (emu.memType.snesWorkRam).
local out = os.getenv("CAP_OUT")
local first = tonumber(os.getenv("TRACE_FIRST") or "1000")
local last = tonumber(os.getenv("TRACE_LAST") or "2400")
local n, tracing = 0, false
local W = emu.memType.snesWorkRam

local function padFor(i)
  local pad = {}
  if i > 120 and i <= 726 and (i % 90) < 6 then pad.start = true end
  if i >= 790 and i < 796 then pad.right = true end
  if i >= 830 and i < 836 then pad.start = true end
  if i >= 1000 then pad.right = true; if (i % 12) < 3 then pad.y = true end end
  return pad
end
emu.addEventCallback(function() n = n + 1; emu.setInput(padFor(n), 0) end, emu.eventType.inputPolled)

local function hex(from, size)
  local t = {}
  for a = 0, size - 1 do t[#t + 1] = string.format("%02x", emu.read(from + a, W)) end
  return table.concat(t)
end

local GLOBALS = { {0xAB39, 2}, {0x202B, 1}, {0x202D, 2}, {0x2030, 2}, {0xAB4F, 1},
                  {0xAB3D, 2}, {0xAB41, 2}, {0xADC8, 1}, {0xD739, 1} }
local function globals()
  local t = {}
  for _, g in ipairs(GLOBALS) do t[#t + 1] = hex(g[1], g[2]) end
  return table.concat(t)
end

local f = io.open(out .. "/calls.txt", "w")
local open = false
local slot = 0

emu.addMemoryCallback(function()
  if not tracing then return end
  local s = emu.getState()
  slot = s["cpu.d"]
  f:write(string.format("C %d %04x %s %s %s %s\n", s.frameCount, slot, hex(slot, 0xB7),
    hex(0x1000, 0xB8), hex(0x10B8, 0xB8), globals()))
  open = true
end, emu.callbackType.exec, 0x818AF0, 0x818AF0)

-- return point of the physics call inside $81:8752 (STA $202B)
emu.addMemoryCallback(function()
  if not (tracing and open) then return end
  local s = emu.getState()
  local p = emu.read(0x202D, W) | (emu.read(0x202E, W) << 8)
  f:write(string.format("M %02x %s %04x %02x\n", s["cpu.a"] & 0xFF, hex(slot + 0x0F, 8), p,
    emu.read(p + 3, W)))
end, emu.callbackType.exec, 0x81875B, 0x81875B)

local function post()
  if not (tracing and open) then return end
  f:write(string.format("P %s %s\n", hex(slot, 0xB7), globals()))
  open = false
end
emu.addMemoryCallback(post, emu.callbackType.exec, 0x818B0C, 0x818B0C)
emu.addMemoryCallback(post, emu.callbackType.exec, 0x818AFC, 0x818AFC)

emu.addEventCallback(function()
  local fr = emu.getState().frameCount
  tracing = (fr >= first and fr < last)
  if fr >= last then f:close(); emu.stop(0) end
end, emu.eventType.endFrame)
