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

#include "commmanager.h"
#include "appserver.h"
#if defined(KD_MACOS) || defined(KD_WINDOWS)
#include "extjobmanager.h"
#include "extensionjob.h"
#endif
#if defined(KD_WINDOWS) || defined(KD_LINUX)
#include "socketcommserver.h"
#endif
#include "guijobmanager.h"
#include "guijobs/abstractguijob.h"
#include "guijobs/guijobfactory.h"
#include "config.h"
#include "libcommon/utility/cstypes.h"
#include "libcommon/utility/logiffail.h"
#include "libcommon/utility/utility.h"
#include "libcommon/theme/theme.h"
#include "libcommon/comm.h"
#include "libcommonserver/utility/utility.h"
#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/log/log.h"

// TODO: To remove later

#ifndef KD_LINUX
#include "extcommserver.h"
#endif

#include "guicommserver.h"
#include "guijobs/abstractguijob.h"
#include "guijobs/loginrequesttokenjob.h"

#include <QByteArray>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QStandardPaths>

#include <Poco/JSON/Parser.h>

#include <log4cplus/loggingmacros.h>

#include <limits>

namespace KDC {
CommManager::CommManager(AppServer &appServer) :
    _appServer(appServer) {
#if defined(KD_MACOS) || defined(KD_WINDOWS)
    _extCommServer = std::make_shared<ExtCommServer>("Extension Comm Server");
#endif
    _guiCommServer = std::make_shared<GuiCommServer>("GUI Comm Server");
    _guiJobFactory = std::make_unique<GuiJobFactory>();

#if defined(KD_MACOS)
    // Tell the Finder to use the Extension (checking it from System Preferences -> Extensions)
    Utility::runCommand("/usr/bin/pluginkit", {"-v", "-e", "use", "-i", std::string(APPLICATION_REV_DOMAIN) + ".Extension"});

    // Add it again. This was needed for Mojave to trigger a load.
    // TODO: Still needed?
    SyncPath extPath(CommonUtility::getExtensionPath());
    std::error_code ec;
    if (std::filesystem::exists(extPath, ec) && !ec.value()) {
        // Bundled app (i.e. not test executable)
        Utility::runCommand("/usr/bin/pluginkit", {"-v", "-a", extPath.native()});
    }
#endif

    // Set CommServer(s) callbacks
#if defined(KD_MACOS) || defined(KD_WINDOWS)
    _extCommServer->setNewConnectionCbk(std::bind_front(&CommManager::onNewExtConnection, this));
    _extCommServer->setLostConnectionCbk(std::bind_front(&CommManager::onLostExtConnection, this));
#endif
    _guiCommServer->setNewConnectionCbk(std::bind_front(&CommManager::onNewGuiConnection, this));
    _guiCommServer->setLostConnectionCbk(std::bind_front(&CommManager::onLostGuiConnection, this));
}

CommManager::~CommManager() {
    const std::scoped_lock lock(_mutex);

#if defined(KD_MACOS) || defined(KD_WINDOWS)
    _extCommServer.reset();
#endif
    _guiCommServer.reset();

    // Check that there is no memory leak
#if defined(KD_MACOS) || defined(KD_WINDOWS)
    assert(_extCommServer.use_count() == 0);
#endif
    assert(_guiCommServer.use_count() == 0);
}

void CommManager::start() {
    const std::scoped_lock lock(_mutex);
    if (!_guiCommServer) return;

    // Start Gui CommServer
    LOGW_INFO(Log::instance()->getLogger(), L"Starting " << CommonUtility::s2ws(_guiCommServer->name()));
    if (!_guiCommServer->listen()) {
        LOGW_WARN(Log::instance()->getLogger(), L"Can't start " << CommonUtility::s2ws(_guiCommServer->name()));
        // TODO: try again later ("Host not found" on Windows when the app is started at PC boot)
        // AppServer::addError(Error(ERR_ID, ExitCode::SystemError, ExitCause::Unknown));
    } else {
        LOGW_INFO(Log::instance()->getLogger(), CommonUtility::s2ws(_guiCommServer->name()) << L" started");
    }

#if defined(KD_MACOS) || defined(KD_WINDOWS)
    // Start Ext CommServer
    if (!_extCommServer) return;
    LOGW_INFO(Log::instance()->getLogger(), L"Starting " << CommonUtility::s2ws(_extCommServer->name()));
    if (!_extCommServer->listen()) {
        LOGW_WARN(Log::instance()->getLogger(), L"Can't start " << CommonUtility::s2ws(_extCommServer->name()));
        appServer().addError(Error(ERR_ID, ExitCode::SystemError, ExitCause::Unknown));
    } else {
        LOGW_INFO(Log::instance()->getLogger(), CommonUtility::s2ws(_extCommServer->name()) << L" started");
    }
#endif
}

void CommManager::stop() {
    const std::scoped_lock lock(_mutex);

    if (!_guiCommServer) return;
    _guiCommServer->close();

#if defined(KD_MACOS) || defined(KD_WINDOWS)
    if (!_extCommServer) return;
    _extCommServer->close();
#endif
}

#if defined(KD_MACOS) || defined(KD_WINDOWS)

void CommManager::registerSync(const SyncPath &localPath) {
    CommString command(Str("REGISTER_PATH"));
    command.append(messageCdeSeparator);
    command.append(localPath.native());
    broadcastExtCommand(command);
}

void CommManager::unregisterSync(const SyncPath &localPath) {
    CommString command(Str("UNREGISTER_PATH"));
    command.append(messageCdeSeparator);
    command.append(localPath.native());
    broadcastExtCommand(command);
}

void CommManager::executeCommandDirect(const CommString &commandLineStr, bool broadcast) {
    if (broadcast) {
        broadcastExtCommand(commandLineStr);
    } else {
        executeExtCommand(commandLineStr);
    }
}

void CommManager::executeExtCommand(const CommString &commandLineStr) {
    LOGW_DEBUG(Log::instance()->getLogger(), L"Execute command: cmd=" << CommonUtility::commString2WStr(commandLineStr));

    auto job =
            std::make_shared<ExtensionJob>(shared_from_this(), commandLineStr, std::list<std::shared_ptr<AbstractCommChannel>>());

    // Add job to JobManager pool
    ExtJobManagerSingleton::instance()->queueAsyncJob(job, Poco::Thread::PRIO_NORMAL);
}

void CommManager::executeExtCommand(const CommString &commandLineStr, std::shared_ptr<AbstractCommChannel> channel) {
    LOGW_DEBUG(Log::instance()->getLogger(), L"Execute command: cmd=" << CommonUtility::commString2WStr(commandLineStr));

    if (channel) {
        auto job = std::make_shared<ExtensionJob>(shared_from_this(), commandLineStr,
                                                  std::list<std::shared_ptr<AbstractCommChannel>>({channel}));

        // Add job to JobManager pool
        ExtJobManagerSingleton::instance()->queueAsyncJob(job, Poco::Thread::PRIO_NORMAL);
    }
}

void CommManager::broadcastExtCommand(const CommString &commandLineStr) {
    const std::scoped_lock lock(_mutex);
    if (!_extCommServer) return;

    LOGW_DEBUG(Log::instance()->getLogger(), L"Broadcast command: cmd=" << CommonUtility::commString2WStr(commandLineStr));

    if (!_extCommServer->connections().empty()) {
        auto job = std::make_shared<ExtensionJob>(shared_from_this(), commandLineStr, _extCommServer->connections());

        // Add job to JobManager pool
        ExtJobManagerSingleton::instance()->queueAsyncJob(job, Poco::Thread::PRIO_NORMAL);
    }
}

void CommManager::onNewExtConnection() {
    const std::scoped_lock lock(_mutex);
    if (!_extCommServer) return;

    std::shared_ptr<AbstractCommChannel> channel = _extCommServer->nextPendingConnection();
    if (!channel) return;

    LOG_INFO(Log::instance()->getLogger(), "New ext connection: channel=" << channel->id());
    channel->setReadyReadCbk(std::bind_front(&CommManager::onExtQueryReceived, this));

    // Load sync list
    std::vector<Sync> syncList;
    if (!ParmsDb::instance()->selectAllSyncs(syncList)) {
        LOG_WARN(Log::instance()->getLogger(), "Error in ParmsDb::selectAllSyncs");
        appServer().addError(Error(ERR_ID, ExitCode::DbError, ExitCause::Unknown));
        return;
    }

    for (const Sync &sync: syncList) {
        if (!sync.paused()) {
            registerSync(sync.localPath().native());
        }
    }
}

void CommManager::onExtQueryReceived(std::shared_ptr<AbstractCommChannel> channel) {
    LOG_IF_FAIL(Log::instance()->getLogger(), channel)

    while (channel->canReadMessage() || channel->bytesAvailable() > 0) {
        CommString query = channel->readMessage();
        if (query.empty()) {
            LOG_WARN(Log::instance()->getLogger(), "Failed to read message or empty message");
            break;
        }
        LOGW_INFO(Log::instance()->getLogger(), L"Received Extension message: msg=" << CommonUtility::commString2WStr(query)
                                                                                    << L" channel="
                                                                                    << CommonUtility::s2ws(channel->id()));
        executeExtCommand(query, channel);
    }
}

void CommManager::onLostExtConnection(std::shared_ptr<AbstractCommChannel> channel) {
    LOG_INFO(Log::instance()->getLogger(), "Lost ext connection: channel=" << channel->id());
}

#endif

void CommManager::executeGuiQuery(const CommString &commandLineStr, std::shared_ptr<AbstractCommChannel> channel) {
    const std::scoped_lock lock(_mutex);
    if (!_guiJobFactory) {
        LOG_WARN(Log::instance()->getLogger(), "GUI Job Factory not initialized");
        return;
    }

    // Deserialize generic parameters
    int requestId = 0;
    RequestNum requestNum = RequestNum::Unknown;
    Poco::DynamicStruct inParams;
    if (!AbstractGuiJob::deserializeGenericInputParms(commandLineStr, requestId, requestNum, inParams)) {
        LOGW_WARN(Log::instance()->getLogger(), L"Error in AbstractGuiJob::deserializeGenericInputParms: query="
                                                        << CommonUtility::commString2WStr(commandLineStr));
        return;
    }

    // Create and execute GUI job
    auto job = _guiJobFactory->make(requestNum, shared_from_this(), requestId, inParams, channel);
    if (!job) {
        LOG_WARN(Log::instance()->getLogger(), "Job not implemented: num=" << requestNum);
        return;
    }

    // Add job to JobManager pool
    GuiJobManagerSingleton::instance()->queueAsyncJob(job);
}

void CommManager::sendGuiSignal(const std::shared_ptr<AbstractGuiJob> signal) {
    // The channels are snapshotted at the time of the call: a signal sent while no client is connected is dropped,
    // not buffered. The file opening signals cope with it through AppServer::sendFileOpeningSignalWithRetry.
    const std::scoped_lock lock(_mutex);
    if (!_guiCommServer) return;

    assert(signal->type() == GuiJobType::Signal);

    const auto channels = _guiCommServer->connections();
    if (channels.empty()) return;

    if (_nextGuiSignalId > (std::numeric_limits<int32_t>::max)()) {
        LOG_ERROR(Log::instance()->getLogger(), "Cannot send GUI signal: signal id range exhausted");
        return;
    }
    signal->setSignalId(static_cast<int32_t>(_nextGuiSignalId));
    ++_nextGuiSignalId;

    LOG_DEBUG(Log::instance()->getLogger(), "Send gui signal: id=" << signal->id() << " num=" << signal->signalNum());

    signal->setCommManager(shared_from_this());
    signal->setChannels(channels);

    // Add job to JobManager pool
    GuiJobManagerSingleton::instance()->queueAsyncJob(signal);
}

bool CommManager::hasActiveGuiConnection() {
    const std::scoped_lock lock(_mutex);
    return _guiCommServer && _guiCommServer->hasActiveConnexion();
}

#if defined(KD_WINDOWS) || defined(KD_LINUX)
int32_t CommManager::tryGetGUICommPort() const {
    const std::scoped_lock lock(_mutex);
    if (!_guiCommServer) {
        LOG_WARN(Log::instance()->getLogger(), "GUI Comm Server not initialized");
        return -1;
    }
    const std::shared_ptr<SocketCommServer> socketServer = std::dynamic_pointer_cast<SocketCommServer>(_guiCommServer);
    if (!socketServer) {
        LOG_WARN(Log::instance()->getLogger(), "GUI Comm Server is not a SocketCommServer");
        return -1;
    }
    return socketServer->getPort();
}
#endif

void CommManager::onNewGuiConnection() {
    const std::scoped_lock lock(_mutex);
    if (!_guiCommServer) return;

    std::shared_ptr<AbstractCommChannel> channel = _guiCommServer->nextPendingConnection();
    if (!channel) return;

    LOG_INFO(Log::instance()->getLogger(), "New gui connection: channel=" << channel->id());
    channel->setReadyReadCbk(std::bind_front(&CommManager::onGuiQueryReceived, this));
}

void CommManager::onGuiQueryReceived(std::shared_ptr<AbstractCommChannel> channel) {
    LOG_INFO(Log::instance()->getLogger(), "onQueryReceived");
    LOG_IF_FAIL(Log::instance()->getLogger(), channel)

    while (channel->canReadMessage()) {
        CommString query = channel->readMessage();
        if (query.empty()) {
            LOG_WARN(Log::instance()->getLogger(), "Failed to read message or empty message");
            break;
        }
        LOGW_INFO(Log::instance()->getLogger(), L"Received GUI message: msg=" << CommonUtility::commString2WStr(query)
                                                                              << L" channel="
                                                                              << CommonUtility::s2ws(channel->id()));
        executeGuiQuery(query, channel);
    }
}

void CommManager::onLostGuiConnection(std::shared_ptr<AbstractCommChannel> channel) {
    LOG_INFO(Log::instance()->getLogger(), "Lost gui connection: sender=" << channel->id());
    if (_guiCommServer->connections().empty()) {
        LOG_INFO(Log::instance()->getLogger(), "No more GUI connections");
        _appServer.handleClientDisconnection();
    }
}
} // namespace KDC
