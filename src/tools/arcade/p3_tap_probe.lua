-- MAME Lua probe (read-only, no game code): what the 68000 reads at $800176
-- (CPS-B-21 register $36, ffightae's player 3 port) on a given set, and
-- whether a Lua read tap can put a player 3 byte there.
--
-- 1. Lists the set's :IN2 port fields (name, mask), if it has one.
-- 2. Watches the CPU's reads of $800176 with a tap (count, last word) while
--    each :IN2 field is pressed in turn for 2 frames: the field -> bit map.
-- 3. Installs an injector tap (low byte := INJECT, default 0x5A) and checks
--    in both install orders whether a second (observer) tap sees the injected
--    word, i.e. whether the replaced value travels down the read path to the
--    CPU. A Lua read (space:read_u16) through the same path is logged too, for
--    sets whose program never reads $800176.
--
-- usage:
--   env PROBE_OUT=$PWD/out/arcade/p3_tap_sf2ce.tsv MAME_SCRIPT=$PWD/tools/arcade/p3_tap_probe.lua \
--     tools/mame/run_headless.sh sf2ce <MAME rompath> $PWD/out/arcade/mame_p3tap 99999
local out = io.open(os.getenv("PROBE_OUT") or "p3_tap.tsv", "w")
local inject = tonumber(os.getenv("INJECT") or "5A", 16)
local space = manager.machine.devices[":maincpu"].spaces["program"]
local A0, A1 = 0x800176, 0x800177

out:write(string.format("set\t%s\n", emu.romname()))
local in2 = manager.machine.ioport.ports[":IN2"]
local fields = {}
if in2 then
  for name, f in pairs(in2.fields) do
    fields[#fields + 1] = { name = name, f = f }
    out:write(string.format("in2_field\t%s\tmask=%04x\tdef=%04x\n", name, f.mask, f.defvalue))
  end
  table.sort(fields, function(a, b) return a.f.mask < b.f.mask end)
else
  out:write("in2_field\tnone (the set has no :IN2 port)\n")
end

-- observer: counts CPU (and Lua) reads of $800176 and keeps the last word
local seen = { n = 0, last = nil }
local function observer(offset, data, mask) seen.n = seen.n + 1; seen.last = data end
local obs = space:install_read_tap(A0, A1, "p3probe_obs", observer)

local frame, step, phase = 0, 0, "fields"
local base_n, base_word
local inj, obs2
local function injector(offset, data, mask) return (data & 0xFF00) | inject end

emu.register_frame_done(function()
  frame = frame + 1
  if frame < 120 then return end                 -- let the program boot
  if phase == "fields" then
    if step == 0 then
      base_n, base_word = seen.n, seen.last
      out:write(string.format("baseline\treads_by_frame_120=%d\tlast=%s\n", seen.n,
        seen.last and string.format("%04x", seen.last) or "none"))
    end
    -- each field: press 2 frames, log, release 2 frames
    local k, sub = step // 4 + 1, step % 4
    if k > #fields then phase = "inject_a"; step = 0; return end
    local fld = fields[k]
    if sub == 0 then fld.f:set_value(1); seen.last = nil
    elseif sub == 2 then
      out:write(string.format("press\t%s\tmask=%04x\tcpu_word=%s\n", fld.name, fld.f.mask,
        seen.last and string.format("%04x", seen.last) or "no read"))
      fld.f:clear_value()
    end
    step = step + 1
    return
  end
  if phase == "inject_a" then
    -- order A: observer installed first, injector second
    if step == 0 then inj = space:install_read_tap(A0, A1, "p3probe_inj", injector); seen.last = nil end
    if step == 2 then
      local cpu = seen.last
      local lua = space:read_u16(A0)
      out:write(string.format("inject\torder=observer_then_injector\tobserver_saw=%s\tlua_read=%04x\twant_low=%02x\n",
        cpu and string.format("%04x", cpu) or "no read", lua, inject))
      inj:remove(); obs:remove()
      phase = "inject_b"; step = 0
      return
    end
    step = step + 1
    return
  end
  if phase == "inject_b" then
    -- order B: injector installed first, observer second
    if step == 0 then
      inj = space:install_read_tap(A0, A1, "p3probe_inj", injector)
      obs2 = space:install_read_tap(A0, A1, "p3probe_obs2", observer)
      seen.last = nil
    end
    if step == 2 then
      local cpu = seen.last
      local lua = space:read_u16(A0)
      out:write(string.format("inject\torder=injector_then_observer\tobserver_saw=%s\tlua_read=%04x\twant_low=%02x\n",
        cpu and string.format("%04x", cpu) or "no read", lua, inject))
      out:write(string.format("total_reads\t%d\n", seen.n))
      out:close()
      manager.machine:exit()
      return
    end
    step = step + 1
  end
end)
