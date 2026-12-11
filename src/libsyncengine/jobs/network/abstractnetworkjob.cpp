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

#include "abstractnetworkjob.h"

#include "jobs/network/networkjobsparams.h"
#include "jobs/syncjob.h"
#include "libcommon/utility/utility.h"
#include "libcommonserver/utility/utility.h"
#include "libcommonserver/utility/jsonparserutility.h"
#include "libcommonserver/utility/certificateblocklist.h"
#include "libcommonserver/utility/truststorehelper.h"
#include "libparms/db/parmsdb.h"
#include "utility/timerutility.h"

#include <log4cplus/loggingmacros.h>

#include <Poco/Net/HTTPResponse.h>
#include <Poco/URI.h>
#include <Poco/DOM/DOMParser.h>
#include <Poco/DOM/AutoPtr.h>
#include <Poco/SharedPtr.h>
#include <Poco/Error.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <Poco/JSON/Parser.h>
#include <Poco/Net/HTTPRequest.h>
#include "kDrive_API/upload/upload_session/uploadsessionchunkjob.h"
#include "kDrive_API/upload/uploadjob.h"

#define BUF_SIZE 1024

#define MAX_TRIALS 5

namespace KDC {

const std::string rateLimitHeaderReset = "X-RateLimit-Reset"; // Timestamp (in seconds since epoch)
const std::string rateLimitHeaderDelay = "Retry-After"; // Delay (in seconds)
const int64_t sleepDurationThreshold = 60000; // 60'000 ms -> 1 min

const std::string AbstractNetworkJob::_userAgent = KDC::CommonUtility::userAgentString();
Poco::Net::Context::Ptr AbstractNetworkJob::_context = nullptr;
std::mutex AbstractNetworkJob::_contextMutex;
AbstractNetworkJob::TimeoutHelper AbstractNetworkJob::_timeoutHelper;

AbstractNetworkJob::AbstractNetworkJob() :
    _requestUuid(CommonUtility::generateUUID()) {
    const std::scoped_lock lock(_contextMutex);
    if (!_context) {
        for (int trials = 1; trials <= std::min(_trials, MAX_TRIALS); trials++) {
            try {
                // VERIFY_STRICT enables peer certificate verification.
                // loadDefaultCAs is false because the bundled OpenSSL build does not ship a CA
                // bundle; instead we load the platform-native trust store below.
                _context = new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", "", "",
                                                  Poco::Net::Context::VERIFY_STRICT, 9, false);
                _context->requireMinimumProtocol(Poco::Net::Context::PROTO_TLSV1_2);

                // Installed first so that it stays active even if loading the system CAs fails.
                CertificateBlocklist::install(_context->sslContext());

                // Load the platform-native trust store (macOS keychain / Windows cert store /
                // Linux ca-certificates) into the underlying OpenSSL SSL_CTX.
                if (TrustStoreHelper::loadSystemCAs(_context->sslContext())) {
                    break;
                }
                LOG_ERROR(_logger, "Failed to load system CAs, peer verification may fail");
            } catch (Poco::Exception const &e) {
                if (trials < _trials) {
                    LOG_INFO(_logger, "Error in Poco::Net::Context constructor: " << errorText(e) << ", retrying...");
                    continue;
                } else {
                    LOG_INFO(_logger, "Error in Poco::Net::Context constructor: " << errorText(e));
                    throw std::runtime_error(errorText(e).c_str());
                }
            } catch (const std::exception &e) {
                if (trials < _trials) {
                    LOG_INFO(_logger, "Unknown error in Poco::Net::Context constructor: " << errorText(e) << ", retrying...");
                } else {
                    LOG_ERROR(_logger, "Unknown error in Poco::Net::Context constructor: " << errorText(e));
                    throw std::runtime_error(errorText(e).c_str());
                }
            }
        }
    }
}

AbstractNetworkJob::~AbstractNetworkJob() {
    clearSession();
}

