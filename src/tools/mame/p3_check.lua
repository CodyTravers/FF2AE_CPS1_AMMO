-- Check of player 3 through MAME's own input settings, with the ff2ae_p3 plugin (no board.lua):
--   mame megaman -rompath <set dir> -pluginspath "<MAME's plugins>;tools/mame/plugins" -plugin ff2ae_p3 \
--     -cfg_directory <scratch> -autoboot_script tools/mame/p3_check.lua
-- or through the script path (p3_play.lua, board.lua's taps; no plugin): P3_PLAY=1 in the environment.
-- Either way with FF2AE_PLAYERS=3 (switch C5 On, the 3-player cabinet): with C5 Off, the factory setting, the game
-- takes coin 3 and Start 3 as released.
-- Each of the 8 player 3 input types (P3 Right .. P3 Button 2, Coin 3, 3 Players Start) is assigned, through
-- ioport:set_type_seq as the general input menu would, a sequence that reads held ("NOT KEYCODE_SCRLOCK"); $800176
-- must then read that bit low and only it (a frame later), and its default comes back after (the game sees these
-- too: Coin 3 and 3 Players Start there already coin and open player 3's select). Then Coin 3 and 3 Players Start
-- are held for 6 frames each the same way: the shell must take the credit (Stats + 252) and player 3's state
-- (Stats + 258) must change. Prints "p3_check PASS" or "p3_check FAIL ..." and exits.
-- Run it with a scratch -cfg_directory: MAME saves the general settings on exit (each is restored first anyway).
local m = manager.machine
local io, inp = m.ioport, m.input
local space = m.devices[":maincpu"].spaces["program"]
local here = debug.getinfo(1, "S").source:sub(2):match("^(.*)/[^/]*$")
local p3 = dofile(here .. "/plugins/ff2ae_p3/p3.lua")
local S = 0xFFF800
local held = inp:seq_from_tokens("NOT KEYCODE_SCRLOCK")
local types = p3.types()
local fails = {}
local function fail(s) fails[#fails + 1] = s; print("p3_check: " .. s) end
local saved = {}
for _, e in ipairs(types) do saved[e[4]] = io:type_seq(e[2], e[3]) end
local function hold(e, on) io:set_type_seq(e[2], e[3], "standard", on and held or saved[e[4]]) end
local function by(tok) for _, e in ipairs(types) do if e[4] == tok then return e end end end

local via_script = os.getenv("P3_PLAY") == "1"     -- the -autoboot_script path: p3_play.lua (board.lua's taps)
if os.getenv("FF2AE_PLAYERS") ~= "3" then fail("FF2AE_PLAYERS=3 not set: C5 Off, the 2-player cabinet ignores coin 3 and Start 3") end
if via_script then dofile(here .. "/p3_play.lua") end

local frame, credits0, p3st0 = 0
local T0 = 900                                      -- the attract; type i held at T0 + 2i, read a frame later
local T1 = T0 + 2 * #types + 2
emu.register_frame_done(function()
  frame = frame + 1
  if frame == T0 then
    if not (_G.ff2ae_p3_taps or (via_script and _G.p3_play_board and _G.p3_play_board.p3_by_tap)) then
      fail("no player 3 tap active (plugin off, not megaman, or no FF2 AE signature)")
    end
    if space:read_u32(S) ~= 0x46463253 then fail("no Stats block at $FFF800") end
    local idle = space:read_u16(0x800176)
    print(string.format("p3_check: %s; $800176 idle $%04X; credits %d, player 3 state $%04X", via_script and
      "p3_play.lua" or "plugin", idle, space:read_u16(S + 252), space:read_u16(S + 258)))
    if idle ~= 0x00FF then fail(string.format("idle read $%04X, want $00FF", idle)) end
  end
  local i = (frame - T0) // 2 + 1
  if frame >= T0 and frame < T0 + 2 * #types then
    local e = types[i]
    if (frame - T0) % 2 == 0 then
      hold(e, true)
    else
      local v = space:read_u16(0x800176)
      hold(e, false)
      local want = 0xFF & ~e[1]
      print(string.format("p3_check: %-18s held -> $800176 $%04X (want $%04X), seq default %s", e[4], v, want,
        inp:seq_to_tokens(io:type_seq(e[2], e[3]))))
      if v ~= want then fail(e[4] .. " read wrong") end
    end
  elseif frame == T1 then
    if space:read_u16(0x800176) ~= 0x00FF then fail("defaults not restored") end
    credits0, p3st0 = space:read_u16(S + 252), space:read_u16(S + 258)
    print(string.format("p3_check: credits %d, player 3 state $%04X", credits0, p3st0))
    hold(by("COIN3"), true)
  elseif frame == T1 + 6 then
    hold(by("COIN3"), false)
  elseif frame == T1 + 60 then
    local c = space:read_u16(S + 252)
    print(string.format("p3_check: after Coin 3: credits %d", c))
    if c ~= credits0 + 1 then fail("Coin 3 gave no credit") end
    hold(by("START3"), true)
  elseif frame == T1 + 66 then
    hold(by("START3"), false)
  elseif frame == T1 + 180 then
    local st = space:read_u16(S + 258)
    print(string.format("p3_check: after 3 Players Start: player 3 state $%04X, credits %d, mode %d", st,
      space:read_u16(S + 252), space:read_u16(S + 250)))
    if st == p3st0 then fail("3 Players Start: player 3 did not join") end
    print(#fails == 0 and "p3_check PASS" or ("p3_check FAIL " .. #fails))
    m:exit()
  end
end)
