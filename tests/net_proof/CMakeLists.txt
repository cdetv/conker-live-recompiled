# Proof of who sent each datagram (to-do 382): src/net_proof.c (SipHash-2-4) alone, no game. In a VS dev shell:
#   cmake -S tests/net_proof -B _work/net-proof-test -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build _work/net-proof-test
#   ctest --test-dir _work/net-proof-test --output-on-failure
cmake_minimum_required(VERSION 3.20)
project(net_proof_test C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

enable_testing()
add_executable(net_proof_test net_proof_test.c ../../src/net_proof.c)
target_include_directories(net_proof_test PRIVATE ../../src)
if(MSVC)
    target_compile_options(net_proof_test PRIVATE /W4)
endif()
add_test(NAME net_proof COMMAND net_proof_test)