bool AbstractNetworkJob::isManagedError(const ExitInfo exitInfo) noexcept {
    static const std::set managedExitCauses = {
            ExitCause::InvalidName, ExitCause::ApiErr,        ExitCause::FileTooBig, ExitCause::NotFound,
            ExitCause::FileLocked,  ExitCause::QuotaExceeded, ExitCause::FileExists, ExitCause::ShareLinkAlreadyExists,
            ExitCause::Http5xx};

    switch (exitInfo.code()) {
        case ExitCode::BackError:
            return managedExitCauses.contains(exitInfo.cause());
        case ExitCode::NetworkError:
            return exitInfo.cause() == ExitCause::NetworkTimeout;
        case ExitCode::InvalidSync:
            return exitInfo.cause() == ExitCause::SyncDirAccessError;
        case ExitCode::UpdateRequired:
            return true;
        default:
            return false;
    }
}

void AbstractNetworkJob::logRequestInfo(const Poco::Net::HTTPRequest &req) {
    if (!isExtendedLog()) { // If not in extended mode, log only the request ID.
        LOG_DEBUG(_logger, "X-Request-ID: " << _requestUuid);
        return;
    }

    LOG_DEBUG(_logger, "*** Request headers: ***");

    for (const auto &[headerKey, headerValue]: req) {
        if (headerKey == "Authorization") {
            LOG_DEBUG(_logger, "Authorization: Bearer ???");
            continue;
        }
        if (headerKey == "User-Agent") {
            // The user-agent could contain special characters
            LOGW_DEBUG(_logger, L"User-Agent: " << KDC::CommonUtility::s2ws(_userAgent));
            continue;
        }
        LOG_DEBUG(_logger, headerKey << ": " << headerValue);
    }

    if (contentType() != mimeTypeJson || _data.empty()) return; // Log the body only for JSON MIME type

    LOG_DEBUG(_logger, "*** Body: ***");
    LOGW_DEBUG(_logger, KDC::CommonUtility::s2ws(_data));
}

void AbstractNetworkJob::logReplyInfo() {
    if (!isExtendedLog() || httpResponse().empty()) return;

    LOG_DEBUG(_logger, "*** Reply headers: ***");

    Poco::Net::NameValueCollection nvc(httpResponse());
    for (auto it = nvc.begin(); it != nvc.end(); ++it) {
        LOG_DEBUG(_logger, it->first << ": " << it->second);
    }
}

int64_t AbstractNetworkJob::extractWaitingTime() {
    int64_t waitingTime = -1;
    if (httpResponse().has(rateLimitHeaderDelay)) {
        try {
            waitingTime = std::stoll(httpResponse().get(rateLimitHeaderDelay));
        } catch (std::exception const &e) {
            LOG_WARN(_logger, "Failed to extract int value from header " << rateLimitHeaderDelay << " : " << e.what());
        }
    } else if (httpResponse().has(rateLimitHeaderReset)) {
        try {
            int64_t timestamp = 0;
            timestamp = std::stoll(httpResponse().get(rateLimitHeaderReset));
            const auto now =
                    std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
            waitingTime = timestamp - now.count();
        } catch (std::exception const &e) {
            LOG_WARN(_logger, "Failed to extract int value from header " << rateLimitHeaderReset << " : " << e.what());
        }
    }

    if (waitingTime > 0) {
        return (waitingTime + CommonUtility::generateRandomNumber(1, 15)) * 1000; // Add a random delay between 1 and 15sec
    }
    return -1;
}

