cmake_minimum_required(VERSION 3.20)

# ============================================================================
# Conker: Live & Reloaded - Static Recompilation
#
# Based on xboxrecomp/templates/new-game. The repo root is the game project
# and the toolkit is the xboxrecomp/ submodule (docs/architecture.md, decision 4).
#
# Configure with the game folder so the .exe finds default.xbe without
# copying any game files (they stay read-only, outside the repo):
#   cmake -S . -B build -DCONKER_GAME_DIR=D:/path/to/extracted
# The .exe is conker.exe, the same file a release ships (SPEC 9).
# ============================================================================

# The version shown in the .exe's properties and used by the launcher's
# update check: the VERSION file at the repo root (SPEC 9.1).
# A beta build's VERSION carries a bN mark (1.0.0b1, to-do 414): project() takes numbers only, so it
# gets the number part; the whole text goes into CONKER_VERSION_STR and the .exe's version strings.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" CONKER_VERSION LIMIT_COUNT 1)
string(STRIP "${CONKER_VERSION}" CONKER_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS VERSION)
if(NOT CONKER_VERSION MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)(b[0-9]+)?$")
    message(FATAL_ERROR "VERSION holds '${CONKER_VERSION}': not major.minor.patch, nor a beta's major.minor.patchbN")
endif()
set(CONKER_VERSION_NUM "${CMAKE_MATCH_1}")
project(conker_lr_recomp VERSION ${CONKER_VERSION_NUM} LANGUAGES C CXX)

# The C runtime linked in (/MT), so a player needs no Visual C++
# redistributable (SPEC 9.2). Before any target, so the toolkit, ImGui and
# SDL get it too.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# To-do 488, the compiler speed test: link-time code generation for a test build folder
# (build-ltcg). OFF = main's build as it is. /GL makes every Release compile (our C, the
# generated C, the toolkit, SDL, ImGui) write the compiler's in-between form, and the
# whole code generation moves into one link with /LTCG, which can then inline across
# files. /fp is not touched: it stays MSVC's /fp:precise (cross-play with the Linux build
# needs the same floating point). Before any target, so every one gets it.
option(CONKER_LTCG "MSVC /GL + /LTCG (to-do 488 test builds)" OFF)
# Profile-guided optimisation on top of CONKER_LTCG: GEN = an instrumented conker.exe
# (play it to write .pgc files), USE = relink laid out by them; empty = plain LTCG.
set(CONKER_PGO "" CACHE STRING "With CONKER_LTCG: empty, GEN or USE (to-do 488)")
if(MSVC AND CONKER_LTCG)
    add_compile_options($<$<CONFIG:Release>:/GL>)
    # /CGTHREADS:8: the link's code generation on 8 threads (default 4).
    add_link_options($<$<CONFIG:Release>:/LTCG> $<$<CONFIG:Release>:/CGTHREADS:8>)
    # lib.exe needs /LTCG too for static libraries made of /GL objects.
    string(APPEND CMAKE_STATIC_LINKER_FLAGS_RELEASE " /LTCG")
elseif(CONKER_PGO)
    message(FATAL_ERROR "CONKER_PGO needs CONKER_LTCG=ON")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
# C++ only for the F2 menu (src/overlay.cpp) and Dear ImGui.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Common definitions
add_compile_definitions(
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

# ── xboxrecomp toolkit ──────────────────────────────────────────
#
# Option A: xboxrecomp as a subdirectory (simplest)
#   Place xboxrecomp/ next to your game project and use a relative path.
#
# Option B: find_package (if you install xboxrecomp system-wide)
#   find_package(xboxrecomp REQUIRED)
#
# The toolkit is the xboxrecomp/ submodule inside this repo.
set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/xboxrecomp" CACHE PATH
    "Path to the xboxrecomp toolkit root directory")

# ABI check: every lifted call logs ([ABI] lines on stderr) when it returns
# with ebx/esi/edi changed or esp too low, i.e. a missing epilogue or a wrong
# ret N. Off by default; build it into its own folder (build-abi/) for play
# sessions that hunt a crash. Must be defined before the toolkit is added, so
# the logger in xbox_kernel is compiled too (toolkit doc pipeline/05-runtime.md).
# The CRT helpers listed in pipeline/06-debugging.md are always reported.
option(RECOMP_ABI_CHECK "Log callee ABI violations at every lifted call" OFF)
if(RECOMP_ABI_CHECK)
    add_compile_definitions(RECOMP_ABI_CHECK=1)
