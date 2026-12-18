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

#include "abstractguijob.h"
#include "appserver.h"
#include "libcommon/commjson.h"

#include <Poco/Exception.h>

// Input parameters keys
static constexpr auto inRequestId = msgRequestId;
static constexpr auto inRequestNum = msgRequestNum;
static constexpr auto inRequestParams = msgRequestParams;

// Output parameters keys
static constexpr auto outRequestType = msgType;
static constexpr auto outRequestId = msgRequestId;
static constexpr auto outRequestNum = msgRequestNum;
static constexpr auto outRequestCode = msgResponseCode;
static constexpr auto outRequestCause = msgResponseCause;
static constexpr auto outRequestParams = msgRequestParams;

namespace KDC {

AbstractGuiJob::AbstractGuiJob(std::shared_ptr<CommManager> commManager, int requestId, const Poco::DynamicStruct &inParams,
                               std::shared_ptr<AbstractCommChannel> channel) :
    _commManager(commManager),
    _requestId(requestId),
    _inParams(inParams),
    _channels({channel}) {
    _type = GuiJobType::Query;
}

AbstractGuiJob::AbstractGuiJob() {
    _type = GuiJobType::Signal;
}

ExitInfo AbstractGuiJob::runJob() {
    if (_type == GuiJobType::Unknown) {
        LOG_WARN(_logger, "The job type must be set");
        return ExitCode::LogicError;
    }

    auto exitInfo = ExitInfo(ExitCode::Ok);
    if (_type == GuiJobType::Query) {
        exitInfo = deserializeInputParms();
        if (!exitInfo) {
            LOG_WARN(_logger, "Error in deserializeInputParms for job=" << jobId() << " : " << exitInfo);
        } else {
            exitInfo = process();
            if (!exitInfo) {
                LOG_WARN(_logger, "Error in process for job=" << jobId() << " : " << exitInfo);
            }
        }
    }

    if (exitInfo) {
        exitInfo = serializeOutputParms();
        if (!exitInfo) {
            LOG_WARN(_logger, "Error in serializeOutputParms for job=" << jobId() << " : " << exitInfo);
        }
    }

    if (_type == GuiJobType::Signal && !exitInfo) return exitInfo;

    if (!serializeGenericOutputParms(exitInfo)) {
        LOG_WARN(_logger, "Error in serializeGenericOutputParms for job=" << jobId());
    }

    for (auto &channel: _channels) {
        if (!channel->sendMessage(_outputParamsStr)) {
            LOG_WARN(_logger, "Error in AbstractCommChannel::sendMessage for job=" << jobId());
        }
    }

    if (_type == GuiJobType::Query && exitInfo) {
        // The reply has been sent to all the channels of the job: the background work of the job can now be started.
        if (const auto afterReplyExitInfo = processAfterReply(); !afterReplyExitInfo) {
            LOG_WARN(_logger, "Error in processAfterReply for job=" << jobId() << " : " << afterReplyExitInfo);
        }
    }
    return exitInfo;
}

bool AbstractGuiJob::deserializeGenericInputParms(const CommString &inputParamsStr, int &requestId, RequestNum &requestNum,
                                                  Poco::DynamicStruct &inParams) {
    try {
        const Poco::DynamicStruct paramsStruct = CommJson::parseCommObject(inputParamsStr);

        CommonUtility::readValueFromStruct(paramsStruct, inRequestId, requestId);
        CommonUtility::readValueFromStruct(paramsStruct, inRequestNum, requestNum);

        assert(paramsStruct[inRequestParams].isStruct());
        inParams = paramsStruct[inRequestParams].extract<Poco::DynamicStruct>();
    } catch (const std::exception &e) {
        LOG_WARN(Log::instance()->getLogger(), "Error in CommonUtility::readValueFromStruct: error=" << e.what());
        return false;
    }

    return true;
}

bool AbstractGuiJob::serializeGenericOutputParms(const ExitInfo &exitInfo) {
    Poco::DynamicStruct paramsStruct;
    if (_type == GuiJobType::Query) {
        CommonUtility::writeValueToStruct(paramsStruct, outRequestType, GuiJobType::Query);
        CommonUtility::writeValueToStruct(paramsStruct, outRequestId, _requestId);
        CommonUtility::writeValueToStruct(paramsStruct, outRequestNum, _requestNum);
        CommonUtility::writeValueToStruct(paramsStruct, outRequestCode, exitInfo.code());
        CommonUtility::writeValueToStruct(paramsStruct, outRequestCause, exitInfo.cause());
    } else {
        CommonUtility::writeValueToStruct(paramsStruct, outRequestType, GuiJobType::Signal);
        CommonUtility::writeValueToStruct(paramsStruct, outRequestId, _signalId);
        CommonUtility::writeValueToStruct(paramsStruct, outRequestNum, _signalNum);
    }

    paramsStruct.insert(outRequestParams, _outParams);

    try {
        _outputParamsStr = CommonUtility::str2CommString(Poco::Dynamic::structToString(paramsStruct));
    } catch (Poco::Exception &e) {
        LOG_WARN(Log::instance()->getLogger(), "Error in Poco::Dynamic::structToString: error=" << e.what());
        return false;
    }

    return true;
}

void AbstractGuiJob::addError(const Error &error) {
    if (_commManager) _commManager->appServer().addError(error);
}

ExitInfo AbstractGuiJob::getSyncPal(const int64_t syncDbId, std::shared_ptr<SyncPal> &syncPal) {
    std::scoped_lock lock(_commManager->appServer().syncPalMapMutex);
    auto syncPalMapIt = _commManager->appServer().syncPalMap.find(syncDbId);
    if (syncPalMapIt == _commManager->appServer().syncPalMap.end()) {
        LOG_WARN(_logger, "SyncPal not found in syncPalMap for syncDbId=" << syncDbId);
        return ExitCode::DataError;
    }
    if (!syncPalMapIt->second) {
        LOG_WARN(_logger, "SyncPal not set in syncPalMap for syncDbId=" << syncDbId);
        return ExitCode::DataError;
    }
    syncPal = syncPalMapIt->second;
    return ExitCode::Ok;
}

} // namespace KDC
