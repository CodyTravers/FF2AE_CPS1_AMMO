-- FF2 from power-on, no input (the attract): a save state <CAP_OUT>/fNNNN.mss for each frame in
-- T_SAVES ("a,b,...", Mesen's frame count), and every CPU write to APU port 0 ($2140) logged as
-- frame / value in <CAP_OUT>/port0.tsv. Run with tools/m5/mesen_run.sh.
local out = os.getenv("CAP_OUT")
local saves, last = {}, 0
for n in string.gmatch(os.getenv("T_SAVES") or "", "%d+") do saves[tonumber(n)] = true; if tonumber(n) > last then last = tonumber(n) end end
emu.addEventCallback(function() emu.setInput({}, 0) end, emu.eventType.inputPolled)
local log = io.open(out .. "/port0.tsv", "w")
emu.addMemoryCallback(function(a, v)
  log:write(string.format("%d\t%02X\n", emu.getState().frameCount, v)); log:flush()
end, emu.callbackType.write, 0x2140, 0x2140, emu.cpuType.snes, emu.memType.snesMemory)
-- Mesen allows save states only inside a main-CPU exec callback: $00:8008 runs once a frame
local want = nil
emu.addMemoryCallback(function()
  if want then
    local g = io.open(string.format("%s/f%04d.mss", out, want), "wb"); g:write(emu.createSavestate()); g:close()
    want = nil
  end
end, emu.callbackType.exec, 0x008008, 0x008008)
emu.addEventCallback(function()
  local f = emu.getState().frameCount
  if saves[f] then want = f end
  if f > last then log:close(); emu.stop(0) end
end, emu.eventType.endFrame)
