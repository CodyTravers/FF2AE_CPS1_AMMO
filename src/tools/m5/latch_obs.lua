-- Observes how a CPS-1 game talks to its sound CPU: every 68000 write to the sound latches
-- ($800180-$800187 command, $800188-$80018F the second latch) and every Z80 write to the bank
-- latch ($F004), as "frame<TAB>what<TAB>offset<TAB>data"; per frame, the number of Z80 reads
-- of each latch ($F008, $F00A) as "frame<TAB>reads<TAB>n8<TAB>nA" when nonzero. LAT_LOG is the
-- output, LAT_FRAMES the run length; COIN_AT / START_AT (frame lists) press coin 1 / start 1
-- for 6 frames; HOLD_AT "frame:frames" holds button 1 (attack) in bursts from that frame.
local log = io.open(os.getenv("LAT_LOG"), "w")
local last = tonumber(os.getenv("LAT_FRAMES") or "3600")
local function set(s) local t = {} for v in string.gmatch(s or "", "%d+") do t[tonumber(v)] = true end return t end
local coin, start = set(os.getenv("COIN_AT")), set(os.getenv("START_AT"))
local hold0, holdn = string.match(os.getenv("HOLD_AT") or "", "(%d+):(%d+)")
hold0, holdn = tonumber(hold0), tonumber(holdn)
local frame, n8, na = 0, 0, 0
local main = manager.machine.devices[":maincpu"].spaces["program"]
local snd = manager.machine.devices[":audiocpu"].spaces["program"]
LAT_W = main:install_write_tap(0x800180, 0x80018f, "latw", function(offset, data, mask)
  log:write(string.format("%d\tw68k\t%06X\t%04X/%04X\n", frame, offset, data, mask))
end)
LAT_B = snd:install_write_tap(0xf004, 0xf004, "bankw", function(offset, data, mask)
  log:write(string.format("%d\tbank\t%04X\t%02X\n", frame, offset, data))
end)
LAT_R = snd:install_read_tap(0xf008, 0xf00a, "latr", function(offset, data, mask)
  if offset == 0xf008 then n8 = n8 + 1 elseif offset == 0xf00a then na = na + 1 end
end)
local function field(port, name)
  local p = manager.machine.ioport.ports[port]
  if not p then return nil end
  for _, f in pairs(p.fields) do if f.name == name then return f end end
end
local fcoin, fstart = field(":IN0", "Coin 1"), field(":IN0", "1 Player Start")
local fb1 = field(":IN1", "P1 Button 1")
emu.register_frame_done(function()
  if n8 + na > 0 then log:write(string.format("%d\treads\t%d\t%d\n", frame, n8, na)) end
  n8, na = 0, 0
  frame = frame + 1
  local c, s = false, false
  for f, _ in pairs(coin) do if frame >= f and frame < f + 6 then c = true end end
  for f, _ in pairs(start) do if frame >= f and frame < f + 6 then s = true end end
  if fcoin then fcoin:set_value(c and 1 or 0) end
  if fstart then fstart:set_value(s and 1 or 0) end
  if fb1 and hold0 then fb1:set_value((frame >= hold0 and frame < hold0 + holdn and frame % 8 < 3) and 1 or 0) end
  if frame >= last then log:close(); manager.machine:exit() end
end)
