# Router ports test (to-do 66 MP-5): src/net_router.c + miniupnpc + libnatpmp, no game.
# In a VS dev shell:
#   cmake -S tests/net_router -B _work/net_router_tests/build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build _work/net_router_tests/build
# Run it through scripts/test/multiplayer/net_router_selftest.py (it needs the loopback fake router
# and refuses to run without the RECOMP_NET_* overrides; see net_router_test.c).
cmake_minimum_required(VERSION 3.20)
project(net_router_test C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/net_router.cmake)

add_executable(net_router_test net_router_test.c ../../src/net_router.c)
target_include_directories(net_router_test PRIVATE ../../src)
target_compile_definitions(net_router_test PRIVATE _CRT_SECURE_NO_WARNINGS)
net_router_link(net_router_test)
if(MSVC)
    target_compile_options(net_router_test PRIVATE /W4)
endif()
