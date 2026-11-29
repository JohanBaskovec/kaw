-- MAME reference screenshots for comparing the native core.
-- Presses Start like kaw-headless's compare script; snapshots at frames in KAW_SNAPS.
local K = dofile(os.getenv("KAW_LIB"))
local want = {}
for f in string.gmatch(os.getenv("KAW_SNAPS") or "", "%d+") do want[tonumber(f)] = true end
local last = 0
for f in pairs(want) do if f > last then last = f end end
K.run(function(f)
  if f >= 700 and f <= 1300 and (f - 700) % 40 < 3 then K.press("Start") end
  if want[f] then K.snap() end
  return f >= last
end)