ExitInfo AbstractNetworkJob::runJob() noexcept {
    std::string url = getUrl();
    if (url.empty()) {
        LOG_WARN(_logger, "URL is not set");
        return {};
    }

    assert(!_httpMethod.empty());

    Poco::URI uri;
    ExitInfo outputExitInfo = ExitCode::Ok;
    _trials = _defaultTrials;
    for (int trials = 1; trials <= std::min(_trials, MAX_TRIALS); trials++) {
        outputExitInfo = ExitCode::Ok;

        if (trials > 1) {
            Utility::msleep(_sleepDuration);
        }

        uri = Poco::URI(url);

        outputExitInfo = createSession(uri);
        if (!outputExitInfo) {
            LOG_WARN(_logger, "Failed to create session for job " << jobId() << " " << uri.toString());
            break;
        }

        try {
            outputExitInfo = canRun();
            if (!outputExitInfo) {
                return outputExitInfo;
            }
        } catch (Poco::Exception const &e) {
            LOG_INFO(_logger, "Error with request " << jobId() << " " << uri.toString() << " : " << errorText(e));
            outputExitInfo = ExitCode::NetworkError;
            break;
        }

        outputExitInfo = setData();
        if (!outputExitInfo) { // Must be called before setQueryParameters
            LOG_WARN(_logger, "Job " << jobId() << " is cancelled " << outputExitInfo);
            break;
        }

        setQueryParameters(uri);

        // Send request
        auto sendChrono = std::chrono::steady_clock::now();
        try {
            outputExitInfo = sendRequest(uri);
        } catch (const std::exception &e) {
            LOG_WARN(_logger, "Error in sendRequest " << jobId() << " : " << errorText(e));
            outputExitInfo = ExitCode::NetworkError;
        }

        if (!outputExitInfo) {
            if (isAborted()) {
                LOG_INFO(_logger, "Request " << jobId() << " " << uri.toString() << " aborted");
                outputExitInfo = ExitCode::Ok;
                break;
            }

            if (outputExitInfo.code() == ExitCode::NetworkError && outputExitInfo.cause() == ExitCause::SocketsDefuncted) {
                break;
            }

            if (trials < _trials) {
                LOG_INFO(_logger, "Error with request " << jobId() << " " << uri.toString() << ", retrying...");
                continue;
            }

            LOG_INFO(_logger, "Error with request " << jobId() << " " << uri.toString());
            break;
        }

        // Receive response
        try {
            outputExitInfo = receiveResponse(uri);
        } catch (const std::exception &e) {
            LOG_WARN(_logger, "Error in receiveResponse " << jobId() << " : " << errorText(e));
            outputExitInfo = ExitCode::NetworkError;
        }

        if (!outputExitInfo) {
            if (isAborted()) {
                LOG_INFO(_logger, "Request " << jobId() << " " << uri.toString() << " aborted");
                outputExitInfo = ExitCode::Ok;
                break;
            }

            if (outputExitInfo.code() == ExitCode::RateLimited) {
                if (_sleepDuration < sleepDurationThreshold) {
                    // The waiting time is short enough, wait and retry to send the request
                    continue;
                }
                // Waiting time is too long, pause the sync
                break;
            }

            // Attempt to detect network timeout
            auto errChrono = std::chrono::steady_clock::now();
            std::chrono::duration<double> requestDuration = errChrono - sendChrono;
            if (outputExitInfo.code() == ExitCode::NetworkError) {
                _timeoutHelper.add(requestDuration);
                if (_timeoutHelper.isTimeoutDetected()) {
                    LOG_WARN(_logger, "Network timeout detected - value=" << _timeoutHelper.value());
                    outputExitInfo.setCause(ExitCause::NetworkTimeout);
                }
            }

            if (trials < _trials) {
                LOG_INFO(_logger, "Error with request " << jobId() << " " << uri.toString() << ", retrying...");
                continue;
            }

            LOG_INFO(_logger, "Error with request " << jobId() << " " << uri.toString());
            break;
        }

        if (outputExitInfo.code() == ExitCode::TokenRefreshed) {
            _trials++; // Add one more chance
            continue;
        } else if (isManagedError(outputExitInfo)) {
            break;
        } else if (outputExitInfo.cause() != ExitCause::Unknown) {
            // A successful code carrying a meaningful cause (e.g. OperationCanceled when the hydration fetch a
            // download was feeding has been canceled): keep it. SyncPal::finalizeDirectDownload relies on the
            // cause to detect that a hydration did not complete; normalizing to a bare Ok made a canceled
            // download look like a success.
            break;
        } else {
            outputExitInfo = ExitCode::Ok;
            break;
        }
    }

    return outputExitInfo;
}

bool AbstractNetworkJob::hasHttpError(std::string *errorCode /*= nullptr*/) const {
    if (httpResponse().getStatus() != Poco::Net::HTTPResponse::HTTP_OK) {
        if (errorCode) *errorCode = std::to_string(httpResponse().getStatus());
        return true;
    }
    return false;
}

bool AbstractNetworkJob::hasErrorApi() const {
    if (hasHttpError()) return true;
    if (!_backError.isValidError()) return false;
    return true;
}