endif()

# SDL3 for PlayStation controllers (DualShock 4, DualSense): the
# third_party/SDL submodule, pinned to a release tag, built static with only
# what its gamepad API needs. The toolkit's input layer reads them through
# it (xboxrecomp/src/input/sdl_pads.c); Xbox pads stay on XInput.
set(SDL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/SDL")
if(NOT EXISTS "${SDL_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "third_party/SDL is empty: run "
                        "git submodule update --init")
endif()
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
if(WIN32)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    # (audio since to-do 429: voice chat's microphone and playback, src/voice_chat.c)
    # (set, not left out of the list: build folders from before hold a cached OFF)
    set(SDL_AUDIO ON CACHE BOOL "" FORCE)
    foreach(_sub VIDEO GPU RENDER CAMERA HAPTIC POWER DIALOG TRAY DIRECTSOUND)
        set(SDL_${_sub} OFF CACHE BOOL "" FORCE)
    endforeach()
    add_subdirectory(${SDL_DIR} ${CMAKE_BINARY_DIR}/SDL EXCLUDE_FROM_ALL)
    set(XBOXRECOMP_SDL3_TARGET SDL3::SDL3-static CACHE STRING "" FORCE)
else()
    # Native Linux (to-do 113; branch native-linux): SDL3 is the window,
    # input, sound and dialogs there, and a shared library, because
    # DXVK-native's window layer loads libSDL3.so.0 itself and must share our
    # SDL_Window (r5-linux-n3-plan.md 2.1 / 4.1).
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    foreach(_sub GPU CAMERA TRAY)
        set(SDL_${_sub} OFF CACHE BOOL "" FORCE)
    endforeach()
    add_subdirectory(${SDL_DIR} ${CMAKE_BINARY_DIR}/SDL EXCLUDE_FROM_ALL)
    set(XBOXRECOMP_SDL3_TARGET SDL3::SDL3-shared CACHE STRING "" FORCE)
endif()

# miniz (MIT, the user 2026-12-24: "miniz is fine"): the zip reader for our
# .berri packages (src/berri_pack.c: buttons.berri, pads.berri). The
# third_party/miniz submodule, pinned to a release tag, built static.
set(MINIZ_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz")
if(NOT EXISTS "${MINIZ_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "third_party/miniz is empty: run "
                        "git submodule update --init")
endif()
add_subdirectory(${MINIZ_DIR} ${CMAKE_BINARY_DIR}/miniz EXCLUDE_FROM_ALL)

# Add xboxrecomp as a subdirectory -- this builds all 6 runtime libraries
# and provides the 'xboxrecomp' umbrella target to link against.
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

# ── Recompiled game executable ──────────────────────────────────

# Collect generated recompiled code.
# The recomp pipeline outputs files into src/recomp/gen/.
# With --split 1000, you get gen_0000.c, gen_0001.c, etc.
# CONFIGURE_DEPENDS so re-running the recompiler picks up added/removed files
# without a manual re-configure. A plain GLOB is evaluated once at configure
# time, so a newly generated file (an extra chunk, recomp_stubs_unresolved.c)
# is silently left out of the build and shows up as unresolved externals.
file(GLOB RECOMP_GEN_SOURCES CONFIGURE_DEPENDS "src/recomp/gen/*.c")

# Core game sources
set(GAME_SOURCES
    src/main.c
    src/disk_full.c
    src/recomp_manual.c
    src/sample_profiler.c
    src/settings.c
    src/console.c
    src/console_task.c
    src/cmd_pipe.c
    src/cheats.c
    src/chords.c
    src/pad_binds.c
    src/edit_save.c
    src/controls.c
    src/photo_mode.c
    src/photo_pose.c
    src/photo_pose_list.c
    src/photo_pose_props.c
    src/motion_blur.c
    src/water.c
    src/decensor.c
    src/voice_pitch.c
    src/save_names.c
    src/save_backups.c
    src/livesplit.c
    src/shadows.c
    src/lightmaps.c
    src/char_lighting.c
    src/view_eye.c
    src/first_person.c
    src/wet_look.c
    src/precompile.c
    src/padfeed.c
    src/bug_report.c
    src/bug_report_win.c
    src/touch_filter.c
    src/debug_tools.c
    src/id_tool.c
    src/id_tool_draw.cpp
    src/addons.c
    src/swing.c
    src/cutscene_edits.c
    src/milk_glass.c
    src/dev_logs.c
    src/speedrun.c
    src/berri_asset.c
    src/map_files.c
    src/map_picture.c
    src/custom_maps.c
    src/custom_maps_nav.c
    src/map_pieces.c
    src/map_list.c
    src/foot_print.c
    src/nav_grid.c
    src/audio_fx.c
    src/speaker_test.c
    src/room_reverb.c
    src/gpu_busy.c
    src/caff.c
    src/caff_guest.c
    src/caff_tool.c
    src/caff_redirect.c
    src/caff_cache.c
    src/caff_slim.c
    src/asset_cut.c
    src/asset_pieces.c
    src/map_look.c
    src/caff_inventory.c
    src/caff_guard.c
    src/net_xnet.c
    src/net_proof.c
    src/net_watch.c
    src/follow_cam.c
    src/game_modes.c
    src/infection.c
    src/attack.c
    src/dive.c
    src/swim_bots.c
    src/story_kits.c
    src/map_doors.c
    src/ladders.c
    src/juggernaut.c
    src/open_fields.c
    src/spawn_tour.c
    src/winner_screen.c
    src/tab_board.c
    src/mp_objectives.c
    src/hud_colour.c
    src/hud_colour_menu.cpp
    src/mp_keys.c
    src/online_menus.c
    src/lobby_client.c
    src/net_ping.c
    src/voice_chat.c
    src/text_chat.c
    src/votes.c
    src/lockstep.c
    src/auto_balance.c
    src/online_dumbots.c
    src/net_bots.c
    src/net_claims.c
    src/net_rules.c
    src/mp_earned.c
    src/name_filter.c
    src/mp_prompt_key.c
    src/mp_shared_config.c
    src/mp_presets.c
    src/tree_check.c
    src/texkit.c
    src/texkit_pixels.c
    src/texkit_tool.c
    src/tex_packs.c
    src/sharp_gui.c
    src/game_font.c
    src/png_write.c
    src/deflate.c
    src/overlay.cpp
    src/ui_text.cpp
    src/menu_mouse.cpp
    src/game_page.cpp
    src/first_setup.c
    src/setup_backdrop.cpp
    src/save_list.c
    src/menu_layout.c
    src/advanced_menu.cpp
    src/controls_menu.cpp
    src/quick_options.c
    src/quick_options_page.cpp
    src/mp_profile_menu.c
    src/mp_options_menu.c
    src/mp_options_rows.cpp
    src/mp_profiles.c
    src/aim_assist.c
    src/play_page.cpp
    src/online_overlay.cpp
    src/server_browser.cpp
    src/setup_pages.c
    src/boss_rush.c
    src/challenge.c
    src/one_life.c
    src/outfit.c
    src/pad3d.c
    src/prompt_set.c
    src/prompt_keys.c
    src/mp_badge_top.c
    src/berri_pack.c
    src/net_fetch.c
    src/pads_download.c
    src/context_pad.c
    src/outfit_menu.c
    src/jukebox.c
    src/jukebox_menu.cpp
    src/juke_play.c
    src/outfit_cam.c
    src/outfit_acc.c
    src/mp_detail.c
    src/outfit_suit.c
    src/cheat_menu.c
    src/spawn.c
    src/weapon_select.c
    src/weapon_models.c
    src/weapon_wheel.cpp
    src/score_line.cpp
    src/text_chat_draw.cpp
    src/match_awards.c
    src/match_awards_draw.cpp
    src/votes_draw.cpp
    src/grenade_picker.cpp
    src/wireframe.cpp
    # Add game-specific sources here, e.g.:
    # src/asset_loader.c
    # src/custom_renderer.c
)

# Native Linux: what is not built there. The Windows-only tools (sample
# profiler, Report Bug's Win32 window, the PDH GPU counter: the POSIX stubs
# in src/compat stand in). The F2 / F3 menu (overlay.cpp, menu_mouse.cpp,
# ui_text.cpp and Dear ImGui) draws with the GPU renderer, so it is built
# with it (XBOXRECOMP_DXVK, piece N3.10): those files take DXVK-native's
# <windows.h> under the game's own (CONKER_UI_DXVK, src/compat/posix) and
# src/compat/winui_posix.cpp answers their Win32 calls; without it
# ui_stub_posix.c says "no menu". src/compat/: the POSIX-only stand-ins.
if(NOT WIN32)
    list(REMOVE_ITEM GAME_SOURCES
        src/sample_profiler.c src/bug_report_win.c src/gpu_busy.c)
    # src/gpu_check.c: N3.14, why the GPU renderer can't start (in src/, not
    # src/compat/, so check_lang.py finds its texts).
    list(APPEND GAME_SOURCES
        src/compat/compat_msvc.c src/compat/gpu_busy_posix.c
        src/compat/ui_stub_posix.c src/compat/bug_report_posix.c
        src/gpu_check.c src/compat/data_dir_posix.c)
    # The 0.9.0 menus' C++ files (the game-style page kit, the setup's
    # backdrop, Advanced, Play) draw with it too.
    set(CONKER_UI_CXX src/overlay.cpp src/id_tool_draw.cpp src/menu_mouse.cpp src/ui_text.cpp
        src/game_page.cpp src/setup_backdrop.cpp src/advanced_menu.cpp
        src/controls_menu.cpp src/quick_options_page.cpp src/mp_options_rows.cpp src/play_page.cpp
        src/online_overlay.cpp src/weapon_wheel.cpp src/score_line.cpp src/match_awards_draw.cpp
        src/grenade_picker.cpp src/text_chat_draw.cpp src/votes_draw.cpp src/wireframe.cpp)
    if(XBOXRECOMP_DXVK)
        list(APPEND GAME_SOURCES src/compat/winui_posix.cpp)
        set_source_files_properties(${CONKER_UI_CXX} src/compat/winui_posix.cpp PROPERTIES
            COMPILE_DEFINITIONS CONKER_UI_DXVK=1)
        # SDL_LoadPNG for the Pub Menu's X picture (winui_posix.cpp).
        set_source_files_properties(src/compat/winui_posix.cpp PROPERTIES
            INCLUDE_DIRECTORIES
            "$<TARGET_PROPERTY:${XBOXRECOMP_SDL3_TARGET},INTERFACE_INCLUDE_DIRECTORIES>")
    else()
        list(REMOVE_ITEM GAME_SOURCES ${CONKER_UI_CXX})
    endif()
    # Report Bug's message boxes (N3.11) use SDL3; its headers for that file
    # only (SDL itself is linked through the toolkit's libraries).
    set_source_files_properties(src/compat/bug_report_posix.c src/gpu_check.c PROPERTIES
        INCLUDE_DIRECTORIES
        "$<TARGET_PROPERTY:${XBOXRECOMP_SDL3_TARGET},INTERFACE_INCLUDE_DIRECTORIES>")
endif()

# Dear ImGui for the F2 settings menu: the third_party/imgui submodule,
# pinned to a release tag. Only the core and the D3D11 renderer; input is
# fed by src/overlay.cpp itself (the swap chain sits on a child view, so
# the stock Win32 back end would get mouse positions wrong).
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
if(NOT EXISTS "${IMGUI_DIR}/imgui.cpp")
    message(FATAL_ERROR "third_party/imgui is empty: run "
                        "git submodule update --init")
endif()
if(WIN32 OR XBOXRECOMP_DXVK)   # native Linux: with the DXVK renderer (N3.10)
add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
)
target_include_directories(imgui PUBLIC ${IMGUI_DIR})
# No imgui_demo.cpp: ShowDemoWindow is never called.
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS)
if(NOT WIN32)
    # The D3D11 back end on DXVK-native's headers, unchanged; its D3DCompile
    # is the toolkit's (vkd3d-shader). Dear ImGui is position-independent
    # code like the rest of the program.
    target_link_libraries(imgui PRIVATE xbox_dxvk)
