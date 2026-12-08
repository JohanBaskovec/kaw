cmake_minimum_required(VERSION 3.16)
project(kaw C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_options(/W3)
else()
  add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

# ---- core: the SNES hardware + game, no platform dependencies ----
add_library(kaw_core STATIC
  src/core/apu.c
  src/core/bus.c
  src/core/cpu.c
  src/core/dma.c
  src/core/state.c src/core/dsp.c
  src/core/input.c
  src/core/ppu.c
  src/core/snes.c
  src/core/sha256.c
  src/core/native.c
)
target_include_directories(kaw_core PUBLIC src/core)
if(NOT MSVC)
  target_link_libraries(kaw_core PUBLIC m)
endif()

# ---- translated game code (native functions) ----
add_library(kaw_game STATIC
  src/game/kaw_game.c
  src/game/decompress.c
  src/game/objects.c
  src/game/sprites.c
  src/game/grid.c
  src/game/combat.c
  src/game/bosses.c
  src/game/script.c
  src/game/levelsetup.c
  src/game/physics.c
  src/game/tiles.c
  src/game/ai.c
  src/game/dispatch.c
  src/game/handlers.c
  src/game/collide.c
  src/game/hud.c
  src/game/pointer.c
  src/game/effects.c
  src/game/input.c
  src/game/units.c
  src/game/timers.c
  src/game/vblank.c
  src/game/mainloop.c
  src/game/glue.c
  src/game/loading.c
  src/game/mouse.c
  src/game/rts.c
  src/game/sandbox.c
  src/game/path.c
  src/game/level.c
  src/game/lz.c
  src/game/home.c src/game/build.c src/game/info.c src/game/actions.c src/game/blood.c src/game/save.c
  src/game/editor.c
  src/game/camera.c
  src/game/wide.c
  src/game/menus.c
)
target_include_directories(kaw_game PUBLIC src/game)
target_link_libraries(kaw_game PUBLIC kaw_core)

# ---- hero mode's engine (docs/MODES.md): its own code, the game's assets ----
add_library(kaw_hero STATIC
  src/hero/hero_capture.c
  src/hero/hero_gfx.c
  src/hero/hero_sim.c
  src/hero/hero_game.c
  src/hero/hero_app.c
  src/hero/hero_stick.c
  src/hero/hero_ai.c
)
target_include_directories(kaw_hero PUBLIC src/hero)
target_link_libraries(kaw_hero PUBLIC kaw_game kaw_core)
if(NOT MSVC)
  target_link_libraries(kaw_hero PUBLIC m)
endif()

# ---- headless runner: screenshots, traces, tests (no SDL needed) ----
if(NOT EMSCRIPTEN)
  add_executable(kaw-headless src/tools/headless.c src/tools/png.c)
  target_link_libraries(kaw-headless PRIVATE kaw_game kaw_core)
  add_executable(kaw-hero src/tools/hero_tool.c src/tools/png.c)
  target_link_libraries(kaw-hero PRIVATE kaw_hero kaw_game kaw_core)
  # coverage-guided explorer (docs/EXPLORE.md): needs zlib for its saved states
  find_package(ZLIB QUIET)
  if(ZLIB_FOUND)
    add_executable(kaw-explore src/tools/explore.c)
    target_link_libraries(kaw-explore PRIVATE kaw_game kaw_core ZLIB::ZLIB m)
  endif()
endif()

# ---- SDL3 front end (desktop and web) ----
option(KAW_SDL "Build the SDL3 front end" ON)
option(KAW_FETCH_SDL "Download and build SDL3 if it isn't installed" ON)
if(KAW_SDL)
  if(NOT EMSCRIPTEN)
    find_package(SDL3 CONFIG QUIET)
  endif()
  if(NOT SDL3_FOUND AND KAW_FETCH_SDL)
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
      URL https://github.com/libsdl-org/SDL/releases/download/release-3.2.10/SDL3-3.2.10.tar.gz
      URL_HASH SHA256=f87be7b4dec66db4098e9c167b2aa34e2ca10aeb5443bdde95ae03185ed513e0
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(SDL3)
    set(SDL3_FOUND TRUE)
  endif()
  if(SDL3_FOUND)
    add_executable(kaw src/platform/sdl/main.c)
    target_link_libraries(kaw PRIVATE kaw_hero kaw_game kaw_core SDL3::SDL3)
    if(EMSCRIPTEN)
      set_target_properties(kaw PROPERTIES SUFFIX ".js")
      target_link_options(kaw PRIVATE
        -sALLOW_MEMORY_GROWTH=1
        -sEXPORTED_FUNCTIONS=_main,_kaw_web_load_rom,_kaw_web_set_buttons,_kaw_web_set_speed,_kaw_web_set_fast_forward,_kaw_web_set_music_normal,_kaw_web_set_wide,_kaw_web_zoom,_kaw_web_zoom_scale,_kaw_web_zoom_level,_kaw_web_view_top,_kaw_web_set_mouse,_kaw_web_mouse,_kaw_web_mouse_sent,_kaw_web_mouse_events,_kaw_web_test_mouse,_kaw_web_mouse_input,_kaw_web_game_px,_kaw_web_frame_count,_kaw_web_set_faithful,_kaw_web_menu_screen,_kaw_web_capturing_key,_kaw_web_in_level,_kaw_web_menu_pointer_y,_kaw_web_hero_steps,_kaw_web_hero_screen,_kaw_web_hero_pointer,_kaw_web_hero_local,_kaw_web_hero_actor_x,_kaw_web_hero_stick,_kaw_web_set_mode,_malloc,_free
        -sEXPORTED_RUNTIME_METHODS=ccall,HEAPU8
        -sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE=$UTF8ToString,$stringToUTF8
        -sENVIRONMENT=web)
      configure_file(src/platform/web/index.html ${CMAKE_BINARY_DIR}/index.html COPYONLY)
    endif()
  else()
    message(STATUS "SDL3 not found: building without the kaw front end")
  endif()
endif()
