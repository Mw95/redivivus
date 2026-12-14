# The native Linux build: the shared game code, the D2Uni software renderer on SDL3 and D2OpenGL
# through SDL3 and libGL, compiled with clang for x86_64 or arm64 against the Win32Posix layer
# (Source/StormMac/Win32Posix). Included from CMakeLists.txt when the toolchain is
# cmake/linux-clang.cmake. It mirrors cmake/mac-modern.cmake target for target; what differs:
#
#   - the target axes (detected, Source/D2Headers/D2Arch.h): D2_OS_LINUX (not D2_OS_MAC),
#     D2_BACKEND_POSIX, D2_MAC_CARBON=0. Linux takes
#     the 1.14d Windows game's behaviour wherever the 1.14d Mac build differs from it, and the
#     POSIX layer's wherever the build is simply not Windows.
#   - no bundle and no frameworks: OpenGL is libGL (an OpenGL 2.1 compatibility context through
#     SDL3, as on the Mac), and the Mac menu bar (Win32Posix/MacMenu.mm) is not built.
#   - the renderer: D2OpenGL by default, where the Mac defaults to D2Uni. -nogl asks for D2Uni,
#     and a GL that gives no 2.1 context falls back to it (OGL_SdlPreferOpenGL, oglSdl.cpp).
#   - the player's files follow XDG: saves and Registry.ini under $XDG_DATA_HOME/Diablo II
#     (default ~/.local/share/Diablo II), see Win32Posix/KernelPaths.cpp.
#
# Android (ANDROID, the NDK's toolchain: docs/building-android.md) is this build too, D2_OS_ANDROID
# set with D2_OS_LINUX. What differs there: no OpenGL (D2Uni presents through SDL3's GPU API, on
# Vulkan), SDL3 built from its source as libSDL3.so (cmake/sdl3-source.cmake), the game a shared
# library, libmain.so, that SDL's Java activity loads (android/), and FFmpeg linked in statically
# from REDIVIVUS_ANDROID_FFMPEG (cmake/ffmpeg-static.sh android) or no videos.
#
# Targets:
#   d2_modern              the game executable ("diablo2"), outside `all` like the Mac one.
#   d2_modern_objs, d2_modern_opengl_objs, d2_uni_objs, d2_win32posix(_kernel)   as on the Mac.
#   d2host                 with REDIVIVUS_SERVER: the dedicated server, native (cmake/linux-server.cmake).
#   the layer's unit tests (d2_win32posix_test, d2_sockets_test, d2_smem_test, ...).

if(ANDROID)
    # Android has OpenGL ES, not the OpenGL 2.1 D2OpenGL draws with.
    set(REDIVIVUS_OPENGL OFF CACHE BOOL "No D2OpenGL on Android" FORCE)
    # Gradle's release build asks for RelWithDebInfo (-O2). The game's C++ is built as link.sh
    # builds it, unoptimised, whatever the build type: an optimised build of decompiled code is an
    # experiment (CMakeLists.txt), and at -O2 calls to functions declared inline elsewhere go
    # unresolved. SDL3, which is C, keeps the build type's flags.
    foreach(_cfg RELEASE RELWITHDEBINFO MINSIZEREL)
        set(CMAKE_CXX_FLAGS_${_cfg} "-g")
    endforeach()
    # The exception, by choice: the game's and the layer's C++ at -O2 in every build type. A
    # RelWithDebInfo Linux build passes the same tests as the unoptimised one (the engine test's
    # same 3 failures), but the game has not yet been played optimised: off by default, for
    # comparing speed and behaviour on a device. Gradle: d2.optimize=true.
    option(REDIVIVUS_OPTIMIZE "Android: compile the game's C++ at -O2 (default: unoptimised, as link.sh)" OFF)
endif()
set(D2_OPTIMIZE_FLAGS)
if(ANDROID AND REDIVIVUS_OPTIMIZE)
    set(D2_OPTIMIZE_FLAGS -O2)
    message(STATUS "REDIVIVUS_OPTIMIZE: the game's C++ at -O2")
