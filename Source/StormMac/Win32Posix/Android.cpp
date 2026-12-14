// Win32Posix on Android (Win32PosixAndroid.h): the process's folders and log, and the MPQ import
// through the Java activity (android/app/src/main/java/org/redivivus/diablo2/DiabloActivity.java).
#if !defined(_WIN32) && D2_BACKEND_POSIX && D2_OS_ANDROID

#include <SDL3/SDL.h>
#include <android/log.h>
#include <jni.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "Source/StormMac/Win32Posix/Win32PosixAndroid.h"

namespace {

constexpr const char* kLogTag = "Diablo II";

// Copies what the process writes to stdout and stderr into the system log, a line at a time.
void* LogPump(void* pUser) {
    int nFd = (int)(intptr_t)pUser;
    char aBuffer[2048];
    size_t nUsed = 0;
    for (;;) {
        ssize_t nRead = read(nFd, aBuffer + nUsed, sizeof(aBuffer) - 1 - nUsed);
        if (nRead <= 0) {
            break;
        }
        nUsed += (size_t)nRead;
        char* pStart = aBuffer;
        char* pEnd = aBuffer + nUsed;
        while (char* pLine = (char*)memchr(pStart, '\n', (size_t)(pEnd - pStart))) {
            *pLine = '\0';
            __android_log_write(ANDROID_LOG_INFO, kLogTag, pStart);
            pStart = pLine + 1;
        }
        nUsed = (size_t)(pEnd - pStart);
        memmove(aBuffer, pStart, nUsed);
        if (nUsed == sizeof(aBuffer) - 1) {  // a line longer than the buffer: as it is
            aBuffer[nUsed] = '\0';
            __android_log_write(ANDROID_LOG_INFO, kLogTag, aBuffer);
            nUsed = 0;
        }
    }
    return nullptr;
}

void RedirectOutputToLog() {
    int aFds[2];
    if (pipe(aFds) != 0) {
        return;
    }
    setvbuf(stdout, nullptr, _IOLBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    dup2(aFds[1], STDOUT_FILENO);
    dup2(aFds[1], STDERR_FILENO);
    close(aFds[1]);
    pthread_t hThread;
    if (pthread_create(&hThread, nullptr, LogPump, (void*)(intptr_t)aFds[0]) == 0) {
        pthread_detach(hThread);
    }
}

}  // namespace

extern "C" void Win32Posix_AndroidStart(void) {
    RedirectOutputToLog();
    const char* szInternal = SDL_GetAndroidInternalStoragePath();
    const char* szCache = SDL_GetAndroidCachePath();
    const char* szExternal = nullptr;
    if (SDL_GetAndroidExternalStorageState() & SDL_ANDROID_EXTERNAL_STORAGE_WRITE) {
        szExternal = SDL_GetAndroidExternalStoragePath();
    }
    if (szInternal) {
        setenv("HOME", szInternal, 0);
    }
    if (szCache) {
        setenv("TMPDIR", szCache, 0);
    }
    const char* szInstall = szExternal ? szExternal : szInternal;
    if (szInstall) {
        setenv("D2_INSTALL_DIR", szInstall, 0);
        fprintf(stderr, "Win32Posix: the install folder is %s\n", szInstall);
    }
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
}

extern "C" int Win32Posix_AndroidImportGameData(const char* szDestDir) {
    JNIEnv* pEnv = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject hActivity = (jobject)SDL_GetAndroidActivity();
    if (!pEnv || !hActivity) {
        return -2;
    }
    int nResult = -2;
    jclass hClass = pEnv->GetObjectClass(hActivity);
    jmethodID hMethod = hClass ? pEnv->GetMethodID(hClass, "importGameData", "(Ljava/lang/String;)I") : nullptr;
    if (hMethod) {
        jstring hDest = pEnv->NewStringUTF(szDestDir);
        nResult = pEnv->CallIntMethod(hActivity, hMethod, hDest);
        pEnv->DeleteLocalRef(hDest);
    }
    if (pEnv->ExceptionCheck()) {
        pEnv->ExceptionDescribe();
        pEnv->ExceptionClear();
        nResult = -2;
    }
    if (hClass) {
        pEnv->DeleteLocalRef(hClass);
    }
    pEnv->DeleteLocalRef(hActivity);
    return nResult;
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX && D2_OS_ANDROID
