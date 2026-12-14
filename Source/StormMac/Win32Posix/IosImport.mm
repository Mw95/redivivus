// Win32Posix: bringing the player's game archives onto an iPhone or iPad (Win32PosixIos.h).
//
// The game needs the .mpq files of the player's own Diablo II install; an iOS app can read only
// its own container. The Files app and the Finder can put them into the app's Documents folder
// (Info.plist: UIFileSharingEnabled), and GameData.cpp offers this picker for the rest: the
// system's document picker, opened for a folder or for .mpq files, wherever the Files app reaches.
// What is picked is outside the app's sandbox, open to it through a security-scoped URL for as
// long as it is being read; the archives are copied in, each through a file coordinator (a file
// in iCloud Drive may have to be downloaded first), on a background queue while the main thread
// turns the run loop and an alert counts the files.
//
// It runs before the game has a window (POSIX_LocateGameData, from main), so it shows its own:
// a window with an empty view controller to present the picker and the alert from, hidden again
// at the end. The main thread waits by turning the main run loop, as SDL's event pump does.
//
// Objective-C with ARC, UIKit and UniformTypeIdentifiers only: no Win32 surface here.
#if !defined(_WIN32) && D2_BACKEND_POSIX && D2_OS_IOS

#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <stdio.h>

#include "Source/StormMac/Win32Posix/Win32PosixIos.h"

@interface D2ImportPickerDelegate : NSObject <UIDocumentPickerDelegate>
@property(atomic) BOOL bDone;
@property(nonatomic, strong) NSArray<NSURL*>* aPicked;  // nil when cancelled
@end

@implementation D2ImportPickerDelegate
- (void)documentPicker:(UIDocumentPickerViewController*)pPicker didPickDocumentsAtURLs:(NSArray<NSURL*>*)aUrls {
    (void)pPicker;
    self.aPicked = aUrls;
    self.bDone = YES;
}
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)pPicker {
    (void)pPicker;
    self.aPicked = nil;
    self.bDone = YES;
}
@end