endif()
option(REDIVIVUS_OPENGL
    "Link the D2OpenGL renderer into d2_modern as video mode 5 (the default; -nogl for D2Uni), defining D2_RENDERER_OPENGL=1." ON)
option(REDIVIVUS_SERVER
    "Also build the dedicated server (d2host) from the server modules, every unit of it compiled with D2_TARGET_SERVER=1." OFF)

# char is signed, as on Windows, macOS and x86 Linux: arm64 Linux makes it unsigned, and the
# decompiled code reads signed counts and offsets through char (the RLE blitters' runs, ...).
add_compile_options(-fsigned-char)
# The target axes reach every C++ and Objective-C++ unit, the ones that are not given d2_platform.h
# too (the Win32Posix layer reads only its own host headers): D2Arch.h detects them.
add_compile_options("$<$<COMPILE_LANGUAGE:CXX,OBJCXX>:SHELL:-include ${CMAKE_SOURCE_DIR}/Source/D2Headers/D2Arch.h>")

# The compiler's own flags: clang (cmake/linux-clang.cmake) takes the macOS build's, GCC
# (cmake/linux-gcc.cmake) the nearest it has - no Pascal strings (only Mac-only code uses them)
# and no -Wshorten-64-to-32.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(D2_LINUX_CC_FLAGS -Wno-write-strings -fmax-errors=0)
    set(D2_LINUX_SHORTEN_FLAGS)
else()
    set(D2_LINUX_CC_FLAGS -fpascal-strings -Wno-writable-strings -ferror-limit=0)
    set(D2_LINUX_SHORTEN_FLAGS -Wshorten-64-to-32)
