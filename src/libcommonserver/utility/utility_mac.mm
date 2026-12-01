/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2023-2026 Infomaniak Network SA
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "utility.h"

#import "utility/types.h"
#import "config.h"

#include "utility.h"

#include "libcommon/utility/utility.h"

#include "log/log.h"
#include <log4cplus/loggingmacros.h>

#include <signal.h>
#include <errno.h>
#include <string.h>

#import <Foundation/Foundation.h>
#import <AppKit/AppKit.h>
#import <AppKit/NSApplication.h>
#import <AppKit/NSRunningApplication.h>
#import <ServiceManagement/ServiceManagement.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <IOKit/pwr_mgt/IOPMLib.h>

#import "io/iohelper_mac.h"

namespace KDC {

NSString *processMatchingName(NSString *const _Nonnull processMatchName);
bool existProcessMatchingNameAndRunning(NSString *const _Nonnull processMatchName);

bool Utility::preventSleeping(bool enable) {
    static IOPMAssertionID assertionID;

    if (!enable && !assertionID) {
        return false;
    }

    IOReturn ret;
    if (enable) {
        // ret = IOPMAssertionDeclareUserActivity(CFSTR(APPLICATION_NAME), kIOPMUserActiveLocal, &assertionID);
        ret = IOPMAssertionCreateWithName(kIOPMAssertPreventUserIdleSystemSleep, kIOPMAssertionLevelOn, CFSTR(APPLICATION_NAME),
                                          &assertionID);
    } else {
        ret = IOPMAssertionRelease(assertionID);
    }
    return (ret == kIOReturnSuccess);
}

bool Utility::isLikelyExecutableFileBySystem(const SyncPath &path, bool &isLikelyExecutable, IoError &ioError) noexcept {
    ioError = IoError::Success;
    isLikelyExecutable = false;

    NSString *filePathStr = [NSString stringWithUTF8String:path.native().c_str()];
    if (filePathStr == nullptr) {
        LOGW_WARN(logger(),
                  L"Error in stringWithUTF8String. Failed to cast std filepath to NSString." << Utility::formatSyncPath(path));

        return false;
    }

    NSURL *const url = [NSURL fileURLWithPath:filePathStr];
    if (!url) {
        ioError = IoError::InvalidFileName;

        return false;
    }

    NSError *error = nil;
    NSNumber *isRegularFile = nil;
    if (![url getResourceValue:&isRegularFile forKey:NSURLIsRegularFileKey error:&error] || !isRegularFile) {
        ioError = nsError2ioError(error);

        return false;
    }

    if (isRegularFile.boolValue) {
        // The executable permission: the system runs any file with it, whatever its name and type.
        NSNumber *isExecutable = nil;
        if (![url getResourceValue:&isExecutable forKey:NSURLIsExecutableKey error:&error] || !isExecutable) {
            ioError = nsError2ioError(error);

            return false;
        }

        if (isExecutable.boolValue) {
            isLikelyExecutable = true;

            return true;
        }
    }

    // The content type: the system runs applications and scripts, whatever the executable permission says (scripts
    // and packages rarely carry it). A directory runs only as a bundle (e.g. an application): the executable
    // permission of a directory merely allows traversing it. Installers (e.g. .pkg) conform to nothing distinctive
    // and are handled through the shared extension list.
    UTType *type = nil;
    if (![url getResourceValue:&type forKey:NSURLContentTypeKey error:&error]) {
        ioError = nsError2ioError(error);

        return false;
    }

    isLikelyExecutable = type && ([type conformsToType:UTTypeExecutable] || [type conformsToType:UTTypeScript]);

    return true;
}

void runKillCommand(pid_t pid) {
    // Filtering of dangerous cases:
    // pid 1 is launchd
    // pid -1 would broadcast a kill to all processes belonging to the user
    assert(pid > 1);
    if (pid <= 1) return;

    kill(pid, SIGKILL);
}

void Utility::restartFinderExtension() {
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier;
    NSString *processName = [NSString stringWithFormat:@"%@.Extension", bundleID];
    NSArray<NSRunningApplication *> *apps = [NSRunningApplication runningApplicationsWithBundleIdentifier:processName];
    LOG_DEBUG(logger(), "Killing Finder Extension");
    for (NSRunningApplication *app: apps) {
        if (app.terminated) continue;
        LOG_DEBUG(logger(), "Killing process: " << app.processIdentifier);
        runKillCommand(app.processIdentifier);
    }

    // Before macOS 15.0, and when other Finder extension (e.g. Goggle Drive) were installed,
    // it was needed to got to "System Settings -> Privacy & Security -> Extensions -> Added Extensions"
    // to uncheck and check back the settings for kDrive Finder extensions in order to have the status icons visible
    // in Finder.
    // The commands below aims to simulate this manipulation.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t) (0.5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
      LOG_DEBUG(logger(), "Running ignore Finder Extension command for " << [processName UTF8String]);
      Utility::runCommand("/usr/bin/pluginkit", {"-e", "ignore", "-i", [processName UTF8String]});
    });

    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t) (1.0 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
      LOG_DEBUG(logger(), "Running use Finder Extension command for " << [processName UTF8String]);
      Utility::runCommand("/usr/bin/pluginkit", {"-e", "use", "-i", [processName UTF8String]});
    });
}

