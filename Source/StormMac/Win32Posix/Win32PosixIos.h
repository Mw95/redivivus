// Win32Posix: what the UIKit unit (IosImport.mm) and the C++ units say to each other on iOS and
// iPadOS. Plain C types only, as Win32PosixMac.h: the Objective-C side reads no Win32 surface.
#pragma once

#if !defined(_WIN32) && D2_BACKEND_POSIX && D2_OS_IOS

#ifdef __cplusplus
extern "C" {
#endif

// The game's archives from the player's own install, brought into szDestDir (the app's Documents
// folder, the install directory). The system's document picker opens on the Files app's places
// (iCloud Drive, the device, a USB drive, a server): the player picks the folder of their install
// or the .mpq files themselves. Every .mpq chosen, or directly in the folder chosen, is copied in,
// over a file of the same name, while an alert shows the progress; each copy is kept out of the
// iCloud backup. Runs to the end on the calling (main) thread, before the game has a window.
// The number of archives copied; -1 when the player cancelled; -2 when the picker could not be
// shown.
int Win32Posix_IosImportGameData(const char* szDestDir);

// Keeps a file out of the device's iCloud backup (NSURLIsExcludedFromBackupKey): the archives are
// about 2 GB, and the player has them elsewhere. Nonzero on success.
int Win32Posix_IosExcludeFromBackup(const char* szPath);

#ifdef __cplusplus
}
#endif

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX && D2_OS_IOS
