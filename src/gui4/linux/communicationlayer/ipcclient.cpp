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

#include "ipcclient.h"

#include "tlscerthelper.h"
#include "app/logger.h"
#include "app/services/sentryservice.h"
#include "libcommon/commjson.h"
#include "libcommon/utility/utility.h"
#include "libcommon/utility/types.h"

#include <QByteArray>
#include <QLoggingCategory>
#include <QSslConfiguration>
#include <QString>
#include <QStringDecoder>

#include <Poco/Dynamic/Struct.h>

#include <algorithm>
#include <array>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string_view>
#include <typeinfo>
#include <utility>

#include <malloc.h>

Q_LOGGING_CATEGORY(lcIpcClient, "gui.v4.ipc", QtInfoMsg)

namespace {
constexpr uint16_t initialConnectionRetryDelayMs = 2000;
constexpr uint8_t initialConnectionLogEveryAttempts = 10;
constexpr size_t largeReadBufferCapacity = 8 * 1024 * 1024; // 8 MiB
constexpr size_t maxLoggedPayloadSize = 4096;
constexpr char redactedPayloadValue[] = "<redacted>";
// Secrets kept out of the logs: the login authorization code and its verifier, and the proxy password.
constexpr std::array<std::string_view, 3> redactedPayloadKeys{msgParamAuthCode, msgParamCodeVerifier, "pwd"};
} // namespace

