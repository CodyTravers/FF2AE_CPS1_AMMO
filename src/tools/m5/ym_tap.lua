-- Logs every YM2151 and OKI write of a CPS-1 set's sound CPU (Z80 $F000/$F001, $F002) as
-- "frame<TAB>reg<TAB>value" (OKI as reg "oki") to YM_LOG, and exits after YM_FRAMES frames.
-- COIN_AT / START_AT (frame lists) press coin 1 / player 1 start for 6 frames.
local log = io.open(os.getenv("YM_LOG"), "w")
local last = tonumber(os.getenv("YM_FRAMES") or "3600")
local function set(s) local t = {} for v in string.gmatch(s or "", "%d+") do t[tonumber(v)] = true end return t end
local coin, start = set(os.getenv("COIN_AT")), set(os.getenv("START_AT"))
local frame, addr = 0, 0
local sp = manager.machine.devices[":audiocpu"].spaces["program"]
M5_TAP = sp:install_write_tap(0xf000, 0xf002, "m5ym", function(offset, data, mask)
  if offset == 0xf000 then addr = data
  elseif offset == 0xf001 then log:write(string.format("%d\t%02X\t%02X\n", frame, addr, data))
  else log:write(string.format("%d\toki\t%02X\n", frame, data)) end
end)
local function field(port, name)
  local p = manager.machine.ioport.ports[port]
  if not p then return nil end
  for _, f in pairs(p.fields) do if f.name == name then return f end end
end
local fcoin, fstart = field(":IN0", "Coin 1"), field(":IN0", "1 Player Start")
local hold = {}
emu.register_frame_done(function()
  frame = frame + 1
  for f, _ in pairs(coin) do if frame >= f and frame < f + 6 then hold.c = true end end
  for f, _ in pairs(start) do if frame >= f and frame < f + 6 then hold.s = true end end
  if fcoin then fcoin:set_value(hold.c and 1 or 0) end
  if fstart then fstart:set_value(hold.s and 1 or 0) end
  hold = {}
  if frame >= last then log:close(); manager.machine:exit() end
end)
