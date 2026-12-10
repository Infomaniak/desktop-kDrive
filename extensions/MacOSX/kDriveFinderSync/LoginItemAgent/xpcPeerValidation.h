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

#pragma once

#import <Foundation/Foundation.h>
#import <Security/Security.h>

// XPC peer validation: every kDrive process only talks to processes signed by the same Apple team as itself.
// - The requirement is derived from the running process' own signature, so unsigned or ad hoc signed builds (unit tests,
//   CI validation builds) never enforce anything.
// - Debug builds only log mismatches, so a signed component can still talk to a locally built unsigned one.
// - macOS 13+ relies on the system checks (`setConnectionCodeSigningRequirement:` / `setCodeSigningRequirement:`).
//   macOS 12 falls back to an audit token based check for incoming connections.

// Private but stable API, available since macOS 10.7.
@interface NSXPCConnection (KDAuditToken)
@property(nonatomic, readonly) audit_token_t auditToken;
@end

static inline NSString *KDXPCPeerRequirement(void) {
    static NSString *requirement = nil;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
      SecCodeRef selfCode = NULL;
      if (SecCodeCopySelf(kSecCSDefaultFlags, &selfCode) != errSecSuccess) {
          NSLog(@"[KD] XPC peer validation disabled: unable to get own code");
          return;
      }

      SecStaticCodeRef selfStaticCode = NULL;
      OSStatus status = SecCodeCopyStaticCode(selfCode, kSecCSDefaultFlags, &selfStaticCode);
      CFRelease(selfCode);
      if (status != errSecSuccess) {
          NSLog(@"[KD] XPC peer validation disabled: unable to get own static code");
          return;
      }

      CFDictionaryRef signingInfo = NULL;
      status = SecCodeCopySigningInformation(selfStaticCode, kSecCSSigningInformation, &signingInfo);
      CFRelease(selfStaticCode);
      if (status != errSecSuccess) {
          NSLog(@"[KD] XPC peer validation disabled: unable to get own signing information");
          return;
      }

      NSDictionary *info = CFBridgingRelease(signingInfo);
      NSString *teamId = info[(__bridge NSString *) kSecCodeInfoTeamIdentifier];
      if (teamId.length == 0) {
          NSLog(@"[KD] XPC peer validation disabled: process not signed with a team identifier");
          return;
      }

      requirement = [NSString stringWithFormat:@"anchor apple generic and certificate leaf[subject.OU] = \"%@\"", teamId];
    });
    return requirement;
}

static inline BOOL KDXPCPeerValidationIsEnforced(void) {
    // Server (CMake, ObjC++) signals Debug with !NDEBUG; Xcode targets use DEBUG.
#if (defined(DEBUG) && DEBUG) || (defined(__cplusplus) && !defined(NDEBUG))
    return NO;
#else
    return KDXPCPeerRequirement() != nil;
#endif
}

static inline BOOL KDXPCPeerSatisfiesRequirement(NSXPCConnection *connection, NSString *requirementString) {
    audit_token_t auditToken = connection.auditToken;
    NSData *auditTokenData = [NSData dataWithBytes:&auditToken length:sizeof(audit_token_t)];
    NSDictionary *attributes = @{(__bridge NSString *) kSecGuestAttributeAudit : auditTokenData};

    SecCodeRef peerCode = NULL;
    if (SecCodeCopyGuestWithAttributes(NULL, (__bridge CFDictionaryRef) attributes, kSecCSDefaultFlags, &peerCode) !=
        errSecSuccess) {
        return NO;
    }

    SecRequirementRef requirement = NULL;
    if (SecRequirementCreateWithString((__bridge CFStringRef) requirementString, kSecCSDefaultFlags, &requirement) !=
        errSecSuccess) {
        CFRelease(peerCode);
        return NO;
    }

    OSStatus status = SecCodeCheckValidity(peerCode, kSecCSDefaultFlags, requirement);
    CFRelease(requirement);
    CFRelease(peerCode);
    return status == errSecSuccess;
}

// To call on a listener before resuming it.
static inline void KDXPCProtectListener(NSXPCListener *listener) {
    if (!KDXPCPeerValidationIsEnforced()) return;
    if (@available(macOS 13.0, *)) {
        [listener setConnectionCodeSigningRequirement:KDXPCPeerRequirement()];
    }
}

// To call on an outgoing connection before resuming it.
static inline void KDXPCProtectConnection(NSXPCConnection *connection) {
    if (!KDXPCPeerValidationIsEnforced()) return;
    if (@available(macOS 13.0, *)) {
        [connection setCodeSigningRequirement:KDXPCPeerRequirement()];
    }
}

// To call first in `listener:shouldAcceptNewConnection:`, rejecting the connection if it returns NO.
// Covers macOS 12 (no system check) and logs mismatches in Debug builds.
static inline BOOL KDXPCShouldAcceptConnection(NSXPCConnection *connection) {
    NSString *requirement = KDXPCPeerRequirement();
    if (!requirement) return YES;

    if (KDXPCPeerValidationIsEnforced()) {
        if (@available(macOS 13.0, *)) {
            return YES; // Already checked by the listener
        }
    }

    if (KDXPCPeerSatisfiesRequirement(connection, requirement)) return YES;

    NSLog(@"[KD] XPC peer (pid %d) does not satisfy code signing requirement", connection.processIdentifier);
    return !KDXPCPeerValidationIsEnforced();
}
