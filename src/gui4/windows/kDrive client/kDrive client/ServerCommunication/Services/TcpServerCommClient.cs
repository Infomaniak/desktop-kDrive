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


using Infomaniak.kDrive.ServerCommunication.Interfaces;
using Infomaniak.kDrive.ServerCommunication.JsonConverters;
using Infomaniak.kDrive.Types;
using System;
using System.Collections.Concurrent;
using System.Diagnostics;
using System.IO;
using System.Net.Security;
using System.Net.Sockets;
using System.Security.Cryptography.X509Certificates;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using static Infomaniak.kDrive.ServerCommunication.Interfaces.IServerCommClient;


namespace Infomaniak.kDrive.ServerCommunication.Services
{
    public class TcpServerCommClient : Interfaces.IServerCommClient
    {
        // Must match the server-side keychain key used to publish the TLS certificate (see comm.h: certKeychainKey).
        private const string _certKeychainKey = "kdrive_ipc_tls_cert";
        // Must match the server-side keychain keys used to publish the TLS client certificate and its private key
        // (see comm.h: clientCertKeychainKey / clientKeyKeychainKey). The server generates this pair, trusts the
        // certificate as a CA and requires the client to present it during the handshake.
        private const string _clientCertKeychainKey = "kdrive_ipc_tls_client_cert";
        private const string _clientKeyKeychainKey = "kdrive_ipc_tls_client_key";

        private readonly string _commPortFilePath = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "kDrive", ".comm");
        private readonly IKeychainStore _keychainStore;
        private SslStream? _stream;
        private readonly SemaphoreSlim _sendLock = new(1, 1);
        private int _requestIdCounter = 0;
        private readonly byte[] _receiveBuffer = new byte[65536]; // 64 Ko
        private readonly StringBuilder _inBuffer = new();
        private readonly Decoder _decoder = Encoding.Unicode.GetDecoder();
        private int _inBufferJsonBalance = 0;
        private int _inBufferJsonBalanceSeen = 0;
        private readonly JsonSerializerOptions _jsonOptions = new JsonSerializerOptions
        {
            PropertyNameCaseInsensitive = true,
            Converters = { new Base64StringJsonConverter() }
        };
        private readonly ConcurrentDictionary<long, TaskCompletionSource<CommData>> _pendingRequests = [];
        private bool _stopRequested = false;
        private Task? _pollingTask;
        private const string _host = "127.0.0.1";
        private int NextId
        {
            get
            {
                if (_requestIdCounter >= int.MaxValue - 1)
                {
                    Logger.LogInfo("Request ID counter overflow, resetting to 0.");
                    Interlocked.Exchange(ref _requestIdCounter, 0);
                }
                Interlocked.Increment(ref _requestIdCounter);
                return _requestIdCounter;
            }
        }

        public event EventHandler<SignalEventArgs> SignalReceived = delegate { };
        public event EventHandler<ConnectionLostArgs> ConnectionLost = delegate { };

        public TcpServerCommClient(IKeychainStore keychainStore)
        {
            _keychainStore = keychainStore;
        }

        ~TcpServerCommClient()
        {
            _stream?.Dispose();
            _stopRequested = true;
        }

        protected virtual int? GetServerPort()
        {
#if DEBUG
            try
            {
                int port = int.Parse(File.ReadAllText(_commPortFilePath).Trim());
                return port;
            }
            catch (FileNotFoundException)
            {
                Logger.LogInfo($".comm file not found at {_commPortFilePath}. The server may not be running.");
                return null;
            }
            catch (Exception ex)
            {
                Logger.LogError($"Failed to read server port from .comm file: {ex.Message}",
                    "TcpServerCommClient: Failed to read server port");
                return null;
            }
#else
            if (!TryParseServerPortFromArguments(Environment.GetCommandLineArgs(), out int port, out string errorMessage))
            {
                Logger.LogInfo( errorMessage);
                return null;
            }

            return port;
#endif
        }

