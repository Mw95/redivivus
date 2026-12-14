// Win32Posix: finding the game data on the first run (Win32PosixShell.h, POSIX_LocateGameData).
// The game ships without its MPQs: they come from the player's own Diablo II install. The
// kernel looks in D2_MPQ_DIR, beside the .app, in the install directory and in the folder picked
// on an earlier run (Win32PosixKernelPriv.h, MpqDir); when none holds d2data.mpq, the player is
// asked for the folder once, and the choice is kept in Win32Posix.ini for the next launch. The
// folder found is the game's InstallPath (InstallPath_Record), as the install folder is on Windows.
// On iOS the MPQs are copied into the app's Documents folder (the install directory) through a
// document picker (IosImport.mm); on Android into the app's folder on the shared storage through
// the system's file picker (Android.cpp). There every archive the game reads is checked for.
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#if D2_OS_IOS
#include <dirent.h>
#include <strings.h>
#endif

#include <string>
#include <vector>

#include "Source/StormMac/Win32Posix/Win32PosixKernelPriv.h"
#if D2_OS_IOS
#include "Source/StormMac/Win32Posix/Win32PosixIos.h"
#endif
#if D2_OS_ANDROID
#include "Source/StormMac/Win32Posix/Win32PosixAndroid.h"
#endif

using namespace Win32Posix;

namespace {

constexpr const char* kTitle = "Diablo II";

#if !D2_OS_MOBILE
struct FolderChoice {
    bool bDone = false;
    bool bFailed = false;
    std::string sFolder;  // empty when the player cancelled
};

void SDLCALL OnFolderChosen(void* pUser, const char* const* pszFiles, int nFilter) {
    (void)nFilter;
    FolderChoice* pChoice = (FolderChoice*)pUser;
    if (pszFiles == nullptr) {
        pChoice->bFailed = true;
    } else if (pszFiles[0] != nullptr) {
        pChoice->sFolder = pszFiles[0];
    }
    pChoice->bDone = true;
}

// The native folder picker, run to its answer on this (the main) thread.
FolderChoice AskForFolder() {
    FolderChoice tChoice;
    SDL_PropertiesID hProps = SDL_CreateProperties();
    SDL_SetStringProperty(hProps, SDL_PROP_FILE_DIALOG_TITLE_STRING,
                          "Choose your Diablo II folder (the one with d2data.mpq)");
    SDL_SetStringProperty(hProps, SDL_PROP_FILE_DIALOG_ACCEPT_STRING, "Use This Folder");
    std::string sStart = HomeDir();
    SDL_SetStringProperty(hProps, SDL_PROP_FILE_DIALOG_LOCATION_STRING, sStart.c_str());
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFOLDER, OnFolderChosen, &tChoice, hProps);
    while (!tChoice.bDone) {
        SDL_Event tEvent;
        if (SDL_WaitEventTimeout(&tEvent, 100) && tEvent.type == SDL_EVENT_QUIT) {
            break;
        }
    }
    SDL_DestroyProperties(hProps);
    return tChoice;
}
#endif  // !D2_OS_MOBILE

#if D2_OS_IOS
// Every .mpq in sDir is kept out of the iCloud and device backups: they are large and the player
// can import them again.
void ExcludeArchivesFromBackup(const std::string& sDir) {
    DIR* pDir = opendir(sDir.c_str());
    if (pDir == nullptr) {
        return;
    }
    while (dirent* pEntry = readdir(pDir)) {
        size_t nLen = strlen(pEntry->d_name);
        if (nLen > 4 && strcasecmp(pEntry->d_name + nLen - 4, ".mpq") == 0) {
            std::string sPath = sDir + "/" + pEntry->d_name;
            if (!Win32Posix_IosExcludeFromBackup(sPath.c_str())) {
                fprintf(stderr, "Win32Posix: could not exclude %s from backups\n", sPath.c_str());
            }
        }
    }
    closedir(pDir);
}
#endif

#if D2_OS_IOS
constexpr const char* kCopyHint = "You can also copy them into this app's folder with the Files app or the Finder.";
constexpr const char* kPickerFailed = "The file picker could not be shown. Copy the .mpq files into "
                                      "this app's folder with the Files app or the Finder.";
#elif D2_OS_ANDROID
constexpr const char* kCopyHint = "You can also copy them over USB into Android/data/org.redivivus.diablo2/files.";
constexpr const char* kPickerFailed = "The file picker could not be shown. Copy the .mpq files over USB "
                                      "into Android/data/org.redivivus.diablo2/files.";
#endif

}  // namespace

