-- Jump to a level by writing the level variable ($00FE) on the title screen.
-- Env: KAW_LEVEL (value for $FE, e.g. 1 = Real World 1), KAW_FRAMES, KAW_SEED,
--      KAW_MONKEY=1 for random input once the level runs.
local K = dofile(os.getenv("KAW_LIB"))
local level = tonumber(os.getenv("KAW_LEVEL") or "24")
local total = tonumber(os.getenv("KAW_FRAMES") or "3000")
local monkey = os.getenv("KAW_MONKEY") == "1"
math.randomseed(tonumber(os.getenv("KAW_SEED") or "1"))
local buttons = {"A","B","X","Y","L","R","Up","Down","Left","Right","Select","Button Left","Button Right"}
local hold, cur = 0, {}
-- Starting a game sets $FE to Training 1 (lda #$18 ; sta $fe at 0E:8061,
-- 0E:8123, 0E:817F, 0E:ED61), so override it right after, before anything
-- reads it (the entry point, 0D:F0E3, reads it before the level intro does).
-- (leading 0 in the value: MAME reads a bare "d" or "e" as a CPU register)
for _, a in ipairs({0x0E8066, 0x0E8128, 0x0E8184, 0x0EED66}) do
  K.cpu.debug:bpset(a, "1", string.format("b@fe=0%x; b@ff=0; g", level))
end
K.run(function(f)
  if f >= 700 and f < 1300 and f % 40 < 3 then K.press("Start", "Button Left") end
  if f >= 1300 and monkey then
    if hold <= 0 then
      cur = {}
      for i = 1, math.random(0, 3) do cur[#cur + 1] = buttons[math.random(1, #buttons)] end
      if math.random() < 0.01 then cur[#cur + 1] = "Start" end
      hold = math.random(1, 30)
    end
    hold = hold - 1
    K.press(table.unpack(cur))
  end
  if f % 300 == 0 then K.snap() end
  return f >= total
end)
