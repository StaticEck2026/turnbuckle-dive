-- drive.lua: plays the PS1 disc in PCSX-Redux by a script, for tests that run without a window.
--
--   FRAMES_ADDR=$(mipsel-linux-gnu-nm build/psx/tdive.elf | awk '$3=="g_frames"{print $1}') \
--   FPRESSES="700:3 890:3 1000:14" FSHOTS="1100 1400" PROF=2701 \
--   pcsx-redux -8mb -softgpu -no-ui -run -bios openbios.bin -iso build/psx/disc/turnbuckle-dive.cue -dofile drive.lua
--
-- Everything is keyed on the game's own frame count (src/psx/sdk.c's g_frames, at FRAMES_ADDR), so a run plays the
-- same whatever the speed of the build under test.
-- - FPRESSES: "frame:button[:frames]", pad 1's button held from that frame (4 frames unless given). Buttons: 0
--   Select, 3 Start, 4 Up, 5 Right, 6 Down, 7 Left, 8 L2, 9 R2, 10 L1, 11 R1, 12 Triangle, 13 Circle, 14 Cross,
--   15 Square.
-- - FSHOTS: frames at which VRAM is written to vram_<frame>.bin (the software GPU is needed: -softgpu);
--   vram2png.py makes a picture of one. The frame on show is at (0, 0) or (0, 256), 512 by 240.
-- - PROF: from this frame on, "S <pc> <ra>" is printed at every vertical retrace: a profile, with
--   mipsel-linux-gnu-addr2line.
-- - SPEED: the emulator's speed (12 times the PS1's unless given).
pcall(function() PCSX.settings.spu.Speed = tonumber(os.getenv("SPEED") or "12") end)
local ffi = require('ffi')
local addr = tonumber(os.getenv("FRAMES_ADDR"), 16)
local mem = ffi.cast('uint32_t*', PCSX.getMemPtr())
local down, up, want, done = {}, {}, {}, {}
for v, b, h in string.gmatch(os.getenv("FPRESSES") or "", "(%d+):(%d+):?(%d*)") do
  v = tonumber(v); b = tonumber(b); h = tonumber(h) or 4
  down[v] = b; up[v + h] = b
end
for v in string.gmatch(os.getenv("FSHOTS") or "", "%d+") do want[tonumber(v)] = true end
local prof = tonumber(os.getenv("PROF") or "0")
local last = -1
finput_listener = PCSX.Events.createEventListener('GPU::Vsync', function()
  local f = mem[bit.band(addr, 0x7fffff) / 4]
  local pad = PCSX.SIO0.slots[1].pads[1]
  if f ~= last then
    for g = last + 1, f do
      if up[g] then pad.clearOverride(up[g]) end
      if down[g] then pad.setOverride(down[g]); print("PRESS " .. down[g] .. " at frame " .. g) end
      if want[g] and not done[g] then
        done[g] = true
        local file = Support.File.open("vram_" .. g .. ".bin", "TRUNCATE")
        file:writeMoveSlice(PCSX.GPU.getVRAM())
        file:close()
      end
    end
    last = f
  end
  if prof > 0 and f >= prof then
    local r = PCSX.getRegisters()
    print(string.format("S %08x %08x", r.pc, r.GPR.n.ra))
  end
end)