void AbstractNetworkJob::addRawHeader(const std::string &key, const std::string &value) {
    _rawHeaders.insert_or_assign(key, value);
}

void AbstractNetworkJob::abort() {
    LOG_DEBUG(_logger, "Aborting session for job " << jobId());

    SyncJob::abort();

    abortSession();
}

ExitInfo AbstractNetworkJob::createSession(const Poco::URI &uri) {
    const std::scoped_lock lock(_mutexSession);

    if (_session) {
        // Redirection case
        clearSession();
    }

    try {
        _session.reset(new Poco::Net::HTTPSClientSession(uri.getHost(), uri.getPort(), _context));
    } catch (Poco::Exception &e) {
        LOG_WARN(_logger,
                 "Failed to create HTTPS session for job " << jobId() << " (" << uri.toString() << "): " << errorText(e));
        return {ExitCode::NetworkError, ExitCause::Unknown};
    } catch (const std::exception &e) {
        LOG_WARN(_logger,
                 "Failed to create HTTPS session for job " << jobId() << " (" << uri.toString() << "): " << errorText(e));
        return {ExitCode::NetworkError, ExitCause::Unknown};
    }

    if (_customTimeout) {
        _session->setTimeout(Poco::Timespan(_customTimeout, 0));
    }

    // Set proxy params
    if (ParametersCache::instance()->parameters().proxyConfig().type() == ProxyType::HTTP) {
        _session->setProxy(ParametersCache::instance()->parameters().proxyConfig().hostName(),
                           static_cast<Poco::UInt16>(ParametersCache::instance()->parameters().proxyConfig().port()));
        if (ParametersCache::instance()->parameters().proxyConfig().needsAuth()) {
            _session->setProxyCredentials(ParametersCache::instance()->parameters().proxyConfig().user(),
                                          ParametersCache::instance()->parameters().proxyConfig().pwd());
        }
    }

    return ExitCode::Ok;
}

void AbstractNetworkJob::clearSession() {
    const std::scoped_lock lock(_mutexSession);

    if (_session) {
        try {
            if (_session->connected()) {
                _session->flushRequest();
                _session->reset();
            }
        } catch (Poco::Exception &e) {
            // Not an issue
            LOG_DEBUG(_logger, "Error in clearSession " << jobId() << " : " << errorText(e));
        }
    }
}

void AbstractNetworkJob::abortSession() {
    if (_session) {
        try {
            if (_session->connected()) {
                _session->abort();
            }
        } catch (Poco::Exception &e) {
            // Not an issue
            LOG_DEBUG(_logger, "Error in abortSession " << jobId() << " : " << errorText(e));
        }
    }
}

ExitInfo AbstractNetworkJob::sendRequest(const Poco::URI &uri) {
    std::string path(uri.getPathAndQuery());
    if (path.empty()) {
        path = "/";
    }

    LOG_DEBUG(_logger, "Sending " << _httpMethod << " request " << jobId() << " : " << uri.toString());

    Poco::Net::HTTPRequest req(_httpMethod, path, Poco::Net::HTTPMessage::HTTP_1_1);

    // Set headers
    setHeaders(req);

    if (!_data.empty()) {
        req.setContentLength(static_cast<std::streamsize>(_data.size()));
    }
    logRequestInfo(req);

    // Send request, retrieve an open stream
    std::vector<std::reference_wrapper<std::ostream>> stream;
    try {
        const std::scoped_lock lock(_mutexSession);
        if (_session) {
            stream.push_back(_session->sendRequest(req));
            if (ioOrLogicalErrorOccurred(stream[0].get())) {
                return processSocketError("invalid send stream", jobId());
            }
        }
    } catch (Poco::Exception &e) {
        return processSocketError("sendRequest exception", jobId(), e);
    } catch (const std::exception &e) {
        return processSocketError("sendRequest exception", jobId(), e);
    }

    // Send data
    std::string::const_iterator itBegin = _data.begin();
    while (itBegin != _data.end()) {
        const std::scoped_lock lock(_mutexSession);
        if (isAborted()) {
            LOG_DEBUG(_logger, "Request " << jobId() << ": aborting HTTPS session");
            return {};
        }

        std::string::const_iterator itEnd = (_data.end() - itBegin > BUF_SIZE ? itBegin + BUF_SIZE : _data.end());
        try {
            stream[0].get() << std::string(itBegin, itEnd);
            if (ioOrLogicalErrorOccurred(stream[0].get())) {
                return processSocketError("stream write error", jobId());
            }
        } catch (Poco::Exception &e) {
            return processSocketError("send data exception", jobId(), e);
        } catch (const std::exception &e) {
            return processSocketError("send data exception", jobId(), e);
        }

        if (isProgressTracked()) {
            addProgress(itEnd - itBegin);
        }

        itBegin = itEnd;
    }

    return ExitCode::Ok;
}