endif()
# VC8 knew no type-based aliasing, and the decompiled code reads one record through another's
# type (Storm's list links as each element's own fields, 16-bit stores into 32-bit flags). An
# optimised build (-O2, both compilers) would reorder those accesses: SComp's Huffman tree then
# faults. Like -fwrapv, this keeps the original's semantics; at -O0 it changes nothing.
list(APPEND D2_LINUX_CC_FLAGS -fno-strict-aliasing)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(D2_LINUX_ARCH ARM64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    set(D2_LINUX_ARCH X64)
else()
    message(FATAL_ERROR "linux-modern: unsupported architecture ${CMAKE_SYSTEM_PROCESSOR} (x86_64 or aarch64)")
endif()

set(D2_MODERN_MODULES
    D2Common D2CMP D2Lang D2Game D2Client Fog Storm D2Win D2gfx D2Sound D2Net D2Launch D2Hell
    D2Multi D2MCPClient Bnclient Game)
set(D2_MODERN_SOURCES)
foreach(m IN LISTS D2_MODERN_MODULES)
    file(GLOB_RECURSE _m_sources CONFIGURE_DEPENDS LIST_DIRECTORIES false
        "${CMAKE_SOURCE_DIR}/Source/${m}/*.cpp")
    list(APPEND D2_MODERN_SOURCES ${_m_sources})
    if(EXISTS "${CMAKE_SOURCE_DIR}/Source/globals/${m}.cpp")
        list(APPEND D2_MODERN_SOURCES "${CMAKE_SOURCE_DIR}/Source/globals/${m}.cpp")
    endif()
endforeach()
list(APPEND D2_MODERN_SOURCES "${CMAKE_SOURCE_DIR}/Source/globals/globals.cpp")
# crashy's source files (3rdparty/crashy/src): its report file and process calls (Windows only;
# 3rdparty/modernstubs stands in) and the Fog crash, symbol and file helpers that sit among them,
# which every build needs.
foreach(_crashy_unit inspectorreport win/BlizzardError BlizzardError win/DebugHelp win/Logging win/Exception Utils win/Utils win/Context win/Module win/StackTrace)
    list(APPEND D2_MODERN_SOURCES "${CMAKE_SOURCE_DIR}/3rdparty/crashy/src/${_crashy_unit}.cpp")
endforeach()
list(APPEND D2_MODERN_SOURCES "${CMAKE_SOURCE_DIR}/Redivivus/d2_static_init.cpp")
list(FILTER D2_MODERN_SOURCES EXCLUDE REGEX "/Source/(D2gfx|D2Hell)/Mac/")
# Unit tests next to the code they test (Source/<module>/.../Tests/) build as their own executables.
list(FILTER D2_MODERN_SOURCES EXCLUDE REGEX "/Tests/")
# The Windows LNG resource loader and the Warden client, left out as in the macOS builds.
list(FILTER D2_MODERN_SOURCES EXCLUDE REGEX "/Source/D2Client/Core/Lng\\.cpp$")
list(FILTER D2_MODERN_SOURCES EXCLUDE REGEX "/Source/D2Client/Warden/(WardenClient\\.cpp|NWardenClient/.*)$")

file(GLOB _ogl_sources CONFIGURE_DEPENDS LIST_DIRECTORIES false
    "${CMAKE_SOURCE_DIR}/Source/D2OpenGL/Src/*.cpp"
    "${CMAKE_SOURCE_DIR}/Source/MacSpecific/Source/CD2Textures/*.cpp")
list(FILTER _ogl_sources EXCLUDE REGEX "/Source/D2OpenGL/Src/MacSdkOnWin32\\.cpp$")
list(REMOVE_DUPLICATES D2_MODERN_SOURCES)
list(SORT D2_MODERN_SOURCES)

file(GLOB_RECURSE _modern_headers CONFIGURE_DEPENDS LIST_DIRECTORIES false
    "${CMAKE_SOURCE_DIR}/Source/*.h")
list(FILTER _modern_headers EXCLUDE REGEX
    "^${CMAKE_SOURCE_DIR}/Source/(D2OpenGL|MacSpecific|StormMac|D2Rave|D2Uni|D2Server|D2VideoTest|Launcher)/")
set(D2_MODERN_INCLUDE_DIRS "${CMAKE_SOURCE_DIR}")
foreach(h IN LISTS _modern_headers)
    get_filename_component(_dir "${h}" DIRECTORY)
    list(APPEND D2_MODERN_INCLUDE_DIRS "${_dir}")
endforeach()
list(REMOVE_DUPLICATES D2_MODERN_INCLUDE_DIRS)

# -g and no -O, -fwrapv, d2_platform.h forced ahead of every unit and the warnings, as the modern
# macOS build has them (cmake/mac-modern.cmake).
function(d2_modern_game_setup _target)
    set_target_properties(${_target} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS ON)
    target_include_directories(${_target} PRIVATE ${D2_MODERN_INCLUDE_DIRS})
    target_compile_definitions(${_target} PRIVATE D2_TARGET_CLIENT=1)
    if(REDIVIVUS_OPENGL)
        target_compile_definitions(${_target} PRIVATE D2_RENDERER_OPENGL=1)
    endif()
    target_compile_options(${_target} PRIVATE
        -g ${D2_OPTIMIZE_FLAGS} -fwrapv ${D2_LINUX_CC_FLAGS}
        ${D2_LINUX_SHORTEN_FLAGS} -Wno-ignored-attributes -Wno-deprecated-declarations
        "SHELL:-include ${CMAKE_SOURCE_DIR}/Source/D2Headers/d2_platform.h"
        -Werror=implicit-function-declaration)
endfunction()

add_library(d2_modern_objs OBJECT EXCLUDE_FROM_ALL ${D2_MODERN_SOURCES})
d2_modern_game_setup(d2_modern_objs)
add_library(d2_modern_opengl_objs OBJECT EXCLUDE_FROM_ALL ${_ogl_sources})
d2_modern_game_setup(d2_modern_opengl_objs)
if(NOT ANDROID)
    add_custom_target(d2_modern_opengl_built DEPENDS $<TARGET_OBJECTS:d2_modern_opengl_objs>)
    add_dependencies(d2_modern_objs d2_modern_opengl_built)
endif()

file(GLOB _uni_sources CONFIGURE_DEPENDS LIST_DIRECTORIES false "${CMAKE_SOURCE_DIR}/Source/D2Uni/Src/*.cpp")
list(FILTER _uni_sources EXCLUDE REGEX "/Source/D2Uni/Src/(dspCore|qdCore)\\.cpp$")
# D2Gpu (Source/D2Gpu): the SDL3 GPU API presenter D2Uni's SDL back end uses when it has a device.
file(GLOB _gpu_sources CONFIGURE_DEPENDS LIST_DIRECTORIES false "${CMAKE_SOURCE_DIR}/Source/D2Gpu/Src/*.cpp")
list(APPEND _uni_sources ${_gpu_sources})

# ---- Win32Posix and the link ----
# As cmake/mac-modern.cmake, less the Objective-C units (the AppKit menu bar).
file(GLOB _posix_all CONFIGURE_DEPENDS LIST_DIRECTORIES false
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/*.cpp")
set(_posix_kernel ${_posix_all})
list(FILTER _posix_kernel INCLUDE REGEX "/Win32Posix/Kernel[^/]*\\.cpp$")
set(_posix_rest ${_posix_all})
list(FILTER _posix_rest EXCLUDE REGEX "/Win32Posix/Kernel[^/]*\\.cpp$")
set(_posix_system_only "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/SocketsBsd.cpp")
foreach(_src IN LISTS _posix_all)
    file(STRINGS "${_src}" _reads_host REGEX "#include \"Source/StormMac/Win32Posix/Win32Posix(Host|KernelPriv)\\.h\"" LIMIT_COUNT 1)
    if(NOT _reads_host AND NOT _src IN_LIST _posix_system_only)
        set_source_files_properties("${_src}" PROPERTIES
            COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/Source/D2Headers/d2_platform.h")
    endif()
endforeach()

function(d2_win32posix_setup _target)
    set_target_properties(${_target} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS ON)
    target_include_directories(${_target} PRIVATE "${CMAKE_SOURCE_DIR}")
    target_compile_definitions(${_target} PRIVATE D2_TARGET_CLIENT=1)
    target_compile_options(${_target} PRIVATE
        -g ${D2_OPTIMIZE_FLAGS} -fwrapv ${D2_LINUX_CC_FLAGS} ${D2_LINUX_SHORTEN_FLAGS} -Wno-ignored-attributes
        -Wno-deprecated-declarations -Werror=implicit-function-declaration)
endfunction()

add_library(d2_win32posix_kernel OBJECT EXCLUDE_FROM_ALL ${_posix_kernel})
d2_win32posix_setup(d2_win32posix_kernel)

find_package(Threads REQUIRED)

set(_d2_ffmpeg_static OFF)
set(_media_libs)
if(ANDROID)
    # FFmpeg as static libraries built by cmake/ffmpeg-static.sh for the NDK, linked in, as on iOS.
    set(REDIVIVUS_ANDROID_FFMPEG "" CACHE PATH
        "Android: the prefix cmake/ffmpeg-static.sh installed FFmpeg into (include/, lib/*.a); empty: no videos")
    if(REDIVIVUS_ANDROID_FFMPEG AND EXISTS "${REDIVIVUS_ANDROID_FFMPEG}/include/libavformat/avformat.h")
        set(REDIVIVUS_FFMPEG_INCLUDE "${REDIVIVUS_ANDROID_FFMPEG}/include")
        set(_d2_ffmpeg_static ON)
        foreach(_lib avformat avcodec swresample swscale avutil)
            list(APPEND _media_libs "${REDIVIVUS_ANDROID_FFMPEG}/lib/lib${_lib}.a")
        endforeach()
    endif()
else()
    find_path(REDIVIVUS_FFMPEG_INCLUDE libavformat/avformat.h
        PATHS ENV REDIVIVUS_FFMPEG_INCLUDE /usr/include/${CMAKE_LIBRARY_ARCHITECTURE} /usr/include /usr/local/include
        PATH_SUFFIXES ffmpeg NO_DEFAULT_PATH
        DOC "include/ of FFmpeg (libavformat/avformat.h ...): the Bink and Smacker videos")
endif()
if(_d2_ffmpeg_static)
    set(_d2_ffmpeg ON)
    message(STATUS "Bink and Smacker on FFmpeg, linked in from ${REDIVIVUS_ANDROID_FFMPEG}")
    set(_media_stubs)
elseif(NOT ANDROID AND EXISTS "${REDIVIVUS_FFMPEG_INCLUDE}/libavformat/avformat.h")
    set(_d2_ffmpeg ON)
    message(STATUS "Bink and Smacker on FFmpeg, headers from ${REDIVIVUS_FFMPEG_INCLUDE} (shared objects loaded at run time)")
    set(_media_stubs)
else()
    message(STATUS "No FFmpeg headers: Bink and Smacker are stubs, every video is skipped")
    set(_media_stubs
        "${CMAKE_SOURCE_DIR}/3rdparty/modernstubs/bink_stub.cpp"
        "${CMAKE_SOURCE_DIR}/3rdparty/modernstubs/smack_stub.cpp")
endif()

add_library(d2_modern_link_deps OBJECT EXCLUDE_FROM_ALL
    ${_media_stubs}
    "${CMAKE_SOURCE_DIR}/3rdparty/modernstubs/crashy_posix.cpp"
    "${CMAKE_SOURCE_DIR}/Redivivus/x64/d2_ijl.cpp")
d2_win32posix_setup(d2_modern_link_deps)
target_include_directories(d2_modern_link_deps PRIVATE ${D2_MODERN_INCLUDE_DIRS})
target_include_directories(d2_modern_link_deps SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/3rdparty/stb")
set_source_files_properties("${CMAKE_SOURCE_DIR}/Redivivus/x64/d2_ijl.cpp" PROPERTIES COMPILE_OPTIONS -Wno-unused-function)

if(ANDROID)
    include("${CMAKE_SOURCE_DIR}/cmake/sdl3-source.cmake")
    # Main.cpp takes SDL_main.h there.
    target_link_libraries(d2_modern_objs PRIVATE SDL3::SDL3)
    set(_d2_gl_ok ON)
else()
    find_package(SDL3 CONFIG QUIET)
    set(OpenGL_GL_PREFERENCE LEGACY)
    find_package(OpenGL QUIET)
    if(TARGET OpenGL::GL AND TARGET OpenGL::GLU)
        set(_d2_gl_ok ON)
    endif()
endif()
if(SDL3_FOUND AND _d2_gl_ok)
    add_library(d2_uni_objs OBJECT EXCLUDE_FROM_ALL ${_uni_sources})
    d2_modern_game_setup(d2_uni_objs)
    target_link_libraries(d2_uni_objs PRIVATE SDL3::SDL3)
    target_link_libraries(d2_modern_opengl_objs PRIVATE SDL3::SDL3)
    if(REDIVIVUS_OPENGL)
        set(_ogl_objs $<TARGET_OBJECTS:d2_modern_opengl_objs>)
    endif()
    if(_posix_rest)
        add_library(d2_win32posix OBJECT EXCLUDE_FROM_ALL ${_posix_rest})
        d2_win32posix_setup(d2_win32posix)
        target_link_libraries(d2_win32posix PRIVATE SDL3::SDL3)
        set(_posix_rest_objs $<TARGET_OBJECTS:d2_win32posix>)
    endif()
    if(_d2_ffmpeg)
        add_library(d2_modern_media OBJECT EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/Redivivus/x64/d2_bink.cpp"
            "${CMAKE_SOURCE_DIR}/Redivivus/x64/d2_smack.cpp"
            "${CMAKE_SOURCE_DIR}/Redivivus/x64/d2_media.cpp"
            "${CMAKE_SOURCE_DIR}/Redivivus/x64/d2_ffmpeg.cpp"
            "${CMAKE_SOURCE_DIR}/Redivivus/x64/d2_pcmout.cpp")
        d2_win32posix_setup(d2_modern_media)
        target_include_directories(d2_modern_media SYSTEM PRIVATE "${REDIVIVUS_FFMPEG_INCLUDE}")
        if(_d2_ffmpeg_static)
            target_compile_definitions(d2_modern_media PRIVATE D2_FFMPEG_STATIC=1)
        endif()
        target_link_libraries(d2_modern_media PRIVATE SDL3::SDL3)
        set(_media_objs $<TARGET_OBJECTS:d2_modern_media>)
    endif()
    set(_d2_modern_objects
        $<TARGET_OBJECTS:d2_modern_objs> $<TARGET_OBJECTS:d2_uni_objs> $<TARGET_OBJECTS:d2_win32posix_kernel>
        ${_posix_rest_objs} $<TARGET_OBJECTS:d2_modern_link_deps> ${_media_objs} ${_ogl_objs})
  if(ANDROID)
    # libmain.so: SDL's Java activity loads it and calls SDL_main (Main.cpp) on a thread of its own.
    add_library(d2_modern SHARED EXCLUDE_FROM_ALL ${_d2_modern_objects})
    set_target_properties(d2_modern PROPERTIES OUTPUT_NAME "main")
    find_library(_d2_android_log log REQUIRED)
    find_library(_d2_android_lib android REQUIRED)
    target_link_libraries(d2_modern PRIVATE SDL3::SDL3 ${_media_libs} ${_d2_android_log} ${_d2_android_lib}
        Threads::Threads ${CMAKE_DL_LIBS} m)
    # Every page of a 16 KB-page device (Android 15) needs the segments aligned to it. The library's
    # own symbols bind to themselves (-Bsymbolic): FFmpeg's NEON code addresses its tables
    # PC-relative, which a shared library allows only for a symbol no other module can replace.
    target_link_options(d2_modern PRIVATE "-Wl,-z,max-page-size=16384" "-Wl,-Bsymbolic")
  else()
    add_executable(d2_modern EXCLUDE_FROM_ALL ${_d2_modern_objects})
    set_target_properties(d2_modern PROPERTIES OUTPUT_NAME "diablo2")
    target_link_libraries(d2_modern PRIVATE SDL3::SDL3 OpenGL::GL OpenGL::GLU Threads::Threads ${CMAKE_DL_LIBS} m)
    # The tree's packed records keep 1.14d's offsets, so pointers in their static tables fall on
    # 4-byte boundaries; ELF relative relocations take them as they are (no -no_fixup_chains).
    # The executable finds an SDL3 shipped beside it (the release tarball) before the system's.
    set_target_properties(d2_modern PROPERTIES BUILD_RPATH "$ORIGIN" INSTALL_RPATH "$ORIGIN")
    # GetProcAddress on the program's own module is dlsym on it (Win32Posix/KernelProcess.cpp),
    # which finds what a Mach-O executable exports by default and an ELF one only with -rdynamic.
    set_target_properties(d2_modern PROPERTIES ENABLE_EXPORTS ON)
  endif()

    add_executable(d2_directsound_test EXCLUDE_FROM_ALL
        "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/DirectSoundTest.cpp"
        "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/DirectSound.cpp"
        $<TARGET_OBJECTS:d2_win32posix_kernel>)
    d2_win32posix_setup(d2_directsound_test)
    target_link_libraries(d2_directsound_test PRIVATE SDL3::SDL3 Threads::Threads ${CMAKE_DL_LIBS})
    set_source_files_properties("${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/DirectSoundTest.cpp" PROPERTIES
        COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/Source/D2Headers/d2_platform.h")

    add_executable(d2_uni_test EXCLUDE_FROM_ALL
        "${CMAKE_SOURCE_DIR}/Source/D2Uni/Tests/UniSdlTest.cpp"
        "${CMAKE_SOURCE_DIR}/Source/D2gfx/Src/D2GFXTiles.cpp"
        "${CMAKE_SOURCE_DIR}/Source/D2gfx/Src/D2GFXText.cpp"
        "${CMAKE_SOURCE_DIR}/Source/globals/D2gfx.cpp"
        "${CMAKE_SOURCE_DIR}/Source/D2CMP/Src/CelCmp.cpp"
        "${CMAKE_SOURCE_DIR}/Source/D2CMP/Src/FastCmp.cpp"
        "${CMAKE_SOURCE_DIR}/Source/D2CMP/Src/stpl_CELLIST.cpp"
        "${CMAKE_SOURCE_DIR}/Source/D2CMP/Src/CelCmp/stpl_CELLIST.cpp"
        "${CMAKE_SOURCE_DIR}/Source/globals/D2CMP.cpp"
        "${CMAKE_SOURCE_DIR}/Source/Storm/Source/SMem.cpp"
        "${CMAKE_SOURCE_DIR}/Source/Storm/Source/SMemOps.cpp"
        $<TARGET_OBJECTS:d2_uni_objs> $<TARGET_OBJECTS:d2_win32posix_kernel> ${_posix_rest_objs})
    d2_modern_game_setup(d2_uni_test)
    target_link_libraries(d2_uni_test PRIVATE SDL3::SDL3 Threads::Threads ${CMAKE_DL_LIBS})

    # d2_bink_test  the Bink shim (Redivivus/x64/test/bink_reopen_test.cpp), as on the Mac; with
    #               --expect-ffmpeg it checks the run-time loader finds FFmpeg's shared libraries.
    if(_d2_ffmpeg AND NOT _d2_ffmpeg_static)
        add_executable(d2_bink_test EXCLUDE_FROM_ALL
            "${CMAKE_SOURCE_DIR}/Redivivus/x64/test/bink_reopen_test.cpp"
            "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/DirectSound.cpp"
            $<TARGET_OBJECTS:d2_modern_media> $<TARGET_OBJECTS:d2_win32posix_kernel>)
        d2_win32posix_setup(d2_bink_test)
        target_include_directories(d2_bink_test SYSTEM PRIVATE "${REDIVIVUS_FFMPEG_INCLUDE}")
        target_link_libraries(d2_bink_test PRIVATE SDL3::SDL3 Threads::Threads ${CMAKE_DL_LIBS})
        set_source_files_properties("${CMAKE_SOURCE_DIR}/Redivivus/x64/test/bink_reopen_test.cpp" PROPERTIES
            COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/Source/D2Headers/d2_platform.h")
    endif()

    # d2_smooth_test  the high frame rate interpolation (Source/D2Client/Game/Smooth.cpp) on fake
    #                 units; the user layer supplies the setting.
    add_executable(d2_smooth_test EXCLUDE_FROM_ALL
        "${CMAKE_SOURCE_DIR}/Source/D2Client/Game/Tests/SmoothTest.cpp"
        "${CMAKE_SOURCE_DIR}/Source/D2Client/Game/Smooth.cpp"
        $<TARGET_OBJECTS:d2_win32posix_kernel> ${_posix_rest_objs})
    d2_modern_game_setup(d2_smooth_test)
    target_link_libraries(d2_smooth_test PRIVATE SDL3::SDL3 Threads::Threads ${CMAKE_DL_LIBS})

    # The user layer's test, as on the Mac (Source/StormMac/Win32Posix/Tests/UserTest.cpp): SDL
    # events through the pump into WM_* messages, on SDL's dummy video driver.
    add_executable(d2_user_test EXCLUDE_FROM_ALL
        "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/UserTest.cpp"
        $<TARGET_OBJECTS:d2_win32posix_kernel> ${_posix_rest_objs})
    d2_win32posix_setup(d2_user_test)
    target_link_libraries(d2_user_test PRIVATE SDL3::SDL3 Threads::Threads ${CMAKE_DL_LIBS})
    set_source_files_properties("${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/UserTest.cpp" PROPERTIES
        COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/Source/D2Headers/d2_platform.h")
else()
    message(STATUS "linux-modern: no SDL3, OpenGL or GLU; d2_modern and d2_directsound_test are not defined")
endif()

add_executable(d2_sockets_test EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/SocketsTest.cpp"
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Sockets.cpp"
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/SocketsBsd.cpp"
    $<TARGET_OBJECTS:d2_win32posix_kernel>)
d2_win32posix_setup(d2_sockets_test)
target_link_libraries(d2_sockets_test PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
set_source_files_properties("${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/SocketsTest.cpp" PROPERTIES
    COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/Source/D2Headers/d2_platform.h")

add_executable(d2_win32posix_test EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/KernelTest.cpp"
    $<TARGET_OBJECTS:d2_win32posix_kernel>)
d2_win32posix_setup(d2_win32posix_test)
set_target_properties(d2_win32posix_test PROPERTIES ENABLE_EXPORTS ON)
target_link_libraries(d2_win32posix_test PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

add_executable(d2_mpqdir_test EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/MpqDirTest.cpp"
    $<TARGET_OBJECTS:d2_win32posix_kernel>)
d2_win32posix_setup(d2_mpqdir_test)
target_link_libraries(d2_mpqdir_test PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

add_executable(d2_smem_test EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/SMemTest.cpp"
    "${CMAKE_SOURCE_DIR}/Source/Storm/Source/SMem.cpp"
    "${CMAKE_SOURCE_DIR}/Source/Storm/Source/SMemOps.cpp"
    $<TARGET_OBJECTS:d2_win32posix_kernel>)
d2_win32posix_setup(d2_smem_test)
target_include_directories(d2_smem_test PRIVATE ${D2_MODERN_INCLUDE_DIRS})
target_compile_options(d2_smem_test PRIVATE
    "SHELL:-include ${CMAKE_SOURCE_DIR}/Source/D2Headers/d2_platform.h")
target_link_libraries(d2_smem_test PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

add_executable(d2_fogmem_test EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/FogMemoryTest.cpp"
    "${CMAKE_SOURCE_DIR}/Source/Fog/Memory.cpp"
    $<TARGET_OBJECTS:d2_win32posix_kernel>)
d2_win32posix_setup(d2_fogmem_test)
target_include_directories(d2_fogmem_test PRIVATE ${D2_MODERN_INCLUDE_DIRS})
target_compile_options(d2_fogmem_test PRIVATE
    "SHELL:-include ${CMAKE_SOURCE_DIR}/Source/D2Headers/d2_platform.h")
target_link_libraries(d2_fogmem_test PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

file(GLOB _d2_scomp_codec_sources LIST_DIRECTORIES false
    "${CMAKE_SOURCE_DIR}/Source/Storm/3rdparty/zlib/*.cpp"
    "${CMAKE_SOURCE_DIR}/Source/Storm/3rdparty/PKWARE/*.cpp")
add_executable(d2_scomp_test EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/SCompTest.cpp"
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Runtime.cpp"
    "${CMAKE_SOURCE_DIR}/Source/Storm/Source/SComp.cpp"
    "${CMAKE_SOURCE_DIR}/Source/Storm/Source/SMem.cpp"
    "${CMAKE_SOURCE_DIR}/Source/Storm/Source/SMemOps.cpp"
    ${_d2_scomp_codec_sources}
    "${CMAKE_SOURCE_DIR}/Source/globals/Storm.cpp"
    "${CMAKE_SOURCE_DIR}/Source/globals/globals.cpp"
    $<TARGET_OBJECTS:d2_win32posix_kernel>)
d2_win32posix_setup(d2_scomp_test)
target_include_directories(d2_scomp_test PRIVATE ${D2_MODERN_INCLUDE_DIRS})
target_compile_options(d2_scomp_test PRIVATE
    "SHELL:-include ${CMAKE_SOURCE_DIR}/Source/D2Headers/d2_platform.h")
target_link_libraries(d2_scomp_test PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

add_executable(d2_win32posix_crt_test EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/Source/StormMac/Win32Posix/Tests/CrtTest.cpp"
    $<TARGET_OBJECTS:d2_win32posix_kernel>)
d2_win32posix_setup(d2_win32posix_crt_test)
target_link_libraries(d2_win32posix_crt_test PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

include("${CMAKE_SOURCE_DIR}/cmake/tests.cmake")
d2_add_layer_tests()

if(REDIVIVUS_SERVER)
    include("${CMAKE_SOURCE_DIR}/cmake/linux-server.cmake")
endif()