        private static bool TryParseServerPortFromArguments(string[] arguments, out int port, out string errorMessage)
        {
            port = 0;

            if (arguments.Length < 2)
            {
                errorMessage = "No commPort provided";
                return false;
            }

            if (!int.TryParse(arguments[1], out port))
            {
                errorMessage = $"Invalid commPort provided: {arguments[1]}";
                return false;
            }

            errorMessage = string.Empty;
            return true;
        }

        private X509Certificate2? LoadServerCertificate()
        {
            string? pem = _keychainStore.ReadSecret(_certKeychainKey);
            if (string.IsNullOrEmpty(pem))
            {
                Logger.LogWarning("TLS certificate not found in keychain yet.");
                return null;
            }

            try
            {
                return X509Certificate2.CreateFromPem(pem);
            }
            catch (Exception ex)
            {
                Logger.LogError($"Failed to parse server TLS certificate from keychain: {ex.Message}",
                    "TcpServerCommClient: Failed to parse server TLS certificate");
                return null;
            }
        }

        private X509Certificate2? LoadClientCertificate()
        {
            string? certPem = _keychainStore.ReadSecret(_clientCertKeychainKey);
            string? keyPem = _keychainStore.ReadSecret(_clientKeyKeychainKey);
            if (string.IsNullOrEmpty(certPem) || string.IsNullOrEmpty(keyPem))
            {
                Logger.LogWarning("TLS client certificate/key not found in keychain yet.");
                return null;
            }

            return SecureSocketConnection.BuildClientCertificate(certPem, keyPem);
        }

