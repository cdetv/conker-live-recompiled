# Game font reader test (1.0.0 menus, Phase 1): src/game_font.c on a made-up
# font, then the four fonts of the player's game. In a VS dev shell:
#   cmake -S tests/game_font -B _work/game-font-test -G Ninja -DCMAKE_BUILD_TYPE=Release
#         -DCONKER_GAME_DIR=D:/path/to/extracted [-DGAME_FONT_ASAN=ON]
#   cmake --build _work/game-font-test && ctest --test-dir _work/game-font-test --output-on-failure
# Without CONKER_GAME_DIR (or that environment variable) the game part is
# skipped. Each font's atlas and a line of text go to _work/game_font/ as
# PNGs: made from game data, they stay in _work (SPEC 3.3).
cmake_minimum_required(VERSION 3.20)
project(game_font_test C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CONKER_GAME_DIR "" CACHE PATH "The extracted game (holds dvddata); empty = made-up font only")
option(GAME_FONT_ASAN "Build with AddressSanitizer (catches reads past a buffer)" OFF)
get_filename_component(GAME_FONT_OUT "${CMAKE_CURRENT_SOURCE_DIR}/../../_work/game_font" ABSOLUTE)

add_executable(game_font_test game_font_test.c ../../src/game_font.c ../../src/caff.c
               ../../src/png_write.c ../../src/deflate.c)
target_include_directories(game_font_test PRIVATE ../../src)
target_compile_definitions(game_font_test PRIVATE _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    # /utf-8: the test's Japanese strings
    target_compile_options(game_font_test PRIVATE /W4 /utf-8)
    if(GAME_FONT_ASAN)
        target_compile_options(game_font_test PRIVATE /fsanitize=address /Zi)
        target_link_options(game_font_test PRIVATE /DEBUG)
    endif()
endif()

enable_testing()
add_test(NAME game_font COMMAND game_font_test --out ${GAME_FONT_OUT} ${CONKER_GAME_DIR})
set_tests_properties(game_font PROPERTIES SKIP_RETURN_CODE 77)