namespace KDC {

using namespace Qt::StringLiterals;

namespace {

/**
 * Decoded form of an IPC string, which `CommonUtility::writeValueToStruct` always encodes in base64. Text is shown as is,
 * binary data (avatars) by its size; a value that is not base64 is kept unchanged.
 */
std::string readablePayloadString(const std::string &value) {
    const auto decoding =
            QByteArray::fromBase64Encoding(QByteArray::fromStdString(value), QByteArray::AbortOnBase64DecodingErrors);
    if (!decoding) {
        return value;
    }

    const QByteArray &decoded = *decoding;
    QStringDecoder utf8Decoder(QStringDecoder::Utf8);
    const QString text = utf8Decoder(decoded);
    if (const auto isControlCharacter =
                [](const QChar character) {
                    return character.unicode() < 0x20 && character != u'\n' && character != u'\r' && character != u'\t';
                };
        utf8Decoder.hasError() || std::ranges::any_of(text, isControlCharacter)) {
        return u"<binary, %1 bytes>"_s.arg(decoded.size()).toStdString();
    }

    return decoded.toStdString();
}

Poco::Dynamic::Var readablePayloadValue(const Poco::Dynamic::Var &value);

/** Copy of an IPC payload object for the logs, at any depth: strings decoded, values of `redactedPayloadKeys` masked. */
Poco::DynamicStruct readablePayload(Poco::DynamicStruct members) {
    for (auto &[key, member]: members) {
        if (std::ranges::find(redactedPayloadKeys, key) != redactedPayloadKeys.end()) {
            member = std::string(redactedPayloadValue);
        } else {
            member = readablePayloadValue(member);
        }
    }

    return members;
}

Poco::Dynamic::Var readablePayloadValue(const Poco::Dynamic::Var &value) {
    if (value.type() == typeid(std::string)) {
        return readablePayloadString(value.extract<std::string>());
    }

    if (value.type() == typeid(Poco::DynamicStruct)) {
        return readablePayload(value.extract<Poco::DynamicStruct>());
    }

    if (value.type() == typeid(Poco::Dynamic::Array)) {
        auto items = value.extract<Poco::Dynamic::Array>();
        for (auto &item: items) {
            item = readablePayloadValue(item);
        }
        return items;
    }

    return value;
}

/** IPC payload as JSON for the extended logs: readable and without secrets, cut past `maxLoggedPayloadSize` bytes. */
QString payloadForLog(const Poco::DynamicStruct &params) {
    const std::string json = Poco::Dynamic::structToString(readablePayload(params));
    if (json.size() <= maxLoggedPayloadSize) {
        return QString::fromStdString(json);
    }

    const QString truncatedJson = QString::fromUtf8(json.data(), static_cast<qsizetype>(maxLoggedPayloadSize));
    return u"%1… (truncated, %2 bytes)"_s.arg(truncatedJson).arg(static_cast<qsizetype>(json.size()));
}

/**
 * `/ <label>: <payload>` field of an IPC log line, empty while the extended logs are off. It starts with
 * `Logger::fileOnlyMarker`: payloads carry user data and stay out of the Sentry breadcrumbs.
 */
QString payloadLogField(const char *const label, const Poco::DynamicStruct &params) {
    if (!Logger::instance()->extendedLog()) {
        return {};
    }

    return QChar(Logger::fileOnlyMarker) + u"/ %1: %2"_s.arg(QLatin1StringView(label), payloadForLog(params));
}

} // namespace

IpcClient::IpcClient(QObject *parent) :
    QObject(parent),
    _socket(new QSslSocket(this)),
    _initialConnectionRetryTimer(this),
    _serverSignalSequencer(this) {
    _requestClock.start();
    _initialConnectionRetryTimer.setSingleShot(true);
    (void) connect(&_initialConnectionRetryTimer, &QTimer::timeout, this, &IpcClient::attemptInitialConnection);
    (void) connect(_socket, &QSslSocket::encrypted, this, &IpcClient::onConnected);
    (void) connect(_socket, &QSslSocket::disconnected, this, &IpcClient::onDisconnected);
    (void) connect(_socket, &QSslSocket::errorOccurred, this, &IpcClient::onErrorOccurred);
    (void) connect(_socket, &QSslSocket::readyRead, this, &IpcClient::onReadyRead);
    (void) connect(_socket, &QSslSocket::sslErrors, this, &IpcClient::onSslErrors);
    (void) connect(&_serverSignalSequencer, &ServerSignalSequencer::signalReady, this, &IpcClient::serverSignalReceived);
    (void) connect(&_serverSignalSequencer, &ServerSignalSequencer::protocolError, this,
                   [](const QString &message, const QString &details) { SentryService::reportFatalAndExit(message, details); });
    (void) connect(&_serverSignalSequencer, &ServerSignalSequencer::signalsSkipped, this,
                   [this](const int32_t firstSkippedId, const int32_t lastSkippedId) {
                       SentryService::reportError(
                               u"Server signals skipped after a timeout"_s,
                               u"first skipped id: %1 | last skipped id: %2"_s.arg(firstSkippedId).arg(lastSkippedId));
                       emit serverSignalsLost();
                   });
    (void) connect(&_serverSignalSequencer, &ServerSignalSequencer::staleSignalDropped, this,
                   [this](const int32_t signalId, const int32_t lastForwardedId, const SignalNum num) {
                       SentryService::reportError(u"Stale server signal dropped"_s,
                                                  u"received id: %1 | last forwarded id: %2 | SignalNum: %3"_s.arg(signalId)
                                                          .arg(lastForwardedId)
                                                          .arg(toInt(num)));
                       emit serverSignalsLost();
                   });
}


#ifdef QT_DEBUG
/**
 * In debug mode, the port is read from the .comm file created by the server.
 * The first connection is retried until it succeeds once.
 */
void IpcClient::connectToServer() {
    _initialConnectionAttemptCount = 0;
    attemptInitialConnection();
}

/**
 * Get the port number from the .comm file written by the server's GuiCommServer (new JSON protocol).
 * @return the port read from the .comm file, or 0 if the file cannot be read
 */
quint16 IpcClient::readPortFromCommFile() {
    const std::filesystem::path commPath = CommonUtility::getAppSupportDir() / ".comm";
    std::ifstream commFile(commPath);
    if (!commFile.is_open()) {
        return 0;
    }
    quint16 port = 0;
    if (!(commFile >> port)) {
        qCWarning(lcIpcClient) << "Failed to parse port from .comm file (corrupted content?)";
        return 0;
    }
    return port;
}
#endif

/**
 * The port is passed as a command-line argument by the server when launching the client.
 * The first connection is retried until it succeeds once.
 * @param port TCP port on which the server is listening.
 */
void IpcClient::connectToServer(const quint16 port) {
    _configuredPort = port;
    _initialConnectionAttemptCount = 0;
    attemptInitialConnection();
}

/**
 * Loads the pinned TLS certificate from the keychain.
 * @return true if the certificate was successfully loaded, false otherwise.
 */
bool IpcClient::loadPinnedCertificate() {
    if (!_pinnedCert.isNull()) {
        return true;
    }
    return TLSCertHelper::readServerCertificate(_pinnedCert);
}

/**
 * Loads the TLS client certificate and private key from the keychain.
 * @return true if both the certificate and key were successfully loaded, false otherwise.
 */
bool IpcClient::loadClientCertificate() {
    if (!_clientCert.isNull() && !_clientKey.isNull()) {
        return true;
    }
    if (!TLSCertHelper::readClientCertificate(_clientCert)) {
        return false;
    }
    if (!TLSCertHelper::readClientKey(_clientKey)) {
        _clientCert.clear();
        return false;
    }
    return true;
}


/**
 * Attempts to connect to the server. Called on the first attempt and on each retry timer tick.
 * No-op if a connection has already been established (@c _hasConnectedOnce).
 * In debug mode without a configured port, the port is resolved from the .comm file on every attempt because the server
 * may not have written it yet. Otherwise, the port was set once at startup via connectToServer(quint16).
 * Schedules a retry if the port is not yet available.
 */
void IpcClient::attemptInitialConnection() {
    if (_hasConnectedOnce) {
        return;
    }

    ++_initialConnectionAttemptCount;

#ifdef QT_DEBUG
    const quint16 port = _configuredPort > 0 ? _configuredPort : readPortFromCommFile();
#else
    const quint16 port = _configuredPort;
#endif

    if (port == 0) {
        scheduleInitialConnectionRetry("Server port is not available yet");
        return;
    }

    if (_initialConnectionAttemptCount == 1 || _initialConnectionAttemptCount % initialConnectionLogEveryAttempts == 0) {
        qCInfo(lcIpcClient) << "Attempting initial IPC connection on port" << port << "- attempt"
                            << _initialConnectionAttemptCount;
    }

    if (!loadPinnedCertificate()) {
        scheduleInitialConnectionRetry("Pinned certificate is not available yet");
        return;
    }

    if (!loadClientCertificate()) {
        scheduleInitialConnectionRetry("Client certificate is not available yet");
        return;
    }

    QSslConfiguration config = _socket->sslConfiguration();
    config.setCaCertificates({_pinnedCert});
    config.setLocalCertificate(_clientCert);
    config.setPrivateKey(_clientKey);
    _socket->setSslConfiguration(config);

    _socket->abort();
    _socket->connectToHostEncrypted(QStringLiteral("127.0.0.1"), port, QString::fromLatin1(localHostName));
}

/**
 * @param num Request number (see RequestNum enum in src/libcommon/comm.h)
 * @param params Request parameters
 * @param callback Optional callback invoked with the server response. If null, the response is silently discarded.
 * @note Any communication error (socket not connected, serialization failure, partial write) is considered fatal: the client
 * calls exit(EXIT_FAILURE).
 * @note Callbacks are invoked on the Qt event loop. If the callback captures a raw `this`, the caller must ensure the object
 * outlives the response. Use `QPointer<T>` to guard against dangling pointers when lifetime is uncertain.
 */
void IpcClient::sendRequest(const RequestNum num, const Poco::DynamicStruct &params, ResponseCallback callback) {
    if (!isConnected()) {
        qCCritical(lcIpcClient) << "Cannot send request, socket not in ConnectedState mode (state: " << _socket->state()
                                << ")"; // See qabstractsocket.h#SocketState
        SentryService::reportFatalAndExit(
                QStringLiteral("IPC send on disconnected socket"),
                QStringLiteral("RequestNum: %1 | socket state: %2").arg(toInt(num)).arg(toInt(_socket->state())));
    }
    const int32_t id = _nextId;
    ++_nextId;

    Poco::DynamicStruct ipcMessage;
    ipcMessage[msgType] = toInt(GuiJobType::Query);
    ipcMessage[msgRequestId] = id;
    ipcMessage[msgRequestNum] = toInt(num);

    if (const bool insertResult = ipcMessage.insert(msgRequestParams, params).second; !insertResult) {
        qCCritical(lcIpcClient) << "Failed to insert request parameters into message";
        SentryService::reportFatalAndExit(QStringLiteral("Failed to insert request params"),
                                          QStringLiteral("RequestNum: %1").arg(toInt(num)));
    }

    const std::string json = Poco::Dynamic::structToString(ipcMessage);
    const auto jsonSize = static_cast<qint64>(json.size());

    if (const qint64 writtenData = _socket->write(json.data(), jsonSize); writtenData != jsonSize) {
        if (writtenData < 0) {
            qCCritical(lcIpcClient) << "Failed to send request, error:" << _socket->errorString();
        } else {
            // Very unlikely: the kernel buffer is filled by an internal write to the fd; if the server is not reading in time,
            // another issue is probably occurring on its side.
            qCCritical(lcIpcClient) << "Partial write detected, expected:" << jsonSize << "written:" << writtenData;
        }
        SentryService::reportFatalAndExit(QStringLiteral("Failed to send IPC request"),
                                          QStringLiteral("RequestNum: %1 | expected bytes: %2 | written bytes: %3")
                                                  .arg(toInt(num))
                                                  .arg(jsonSize)
                                                  .arg(writtenData));
    }

    if (callback) {
        _pendingCallbacks[id] = std::move(callback);
    }
    PendingRequest &pendingRequest = _pendingRequests[id];
    pendingRequest.sentAtMs = _requestClock.elapsed();
    if (!Logger::instance()->extendedLog()) {
        // The extended logs may be turned on before the response, at startup once the parameters are loaded.
        pendingRequest.unloggedParams = std::make_shared<const Poco::DynamicStruct>(params);
    }

    qCDebug(lcIpcClient).noquote() << "Request sent | RequestNum:" << num << "/ id:" << id << payloadLogField("params", params);
}

/** Forwards the socket connected() signal and notifies upper layers. */
void IpcClient::onConnected() {
    if (!_hasConnectedOnce) {
        qCInfo(lcIpcClient) << "Initial IPC connection established after" << _initialConnectionAttemptCount << "attempt(s)";
    }

    _hasConnectedOnce = true;
    _initialConnectionRetryTimer.stop();
    emit connected();
}

/**
 * Handles socket disconnection.
 * Before the first successful connection: schedules a reconnection retry (server may not be ready yet).
 * During a shutdown (see expectDisconnection()): the expected end of the session, only disconnected() is emitted.
 * Otherwise: considered fatal — emits disconnected() and calls exit(EXIT_FAILURE).
 */
void IpcClient::onDisconnected() {
    if (!_hasConnectedOnce) {
        scheduleInitialConnectionRetry("Socket disconnected before the first successful connection");
        return;
    }

    if (_disconnectionExpected) {
        qCInfo(lcIpcClient) << "Socket closed by the server during shutdown";
        emit disconnected();
        return;
    }

    qCWarning(lcIpcClient) << "Socket disconnected";
    emit disconnected();
    SentryService::reportFatalAndExit("IPC disconnected after connection", "Socket disconnected after initial connection.");
}

/**
 * Handles socket errors.
 * Before the first successful connection: schedules a retry (e.g. server not started yet, port not bound).
 * During a shutdown (see expectDisconnection()): the server closing the TLS session surfaces as
 * RemoteHostClosedError, which is the awaited outcome and not an error.
 * Otherwise: considered fatal — logs the error and calls exit(EXIT_FAILURE).
 * @param socketError The socket error code (see QAbstractSocket::SocketError).
 */
void IpcClient::onErrorOccurred(const QAbstractSocket::SocketError socketError) {
    if (!_hasConnectedOnce) {
        scheduleInitialConnectionRetry(QString("Socket error %1 - %2").arg(toInt(socketError)).arg(_socket->errorString()));
        return;
    }

    if (_disconnectionExpected) {
        // The server closing the TLS session surfaces as RemoteHostClosedError twice, once for the TLS layer and once for
        // the underlying socket. onDisconnected() already traces the closure, only an unexpected error is worth a line.
        if (socketError != QAbstractSocket::RemoteHostClosedError) {
            qCWarning(lcIpcClient) << "Socket error while waiting for the server to close:" << socketError << "-"
                                   << _socket->errorString();
        }
        return;
    }

    qCCritical(lcIpcClient) << "Socket error:" << socketError << "-" << _socket->errorString();
    qCCritical(lcIpcClient) << "This error is considered fatal, exiting.";
    SentryService::reportFatalAndExit(QStringLiteral("Fatal IPC socket error"),
                                      QStringLiteral("socketError: %1 | %2").arg(toInt(socketError)).arg(_socket->errorString()));
}

/** Appends incoming bytes to the read buffer and triggers message extraction with IpcClient::processBuffer. */
void IpcClient::onReadyRead() {
    {
        const QByteArray bytes = _socket->readAll();
        (void) _readBuffer.append(bytes.constData(), static_cast<size_t>(bytes.size()));
    }
    processBuffer();

    // Keep incomplete messages intact. Release a large buffer only after the parsing temporaries have been destroyed.
    if (_readBuffer.empty() && _readBuffer.capacity() >= largeReadBufferCapacity) {
        std::string().swap(_readBuffer);
        // JSON parsing can leave many freed allocations in glibc's heap even after the read buffer is released.
        (void) malloc_trim(0);
    }
}


/**
 * Logs SSL/TLS errors reported by the socket.
 *
 * @param errors The list of SSL/TLS errors to log.
 */
void IpcClient::onSslErrors(const QList<QSslError> &errors) {
    _pinnedCert.clear();
    _clientCert.clear();
    _clientKey.clear();
    for (const QSslError &error: errors) {
        qCWarning(lcIpcClient) << "SSL/TLS error :" << error.errorString();
    }
}

/**
 * Schedules a retry of the initial connection after @c initialConnectionRetryDelayMs milliseconds.
 * No-op if a connection has already been established or a retry is already pending.
 * Logging is throttled: logged at Info on the first attempt, then at Warning every @c initialConnectionLogEveryAttempts attempts,
 * to avoid flooding the log during normal server startup delays.
 * @param reason Human-readable explanation of why the retry is needed, included in the log message.
 */
void IpcClient::scheduleInitialConnectionRetry(const QString &reason) {
    if (_hasConnectedOnce || _initialConnectionRetryTimer.isActive()) {
        return;
    }

    if (_initialConnectionAttemptCount == 1) {
        qCInfo(lcIpcClient) << "Initial IPC connection not ready yet:" << reason << "- retrying in"
                            << initialConnectionRetryDelayMs << "ms";
    } else if (_initialConnectionAttemptCount % initialConnectionLogEveryAttempts == 0) {
        qCWarning(lcIpcClient) << "Initial connection still unavailable after" << _initialConnectionAttemptCount
                               << "attempts:" << reason << "- retrying in" << initialConnectionRetryDelayMs << "ms";
    }

    _initialConnectionRetryTimer.start(initialConnectionRetryDelayMs);
}

/**
 * Handles a query response (`type:1`) after generic message parsing.
 *
 * Validates the response-specific fields (`code`, `cause`), rebuilds the
 * corresponding `ExitInfo`, then resolves the pending callback identified by
 * @p id. The callback is removed from `_pendingCallbacks` before invocation so
 * it is always cleaned up, even if the user code throws.
 *
 * @param ipcMessage Fully parsed IPC message envelope.
 * @param id         Request identifier used to correlate the response.
 */
void IpcClient::handleResponseMessage(const Poco::DynamicStruct &ipcMessage, const int32_t id) {
    if (!ipcMessage.contains(msgResponseCode) || !ipcMessage.contains(msgResponseCause)) {
        qCCritical(lcIpcClient) << "Response missing code/cause fields for id:" << id;
        SentryService::reportFatalAndExit(QStringLiteral("Response missing code/cause fields"), QStringLiteral("id: %1").arg(id));
    }

    auto requestNum = RequestNum::Unknown;
    CommonUtility::readValueFromStruct(ipcMessage, msgRequestNum, requestNum);

    if (!ipcMessage[msgRequestParams].isStruct()) {
        qCCritical(lcIpcClient) << "params field is not a JSON object for id:" << id;
        SentryService::reportFatalAndExit(QStringLiteral("Response params not a JSON object"), QStringLiteral("id: %1").arg(id));
    }
    const Poco::DynamicStruct params = ipcMessage[msgRequestParams].extract<Poco::DynamicStruct>();

    auto exitCode = ExitCode::Unknown;
    CommonUtility::readValueFromStruct(ipcMessage, msgResponseCode, exitCode);

    auto exitCause = ExitCause::Unknown;
    CommonUtility::readValueFromStruct(ipcMessage, msgResponseCause, exitCause);
    const ExitInfo exitInfo(exitCode, exitCause);

    // -1 when the request was not sent by this client session.
    const bool requestKnown = _pendingRequests.contains(id);
    const PendingRequest pendingRequest = _pendingRequests.take(id);
    const qint64 durationMs = requestKnown ? _requestClock.elapsed() - pendingRequest.sentAtMs : -1;
    const QString requestParamsField =
            pendingRequest.unloggedParams ? payloadLogField("request params", *pendingRequest.unloggedParams) : QString();
    qCDebug(lcIpcClient).noquote() << "Response received | RequestNum:" << requestNum << "/ id:" << id
                                   << "/ ExitInfo:" << exitInfo << "/ duration (ms):" << durationMs << requestParamsField
                                   << payloadLogField("params", params);
    if (const auto it = _pendingCallbacks.find(id); it != _pendingCallbacks.end()) {
        const auto callback = std::move(it.value());
        (void) _pendingCallbacks.erase(it);

        try {
            callback(exitInfo, params);
        } catch (const std::exception &e) {
            qCCritical(lcIpcClient) << "Exception in response callback for request id:" << id << "(RequestNum:" << requestNum
                                    << ") -" << e.what();
            SentryService::reportError(QStringLiteral("Exception in IPC response callback"),
                                       QStringLiteral("RequestNum: %1 | id: %2 | exception: %3")
                                               .arg(toInt(requestNum))
                                               .arg(id)
                                               .arg(QString::fromUtf8(e.what())));
        } catch (...) {
            qCCritical(lcIpcClient) << "Unknown exception in response callback for request id:" << id
                                    << "(RequestNum:" << requestNum << ")";
            SentryService::reportError(
                    QStringLiteral("Exception in IPC response callback"),
                    QStringLiteral("RequestNum: %1 | id: %2 | unknown exception").arg(toInt(requestNum)).arg(id));
        }
    } else {
        qCWarning(lcIpcClient) << "Received response without pending callback | RequestNum:" << requestNum << "/ id:" << id;
    }
}

/**
 * Handles a server-initiated signal (`type:2`) after generic message parsing.
 *
 * Extracts the `SignalNum` from the shared message envelope and forwards the
 * payload and server-assigned ordering id to the internal signal sequencer.
 *
 * @param ipcMessage Fully parsed IPC message envelope.
 * @param id         Signal identifier assigned by the server.
 */
void IpcClient::handleServerSignal(const Poco::DynamicStruct &ipcMessage, const int32_t id) {
    auto num = SignalNum::Unknown;
    CommonUtility::readValueFromStruct(ipcMessage, msgRequestNum, num);

    if (!ipcMessage[msgRequestParams].isStruct()) {
        qCCritical(lcIpcClient) << "params field is not a JSON object for signal id:" << id;
        SentryService::reportFatalAndExit(QStringLiteral("Signal params not a JSON object"), QStringLiteral("id: %1").arg(id));
    }
    const Poco::DynamicStruct params = ipcMessage[msgRequestParams].extract<Poco::DynamicStruct>();

    qCDebug(lcIpcClient).noquote() << "Server signal received from IPC | SignalNum:" << num << "/ id:" << id
                                   << payloadLogField("params", params);
    _serverSignalSequencer.enqueue(id, num, params);
}
/**
 * Process the buffer to extract complete JSON messages and route each one.
 * - type: GuiJobType::Query (1)  -> response to a pending request: invoke its stored callback and remove it.
 * - type: GuiJobType::Signal (2) -> server-initiated signal: emit serverSignalReceived().
 *
 * Each message is expected to be a JSON object:
 * { "type": int, "id": int, "num": int, "params": object }
 *
 * @note Any parsing or deserialization error is considered fatal: the client calls exit(EXIT_FAILURE).
 */
void IpcClient::processBuffer() {
    std::string raw;
    while (extractNextMessage(_readBuffer, raw)) {
        try {
            const Poco::DynamicStruct ipcMessage = CommJson::parseObject(raw);

            if (!ipcMessage.contains(msgType) || !ipcMessage.contains(msgRequestId) || !ipcMessage.contains(msgRequestNum) ||
                !ipcMessage.contains(msgRequestParams)) {
                qCCritical(lcIpcClient) << "Received malformed message, missing required fields";
                SentryService::reportFatalAndExit("Malformed IPC message", "Missing required envelope fields.");
            }

            auto type = GuiJobType::Unknown;
            CommonUtility::readValueFromStruct(ipcMessage, msgType, type);

            int32_t id = 0;
            CommonUtility::readValueFromStruct(ipcMessage, msgRequestId, id);

            switch (type) {
                case GuiJobType::Query: {
                    handleResponseMessage(ipcMessage, id);
                    break;
                }
                case GuiJobType::Signal: {
                    handleServerSignal(ipcMessage, id);
                    break;
                }
                default:
                    qCCritical(lcIpcClient) << "Received message with unknown type:" << type;
                    SentryService::reportFatalAndExit(QStringLiteral("Unknown IPC message type"),
                                                      QStringLiteral("type: %1").arg(toInt(type)));
            }
        } catch (const Poco::Exception &e) {
            qCCritical(lcIpcClient) << "Poco exception while processing message:" << e.what();
            SentryService::reportFatalAndExit("Poco exception processing IPC message", e.what());
        } catch (const std::exception &e) {
            qCCritical(lcIpcClient) << "Std Exception while processing message:" << e.what();
            SentryService::reportFatalAndExit("Std exception processing IPC message", e.what());
        }
    }
}

/**
 * Extract the first complete JSON message from the buffer.
 * Here, we can count the brackets because every string is base64 encoded so it cannot contain brackets, and there are no escape
 * characters in the JSON messages.
 * @param buffer The buffer containing one or more JSON messages. Each message is expected to be a JSON object starting with '{'
 * and ending with the matching '}'.
 * @param outMessage The extracted JSON message, if a complete message is found at the beginning of the buffer. The message is
 * removed from the buffer.
 * @return true if a complete message was successfully extracted and removed from the buffer, false if the buffer is empty or does
 * not yet contain a complete JSON object.
 * @note Malformed input (buffer not starting with '{', or too many nested objects) is considered fatal: the client calls
 * exit(EXIT_FAILURE).
 */
bool IpcClient::extractNextMessage(std::string &buffer, std::string &outMessage) {
    if (buffer.empty()) {
        return false;
    }

    if (buffer[0] != '{') {
        qCCritical(lcIpcClient) << "Invalid message format: buffer does not start with '{'";
        SentryService::reportFatalAndExit("Invalid IPC framing", "Buffer does not start with '{'.");
    }

    uint8_t balance = 1;
    for (size_t i = 1; i < buffer.size(); ++i) {
        if (buffer[i] == '{') {
            if (balance ==
                std::numeric_limits<decltype(balance)>::max()) { // Avoid overflow of balance variable, which would cause
                                                                 // incorrect parsing and potential security issues
                qCCritical(lcIpcClient) << "Invalid message format: too many nested objects";
                SentryService::reportFatalAndExit("Invalid IPC framing", "Too many nested objects.");
            }
            ++balance;
        } else if (buffer[i] == '}') {
            --balance;
            if (balance == 0) {
                (void) outMessage.assign(buffer, 0, i + 1);
                (void) buffer.erase(0, i + 1);
                return true;
            }
        }
    }

    return false;
}

} // namespace KDC
