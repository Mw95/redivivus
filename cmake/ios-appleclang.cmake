# The iOS and iPadOS build: the modern macOS build's sources (cmake/mac-modern.cmake, with D2_IOS)
# compiled with Apple clang for arm64, for a device or the simulator, into "Diablo II.app".
# docs/building-ios.md has the steps; docs/ios-port-plan.md the plan.
#
#   cmake -S . -B build-ios -G Xcode -DCMAKE_TOOLCHAIN_FILE=cmake/ios-appleclang.cmake \
#         -DD2_IOS_TEAM=<your team id>
#   cmake --build build-ios --config Debug --target d2_modern
#
# The Xcode generator, because Xcode signs the app: with a free Apple ID ("Personal Team") only
# Xcode's automatic signing can make the provisioning profile a device needs. Open
# build-ios/Diablo II.xcodeproj in Xcode to run it on a device or in the simulator.
#
# D2_IOS_SIMULATOR  ON: build for the simulator (arm64, Apple silicon Macs) instead of a device.
# D2_IOS_TEAM       the development team the app is signed for (Xcode, Settings, Accounts: the
#                   Personal Team's id). Without it the app builds unsigned: enough for the
#                   simulator, not for a device.
# D2_XCODE          the Xcode developer directory, as for the macOS build.
# SDL3 is built from its source with the game (static, cmake/sdl3-source.cmake).

set(CMAKE_SYSTEM_NAME iOS)

set(D2_MAC_MODERN ON CACHE BOOL "The modern Apple build (cmake/mac-modern.cmake)" FORCE)
set(D2_IOS ON CACHE BOOL "The iOS and iPadOS build (cmake/mac-modern.cmake, cmake/ios-appleclang.cmake)" FORCE)

option(D2_IOS_SIMULATOR "Build for the iOS simulator instead of a device" OFF)

if(NOT D2_XCODE)
    set(D2_XCODE "/Applications/Xcode.app/Contents/Developer")
endif()
set(D2_XCODE "${D2_XCODE}" CACHE PATH "Xcode developer directory")
if(D2_IOS_SIMULATOR)
    set(_d2_platform iPhoneSimulator)
    set(_d2_sdk_name iphonesimulator)
else()
    set(_d2_platform iPhoneOS)
    set(_d2_sdk_name iphoneos)
endif()
set(_d2_sdk "${D2_XCODE}/Platforms/${_d2_platform}.platform/Developer/SDKs/${_d2_platform}.sdk")
set(_d2_clang "${D2_XCODE}/Toolchains/XcodeDefault.xctoolchain/usr/bin/clang")
if(NOT EXISTS "${_d2_clang}")
    message(FATAL_ERROR "No Apple clang at ${_d2_clang}: set D2_XCODE to an Xcode developer directory.")
endif()
if(NOT EXISTS "${_d2_sdk}")
    message(FATAL_ERROR "No ${_d2_platform} SDK at ${_d2_sdk}: install the iOS platform in Xcode (Settings, Components).")
endif()

set(CMAKE_C_COMPILER   "${_d2_clang}")
set(CMAKE_CXX_COMPILER "${_d2_clang}++")
# The SDK by name, so the Xcode generator can switch between device and simulator itself.
set(CMAKE_OSX_SYSROOT "${_d2_sdk_name}" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "arm64 only")
# iOS 16: Metal for SDL3's GPU API (docs/ios-port-plan.md, phase 4), and every iPhone since the XS.
set(CMAKE_OSX_DEPLOYMENT_TARGET 16.0 CACHE STRING "")
set(CMAKE_XCODE_ATTRIBUTE_ONLY_ACTIVE_ARCH NO)
# The finished app is a bundle; the try_compile checks are static libraries, which need no signing.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