endif()
endif()

# The recomp pipeline also generates a dispatch header and function declarations.
# These are included by the generated .c files:
#   src/recomp/gen/recomp_funcs.h    - extern declarations for all recompiled functions
#   src/recomp/recomp_dispatch.h     - binary search dispatch table
#   src/recomp/recomp_types.h        - register model, ICALL macros, MEM helpers

add_executable(${PROJECT_NAME} WIN32
    ${GAME_SOURCES}
    ${RECOMP_GEN_SOURCES}
)
set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME conker)

# Icon and version info. The icon is the user's own art, kept outside the
# repo like the title logo: scripts/make_art.py copies it into art/ (SPEC
# 9.1). Without it the .exe builds with the default icon. Icon resource 1
# is also the window's (the toolkit's fb_present.c).
if(WIN32)
set(_conker_ico "${CMAKE_CURRENT_SOURCE_DIR}/art/conker.ico")
if(EXISTS "${_conker_ico}")
    set(CONKER_ICON_LINE "1 ICON \"${_conker_ico}\"")
else()
    message(WARNING "art/conker.ico missing (run scripts/make_art.py): "
                    "conker.exe gets the default icon")
    set(CONKER_ICON_LINE "")
endif()
configure_file(src/conker.rc.in "${CMAKE_CURRENT_BINARY_DIR}/conker.rc" @ONLY)
target_sources(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/conker.rc")
# A UTF-8 process code page (to-do 262): folder names with any letters. CMake
# merges a .manifest source into the manifest the linker embeds.
target_sources(${PROJECT_NAME} PRIVATE src/conker.manifest)
endif()

# The version, for what the game writes for the launcher (src/precompile.c)
# and the bug report (src/bug_report.c).
# Those files only: on the whole target a version bump would rebuild everything.
set_source_files_properties(src/precompile.c src/bug_report.c src/net_xnet.c PROPERTIES
    COMPILE_DEFINITIONS "CONKER_VERSION_STR=\"${CONKER_VERSION}\"")

# Link against the xboxrecomp umbrella target (all 6 runtime libraries)
target_link_libraries(${PROJECT_NAME} PRIVATE xboxrecomp ${XBOXRECOMP_SDL3_TARGET} miniz)
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE imgui)
else()
    if(XBOXRECOMP_DXVK)
        # The menu (N3.10): Dear ImGui, and DXVK-native's headers after the
        # game's own (-isystem: src/compat/posix/windows.h includes DXVK's
        # with #include_next).
        target_link_libraries(${PROJECT_NAME} PRIVATE imgui xbox_dxvk)
        target_compile_definitions(${PROJECT_NAME} PRIVATE CONKER_HAVE_UI=1)
    endif()
    # Native Linux: the MSVC names and Win32 headers the game's sources use
    # (src/compat, force-included / first on the include path; never on
    # Windows). Generated C: no strict aliasing, wrapping signed maths and no
    # fused multiply-adds, i.e. what MSVC does, so the x87 model's doubles
    # come out as on Windows and xemu (r5-linux-n3-plan.md 2.1).
    target_include_directories(${PROJECT_NAME} BEFORE PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/compat/posix
        ${CMAKE_CURRENT_SOURCE_DIR}/src/compat)
    target_compile_definitions(${PROJECT_NAME} PRIVATE _GNU_SOURCE)
    target_compile_options(${PROJECT_NAME} PRIVATE
        "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/src/compat/compat_msvc.h"
        -fno-strict-aliasing -fwrapv -ffp-contract=off)
    set_source_files_properties(${RECOMP_GEN_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
    target_link_libraries(${PROJECT_NAME} PRIVATE ${CMAKE_DL_LIBS} pthread m)
    # Libraries next to the binary (lib/), no wrapper script (SPEC 9.8, later).
    set_target_properties(${PROJECT_NAME} PROPERTIES
        BUILD_RPATH "$ORIGIN;$ORIGIN/lib" INSTALL_RPATH "$ORIGIN/lib")
endif()

# Online play MP-5 (to-do 66): router ports (miniupnpc + libnatpmp, BSD-3, pinned
# submodules) and STUN for src/net_router.c; room codes (src/room_code.c).
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/net_router.cmake)
target_sources(${PROJECT_NAME} PRIVATE src/net_router.c src/room_code.c)
net_router_link(${PROJECT_NAME})

# Include paths for generated recomp headers. Our pipeline puts all of them
# (recomp_types.h, recomp_funcs.h) in src/recomp/gen/ next to the C files.
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen
    ${XBOXRECOMP_DIR}/include
)

