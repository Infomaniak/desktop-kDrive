/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2026 Infomaniak Network SA
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#import "server/comm/litesynccommclient_mac.h"
#import "../extensions/MacOSX/kDriveLiteSync/Extension/xpcLiteSyncExtensionProtocol.h"
#import "../extensions/MacOSX/kDriveLiteSync/kDriveModel/xpcLiteSyncExtensionRemoteProtocol.h"

#import <Foundation/Foundation.h>
#import <EndpointSecurity/EndpointSecurity.h>

#include "libcommon/utility/utility.h"
#include "libcommonserver/log/log.h"

#include <log4cplus/loggingmacros.h>

@interface LiteSyncPermissionClient : NSObject <XPCLiteSyncExtensionRemoteProtocol>
@property(copy) NSString *identifier;
@end

@implementation LiteSyncPermissionClient
- (instancetype)init {
    if (self = [super init]) {
        _identifier = [@"permissions-" stringByAppendingString:NSUUID.UUID.UUIDString];
    }
    return self;
}
- (void)getAppId:(void (^)(NSString *))callback {
    callback(self.identifier);
}
- (void)sendMessage:(NSData *)params {
    NSLog(@"[KD] ERROR: Unexpected LiteSync event on permission-check connection");
}
@end

namespace KDC {

// Built into the host rather than the VFS plugin so onboarding can query status before a sync exists.
bool LiteSyncCommClient::checkEndpointSecurityStatus(bool &authorized, bool &ready, std::string &errorDescr,
                                                     log4cplus::Logger logger) {
    authorized = false;
    ready = false;
    errorDescr.clear();

    @autoreleasepool {
        NSString *serviceName = [NSString stringWithUTF8String:CommonUtility::liteSyncExtBundleId().c_str()];
        NSXPCConnection *connection = [[NSXPCConnection alloc] initWithMachServiceName:serviceName options:0];
        connection.remoteObjectInterface = [NSXPCInterface interfaceWithProtocol:@protocol(XPCLiteSyncExtensionProtocol)];
        connection.exportedInterface = [NSXPCInterface interfaceWithProtocol:@protocol(XPCLiteSyncExtensionRemoteProtocol)];
        connection.exportedObject = [[LiteSyncPermissionClient alloc] init];

        NSCondition *condition = [[NSCondition alloc] init];
        __block BOOL completed = NO;
        __block int32_t result = -1;
        __block BOOL subscriptionReady = NO;
        __block NSString *failure = nil;
        void (^complete)(int32_t, BOOL, NSString *) = ^(int32_t value, BOOL subscribed, NSString *error) {
          [condition lock];
          if (!completed) {
              result = value;
              subscriptionReady = subscribed;
              failure = error;
              completed = YES;
              [condition signal];
          }
          [condition unlock];
        };
        connection.interruptionHandler = ^{ complete(-1, NO, @"LiteSync permission-check connection interrupted"); };
        connection.invalidationHandler = ^{ complete(-1, NO, @"LiteSync permission-check connection invalidated"); };
        [connection resume];
        [[connection remoteObjectProxyWithErrorHandler:^(NSError *error) { complete(-1, NO, error.localizedDescription); }]
                getEndpointSecurityStatusWithReply:^(int32_t value, BOOL subscribed) { complete(value, subscribed, nil); }];

        [condition lock];
        NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:2];
        while (!completed) {
            if (![condition waitUntilDate:deadline] && !completed) {
                failure = @"Timed out checking LiteSync Endpoint Security status (extension unavailable or incompatible)";
                completed = YES;
            }
        }
        if (failure) {
            errorDescr = [failure UTF8String];
        } else if (result == ES_NEW_CLIENT_RESULT_SUCCESS) {
            authorized = true;
            ready = subscriptionReady;
            if (!ready) {
                errorDescr = "LiteSync Endpoint Security subscription is not ready";
            }
        } else if (result != ES_NEW_CLIENT_RESULT_ERR_NOT_PERMITTED) {
            errorDescr = "LiteSync Endpoint Security initialization failed: " + std::to_string(result);
        }
        [condition unlock];
        [connection invalidate];
    }

    if (!errorDescr.empty()) {
        LOG_WARN(logger, errorDescr);
        return false;
    }
    return true;
}

} // namespace KDC
