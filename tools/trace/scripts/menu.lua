-- Visit title-menu entries: press Down KAW_MENU times, then Start, then random input.
local K = dofile(os.getenv("KAW_LIB"))
local n = tonumber(os.getenv("KAW_MENU") or "1")
local total = tonumber(os.getenv("KAW_FRAMES") or "3000")
math.randomseed(tonumber(os.getenv("KAW_SEED") or "1"))
local buttons = {"A","B","X","Y","L","R","Up","Down","Left","Right","Select","Start"}
local hold, cur = 0, {}
K.run(function(f)
  -- reach the menu, then move the cursor
  if f >= 700 and f < 760 and f % 40 < 3 then K.press("Start") end
  if f >= 800 and f < 800 + n * 30 and f % 30 < 3 then K.press("Down") end
  if f >= 820 + n * 30 and f < 830 + n * 30 then K.press("A") end
  if f > 900 + n * 30 then
    if hold <= 0 then
      cur = {}
      for i = 1, math.random(0, 2) do cur[#cur + 1] = buttons[math.random(1, #buttons)] end
      hold = math.random(1, 20)
    end
    hold = hold - 1
    K.press(table.unpack(cur))
  end
  if f % 300 == 0 then K.snap() end
  return f >= total
end)