# The xemu audio emulation (LGPL) is its own xemu_apu.dll, loaded from the
# .exe's folder (SPEC 9.5; toolkit src/apu/apu_host.h). Its .pdb goes along
# for the crash handler and the sampling profiler. Copied by a target of its
# own on every build: a post-build step on the .exe ran only when the .exe
# relinked, so a change inside the DLL alone left the old copy there (and a
# release would have packaged it; to-do 6, 2026-11-06).
# Native Linux: libxemu_apu.so next to the program the same way (dlopen;
# toolkit apu_loader.c), N3.8.
if(WIN32)
add_custom_target(xemu_apu_copy ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:xemu_apu> $<TARGET_PDB_FILE:xemu_apu>
            $<TARGET_FILE_DIR:${PROJECT_NAME}>
    VERBATIM)
add_dependencies(xemu_apu_copy xemu_apu ${PROJECT_NAME})
else()
add_custom_target(xemu_apu_copy ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:xemu_apu> $<TARGET_FILE_DIR:${PROJECT_NAME}>
    VERBATIM)
add_dependencies(xemu_apu_copy xemu_apu ${PROJECT_NAME})
endif()

# The game folder for a dev build: the .exe looks in "game" next to itself,
# as a release does once the launcher has imported the disc (SPEC 9.3).
# Given CONKER_GAME_DIR, each build makes that "game" a junction to it, so
# nothing is copied and no path is compiled in (the .exe is the one that
# ships). The junction lives in the build folder, never in source; the
# game never writes into the game folder (SPEC 3.1).
set(CONKER_GAME_DIR "" CACHE PATH
    "Folder with Conker's extracted game files (default.xbe)")
