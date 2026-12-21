-- The final boss's (type $0F, descriptor $D5CF) low-health paths: once it has left its entrance
-- (state 2) its health +6D is set to POKE_HP (default $98, below the $9A where it starts leaping back
-- to the shrine) once; from then on, for IDLE frames (default 900), both players' pads are held
-- empty (the bots would hold and knee it at once), so it leaps, follows its scripts and leaps back
-- (state 6, +9B set); then the bots fight again and knock it down at zero health, which after the
-- leap back is its fall off the shrine ($81:DFC5). POKE_HP=0 leaves its health (its scripts' leaps need
-- $9A or more); KILL_AFTER_LEAP=1 sets it to 1 once +9B is set and the pads are back (with session.lua's
-- BOT_HUNT_ANY=1 the bots go for it, its +65 being 2 by then). Events go to CAP_OUT/poke.txt. Then POKE_INNER
-- (the chain's wrapper, which runs session.lua: BOT_PAUSE_UNTIL holds its pads empty).
local W = emu.memType.snesWorkRam
local out = os.getenv("CAP_OUT")
local log = io.open(out .. "/poke.txt", "a")
local hp = tonumber(os.getenv("POKE_HP") or "98", 16)          -- 0: health left as it is
local kill = os.getenv("KILL_AFTER_LEAP") == "1"                -- health 1 once +9B is set and the pads are back
-- OCC_SCRIPT=1: while the boss dashes (state 8, sub-state $0E) its script position beside its target
-- ($83:DBAD + its +92) reads as taken, so it tries the other side ($81:8719): free on its odd dashes,
-- taken too on its even ones
local occ_script = os.getenv("OCC_SCRIPT") == "1"
local idle = tonumber(os.getenv("IDLE") or "900")
local done, idle_until = false, nil
BOT_PAUSE_UNTIL = nil
local function rd(a) return emu.read(a, W) end
local function w16(a) return rd(a) | (rd(a + 1) << 8) end
emu.addEventCallback(function()
  if done then return end
  for i = 0, 13 do
    local b = 0x1170 + i * 0xB7
    if rd(b) & 0x80 ~= 0 and w16(b + 1) == 0xD5CF and rd(b + 5) ~= 2 then
      local h = w16(b + 0x6D)
      if hp > 0 and h > hp then emu.write(b + 0x6D, hp & 0xFF, W); emu.write(b + 0x6E, hp >> 8, W) end
      local f = emu.getState().frameCount
      idle_until = f + idle
      BOT_PAUSE_UNTIL = idle_until                                -- session.lua's bot then presses nothing
      log:write(string.format("%d slot %04x health %04x -> %04x, pads empty to %d\n", f, b, h, math.min(h, hp), idle_until))
      log:flush()
      done = true
      return
    end
  end
end, emu.eventType.endFrame)
local dashes, dashing = 0, false
emu.addEventCallback(function()
  if not occ_script then return end
  for i = 0, 13 do
    local b = 0x1170 + i * 0xB7
    if rd(b) & 0x80 ~= 0 and w16(b + 1) == 0xD5CF then
      local now = rd(b + 5) == 8 and rd(b + 6) == 0x0E
      if now and not dashing then dashes = dashes + 1 end
      dashing = now
      if now then
        local t = w16(b + 0x8F)
        local p = emu.read(0x1DBAD + rd(b + 0x92), emu.memType.snesPrgRom)   -- $83:DBAD (LoROM)
        emu.write(t + 0x9A + p, 1, W)
        emu.write(t + 0x9A + (p ~ 1), dashes % 2 == 0 and 1 or 0, W)
      end
    end
  end
end, emu.eventType.endFrame)
local killed = false
emu.addEventCallback(function()
  if not (kill and done and not killed and emu.getState().frameCount >= idle_until) then return end
  for i = 0, 13 do
    local b = 0x1170 + i * 0xB7
    if rd(b) & 0x80 ~= 0 and w16(b + 1) == 0xD5CF and rd(b + 0x9B) ~= 0 and rd(b + 5) ~= 0 then
      emu.write(b + 0x6D, 1, W); emu.write(b + 0x6E, 0, W)
      log:write(string.format("%d slot %04x health -> 1 (+9B set)\n", emu.getState().frameCount, b))
      log:flush()
      killed = true
      return
    end
  end
end, emu.eventType.endFrame)
dofile(os.getenv("POKE_INNER"))
