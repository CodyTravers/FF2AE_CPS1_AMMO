-- The options' difficulty $2000 held at POKE_OPT (default 2), written at the end of any frame it differs
-- (the ending's director reads it: 0 the credits at once, 1 the chain's game, 2 and 3 the harder
-- endings' scenes, $80:C6C1-$80:CCE7). The event goes to CAP_OUT/poke.txt. Then POKE_INNER (the
-- chain's wrapper, which runs session.lua).
local W = emu.memType.snesWorkRam
local out = os.getenv("CAP_OUT")
local log = io.open(out .. "/poke.txt", "a")
local opt = tonumber(os.getenv("POKE_OPT") or "2")
-- POKE_LEVEL=1: also the game's difficulty $ADD0 / $ADD1, which FF2's game start copies from
-- $2000 ($80:D662): the spawn masks ($82:E5B6) and enemy levels ($83:D872 / $83:D87A) of a game
-- started at that difficulty from the next area's start on
local level = os.getenv("POKE_LEVEL") == "1"
local addrs = level and { 0x2000, 0xADD0, 0xADD1 } or { 0x2000 }
emu.addEventCallback(function()
  for _, a in ipairs(addrs) do
    local was = emu.read(a, W)
    if was ~= opt then
      emu.write(a, opt, W)
      log:write(string.format("%d $%04X %02x -> %02x\n", emu.getState().frameCount, a, was, opt))
      log:flush()
    end
  end
end, emu.eventType.endFrame)
dofile(os.getenv("POKE_INNER"))
