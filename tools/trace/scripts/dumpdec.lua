-- Dump decompressor outputs (02:E108) to check tools/analysis/kawlz.py.
-- Only the last decompression in each frame can be captured (one fixed save file).
-- Env: KAW_LEVEL, KAW_FRAMES, KAW_DECDIR (output dir).
local K = dofile(os.getenv("KAW_LIB"))
local level = tonumber(os.getenv("KAW_LEVEL") or "24")
local total = tonumber(os.getenv("KAW_FRAMES") or "1600")
local dir = os.getenv("KAW_DECDIR")
K.cpu.debug:bpset(0x0DF63C, "1", string.format("b@fe=0%x; b@ff=0; g", level))
K.cpu.debug:bpset(0x02E108, "1", 'printf "DEC %02X%04X %02X%04X",b@0a,w@08,b@0e,w@0c; g')
-- dest bank 7E/7F -> WRAM is mapped at 7E0000-7FFFFF; save covers the output size
K.cpu.debug:bpset(0x02E20F, "1", 'save ' .. dir .. '/last.bin,(b@0e<<10)|w@0c,w@7fff49; printf "DECEND"; g')
local lastn, pending = 0, nil
K.run(function(f)
  if f >= 700 and f < 1300 and f % 40 < 3 then K.press("Start") end
  local log = manager.machine.debugger.consolelog
  for i = lastn + 1, #log do
    local s = log[i]
    local src = s:match("^DEC (%x+) ")
    if src then pending = src end
    if s == "DECEND" and pending then
      if i == #log then os.rename(dir .. "/last.bin", dir .. "/" .. pending .. ".bin") end
      pending = nil
    end
  end
  lastn = #log
  return f >= total
end)