if(CONKER_GAME_DIR)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -DEXE_DIR=$<TARGET_FILE_DIR:${PROJECT_NAME}>
                -DGAME_DIR=${CONKER_GAME_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/link_game_dir.cmake
        VERBATIM)
endif()

# The official multiplayer maps (to-do 444): maps\mp.berri next to the .exe, made of maps/*.berrimp (cmake/make_mp_berri.cmake).
file(GLOB MAP_FILES CONFIGURE_DEPENDS "maps/*.berrimp")
# The list of them in a file of its own: with a map taken away nothing is newer than the package, and it would keep the map.
string(REPLACE ";" "\n" MAP_FILES_TEXT "${MAP_FILES}")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mp_berri_files.txt CONTENT "${MAP_FILES_TEXT}\n")
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/VERSION MAPS_VERSION LIMIT_COUNT 1)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/mp.berri
    COMMAND ${CMAKE_COMMAND} -DMAPS=${CMAKE_CURRENT_SOURCE_DIR}/maps -DOUT=${CMAKE_CURRENT_BINARY_DIR}/mp.berri
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/mp_berri -DVERSION=${MAPS_VERSION} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/make_mp_berri.cmake
    DEPENDS ${MAP_FILES} cmake/make_mp_berri.cmake VERSION ${CMAKE_CURRENT_BINARY_DIR}/mp_berri_files.txt
    VERBATIM)
