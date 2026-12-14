# SDL3 for the iOS build (cmake/mac-modern.cmake with D2_IOS): built from its source with the
# game, as a static library. Homebrew has no iOS SDL3, and an app for iOS links its libraries in
# (a framework of our own would need embedding and signing for nothing).
#
# D2_SDL3_SOURCE_DIR  a local SDL3 source tree (an unpacked release). Without it the release named
#                     below is downloaded once into the build directory.
#
# Defines SDL3::SDL3, as find_package(SDL3) does on the other builds. The same release as the
# Linux CI job (.github/workflows/linux.yml, SDL_VERSION).

set(D2_SDL3_VERSION 3.4.12)
set(D2_SDL3_SOURCE_DIR "" CACHE PATH "A local SDL3 source tree for the iOS build (empty: download release ${D2_SDL3_VERSION})")

include(FetchContent)
if(D2_SDL3_SOURCE_DIR)
    FetchContent_Declare(SDL3 SOURCE_DIR "${D2_SDL3_SOURCE_DIR}")
else()
    FetchContent_Declare(SDL3
        URL "https://github.com/libsdl-org/SDL/releases/download/release-${D2_SDL3_VERSION}/SDL3-${D2_SDL3_VERSION}.tar.gz"
        DOWNLOAD_EXTRACT_TIMESTAMP ON)
endif()

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
# The game takes its own main through SDL_main.h (Source/Game/Main.cpp).
FetchContent_MakeAvailable(SDL3)

if(NOT TARGET SDL3::SDL3)
    add_library(SDL3::SDL3 ALIAS SDL3-static)
endif()
set(SDL3_FOUND ON)