NSString *userName() {
    return NSProcessInfo.processInfo.environment[@"USER"];
}

NSMutableArray *getPIDsForProcessName(NSString *processName, bool rootProcess) {
    NSTask *task = [[NSTask alloc] init];
    [task setLaunchPath:@"/bin/ps"];
    if (rootProcess) {
        [task setArguments:@[ @"-axo", @"pid,comm" ]];
    } else {
        [task setArguments:@[ @"-axo", @"pid,comm", @"-u", userName() ]];
    }

    NSPipe *pipe = [NSPipe pipe];
    [task setStandardOutput:pipe];
    [task launch];

    NSData *data = [[pipe fileHandleForReading] readDataToEndOfFile];
    NSString *output = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];

    NSMutableArray *pids = [NSMutableArray array];
    NSArray *lines = [output componentsSeparatedByCharactersInSet:[NSCharacterSet newlineCharacterSet]];

    for (NSString *line in lines) {
        if ([line rangeOfString:processName].location != NSNotFound && [line rangeOfString:@"grep"].location == NSNotFound) {
            NSArray *fields = [line componentsSeparatedByCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
            for (NSString *field in fields) {
                if (!field || [field length] == 0 || [field isEqualToString:processName]) continue;
                pid_t pid = [field intValue];
                if (pid > 0) {
                    [pids addObject:@(pid)];
                }
            }
        }
    }

    return pids;
}

void Utility::restartLoginItemAgent() {
    LOG_DEBUG(logger(), "Killing Login Item Agent");
    NSString *processName = processMatchingName(@"LoginItemAgentMachName");
    NSMutableArray *pids = getPIDsForProcessName(processName, false);
    assert(pids.count <= 1);
    if (pids.count == 1) {
        NSNumber *pidNumber = [pids objectAtIndex:0];
        pid_t pid = [pidNumber longValue];
        LOG_DEBUG(logger(), "Killing process: " << pid);
        runKillCommand(pid);
    }
}

NSString *processMatchingName(NSString *const _Nonnull processMatchName) {
    NSString *processName = nil;
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier;
    if (bundleID) {
        processName = [NSBundle.mainBundle objectForInfoDictionaryKey:processMatchName];
    } else {
        // We are running in a test environment, we can use the default process name
        if ([processMatchName isEqualToString:@"LiteSyncExtMachName"]) {
            processName = [NSString stringWithFormat:@"%@.LiteSyncExt", [NSString stringWithUTF8String:APPLICATION_REV_DOMAIN]];
        } else if ([processMatchName isEqualToString:@"LoginItemAgentMachName"]) {
            processName =
                    [NSString stringWithFormat:@"%@%@.LoginItemAgent", [NSString stringWithUTF8String:TEAM_IDENTIFIER_PREFIX],
                                               [NSString stringWithUTF8String:APPLICATION_REV_DOMAIN]];
        }
    }
    return processName;
}

bool existProcessMatchingNameAndRunning(NSString *const _Nonnull processMatchName, bool rootProcess) {
    NSString *processName = processMatchingName(processMatchName);
    if (!processName) {
        return false;
    }

    NSMutableArray *pids = getPIDsForProcessName(processName, rootProcess);
    assert(pids.count <= 1);
    return pids.count == 1;
}

bool Utility::isLiteSyncExtRunning() {
    return existProcessMatchingNameAndRunning(@"LiteSyncExtMachName", true);
}

bool Utility::isLoginItemAgentRunning() {
    return existProcessMatchingNameAndRunning(@"LoginItemAgentMachName", false);
}

