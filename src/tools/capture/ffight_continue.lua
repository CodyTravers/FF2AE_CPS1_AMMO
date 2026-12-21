-- Arcade Final Fight's continue (docs/re/continue.md, for reference): MAME
-- autoboot script. From frame FF_T0 (default 900) coins and starts FF_PLAYERS players (1 or 2), takes the
-- select with button 1, walks right, then:
--   FF_P1 / FF_P2: "idle" (no input after the walk: the enemies come and hit)
--   or "fight" (punches in bursts, turning now and then).
-- Snapshots every FF_SHOT frames from FF_SHOT_FROM into the snapshot folder
-- (<snapshot dir>/ffight/fNNNNNN.png); exits at FF_FRAMES.
local players = tonumber(os.getenv("FF_PLAYERS") or "1")
local frames = tonumber(os.getenv("FF_FRAMES") or "12000")
local shot = tonumber(os.getenv("FF_SHOT") or "6")
local shot_from = tonumber(os.getenv("FF_SHOT_FROM") or "0")
local t0 = tonumber(os.getenv("FF_T0") or "900")   -- after the boot check: coins ignored before
local modes = { os.getenv("FF_P1") or "idle", os.getenv("FF_P2") or "idle" }
local function field(name)
  for _, port in pairs(manager.machine.ioport.ports) do
    for k, f in pairs(port.fields) do if k == name then return f end end
  end
end
local pads = {}
for p = 1, 2 do
  pads[p] = { right = field("P" .. p .. " Right"), left = field("P" .. p .. " Left"),
    b1 = field("P" .. p .. " Button 1"), b2 = field("P" .. p .. " Button 2") }
end
local coin = { field("Coin 1"), field("Coin 2") }
local start = { field("1 Player Start") or field("P1 Start"), field("2 Players Start") or field("P2 Start") }
local screen = manager.machine.screens[":screen"]
local frame = 0
local function set(f, v) if f then f:set_value(v and 1 or 0) end end
emu.register_frame_done(function()
  frame = frame + 1
  local f0 = frame - t0
  for p = 1, 2 do
    set(coin[p], p <= players and f0 >= 100 + 30 * p and f0 < 106 + 30 * p)
    -- player 2 starts again in play (a start during player 1's select is not taken)
    set(start[p], p <= players and ((f0 >= 300 + 30 * p and f0 < 306 + 30 * p) or (p == 2 and f0 >= 1300 and f0 < 1306)))
    local pd, t = pads[p], f0
    local r, l, b = false, false, false
    if p <= players then
      if (t >= 600 and t < 606) or (p == 2 and t >= 1600 and t < 1606) then b = true end   -- the select's pick
      if t >= 1200 and t < 1500 then r = true end            -- walk into the street
      if t >= 1500 and modes[p] == "fight" then
        local c = t % 240
        if c < 40 then r = true elseif c < 200 then b = (t % 10 < 2) else l = (t % 3 == 0) end
      end
    end
    set(pd.right, r); set(pd.left, l); set(pd.b1, b); set(pd.b2, false)
  end
  if frame >= shot_from and (frame - shot_from) % shot == 0 then
    screen:snapshot(string.format("ffight/f%06d.png", frame))
  end
  if frame >= frames then manager.machine:exit() end
end)
