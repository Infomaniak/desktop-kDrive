/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2026 Infomaniak Network SA
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <QFuture>

namespace KDC {

enum class LiteSyncPermissionStatus {
    Ready,
    NotSubscribed,
    Denied,
    Unavailable
};

// The probe never waits for XPC on the caller's thread.
QFuture<LiteSyncPermissionStatus> checkLiteSyncPermissions();

} // namespace KDC
