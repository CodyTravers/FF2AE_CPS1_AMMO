-- The score table's initials entry and the table after it, recorded: runs tools/mame/sandbox.lua
-- (SANDBOX_PLAY=shell with a -DBOT -DPLAYERS=3 build and FF2AE_PLAYERS=3; set SHELL_TAIL long enough for the entry and
-- the table) and records the screen from the frame the shell enters SHM_ENTRY (Stats +250 = 3) to
-- the frame the table gives way to the title (Stats +302: screen 6 phase 6, then another screen)
-- into SCORES_VIDEO (an AVI in MAME's snapshot folder; player 1 types BOT), with snapshots at the entry's start, 4 s
-- into it and 2 s into the table. Lines go to SCORES_LOG.
local S = 0xFFF800
local file = os.getenv("SCORES_VIDEO") or "scores.avi"
local log = io.open(os.getenv("SCORES_LOG") or "scores.log", "w")
local state, since = "wait", 0
dofile(os.getenv("SANDBOX_LUA"))
-- player 1 types B, O, T during the entry (taps 4 frames on, 4 off; the other players' clocks run out)
local function field(name)
  for _, port in pairs(manager.machine.ioport.ports) do
    if port.fields[name] then return port.fields[name] end
  end
end
local up, b1 = field("P1 Up"), field("P1 Button 1")
local taps = {}
for _, n in ipairs({ 1, 13, 5 }) do
  for _ = 1, n do taps[#taps + 1] = up end
  taps[#taps + 1] = b1
end
emu.register_frame_done(function()
  local m = manager.machine.devices[":maincpu"].spaces["program"]
  local mode, scr = m:read_u16(S + 250), m:read_u16(S + 302)
  since = since + 1
  if state == "wait" and mode == 3 then
    manager.machine.video:begin_recording(file, "avi")
    manager.machine.video:snapshot()
    log:write(string.format("%d entry: recording starts\n", manager.machine.screens[":screen"]:frame_number())); log:flush()
    state, since = "entry", 0
  elseif state == "entry" then
    local i = since // 8 - 7                                    -- from about 1 s into the entry
    if i >= 1 and i <= #taps and since % 8 < 4 then taps[i]:set_value(1)
    elseif i >= 1 and i <= #taps then taps[i]:set_value(0) end
    if since == 240 then manager.machine.video:snapshot() end
    if mode ~= 3 then
      log:write(string.format("%d entry done (%d frames), screen %04x\n", manager.machine.screens[":screen"]:frame_number(), since, scr)); log:flush()
      state, since = "table", 0
    end
  elseif state == "table" then
    if since == 120 then manager.machine.video:snapshot() end
    if scr ~= 0x0606 and since > 2 then
      manager.machine.video:end_recording()
      log:write(string.format("%d table done (%d frames), screen %04x: recording ends\n", manager.machine.screens[":screen"]:frame_number(), since, scr))
      log:close()
      state = "done"
      manager.machine:exit()
    end
  end
end)