bool Utility::registerLoginItemAgent(bool enable) {
    if (@available(macOS 13.0, *)) {
        NSString *processName = processMatchingName(@"LoginItemAgentMachName");
        if (!processName) {
            LOG_WARN(logger(), "No process matching name: " << [processName UTF8String]);
            return false;
        }

        SMAppService *service = [SMAppService loginItemServiceWithIdentifier:processName];
        LOG_DEBUG(logger(), "SMAppService status: " << service.status);

        if (service.status == SMAppServiceStatusNotFound) {
            // We are running in a test environment, it is not possible to manage the service outside the application
            LOG_WARN(logger(), "No SMAppService with ID=" << [processName UTF8String]);
            return false;
        }

        if (enable && service.status == SMAppServiceStatusNotRegistered) {
            NSError *error = nil;
            if (![service registerAndReturnError:&error]) {
                LOG_WARN(logger(), "Error in registerAndReturnError: " << std::to_string(error.code));
                return false;
            }

            LOG_DEBUG(logger(), "LoginItemAgent registered successfully");
        } else if (!enable &&
                   (service.status == SMAppServiceStatusEnabled || service.status == SMAppServiceStatusRequiresApproval)) {
            NSError *error = nil;
            if (![service unregisterAndReturnError:&error]) {
                LOG_WARN(logger(), "Error in unregisterAndReturnError: " << std::to_string(error.code));
                return false;
            }

            LOG_DEBUG(logger(), "LoginItemAgent unregistered successfully");
        }
    }

    return true;
}

bool Utility::hasLaunchOnStartup(const std::string &) {
    // this is quite some duplicate code with setLaunchOnStartup, at some point we should fix this FIXME.
    bool returnValue = false;
    SyncPath filePath = CommonUtility::applicationFilePath().parent_path().parent_path().parent_path();
    CFStringRef folderCFStr = CFStringCreateWithCString(0, filePath.c_str(), kCFStringEncodingUTF8);
    CFURLRef urlRef = CFURLCreateWithFileSystemPath(0, folderCFStr, kCFURLPOSIXPathStyle, true);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    // NB: Apple has deprecated `LSSharedFileList*` without providing an equivalent API.

    LSSharedFileListRef loginItems = LSSharedFileListCreate(0, kLSSharedFileListSessionLoginItems, 0);
    if (!loginItems) {
        CFRelease(urlRef);
        CFRelease(folderCFStr);
        return returnValue;
    }

    // We need to iterate over the items and check which one is "ours".
    UInt32 seedValue;
    CFArrayRef itemsArray = LSSharedFileListCopySnapshot(loginItems, &seedValue);
    CFStringRef appUrlRefString = CFURLGetString(urlRef); // no need for release
    LOG_DEBUG(logger(), "App filePath=" << CFStringGetCStringPtr(appUrlRefString, kCFStringEncodingUTF8));
    for (int i = 0; i < CFArrayGetCount(itemsArray); i++) {
        LSSharedFileListItemRef item = (LSSharedFileListItemRef) CFArrayGetValueAtIndex(itemsArray, i);
        CFURLRef itemUrlRef = NULL;

        if (LSSharedFileListItemResolve(item, 0, &itemUrlRef, NULL) == noErr && itemUrlRef) {
            CFStringRef itemUrlString = CFURLGetString(itemUrlRef);
            LOG_DEBUG(logger(), "Login item filePath=" << CFStringGetCStringPtr(itemUrlString, kCFStringEncodingUTF8));
            if (CFStringCompare(itemUrlString, appUrlRefString, 0) == kCFCompareEqualTo) {
                returnValue = true;
            }
            CFRelease(itemUrlRef);
        }
    }

#pragma clang diagnostic pop

    CFRelease(itemsArray);
    CFRelease(loginItems);
    CFRelease(urlRef);
    CFRelease(folderCFStr);
    return returnValue;
}

