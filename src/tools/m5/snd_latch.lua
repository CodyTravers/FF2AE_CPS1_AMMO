-- tools/mame/sandbox.lua with a log of every 68000 write to the sound latch ($800180):
-- "frame<TAB>value" (MAME's frame number, the low byte) into SND_LATCH_LOG. Used by
-- tools/m5/attract_run.sh.
local out = io.open(os.getenv("SND_LATCH_LOG"), "w")
local scr = manager.machine.screens[":screen"]
SND_LATCH_TAP = manager.machine.devices[":maincpu"].spaces["program"]:install_write_tap(0x800180, 0x800181, "snd_latch",
  function(offset, data, mask)
    out:write(string.format("%d\t%02X\n", scr:frame_number(), data & 0xFF))
    out:flush()
  end)
dofile(os.getenv("SANDBOX_LUA"))