void AbstractNetworkJob::setHeaders(Poco::Net::HTTPRequest &req) {
    req.set("User-Agent", _userAgent);
    req.setContentType(contentType());
    req.add("Accept", acceptHeader());
    req.add("X-Request-ID", _requestUuid);
    for (const auto &[headerKey, headerValue]: _rawHeaders) {
        req.add(headerKey, headerValue);
    }
    if (scope() != Scope::None) req.add("ik-client-scope", toString(scope()));
    if (!context().empty()) req.add("ik-client-context", context());
    if (const std::string appUID = ParmsDb::appUID(); !appUID.empty()) req.add("ik-client-app-id", appUID);
}

ExitInfo AbstractNetworkJob::receiveResponseFromSession(StreamVector &stream) {
    try {
        const std::scoped_lock lock(_mutexSession);
        if (_session) {
            (void) stream.emplace_back(_session->receiveResponse(_httpResponse));
            if (ioOrLogicalErrorOccurred(stream[0].get())) {
                return processSocketError("invalid receive stream", jobId());
            }
        }
    } catch (const Poco::Exception &e) {
        return processSocketError("receiveResponse exception", jobId(), e);
    } catch (const std::exception &e) {
        return processSocketError("receiveResponse exception", jobId(), e);
    }

    return ExitCode::Ok;
}

ExitInfo AbstractNetworkJob::handleUnprocessableEntity(std::istream &inputStream, const Poco::URI &) {
    disableRetry();
    std::string replyBody;
    getStringFromStream(inputStream, replyBody);
    LOG_WARN(_logger, "Reply " << jobId() << ": " << replyBody);
    _backError = BackError(replyBody);

    return {ExitCode::BackError, ExitCause::HttpErr};
}

ExitInfo AbstractNetworkJob::receiveResponse(const Poco::URI &uri) {
    StreamVector stream;
    if (const auto exitInfo = receiveResponseFromSession(stream); !exitInfo) return exitInfo;

    if (isAborted()) {
        LOG_DEBUG(_logger, "Request " << jobId() << " aborted");
        return ExitCode::Ok;
    }

    LOG_DEBUG(_logger, "Request " << jobId() << " finished with status: " << httpResponse().getStatus() << " / "
                                  << httpResponse().getReason());
    logReplyInfo();

    switch (httpResponse().getStatus()) {
        case Poco::Net::HTTPResponse::HTTP_OK: {
            try {
                const std::scoped_lock lock(_mutexSession);
                return handleResponse(stream[0].get());
            } catch (const std::exception &e) {
                LOG_WARN(_logger, "handleResponse exception: " << errorText(e));
                return {};
            }
            break;
        }
        case Poco::Net::HTTPResponse::HTTP_FOUND: {
            // Redirection
            if (isAborted()) break;

            if (const auto exitInfo = followRedirect(); !exitInfo) {
                if (exitInfo.code() != ExitCode::Ok && exitInfo.code() != ExitCode::DataError) {
                    LOG_WARN(_logger, "Redirect handling failed");
                }
                return exitInfo;
            }
            return ExitCode::Ok;
        }
        case Poco::Net::HTTPResponse::HTTP_UNPROCESSABLE_ENTITY: {
            return handleUnprocessableEntity(stream[0].get(), uri);
        }
        case Poco::Net::HTTPResponse::HTTP_UPGRADE_REQUIRED: {
            LOG_WARN(_logger, "Received HTTP_UPGRADE_REQUIRED, update required");
            return ExitCode::UpdateRequired;
        }
        case Poco::Net::HTTPResponse::HTTP_TOO_MANY_REQUESTS: {
            // Rate limitation
            LOG_WARN(_logger, "Received HTTP_TOO_MANY_REQUESTS, rate limited");

            // Update time to wait
            if (const auto newWaitTime = extractWaitingTime(); newWaitTime > 0) {
                _sleepDuration = newWaitTime;
                LOG_INFO(_logger, "New waiting time: " << _sleepDuration);
            } else {
                // If no specific header is provided, wait for the longest acceptable duration
                _sleepDuration = sleepDurationThreshold - 1;
            }
            return ExitCode::RateLimited;
        }
        case Poco::Net::HTTPResponse::HTTP_BAD_REQUEST:
        case Poco::Net::HTTPResponse::HTTP_FORBIDDEN: {
            disableRetry();
            [[fallthrough]];
        }
        default: {
            if (isAborted()) return ExitCode::Ok;

            ExitInfo exitInfo;
            try {
                exitInfo = handleError(stream[0].get(), uri);
            } catch (const std::exception &e) {
                LOG_WARN(_logger, "handleError failed: " << errorText(e));
                return ExitCode::NetworkError;
            }

            if (exitInfo.code() == ExitCode::Ok) return exitInfo;


            if (bool shouldRetryOnError500 = false;
                exitInfo.cause() == ExitCause::Unknown && isError500(httpResponse().getStatus(), shouldRetryOnError500)) {
                if (!shouldRetryOnError500) disableRetry();
                exitInfo.setCause(ExitCause::Http5xx);
            } else if (exitInfo.code() != ExitCode::DataError && exitInfo.code() != ExitCode::InvalidToken &&
                       (exitInfo.code() != ExitCode::BackError || exitInfo.cause() != ExitCause::NotFound)) {
                LOG_WARN(_logger, "Error handling failed");
            }
            return exitInfo;
        }
    }

    return ExitCode::Ok;
}