add_custom_target(mp_berri ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${PROJECT_NAME}>/maps
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_BINARY_DIR}/mp.berri
            $<TARGET_FILE_DIR:${PROJECT_NAME}>/maps/mp.berri
    DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/mp.berri
    VERBATIM)
add_dependencies(mp_berri ${PROJECT_NAME})

# The menus' translations (to-do 229): lang\ next to the .exe, copied on
# every build, also when only a translation changed (our own text,
# shipped in the release; SPEC 10.1).
add_custom_target(lang_files ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/lang
            $<TARGET_FILE_DIR:${PROJECT_NAME}>/lang
    VERBATIM)
add_dependencies(lang_files ${PROJECT_NAME})

# Windows SDK libraries needed at link time
if(WIN32)
target_link_libraries(${PROJECT_NAME} PRIVATE
    d3d11
    dxgi
    # The context pads' download in the first-time setup (src/net_fetch.c): Windows' own HTTPS.
    winhttp
    # System Link's host UDP socket and the networks it searches (src/net_xnet.c).
    ws2_32
    iphlpapi
    # The server browser's HTTPS over IPv4 (src/lobby_client.c): Windows' own TLS (Schannel).
    secur32
    dxguid
    xinput
    winmm
    # Photo mode's PNG photos (WIC, overlay.cpp).
    windowscodecs
    ole32
    # The photo panel's folder dialog and Explorer (overlay.cpp).
    shell32
    # imgui_impl_dx11 compiles its two small shaders at start-up.
    d3dcompiler
    # Lets the fault handler resolve the host RIP back to the generated
    # function's symbol, i.e. to the guest function that faulted.
    dbghelp
    # SHA-1 of default.xbe: is it a version we run (main.c).
    bcrypt
    # Windows' GPU usage counter for Automatic resolution and F1 (gpu_busy.c).
    pdh
)
endif()

