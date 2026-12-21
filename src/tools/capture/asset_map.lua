-- Asset map logger: wraps a replay script (ASSET_INNER, run with dofile after the hooks are set)
-- and logs where FF2's graphics and data come from while it plays.
--   U rows: every call of the unpacker $80:A454: frame, area $ADC6, caller (return address on the
--           stack), source $03-$05, destination $06-$08, end address (Y at $80:A52D), size.
--   D rows: every general DMA ($420B write), per enabled channel: frame, area, PC, mode $43x0,
--           B-bus register $43x1, A-bus source $43x2-$43x4, size $43x5-$43x6, and the target
--           address the PPU / WRAM port held (VRAM word address from $2116/7, CGRAM index from $2121,
--           WRAM address from $2181-$2183, shadowed from the CPU writes because those registers
--           are write-only). Repeated identical transfers are folded into one row with a count.
--   W rows: CPU writes into bank $7F (and $7E:E000-$7E:FFFF), folded by (writer PC, 256-byte page,
--           inside an unpacker call or not): first and last frame, area, byte count. MVN copies show up
--           under the MVN's own address (the unpacker's self-written MVN is $00:000D).
-- Logging starts at frame TRACE_FIRST (a replay loads its save state in its first frame; the boot
-- code before the load is not logged).
-- ASSET_STOP (frame): at the end of that frame the log is written, CAP_OUT/marker.txt gets
-- "asset_map: done" and the run stops with code 42 (set it below the inner script's own LAST).
-- Output: CAP_OUT/asset_map_raw.tsv (written at every area change, every 600 frames and at the end),
-- CAP_OUT/marker.txt (first logged frame, done).
local out = os.getenv("CAP_OUT")
local trace_first = tonumber(os.getenv("TRACE_FIRST") or "0")
local asset_stop = tonumber(os.getenv("ASSET_STOP") or "0")
local marker = io.open(out .. "/marker.txt", "w")
local function mark(s) marker:write("asset_map: " .. s .. "\n"); marker:flush() end
mark("lua started, trace from " .. trace_first .. ", stop at " .. asset_stop)
local logging = trace_first <= 1
local W = emu.memType.snesWorkRam
local CPU = emu.memType.snesMemory

local function rd(a) return emu.read(a, W) end
local function st() return emu.getState() end
local function pcOf(s) return (s["cpu.k"] or 0) * 65536 + (s["cpu.pc"] or 0) end

local rows = {}            -- U rows in order
local dma = {}             -- key -> row
local dmaOrder = {}
local wr = {}              -- key -> {first, last, area, n}
local wrOrder = {}
local vaddr, cgaddr, waddr = 0, 0, 0
local pending = nil

-- the unpacker's entry and exit
emu.addMemoryCallback(function()
  if not logging then return end
  local s = st()
  local sp = s["cpu.sp"] or 0
  local ret = rd((sp + 1) & 0x1FFFF) | (rd((sp + 2) & 0x1FFFF) << 8)
  pending = {
    frame = s.frameCount, area = rd(0xADC6), caller = 0x800000 + ((ret - 2) & 0xFFFF),
    src = rd(3) | (rd(4) << 8) | (rd(5) << 16), dst = rd(6) | (rd(7) << 8) | (rd(8) << 16),
  }
end, emu.callbackType.exec, 0x80A454, 0x80A454)

emu.addMemoryCallback(function()
  if not pending then return end
  local s = st()
  local y = s["cpu.y"] or 0
  local size = (y - (pending.dst & 0xFFFF)) & 0xFFFF
  rows[#rows + 1] = string.format("U\t%d\t%d\t%06x\t%06x\t%06x\t%04x\t%d", pending.frame, pending.area,
    pending.caller, pending.src, pending.dst, y, size)
  pending = nil
end, emu.callbackType.exec, 0x80A52D, 0x80A52D)

-- PPU / WRAM port address shadows, and general DMA: FF2 reaches the B-bus and DMA registers in bank
-- $00 and in bank $80 (its code bank), so both mirrors are hooked
local function onPort(addr, value)
  addr = addr & 0xFFFF
  if addr == 0x2116 then vaddr = (vaddr & 0xFF00) | value
  elseif addr == 0x2117 then vaddr = (vaddr & 0x00FF) | (value << 8)
  elseif addr == 0x2121 then cgaddr = value
  elseif addr == 0x2181 then waddr = (waddr & 0x1FF00) | value
  elseif addr == 0x2182 then waddr = (waddr & 0x100FF) | (value << 8)
  elseif addr == 0x2183 then waddr = (waddr & 0x0FFFF) | ((value & 1) << 16) end
end

local function onDma(addr, value)
  if value == 0 or not logging then return end
  local s = st()
  local area = rd(0xADC6)
  for ch = 0, 7 do
    if (value >> ch) & 1 == 1 then
      local b = 0x4300 + ch * 16
      local mode = emu.read(b, CPU)
      local breg = emu.read(b + 1, CPU)
      local src = emu.read(b + 2, CPU) | (emu.read(b + 3, CPU) << 8) | (emu.read(b + 4, CPU) << 16)
      local n = emu.read(b + 5, CPU) | (emu.read(b + 6, CPU) << 8)
      if n == 0 then n = 0x10000 end
      local target = "-"
      if breg == 0x18 or breg == 0x19 then target = string.format("vram:%04x", vaddr)
      elseif breg == 0x22 then target = string.format("cgram:%02x", cgaddr)
      elseif breg == 0x80 then target = string.format("wram:%05x", waddr)
      elseif breg == 0x04 then target = "oam" end
      local key = string.format("%02x\t%02x\t%06x\t%d\t%s", mode, breg, src, n, target)
      local r = dma[key]
      if r then r.count = r.count + 1; r.last = s.frameCount
      else
        r = { first = s.frameCount, last = s.frameCount, area = area, pc = pcOf(s), count = 1 }
        dma[key] = r
        dmaOrder[#dmaOrder + 1] = key
      end
    end
  end
end
for _, bank in ipairs({ 0x000000, 0x800000 }) do
  emu.addMemoryCallback(onPort, emu.callbackType.write, bank + 0x2116, bank + 0x2183)
  emu.addMemoryCallback(onDma, emu.callbackType.write, bank + 0x420B, bank + 0x420B)
end

-- writes into bank $7F and the cell area $7E:E000-$7E:FFFF
local function onWrite(addr)
  if not logging then return end
  local s = st()
  local key = string.format("%06x\t%06x\t%d", pcOf(s), addr & 0xFFFF00, pending and 1 or 0)
  local r = wr[key]
  if r then r.n = r.n + 1; r.last = s.frameCount
  else
    wr[key] = { first = s.frameCount, last = s.frameCount, area = rd(0xADC6), n = 1 }
    wrOrder[#wrOrder + 1] = key
  end
end
emu.addMemoryCallback(onWrite, emu.callbackType.write, 0x7F0000, 0x7FFFFF)
emu.addMemoryCallback(onWrite, emu.callbackType.write, 0x7EE000, 0x7EFFFF)

local function flush()
  local f = io.open(out .. "/asset_map_raw.tsv", "w")
  f:write("#U\tframe\tarea\tcaller\tsrc\tdst\tend\tsize\n")
  for _, r in ipairs(rows) do f:write(r, "\n") end
  f:write("#D\tfirst\tlast\tarea\tpc\tcount\tmode\tbreg\tsrc\tsize\ttarget\n")
  for _, k in ipairs(dmaOrder) do
    local r = dma[k]
    f:write(string.format("D\t%d\t%d\t%d\t%06x\t%d\t%s\n", r.first, r.last, r.area, r.pc, r.count, k))
  end
  f:write("#W\tfirst\tlast\tarea\tpc\tpage\tin_unpack\tbytes\n")
  for _, k in ipairs(wrOrder) do
    local r = wr[k]
    f:write(string.format("W\t%d\t%d\t%d\t%s\t%d\n", r.first, r.last, r.area, k, r.n))
  end
  f:close()
end

local lastArea = -1
emu.addEventCallback(function()
  local fc = emu.getState().frameCount
  if not logging then
    if fc + 1 < trace_first then return end
    logging = true
    mark(string.format("logging from frame %d", fc + 1))
    return
  end
  local a = rd(0xADC6)
  if a ~= lastArea then lastArea = a; flush() end
  if fc % 600 == 0 then flush() end
  if asset_stop > 0 and fc >= asset_stop then
    flush()
    mark(string.format("done at frame %d", fc))
    marker:close()
    emu.stop(42)
  end
end, emu.eventType.endFrame)

dofile(os.getenv("ASSET_INNER"))
