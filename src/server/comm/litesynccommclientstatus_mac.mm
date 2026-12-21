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

#include <future>
#include <mutex>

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

namespace {

constexpr int64_t endpointSecurityStatusTimeoutSeconds = 2;

struct EndpointSecurityStatusCompletion {
        std::mutex mutex;
        bool completed{false};
        NSXPCConnection *connection{nil};
        LiteSyncEndpointSecurityStatusCallback callback;
};

} // namespace

// Built into the host rather than the VFS plugin so onboarding can query status before a sync exists.
void LiteSyncCommClient::checkEndpointSecurityStatus(log4cplus::Logger logger,
                                                     const LiteSyncEndpointSecurityStatusCallback callback) {
    if (!callback) {
        LOG_WARN(logger, "Missing LiteSync Endpoint Security status callback");
        return;
    }

    @autoreleasepool {
        NSString *serviceName = [NSString stringWithUTF8String:CommonUtility::liteSyncExtBundleId().c_str()];
        NSXPCConnection *connection = [[NSXPCConnection alloc] initWithMachServiceName:serviceName options:0];
        connection.remoteObjectInterface = [NSXPCInterface interfaceWithProtocol:@protocol(XPCLiteSyncExtensionProtocol)];
        connection.exportedInterface = [NSXPCInterface interfaceWithProtocol:@protocol(XPCLiteSyncExtensionRemoteProtocol)];
        connection.exportedObject = [[LiteSyncPermissionClient alloc] init];

        auto completionState = std::make_shared<EndpointSecurityStatusCompletion>();
        completionState->connection = connection;
        completionState->callback = callback;

        void (^complete)(int32_t, BOOL, NSString *) = ^(int32_t value, BOOL subscriptionReady, NSString *failure) {
          NSXPCConnection *completedConnection = nil;
          LiteSyncEndpointSecurityStatusCallback completedCallback;
          {
              const std::scoped_lock lock(completionState->mutex);
              if (completionState->completed) {
                  return;
              }
              completionState->completed = true;
              completedConnection = completionState->connection;
              completionState->connection = nil;
              completedCallback = std::move(completionState->callback);
          }

          completedConnection.interruptionHandler = nil;
          completedConnection.invalidationHandler = nil;
          [completedConnection invalidate];

          bool authorized = false;
          bool ready = false;
          std::string errorDescr;
          if (failure) {
              errorDescr = [failure UTF8String];
          } else if (value == ES_NEW_CLIENT_RESULT_SUCCESS) {
              authorized = true;
              ready = subscriptionReady;
              if (!ready) {
                  errorDescr = "LiteSync Endpoint Security subscription is not ready";
              }
          } else if (value != ES_NEW_CLIENT_RESULT_ERR_NOT_PERMITTED) {
              errorDescr = "LiteSync Endpoint Security initialization failed: " + std::to_string(value);
          }

          completedCallback(authorized, ready, errorDescr);
        };
        connection.interruptionHandler = ^{ complete(-1, NO, @"LiteSync permission-check connection interrupted"); };
        connection.invalidationHandler = ^{ complete(-1, NO, @"LiteSync permission-check connection invalidated"); };
        [connection resume];
        [[connection remoteObjectProxyWithErrorHandler:^(NSError *error) { complete(-1, NO, error.localizedDescription); }]
                getEndpointSecurityStatusWithReply:^(int32_t value, BOOL subscribed) { complete(value, subscribed, nil); }];

        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, endpointSecurityStatusTimeoutSeconds * NSEC_PER_SEC),
                       dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                         complete(
                                 -1, NO,
                                 @"Timed out checking LiteSync Endpoint Security status (extension unavailable or incompatible)");
                       });
    }
}

// GUI jobs execute on a Poco worker, so this wrapper never waits on the AppServer event loop.
bool LiteSyncCommClient::waitForEndpointSecurityStatus(bool &authorized, bool &ready, std::string &errorDescr,
                                                       log4cplus::Logger logger) {
    std::promise<std::tuple<bool, bool, std::string>> resultPromise;
    auto resultFuture = resultPromise.get_future();
    checkEndpointSecurityStatus(
            logger, [&resultPromise](const bool resultAuthorized, const bool resultReady, const std::string &resultErrorDescr) {
                resultPromise.set_value({resultAuthorized, resultReady, resultErrorDescr});
            });
    const auto [resultAuthorized, resultReady, resultErrorDescr] = resultFuture.get();
    authorized = resultAuthorized;
    ready = resultReady;
    errorDescr = resultErrorDescr;
    if (!errorDescr.empty()) {
        LOG_WARN(logger, errorDescr);
        return false;
    }
    return true;
}

} // namespace KDC