        public async Task<bool> InitConnection(CancellationToken cancellationToken)
        {
            if (_pollingTask is not null)
            {
                Logger.LogError("Connection initialization attempted while polling task is already running.");
                return false;
            }

            if (_stopRequested || cancellationToken.IsCancellationRequested) return false;

            if (_stream is not null && _stream.IsAuthenticated)
                return true;

            int? port = GetServerPort();

            if (port is null)
            {
                Logger.LogInfo("Failed to get server port, starting a server and closing.");
                ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerUnreachable));
                return false;
            }

            try
            {
                X509Certificate2? serverCertificate = LoadServerCertificate();
                if (serverCertificate is null)
                {
                    ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerUnreachable));
                    return false;
                }

                X509Certificate2? clientCertificate = LoadClientCertificate();
                if (clientCertificate is null)
                {
                    serverCertificate.Dispose();
                    ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerUnreachable));
                    return false;
                }

                Logger.LogInfo($"Attempting to connect to {_host}:{port}");
                DisposeConnection();
                using (serverCertificate)
                using (clientCertificate)
                {
                    _stream = await SecureSocketConnection.ConnectAsync(_host, port.Value, serverCertificate, clientCertificate, cancellationToken).ConfigureAwait(false);
                }
                Logger.LogInfo("Connected to server over TLS.");
                _pollingTask = Task.Run(PollingLoop);
                return true;
            }
            catch (OperationCanceledException)
            {
                Logger.LogInfo("Connection initialization was canceled.");

            }
            catch (Exception ex) when (ex is SocketException or System.Security.Authentication.AuthenticationException or IOException)
            {
                Logger.LogWarning($"Connection failed: {ex.Message}",
                    "TcpServerCommClient: Connection failed");

            }
            ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerUnreachable));
            return false;
        }

        private void DisposeConnection()
        {
            _stream?.Dispose();
            _stream = null;
        }

        private async Task PollingLoop()
        {
            if (_stream is null)
            {
                Logger.LogWarning("Unable to read: stream is not connected.");
                return;
            }

            while (!_stopRequested && _stream.IsAuthenticated)
            {
                try
                {
                    int bytesRead = await _stream.ReadAsync(_receiveBuffer).ConfigureAwait(false);
                    if (bytesRead == 0)
                    {
                        Logger.LogWarning("Server has closed the connection.");
                        DisposeConnection();
                        ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerDisconnected));
                        return;
                    }

                    int charCount = _decoder.GetCharCount(_receiveBuffer, 0, bytesRead, flush: false);
                    char[] chars = new char[charCount];
                    _decoder.GetChars(_receiveBuffer, 0, bytesRead, chars, 0, flush: false);
                    _inBuffer.Append(chars, 0, charCount);

                    await OnDataReceived().ConfigureAwait(false);

                }
                catch (SocketException ex)
                {
                    Logger.LogError($"Socket poll error: {ex.Message}",
                        "TcpServerCommClient: Socket polling failed");
                    DisposeConnection();
                    ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerDisconnected));
                    return;
                }
                catch (IOException ex)
                {
                    Logger.LogError($"I/O poll error: {ex.Message}",
                        "TcpServerCommClient: I/O polling failed");
                    DisposeConnection();
                    ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerDisconnected));
                    return;
                }
                catch (Exception ex)
                {
                    Logger.LogError($"Error processing incoming message: {ex.Message}",
                        "TcpServerCommClient: Failed to process incoming message");
                    // Continue the loop to keep the connection alive, unless it's a critical error
                }
            }
        }

        public async Task<CommData> SendRequestAsync(RequestNum requestNum, JsonObject parameters, CancellationToken cancellationToken = default)
        {
            long requestId = NextId;
            try
            {
                // Wait asynchronously until the client is connected
                const int softWaitTimeMs = 30000; // Log every 30s
                var lastLogTime = Stopwatch.StartNew();
                while (_stream is null)
                {
                    cancellationToken.ThrowIfCancellationRequested();

                    if (lastLogTime.ElapsedMilliseconds > softWaitTimeMs)
                    {
                        Logger.LogWarning("Client not connected, waiting to send request...");
                        lastLogTime.Restart();
                    }
                    await Task.Delay(100, cancellationToken).ConfigureAwait(false);
                }

                var replySource = new TaskCompletionSource<CommData>(
                    TaskCreationOptions.RunContinuationsAsynchronously);
                _pendingRequests[requestId] = replySource;

                // Create the JSON object
                var requestObj = new JsonObject
                {
                    ["type"] = (int)CommMessageType.Request,
                    ["id"] = requestId,
                    ["num"] = (int)requestNum,
                    ["params"] = parameters.Deserialize<JsonNode>()
                };

                // Convert to JSON
                string jsonString = JsonSerializer.Serialize(requestObj);
                byte[] jsonBytes = Encoding.Unicode.GetBytes(jsonString);
                await _sendLock.WaitAsync(cancellationToken).ConfigureAwait(false);
                try
                {
                    cancellationToken.ThrowIfCancellationRequested();
                    // Cancellation after TLS encryption can discard a record and desynchronize the connection.
                    // Keep transport writes independent of request cancellation.
                    await _stream!.WriteAsync(jsonBytes).ConfigureAwait(false);
                    await _stream.FlushAsync().ConfigureAwait(false);
                }
                finally
                {
                    _sendLock.Release();
                }
                Logger.LogInfo($"Sent request: {jsonString}");
                cancellationToken.ThrowIfCancellationRequested();
                CommData reply = await WaitForReplyAsync(requestId, replySource, cancellationToken).ConfigureAwait(false);
                if (reply.RequestNum == RequestNum.Unknown)
                {
                    Logger.LogDebug("Request not implemented server-side");
                }
                return reply;
            }
            catch (OperationCanceledException)
            {
                Logger.LogInfo("Request operation was canceled.");
                if (_pendingRequests.TryRemove(requestId, out var tcs))
                    tcs.SetResult(new CommData());
                return new CommData();
            }
            catch (Exception ex)
            {
                if (_pendingRequests.TryRemove(requestId, out var tcs))
                    tcs.SetResult(new CommData());
                ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerDisconnected));
                Logger.LogError($"Socket write error: {ex.Message}",
                    "TcpServerCommClient: Socket write failed");
                return new CommData();
            }
        }
        private Task<CommData> WaitForReplyAsync(long requestId, TaskCompletionSource<CommData> tcs, CancellationToken ct = default)
        {
            // Tie cancellation to the task
            if (ct.CanBeCanceled)
            {
                ct.Register(() =>
                {
                    if (_pendingRequests.TryRemove(requestId, out var pending))
                        pending.TrySetCanceled(ct);
                });
            }

            return tcs.Task;
        }

        private bool CheckBufferConsistency()
        {
            if (_inBuffer.Length == 0)
                return true;
            if (_inBuffer[0] != '{')
            {
                Logger.LogError("Invalid message format: does not start with '{'.");
                return false;
            }
            return true;
        }

        private async Task OnDataReceived()
        {
            int jsonEndIndex = -1;

            while (_inBuffer.Length > 0)
            {
                if (!CheckBufferConsistency())
                {
                    ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerDisconnected));
                    return;
                }

                // Read the JSON message

                UpdateJsonBalance(_inBuffer, ref _inBufferJsonBalanceSeen, ref _inBufferJsonBalance, ref jsonEndIndex);

                if (jsonEndIndex == -1)
                {
                    Logger.LogExtended("Incomplete JSON message, waiting for more data.");
                    return;
                }

                ReadOnlySpan<char> jsonSpan = _inBuffer.ToString(0, jsonEndIndex + 1);
                if (!jsonSpan.EndsWith("}"))
                {
                    Logger.LogError("Unexpected end character");
                    ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerDisconnected));
                    return;
                }

                _inBuffer.Remove(0, jsonEndIndex + 1);
                _inBufferJsonBalanceSeen = 0;

                // Parse JSON
                var messageObj = JsonSerializer.Deserialize<CommData>(jsonSpan, _jsonOptions);
                if (messageObj is null)
                {
                    Logger.LogError("Invalid message format.");
                    ConnectionLost?.Invoke(this, new ConnectionLostArgs(ConnectionLostArgs.ConnectionLostReason.ServerDisconnected));
                    return;
                }

                HandleServerMessageAsync(messageObj);
            }
        }

        private static void UpdateJsonBalance(StringBuilder sb, ref int seenIndex, ref int balance, ref int jsonEndIndex)
        {
            jsonEndIndex = -1;
            for (int i = seenIndex; i < sb.Length; i++)
            {
                char c = sb[i];
                if (c == '{') balance++;
                else if (c == '}')
                {
                    balance--;
                    if (balance == 0)
                    {
                        jsonEndIndex = i;
                        seenIndex = i;
                        break;
                    }
                }
            }
            seenIndex = sb.Length;
        }

        private void HandleServerMessageAsync(CommData data)
        {
            Logger.LogInfo($"Message type: {data.Type}, id: {data.Id}, num: {data.Num}");
            switch (data.Type)
            {
                case CommMessageType.Request:
                    Logger.LogInfo($"Received a reply for id {data.Id}");
                    if (_pendingRequests.TryRemove(data.Id, out var tcs))
                    {
                        tcs.TrySetResult(data);
                    }
                    else
                    {
                        Logger.LogWarning($"Received reply for unknown request ID {data.Id}",
                            "TcpServerCommClient: Reply received for unknown request");
                    }
                    break;
                case CommMessageType.Signal:
                    // Signal
                    SignalNum signalNum = (SignalNum)data.Num;
                    RaiseSignal(signalNum, data.Params ?? []);
                    break;
                default:
                    Logger.LogWarning($"Unknown message type: {data.Type}",
                        "TcpServerCommClient: Unknown message type");
                    break;
            }
        }

        protected void RaiseSignal(SignalNum signalNum, JsonObject parameters)
        {
            SignalReceived?.Invoke(this, new SignalEventArgs(signalNum, parameters));
        }
    }
}
