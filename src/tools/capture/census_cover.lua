-- Execution coverage by area, for the later-stage census (docs/m3_census.md).
--
-- Wraps another capture script (CENSUS_INNER, e.g. captures/stages_2p/stages_wrap.lua or
-- tools/capture/session.lua), which plays and stops the run as usual. From TRACE_FIRST on, every
-- executed CPU address in COVER_LO..COVER_HI (hex, default 808000..83FFFF) is counted per area
-- ($ADC6 at the end of the frame before). For each (area, address) the first frame is kept, and on
-- the first COVER_SAMPLES (default 4) executions and each power-of-two count after them, the
-- object the code runs for: the direct page D is a slot base while object code runs, so the tag is
-- "p0" / "p1" for the players, "t<type>" (+03) for an enemy-area slot, "-" otherwise.
--
-- COVER_FROM / COVER_TO (frames): count only from / up to there; the exec callback is added and
-- removed at those frames, so the frames outside run at full speed (a long segment in two runs).
--
-- Output: CAP_OUT/cover_a<area>.tsv (addr, count, first frame, tags), rewritten every 500 frames
-- and at the end, so a run cut short keeps what it had.
local out = os.getenv("CAP_OUT")
local first = tonumber(os.getenv("TRACE_FIRST") or "0")
local last = tonumber(os.getenv("LAST") or "0")
local lo = tonumber(os.getenv("COVER_LO") or "808000", 16)
local hi = tonumber(os.getenv("COVER_HI") or "83FFFF", 16)
local nsamp = tonumber(os.getenv("COVER_SAMPLES") or "4")
local W = emu.memType.snesWorkRam

local areas = {}          -- area -> { count = {}, first = {}, tags = {} }
local dummy = {}
local cnt = dummy         -- the current area's count table (dummy before TRACE_FIRST)
local cur = nil
local frame = 0

local function tag_of(d)
  if d == 0x1000 then return "p0" end
  if d == 0x10B8 then return "p1" end
  if d == 0x0F48 then return "p2" end
  if d >= 0x1170 and d < 0x1B72 and (d - 0x1170) % 0xB7 == 0 then
    return string.format("t%02x", emu.read(d + 3, W))
  end
  return "-"
end

local function sample(addr)
  local t = tag_of(emu.getState()["cpu.d"] or 0)
  local tt = cur.tags[addr]
  if not tt then tt = {}; cur.tags[addr] = tt end
  tt[t] = true
end

local cover_from = tonumber(os.getenv("COVER_FROM") or "")
local cover_to = tonumber(os.getenv("COVER_TO") or "")
local function on_exec(addr)
  local c = cnt[addr]
  if c then
    cnt[addr] = c + 1
    if c < nsamp or c & (c - 1) == 0 then sample(addr) end
    return
  end
  if cnt == dummy then return end
  cnt[addr] = 1
  cur.first[addr] = frame
  sample(addr)
end
local ref = nil
if not cover_from then ref = emu.addMemoryCallback(on_exec, emu.callbackType.exec, lo, hi) end

local function write_all()
  for area, a in pairs(areas) do
    local keys = {}
    for k in pairs(a.count) do keys[#keys + 1] = k end
    table.sort(keys)
    local g = io.open(string.format("%s/cover_a%02d.tsv", out, area), "w")
    g:write("addr\tcount\tfirst\ttags\n")
    for _, k in ipairs(keys) do
      local ts = {}
      for t in pairs(a.tags[k] or {}) do ts[#ts + 1] = t end
      table.sort(ts)
      g:write(string.format("%06x\t%d\t%d\t%s\n", k, a.count[k], a.first[k], table.concat(ts, ",")))
    end
    g:close()
  end
end

emu.addEventCallback(function()
  local fr = emu.getState().frameCount
  frame = fr + 1
  if fr + 1 >= first then
    local area = emu.read(0xADC6, W)
    if not areas[area] then areas[area] = { count = {}, first = {}, tags = {} } end
    cur = areas[area]
    cnt = cur.count
  end
  if cover_from and not ref and frame >= cover_from and not (cover_to and frame >= cover_to) then
    ref = emu.addMemoryCallback(on_exec, emu.callbackType.exec, lo, hi)
  end
  if cover_to and ref and frame >= cover_to then
    emu.removeMemoryCallback(ref, emu.callbackType.exec, lo, hi)
    ref = false
    write_all()
  end
  if fr % 500 == 0 or (last > 0 and fr + 2 >= last) then write_all() end
end, emu.eventType.endFrame)

dofile(os.getenv("CENSUS_INNER"))
