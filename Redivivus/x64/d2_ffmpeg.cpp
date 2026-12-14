// Run-time loading of FFmpeg's shared libraries. See d2_ffmpeg.h.
#include "d2_ffmpeg.h"

#if defined(D2_FFMPEG_STATIC)
#include <stdio.h>
#elif !defined(_WIN32)
#include <dlfcn.h>
#include <limits.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#else
#include <windows.h>
#include <stdio.h>
#endif

#define D2_STR2(x) #x
#define D2_STR(x) D2_STR2(x)

#if defined(D2_FFMPEG_STATIC)
// The iOS and Android apps (cmake/ffmpeg-static.sh, REDIVIVUS_IOS_FFMPEG, REDIVIVUS_ANDROID_FFMPEG):
// FFmpeg linked in as static libraries, since an iOS app loads no library from outside itself and
// an Android one only those it carries. The table holds the functions' own
// addresses.
static const char* const g_aszDlls[] = {"FFmpeg (linked in)"};
enum { DLL_COUNT = 1 };

static const D2FFmpeg* Load() {
    static D2FFmpeg s_table;
#define D2_FFMPEG_RESOLVE(dll, name) s_table.name = &::name;
    D2_FFMPEG_FUNCS(D2_FFMPEG_RESOLVE)
#undef D2_FFMPEG_RESOLVE
    s_table.av_log_set_level(AV_LOG_ERROR);
    fprintf(stderr, "Bink: FFmpeg linked in (avformat %s)\n", D2_STR(LIBAVFORMAT_VERSION_MAJOR));
    return &s_table;
}
#elif !defined(_WIN32)
// The modern macOS and Linux builds (cmake/mac-modern.cmake, cmake/linux-modern.cmake): the same
// table from FFmpeg's shared libraries, opened with dlopen. Each name carries the library's major
// version, which the headers know, so a library with another ABI is never picked up. The
// directories, first hit wins: D2_FFMPEG_DIR alone when it is set (an empty or wrong one hides
// FFmpeg); otherwise
//   macOS  the bundle's Contents/Frameworks (the executable's ../Frameworks), then Homebrew's
//          /opt/homebrew/lib and /usr/local/lib. A dylib's own FFmpeg dependencies resolve
//          through its install names.
//   Linux  the executable's own directory (a release tarball's), then the system's library
//          search (the distribution's packages: libavformat60 and the rest).
#if defined(__APPLE__)
#define D2_FFMPEG_LIB(name, major) "lib" #name "." D2_STR(major) ".dylib"
#else
#define D2_FFMPEG_LIB(name, major) "lib" #name ".so." D2_STR(major)
#endif
static const char* const g_aszDlls[] = {
    D2_FFMPEG_LIB(avutil, LIBAVUTIL_VERSION_MAJOR),
    D2_FFMPEG_LIB(swresample, LIBSWRESAMPLE_VERSION_MAJOR),
    D2_FFMPEG_LIB(swscale, LIBSWSCALE_VERSION_MAJOR),
    D2_FFMPEG_LIB(avcodec, LIBAVCODEC_VERSION_MAJOR),
    D2_FFMPEG_LIB(avformat, LIBAVFORMAT_VERSION_MAJOR),
};
#undef D2_FFMPEG_LIB
enum { DLL_avutil, DLL_swresample, DLL_swscale, DLL_avcodec, DLL_avformat, DLL_COUNT };

static void Note(const char* pszFmt, const char* pszArg) {
    fprintf(stderr, pszFmt, pszArg);
}

// The directory the libraries are looked for in first: the bundle's Frameworks on macOS, the
// executable's own directory on Linux; from the executable's own path.
static bool ExecutableLibDir(char* pszOut, size_t nOut) {
    char szExe[PATH_MAX];
#if defined(__APPLE__)
    uint32_t nSize = sizeof szExe;
    if (_NSGetExecutablePath(szExe, &nSize) != 0) return false;
#else
    ssize_t nLen = readlink("/proc/self/exe", szExe, sizeof szExe - 1);
    if (nLen <= 0) return false;
    szExe[nLen] = '\0';
#endif
    char szReal[PATH_MAX];
    if (!realpath(szExe, szReal)) return false;
    char* pSlash = strrchr(szReal, '/');
    if (!pSlash) return false;
    *pSlash = '\0';
#if defined(__APPLE__)
    return snprintf(pszOut, nOut, "%s/../Frameworks", szReal) < (int)nOut;
#else
    return snprintf(pszOut, nOut, "%s", szReal) < (int)nOut;
#endif
}

// Opens every library from one directory, or none of them. An empty directory is the dynamic
// linker's own search (the bare file names).
static bool LoadFrom(const char* pszDir, void** ahMod) {
    for (int i = 0; i < DLL_COUNT; ++i) {
        char szPath[PATH_MAX];
        if (*pszDir) {
            snprintf(szPath, sizeof szPath, "%s/%s", pszDir, g_aszDlls[i]);
        } else {
            snprintf(szPath, sizeof szPath, "%s", g_aszDlls[i]);
        }
        ahMod[i] = dlopen(szPath, RTLD_NOW | RTLD_LOCAL);
        if (!ahMod[i]) {
            for (int j = 0; j < i; ++j) dlclose(ahMod[j]);
            return false;
        }
    }
    return true;
}

