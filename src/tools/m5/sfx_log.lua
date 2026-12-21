-- Milestone 5: the 65816's sound commands over a stage 1 play (Maki, walking right and
-- attacking, the input schedule of tools/capture/capture_stage1.lua). Every call of the
-- play-sound routine $81:80B1 (A = sound id) and of the music upload $81:80DA / $81:80C4
-- (A = upload number) is logged with the frame. Output: CAP_OUT/sfx.tsv; last frame CAP_FRAMES.
local out = os.getenv("CAP_OUT")
local last = tonumber(os.getenv("CAP_FRAMES") or "6000")
local n, frame = 0, 0

local function padFor(i)
  local pad = {}
  if i > 120 and i <= 726 and (i % 90) < 6 then pad.start = true end
  if i >= 790 and i < 796 then pad.right = true end
  if i >= 830 and i < 836 then pad.start = true end
  if i >= 1000 then
    pad.right = true
    if (i % 12) < 3 then pad.y = true end
  end
  return pad
end

emu.addEventCallback(function()
  n = n + 1
  emu.setInput(padFor(n), 0)
end, emu.eventType.inputPolled)

local f = io.open(out .. "/sfx.tsv", "w")
f:write("frame\troutine\ta\n")
local function hook(addr, name)
  emu.addMemoryCallback(function()
    local s = emu.getState()
    f:write(string.format("%d\t%s\t%02x\n", frame, name, (s["cpu.a"] or 0) & 0xFF))
  end, emu.callbackType.exec, addr, addr)
end
hook(0x8180B1, "sound")
hook(0x8180DA, "music")
hook(0x8180C4, "upload")

emu.addEventCallback(function()
  frame = frame + 1
  if frame >= last then
    f:close()
    emu.stop()
  end
end, emu.eventType.endFrame)
