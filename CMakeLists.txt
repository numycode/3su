# Host build for the portable core and its tests.
# The 3DS build uses the devkitPro Makefile instead.
cmake_minimum_required(VERSION 3.16)
project(3su_core CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(3su_core STATIC
    source/core/beatmap.cpp
    source/core/curve.cpp
    source/core/difficulty.cpp
    source/core/easing.cpp
    source/core/skin_config.cpp
    source/core/md5.cpp
    source/core/netplay.cpp
    source/core/relay.cpp
    source/core/json.cpp
    source/core/listing.cpp
    source/core/records.cpp
    source/core/timestretch.cpp
    source/core/triangles.cpp
    source/core/gameplay.cpp
    source/core/hitsounds.cpp
    source/core/image.cpp
    source/core/mods.cpp
    source/core/mp4.cpp
    source/core/pcm.cpp
    source/core/score.cpp
    source/core/storyboard.cpp
    source/core/zip.cpp
)
find_package(ZLIB REQUIRED)
target_include_directories(3su_core PUBLIC source/core)
target_link_libraries(3su_core PUBLIC ZLIB::ZLIB)
if(NOT MSVC)
    target_compile_options(3su_core PRIVATE -Wall -Wextra)
endif()

enable_testing()
# The storage code is plain stdio/dirent, so it builds on the host too.
add_executable(core_tests tests/test_main.cpp source/platform/storage.cpp)
target_include_directories(core_tests PRIVATE source/platform)
target_link_libraries(core_tests PRIVATE 3su_core)
add_test(NAME core_tests COMMAND core_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/data)

# The online relay server (server/) and its tests. POSIX sockets.
if(UNIX)
    find_package(Threads REQUIRED)
    add_library(3su_relay STATIC server/relay_server.cpp server/relay_net.cpp)
    target_include_directories(3su_relay PUBLIC server)
    target_link_libraries(3su_relay PUBLIC 3su_core Threads::Threads)
    target_compile_options(3su_relay PRIVATE -Wall -Wextra)
    add_executable(3su-relay server/main.cpp)
    target_link_libraries(3su-relay PRIVATE 3su_relay)
    add_executable(relay_tests tests/relay_test.cpp)
    target_link_libraries(relay_tests PRIVATE 3su_relay)
    add_test(NAME relay_tests COMMAND relay_tests)
endif()
