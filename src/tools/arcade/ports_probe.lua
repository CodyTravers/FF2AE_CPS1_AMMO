-- MAME Lua: list every ioport field of the running machine (tag, name, type,
-- mask, default, DIP settings) and find where each digital input and each DIP
-- setting is read: for each one, set it, let a frame run, and diff the words
-- read from $800000-$8001FE against the baseline. Writes PROBE_OUT (tsv).
local out = io.open(os.getenv("PROBE_OUT") or "ports.tsv", "w")
local space = manager.machine.devices[":maincpu"].spaces["program"]
local LO, HI = 0x800000, 0x8001FE
local function snapshot()
  local t = {}
  for a = LO, HI, 2 do t[a] = space:read_u16(a) end
  return t
end
local function diff(a, b)
  local s = {}
  for k = LO, HI, 2 do
    if a[k] ~= b[k] then s[#s + 1] = string.format("%06x:%04x->%04x(x%04x)", k, a[k], b[k], a[k] ~ b[k]) end
  end
  return table.concat(s, " ")
end
local jobs, base = {}, nil
local frame = 0
for ptag, port in pairs(manager.machine.ioport.ports) do
  for fname, f in pairs(port.fields) do
    local sets = {}
    for v, n in pairs(f.settings or {}) do sets[#sets + 1] = string.format("%04x=%s", v, n) end
    table.sort(sets)
    out:write(string.format("field\t%s\t%s\t%s\tmask=%04x\tdef=%04x\t%s\n", ptag, fname, f.type_class or "",
      f.mask, f.defvalue, table.concat(sets, "|")))
    if f.is_digital_joystick or f.type_class == "player" or f.type_class == "misc" then
      jobs[#jobs + 1] = { kind = "in", f = f, tag = ptag, name = fname }
    elseif f.type_class == "dipswitch" or f.type_class == "config" then
      for v, n in pairs(f.settings or {}) do
        if v ~= f.defvalue then jobs[#jobs + 1] = { kind = "dip", f = f, tag = ptag, name = fname, v = v, vn = n } end
      end
    else
      jobs[#jobs + 1] = { kind = "in", f = f, tag = ptag, name = fname }
    end
  end
end
local j, phase = 0, 0
-- COINCTRL (hex): a word written to the coin control register $800030 every
-- frame (the lockout bits decide whether coins 1 and 2 reach IN0)
local coinctrl = tonumber(os.getenv("COINCTRL") or "", 16)
emu.register_frame_done(function()
  frame = frame + 1
  if coinctrl then space:write_u16(0x800030, coinctrl) end
  if frame < 60 then return end
  if not base then base = snapshot(); return end
  local job = jobs[j]
  if phase == 1 then                           -- the job's value has run one frame
    local d = diff(base, snapshot())
    out:write(string.format("probe\t%s\t%s\t%s\t%s\n", job.tag, job.name,
      job.kind == "dip" and string.format("%04x=%s", job.v, job.vn) or "on", d))
    if job.kind == "dip" then job.f.user_value = job.f.defvalue else job.f:clear_value() end
    phase = 2
    return
  end
  if phase == 2 then phase = 0; return end     -- one frame back at the default
  j = j + 1
  if j > #jobs then out:close(); manager.machine:exit(); return end
  job = jobs[j]
  if job.kind == "dip" then job.f.user_value = job.v else job.f:set_value(1) end
  phase = 1
end)
