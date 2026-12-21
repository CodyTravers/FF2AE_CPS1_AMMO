-- Check of the ff2ae plugin (tools/mame/plugins/ff2ae) on MAME's megaman with this game's set, no board.lua:
--   mame megaman -rompath <dir holding megaman.zip> -plugin ff2ae -cfg_directory <scratch> \
--     -autoboot_script tools/release/rc_plugin_check.lua
-- * the plugin is active (_G.ff2ae_plugin), $800176 reads $00FF idle, the DIP banks read $FF at $80001A/C/E bits
--   8-15 (megaman's defaults untouched; bank C $EF with FF2AE_PLAYERS=3, switch C5 On);
-- * the default sequence of each general input type the plugin reads (P3 Right .. P3 Button 2, Coin 3,
--   3 Players Start, Service) is printed;
-- * each player 3 type is assigned a sequence that reads held ("NOT KEYCODE_SCRLOCK", through ioport:set_type_seq,
--   as the general input menu would): $800176 must read that bit low and only it, then idle again;
-- * Coin 3 held 6 frames gives a credit (Stats + 252), 3 Players Start then changes player 3's state (Stats + 258);
--   with RC_EXPECT_JOIN=0 (a 2-player cabinet) neither may happen;
-- * the Service type held one frame and released: $800018 bit 14 stays low (the toggle), held again: high;
-- * megaman's :DSWA/B/C and :IN0 fields are listed (mask, default, settings); a DSWC field set away from its
--   default reaches $80001E with its own bits, the other switches stay Off; restored, the bank reads $FF again.
-- Prints "rc_plugin PASS" or "rc_plugin FAIL <n>" and exits.
local m = manager.machine
local io, inp = m.ioport, m.input
local space = m.devices[":maincpu"].spaces["program"]
local S = 0xFFF800
local fails = {}
local function fail(s) fails[#fails + 1] = s; print("rc_plugin: " .. s) end
local held = inp:seq_from_tokens("NOT KEYCODE_SCRLOCK")

local TOKENS = { { "P3_JOYSTICK_RIGHT", 0x01 }, { "P3_JOYSTICK_LEFT", 0x02 }, { "P3_JOYSTICK_DOWN", 0x04 },
  { "P3_JOYSTICK_UP", 0x08 }, { "P3_BUTTON1", 0x10 }, { "P3_BUTTON2", 0x20 }, { "COIN3", 0x40 }, { "START3", 0x80 } }
local types, saved = {}, {}
for _, t in ipairs(TOKENS) do
  local ty, pl = io:token_to_input_type(t[1])
  types[#types + 1] = { tok = t[1], mask = t[2], type = ty, player = pl }
  saved[t[1]] = io:type_seq(ty, pl)
end
local svc_type = io:token_to_input_type("SERVICE")
saved.SERVICE = io:type_seq(svc_type, 0)
local function hold(e, on) io:set_type_seq(e.type, e.player, "standard", on and held or saved[e.tok]) end
local function by(tok) for _, e in ipairs(types) do if e.tok == tok then return e end end end
local svc = { tok = "SERVICE", type = svc_type, player = 0 }

local function list_fields()
  for _, tag in ipairs({ ":IN0", ":DSWA", ":DSWB", ":DSWC" }) do
    local p = m.ioport.ports[tag]
    if not p then print("rc_plugin: no port " .. tag) else
      local fs = {}
      for _, f in pairs(p.fields) do fs[#fs + 1] = f end
      table.sort(fs, function(a, b) return a.mask < b.mask end)
      for _, f in ipairs(fs) do
        local set = {}
        for v, s in pairs(f.settings or {}) do set[#set + 1] = string.format("%02X %s", v, s) end
        table.sort(set)
        print(string.format("rc_plugin: field %s %02X %-28s default %02X%s", tag, f.mask, f.name, f.defvalue,
          #set > 0 and (": " .. table.concat(set, ", ")) or ""))
      end
    end
  end
end

local function seqs()
  for _, e in ipairs(types) do
    print(string.format("rc_plugin: default %-18s %s", e.tok, inp:seq_to_tokens(saved[e.tok])))
  end
  print(string.format("rc_plugin: default %-18s %s", "SERVICE", inp:seq_to_tokens(saved.SERVICE)))
end

local join = os.getenv("RC_EXPECT_JOIN") ~= "0"   -- 0: a 2-player cabinet, coin 3 and start 3 ignored
local C = os.getenv("FF2AE_PLAYERS") == "3" and 0xEF or 0xFF   -- bank C as pinned: C5 On for 3 players
local frame, credits0, p3st0, dipf, dipw = 0
local T0 = 900
local T1 = T0 + 2 * #types + 2
local T2 = T1 + 200
local function step()
  frame = frame + 1
  if frame == T0 then
    local st = _G.ff2ae_plugin
    if not (st and st.active) then fail("plugin not active") end
    if space:read_u32(S) ~= 0x46463253 then fail("no Stats block at $FFF800") end
    print(string.format("rc_plugin: system %s; $800176 $%04X; DSW $%04X $%04X $%04X; $800018 $%04X; credits %d",
      emu.romname(), space:read_u16(0x800176), space:read_u16(0x80001A), space:read_u16(0x80001C),
      space:read_u16(0x80001E), space:read_u16(0x800018), space:read_u16(S + 252)))
    if space:read_u16(0x800176) ~= 0x00FF then fail("idle $800176 not $00FF") end
    for i, a in ipairs({ 0x80001A, 0x80001C, 0x80001E }) do
      local want = i == 3 and C or 0xFF
      if space:read_u16(a) >> 8 ~= want then fail(string.format("$%06X high byte not $%02X", a, want)) end
    end
    if space:read_u16(0x800018) & 0x4000 == 0 then fail("test switch on at start") end
    seqs()
    list_fields()
  end
  if frame >= T0 and frame < T0 + 2 * #types then
    local e = types[(frame - T0) // 2 + 1]
    if (frame - T0) % 2 == 0 then hold(e, true) else
      local v = space:read_u16(0x800176)
      hold(e, false)
      print(string.format("rc_plugin: %-18s held -> $800176 $%04X (want $00%02X)", e.tok, v, 0xFF & ~e.mask))
      if v ~= (0xFF & ~e.mask) then fail(e.tok .. " read wrong") end
    end
  elseif frame == T1 then
    if space:read_u16(0x800176) ~= 0x00FF then fail("idle not restored") end
    credits0, p3st0 = space:read_u16(S + 252), space:read_u16(S + 258)
    hold(by("COIN3"), true)
  elseif frame == T1 + 6 then
    hold(by("COIN3"), false)
  elseif frame == T1 + 60 then
    local c = space:read_u16(S + 252)
    print(string.format("rc_plugin: after Coin 3: credits %d (before %d)", c, credits0))
    if join and c ~= credits0 + 1 then fail("Coin 3 gave no credit") end
    if not join and c ~= credits0 then fail("Coin 3 gave a credit on a 2-player cabinet") end
    hold(by("START3"), true)
  elseif frame == T1 + 66 then
    hold(by("START3"), false)
  elseif frame == T1 + 180 then
    local st = space:read_u16(S + 258)
    print(string.format("rc_plugin: after 3 Players Start: player 3 state $%04X (before $%04X), want %s", st, p3st0,
      join and "joined" or "not joined"))
    if join and st == p3st0 then fail("3 Players Start: player 3 did not join") end
    if not join and st ~= p3st0 then fail("player 3 joined a 2-player cabinet") end
  elseif frame == T2 then
    hold(svc, true)
  elseif frame == T2 + 2 then
    hold(svc, false)
  elseif frame == T2 + 10 then
    local v = space:read_u16(0x800018)
    print(string.format("rc_plugin: Service pressed and released -> $800018 $%04X (bit 14 low = test on)", v))
    if v & 0x4000 ~= 0 then fail("test switch did not latch on") end
    hold(svc, true)
  elseif frame == T2 + 12 then
    hold(svc, false)
  elseif frame == T2 + 20 then
    local v = space:read_u16(0x800018)
    print(string.format("rc_plugin: Service pressed again -> $800018 $%04X", v))
    if v & 0x4000 == 0 then fail("test switch did not latch off") end
    local p = m.ioport.ports[":DSWC"]
    if p then
      for _, f in pairs(p.fields) do
        if not dipf or f.mask < dipf.mask then
          for val in pairs(f.settings or {}) do if val ~= f.defvalue then dipf = f; dipw = val; break end end
        end
      end
    end
    if not dipf then fail("no DSWC field to set") else
      print(string.format("rc_plugin: DSWC %s (mask %02X) set to %02X (%s)", dipf.name, dipf.mask, dipw,
        dipf.settings[dipw]))
      dipf.user_value = dipw
    end
  elseif frame == T2 + 22 and dipf then
    local w = space:read_u16(0x80001E) >> 8
    local want = (C & ~dipf.mask) | dipw
    print(string.format("rc_plugin: $80001E high byte $%02X (want $%02X)", w, want))
    if w ~= want then fail("DIP menu change did not reach the game") end
    dipf.user_value = dipf.defvalue
  elseif frame == T2 + 24 then
    local w = space:read_u16(0x80001E) >> 8
    print(string.format("rc_plugin: restored -> $80001E high byte $%02X", w))
    if w ~= C then fail(string.format("bank C not back to $%02X", C)) end
    print(#fails == 0 and "rc_plugin PASS" or ("rc_plugin FAIL " .. #fails))
    m:exit()
  end
end
emu.register_frame_done(function()
  local ok, e = pcall(step)
  if not ok then fail("lua error: " .. tostring(e)) end
end)
