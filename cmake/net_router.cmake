# Router ports for online play (to-do 66 MP-5): miniupnpc (UPnP IGD) and
# libnatpmp (NAT-PMP), both BSD-3, as static libraries built from the pinned
# submodules third_party/miniupnp (tag miniupnpc_2_3_5) and third_party/libnatpmp.
#
# Use from a CMakeLists.txt (the include path is relative to the repo root):
#   include(${CMAKE_CURRENT_LIST_DIR}/cmake/net_router.cmake)   # or ${CMAKE_SOURCE_DIR}/cmake/...
#   net_router_link(conker)        # adds src/net_router.c's libraries + include dirs + defines
# The target still has to compile src/net_router.c itself.
#
# Third-party warnings are silenced for the two library targets only.

get_filename_component(NET_ROUTER_REPO_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(NET_ROUTER_UPNP_DIR "${NET_ROUTER_REPO_DIR}/third_party/miniupnp/miniupnpc")
set(NET_ROUTER_PMP_DIR  "${NET_ROUTER_REPO_DIR}/third_party/libnatpmp")

if(NOT EXISTS "${NET_ROUTER_UPNP_DIR}/src/miniupnpc.c" OR NOT EXISTS "${NET_ROUTER_PMP_DIR}/natpmp.c")
    message(FATAL_ERROR "third_party/miniupnp or third_party/libnatpmp is empty: run "
                        "git submodule update --init --depth 1 third_party/miniupnp third_party/libnatpmp")
endif()

if(NOT TARGET net_router_miniupnpc)
    # miniupnpcstrings.h is generated at configure time, as upstream's CMake does.
    set(PROJECT_VERSION "2.3.5")
    set(NET_ROUTER_GEN_DIR "${CMAKE_BINARY_DIR}/net_router_gen")
    configure_file("${NET_ROUTER_UPNP_DIR}/miniupnpcstrings.h.cmake"
                   "${NET_ROUTER_GEN_DIR}/miniupnpcstrings.h")

    add_library(net_router_miniupnpc STATIC
        ${NET_ROUTER_UPNP_DIR}/src/igd_desc_parse.c
        ${NET_ROUTER_UPNP_DIR}/src/miniupnpc.c
        ${NET_ROUTER_UPNP_DIR}/src/minixml.c
        ${NET_ROUTER_UPNP_DIR}/src/minisoap.c
        ${NET_ROUTER_UPNP_DIR}/src/minissdpc.c
        ${NET_ROUTER_UPNP_DIR}/src/miniwget.c
        ${NET_ROUTER_UPNP_DIR}/src/upnpcommands.c
        ${NET_ROUTER_UPNP_DIR}/src/upnpdev.c
        ${NET_ROUTER_UPNP_DIR}/src/upnpreplyparse.c
        ${NET_ROUTER_UPNP_DIR}/src/upnperrors.c
        ${NET_ROUTER_UPNP_DIR}/src/connecthostport.c
        ${NET_ROUTER_UPNP_DIR}/src/portlistingparse.c
        ${NET_ROUTER_UPNP_DIR}/src/receivedata.c
        ${NET_ROUTER_UPNP_DIR}/src/addr_is_reserved.c)
    target_include_directories(net_router_miniupnpc
        PUBLIC ${NET_ROUTER_UPNP_DIR}/include
        PRIVATE ${NET_ROUTER_GEN_DIR})
    target_compile_definitions(net_router_miniupnpc PUBLIC MINIUPNP_STATICLIB)
    if(WIN32)
        target_compile_definitions(net_router_miniupnpc PRIVATE
            _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS _WIN32_WINNT=0x0601)
        target_link_libraries(net_router_miniupnpc PUBLIC ws2_32 iphlpapi)
    endif()

    set(_pmp_sources ${NET_ROUTER_PMP_DIR}/natpmp.c ${NET_ROUTER_PMP_DIR}/getgateway.c)
    if(WIN32)
        list(APPEND _pmp_sources ${NET_ROUTER_PMP_DIR}/wingettimeofday.c)
    endif()
    add_library(net_router_natpmp STATIC ${_pmp_sources})
    target_include_directories(net_router_natpmp PUBLIC ${NET_ROUTER_PMP_DIR})
    target_compile_definitions(net_router_natpmp PRIVATE ENABLE_STRNATPMPERR)
    if(WIN32)
        target_compile_definitions(net_router_natpmp PUBLIC NATPMP_STATICLIB)
        target_compile_definitions(net_router_natpmp PRIVATE _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS)
        target_link_libraries(net_router_natpmp PUBLIC ws2_32 iphlpapi)
    endif()

    foreach(_t net_router_miniupnpc net_router_natpmp)
        if(MSVC)
            target_compile_options(${_t} PRIVATE /W0)
        else()
            target_compile_options(${_t} PRIVATE -w)
        endif()
        set_target_properties(${_t} PROPERTIES C_STANDARD 11)
    endforeach()
endif()

# Links both libraries (and their include dirs / defines) to a target.
function(net_router_link target)
    target_link_libraries(${target} PRIVATE net_router_miniupnpc net_router_natpmp)
endfunction()