# MSVC-specific: large address aware, increase section limit for big generated files
if(MSVC)
    target_link_options(${PROJECT_NAME} PRIVATE
        /LARGEADDRESSAWARE
    )
    # The generated code files can be very large. Increase object file section limit.
    target_compile_options(${PROJECT_NAME} PRIVATE /bigobj)

    # A .pdb next to the .exe, so the crash handler and the sampling profiler
    # (RECOMP_SAMPLE_PROFILE) can name functions. /DEBUG alone gives every
    # generated function (sub_XXXXXXXX) its name; /Zi on our code and the
    # toolkit adds the static runtime functions (xf_rows, ...). Generated C
    # stays without /Zi: it would slow the 13-minute build for nothing.
    # /DEBUG turns off /OPT:REF,ICF by default; they are put back so the code
    # is the same as without symbols.
    target_link_options(${PROJECT_NAME} PRIVATE /DEBUG /OPT:REF /OPT:ICF)
    # To-do 488's PGO, conker.exe only (one .pgd per image; xemu_apu.dll keeps plain LTCG).
    if(CONKER_LTCG AND CONKER_PGO STREQUAL "GEN")
        target_link_options(${PROJECT_NAME} PRIVATE
            $<$<CONFIG:Release>:/GENPROFILE:PGD=${CMAKE_BINARY_DIR}/pgo/conker.pgd>)
    elseif(CONKER_LTCG AND CONKER_PGO STREQUAL "USE")
        target_link_options(${PROJECT_NAME} PRIVATE
            $<$<CONFIG:Release>:/USEPROFILE:PGD=${CMAKE_BINARY_DIR}/pgo/conker.pgd>)
    elseif(CONKER_PGO)
        message(FATAL_ERROR "CONKER_PGO is '${CONKER_PGO}': empty, GEN or USE")
    endif()
    set_source_files_properties(${GAME_SOURCES} PROPERTIES
        COMPILE_OPTIONS "/Zi;/FS")
    foreach(_lib xbox_kernel xbox_d3d8 xbox_dsound xbox_input xbox_usb
                 xbox_apu xbox_apu_emu xbox_nv2a xbox_video)
        target_compile_options(${_lib} PRIVATE /Zi /FS)
    endforeach()
    target_link_options(xemu_apu PRIVATE /DEBUG /OPT:REF /OPT:ICF)
endif()

# ── Game-specific additions ─────────────────────────────────────
#
# Add any game-specific libraries, loaders, or custom renderers below.
# Examples:
#
# # Custom texture loader for your game's format
# target_sources(${PROJECT_NAME} PRIVATE src/texture_loader.c)
#
# # If your game uses RenderWare, you may need a RW bridge layer
# target_sources(${PROJECT_NAME} PRIVATE src/rw_bridge.c)
#
# # Additional compile definitions for debugging
# target_compile_definitions(${PROJECT_NAME} PRIVATE
#     ENABLE_ICALL_TRACE=1
#     VERBOSE_KERNEL_LOG=1
# )