namespace {

// Turns the main run loop until bDone() is true: touches, the picker and the blocks queued to
// the main queue (the progress) are served meanwhile.
void RunUntil(BOOL (^bDone)(void)) {
    while (!bDone()) {
        @autoreleasepool {
            [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode
                                  beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
        }
    }
}

// A window over everything, with an empty view controller to present from.
UIWindow* MakePresentingWindow() {
    UIWindowScene* pScene = nil;
    for (UIScene* p in UIApplication.sharedApplication.connectedScenes) {
        if ([p isKindOfClass:[UIWindowScene class]]) {
            pScene = (UIWindowScene*)p;
            break;
        }
    }
    UIWindow* pWindow = pScene ? [[UIWindow alloc] initWithWindowScene:pScene]
                               : [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    pWindow.rootViewController = [[UIViewController alloc] init];
    pWindow.rootViewController.view.backgroundColor = UIColor.blackColor;
    pWindow.windowLevel = UIWindowLevelAlert;
    [pWindow makeKeyAndVisible];
    return pWindow;
}

bool IsArchive(NSURL* pUrl) {
    return [pUrl.pathExtension caseInsensitiveCompare:@"mpq"] == NSOrderedSame;
}

// The archives a pick names: the .mpq files picked, and those directly in a folder picked.
NSArray<NSURL*>* ArchivesIn(NSArray<NSURL*>* aPicked) {
    NSMutableArray<NSURL*>* aArchives = [NSMutableArray array];
    for (NSURL* pUrl in aPicked) {
        NSNumber* pIsDir = nil;
        [pUrl getResourceValue:&pIsDir forKey:NSURLIsDirectoryKey error:nil];
        if (pIsDir.boolValue) {
            NSArray<NSURL*>* aEntries =
                [NSFileManager.defaultManager contentsOfDirectoryAtURL:pUrl
                                            includingPropertiesForKeys:nil
                                                               options:NSDirectoryEnumerationSkipsHiddenFiles
                                                                 error:nil];
            for (NSURL* pEntry in aEntries) {
                if (IsArchive(pEntry)) {
                    [aArchives addObject:pEntry];
                }
            }
        } else if (IsArchive(pUrl)) {
            [aArchives addObject:pUrl];
        }
    }
    return aArchives;
}

// Copies one archive into pDest (over a file of its name), through a file coordinator.
bool CopyArchive(NSURL* pSource, NSURL* pDestDir) {
    NSURL* pDest = [pDestDir URLByAppendingPathComponent:pSource.lastPathComponent];
    __block bool bOk = false;
    NSError* pError = nil;
    NSFileCoordinator* pCoordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
    [pCoordinator coordinateReadingItemAtURL:pSource
                                     options:NSFileCoordinatorReadingWithoutChanges
                                       error:&pError
                                  byAccessor:^(NSURL* pReadable) {
                                      NSError* pCopyError = nil;
                                      [NSFileManager.defaultManager removeItemAtURL:pDest error:nil];
                                      bOk = [NSFileManager.defaultManager copyItemAtURL:pReadable
                                                                                  toURL:pDest
                                                                                  error:&pCopyError];
                                      if (!bOk) {
                                          fprintf(stderr, "Win32Posix: could not copy %s: %s\n",
                                                  pSource.lastPathComponent.UTF8String,
                                                  pCopyError.localizedDescription.UTF8String);
                                      }
                                  }];
    if (pError) {
        fprintf(stderr, "Win32Posix: could not read %s: %s\n", pSource.lastPathComponent.UTF8String,
                pError.localizedDescription.UTF8String);
    }
    if (bOk) {
        [pDest setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];
    }
    return bOk;
}

}  // namespace

int Win32Posix_IosImportGameData(const char* szDestDir) {
    @autoreleasepool {
        NSURL* pDestDir = [NSURL fileURLWithPath:@(szDestDir) isDirectory:YES];
        UTType* pArchiveType = [UTType typeWithFilenameExtension:@"mpq"] ?: UTTypeData;
        UIDocumentPickerViewController* pPicker =
            [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeFolder, pArchiveType ]
                                                                        asCopy:NO];
        if (!pPicker) {
            return -2;
        }
        pPicker.allowsMultipleSelection = YES;
        pPicker.shouldShowFileExtensions = YES;
        D2ImportPickerDelegate* pDelegate = [[D2ImportPickerDelegate alloc] init];
        pPicker.delegate = pDelegate;

        UIWindow* pWindow = MakePresentingWindow();
        UIViewController* pRoot = pWindow.rootViewController;
        [pRoot presentViewController:pPicker animated:YES completion:nil];
        RunUntil(^BOOL { return pDelegate.bDone; });
        NSArray<NSURL*>* aPicked = pDelegate.aPicked;
        if (!aPicked) {
            pWindow.hidden = YES;
            return -1;
        }

        // The picked places stay open to the app until every copy is done.
        NSMutableArray<NSURL*>* aOpened = [NSMutableArray array];
        for (NSURL* pUrl in aPicked) {
            if ([pUrl startAccessingSecurityScopedResource]) {
                [aOpened addObject:pUrl];
            }
        }
        NSArray<NSURL*>* aArchives = ArchivesIn(aPicked);
        const NSUInteger nTotal = aArchives.count;

        UIAlertController* pAlert =
            [UIAlertController alertControllerWithTitle:@"Copying the game files"
                                                message:[NSString stringWithFormat:@"0 of %lu", (unsigned long)nTotal]
                                         preferredStyle:UIAlertControllerStyleAlert];
        RunUntil(^BOOL { return pRoot.presentedViewController == nil; });  // the picker has gone
        [pRoot presentViewController:pAlert animated:YES completion:nil];

        __block int nCopied = 0;
        __block BOOL bCopyDone = NO;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            NSUInteger nDone = 0;
            for (NSURL* pArchive in aArchives) {
                NSString* pName = pArchive.lastPathComponent;
                dispatch_async(dispatch_get_main_queue(), ^{
                    pAlert.message = [NSString stringWithFormat:@"%@\n%lu of %lu", pName, (unsigned long)nDone + 1,
                                                                (unsigned long)nTotal];
                });
                if (CopyArchive(pArchive, pDestDir)) {
                    dispatch_async(dispatch_get_main_queue(), ^{ ++nCopied; });
                }
                ++nDone;
            }
            dispatch_async(dispatch_get_main_queue(), ^{ bCopyDone = YES; });
        });
        RunUntil(^BOOL { return bCopyDone; });

        for (NSURL* pUrl in aOpened) {
            [pUrl stopAccessingSecurityScopedResource];
        }
        __block BOOL bDismissed = NO;
        [pRoot dismissViewControllerAnimated:YES completion:^{ bDismissed = YES; }];
        RunUntil(^BOOL { return bDismissed; });
        pWindow.hidden = YES;
        fprintf(stderr, "Win32Posix: copied %d of %lu archives into %s\n", nCopied, (unsigned long)nTotal, szDestDir);
        return nCopied;
    }
}

int Win32Posix_IosExcludeFromBackup(const char* szPath) {
    @autoreleasepool {
        NSURL* pUrl = [NSURL fileURLWithPath:@(szPath)];
        return [pUrl setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil] ? 1 : 0;
    }
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX && D2_OS_IOS
