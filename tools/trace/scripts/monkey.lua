-- Boot, press Start through the menus, then random input in the level.
-- Env: KAW_FRAMES (default 6000), KAW_SEED.
local K = dofile(os.getenv("KAW_LIB"))
local total = tonumber(os.getenv("KAW_FRAMES") or "6000")
math.randomseed(tonumber(os.getenv("KAW_SEED") or "1"))
local buttons = {"A","B","X","Y","L","R","Up","Down","Left","Right","Select","Start"}
local hold, cur = 0, {}
K.run(function(f)
  if f < 1200 then
    if f >= 700 and f % 40 < 3 then K.press("Start") end
  else
    if hold <= 0 then
      cur = {}
      for i = 1, math.random(0, 3) do
        local b = buttons[math.random(1, #buttons - 1)]
        if math.random() < 0.02 then b = "Start" end
        cur[#cur + 1] = b
      end
      hold = math.random(1, 30)
    end
    hold = hold - 1
    K.press(table.unpack(cur))
  end
  if f % 600 == 0 then K.snap() end
  return f >= total
end)