bool AbstractNetworkJob::isError500(const Poco::Net::HTTPResponse::HTTPStatus httpErrorCode, bool &shouldRetry) {
    shouldRetry = false;
    switch (httpErrorCode) {
        case Poco::Net::HTTPResponse::HTTP_BAD_GATEWAY:
            // Retry only if the job is an uploadSessionChunkJob, as 502 error can be due to a GATEWAY error which can be caused
            // by poor network connexion dropping during the upload of a big file. In this case, retrying can help to complete the
            // upload.
            shouldRetry = dynamic_cast<UploadSessionChunkJob *>(this) != nullptr;
            return true;
        case Poco::Net::HTTPResponse::HTTP_GATEWAY_TIMEOUT:
        case Poco::Net::HTTPResponse::HTTP_INSUFFICIENT_STORAGE:
        case Poco::Net::HTTPResponse::HTTP_LOOP_DETECTED:
        case Poco::Net::HTTPResponse::HTTP_NOT_EXTENDED:
        case Poco::Net::HTTPResponse::HTTP_VARIANT_ALSO_NEGOTIATES:
        case Poco::Net::HTTPResponse::HTTP_NOT_IMPLEMENTED:
        case Poco::Net::HTTPResponse::HTTP_SERVICE_UNAVAILABLE:
        case Poco::Net::HTTPResponse::HTTP_VERSION_NOT_SUPPORTED:
        case Poco::Net::HTTPResponse::HTTP_INTERNAL_SERVER_ERROR:
        case Poco::Net::HTTPResponse::HTTP_NETWORK_AUTHENTICATION_REQUIRED:
            return true;
        default:
            return false;
    }
}

ExitInfo AbstractNetworkJob::handleError(std::istream &inputStream, const Poco::URI &uri) {
    std::string replyBody;
    getStringFromStream(inputStream, replyBody);
    LOGW_DEBUG(_logger, L"Reply " << jobId() << L" received: " << CommonUtility::s2ws(replyBody));
    return handleError(replyBody, uri);
}

