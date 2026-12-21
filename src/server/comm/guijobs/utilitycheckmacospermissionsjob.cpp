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

#include "utilitycheckmacospermissionsjob.h"

#include "libcommon/comm.h"
#include "libcommon/utility/utility.h"
#include "libcommonserver/log/log.h"
#include "server/comm/litesynccommclient_mac.h"

// Output parameters keys
static const auto outParamsFullDiskAccess = "fullDiskAccess";
static const auto outParamsLiteSyncExtEnabled = "liteSyncExtEnabled";
static const auto outParamsLiteSyncExtFullDiskAccess = "liteSyncExtFullDiskAccess";
static const auto outParamsLiteSyncExtStatus = "liteSyncExtStatus";

namespace KDC {

UtilityCheckMacOsPermissionsJob::UtilityCheckMacOsPermissionsJob(std::shared_ptr<CommManager> commManager, int requestId,
                                                                 const Poco::DynamicStruct &inParams,
                                                                 std::shared_ptr<AbstractCommChannel> channel) :
    AbstractGuiJob(commManager, requestId, inParams, channel) {
    _requestNum = RequestNum::UTILITY_CHECK_MACOS_PERMISSIONS;
}

ExitInfo UtilityCheckMacOsPermissionsJob::serializeOutputParms() {
    writeParamValue(outParamsFullDiskAccess, _fullDiskAccess);
    writeParamValue(outParamsLiteSyncExtEnabled, _liteSyncExtEnabled);
    writeParamValue(outParamsLiteSyncExtFullDiskAccess, _liteSyncExtFullDiskAccess);
    writeParamValue(outParamsLiteSyncExtStatus, _liteSyncExtStatus);

    return ExitCode::Ok;
}

ExitInfo UtilityCheckMacOsPermissionsJob::process() {
    std::string errorDescr;
    if (!CommonUtility::isLiteSyncExtEnabled(_liteSyncExtEnabled, errorDescr)) {
        LOG_WARN(_logger, "Error in CommonUtility::isLiteSyncExtEnabled: " << errorDescr);
        _liteSyncExtStatus = EndpointSecurityStatus::Unavailable;
        return ExitCode::Ok;
    }
    if (!_liteSyncExtEnabled) {
        return ExitCode::Ok;
    }

    bool ready = false;
    if (!LiteSyncCommClient::waitForEndpointSecurityStatus(_liteSyncExtFullDiskAccess, ready, errorDescr, _logger)) {
        // A failed probe must not discard the independently known activation state.
        _liteSyncExtStatus = EndpointSecurityStatus::Unavailable;
        return ExitCode::Ok;
    }

    _liteSyncExtStatus = _liteSyncExtFullDiskAccess ? EndpointSecurityStatus::Authorized : EndpointSecurityStatus::Denied;
    return ExitCode::Ok;
}

} // namespace KDC
