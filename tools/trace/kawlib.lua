-- Helpers for scripted MAME runs of King Arthur's World.
-- Usage inside a run script:  local K = dofile(os.getenv("KAW_LIB")) ...
local K = {}
K.machine = manager.machine
K.cpu = K.machine.devices[":maincpu"]
K.mem = K.cpu.spaces["program"]
K.frame = 0
K.held = {}

local function find_fields()
  local f = {}
  for tag, port in pairs(K.machine.ioport.ports) do
    for name, field in pairs(port.fields) do
      local short = name:gsub("^P1 ", "")
      if tag:find("ctrl1") then f[short] = field end
    end
  end
  return f
end
K.fields = find_fields()

-- Hold buttons (list of names like "A","Start","Left") for this frame.
function K.press(...)
  for _, b in ipairs({...}) do K.held[b] = true end  -- names missing on this controller are ignored
end

local function apply_inputs()
  for name, field in pairs(K.fields) do
    if field.type_class ~= "analog" and not name:find("^%%p") then
      field:set_value(K.held[name] and 1 or 0)
    end
  end
  K.held = {}
end

function K.snap() K.machine.video:snapshot() end
function K.r8(a) return K.mem:read_u8(a) end
function K.r16(a) return K.mem:read_u16(a) end
function K.w8(a, v) K.mem:write_u8(a, v) end

-- Tracing writes chunk files into $KAW_TRACE_DIR; each finished chunk is renamed
-- to .ready so run_trace.sh can reduce it in the background while MAME runs.
K.chunk = 0
K.chunk_frames = tonumber(os.getenv("KAW_CHUNK") or "120")
K.tracing = false
local function chunk_name(n) return string.format("%s/chunk_%06d", os.getenv("KAW_TRACE_DIR"), n) end
function K.start_trace()
  if os.getenv("KAW_TRACE") ~= "1" then return end
  K.machine.debugger:command('trace ' .. chunk_name(K.chunk) .. '.log,:maincpu,noloop,{tracelog "%02X%d%02X ",p,e,db}')
  K.tracing = true
end
function K.stop_trace()
  if not K.tracing then return end
  K.machine.debugger:command('trace off,:maincpu')
  os.rename(chunk_name(K.chunk) .. '.log', chunk_name(K.chunk) .. '.ready')
  K.chunk = K.chunk + 1
  K.tracing = false
end
local function rotate()
  if K.tracing and K.frame % K.chunk_frames == 0 then K.stop_trace(); K.start_trace() end
end

-- step(fn): fn(frame) is called every frame before inputs are applied.
function K.run(fn)
  emu.register_frame_done(function()
    K.frame = K.frame + 1
    if K.frame == 1 then K.start_trace() else rotate() end
    local done = fn(K.frame)
    apply_inputs()
    if done then K.stop_trace(); K.machine:exit() end
  end)
end
return K
