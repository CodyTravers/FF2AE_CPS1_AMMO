-- A boss's low-health attacks, reached by lowering its health: once the boss (the active slot with
-- descriptor POKE_DESC, default $CB00 (type $0E), and sub-type 0) has left its entrance (state 2), its
-- health +6D is set to POKE_HP (default $90) once, when higher; FF2 picks the boss's attack scripts by
-- its health ($0E: above $90 from $83:F457, else $83:F477). The event goes to CAP_OUT/poke.txt. Then
-- POKE_INNER (the chain's wrapper, which runs session.lua).
local W = emu.memType.snesWorkRam
local out = os.getenv("CAP_OUT")
local log = io.open(out .. "/poke.txt", "a")
local desc = tonumber(os.getenv("POKE_DESC") or "cb00", 16)
local hp = tonumber(os.getenv("POKE_HP") or "90", 16)
local done = false
local function rd(a) return emu.read(a, W) end
local function w16(a) return rd(a) | (rd(a + 1) << 8) end
emu.addEventCallback(function()
  if done then return end
  for i = 0, 13 do
    local b = 0x1170 + i * 0xB7
    if rd(b) & 0x80 ~= 0 and w16(b + 1) == desc and rd(b + 4) == 0 and rd(b + 5) ~= 2 then
      local h = w16(b + 0x6D)
      if h > hp then emu.write(b + 0x6D, hp & 0xFF, W); emu.write(b + 0x6E, hp >> 8, W) end
      log:write(string.format("%d slot %04x health %04x -> %04x\n", emu.getState().frameCount, b, h, math.min(h, hp)))
      log:flush()
      done = true
      return
    end
  end
end, emu.eventType.endFrame)
dofile(os.getenv("POKE_INNER"))