void readStream(const Poco::Net::HTTPResponse &httpResponse, std::istream &inputStream, std::string &res,
                std::atomic_bool &finished, std::exception_ptr &threadException, ExitInfo &unzipExitInfo) {
    res = {};
    try {
        if (const std::string encoding = httpResponse.get("content-encoding", ""); encoding == "gzip") {
            std::stringstream unzippedStream;
            unzipExitInfo = Utility::unzipStream(inputStream, unzippedStream);
            if (unzipExitInfo) res = unzippedStream.str();
        } else {
            std::string tmp(std::istreambuf_iterator<char>(inputStream), (std::istreambuf_iterator<char>()));
            res = std::move(tmp);
        }
    } catch (...) {
        threadException = std::current_exception();
    }

    finished.store(true);
}

void AbstractNetworkJob::getStringFromStream(std::istream &inputStream, std::string &res) {
    std::atomic_bool finished = false;
    std::exception_ptr threadException = nullptr;
    ExitInfo unzipExitInfo = ExitCode::Ok;
    std::jthread t(readStream, httpResponse(), std::ref(inputStream), std::ref(res), std::ref(finished),
                   std::ref(threadException), std::ref(unzipExitInfo));

    // Wait
    TimerUtility timer;
    while (timer.elapsed<std::chrono::milliseconds>() < std::chrono::milliseconds(sleepDurationThreshold) && !finished.load()) {
        Utility::msleep(100);
    }

    if (!finished.load()) {
        LOG_WARN(_logger, "Timed out while reading response stream for job " << jobId() << ", aborting session");
        abortSession();
    }

    if (t.joinable()) {
        t.join();
    }

    if (!unzipExitInfo) {
        LOG_WARN(_logger, "Failed to unzip the response stream of job " << jobId() << ": " << unzipExitInfo);
    }

    if (threadException) {
        try {
            std::rethrow_exception(threadException);
        } catch (const std::exception &e) {
            LOG_WARN(_logger, "Failed to read response stream for job " << jobId() << ": " << e.what());
        } catch (...) {
            LOG_WARN(_logger, "Failed to read response stream for job " << jobId() << ": unknown exception.");
        }
    }
}

ExitInfo AbstractNetworkJob::followRedirect() {
    // Get redirection URL
    std::string redirectUrl;
    redirectUrl = httpResponse().get("Location", "");

    if (redirectUrl.empty()) {
        LOG_WARN(_logger, "Request " << jobId() << ": Failed to retrieve redirection URL");
        return {ExitCode::DataError, ExitCause::RedirectionError};
    }

    const Poco::URI uri(redirectUrl);

    // Follow redirection
    LOG_DEBUG(_logger, "Request " << jobId() << ", following redirection: " << redirectUrl);
    if (const auto exitInfo = createSession(uri); !exitInfo) {
        return exitInfo;
    }

    if (const auto exitInfo = sendRequest(uri); !exitInfo) {
        return exitInfo;
    }
    return receiveResponse(uri);
}

ExitInfo AbstractNetworkJob::processSocketError(const std::string &msg, const UniqueId jobId) {
    const std::scoped_lock lock(_mutexSession);
    if (_session) {
        int err = _session->socket().getError();
        std::string errMsg = Poco::Error::getMessage(err);
        return processSocketError(msg, jobId, err, errMsg);
    } else {
        return processSocketError(msg, jobId, 0, std::string());
    }
}

ExitInfo AbstractNetworkJob::processSocketError(const std::string &msg, const UniqueId jobId, const std::exception &e) {
    return processSocketError(msg, jobId, 0, e.what());
}

ExitInfo AbstractNetworkJob::processSocketError(const std::string &msg, const UniqueId jobId, const Poco::Exception &e) {
    return processSocketError(msg, jobId, e.code(), e.message());
}

ExitInfo AbstractNetworkJob::processSocketError(const std::string &msg, const UniqueId jobId, int err,
                                                const std::string &errMsg) {
    if (isAborted()) {
        return ExitCode::Ok;
    }

    std::stringstream errMsgStream;
    errMsgStream << msg.c_str();
    if (jobId) errMsgStream << " - job " << jobId;
    if (err) errMsgStream << " : (" << err << ")";
    if (!errMsg.empty()) errMsgStream << " : " << errMsg.c_str();
    LOG_WARN(_logger, errMsgStream.str());

    ExitInfo exitInfo = ExitCode::NetworkError;
    if (err == EBADF) {
        // !!! macOS
        // When too many sockets are opened, the kernel kills all the process' sockets!
        // Console message generated: "mbuf_watchdog_defunct: defuncting all sockets from kDrive.<process id>"
        // macOS !!!
        LOG_WARN(_logger, "Sockets defuncted by kernel");
        exitInfo.setCause(ExitCause::SocketsDefuncted);
    } else {
        exitInfo.setCause(ExitCause::Unknown);
    }
    return exitInfo;
}

