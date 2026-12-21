-- Check of the pack's HBMAME ff2ae through its launcher (native player 3, the DIP banks as the launcher's cfg sets them):
--   launch.sh <2|3> -video none -sound none -nothrottle -autoboot_script rc_hbmame_check.lua
-- RC_BANKC: bank C's byte as read at $80001E bits 8-15 (hex; default FF); RC_EXPECT_JOIN: 1 when 3 Players Start must
-- bring player 3 in (the 3-player cabinet), 0 when it must not.
-- * $800176 idle reads $FF in its low byte; banks A, B read $FF, bank C RC_BANKC;
-- * each :IN2 field set through the field reads its bit low at $800176 (low byte) and only it;
-- * Coin 3 held 6 frames gives a credit (Stats + 252); 3 Players Start changes player 3's state (Stats + 258) or not.
-- Prints "rc_hbmame PASS" or "rc_hbmame FAIL <n>" and exits.
local m = manager.machine
local space = m.devices[":maincpu"].spaces["program"]
local S = 0xFFF800
local fails = {}
local function fail(s) fails[#fails + 1] = s; print("rc_hbmame: " .. s) end
local bankc = tonumber(os.getenv("RC_BANKC") or "FF", 16)
local join = os.getenv("RC_EXPECT_JOIN") ~= "0"
local P3 = { { "P3 Right", 0x01 }, { "P3 Left", 0x02 }, { "P3 Down", 0x04 }, { "P3 Up", 0x08 },
  { "P3 Button 1", 0x10 }, { "P3 Button 2", 0x20 }, { "Coin 3", 0x40 }, { "3 Players Start", 0x80 } }
local in2 = m.ioport.ports[":IN2"]
local function field(n) return in2 and in2.fields[n] end
if not in2 then fail("no :IN2 port") end

local frame, credits0, p3st0 = 0
local T0 = 900
local T1 = T0 + 2 * #P3 + 2
local function step()
  frame = frame + 1
  if frame == T0 then
    if space:read_u32(S) ~= 0x46463253 then fail("no Stats block at $FFF800") end
    print(string.format("rc_hbmame: system %s; $800176 $%04X; DSW $%04X $%04X $%04X", emu.romname(),
      space:read_u16(0x800176), space:read_u16(0x80001A), space:read_u16(0x80001C), space:read_u16(0x80001E)))
    if space:read_u16(0x800176) & 0xFF ~= 0xFF then fail("idle $800176") end
    for i, a in ipairs({ 0x80001A, 0x80001C, 0x80001E }) do
      local want = i == 3 and bankc or 0xFF
      if space:read_u16(a) >> 8 ~= want then fail(string.format("$%06X high byte not $%02X", a, want)) end
    end
  end
  if frame >= T0 and frame < T0 + 2 * #P3 then
    local e = P3[(frame - T0) // 2 + 1]
    local f = field(e[1])
    if not f then if (frame - T0) % 2 == 0 then fail("no field " .. e[1]) end
    elseif (frame - T0) % 2 == 0 then f:set_value(1) else
      local v = space:read_u16(0x800176)
      f:clear_value()
      print(string.format("rc_hbmame: %-16s held -> $800176 $%04X", e[1], v))
      if v & 0xFF ~= 0xFF & ~e[2] then fail(e[1] .. " read wrong") end
    end
  elseif frame == T1 then
    credits0, p3st0 = space:read_u16(S + 252), space:read_u16(S + 258)
    field("Coin 3"):set_value(1)
  elseif frame == T1 + 6 then
    field("Coin 3"):clear_value()
  elseif frame == T1 + 60 then
    local c = space:read_u16(S + 252)
    print(string.format("rc_hbmame: after Coin 3: credits %d (before %d)", c, credits0))
    if join and c ~= credits0 + 1 then fail("Coin 3 gave no credit") end
    if not join and c ~= credits0 then fail("Coin 3 gave a credit on a 2-player cabinet") end
    field("3 Players Start"):set_value(1)
  elseif frame == T1 + 66 then
    field("3 Players Start"):clear_value()
  elseif frame == T1 + 180 then
    local st = space:read_u16(S + 258)
    print(string.format("rc_hbmame: after 3 Players Start: player 3 state $%04X (before $%04X), want %s", st, p3st0,
      join and "joined" or "not joined"))
    if join and st == p3st0 then fail("player 3 did not join") end
    if not join and st ~= p3st0 then fail("player 3 joined a 2-player cabinet") end
    print(#fails == 0 and "rc_hbmame PASS" or ("rc_hbmame FAIL " .. #fails))
    m:exit()
  end
end
emu.register_frame_done(function()
  local ok, e = pcall(step)
  if not ok then fail("lua error: " .. tostring(e)) end
end)