static const D2FFmpeg* Load() {
    static D2FFmpeg s_table;
    void* ahMod[DLL_COUNT];
    char szExeDir[PATH_MAX];
    const char* apszDirs[3];
    int nDirs = 0;
    const char* pszOverride = getenv("D2_FFMPEG_DIR");
    if (pszOverride) {
        apszDirs[nDirs++] = pszOverride;
    } else {
        if (ExecutableLibDir(szExeDir, sizeof szExeDir)) apszDirs[nDirs++] = szExeDir;
#if defined(__APPLE__)
        apszDirs[nDirs++] = "/opt/homebrew/lib";
        apszDirs[nDirs++] = "/usr/local/lib";
#else
        apszDirs[nDirs++] = "";
#endif
    }
    const char* pszFound = nullptr;
    for (int i = 0; i < nDirs && !pszFound; ++i) {
        if (*apszDirs[i] || !pszOverride) {
            if (LoadFrom(apszDirs[i], ahMod)) pszFound = *apszDirs[i] ? apszDirs[i] : "the system's libraries";
        }
    }
    if (!pszFound) {
#if defined(__APPLE__)
        Note("Bink: FFmpeg (%s and the rest) not found (D2_FFMPEG_DIR, else the app's Frameworks, "
             "/opt/homebrew/lib, /usr/local/lib); Bink and Smacker videos are skipped\n", g_aszDlls[DLL_avformat]);
#else
        Note("Bink: FFmpeg (%s and the rest) not found (D2_FFMPEG_DIR, else beside the executable, "
             "else the system's libraries); Bink and Smacker videos are skipped\n", g_aszDlls[DLL_avformat]);
#endif
        return nullptr;
    }
    bool bOk = true;
#define D2_FFMPEG_RESOLVE(dll, name)                                                      \
    s_table.name = reinterpret_cast<decltype(s_table.name)>(dlsym(ahMod[DLL_##dll], #name)); \
    if (!s_table.name) {                                                                \
        Note("Bink: FFmpeg entry point %s missing; the libraries do not match the build\n", #name); \
        bOk = false;                                                                    \
    }
    D2_FFMPEG_FUNCS(D2_FFMPEG_RESOLVE)
#undef D2_FFMPEG_RESOLVE
    if (!bOk) return nullptr;
    s_table.av_log_set_level(AV_LOG_ERROR);
    Note("Bink: FFmpeg loaded from %s\n", pszFound);
    return &s_table;
}
#else
// The DLL file names carry the major version of each library, which the headers
// know. Load order follows the dependency order so each finds its imports already
// present (the loader resolves them from the application directory anyway).
static const char* const g_aszDlls[] = {
    "avutil-" D2_STR(LIBAVUTIL_VERSION_MAJOR) ".dll",
    "swresample-" D2_STR(LIBSWRESAMPLE_VERSION_MAJOR) ".dll",
    "swscale-" D2_STR(LIBSWSCALE_VERSION_MAJOR) ".dll",
    "avcodec-" D2_STR(LIBAVCODEC_VERSION_MAJOR) ".dll",
    "avformat-" D2_STR(LIBAVFORMAT_VERSION_MAJOR) ".dll",
};
enum { DLL_avutil, DLL_swresample, DLL_swscale, DLL_avcodec, DLL_avformat, DLL_COUNT };

static void Note(const char* pszFmt, const char* pszArg) {
    char szLine[512];
    snprintf(szLine, sizeof szLine, pszFmt, pszArg);
    OutputDebugStringA(szLine);
    fputs(szLine, stderr);
}

static const D2FFmpeg* Load() {
    static D2FFmpeg s_table;
    HMODULE ahMod[DLL_COUNT];
    for (int i = 0; i < DLL_COUNT; ++i) {
        ahMod[i] = LoadLibraryA(g_aszDlls[i]);
        if (!ahMod[i]) {
            Note("x64deps: %s not found beside the executable; Bink and Smacker videos are skipped\n",
                 g_aszDlls[i]);
            for (int j = 0; j < i; ++j) FreeLibrary(ahMod[j]);
            return nullptr;
        }
    }
    bool bOk = true;
#define D2_FFMPEG_RESOLVE(dll, name)                                                      \
    s_table.name = reinterpret_cast<decltype(s_table.name)>(                            \
        reinterpret_cast<void*>(GetProcAddress(ahMod[DLL_##dll], #name)));              \
    if (!s_table.name) {                                                                \
        Note("x64deps: FFmpeg entry point %s missing; the DLLs do not match the build\n", #name); \
        bOk = false;                                                                    \
    }
    D2_FFMPEG_FUNCS(D2_FFMPEG_RESOLVE)
#undef D2_FFMPEG_RESOLVE
    if (!bOk) return nullptr;
    s_table.av_log_set_level(AV_LOG_ERROR);
    return &s_table;
}

#endif  // D2_FFMPEG_STATIC, !defined(_WIN32)

const D2FFmpeg* D2FFmpeg_Get() {
    static bool s_bTried = false;
    static const D2FFmpeg* s_pTable = nullptr;
    if (!s_bTried) {
        s_bTried = true;
        s_pTable = Load();
    }
    return s_pTable;
}

const char* const* D2FFmpeg_DllNames(int* pnCount) {
    if (pnCount) *pnCount = DLL_COUNT;
    return g_aszDlls;
}
