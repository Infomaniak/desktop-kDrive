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
 */

#include "httpdownloader.h"

#include "libcommon/utility/utility.h"
#include "libcommon/utility/urlhelper.h"
#include "libcommonserver/log/log.h"
#include "libcommonserver/utility/jsonparserutility.h"
#include "libcommonserver/utility/certificateblocklist.h"
#include "libcommonserver/utility/truststorehelper.h"

#include <Poco/JSON/Parser.h>
#include <Poco/Net/Context.h>
#include <Poco/Net/HTTPClientSession.h>
#include <Poco/Net/HTTPRequest.h>
#include <Poco/Net/HTTPResponse.h>
#include <Poco/Net/HTTPSClientSession.h>
#include <Poco/URI.h>

#include <QString>

#include <fstream>
#include <memory>
#include <sstream>

namespace KDC {

namespace {

Poco::Net::Context::Ptr createSslContext() {
    Poco::Net::Context::Ptr context =
            new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", "", "", Poco::Net::Context::VERIFY_STRICT, 9, false);
    context->requireMinimumProtocol(Poco::Net::Context::PROTO_TLSV1_2);
    CertificateBlocklist::install(context->sslContext());

    if (!TrustStoreHelper::loadSystemCAs(context->sslContext())) {
        LOG_ERROR(Log::instance()->getLogger(), "Failed to load system CAs, peer verification may fail");
        throw HttpDownloader::TrustStoreError("Failed to load system certificate store, cannot verify server identity");
    }
    return context;
}

std::unique_ptr<Poco::Net::HTTPSClientSession> createHttpsSession(const std::string &url, const Poco::Timespan &timeout,
                                                                  std::string &outPath) {
    const Poco::URI uri(url);
    auto session = std::make_unique<Poco::Net::HTTPSClientSession>(uri.getHost(), uri.getPort(), createSslContext());
    session->setTimeout(timeout);

    outPath = uri.getPathAndQuery();
    if (outPath.empty()) {
        outPath = "/";
    }
    return session;
}

} // namespace

HttpDownloader::Result HttpDownloader::get(const std::string &url, const std::string &accept) {
    Result result;
    try {
        std::string path;
        const auto session = createHttpsSession(url, Poco::Timespan(30, 0), path);

        Poco::Net::HTTPRequest request(Poco::Net::HTTPRequest::HTTP_GET, path, Poco::Net::HTTPMessage::HTTP_1_1);
        request.set("User-Agent", CommonUtility::userAgentString());
        request.set("Accept", accept);

        (void) session->sendRequest(request);

        Poco::Net::HTTPResponse response;
        std::istream &respStream = session->receiveResponse(response);

        result.statusCode = static_cast<uint16_t>(response.getStatus());

        std::string body(std::istreambuf_iterator<char>(respStream), (std::istreambuf_iterator<char>()));
        result.body = std::move(body);

        if (result.statusCode == Poco::Net::HTTPResponse::HTTP_OK) {
            result.success = true;
        } else {
            result.error = QStringLiteral("HTTP %1 %2")
                                   .arg(result.statusCode)
                                   .arg(QString::fromStdString(response.getReason()))
                                   .toStdString();
        }
    } catch (const Poco::Exception &e) {
        result.error = e.displayText();
    } catch (const std::exception &e) {
        result.error = e.what();
    } catch (...) {
        result.error = "unknown exception";
    }
    return result;
}

HttpDownloader::Result HttpDownloader::downloadFile(const std::string &url, const SyncPath &destPath,
                                                    const int64_t timeoutSeconds) {
    Result result;
    try {
        std::string path;
        const auto session = createHttpsSession(url, Poco::Timespan(timeoutSeconds, 0), path);

        Poco::Net::HTTPRequest request(Poco::Net::HTTPRequest::HTTP_GET, path, Poco::Net::HTTPMessage::HTTP_1_1);
        request.set("User-Agent", CommonUtility::userAgentString());

        (void) session->sendRequest(request);

        Poco::Net::HTTPResponse response;
        std::istream &respStream = session->receiveResponse(response);

        result.statusCode = static_cast<uint16_t>(response.getStatus());

        if (result.statusCode != Poco::Net::HTTPResponse::HTTP_OK) {
            result.error = QStringLiteral("HTTP %1 %2")
                                   .arg(result.statusCode)
                                   .arg(QString::fromStdString(response.getReason()))
                                   .toStdString();
            return result;
        }

        std::ofstream outFile(destPath, std::ios::binary);
        if (!outFile) {
            result.error = QStringLiteral("Failed to open file for writing: %1")
                                   .arg(QString::fromStdString(destPath.string()))
                                   .toStdString();
            return result;
        }

        std::array<char, 8192> buffer{};
        while (respStream.read(buffer.data(), buffer.size()) || respStream.gcount() > 0) {
            if (!outFile.write(buffer.data(), respStream.gcount())) {
                result.error = QStringLiteral("Failed to write to file: %1")
                                       .arg(QString::fromStdString(destPath.string()))
                                       .toStdString();
                return result;
            }
        }
        if (respStream.bad()) {
            result.error =
                    QStringLiteral("Error while reading response stream for: %1").arg(QString::fromStdString(url)).toStdString();
            return result;
        }
        outFile.close();
        result.success = true;
    } catch (const Poco::Exception &e) {
        result.error = e.displayText();
    } catch (const std::exception &e) {
        result.error = e.what();
    } catch (...) {
        result.error = "unknown exception";
    }
    return result;
}

bool HttpDownloader::fetchAppVersion(DistributionChannel channel, const std::string &appId, VersionInfo &outVersionInfo,
                                     std::string &outError) {
    try {
        constexpr auto kEndpoint = "/app-information/applications/version/no-auth";
        Poco::URI uri(UrlHelper::infomaniakApiUrl(1) + kEndpoint);
        uri.addQueryParameter("appId", appId);
        uri.addQueryParameter("channel", toString(channel));
        uri.addQueryParameter("platform", toString(CommonUtility::platform()));
#if defined(KD_LINUX)
        // Linux builds are published with the minimum glibc version they require, whatever the distribution.
        uri.addQueryParameter("deviceOsVersion", CommonUtility::glibcVersion());
#else
        uri.addQueryParameter("deviceOsVersion", CommonUtility::osVersion());
#endif
        uri.addQueryParameter("store", "kStore");
        uri.addQueryParameter("name", "com.infomaniak.drive");

        const auto result = get(uri.toString());
        if (!result.success) {
            outError = result.error;
            return false;
        }

        const Poco::JSON::Object::Ptr jsonObj = Poco::JSON::Parser{}.parse(result.body).extract<Poco::JSON::Object::Ptr>();
        const Poco::JSON::Object::Ptr dataObj = jsonObj->getObject("data");
        if (!dataObj) {
            outError = "missing 'data' key in response";
            LOG_WARN(Log::instance()->getLogger(), outError);
            return false;
        }

        std::string channelStr;
        if (!JsonParserUtility::extractValue(dataObj, "channel", channelStr)) {
            outError = "missing 'channel'";
            return false;
        }
        outVersionInfo.channel = toDistributionChannel(channelStr);

        if (!JsonParserUtility::extractValue(dataObj, "tag", outVersionInfo.tag)) {
            outError = "missing 'tag'";
            return false;
        }
        if (!JsonParserUtility::extractValue(dataObj, "build_version", outVersionInfo.buildVersion)) {
            outError = "missing 'build_version'";
            return false;
        }
        if (!JsonParserUtility::extractValue(dataObj, "build_min_os_version", outVersionInfo.minOsVersion)) {
            outError = "missing 'build_min_os_version'";
            return false;
        }
        if (!JsonParserUtility::extractValue(dataObj, "download_link", outVersionInfo.downloadUrl)) {
            outError = "missing 'download_link'";
            return false;
        }
        if (!JsonParserUtility::extractValue(dataObj, "min_version", outVersionInfo.minAppVersion)) {
            outError = "missing 'min_version'";
            return false;
        }

        return true;
    } catch (const Poco::Exception &e) {
        outError = e.displayText();
        return false;
    } catch (const std::exception &e) {
        outError = e.what();
        return false;
    } catch (...) {
        outError = "unknown exception";
        return false;
    }
}

} // namespace KDC
