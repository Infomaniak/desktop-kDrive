/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2026 Infomaniak Network SA
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#import "server/comm/litesyncpermissions_mac.h"

#import "../extensions/MacOSX/kDriveLiteSync/Extension/xpcLiteSyncExtensionProtocol.h"
#import "../extensions/MacOSX/kDriveLiteSync/kDriveModel/xpcLiteSyncExtensionRemoteProtocol.h"

#import <EndpointSecurity/EndpointSecurity.h>

#include "libcommon/utility/utility.h"
#include "libcommonserver/log/log.h"

#include <QPromise>
#include <atomic>
#include <memory>

@interface LiteSyncPermissionProbe : NSObject <XPCLiteSyncExtensionRemoteProtocol>
@end

@implementation LiteSyncPermissionProbe
- (void)getAppId:(void (^)(NSString *))reply {
    // Permission probes do not receive file events.
    reply(@"");
}
- (void)sendMessage:(NSData *)params {
    (void) params;
    NSLog(@"[KD] ERROR: Unexpected file event on LiteSync permission connection");
}
@end

namespace KDC {

QFuture<LiteSyncPermissionStatus> checkLiteSyncPermissions() {
    using Status = LiteSyncPermissionStatus;
    struct Probe {
            std::atomic_flag finished{};
            QPromise<Status> promise;
            NSXPCConnection *connection = nil;
    };

    @autoreleasepool {
        const auto probe = std::make_shared<Probe>();
        probe->promise.start();
        auto future = probe->promise.future();
        const auto logger = Log::instance()->getLogger();

        void (^complete)(Status, NSString *) = ^(Status status, NSString *error) {
          if (probe->finished.test_and_set()) return;

          [probe->connection invalidate];
          probe->connection = nil;
          if (error) {
              LOG_WARN(logger, "LiteSync permission check failed: " << error.UTF8String);
          }
          (void) probe->promise.addResult(status);
          probe->promise.finish();
        };

        NSString *service = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"LiteSyncExtMachName"];
        if (!service.length) {
            service = [NSString stringWithUTF8String:CommonUtility::liteSyncExtBundleId().c_str()];
        }
        NSXPCConnection *connection = [[NSXPCConnection alloc] initWithMachServiceName:service options:0];
        probe->connection = connection;
        connection.remoteObjectInterface = [NSXPCInterface interfaceWithProtocol:@protocol(XPCLiteSyncExtensionProtocol)];
        connection.exportedInterface = [NSXPCInterface interfaceWithProtocol:@protocol(XPCLiteSyncExtensionRemoteProtocol)];
        connection.exportedObject = [[LiteSyncPermissionProbe alloc] init];
        [connection resume];

        [[connection remoteObjectProxyWithErrorHandler:^(NSError *error) {
          complete(Status::Unavailable, error.localizedDescription);
        }] getEndpointSecurityStatusWithReply:^(int32_t result, BOOL subscribed) {
          if (result == ES_NEW_CLIENT_RESULT_ERR_NOT_PERMITTED) {
              complete(Status::Denied, nil);
          } else if (result == ES_NEW_CLIENT_RESULT_SUCCESS) {
              complete(subscribed ? Status::Ready : Status::NotSubscribed, nil);
          } else {
              complete(Status::Unavailable, [NSString stringWithFormat:@"Endpoint Security result %d", result]);
          }
        }];
        constexpr int64_t timeoutSeconds = 2;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, timeoutSeconds * NSEC_PER_SEC),
                       dispatch_get_global_queue(QOS_CLASS_UTILITY, 0),
                       ^{ complete(Status::Unavailable, @"XPC reply timed out"); });
        return future;
    }
}

} // namespace KDC