int POSIX_LocateGameData(void) {
#if D2_OS_MOBILE
    // The MPQs live in the app's own folder (the install directory: Documents on iOS, the app's
    // folder on the shared storage on Android). When some are missing, the player picks them in
    // the system's picker and they are copied in (IosImport.mm, Android.cpp). Copying them in
    // through the Files app or the Finder, or over USB on Android, works as well.
    for (;;) {
        std::string sDir = MpqDir();
        std::vector<std::string> vMissing = MissingGameArchives(sDir);
        if (vMissing.empty()) {
#if D2_OS_IOS
            ExcludeArchivesFromBackup(sDir);
#endif
            if (!InstallPath_Record()) {
                fprintf(stderr, "Win32Posix: could not keep InstallPath in the registry\n");
            }
            return 1;
        }
        std::string sList;
        for (const std::string& sName : vMissing) {
            fprintf(stderr, "Win32Posix: %s is missing from %s\n", sName.c_str(), sDir.c_str());
            sList += sList.empty() ? sName : ", " + sName;
        }
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
            fprintf(stderr, "Win32Posix: no message box (%s)\n", SDL_GetError());
            return 0;
        }
        std::string sText =
            "Diablo II needs the game files from your own Diablo II install. Missing: " + sList +
#if D2_OS_IOS
            ".\n\nChoose the .mpq files, or the folder that holds them, to copy them into the app. " +
#else
            ".\n\nChoose the .mpq files to copy them into the app. " +
#endif
            std::string(kCopyHint);
        const SDL_MessageBoxButtonData aButtons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Choose Files"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"},
        };
        SDL_MessageBoxData tBox = {};
        tBox.flags = SDL_MESSAGEBOX_INFORMATION;
        tBox.title = kTitle;
        tBox.message = sText.c_str();
        tBox.numbuttons = 2;
        tBox.buttons = aButtons;
        int nButton = 0;
        if (!SDL_ShowMessageBox(&tBox, &nButton) || nButton != 1) {
            return 0;
        }
#if D2_OS_IOS
        int nCopied = Win32Posix_IosImportGameData(InstallDir().c_str());
#else
        int nCopied = Win32Posix_AndroidImportGameData(InstallDir().c_str());
#endif
        if (nCopied == -2) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kTitle, kPickerFailed, nullptr);
            return 0;
        }
        fprintf(stderr, "Win32Posix: imported %d archive(s)\n", nCopied < 0 ? 0 : nCopied);
    }
#else
    if (HasGameData(MpqDir())) {
        for (const std::string& sName : MissingGameArchives(MpqDir())) {
            fprintf(stderr, "Win32Posix: %s is missing from %s\n", sName.c_str(), MpqDir().c_str());
        }
        if (!InstallPath_Record()) {
            fprintf(stderr, "Win32Posix: could not keep InstallPath in the registry\n");
        }
        return 1;
    }
    fprintf(stderr, "Win32Posix: no d2data.mpq in %s; asking for the game folder\n", MpqDir().c_str());
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        fprintf(stderr, "Win32Posix: no folder picker (%s)\n", SDL_GetError());
        return 0;
    }
    const char* szNotFound = nullptr;
    for (;;) {
        if (szNotFound) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, kTitle, szNotFound, nullptr);
        }
        FolderChoice tChoice = AskForFolder();
        if (tChoice.bFailed) {
            fprintf(stderr, "Win32Posix: the folder picker failed (%s)\n", SDL_GetError());
        }
        if (tChoice.sFolder.empty()) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, kTitle,
                                     "Diablo II needs the game files from your own Diablo II install "
                                     "(the folder with d2data.mpq, d2exp.mpq and the other .mpq files).\n\n"
#if defined(__APPLE__)
                                     "Place that folder next to Diablo II.app, put the .mpq files in "
                                     "~/Library/Application Support/Diablo II, or choose the folder the "
                                     "next time the game starts.",
#else
                                     "Place that folder next to the diablo2 program, put the .mpq files in "
                                     "~/.local/share/Diablo II, or choose the folder the "
                                     "next time the game starts.",
#endif
                                     nullptr);
            return 0;
        }
        if (!HasGameData(tChoice.sFolder)) {
            szNotFound = "That folder has no d2data.mpq. Choose the folder your Diablo II is installed in.";
            continue;
        }
        if (!MpqDir_Store(tChoice.sFolder)) {
            fprintf(stderr, "Win32Posix: could not keep the game folder in Win32Posix.ini\n");
        }
        fprintf(stderr, "Win32Posix: game data in %s\n", MpqDir().c_str());
        if (!InstallPath_Record()) {
            fprintf(stderr, "Win32Posix: could not keep InstallPath in the registry\n");
        }
        return 1;
    }
#endif  // D2_OS_MOBILE
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
