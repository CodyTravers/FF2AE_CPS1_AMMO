-- FF2 sound state capture for milestone 5: runs tools/capture/session.lua (menus and the
-- play bot) and adds, each frame, the sound driver's 8 voice pointers (ARAM $00-$0F) to
-- spc_trace.tsv, and at each frame in SPC_AT (comma list) the SPC700 RAM (64 KB), the DSP
-- registers (128 bytes) and the SPC700/timer state (spc_<frame>.ram/.dsp/.state).
-- SPC_STOP: frame to stop at.
local P = os.getenv("HOME") .. "/projects/ff2-arcade-cps1"
dofile(P .. "/tools/capture/session.lua")
local out = os.getenv("CAP_OUT")
local at = {}
for v in string.gmatch(os.getenv("SPC_AT") or "", "%d+") do at[tonumber(v)] = true end
local stop = tonumber(os.getenv("SPC_STOP") or "0")
local RAM = emu.memType.spcRam or emu.memType.spcMemory
local DSP = emu.memType.spcDspRegisters
local tr = io.open(out .. "/spc_trace.tsv", "w")
do
  local ks = {}
  for k, v in pairs(emu.memType) do ks[#ks + 1] = k .. "=" .. tostring(v) end
  table.sort(ks)
  local g = io.open(out .. "/memtypes.txt", "w"); g:write(table.concat(ks, "\n"), "\n"); g:close()
end
local function dump(name, mt, n)
  local t = {}
  for i = 0, n - 1 do t[#t + 1] = string.char(emu.read(i, mt)) end
  local g = io.open(name, "wb"); g:write(table.concat(t)); g:close()
end
emu.addEventCallback(function()
  local fc = emu.getState().frameCount
  local row = { tostring(fc) }
  for i = 0, 15 do row[#row + 1] = string.format("%02X", emu.read(i, RAM)) end
  tr:write(table.concat(row, "\t"), "\n")
  if at[fc] then
    local p = string.format("%s/spc_%06d", out, fc)
    dump(p .. ".ram", RAM, 65536)
    if DSP then dump(p .. ".dsp", DSP, 128) end
    local st = emu.getState(); local t = {}
    for k, v in pairs(st) do
      local l = k:lower()
      if l:find("^spc") or l:find("dsp") then t[#t + 1] = k .. "\t" .. tostring(v) end
    end
    table.sort(t)
    local g = io.open(p .. ".state", "w"); g:write(table.concat(t, "\n"), "\n"); g:close()
  end
  if stop > 0 and fc >= stop then tr:close(); emu.stop(0) end
end, emu.eventType.endFrame)