bool Utility::setLaunchOnStartup(const std::string &appName, const std::string &guiName, bool enable) {
    SyncPath filePath = CommonUtility::applicationFilePath().parent_path().parent_path().parent_path();
    CFStringRef folderCFStr = CFStringCreateWithCString(0, filePath.c_str(), kCFStringEncodingUTF8);
    CFURLRef urlRef = CFURLCreateWithFileSystemPath(0, folderCFStr, kCFURLPOSIXPathStyle, true);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    // NB: Apple has deprecated `LSSharedFileList*` without providing an equivalent API.

    LSSharedFileListRef loginItems = LSSharedFileListCreate(0, kLSSharedFileListSessionLoginItems, 0);
    if (!loginItems) {
        CFRelease(folderCFStr);
        CFRelease(urlRef);
        return false;
    }

    if (enable) {
        // Insert an item to the list.
        CFStringRef appUrlRefString = CFURLGetString(urlRef);
        LSSharedFileListItemRef item = LSSharedFileListInsertItemURL(loginItems, kLSSharedFileListItemLast, 0, 0, urlRef, 0, 0);
        if (item) {
            LOG_DEBUG(logger(), "filePath=" << CFStringGetCStringPtr(appUrlRefString, kCFStringEncodingUTF8)
                                            << " inserted to open at login list");
            CFRelease(item);
        } else {
            LOG_DEBUG(logger(), "Failed to insert item " << CFStringGetCStringPtr(appUrlRefString, kCFStringEncodingUTF8)
                                                         << " to open at login list!");
        }
        CFRelease(loginItems);
    } else {
        // We need to iterate over the items and check which one is "ours".
        UInt32 seedValue;
        CFArrayRef itemsArray = LSSharedFileListCopySnapshot(loginItems, &seedValue);
        CFStringRef appUrlRefString = CFURLGetString(urlRef);
        LOG_DEBUG(logger(), "App to remove filePath=" << CFStringGetCStringPtr(appUrlRefString, kCFStringEncodingUTF8));
        for (int i = 0; i < CFArrayGetCount(itemsArray); i++) {
            LSSharedFileListItemRef item = (LSSharedFileListItemRef) CFArrayGetValueAtIndex(itemsArray, i);
            CFURLRef itemUrlRef = NULL;

            if (LSSharedFileListItemResolve(item, 0, &itemUrlRef, NULL) == noErr && itemUrlRef) {
                CFStringRef itemUrlString = CFURLGetString(itemUrlRef);
                LOG_DEBUG(logger(), "Login item filePath=" << CFStringGetCStringPtr(itemUrlString, kCFStringEncodingUTF8));
                if (CFStringCompare(itemUrlString, appUrlRefString, 0) == kCFCompareEqualTo) {
                    LOG_DEBUG(logger(), "Removing item " << CFStringGetCStringPtr(itemUrlString, kCFStringEncodingUTF8)
                                                         << " from open at login list");
                    if (LSSharedFileListItemRemove(loginItems, item) != noErr) {
                        LOG_WARN(logger(),
                                 "Failed to remove item " << CFStringGetCStringPtr(itemUrlString, kCFStringEncodingUTF8));
                    }
                }
                CFRelease(itemUrlRef);
            } else {
                LOG_WARN(logger(), "Failed to extract item's URL");
            }
        }
        CFRelease(itemsArray);
        CFRelease(loginItems);
    }

#pragma clang diagnostic pop

    CFRelease(folderCFStr);
    CFRelease(urlRef);

    return true;
}

bool Utility::hasSystemLaunchOnStartup(const std::string &) {
    return false;
}

bool Utility::runCommand(const std::string &launchPath, const std::vector<std::string> &arguments) {
    @autoreleasepool {
        NSTask *task = [[NSTask alloc] init];
        [task setLaunchPath:[NSString stringWithUTF8String:launchPath.c_str()]];

        NSMutableArray<NSString *> *args = [NSMutableArray arrayWithCapacity:arguments.size()];
        for (const auto &arg: arguments) {
            NSString *_Nullable argStr = [NSString stringWithUTF8String:arg.c_str()];
            if (!argStr) {
                LOG_WARN(logger(), "Cannot run command: argument is not valid");
                return false;
            }
            [args addObject:argStr];
        }
        [task setArguments:args];

        NSPipe *pipe = [NSPipe pipe];
        NSFileHandle *readHandle = [pipe fileHandleForReading];
        NSMutableData *outputData = [NSMutableData data];
        [readHandle setReadabilityHandler:^(NSFileHandle *fileHandle) {
          NSData *data = [fileHandle availableData];
          if ([data length] == 0) {
              [fileHandle setReadabilityHandler:nil];
              return;
          }

          [outputData appendData:data];
        }];
        [task setStandardOutput:pipe];
        [task setStandardError:pipe];

        NSError *error = nil;
        if (![task launchAndReturnError:&error]) {
            LOG_ERROR(logger(), "Failed to launch " << launchPath);
            return false;
        }

        [task waitUntilExit];
        [readHandle setReadabilityHandler:nil];

        NSData *remainingData = [readHandle readDataToEndOfFile];
        if ([remainingData length] != 0) {
            [outputData appendData:remainingData];
        }

        const int status = [task terminationStatus];

        if (status != 0) {
            NSString *output = [[NSString alloc] initWithData:outputData encoding:NSUTF8StringEncoding];
            LOG_WARN(logger(),
                     "Command " << launchPath << " exited with status " << status << ", output: " << [output UTF8String]);
        }

        return status == 0;
    }
}

} // namespace KDC
