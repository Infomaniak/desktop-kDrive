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

#include "communicationlayer/serversignalsequencer.h"
#include "libcommon/comm.h"
#include "libcommon/utility/types.h"

#include <cstdint>
#include <QElapsedTimer>
#include <QHash>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QString>
#include <QTimer>

#include <Poco/Dynamic/Struct.h>

#include <functional>
#include <memory>
#include <string>

namespace KDC {

class IpcClient : public QObject {
        Q_OBJECT

    public:
        using ResponseCallback = std::function<void(ExitInfo, const Poco::DynamicStruct &)>;

        explicit IpcClient(QObject *parent = nullptr);
        void connectToServer(quint16 port);
#ifdef QT_DEBUG
        void connectToServer();
#endif
        [[nodiscard]] bool isConnected() const { return _socket->state() == QAbstractSocket::ConnectedState; }
        void sendRequest(RequestNum num, const Poco::DynamicStruct &params = {}, ResponseCallback callback = nullptr);

        /**
         * Declares that the server is about to close the connection as part of a shutdown.
         * Until then, losing the connection is fatal; afterwards it is the expected end of the session and only
         * disconnected() is emitted.
         */
        void expectDisconnection() { _disconnectionExpected = true; }

    signals:
        void connected();
        void disconnected();
        /**
         * Emitted when a server-initiated signal (type:2) has been received, parsed and restored to server-assigned order.
         * @param num    Signal number identifying the event (see SignalNum in comm.h)
         * @param params Deserialized JSON parameters associated with the signal
         */
        void serverSignalReceived(SignalNum num, const Poco::DynamicStruct &params);
        // Some server signals were lost, skipped after a timeout or dropped as stale: the state they carried must be reloaded.
        void serverSignalsLost();

    private slots:
        void attemptInitialConnection();
        void onConnected();
        void onDisconnected();
        void onErrorOccurred(QAbstractSocket::SocketError socketError);
        void onReadyRead();

    private:
        void handleResponseMessage(const Poco::DynamicStruct &ipcMessage, int32_t id);
        void handleServerSignal(const Poco::DynamicStruct &ipcMessage, int32_t id);
        void onSslErrors(const QList<QSslError> &errors);
        bool loadPinnedCertificate();
        bool loadClientCertificate();

        QSslSocket *_socket;
        QTimer _initialConnectionRetryTimer;
        ServerSignalSequencer _serverSignalSequencer;
        std::string _readBuffer;
        int32_t _nextId{0};
        QHash<int32_t, ResponseCallback> _pendingCallbacks;
        struct PendingRequest {
                qint64 sentAtMs{0}; // From `_requestClock`, to log the request duration.
                // Parameters of a request sent while the extended logs were off, written with its response if they are on.
                // Shared pointer: `Poco::DynamicStruct` has no noexcept move constructor.
                std::shared_ptr<const Poco::DynamicStruct> unloggedParams;
        };

        QElapsedTimer _requestClock;
        QHash<int32_t, PendingRequest> _pendingRequests;
        bool _hasConnectedOnce{false};
        bool _disconnectionExpected{false};
        uint32_t _initialConnectionAttemptCount{0};
        quint16 _configuredPort{0};
        QSslCertificate _pinnedCert;
        QSslCertificate _clientCert;
        QSslKey _clientKey;

#ifdef QT_DEBUG
        static quint16 readPortFromCommFile();
#endif
        void scheduleInitialConnectionRetry(const QString &reason);
        void processBuffer();
        static bool extractNextMessage(std::string &buffer, std::string &outMessage);
};

} // namespace KDC