bool AbstractNetworkJob::ioOrLogicalErrorOccurred(std::ios &stream) {
    const bool res = (stream.fail() || stream.bad()) && !stream.eof();
    if (res) {
        LOG_DEBUG(_logger, "sendRequest failed for job " << jobId() << " - stream fail=" << stream.fail()
                                                         << " - stream bad=" << stream.bad() << " - stream eof=" << stream.eof());
    }
    return res;
}

std::string AbstractNetworkJob::errorText(const Poco::Exception &e) const {
    std::ostringstream error;
    error << e.className() << " : (" << e.code() << ") : " << e.displayText().c_str();
    return error.str();
}

std::string AbstractNetworkJob::errorText(const std::exception &e) const {
    std::ostringstream error;
    error << "(" << e.what() << ")";
    return error.str();
}

ExitInfo AbstractNetworkJob::handleJsonResponse(const std::string &replyBody) {
    return extractJson(replyBody, _jsonRes);
}

ExitInfo AbstractNetworkJob::handleOctetStreamResponse(std::istream &is) {
    getStringFromStream(is, _octetStreamRes);
    return ExitCode::Ok;
}

ExitInfo AbstractNetworkJob::extractJson(const std::string &replyBody, Poco::JSON::Object::Ptr &jsonObj) {
    try {
        jsonObj = Poco::JSON::Parser{}.parse(replyBody).extract<Poco::JSON::Object::Ptr>();
    } catch (const Poco::Exception &exc) {
        LOGW_WARN(_logger, L"Reply " << jobId() << L" received doesn't contain a valid JSON payload: "
                                     << CommonUtility::s2ws(exc.displayText()));
        Utility::logGenericServerError(_logger, "Request error", replyBody, httpResponse());
        return {ExitCode::BackError, ExitCause::ApiErr};
    }

    if (isExtendedLog()) {
        LOGW_DEBUG(_logger, L"Reply " << jobId() << L" received: " << CommonUtility::s2ws(replyBody));
    }
    return ExitCode::Ok;
}

void AbstractNetworkJob::TimeoutHelper::add(std::chrono::duration<double> duration) {
    unsigned int roundDuration = static_cast<unsigned int>(round(duration.count() / PRECISION) * PRECISION);
    if (roundDuration >= _maxDuration) {
        LOG_DEBUG(Log::instance()->getLogger(), "TimeoutHelper - Timeout detected value=" << roundDuration);
        if (roundDuration > _maxDuration) {
            LOG_DEBUG(Log::instance()->getLogger(), "TimeoutHelper - New timeout threshold");
            _maxDuration = roundDuration;
            clearAllEvents();
        }

        // Add event
        const std::scoped_lock<std::mutex> lock(_mutexEventsQueue);
        unsigned int eventTime = static_cast<unsigned int>(time(NULL));
        _eventsQueue.push(eventTime);
    }
}

void AbstractNetworkJob::TimeoutHelper::clearAllEvents() {
    const std::scoped_lock<std::mutex> lock(_mutexEventsQueue);
    std::queue<SyncTime> emptyQueue;
    std::swap(_eventsQueue, emptyQueue);
}

void AbstractNetworkJob::TimeoutHelper::deleteOldestEvents() {
    const std::scoped_lock<std::mutex> lock(_mutexEventsQueue);
    auto eventTime = static_cast<unsigned int>(time(NULL));
    while (!_eventsQueue.empty() && eventTime - _eventsQueue.front() > PERIOD) {
        LOG_DEBUG(Log::instance()->getLogger(), "TimeoutHelper - Clear event " << _eventsQueue.front());
        _eventsQueue.pop();
    }
}

unsigned int AbstractNetworkJob::TimeoutHelper::count() {
    deleteOldestEvents();
    return static_cast<unsigned int>(_eventsQueue.size());
}

} // namespace KDC
