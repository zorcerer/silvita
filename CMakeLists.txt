# SPDX-License-Identifier: GPL-3.0-or-later
# Silvita, a client for Silo. PS Vita build:
#   cmake -B build -G Ninja -DPLATFORM_PSV=ON -DUSE_GXM=ON -DUSE_VITA_SHARK=OFF
#   cmake --build build        -> build/Silvita.vpk
# The Vita structure follows Switchfin's CMakeLists.txt (Apache-2.0).
cmake_minimum_required(VERSION 3.18)

set(BOREALIS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/library/borealis)
set(BOREALIS_LIBRARY ${BOREALIS_DIR}/library)
include(${BOREALIS_LIBRARY}/cmake/commonOption.cmake)
include(${BOREALIS_LIBRARY}/cmake/toolchain.cmake)

project(Silvita CXX C)
set(VERSION_MAJOR "0")
set(VERSION_MINOR "1")
set(VERSION_ALTER "0")
set(APP_VERSION "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_ALTER}")
# TITLE_ID: 4 letters + 5 digits, unique on the device.
set(VITA_TITLEID "SLVT00001")
set(VITA_VERSION "00.10")
set(PROJECT_RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/resources)

if (NOT PLATFORM_PSV)
    message(FATAL_ERROR "Silvita builds for the PS Vita only: -DPLATFORM_PSV=ON -DUSE_GXM=ON")
endif ()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "" FORCE)
endif ()

add_subdirectory(${BOREALIS_LIBRARY} borealis)

# Emulator-only build: Vita3K does not render borealis's stencil-cut focus
# shadow (a rect with a rounded hole), which hides focused items. Use
# borealis's plain border instead. Never set for release VPKs.
option(SILVITA_VITA3K "Build for UI checks in Vita3K" OFF)
if (SILVITA_VITA3K)
    target_compile_definitions(borealis PRIVATE SIMPLE_HIGHLIGHT)
    set(SILVITA_APP_DEFS SILVITA_VITA3K)
    set(VITA_TITLEID "SLVT00099")
endif ()

find_package(PkgConfig REQUIRED)
pkg_search_module(MPV REQUIRED mpv)
pkg_search_module(LIBWEBP REQUIRED libwebp)
find_package(CURL REQUIRED)

file(GLOB_RECURSE APP_SRC CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/app/*.cpp)
program_target(${PROJECT_NAME} "${APP_SRC}")
target_include_directories(${PROJECT_NAME} PRIVATE app ${MPV_INCLUDE_DIRS} ${LIBWEBP_INCLUDE_DIRS})
target_link_directories(${PROJECT_NAME} PRIVATE ${MPV_LIBRARY_DIRS} ${LIBWEBP_LIBRARY_DIRS})
target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wno-unused-parameter -ffunction-sections -fdata-sections)
target_compile_definitions(${PROJECT_NAME} PRIVATE APP_VERSION="${APP_VERSION}" ${SILVITA_APP_DEFS})
target_link_libraries(${PROJECT_NAME} PRIVATE
    borealis
    ${MPV_STATIC_LIBRARIES}
    ${LIBWEBP_LIBRARIES}
    CURL::libcurl
    SceVshBridge_stub
    SceAppMgr_stub
)

configure_file(${CMAKE_SOURCE_DIR}/platform/vita/template.xml.in ${CMAKE_BINARY_DIR}/template.xml @ONLY)
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12")  # larger user memory budget
# Leave room after .text for the module info vita-elf-create appends
# (Switchfin: avoids "segment 1 overlaps" near a 64 KiB boundary).
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--defsym=__sce_headroom=0x2000 -Wl,--gc-sections)
vita_create_self(${PROJECT_NAME}.self ${PROJECT_NAME} UNSAFE NOASLR)
vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} ${PROJECT_NAME}.self
    VERSION ${VITA_VERSION}
    NAME "Silvita"
    FILE ${CMAKE_SOURCE_DIR}/platform/vita/sce_sys/icon0.png sce_sys/icon0.png
    FILE ${CMAKE_SOURCE_DIR}/platform/vita/sce_sys/pic0.png sce_sys/pic0.png
    FILE ${CMAKE_SOURCE_DIR}/platform/vita/sce_sys/bg.png sce_sys/livearea/contents/bg.png
    FILE ${CMAKE_SOURCE_DIR}/platform/vita/sce_sys/startup.png sce_sys/livearea/contents/startup.png
    FILE ${CMAKE_BINARY_DIR}/template.xml sce_sys/livearea/contents/template.xml
    FILE ${PROJECT_RESOURCES} resources
)
