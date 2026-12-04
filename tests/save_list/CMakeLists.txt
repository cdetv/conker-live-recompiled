# Save list test (to-do 322): src/save_list.c on made-up saves in a temporary
# folder, then copies of the test saves under _work (when there are any; read
# through copies only). In a VS dev shell:
#   cmake -S tests/save_list -B _work/save-list-test -G Ninja -DCMAKE_BUILD_TYPE=Release
#         [-DCONKER_GAME_DIR=D:/path/to/extracted]
#   cmake --build _work/save-list-test && ctest --test-dir _work/save-list-test --output-on-failure
# Without CONKER_GAME_DIR the _work saves' progress and parts aren't checked.
cmake_minimum_required(VERSION 3.20)
project(save_list_test C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CONKER_GAME_DIR "" CACHE PATH "The extracted game (holds default.xbe); empty = no tables")
get_filename_component(SAVE_LIST_WORK "${CMAKE_CURRENT_SOURCE_DIR}/../../_work" ABSOLUTE)

add_executable(save_list_test save_list_test.c ../../src/save_list.c ../../src/edit_save.c)
target_include_directories(save_list_test PRIVATE ../../src)
target_compile_definitions(save_list_test PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(save_list_test PRIVATE bcrypt)
if(MSVC)
    target_compile_options(save_list_test PRIVATE /W4)
endif()

enable_testing()
add_test(NAME save_list COMMAND save_list_test --work ${SAVE_LIST_WORK} --game "${CONKER_GAME_DIR}")
