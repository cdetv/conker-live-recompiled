# Room code test (to-do 66, MP-5): src/room_code.c alone, no game. In a VS dev shell:
#   cmake -S tests/room_code -B _work/room-code-test -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build _work/room-code-test
#   ctest --test-dir _work/room-code-test --output-on-failure
# Number codes since 2026-12-02 (the word codes and their C# twin are gone); also the Join box's
# plain addresses (room_join_parse).
cmake_minimum_required(VERSION 3.20)
project(room_code_test C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

enable_testing()
add_executable(room_code_test room_code_test.c ../../src/room_code.c)
target_include_directories(room_code_test PRIVATE ../../src)
target_compile_definitions(room_code_test PRIVATE _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(room_code_test PRIVATE /W4)
endif()
add_test(NAME room_code COMMAND room_code_test)
