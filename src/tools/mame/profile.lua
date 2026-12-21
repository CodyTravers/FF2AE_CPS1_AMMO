-- Cycle profiler for the sandbox, loaded by sandbox.lua when PROF_SYMS is set
-- (a symbol table from tools/mame/prof_syms.py).
-- A read tap on the program ROM sees every opcode fetch and ROM data read;
-- the emulated time between two of them goes to the function whose code was
-- fetched last (self time) and to every function on a shadow call stack kept
-- from the 68000's stack pointer (inclusive time: a function is entered when
-- its first word is fetched, and left once SP rises above its entry SP).
-- PROF_FROM / PROF_TO: MAME frames profiled; PROF_OUT: the report; PROF_WORST=n: the worst frames listed (12);
-- PROF_DUMP=f,... (with PROF_HEAVY and PROF_FOCUS): each focus function's time by address in each listed frame.
-- PROF_AREAS=n: per area played (the caller passes the frame's area in play, nil otherwise): frames, busy average,
-- frames over n per mille, and the largest inclusive and self times over all its frames and over those over n.
local M = {}
local lo, hi, code, grp, name = {}, {}, {}, {}, {}
local n = 0
for line in io.lines(os.getenv("PROF_SYMS")) do
  local a, b, k, g, s = line:match("^(%x+)\t(%x+)\t(%a+)\t(%S+)\t(%S+)")
  if a then
    n = n + 1
    lo[n], hi[n], code[n], grp[n], name[n] = tonumber(a, 16), tonumber(b, 16), k == "code", g, s
  end
end
local from = tonumber(os.getenv("PROF_FROM") or "60")
local to = tonumber(os.getenv("PROF_TO") or "1e9")
-- PROF_WINDOWS=a-b,c-d,...: profile only these MAME frame windows (in order; instead of PROF_FROM / PROF_TO)
local wins, win = {}, 1
for a, b in string.gmatch(os.getenv("PROF_WINDOWS") or "", "(%d+)-(%d+)") do wins[#wins + 1] = {tonumber(a), tonumber(b)} end
if #wins > 0 then from, to = wins[1][1], wins[1][2] end
local idle_sym, focus = nil, {}
local focus_names = {}                       -- PROF_FOCUS=<function>[,<function>...]: time by code address in each
for f in string.gmatch(os.getenv("PROF_FOCUS") or "", "[^,]+") do focus_names[f] = true end
-- PROF_FOCUS=*: every code symbol but the idle loop (a whole-program profile by address, for addr2line)
for i = 1, n do
  if name[i] == "wait_vblank" then idle_sym = i end
  if focus_names[name[i]] or (focus_names["*"] and code[i] and name[i] ~= "wait_vblank") then focus[i] = true end
end
-- PROF_DREAD=<data symbol>: that symbol's ROM reads counted by the code address fetched last (all frames, and with
-- PROF_HEAVY the frames that busy or more)
local dread_name = os.getenv("PROF_DREAD")
local dread_sym, dr_all, dr_f, dr_h = nil, {}, {}, {}
for i = 1, n do if dread_name and name[i] == dread_name then dread_sym = i end end
local focus_t, last_code = {}, 0
-- PROF_HEAVY=<per mille>: the focus functions' time by address also over the frames this busy or more
local heavy = tonumber(os.getenv("PROF_HEAVY") or "")
local worst_n = tonumber(os.getenv("PROF_WORST") or "12")
-- PROF_DUMP=f[,g...] (with PROF_HEAVY): the focus functions' time by address in each listed MAME frame alone
local dump_at, dumps = {}, {}
for f in string.gmatch(os.getenv("PROF_DUMP") or "", "%d+") do dump_at[tonumber(f)] = true end
local focus_f, focus_h, heavy_n = {}, {}, 0

local function find(a)
  local l, h = 1, n
  while l <= h do
    local m = (l + h) // 2
    if a < lo[m] then h = m - 1 elseif a >= hi[m] then l = m + 1 else return m end
  end
  return nil
end

local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local space = cpu.spaces["program"]
local sp_reg = cpu.state["SP"] or cpu.state["A7"]
local selft, incl, reads, calls = {}, {}, {}, {}
local fincl = {}                              -- this frame's inclusive time per symbol
local fself = {}                              -- and self time
local cur, cur_lo, cur_hi = 0, -1, -1
local pending = nil
local last_t = nil
local stk_sym, stk_sp, stk_dup, depth = {}, {}, {}, 0
local frames, total_t, idle_t = 0, 0, 0
local fstart_t, fidle = nil, 0
local worst = {}                              -- {busy, frame, incl table}
local per_frame = {}
local tap = nil
local area_budget = tonumber(os.getenv("PROF_AREAS") or "")
local areas = {}                              -- area -> {n, busy, over, incl, self, oincl, oself}

local function on_read(offset, data, mask)
  local t = machine.time:as_double()
  if last_t then
    local dt = t - last_t
    selft[cur] = (selft[cur] or 0) + dt
    fself[cur] = (fself[cur] or 0) + dt
    if focus[cur] then
      focus_t[last_code] = (focus_t[last_code] or 0) + dt
      if heavy then focus_f[last_code] = (focus_f[last_code] or 0) + dt end
    end
    if cur == idle_sym then fidle = fidle + dt end
    for d = 1, depth do
      if not stk_dup[d] then
        local s = stk_sym[d]
        incl[s] = (incl[s] or 0) + dt
        fincl[s] = (fincl[s] or 0) + dt
      end
    end
  end
  last_t = t
  if offset >= cur_lo and offset < cur_hi and offset ~= cur_lo and not pending then last_code = offset; return end
  local i = find(offset)
  if not i then return end
  if not code[i] then
    reads[i] = (reads[i] or 0) + 1
    if i == dread_sym then dr_all[last_code] = (dr_all[last_code] or 0) + 1; dr_f[last_code] = (dr_f[last_code] or 0) + 1 end
    return
  end
  local sp = sp_reg.value
  while depth > 0 and stk_sp[depth] < sp do depth = depth - 1 end
  -- an entry: the function's first word fetched, then its second (a jump
  -- refills both prefetch words; a lone fetch of a first word is the
  -- prefetch past the previous function's rts). The entry SP is taken at the
  -- second fetch, after a jsr/bsr has pushed its return address.
  if pending and offset == lo[pending] + 2 and not (depth > 0 and stk_sym[depth] == pending and stk_sp[depth] == sp) then
    local dup = false
    for d = 1, depth do if stk_sym[d] == pending then dup = true end end
    depth = depth + 1
    stk_sym[depth], stk_sp[depth], stk_dup[depth] = pending, sp, dup
    calls[pending] = (calls[pending] or 0) + 1
  end
  pending = (offset == lo[i]) and i or nil
  cur, cur_lo, cur_hi = i, lo[i], hi[i]
  last_code = offset
end

local period = 1 / 59.637
function M.frame(f, area)
  if f == from then
    tap = space:install_read_tap(0x000000, 0x0FFFFF, "prof", on_read)
    fstart_t = machine.time:as_double()
    return
  end
  if not tap or f > to then return end
  local t = machine.time:as_double()
  local ft = t - fstart_t
  period = ft
  frames = frames + 1
  total_t = total_t + ft
  idle_t = idle_t + fidle
  local busy = ft - fidle
  per_frame[#per_frame + 1] = busy / ft
  if heavy then
    if dump_at[f] then
      local t = {}
      for a, v in pairs(focus_f) do t[a] = v end
      dumps[#dumps + 1] = {f, busy / ft, t, ft}
    end
    if busy / ft * 1000 >= heavy then
      heavy_n = heavy_n + 1
      for a, v in pairs(focus_f) do focus_h[a] = (focus_h[a] or 0) + v end
      for a, v in pairs(dr_f) do dr_h[a] = (dr_h[a] or 0) + v end
    end
    focus_f = {}
  end
  if area_budget and area then
    local A = areas[area]
    if not A then A = {n = 0, busy = 0, over = 0, maxb = 0, incl = {}, self = {}, oincl = {}, oself = {}}; areas[area] = A end
    local b = busy / ft * 1000
    A.n = A.n + 1; A.busy = A.busy + b
    if b > A.maxb then A.maxb = b end
    for i, v in pairs(fincl) do A.incl[i] = (A.incl[i] or 0) + v / ft * 1000 end
    for i, v in pairs(fself) do if i ~= idle_sym then A.self[i] = (A.self[i] or 0) + v / ft * 1000 end end
    if b > area_budget then
      A.over = A.over + 1
      for i, v in pairs(fincl) do A.oincl[i] = (A.oincl[i] or 0) + v / ft * 1000 end
      for i, v in pairs(fself) do if i ~= idle_sym then A.oself[i] = (A.oself[i] or 0) + v / ft * 1000 end end
    end
  end
  worst[#worst + 1] = {busy / ft, f, fincl, fself}
  table.sort(worst, function(a, b) return a[1] > b[1] end)
  if #worst > worst_n then worst[worst_n + 1] = nil end
  fincl = {}
  fself = {}
  dr_f = {}
  fidle = 0
  fstart_t = t
  if f == to and tap then
    tap:remove(); tap = nil
    if wins[win + 1] then win = win + 1; from, to = wins[win][1], wins[win][2]; last_t = nil; depth = 0; pending = nil end
  end
end

function M.report()
  local out = io.open(os.getenv("PROF_OUT") or "profile.txt", "w")
  local ft = total_t / math.max(frames, 1)
  local function pm(x) return x / math.max(frames, 1) / ft * 1000 end
  out:write(string.format("# maincpu clock %d Hz\n", cpu.clock or 0))
  out:write(string.format("# %d frames profiled (MAME frames %d-%d%s), %.3f ms each; busy %.1f per mille, idle %.1f\n",
    frames, (#wins > 0 and wins[1][1] or from) + 1, math.min(to, from + frames), #wins > 1 and string.format(", %d windows", #wins) or "",
    ft * 1000, pm(total_t - idle_t), pm(idle_t)))
  table.sort(per_frame)
  local function q(p) return per_frame[math.max(1, math.floor(#per_frame * p))] or 0 end
  out:write(string.format("# busy per frame: median %.1f, 90%% %.1f, 99%% %.1f, max %.1f per mille\n",
    q(0.5) * 1000, q(0.9) * 1000, q(0.99) * 1000, (per_frame[#per_frame] or 0) * 1000))
  local over = 0
  for _, b in ipairs(per_frame) do if b > 0.85 then over = over + 1 end end
  out:write(string.format("# frames over 850 per mille: %d\n", over))
  local g = {}
  for i, v in pairs(selft) do local k = grp[i] or "?"; g[k] = (g[k] or 0) + v end
  local rows = {}
  for k, v in pairs(g) do rows[#rows + 1] = {k, v} end
  table.sort(rows, function(a, b) return a[2] > b[2] end)
  out:write("\n## self time by object file (per mille of a frame, average)\n")
  for _, r in ipairs(rows) do out:write(string.format("%8.1f  %s\n", pm(r[2]), r[1])) end
  rows = {}
  for i, v in pairs(selft) do rows[#rows + 1] = {i, v} end
  table.sort(rows, function(a, b) return a[2] > b[2] end)
  out:write("\n## self time by function (per mille of a frame, average; calls per frame)\n")
  for k, r in ipairs(rows) do
    if k > 60 then break end
    out:write(string.format("%8.1f  %7.1f  %-28s %s\n", pm(r[2]), (calls[r[1]] or 0) / frames, name[r[1]] or "?", grp[r[1]] or "?"))
  end
  rows = {}
  for i, v in pairs(incl) do rows[#rows + 1] = {i, v} end
  table.sort(rows, function(a, b) return a[2] > b[2] end)
  out:write("\n## inclusive time by function (per mille of a frame, average; calls per frame)\n")
  for k, r in ipairs(rows) do
    if k > 80 then break end
    out:write(string.format("%8.1f  %7.1f  %-28s %s\n", pm(r[2]), (calls[r[1]] or 0) / frames, name[r[1]] or "?", grp[r[1]] or "?"))
  end
  rows = {}
  for i, v in pairs(reads) do rows[#rows + 1] = {i, v} end
  table.sort(rows, function(a, b) return a[2] > b[2] end)
  out:write("\n## ROM data reads per frame by symbol\n")
  for k, r in ipairs(rows) do
    if k > 20 then break end
    out:write(string.format("%8.1f  %s\n", r[2] / frames, name[r[1]] or "?"))
  end
  if dread_sym then
    out:write(string.format("\n## reads of %s by code address (per frame; then per frame busy %s or more)\n", dread_name, tostring(heavy)))
    local ad = {}
    for a, v in pairs(dr_all) do ad[#ad + 1] = {a, v} end
    table.sort(ad, function(x, y) return x[1] < y[1] end)
    for _, r in ipairs(ad) do out:write(string.format("%06x %9.3f %9.3f\n", r[1], r[2] / frames, heavy_n > 0 and (dr_h[r[1]] or 0) / heavy_n or 0)) end
  end
  for fi in pairs(focus) do
    out:write(string.format("\n## %s by code address (per mille of a frame, average; the word fetched last)\n", name[fi]))
    local ad = {}
    for a, v in pairs(focus_t) do if a >= lo[fi] and a < hi[fi] then ad[#ad + 1] = {a, v} end end
    table.sort(ad, function(x, y) return x[1] < y[1] end)
    for _, r in ipairs(ad) do out:write(string.format("%06x %7.2f\n", r[1], pm(r[2]))) end
    if heavy and heavy_n > 0 then
      out:write(string.format("\n## %s by code address over the %d frames busy %d or more (per mille of such a frame)\n", name[fi], heavy_n, heavy))
      ad = {}
      for a, v in pairs(focus_h) do if a >= lo[fi] and a < hi[fi] then ad[#ad + 1] = {a, v} end end
      table.sort(ad, function(x, y) return x[1] < y[1] end)
      for _, r in ipairs(ad) do out:write(string.format("%06x %7.2f\n", r[1], r[2] / heavy_n / ft * 1000)) end
    end
  end
  for _, d in ipairs(dumps) do
    for fi in pairs(focus) do
      out:write(string.format("\n## %s by code address in frame %d (busy %.1f; per mille of the frame)\n", name[fi], d[1], d[2] * 1000))
      local ad = {}
      for a, v in pairs(d[3]) do if a >= lo[fi] and a < hi[fi] then ad[#ad + 1] = {a, v} end end
      table.sort(ad, function(x, y) return x[1] < y[1] end)
      for _, r in ipairs(ad) do out:write(string.format("%06x %7.2f\n", r[1], r[2] / d[4] * 1000)) end
    end
  end
  if area_budget then
    local ks = {}
    for k in pairs(areas) do ks[#ks + 1] = k end
    table.sort(ks)
    local function top(t, n, cnt, lim)
      local r = {}
      for i, v in pairs(t) do if i ~= idle_sym then r[#r + 1] = {i, v} end end
      table.sort(r, function(a, b) return a[2] > b[2] end)
      local s = {}
      for k = 1, math.min(lim, #r) do s[#s + 1] = string.format("%s %.1f", name[r[k][1]] or "?", r[k][2] / cnt) end
      return table.concat(s, ", ")
    end
    out:write(string.format("\n## by area in play: frames, busy average and max, frames over %d; inclusive and self times (per mille, the area's average), then the same over its frames over %d\n", area_budget, area_budget))
    for _, k in ipairs(ks) do
      local A = areas[k]
      out:write(string.format("area %d: %d frames, busy avg %.1f max %.1f, over %d: %d\n", k, A.n, A.busy / A.n, A.maxb, area_budget, A.over))
      out:write("  incl: " .. top(A.incl, 30, A.n, 30) .. "\n")
      out:write("  self: " .. top(A.self, 30, A.n, 30) .. "\n")
      if A.over > 0 then
        out:write("  over incl: " .. top(A.oincl, 30, A.over, 30) .. "\n")
        out:write("  over self: " .. top(A.oself, 30, A.over, 30) .. "\n")
      end
    end
  end
  out:write("\n## worst frames: busy per mille, then the largest inclusive times (per mille)\n")
  for _, w in ipairs(worst) do
    local r2 = {}
    for i, v in pairs(w[3]) do r2[#r2 + 1] = {i, v} end
    table.sort(r2, function(a, b) return a[2] > b[2] end)
    local s = {}
    for k = 1, math.min(18, #r2) do s[#s + 1] = string.format("%s %.0f", name[r2[k][1]] or "?", r2[k][2] / ft * 1000) end
    out:write(string.format("frame %d busy %.1f: %s\n", w[2], w[1] * 1000, table.concat(s, ", ")))
    r2, s = {}, {}
    for i, v in pairs(w[4]) do if i ~= idle_sym then r2[#r2 + 1] = {i, v} end end
    table.sort(r2, function(a, b) return a[2] > b[2] end)
    for k = 1, math.min(12, #r2) do s[#s + 1] = string.format("%s %.0f", name[r2[k][1]] or "?", r2[k][2] / ft * 1000) end
    out:write(string.format("    self: %s\n", table.concat(s, ", ")))
  end
  out:close()
end

return M
