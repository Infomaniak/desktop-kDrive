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
        NSXPCConnection *connection{nil};
        LiteSyncCommClient::StatusCallback callback;
};

using State = LiteSyncStatus::State;

void probeEndpointSecurity(const LiteSyncCommClient::StatusCallback &callback) {
    @autoreleasepool {
        NSString *serviceName = [NSString stringWithUTF8String:CommonUtility::liteSyncExtBundleId().c_str()];
        NSXPCConnection *connection = [[NSXPCConnection alloc] initWithMachServiceName:serviceName options:0];
        connection.remoteObjectInterface = [NSXPCInterface interfaceWithProtocol:@protocol(XPCLiteSyncExtensionProtocol)];
        connection.exportedInterface = [NSXPCInterface interfaceWithProtocol:@protocol(XPCLiteSyncExtensionRemoteProtocol)];
        connection.exportedObject = [[LiteSyncPermissionClient alloc] init];

        auto completionState = std::make_shared<EndpointSecurityStatusCompletion>();
        completionState->connection = connection;
        completionState->callback = callback;

        void (^complete)(LiteSyncStatus) = ^(LiteSyncStatus status) {
          NSXPCConnection *completedConnection = nil;
          LiteSyncCommClient::StatusCallback completedCallback;
          {
              const std::scoped_lock lock(completionState->mutex);
              if (!completionState->connection) {
                  return;
              }
              completedConnection = completionState->connection;
              completionState->connection = nil;
              completedCallback = std::move(completionState->callback);
          }

          completedConnection.interruptionHandler = nil;
          completedConnection.invalidationHandler = nil;
          [completedConnection invalidate];

          completedCallback(std::move(status));
        };
        connection.interruptionHandler =
                ^{ complete({State::ProbeUnavailable, "LiteSync permission-check connection interrupted"}); };
        connection.invalidationHandler =
                ^{ complete({State::ProbeUnavailable, "LiteSync permission-check connection invalidated"}); };
        [connection resume];
        [[connection remoteObjectProxyWithErrorHandler:^(NSError *error) {
          complete({State::ProbeUnavailable, error.localizedDescription.UTF8String});
        }] getEndpointSecurityStatusWithReply:^(int32_t value, BOOL subscribed) {
          switch (value) {
              case ES_NEW_CLIENT_RESULT_SUCCESS:
                  complete(subscribed ? LiteSyncStatus{State::Ready, {}}
                                      : LiteSyncStatus{State::SubscriptionNotReady,
                                                       "LiteSync Endpoint Security subscription is not ready"});
                  break;
              case ES_NEW_CLIENT_RESULT_ERR_NOT_PERMITTED:
                  complete({State::PermissionDenied, {}});
                  break;
              default:
                  complete({State::ProbeUnavailable,
                            "LiteSync Endpoint Security initialization failed: " + std::to_string(value)});
                  break;
          }
        }];

        dispatch_after(
                dispatch_time(DISPATCH_TIME_NOW, endpointSecurityStatusTimeoutSeconds * NSEC_PER_SEC),
                dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                  complete({State::ProbeUnavailable,
                            "Timed out checking LiteSync Endpoint Security status (extension unavailable or incompatible)"});
                });
    }
}

} // namespace

// Built into the host rather than the VFS plugin so onboarding can query status before a sync exists.
void LiteSyncCommClient::checkStatus(const StatusCallback &callback) {
    bool enabled = false;
    std::string error;
    if (!CommonUtility::isLiteSyncExtEnabled(enabled, error)) {
        callback({State::ActivationUnavailable, std::move(error)});
    } else if (!enabled) {
        callback({State::Disabled, {}});
    } else {
        probeEndpointSecurity(callback);
    }
}

LiteSyncStatus LiteSyncCommClient::waitForStatus() {
    const auto resultPromise = std::make_shared<std::promise<LiteSyncStatus>>();
    auto resultFuture = resultPromise->get_future();
    checkStatus([resultPromise](LiteSyncStatus status) { resultPromise->set_value(std::move(status)); });
    return resultFuture.get();
}

} // namespace KDC
