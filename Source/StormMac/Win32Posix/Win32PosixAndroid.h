// Win32Posix: the Android pieces (Android.cpp) the C++ units call. Plain C types only, as
// Win32PosixIos.h: the Java side (android/app/src/main/java/.../DiabloActivity.java) reads no Win32
// surface.
#pragma once

#if !defined(_WIN32) && D2_BACKEND_POSIX && D2_OS_ANDROID

#ifdef __cplusplus
extern "C" {
#endif

// The first thing main does on Android. The process has no HOME, no /tmp and no terminal there, so:
//   - stdout and stderr go to the system log (logcat, tag "Diablo II");
//   - HOME is the app's internal files folder and TMPDIR its cache folder;
//   - D2_INSTALL_DIR, the install directory (Win32PosixKernelPriv.h, InstallDir), is the app's
//     folder on the shared storage (Android/data/<package>/files): the player can reach it over USB
//     and the MPQs, the saves and Registry.ini live there. The internal folder when there is none.
//   - the back button (or gesture) reaches the game as a key (UserKeys.cpp: Esc) instead of
//     ending the activity.
// A variable already set is kept.
void Win32Posix_AndroidStart(void);

// The game's archives from the player's own install, brought into szDestDir (the install
// directory). The system's file picker (the Storage Access Framework: the device, an SD card, a
// USB drive, a cloud drive) opens for the player to choose the .mpq files; each one chosen is
// copied in, over a file of the same name, while a dialog shows the progress. Runs to the end on
// the calling thread (SDL's), before the game has a window. The number of archives copied; -1 when
// the player cancelled; -2 when the picker could not be shown.
int Win32Posix_AndroidImportGameData(const char* szDestDir);

#ifdef __cplusplus
}
#endif

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX && D2_OS_ANDROID
