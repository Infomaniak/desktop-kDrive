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

#include "config.h"
#include "testutility.h"
#include "test_utility/testhelpers.h"
#include "libcommon/utility/logiffail.h"
#include "libcommon/utility/utility.h"
#include "libcommonserver/io/iohelper.h"
#include "test_utility/localtemporarydirectory.h"
#include "utility/utility_base.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QScopeGuard>
#include <chrono>
#include <source_location>
#include <iostream>
#include <regex>

#include <Poco/DynamicStruct.h>

namespace KDC {

void TestUtility::testGetAppSupportDir() {
    const SyncPath appSupportDir = CommonUtility::getAppSupportDir();
    const std::string failureMessage = "Path: " + appSupportDir.string();
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), !appSupportDir.empty());
#if defined(KD_WINDOWS)
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), appSupportDir.string().find("AppData") != std::string::npos);
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), appSupportDir.string().find("Local") != std::string::npos);
#elif defined(KD_MACOS)
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), appSupportDir.string().find("Library") != std::string::npos);
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), appSupportDir.string().find("Application") != std::string::npos);
#else
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), appSupportDir.string().find(".config") != std::string::npos);
#endif
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), appSupportDir.string().find(APPLICATION_NAME) != std::wstring::npos);
}

void TestUtility::extractIntFromStrVersion() {
    {
        const std::string versionString = "3.7.6";
        std::vector<uint32_t> versionNumberComponents;

        CommonUtility::extractIntFromStrVersion(versionString, versionNumberComponents);
        CPPUNIT_ASSERT(bool(std::vector<uint32_t>{3, 7, 6} == versionNumberComponents));
    }

    {
        const std::string versionString = "3.7.61.10.12";
        std::vector<uint32_t> versionNumberComponents;

        CommonUtility::extractIntFromStrVersion(versionString, versionNumberComponents);
        CPPUNIT_ASSERT((std::vector<uint32_t>{3, 7, 61, 10, 12} == versionNumberComponents));
    }

    {
        const std::string versionString = "155.75.0 (build 20250221)";
        std::vector<uint32_t> versionNumberComponents;

        CommonUtility::extractIntFromStrVersion(versionString, versionNumberComponents);
        CPPUNIT_ASSERT((std::vector<uint32_t>{155, 75, 0, 20250221} == versionNumberComponents));
    }

    {
        const std::string versionString = "155.75.0 (build 1)";
        std::vector<uint32_t> versionNumberComponents;

        CommonUtility::extractIntFromStrVersion(versionString, versionNumberComponents);
        CPPUNIT_ASSERT((std::vector<uint32_t>{155, 75, 0, 1} == versionNumberComponents));
    }

    // Invalid version string
    {
        const std::string versionString = ".0";
        std::vector<uint32_t> versionNumberComponents;

        CommonUtility::extractIntFromStrVersion(versionString, versionNumberComponents);
        CPPUNIT_ASSERT(versionNumberComponents.empty());
    }

    // Invalid version string
    {
        const std::string versionString = "1.x.0";
        std::vector<uint32_t> versionNumberComponents;

        CommonUtility::extractIntFromStrVersion(versionString, versionNumberComponents);
        CPPUNIT_ASSERT((std::vector<uint32_t>{1} == versionNumberComponents));
    }
}

void TestUtility::testIsVersionLower() {
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("3.5.8", "3.5.8"));

    // Single digit major, minor or patch versions
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("3.5.8", "3.5.9"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("3.5.8", "3.5.7"));

    CPPUNIT_ASSERT(CommonUtility::isVersionLower("3.5.8", "3.6.7"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("3.5.8", "3.6.9"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("3.5.8", "3.4.7"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("3.5.8", "3.4.9"));

    CPPUNIT_ASSERT(CommonUtility::isVersionLower("3.5.8", "4.4.7"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("3.5.8", "4.4.9"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("3.5.8", "4.5.7"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("3.5.8", "4.5.9"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("3.5.8", "4.6.7"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("3.5.8", "4.6.9"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("3.5.8", "2.4.7"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("3.5.8", "2.4.9"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("3.5.8", "2.5.7"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("3.5.8", "2.5.9"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("3.5.8", "2.6.7"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("3.5.8", "2.6.9"));

    CPPUNIT_ASSERT(CommonUtility::isVersionLower("1.2.3.4", "1.2.3.5"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("1.2.3.5", "1.2.3.4"));

    // Double digit major, minor or patch versions
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("1.0.0", "55.0.0"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("9.0.0", "55.0.0"));

    CPPUNIT_ASSERT(CommonUtility::isVersionLower("25.0.0", "55.0.0"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("75.0.0", "55.0.0"));

    CPPUNIT_ASSERT(CommonUtility::isVersionLower("55.0.25", "55.0.55"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("55.0.75", "55.0.55"));

    CPPUNIT_ASSERT(CommonUtility::isVersionLower("55.25.0", "55.55.0"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("55.75.0", "55.55.0"));

    // With a build version
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("155.75.0 (build 20250221)", "155.75.0 (build 20250222)"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("255.85.0 (build 20240221)", "255.85.0 (build 20250222)"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("255.85.0 (build 20240221)", "255.85.0 (build 1)"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("255.85.0 (build 1)", "255.85.0 (build 20250222)"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("255.85.0 (build 1)", "255.85.0 (build 2)"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("255.85.0 (build 2)", "255.85.0 (build 1)"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("1.2.3 (build 4)", "1.2.3.5"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("1.2.3.5", "1.2.3 (build 4)"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("1.2.3.4", "1.2.3 (build 4)"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("1.2.3 (build 4)", "1.2.3.4"));

    // With an invalid version
    CPPUNIT_ASSERT(CommonUtility::isVersionLower(".155.75.0", "156.75.0"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("155.75.0", ".156.75.0"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("1.x.0", "156.75.0"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("156.75.0", "1.x.0"));
    CPPUNIT_ASSERT(CommonUtility::isVersionLower("a.0.0", "156.75.0"));
    CPPUNIT_ASSERT(!CommonUtility::isVersionLower("156.75.0", "a.0.0"));
}

void TestUtility::testStringToAppStateValue() {
    // Normal conditions
    AppStateValue value = std::string();
    CPPUNIT_ASSERT(CommonUtility::stringToAppStateValue("test", value));
    CPPUNIT_ASSERT(std::holds_alternative<std::string>(value));
    CPPUNIT_ASSERT_EQUAL(std::string("test"), std::get<std::string>(value));

    value = int(0);
    CPPUNIT_ASSERT(CommonUtility::stringToAppStateValue("50", value));
    CPPUNIT_ASSERT(std::holds_alternative<int>(value));
    CPPUNIT_ASSERT_EQUAL(50, std::get<int>(value));

    value = bool(false);
    CPPUNIT_ASSERT(CommonUtility::stringToAppStateValue("1", value));
    CPPUNIT_ASSERT(std::holds_alternative<bool>(value));
    CPPUNIT_ASSERT_EQUAL(true, std::get<bool>(value));

    value = LogUploadState::None;
    CPPUNIT_ASSERT(CommonUtility::stringToAppStateValue("1", value));
    CPPUNIT_ASSERT(std::holds_alternative<LogUploadState>(value));
    CPPUNIT_ASSERT_EQUAL(LogUploadState::Archiving, std::get<LogUploadState>(value));

    value = int64_t(0);
    CPPUNIT_ASSERT(CommonUtility::stringToAppStateValue("50", value));
    CPPUNIT_ASSERT(std::holds_alternative<int64_t>(value));
    CPPUNIT_ASSERT_EQUAL(int64_t(50), std::get<int64_t>(value));

    // Invalid input
    value = int(0);
    CPPUNIT_ASSERT(!CommonUtility::stringToAppStateValue("test", value));

    value = LogUploadState::None;
    CPPUNIT_ASSERT(!CommonUtility::stringToAppStateValue("test", value));

    value = int64_t(0);
    CPPUNIT_ASSERT(!CommonUtility::stringToAppStateValue("test", value));

    // Empty input
    value = int(0);
    CPPUNIT_ASSERT(!CommonUtility::stringToAppStateValue("", value));
}

void TestUtility::testCompressFile() {
    const LocalTemporaryDirectory tmpDir("CommonUtility_compressFile");
    const SyncPath filePath = tmpDir.path() / "testFile.txt";

    // Test with an empty file
    std::ofstream file(filePath);
    file.close();

    SyncPath outPath = tmpDir.path() / "resEmptyFile.zip";
    (void) CommonUtility::compressFile(filePath.string(), outPath.string());

    bool exists = false;
    IoError ioError = IoError::Unknown;
    CPPUNIT_ASSERT_MESSAGE(toString(ioError),
                           IoHelper::checkIfPathExists(outPath, exists, ioError, IoHelper::PathCheckOption::Insensitive));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT(exists);

    // Test with a non-empty file
    file.open(filePath);
    for (auto i = 0; i < 100; i++) {
        file << "test" << std::endl;
    }
    file.close();

    uint64_t size = 0;
    CPPUNIT_ASSERT_MESSAGE(toString(ioError), IoHelper::getFileSize(filePath, size, ioError));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

    outPath = tmpDir.path() / "resFile.zip";
    (void) CommonUtility::compressFile(filePath.string(), outPath.string());

    CPPUNIT_ASSERT_MESSAGE(toString(ioError),
                           IoHelper::checkIfPathExists(outPath, exists, ioError, IoHelper::PathCheckOption::Insensitive));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT(exists);

    uint64_t compressedSize = 0;
    CPPUNIT_ASSERT_MESSAGE(toString(ioError), IoHelper::getFileSize(outPath, compressedSize, ioError));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT(compressedSize < size);

    // Test with a non-existing file
    outPath = tmpDir.path() / "resNonExistingFile.zip";
    CPPUNIT_ASSERT(!CommonUtility::compressFile("nonExistingFile.txt", outPath.string()));
    CPPUNIT_ASSERT_MESSAGE(toString(ioError),
                           IoHelper::checkIfPathExists(outPath, exists, ioError, IoHelper::PathCheckOption::Insensitive));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT(!exists);

    // Test with a non-existing output dir
    outPath = tmpDir.path() / "nonExistingDir" / "resNonExistingDir.zip";
    CPPUNIT_ASSERT(!CommonUtility::compressFile(filePath.string(), outPath.string()));
    CPPUNIT_ASSERT_MESSAGE(toString(ioError),
                           IoHelper::checkIfPathExists(outPath, exists, ioError, IoHelper::PathCheckOption::Insensitive));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT(!exists);

    // Test with wstring path
    outPath = tmpDir.path() / "resWstring.zip";
    (void) CommonUtility::compressFile(filePath.wstring(), outPath.wstring());
    CPPUNIT_ASSERT_MESSAGE(toString(ioError),
                           IoHelper::checkIfPathExists(outPath, exists, ioError, IoHelper::PathCheckOption::Insensitive));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT(exists);
}

void TestUtility::testCurrentVersion() {
    const std::string test = CommonUtility::currentVersion();
    CPPUNIT_ASSERT(std::regex_match(test, std::regex(R"(\d{1,2}\.{1}\d{1,2}\.{1}\d{1,2}\.{1}\d{0,8}$)")));
}

void TestUtility::testGenerateRandomStringAlphaNum() {
    if (!testhelpers::isExtendedTest()) return;
    {
        int err = 0;
        std::set<std::string> results;
        for (int i = 0; i < 100000; i++) {
            const std::string str = CommonUtility::generateRandomStringAlphaNum();
            if (!results.insert(str).second) {
                err++;
            }
        }
        CPPUNIT_ASSERT(err == 0);
    }

    {
        auto err = 0;
        for (auto c = 0; c < 100000; c++) {
            std::vector<std::thread> workers;
            std::set<std::string> results;
            std::mutex resultsMutex;
            bool wait = true;
            for (auto i = 0; i < 3; i++) {
                (void) workers.emplace_back(std::thread([&]() {
                    while (wait) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                    const std::string str = CommonUtility::generateRandomStringAlphaNum();
                    const std::scoped_lock lock(resultsMutex);
                    if (!results.insert(str).second) {
                        err++;
                    }
                }));
            }
            wait = false;
            (void) std::for_each(workers.begin(), workers.end(), [](std::thread &t) { t.join(); });
        }
        CPPUNIT_ASSERT(err == 0);
    }
}

void TestUtility::testGenerateRandomNumber() {
    std::unordered_set<int64_t> results;
    std::vector<int64_t> sequence;
    for (auto i = 0; i < 100; i++) {
        const auto val = CommonUtility::generateRandomNumber(1, 100);
        (void) results.emplace(val);
        (void) sequence.push_back(val);
    }
    // Check that not all values are the same
    CPPUNIT_ASSERT_GREATER(static_cast<int64_t>(1), static_cast<int64_t>(results.size()));

    // Check that a second draw does not produce the same sequence
    bool allValuesAreTheSame = true;
    for (size_t i = 0; i < 100; i++) {
        const auto val = CommonUtility::generateRandomNumber(1, 100);
        if (val != sequence[i]) {
            allValuesAreTheSame = false;
            break;
        }
    }
    CPPUNIT_ASSERT(!allValuesAreTheSame);
}

void TestUtility::testGenerateUuid() {
    const auto uuid = CommonUtility::generateUUID();
    const auto regexPattern = std::regex(R"(^[a-zA-Z0-9]{8}-[a-zA-Z0-9]{4}-[a-zA-Z0-9]{4}-[a-zA-Z0-9]{4}-[a-zA-Z0-9]{12}$)");
    CPPUNIT_ASSERT(std::regex_match(uuid, regexPattern));
}

void TestUtility::testLanguageCode() {
    // Only the C language is installed in docker
    if (Utility::userName() == "docker") return;

    CPPUNIT_ASSERT_EQUAL(std::string("en"), CommonUtility::languageCode(Language::English).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("fr"), CommonUtility::languageCode(Language::French).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("de"), CommonUtility::languageCode(Language::German).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("es"), CommonUtility::languageCode(Language::Spanish).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("it"), CommonUtility::languageCode(Language::Italian).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("nl"), CommonUtility::languageCode(Language::Dutch).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("sv"), CommonUtility::languageCode(Language::Swedish).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("pt"), CommonUtility::languageCode(Language::Portuguese).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("pl"), CommonUtility::languageCode(Language::Polish).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("nb"), CommonUtility::languageCode(Language::Norwegian).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("fi"), CommonUtility::languageCode(Language::Finnish).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("da"), CommonUtility::languageCode(Language::Danish).toStdString());
    CPPUNIT_ASSERT_EQUAL(std::string("el"), CommonUtility::languageCode(Language::Greek).toStdString());

    const auto systemLanguage = QLocale::languageToCode(QLocale::system().language());
    const auto expectedLanguage = CommonUtility::isSupportedLanguage(systemLanguage) ? systemLanguage : QStringLiteral("en");
    CPPUNIT_ASSERT_EQUAL(expectedLanguage.toStdString(), CommonUtility::languageCode(Language::Default).toStdString());

    // English is the default language and is always returned if the provided language code is unknown.
    CPPUNIT_ASSERT_EQUAL(std::string("en"), CommonUtility::languageCode(static_cast<Language>(18)).toStdString());
}

void TestUtility::testIsSupportedLanguage() {
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("en"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("fr"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("de"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("es"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("it"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("nl"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("sv"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("pt"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("pl"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("nb"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("fi"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("da"));
    CPPUNIT_ASSERT_EQUAL(true, CommonUtility::isSupportedLanguage("el"));
    CPPUNIT_ASSERT_EQUAL(false, CommonUtility::isSupportedLanguage("ita"));
    CPPUNIT_ASSERT_EQUAL(false, CommonUtility::isSupportedLanguage("zc"));
    CPPUNIT_ASSERT_EQUAL(false, CommonUtility::isSupportedLanguage(""));
}

void TestUtility::testStrToLanguage() {
    CPPUNIT_ASSERT_EQUAL(Language::English, CommonUtility::strToLanguage("en"));
    CPPUNIT_ASSERT_EQUAL(Language::French, CommonUtility::strToLanguage("fr"));
    CPPUNIT_ASSERT_EQUAL(Language::German, CommonUtility::strToLanguage("de"));
    CPPUNIT_ASSERT_EQUAL(Language::Spanish, CommonUtility::strToLanguage("es"));
    CPPUNIT_ASSERT_EQUAL(Language::Italian, CommonUtility::strToLanguage("it"));
    CPPUNIT_ASSERT_EQUAL(Language::Dutch, CommonUtility::strToLanguage("nl"));
    CPPUNIT_ASSERT_EQUAL(Language::Swedish, CommonUtility::strToLanguage("sv"));
    CPPUNIT_ASSERT_EQUAL(Language::Portuguese, CommonUtility::strToLanguage("pt"));
    CPPUNIT_ASSERT_EQUAL(Language::Polish, CommonUtility::strToLanguage("pl"));
    CPPUNIT_ASSERT_EQUAL(Language::Norwegian, CommonUtility::strToLanguage("nb"));
    CPPUNIT_ASSERT_EQUAL(Language::Norwegian, CommonUtility::strToLanguage("no"));
    CPPUNIT_ASSERT_EQUAL(Language::Finnish, CommonUtility::strToLanguage("fi"));
    CPPUNIT_ASSERT_EQUAL(Language::Danish, CommonUtility::strToLanguage("da"));
    CPPUNIT_ASSERT_EQUAL(Language::Greek, CommonUtility::strToLanguage("el"));
    CPPUNIT_ASSERT_EQUAL(Language::Default, CommonUtility::strToLanguage("xx"));
    CPPUNIT_ASSERT_EQUAL(Language::Default, CommonUtility::strToLanguage(""));
}

#if defined(KD_WINDOWS)
void TestUtility::testGetLastErrorMessage() {
    // Ensure that the error message is reset.
    SetLastError(0);

    // No actual error. Display the expected success message.
    {
        const std::wstring msg = utility_base::getLastErrorMessage();
        CPPUNIT_ASSERT_MESSAGE(SyncName2Str(msg.c_str()), msg.starts_with(L"(0) - "));
    }
    // Display the file-not-found error message.
    {
        GetFileAttributesW(L"this_file_does_not_exist.txt");
        const std::wstring msg = utility_base::getLastErrorMessage();
        CPPUNIT_ASSERT(msg.starts_with(L"(2) - "));
    }
}

#endif

void TestUtility::generatePaths(const std::vector<std::string> &itemsNames, const std::vector<char> &separators,
                                const bool startWithSeparator, std::vector<SyncPath> &result, const std::string &start,
                                const size_t pos) {
    if (pos == itemsNames.size()) {
        (void) result.emplace_back(start);
        for (const auto &separator: separators) {
            (void) result.emplace_back(start + separator);
        }
        return;
    }
    if (!startWithSeparator && start.empty()) {
        generatePaths(itemsNames, separators, false, result, itemsNames.at(pos), pos + 1);

    } else {
        for (const auto &separator: separators) {
            generatePaths(itemsNames, separators, false, result, start + separator + itemsNames.at(pos), pos + 1);
        }
    }
}

void TestUtility::testLogIfFail() {
    // Logs nothing. Don't abort execution.
    auto logger = Log::instance()->getLogger();
    LOG_IF_FAIL(logger, true)
    LOG_MSG_IF_FAIL(Log::instance()->getLogger(), true, "Surprisingly incorrect!")

#ifdef NDEBUG
    // Log failure messages but do not abort execution.
    LOG_IF_FAIL(Log::instance()->getLogger(), false)
    LOG_MSG_IF_FAIL(Log::instance()->getLogger(), false, "Check your logs, something went wrong.")
#endif
}

void TestUtility::testRelativePath() {
    bool isRelative = false;

    // Direct child and nested descendant
    CPPUNIT_ASSERT_EQUAL(SyncPath(Str("c")), CommonUtility::relativePath(Str("/a/b"), Str("/a/b/c"), isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(Str("c/d/file.txt")),
                         CommonUtility::relativePath(Str("/a/b"), Str("/a/b/c/d/file.txt"), isRelative));
    CPPUNIT_ASSERT(isRelative);

    // Same path: empty relative path
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(Str("/a/b"), Str("/a/b"), isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(Str("/a/b/"), Str("/a/b"), isRelative));
    CPPUNIT_ASSERT(isRelative);

    // Trailing separators
    CPPUNIT_ASSERT_EQUAL(SyncPath(Str("c")), CommonUtility::relativePath(Str("/a/b/"), Str("/a/b/c"), isRelative));
    CPPUNIT_ASSERT(isRelative);

    // Non-normalized input
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(Str("/a/./b"), Str("/a/x/../b/c"), isRelative));
    CPPUNIT_ASSERT(!isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(Str("b/file")), CommonUtility::relativePath(Str("a/.."), Str("a/../b/file"), isRelative));
    CPPUNIT_ASSERT(isRelative);

    // Root is "/"
    CPPUNIT_ASSERT_EQUAL(SyncPath(Str("a/b")), CommonUtility::relativePath(Str("/"), Str("/a/b"), isRelative));
    CPPUNIT_ASSERT(isRelative);

    // Not a descendant
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(Str("/a/b"), Str("/a/c/d"), isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Parent of root
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(Str("/a/b"), Str("/a"), isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Same prefix but different component: "/a/bc" is not under "/a/b"
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(Str("/a/b"), Str("/a/bc"), isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Absolute vs relative
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(Str("/a/b"), Str("a/b/c"), isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Case sensitivity (POSIX)
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(Str("/a/B"), Str("/a/b/c"), isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Overload without isRelative
    CPPUNIT_ASSERT_EQUAL(SyncPath(Str("c/d")), CommonUtility::relativePath(Str("/a/b"), Str("/a/b/c/d")));

#if defined(KD_WINDOWS)
    // Mixed and identical separators give the same result
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"c\\d"), CommonUtility::relativePath(L"C:\\a\\b", L"C:\\a\\b\\c\\d", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"c\\d"), CommonUtility::relativePath(L"C:/a/b", L"C:/a/b/c/d", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"c\\d"), CommonUtility::relativePath(L"C:\\a\\b", L"C:/a/b/c/d", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"c\\d"), CommonUtility::relativePath(L"C:/a/b", L"C:\\a\\b\\c\\d", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"c\\d"), CommonUtility::relativePath(L"C:\\a/b", L"C:/a\\b/c\\d", isRelative));
    CPPUNIT_ASSERT(isRelative);

    // The result uses the preferred separator, even when the input uses "/"
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"c\\d"), CommonUtility::relativePath(L"C:/a/b", L"C:/a/b/c/d", isRelative));

    // Trailing separators, of both kinds
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"c"), CommonUtility::relativePath(L"C:\\a\\b\\", L"C:\\a\\b\\c", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"c"), CommonUtility::relativePath(L"C:/a/b/", L"C:\\a\\b\\c", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(L"C:/a/b/", L"C:\\a\\b", isRelative));
    CPPUNIT_ASSERT(isRelative);

    // Drive root
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"a\\b"), CommonUtility::relativePath(L"C:\\", L"C:/a/b", isRelative));
    CPPUNIT_ASSERT(isRelative);

    // Non-normalized input
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(L"C:\\a\\.\\b", L"C:/a/x/../b/c", isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Different drives
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(L"C:\\a\\b", L"D:\\a\\b\\c", isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Same prefix but different component, with both separators
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(L"C:\\a\\b", L"C:\\a\\bc", isRelative));
    CPPUNIT_ASSERT(!isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(L"C:/a/b", L"C:/a/bc/d", isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Parent of root
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(L"C:\\a\\b", L"C:/a", isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Drive-relative vs absolute: "C:a" is not under "C:\a"
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(L"C:\\a", L"C:a\\b", isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // UNC paths
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"c"),
                         CommonUtility::relativePath(L"\\\\server\\share\\a", L"\\\\server\\share\\a\\c", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath(L"\\\\server\\share\\a", L"\\\\other\\share\\a\\c", isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Extended-length prefix is only comparable with the same prefix
    CPPUNIT_ASSERT_EQUAL(SyncPath(L"c"), CommonUtility::relativePath(L"\\\\?\\C:\\a\\b", L"\\\\?\\C:\\a\\b\\c", isRelative));
    CPPUNIT_ASSERT(isRelative);
#else
#if defined(KD_MACOS)
    CPPUNIT_ASSERT_EQUAL(SyncPath("Docs/file.txt"),
                         CommonUtility::relativePath("/Volumes/USB DISK", "/Volumes/USB DISK/Docs/file.txt", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath("/Volumes/USB DISK", "/Volumes/USB DISK 1/Docs", isRelative));
    CPPUNIT_ASSERT(!isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath("/Volumes/Macintosh HD", "/Users/me/file.txt", isRelative));
    CPPUNIT_ASSERT(!isRelative);
    // Network share mounted by Finder
    CPPUNIT_ASSERT_EQUAL(SyncPath("a/b"), CommonUtility::relativePath("/Volumes/share", "/Volumes/share/a/b", isRelative));
    CPPUNIT_ASSERT(isRelative);
#else
    CPPUNIT_ASSERT_EQUAL(SyncPath("Docs/file.txt"),
                         CommonUtility::relativePath("/media/user/USB DISK", "/media/user/USB DISK/Docs/file.txt", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath("a/b"), CommonUtility::relativePath("/mnt/nas", "/mnt/nas/a/b", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath("/run/media/user/USB", "/run/media/user/USB2/a", isRelative));
    CPPUNIT_ASSERT(!isRelative);
    // GVfs / SMB mount
    CPPUNIT_ASSERT_EQUAL(SyncPath("a"),
                         CommonUtility::relativePath("/run/user/1000/gvfs/smb-share:server=nas,share=docs",
                                                     "/run/user/1000/gvfs/smb-share:server=nas,share=docs/a", isRelative));
    CPPUNIT_ASSERT(isRelative);
#endif

    // Nested mount point: purely lexical, still a descendant
    CPPUNIT_ASSERT_EQUAL(SyncPath("mnt/usb/file"), CommonUtility::relativePath("/data", "/data/mnt/usb/file", isRelative));
    CPPUNIT_ASSERT(isRelative);

    // UNC-like paths are ordinary relative-looking names on POSIX; "//" is kept as the root-name-less path
    CPPUNIT_ASSERT_EQUAL(SyncPath("c"), CommonUtility::relativePath("//server/share/a", "//server/share/a/c", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath("//server/share/a", "//other/share/a/c", isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Backslash is a regular filename character on POSIX, not a separator
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath("\\\\server\\share\\a", "\\\\server\\share\\a\\c", isRelative));
    CPPUNIT_ASSERT(!isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath("c"), CommonUtility::relativePath("/a\\b", "/a\\b/c", isRelative));
    CPPUNIT_ASSERT(isRelative);
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath("/a/b", "/a\\b/c", isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // SMB URL-like strings are not paths of a mount
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath("smb://server/share", "/Volumes/share/a", isRelative));
    CPPUNIT_ASSERT(!isRelative);

    // Case sensitivity: volumes may be case-insensitive (APFS default), but the comparison is lexical and case-sensitive
    CPPUNIT_ASSERT_EQUAL(SyncPath(), CommonUtility::relativePath("/Volumes/usb", "/Volumes/USB/a", isRelative));
    CPPUNIT_ASSERT(!isRelative);
#endif
}

void TestUtility::testSplitSyncPath() {
    auto splitting = CommonUtility::splitSyncPath(SyncPath{});
    CPPUNIT_ASSERT_EQUAL(size_t{0}, splitting.size());
    CPPUNIT_ASSERT(splitting.empty());

    splitting = CommonUtility::splitSyncPath(SyncPath("A") / "B" / "file.txt");
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("file.txt")}), SyncName2Str(splitting.front()));

    splitting = CommonUtility::splitSyncPath(SyncPath("") / "B" / "file.txt");
    CPPUNIT_ASSERT_EQUAL(size_t{2}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("file.txt")}), SyncName2Str(splitting.front()));

    const SyncName noSegment = Str("*_blacklisted_*_*_*");
    splitting = CommonUtility::splitSyncPath(SyncPath{noSegment});
    CPPUNIT_ASSERT_EQUAL(size_t{1}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(noSegment), SyncName2Str(splitting.front()));

    const SyncName oneSeparator = Str("A/B");
    splitting = CommonUtility::splitSyncPath(SyncPath{oneSeparator});
    CPPUNIT_ASSERT_EQUAL(size_t{2}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.front()));

    SyncName twoSeparators = Str("/A/B");
    splitting = CommonUtility::splitSyncPath(SyncPath{twoSeparators});
    CPPUNIT_ASSERT_EQUAL(size_t{2}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.front()));

    twoSeparators = Str("A/B/");
    splitting = CommonUtility::splitSyncPath(SyncPath{twoSeparators});
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{}), SyncName2Str(splitting.front()));

    twoSeparators = Str("A/B/C");
    splitting = CommonUtility::splitSyncPath(SyncPath{twoSeparators});
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("C")}), SyncName2Str(splitting.front()));

#if defined(KD_WINDOWS)
    twoSeparators = Str("A\\B\\C");
    splitting = CommonUtility::splitSyncPath(SyncPath{twoSeparators});
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.front()));
    splitting.pop_front();
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("C")}), SyncName2Str(splitting.front()));
#endif
}

void TestUtility::testSplitSyncName() {
    const SyncName empty;
    auto splitting = CommonUtility::splitSyncName(empty, Str("/"));
    CPPUNIT_ASSERT_EQUAL(size_t{1}, splitting.size());
    CPPUNIT_ASSERT(splitting.at(0).empty());

    const SyncName noSegment = Str("*_blacklisted_*_*_*");
    splitting = CommonUtility::splitSyncName(noSegment, Str("/"));
    CPPUNIT_ASSERT_EQUAL(size_t{1}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(noSegment), SyncName2Str(splitting.at(0)));

    const SyncName oneSeparation = Str("A/B");
    splitting = CommonUtility::splitSyncName(oneSeparation, Str("/"));
    CPPUNIT_ASSERT_EQUAL(size_t{2}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.at(0)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.at(1)));

    SyncName twoSeparations = Str("/A/B");
    splitting = CommonUtility::splitSyncName(twoSeparations, Str("/"));
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{}), SyncName2Str(splitting.at(0)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.at(1)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.at(2)));

    twoSeparations = Str("A/B/");
    splitting = CommonUtility::splitSyncName(twoSeparations, Str("/"));
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.at(0)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.at(1)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{}), SyncName2Str(splitting.at(2)));

    twoSeparations = Str("A/B/C");
    splitting = CommonUtility::splitSyncName(twoSeparations, Str("/"));
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.at(0)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.at(1)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("C")}), SyncName2Str(splitting.at(2)));

    twoSeparations = Str("A\\B\\C");
    splitting = CommonUtility::splitSyncName(twoSeparations, Str("\\"));
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.at(0)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.at(1)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("C")}), SyncName2Str(splitting.at(2)));
}

void TestUtility::testSplitPathFromSyncName() {
    const SyncName empty;
    auto splitting = CommonUtility::splitPath(empty);
    CPPUNIT_ASSERT_EQUAL(size_t{1}, splitting.size());
    CPPUNIT_ASSERT(splitting.at(0).empty());

    const SyncName noSegment = Str("*_blacklisted_*_*_*");
    splitting = CommonUtility::splitPath(noSegment);
    CPPUNIT_ASSERT_EQUAL(size_t{1}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(noSegment), SyncName2Str(splitting.at(0)));

    const SyncName oneSeparator = Str("A/B");
    splitting = CommonUtility::splitPath(oneSeparator);
    CPPUNIT_ASSERT_EQUAL(size_t{2}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.at(0)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.at(1)));

    SyncName twoSeparators = Str("/A/B");
    splitting = CommonUtility::splitPath(twoSeparators);
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{}), SyncName2Str(splitting.at(0)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.at(1)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.at(2)));

    twoSeparators = Str("A/B/");
    splitting = CommonUtility::splitPath(twoSeparators);
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.at(0)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.at(1)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{}), SyncName2Str(splitting.at(2)));

    twoSeparators = Str("A/B/C");
    splitting = CommonUtility::splitPath(twoSeparators);
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.at(0)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.at(1)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("C")}), SyncName2Str(splitting.at(2)));

#if defined(KD_WINDOWS)
    twoSeparators = Str("A/B\\C");
    splitting = CommonUtility::splitPath(twoSeparators);
    CPPUNIT_ASSERT_EQUAL(size_t{3}, splitting.size());
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("A")}), SyncName2Str(splitting.at(0)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("B")}), SyncName2Str(splitting.at(1)));
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(SyncName{Str("C")}), SyncName2Str(splitting.at(2)));
#endif
}

void TestUtility::testComputeSyncNameNormalizations() {
    const SyncName name = Str("éèä");
    const auto normalizations = CommonUtility::computeSyncNameNormalizations(name);
    CPPUNIT_ASSERT_EQUAL(size_t{2}, normalizations.size());

    SyncName nfcName;
    (void) CommonUtility::normalizedSyncName(name, nfcName, UnicodeNormalization::NFC);
    CPPUNIT_ASSERT(normalizations.contains(nfcName));

    SyncName nfdName;
    (void) CommonUtility::normalizedSyncName(name, nfdName, UnicodeNormalization::NFD);
    CPPUNIT_ASSERT(normalizations.contains(nfdName));
}

namespace {
SyncNameSet computeExpectedPathNormalizations() {
    SyncName nfcName;
    (void) CommonUtility::normalizedSyncName(Str("é"), nfcName, UnicodeNormalization::NFC);

    SyncName nfdName;
    (void) CommonUtility::normalizedSyncName(Str("é"), nfdName, UnicodeNormalization::NFD);

    SyncNameSet result;
    for (const auto &n1: {nfcName, nfdName}) {
        for (const auto &n2: {nfcName, nfdName}) {
            for (const auto &n3: {nfcName, nfdName}) {
                SyncName concatenated =
                        n1 + CommonUtility::preferredPathSeparator() + n2 + CommonUtility::preferredPathSeparator() + n3;
                (void) result.emplace(concatenated);
            }
        }
    }

    return result;
}
} // namespace

void TestUtility::testComputePathNormalizations() {
    const SyncName path1 = Str("/é/è");
    auto normalizations = CommonUtility::computePathNormalizations(path1);
    CPPUNIT_ASSERT_EQUAL(size_t{4}, normalizations.size());

    const SyncName path2 = Str("à/é/");
    normalizations = CommonUtility::computePathNormalizations(path2);
    CPPUNIT_ASSERT_EQUAL(size_t{4}, normalizations.size());

    const SyncName path3 = Str("é/é/é");
    normalizations = CommonUtility::computePathNormalizations(path3);
    CPPUNIT_ASSERT_EQUAL(size_t{8}, normalizations.size());
    CPPUNIT_ASSERT(computeExpectedPathNormalizations() == normalizations);

#if defined(KD_WINDOWS)
    const SyncName path4 = Str("é/é\\é");
    normalizations = CommonUtility::computePathNormalizations(path4);
    CPPUNIT_ASSERT_EQUAL(size_t{8}, normalizations.size());
    CPPUNIT_ASSERT(computeExpectedPathNormalizations() == normalizations);
#endif
}

void TestUtility::testStartsWith() {
    CPPUNIT_ASSERT(CommonUtility::startsWith(SyncName(Str("abcdefg")), SyncName(Str("abcd"))));
    CPPUNIT_ASSERT(!CommonUtility::startsWith(SyncName(Str("abcdefg")), SyncName(Str("ABCD"))));
}

void TestUtility::testStartsWithInsensitive() {
    CPPUNIT_ASSERT(CommonUtility::startsWithInsensitive(SyncName(Str("abcdefg")), SyncName(Str("aBcD"))));
    CPPUNIT_ASSERT(CommonUtility::startsWithInsensitive(SyncName(Str("abcdefg")), SyncName(Str("ABCD"))));
}

void TestUtility::testEndsWith() {
    CPPUNIT_ASSERT(CommonUtility::endsWith(SyncName(Str("abcdefg")), SyncName(Str("defg"))));
    CPPUNIT_ASSERT(!CommonUtility::endsWith(SyncName(Str("abcdefg")), SyncName(Str("abc"))));
    CPPUNIT_ASSERT(!CommonUtility::endsWith(SyncName(Str("abcdefg")), SyncName(Str("dEfG"))));
}

void TestUtility::testEndsWithInsensitive() {
    CPPUNIT_ASSERT(CommonUtility::endsWithInsensitive(SyncName(Str("abcdefg")), SyncName(Str("defg"))));
    CPPUNIT_ASSERT(!CommonUtility::endsWithInsensitive(SyncName(Str("abcdefg")), SyncName(Str("abc"))));
    CPPUNIT_ASSERT(CommonUtility::endsWithInsensitive(SyncName(Str("abcdefg")), SyncName(Str("dEfG"))));
}

void TestUtility::testContains() {
    CPPUNIT_ASSERT(!CommonUtility::contains("abcdefg", ""));
    CPPUNIT_ASSERT(!CommonUtility::contains("", "defg"));
    CPPUNIT_ASSERT(CommonUtility::contains("abcdefg", "defg"));
    CPPUNIT_ASSERT(CommonUtility::contains("defgabc", "defg"));
    CPPUNIT_ASSERT(!CommonUtility::contains("abcdefg", "hij"));
    CPPUNIT_ASSERT(!CommonUtility::contains("abcdefg", "abcdefgh"));
    CPPUNIT_ASSERT(!CommonUtility::contains("abcdefg", "DEFG"));
    CPPUNIT_ASSERT(!CommonUtility::contains("ABCDEFG", "defg"));
    CPPUNIT_ASSERT(CommonUtility::contains("ABCDEFG", "DEFG"));

    CPPUNIT_ASSERT(!CommonUtility::containsInsensitive("abcdefg", ""));
    CPPUNIT_ASSERT(!CommonUtility::containsInsensitive("", "defg"));
    CPPUNIT_ASSERT(CommonUtility::containsInsensitive("abcdefg", "defg"));
    CPPUNIT_ASSERT(CommonUtility::containsInsensitive("defgabc", "defg"));
    CPPUNIT_ASSERT(!CommonUtility::containsInsensitive("abcdefg", "hij"));
    CPPUNIT_ASSERT(!CommonUtility::containsInsensitive("abcdefg", "abcdefgh"));
    CPPUNIT_ASSERT(CommonUtility::containsInsensitive("abcdefg", "DEFG"));
    CPPUNIT_ASSERT(CommonUtility::containsInsensitive("ABCDEFG", "defg"));
    CPPUNIT_ASSERT(CommonUtility::containsInsensitive("ABCDEFG", "DEFG"));

    CPPUNIT_ASSERT(!CommonUtility::contains(SyncName(Str("abcdefg")), SyncName(Str(""))));
    CPPUNIT_ASSERT(!CommonUtility::contains(SyncName(Str("")), SyncName(Str("defg"))));
    CPPUNIT_ASSERT(CommonUtility::contains(SyncName(Str("abcdefg")), SyncName(Str("defg"))));
    CPPUNIT_ASSERT(CommonUtility::contains(SyncName(Str("defgabc")), SyncName(Str("defg"))));
    CPPUNIT_ASSERT(!CommonUtility::contains(SyncName(Str("abcdefg")), SyncName(Str("hij"))));
    CPPUNIT_ASSERT(!CommonUtility::contains(SyncName(Str("abcdefg")), SyncName(Str("abcdefgh"))));
    CPPUNIT_ASSERT(!CommonUtility::contains(SyncName(Str("abcdefg")), SyncName(Str("DEFG"))));
    CPPUNIT_ASSERT(!CommonUtility::contains(SyncName(Str("ABCDEFG")), SyncName(Str("defg"))));
    CPPUNIT_ASSERT(CommonUtility::contains(SyncName(Str("ABCDEFG")), SyncName(Str("DEFG"))));

    CPPUNIT_ASSERT(!CommonUtility::containsInsensitive(SyncName(Str("abcdefg")), SyncName(Str(""))));
    CPPUNIT_ASSERT(!CommonUtility::containsInsensitive(SyncName(Str("")), SyncName(Str("defg"))));
    CPPUNIT_ASSERT(CommonUtility::containsInsensitive(SyncName(Str("abcdefg")), SyncName(Str("defg"))));
    CPPUNIT_ASSERT(CommonUtility::containsInsensitive(SyncName(Str("defgabc")), SyncName(Str("defg"))));
    CPPUNIT_ASSERT(!CommonUtility::containsInsensitive(SyncName(Str("abcdefg")), SyncName(Str("hij"))));
    CPPUNIT_ASSERT(!CommonUtility::containsInsensitive(SyncName(Str("abcdefg")), SyncName(Str("abcdefgh"))));
    CPPUNIT_ASSERT(CommonUtility::containsInsensitive(SyncName(Str("abcdefg")), SyncName(Str("DEFG"))));
    CPPUNIT_ASSERT(CommonUtility::containsInsensitive(SyncName(Str("ABCDEFG")), SyncName(Str("defg"))));
    CPPUNIT_ASSERT(CommonUtility::containsInsensitive(SyncName(Str("ABCDEFG")), SyncName(Str("DEFG"))));
}

void TestUtility::testToUpper() {
    CPPUNIT_ASSERT_EQUAL(std::string("ABC"), CommonUtility::toUpper("abc"));
    CPPUNIT_ASSERT_EQUAL(std::string("ABC"), CommonUtility::toUpper("ABC"));
    CPPUNIT_ASSERT_EQUAL(std::string("ABC"), CommonUtility::toUpper("AbC"));
    CPPUNIT_ASSERT_EQUAL(std::string(""), CommonUtility::toUpper(""));
    CPPUNIT_ASSERT_EQUAL(std::string("123"), CommonUtility::toUpper("123"));

    CPPUNIT_ASSERT_EQUAL(std::string("²&é~\"#'{([-|`è_\\ç^à@)]}=+*ù%µ£¤§:;,!.?/"),
                         CommonUtility::toUpper("²&é~\"#'{([-|`è_\\ç^à@)]}=+*ù%µ£¤§:;,!.?/"));
}

void TestUtility::testToLower() {
    CPPUNIT_ASSERT_EQUAL(std::string("abc"), CommonUtility::toLower("abc"));
    CPPUNIT_ASSERT_EQUAL(std::string("abc"), CommonUtility::toLower("ABC"));
    CPPUNIT_ASSERT_EQUAL(std::string("abc"), CommonUtility::toLower("AbC"));
    CPPUNIT_ASSERT_EQUAL(std::string(""), CommonUtility::toLower(""));
    CPPUNIT_ASSERT_EQUAL(std::string("123"), CommonUtility::toLower("123"));

    CPPUNIT_ASSERT_EQUAL(std::string("²&é~\"#'{([-|`è_\\ç^à@)]}=+*ù%µ£¤§:;,!.?/"),
                         CommonUtility::toUpper("²&é~\"#'{([-|`è_\\ç^à@)]}=+*ù%µ£¤§:;,!.?/"));
}

void TestUtility::testIsSafeItemName() {
    CPPUNIT_ASSERT(CommonUtility::isSafeItemName(Str("file.txt")));
    CPPUNIT_ASSERT(CommonUtility::isSafeItemName(Str("...")));
    CPPUNIT_ASSERT(CommonUtility::isSafeItemName(Str("..a")));
    CPPUNIT_ASSERT(CommonUtility::isSafeItemName(Str(" ")));

    CPPUNIT_ASSERT(!CommonUtility::isSafeItemName(Str("")));
    CPPUNIT_ASSERT(!CommonUtility::isSafeItemName(Str(".")));
    CPPUNIT_ASSERT(!CommonUtility::isSafeItemName(Str("..")));
    CPPUNIT_ASSERT(!CommonUtility::isSafeItemName(Str("a/b")));
    // Native APIs truncate at the NUL character: "..\0x" would resolve to the parent directory.
    CPPUNIT_ASSERT(!CommonUtility::isSafeItemName(SyncName(Str("..\0x"), 4)));
    CPPUNIT_ASSERT(!CommonUtility::isSafeItemName(SyncName(Str("a\0"), 2)));
#if defined(KD_WINDOWS)
    CPPUNIT_ASSERT(!CommonUtility::isSafeItemName(Str("a\\b")));
#else
    CPPUNIT_ASSERT(CommonUtility::isSafeItemName(Str("a\\b")));
#endif
}

void TestUtility::testFixUnsafeName() {
    const auto fixUnsafeName = [](SyncName name) {
        CommonUtility::fixUnsafeName(name);
        return name;
    };

    // Names without unsafe characters are left unchanged.
    CPPUNIT_ASSERT_EQUAL(std::string("test.txt"), SyncName2Str(fixUnsafeName(Str("test.txt"))));
    CPPUNIT_ASSERT_EQUAL(std::string(".."), SyncName2Str(fixUnsafeName(Str(".."))));
    CPPUNIT_ASSERT_EQUAL(std::string(""), SyncName2Str(fixUnsafeName(SyncName())));

    // The NUL character is escaped to prevent truncation by native APIs, and the '/' character to prevent path
    // traversal, so that "..\0x" cannot resolve to the sync root and "a/b" to a nested path.
    CPPUNIT_ASSERT_EQUAL(std::string("..%0x"), SyncName2Str(fixUnsafeName(SyncName(Str("..\0x"), 4))));
    CPPUNIT_ASSERT_EQUAL(std::string("Documents%0"), SyncName2Str(fixUnsafeName(SyncName(Str("Documents\0"), 10))));
    CPPUNIT_ASSERT_EQUAL(std::string("a%2fb"), SyncName2Str(fixUnsafeName(Str("a/b"))));

    // Regression test: every occurrence of an unsafe character is replaced.
    CPPUNIT_ASSERT_EQUAL(std::string("a%2fb%2fc"), SyncName2Str(fixUnsafeName(Str("a/b/c"))));

    // The '%' character is not escaped, so already escaped names are left unchanged.
    CPPUNIT_ASSERT_EQUAL(std::string("a%2fb"), SyncName2Str(fixUnsafeName(Str("a%2fb"))));

#if defined(KD_WINDOWS)
    CPPUNIT_ASSERT_EQUAL(std::string("a%5cb"), SyncName2Str(fixUnsafeName(Str("a\\b"))));
    CPPUNIT_ASSERT_EQUAL(std::string("a%3ab"), SyncName2Str(fixUnsafeName(Str("a:b"))));
#endif
}

void TestUtility::testFixUnsafeNameFromPath() {
    const auto fixUnsafeNameFromPath = [](SyncName path) {
        CommonUtility::fixUnsafeNameFromPath(path);
        return path;
    };

    // Paths without unsafe characters are left unchanged, including their leading and trailing separators.
    CPPUNIT_ASSERT_EQUAL(std::string(""), SyncName2Str(fixUnsafeNameFromPath(SyncName())));
    CPPUNIT_ASSERT_EQUAL(std::string("/"), SyncName2Str(fixUnsafeNameFromPath(Str("/"))));
    CPPUNIT_ASSERT_EQUAL(std::string("/Private/Docs/file.txt"),
                         SyncName2Str(fixUnsafeNameFromPath(Str("/Private/Docs/file.txt"))));
    CPPUNIT_ASSERT_EQUAL(std::string("/Private/Docs/"), SyncName2Str(fixUnsafeNameFromPath(Str("/Private/Docs/"))));

    // Regression test: the '/' separators are not escaped, so that the root translation of the API path still applies.
    // Every component is escaped, not only the last one, because the remote observer escapes the directory names too.
    CPPUNIT_ASSERT_EQUAL(std::string("/Private/Do%0cs/file%0.txt"),
                         SyncName2Str(fixUnsafeNameFromPath(SyncName(Str("/Private/Do\0cs/file\0.txt"), 24))));

#if defined(KD_WINDOWS)
    // On Windows, '\' is part of a remote name, not a separator: it is escaped and the separators stay '/'.
    CPPUNIT_ASSERT_EQUAL(std::string("/Private/a%3ab/c%5cd.txt"),
                         SyncName2Str(fixUnsafeNameFromPath(Str("/Private/a:b/c\\d.txt"))));
#else
    CPPUNIT_ASSERT_EQUAL(std::string("/Private/a:b/c\\d.txt"), SyncName2Str(fixUnsafeNameFromPath(Str("/Private/a:b/c\\d.txt"))));
#endif
}

void TestUtility::testIsSameOrParentPath() {
    CPPUNIT_ASSERT(!CommonUtility::isDescendantOrEqual("", "a"));
    CPPUNIT_ASSERT(!CommonUtility::isDescendantOrEqual("a", "a/b"));
    CPPUNIT_ASSERT(!CommonUtility::isDescendantOrEqual("a", "a/b/c"));
    CPPUNIT_ASSERT(!CommonUtility::isDescendantOrEqual("a/b", "a/b/c"));
    CPPUNIT_ASSERT(!CommonUtility::isDescendantOrEqual("a/b/c", "a/b/c1"));
    CPPUNIT_ASSERT(!CommonUtility::isDescendantOrEqual("a/b/c1", "a/b/c"));
    CPPUNIT_ASSERT(!CommonUtility::isDescendantOrEqual("/a/b/c", "a/b/c"));

    CPPUNIT_ASSERT(CommonUtility::isDescendantOrEqual("", ""));
    CPPUNIT_ASSERT(CommonUtility::isDescendantOrEqual("a/b/c", "a/b/c"));
    CPPUNIT_ASSERT(CommonUtility::isDescendantOrEqual("a", ""));
    CPPUNIT_ASSERT(CommonUtility::isDescendantOrEqual("a/b/c", "a/b"));
    CPPUNIT_ASSERT(CommonUtility::isDescendantOrEqual("a/b/c", "a"));
}

void TestUtility::testModificationTimesAreEqual() {
    const SyncPath path = std::filesystem::temp_directory_path();
    std::string fsType;
    const std::string effectiveFsType = CommonUtility::fileSystemType(path, fsType);
    bool expectTolerance = effectiveFsType == fsType::FAT;
#if defined(KD_WINDOWS)
    expectTolerance = expectTolerance || effectiveFsType == fsType::EXFAT;
#endif

    CPPUNIT_ASSERT(CommonUtility::modificationTimesAreEqual(path, 100, 100));
    CPPUNIT_ASSERT_EQUAL(expectTolerance, CommonUtility::modificationTimesAreEqual(path, 100, 101));
    CPPUNIT_ASSERT_EQUAL(expectTolerance, CommonUtility::modificationTimesAreEqual(path, 101, 100));
    CPPUNIT_ASSERT(!CommonUtility::modificationTimesAreEqual(path, 100, 102));
}

void TestUtility::testModificationTimesAreEqualForFileSystem() {
    const auto timesEqual = [](const std::string &type, SyncTime time1, SyncTime time2) {
        return CommonUtility::modificationTimesAreEqualForFileSystem(type, time1, time2);
    };

    CPPUNIT_ASSERT(timesEqual(fsType::FAT, 100, 101));
    CPPUNIT_ASSERT(timesEqual(fsType::FAT, 101, 100));
    CPPUNIT_ASSERT(!timesEqual(fsType::FAT, 100, 102));

    CPPUNIT_ASSERT(timesEqual(fsType::EXFAT, 100, 100));
#if defined(KD_WINDOWS)
    CPPUNIT_ASSERT(timesEqual(fsType::EXFAT, 100, 101));
    CPPUNIT_ASSERT(timesEqual(fsType::EXFAT, 101, 100));
#else
    CPPUNIT_ASSERT(!timesEqual(fsType::EXFAT, 100, 101));
    CPPUNIT_ASSERT(!timesEqual(fsType::EXFAT, 101, 100));
#endif
    CPPUNIT_ASSERT(!timesEqual(fsType::EXFAT, 100, 102));

    CPPUNIT_ASSERT(timesEqual(fsType::NTFS, 100, 100));
    CPPUNIT_ASSERT(!timesEqual(fsType::NTFS, 100, 101));
    CPPUNIT_ASSERT(!timesEqual(fsType::NTFS, 101, 100));
}

void TestUtility::testFileSystemInfo() {
    std::string fsType;
    SyncPath mountPoint;
#if defined(KD_MACOS)
    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/", fsType, mountPoint) && CommonUtility::toUpper(fsType) == fsType::APFS &&
                   mountPoint == "/");
    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo(std::filesystem::weakly_canonical("."), fsType, mountPoint) &&
                   CommonUtility::toUpper(fsType) == fsType::APFS && mountPoint == "/");
    // TODO: implement these tests on the CI.
    // External disk.
    /*
    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/Volumes/EXFAT PART", fsType, mountPoint) && fsType ==
    "exfat" && mountPoint == "/Volumes/EXFAT PART");

    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/Volumes/FAT PART", fsType, mountPoint) && fsType ==
    fsType::FAT && mountPoint == "/Volumes/FAT PART");
    */
    // AppleVirtIOFS (Parallels Desktop shared folder for instance).
    /*
    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/Volumes/My Shared Files/Volumes/APFS PART", fsType, mountPoint) &&
                   fsType == "AppleVirtIOFS" && mountPoint == "/Volumes/My Shared Files");

    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/Volumes/My Shared Files/Volumes/EXFAT PART", fsType, mountPoint) &&
                   fsType == "AppleVirtIOFS" && mountPoint == "/Volumes/My Shared Files");

    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/Volumes/My Shared Files/Volumes/FAT PART", fsType, mountPoint) &&
                   fsType == "AppleVirtIOFS" && mountPoint == "/Volumes/My Shared Files");
    */
#elif defined(KD_WINDOWS)
    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo(std::filesystem::temp_directory_path(), fsType, mountPoint) &&
                   fsType == fsType::NTFS && mountPoint == R"(C:\)");
    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo(R"(C:\)", fsType, mountPoint) && fsType == fsType::NTFS &&
                   mountPoint == R"(C:\)");
    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo(R"(C:\windows)", fsType, mountPoint) && fsType == fsType::NTFS &&
                   mountPoint == R"(C:\)");
#else
    // /!\ Docker containers use overlayfs
    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/", fsType, mountPoint) &&
                   (fsType == fsType::EXT234 || fsType == "OVERLAYFS") && mountPoint == "/");

    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo(std::filesystem::weakly_canonical("."), fsType, mountPoint) &&
                   (fsType == fsType::EXT234 || fsType == "OVERLAYFS"));

    const bool mandatory = false;
    const auto extendedTestsMountPoint = testhelpers::loadEnvVariable("KDRIVE_LINUX_CI_EXTENDED_TEST_MOUNT_POINT", mandatory);
    CPPUNIT_ASSERT(mountPoint == "/" || (!extendedTestsMountPoint.empty() && mountPoint == extendedTestsMountPoint));

    // TODO: implement these tests on the CI.
    // External disk.
    /*
    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/media/parallels/EXFAT PART/toto.txt", fsType, mountPoint) &&
                   fsType == fsType::EXFAT && mountPoint == "/media/parallels/EXFAT PART");

    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/media/parallels/FAT PART", fsType, mountPoint) &&
                   fsType == fsType::FAT && mountPoint == "/media/parallels/FAT PART");
    */
    // Fuse (Parallels Desktop shared folder for instance).
    /*
    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/media/psf/EXFAT PART", fsType, mountPoint) &&
                   fsType == "FUSE" && mountPoint == "/media/psf/EXFAT PART");

    CPPUNIT_ASSERT(CommonUtility::fileSystemInfo("/media/psf/FAT PART", fsType, mountPoint) &&
                   fsType == "FUSE" && mountPoint == "/media/psf/FAT PART");
    */
#endif
}

void TestUtility::testFileSystemType() {
    std::string fsType;
#if defined(KD_MACOS)
    CPPUNIT_ASSERT_EQUAL(fsType::APFS, CommonUtility::fileSystemType("/", fsType));
    CPPUNIT_ASSERT_EQUAL(fsType::APFS, fsType);
    CPPUNIT_ASSERT_EQUAL(fsType::APFS, CommonUtility::fileSystemType(std::filesystem::weakly_canonical("."), fsType));
    CPPUNIT_ASSERT_EQUAL(fsType::APFS, fsType);
    // TODO: implement these tests on the CI.
    // External disk.
    /*
    CPPUNIT_ASSERT_EQUAL(fsType::EXFAT,
                         CommonUtility::fileSystemType("/Volumes/EXFAT PART", CommonUtility::UseCache::No));

    CPPUNIT_ASSERT_EQUAL(fsType::EXFAT, CommonUtility::fileSystemType("/Volumes/EXFAT PART"));

    CPPUNIT_ASSERT_EQUAL(fsType::FAT,
                         CommonUtility::fileSystemType("/Volumes/FAT PART", CommonUtility::UseCache::No));

    CPPUNIT_ASSERT_EQUAL(fsType::FAT, CommonUtility::fileSystemType("/Volumes/FAT PART"));
    */
    // AppleVirtIOFS (Parallels Desktop shared folder for instance).
    /*
    CPPUNIT_ASSERT_EQUAL(fsType::APFS,
                         CommonUtility::fileSystemType("/Volumes/My Shared Files/Volumes/APFS PART", fsType,
                                                       CommonUtility::UseCache::No));

    CPPUNIT_ASSERT_EQUAL(std::string("APPLEVIRTIOFS"), fsType);

    CPPUNIT_ASSERT_EQUAL(fsType::APFS,
                         CommonUtility::fileSystemType("/Volumes/My Shared Files/Volumes/APFS PART", fsType));

    CPPUNIT_ASSERT_EQUAL(std::string("APPLEVIRTIOFS"), fsType);

    CPPUNIT_ASSERT_EQUAL(fsType::APFS,
                         CommonUtility::fileSystemType("/Volumes/My Shared Files/Volumes/EXFAT PART", fsType,
                                                       CommonUtility::UseCache::No));

    CPPUNIT_ASSERT_EQUAL(std::string("APPLEVIRTIOFS"), fsType);

    CPPUNIT_ASSERT_EQUAL(fsType::APFS,
                         CommonUtility::fileSystemType("/Volumes/My Shared Files/Volumes/EXFAT PART", fsType));

    CPPUNIT_ASSERT_EQUAL(std::string("APPLEVIRTIOFS"), fsType);

    CPPUNIT_ASSERT_EQUAL(fsType::APFS,
                         CommonUtility::fileSystemType("/Volumes/My Shared Files/Volumes/FAT PART", fsType,
                                                       CommonUtility::UseCache::No));

    CPPUNIT_ASSERT_EQUAL(std::string("APPLEVIRTIOFS"), fsType);
    */
#elif defined(KD_WINDOWS)
    CPPUNIT_ASSERT_EQUAL(fsType::NTFS, CommonUtility::fileSystemType("C:\\", fsType));
    CPPUNIT_ASSERT_EQUAL(fsType::NTFS, fsType);
#else
    // /!\ Docker containers use overlayfs
    CPPUNIT_ASSERT_EQUAL(fsType::EXT234, CommonUtility::fileSystemType("/", fsType));
    CPPUNIT_ASSERT(fsType == fsType::EXT234 || fsType == "OVERLAYFS");
    CPPUNIT_ASSERT_EQUAL(fsType::EXT234, CommonUtility::fileSystemType(std::filesystem::weakly_canonical("."), fsType));
    CPPUNIT_ASSERT(fsType == fsType::EXT234 || fsType == "OVERLAYFS");
    // TODO: implement these tests on the CI.
    // External disk.
    /*
    CPPUNIT_ASSERT_EQUAL(
            fsType::EXFAT,
            CommonUtility::fileSystemType("/media/parallels/EXFAT PART", CommonUtility::UseCache::No));

    CPPUNIT_ASSERT_EQUAL(fsType::EXFAT,
                         CommonUtility::fileSystemType("/media/parallels/EXFAT PART"));

    CPPUNIT_ASSERT_EQUAL(fsType::FAT,
                         CommonUtility::fileSystemType("/media/parallels/FAT PART", CommonUtility::UseCache::No));

    CPPUNIT_ASSERT_EQUAL(fsType::FAT, CommonUtility::fileSystemType("/media/parallels/FAT PART"));
    */
    // Fuse (Parallels Desktop shared folder for instance).
    /*
    CPPUNIT_ASSERT_EQUAL(fsType::EXFAT,
                         CommonUtility::fileSystemType("/media/psf/EXFAT PART", CommonUtility::UseCache::No));

    CPPUNIT_ASSERT_EQUAL(fsType::FAT,
                         CommonUtility::fileSystemType("/media/psf/FAT PART", CommonUtility::UseCache::No));
    */
#endif
}

void TestUtility::testS2ws() {
    CPPUNIT_ASSERT(CommonUtility::s2ws("abcd") == L"abcd");
    CPPUNIT_ASSERT(CommonUtility::s2ws("éèêà") == L"éèêà");
}

void TestUtility::testWs2s() {
    CPPUNIT_ASSERT(CommonUtility::ws2s(L"abcd") == "abcd");
    CPPUNIT_ASSERT(CommonUtility::ws2s(L"éèêà") == "éèêà");
}

void TestUtility::testLtrim() {
    CPPUNIT_ASSERT(CommonUtility::ltrim("    ab    cd    ") == "ab    cd    ");
}

void TestUtility::testRtrim() {
    CPPUNIT_ASSERT(CommonUtility::rtrim("    ab    cd    ") == "    ab    cd");
}

void TestUtility::testTrim() {
    CPPUNIT_ASSERT(CommonUtility::trim("    ab    cd    ") == "ab    cd");
}

void TestUtility::testReadValueFromStruct() {
    // Insert data
    Poco::DynamicStruct dstruct;
    (void) dstruct.insert("intValue", 666);

    (void) dstruct.insert("floatValue", 123.456f);

    std::string base64StrValue;
    CommonUtility::convertToBase64Str("yxcv", base64StrValue);
    (void) dstruct.insert("strValue", base64StrValue);

    std::string base64WStrValue;
    CommonUtility::convertToBase64Str(L"asdf", base64WStrValue);
    (void) dstruct.insert("wstrValue", base64WStrValue);

    std::string blobStr("0123456789abcdefghijklmnopqrtsuvwxyz");
    std::string base64BlobStr;
    CommonUtility::convertToBase64Str(blobStr, base64BlobStr);
    (void) dstruct.insert("blobValue", base64BlobStr);

    (void) dstruct.insert("boolValue", true);

    Poco::DynamicStruct structValue;
    (void) structValue.insert("intValue", 12345);
    CommonUtility::convertToBase64Str("qwertz", base64StrValue);
    (void) structValue.insert("strValue", base64StrValue);
    (void) dstruct.insert("structValue", structValue);

    const Poco::Dynamic::Array intValues{999, 888, 777};
    (void) dstruct.insert("intValues", intValues);

    Poco::Dynamic::Array strValues;
    CommonUtility::convertToBase64Str("éééé", base64StrValue);
    (void) strValues.emplace_back(base64StrValue);
    CommonUtility::convertToBase64Str("àààà", base64StrValue);
    (void) strValues.emplace_back(base64StrValue);
    (void) dstruct.insert("strValues", strValues);

    Poco::Dynamic::Array structValues;
    (void) structValues.emplace_back(structValue);
    structValue["intValue"] = 67890;
    CommonUtility::convertToBase64Str("ztrewq", base64StrValue);
    structValue["strValue"] = base64StrValue;
    (void) structValues.emplace_back(structValue);
    (void) dstruct.insert("structValues", structValues);

    // Read data
    try {
        int intValue = 0;
        CommonUtility::readValueFromStruct(dstruct, "intValue", intValue);
        CPPUNIT_ASSERT(intValue == 666);

        float floatValue = 0.0f;
        CommonUtility::readValueFromStruct(dstruct, "floatValue", floatValue);
        CPPUNIT_ASSERT(floatValue == 123.456f);

        std::string strValue;
        CommonUtility::readValueFromStruct(dstruct, "strValue", strValue);
        CPPUNIT_ASSERT(strValue == "yxcv");

        std::wstring wstrValue;
        CommonUtility::readValueFromStruct(dstruct, "wstrValue", wstrValue);
        CPPUNIT_ASSERT(wstrValue == L"asdf");

        CommBLOB blobValue;
        (void) std::copy(blobStr.begin(), blobStr.end(), std::back_inserter(blobValue));
        CommBLOB blobValue2;
        CommonUtility::readValueFromStruct(dstruct, "blobValue", blobValue2);
        CPPUNIT_ASSERT(blobValue2 == blobValue);

        bool boolValue = false;
        CommonUtility::readValueFromStruct(dstruct, "boolValue", boolValue);
        CPPUNIT_ASSERT(boolValue == true);

        struct Dummy {
                int intValue;
                std::string strValue;
        };

        const std::function<Dummy(const Poco::Dynamic::Var &)> dynamicVar2Dummy = [](const Poco::Dynamic::Var &value) {
            assert(value.isStruct());
            const auto &structValue = value.extract<Poco::DynamicStruct>();
            Dummy dummy;
            CommonUtility::readValueFromStruct(structValue, "intValue", dummy.intValue);
            CommonUtility::readValueFromStruct(structValue, "strValue", dummy.strValue);
            return dummy;
        };

        Dummy dummyValue;
        CommonUtility::readValueFromStruct(dstruct, "structValue", dummyValue, dynamicVar2Dummy);
        CPPUNIT_ASSERT(dummyValue.intValue == 12345);
        CPPUNIT_ASSERT(dummyValue.strValue == "qwertz");

        std::vector<int> intValues2;
        CommonUtility::readValuesFromStruct(dstruct, "intValues", intValues2);
        CPPUNIT_ASSERT(intValues2.size() == 3);
        CPPUNIT_ASSERT(intValues2[0] == 999);
        CPPUNIT_ASSERT(intValues2[1] == 888);
        CPPUNIT_ASSERT(intValues2[2] == 777);

        std::vector<std::string> strValues2;
        CommonUtility::readValuesFromStruct(dstruct, "strValues", strValues2);
        CPPUNIT_ASSERT(strValues2.size() == 2);
        CPPUNIT_ASSERT(strValues2[0] == "éééé");
        CPPUNIT_ASSERT(strValues2[1] == "àààà");

        std::vector<Dummy> dummyValues;
        CommonUtility::readValuesFromStruct(dstruct, "structValues", dummyValues, dynamicVar2Dummy);
        CPPUNIT_ASSERT(dummyValues.size() == 2);
        CPPUNIT_ASSERT(dummyValues[0].intValue == 12345);
        CPPUNIT_ASSERT(dummyValues[0].strValue == "qwertz");
        CPPUNIT_ASSERT(dummyValues[1].intValue == 67890);
        CPPUNIT_ASSERT(dummyValues[1].strValue == "ztrewq");
    } catch (const std::exception &e) {
        CPPUNIT_ASSERT(false);
    }
}

void TestUtility::testWriteValueToStruct() {
    // Insert data
    Poco::DynamicStruct dstruct;
    CommonUtility::writeValueToStruct(dstruct, "intValue", 555);
    CommonUtility::writeValueToStruct(dstruct, "floatValue", 111.222f);
    CommonUtility::writeValueToStruct(dstruct, "strValue", "mnbvc");
    CommonUtility::writeValueToStruct(dstruct, "wstrValue", L"lkjhgf");

    std::string blobStr("0123456789abcdefghijklmnopqrtsuvwxyz");
    CommBLOB blob;
    (void) std::copy(blobStr.begin(), blobStr.end(), std::back_inserter(blob));
    CommonUtility::writeValueToStruct(dstruct, "blobValue", blob);

    CommonUtility::writeValueToStruct(dstruct, "boolValue", true);


    struct Dummy {
            int intValue;
            std::string strValue;
    };

    const std::function<Poco::Dynamic::Var(const Dummy &)> dummy2DynamicVar = [](const Dummy &value) {
        Poco::DynamicStruct structValue;
        CommonUtility::writeValueToStruct(structValue, "intValue", value.intValue);
        CommonUtility::writeValueToStruct(structValue, "strValue", value.strValue);
        return structValue;
    };

    const Dummy dummyValue = {4444, "poiuz"};
    CommonUtility::writeValueToStruct(dstruct, "dummyValue", dummyValue, dummy2DynamicVar);

    const std::vector<int> intValues{987, 654};
    CommonUtility::writeValuesToStruct(dstruct, "intValues", intValues);

    const std::vector<std::string> strValues{"èéàèéà", "öööö"};
    CommonUtility::writeValuesToStruct(dstruct, "strValues", strValues);

    const std::vector<Dummy> dummyValues{{4444, "poiuz"}, {3333, "lkjhg"}};
    CommonUtility::writeValuesToStruct(dstruct, "dummyValues", dummyValues, dummy2DynamicVar);

    const std::unordered_map<std::string, std::string, StringHashFunction, std::equal_to<>> table = {{"first_name", "john"},
                                                                                                     {"family_name", "does"}};
    CommonUtility::writeValuesToStruct(dstruct, "table", table);

    // Read data
    CPPUNIT_ASSERT(dstruct["intValue"] == 555);
    CPPUNIT_ASSERT(dstruct["floatValue"] == 111.222f);

    std::string base64StrValue;
    CommonUtility::convertToBase64Str("mnbvc", base64StrValue);
    CPPUNIT_ASSERT(dstruct["strValue"] == base64StrValue);

    CommonUtility::convertToBase64Str(L"lkjhgf", base64StrValue);
    CPPUNIT_ASSERT(dstruct["wstrValue"] == base64StrValue);

    std::string base64BlobValue;
    CommonUtility::convertToBase64Str(blobStr, base64BlobValue);
    CPPUNIT_ASSERT(dstruct["blobValue"] == base64BlobValue);

    CPPUNIT_ASSERT(dstruct["boolValue"] == true);

    CPPUNIT_ASSERT(dstruct["dummyValue"].isStruct());
    CPPUNIT_ASSERT(dstruct["dummyValue"].size() == 2);
    CPPUNIT_ASSERT(dstruct["dummyValue"]["intValue"] == 4444);
    CommonUtility::convertToBase64Str("poiuz", base64StrValue);
    CPPUNIT_ASSERT(dstruct["dummyValue"]["strValue"] == base64StrValue);

    CPPUNIT_ASSERT(dstruct["intValues"].isArray());
    CPPUNIT_ASSERT(dstruct["intValues"].size() == 2);
    Poco::Dynamic::Array intArr = dstruct["intValues"].extract<Poco::Dynamic::Array>();
    CPPUNIT_ASSERT(intArr[0] == 987);
    CPPUNIT_ASSERT(intArr[1] == 654);

    CPPUNIT_ASSERT(dstruct["strValues"].isArray());
    CPPUNIT_ASSERT(dstruct["strValues"].size() == 2);
    Poco::Dynamic::Array strArr = dstruct["strValues"].extract<Poco::Dynamic::Array>();
    CommonUtility::convertToBase64Str("èéàèéà", base64StrValue);
    CPPUNIT_ASSERT(strArr[0] == base64StrValue);
    CommonUtility::convertToBase64Str("öööö", base64StrValue);
    CPPUNIT_ASSERT(strArr[1] == base64StrValue);

    CPPUNIT_ASSERT(dstruct["dummyValues"].isArray());
    CPPUNIT_ASSERT(dstruct["dummyValues"].size() == 2);
    Poco::DynamicStruct dummyStruct = dstruct["dummyValues"][0].extract<Poco::DynamicStruct>();
    CPPUNIT_ASSERT(dummyStruct["intValue"] == 4444);
    CommonUtility::convertToBase64Str("poiuz", base64StrValue);
    CPPUNIT_ASSERT(dummyStruct["strValue"] == base64StrValue);
    dummyStruct = dstruct["dummyValues"][1].extract<Poco::DynamicStruct>();
    CPPUNIT_ASSERT(dummyStruct["intValue"] == 3333);
    CommonUtility::convertToBase64Str("lkjhg", base64StrValue);
    CPPUNIT_ASSERT(dummyStruct["strValue"] == base64StrValue);

    CPPUNIT_ASSERT(dstruct["table"].isStruct());
    CPPUNIT_ASSERT(dstruct["table"].size() == 2);
    Poco::DynamicStruct tableStruct = dstruct["table"].extract<Poco::DynamicStruct>();

    auto toBase64 = [](const std::string &str) {
        std::string base64StrValue;
        CommonUtility::convertToBase64Str(str, base64StrValue);

        return base64StrValue;
    };

    CPPUNIT_ASSERT(tableStruct["first_name"] == toBase64("john"));
    CPPUNIT_ASSERT(tableStruct["family_name"] == toBase64("does"));
}

void TestUtility::testConvertFromBase64Str() {
    std::string value;
    CommonUtility::convertFromBase64Str("YWJjZMOpw6DDqCBmZ2hpams=", value);
    CPPUNIT_ASSERT(value == "abcdéàè fghijk");

    CommonUtility::convertFromBase64Str("5q+P5Liq5Lq66YO95pyJ5LuW55qE5L2c5oiY562W55Wl", value);
    CPPUNIT_ASSERT(value == "每个人都有他的作战策略");

    std::wstring wvalue;
    CommonUtility::convertFromBase64Str("YWJjZMOpw6DDqA==", wvalue);
    CPPUNIT_ASSERT(wvalue == L"abcdéàè");

    CommonUtility::convertFromBase64Str("5q+P5Liq5Lq66YO95pyJ5LuW55qE5L2c5oiY562W55Wl", wvalue);
    CPPUNIT_ASSERT(wvalue == L"每个人都有他的作战策略");

    std::string blobStr("0123456789abcdefg hijklmnopqrtsuvwxyz");
    CommBLOB blob;
    (void) std::copy(blobStr.begin(), blobStr.end(), std::back_inserter(blob));

    CommBLOB blob2;
    CommonUtility::convertFromBase64Str("MDEyMzQ1Njc4OWFiY2RlZmcgaGlqa2xtbm9wcXJ0c3V2d3h5eg==", blob2);
    CPPUNIT_ASSERT(blob == blob2);
}

void TestUtility::testConvertToBase64Str() {
    std::string value;
    CommonUtility::convertToBase64Str("abcdéàè", value);
    CPPUNIT_ASSERT(value == "YWJjZMOpw6DDqA==");

    CommonUtility::convertToBase64Str(
            "0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz",
            value);
    CPPUNIT_ASSERT(value ==
                   "MDEyMzQ1Njc4OWFiY2RlZmdoaWprbG1ub3BxcnN0dXZ3eHl6MDEyMzQ1Njc4OWFiY2RlZmdoaWprbG1ub3BxcnN0dXZ3eHl6MDEyMzQ1Njc4O"
                   "WFiY2RlZmdoaWprbG1ub3BxcnN0dXZ3eHl6");

    CommonUtility::convertToBase64Str("每个人都有他的作战策略", value);
    CPPUNIT_ASSERT(value == "5q+P5Liq5Lq66YO95pyJ5LuW55qE5L2c5oiY562W55Wl");

    CommonUtility::convertToBase64Str(L"abcdéàè", value);
    CPPUNIT_ASSERT(value == "YWJjZMOpw6DDqA==");

    CommonUtility::convertToBase64Str(L"每个人都有他的作战策略", value);
    CPPUNIT_ASSERT(value == "5q+P5Liq5Lq66YO95pyJ5LuW55qE5L2c5oiY562W55Wl");

    std::string blobStr("0123456789abcdefghijklmnopqrtsuvwxyz");
    CommBLOB blob;
    (void) std::copy(blobStr.begin(), blobStr.end(), std::back_inserter(blob));

    CommonUtility::convertToBase64Str(blob, value);
    CPPUNIT_ASSERT(value == "MDEyMzQ1Njc4OWFiY2RlZmdoaWprbG1ub3BxcnRzdXZ3eHl6");

    CommonUtility::convertFromBase64Str(
            R"(iVBORw0KGgoAAAANSUhEUgAAAAEAAAABAQMAAAAl21bKAAAABlBMVEUAAAD///+l2Z/dAAAAAXRSTlMAQObYZgAAAAlwSFlzAAAPYQAAD2EBqD+naQAAAApJREFUCJljYAAAAAIAAfRxZKYAAAAASUVORK5CYII=)",
            blob);
    CommonUtility::convertToBase64Str(blob, value);
    CPPUNIT_ASSERT(
            value ==
            R"(iVBORw0KGgoAAAANSUhEUgAAAAEAAAABAQMAAAAl21bKAAAABlBMVEUAAAD///+l2Z/dAAAAAXRSTlMAQObYZgAAAAlwSFlzAAAPYQAAD2EBqD+naQAAAApJREFUCJljYAAAAAIAAfRxZKYAAAAASUVORK5CYII=)");
}

void TestUtility::isLikeSomeError() {
    std::error_code errorCode = std::make_error_code(std::errc::too_many_symbolic_link_levels);
    CPPUNIT_ASSERT(utility_base::isLikeTooManySymbolicLinkLevelsError(errorCode));

    errorCode = std::make_error_code(std::errc::no_such_file_or_directory);
    CPPUNIT_ASSERT(utility_base::isLikeFileNotFoundError(errorCode));
}

void TestUtility::testTempDirectoryPath() {
    {
        SyncPath tmpPath;
        CPPUNIT_ASSERT(CommonUtility::tempDirectoryPath(tmpPath));
        CPPUNIT_ASSERT(!tmpPath.empty());
    }

    {
        // Saves the current value of "KDRIVE_TMP_PATH".
        const std::string previousPathString = CommonUtility::envVarValue("KDRIVE_TMP_PATH");

        LocalTemporaryDirectory temporaryDirectory;
        const auto pathStringToSet = Path2Str(SyncPath(temporaryDirectory.path() / "testTempDirectoryPath"));
        (void) CommonUtility::setenv("KDRIVE_TMP_PATH", pathStringToSet.c_str(), 1);

        SyncPath tmpPath;
        CPPUNIT_ASSERT(CommonUtility::tempDirectoryPath(tmpPath));
        CPPUNIT_ASSERT_EQUAL(temporaryDirectory.path() / "testTempDirectoryPath", tmpPath);
        CPPUNIT_ASSERT(std::filesystem::exists(tmpPath));

        // Restores previous value.
        (void) CommonUtility::setenv("KDRIVE_TMP_PATH", previousPathString.c_str(), 1);
    }
}

void TestUtility::testLogDirectoryPath() {
    SyncPath logDirPath;
    CPPUNIT_ASSERT(CommonUtility::logDirectoryPath(logDirPath));
    CPPUNIT_ASSERT(!logDirPath.empty());
}

void TestUtility::testPathDepth() {
    CPPUNIT_ASSERT_EQUAL(0, CommonUtility::pathDepth({}));
    CPPUNIT_ASSERT_EQUAL(1, CommonUtility::pathDepth(SyncPath{"/"}));
    CPPUNIT_ASSERT_EQUAL(1, CommonUtility::pathDepth(SyncPath{"A"}));
    CPPUNIT_ASSERT_EQUAL(2, CommonUtility::pathDepth(SyncPath{"A/"}));
    CPPUNIT_ASSERT_EQUAL(2, CommonUtility::pathDepth(SyncPath{"/A"}));
    CPPUNIT_ASSERT_EQUAL(3, CommonUtility::pathDepth(SyncPath{"/A/"}));
    CPPUNIT_ASSERT_EQUAL(2, CommonUtility::pathDepth(SyncPath{"A/B"}));
    CPPUNIT_ASSERT_EQUAL(3, CommonUtility::pathDepth(SyncPath{"A/B/C"}));
    CPPUNIT_ASSERT_EQUAL(4, CommonUtility::pathDepth(SyncPath{"/A/B/C"}));
    CPPUNIT_ASSERT_EQUAL(5, CommonUtility::pathDepth(SyncPath{"/A/B/C/"}));

    SyncPath path;
    for (int i = 1; i < 5; i++) {
        path /= "dir";
        CPPUNIT_ASSERT_EQUAL(i, CommonUtility::pathDepth(path));
    }
}

void TestUtility::testHomeDirectoryPath() {
    SyncPath homePath;
    const auto exitInfo = CommonUtility::homeDirectoryPath(homePath);
    const std::string failureMessage = "homeDirectoryPath failed: path=" + homePath.string();

    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), exitInfo);
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), !homePath.empty());
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), homePath.is_absolute());

#if defined(KD_WINDOWS)
    // On Windows the home directory follows the pattern: <drive letter>:\Users\<username>
    // e.g. C:\Users\John
    const std::string homeStr = homePath.string();
    // Must contain a drive letter root such as "C:\"
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), homeStr.size() >= 3);
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), std::isalpha(homeStr[0], std::locale{}));
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), homeStr[1] == ':');
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), homeStr[2] == '\\');
    // Must contain the "Users" segment
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), homeStr.find("Users") != std::string::npos);
    // Must match the pattern <letter>:\Users\<non-empty username>
    const std::regex windowsHomePattern(R"([A-Za-z]:\\Users\\[^\\]+.*)");
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), std::regex_match(homeStr, windowsHomePattern));
#elif defined(KD_MACOS)
    // On macOS the home directory follows the pattern: /Users/<username>
    // e.g. /Users/john
    const std::string homeStr = homePath.string();
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), homeStr[0] == '/');
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), homeStr.find("Users") != std::string::npos);
    const std::regex macOsHomePattern(R"(/Users/[^/]+.*)");
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), std::regex_match(homeStr, macOsHomePattern));
#else
    // On Linux the home directory is typically /home/<username> or /root for the root user
    const std::string homeStr = homePath.string();
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), homeStr[0] == '/');
    const std::regex linuxHomePattern(R"((/home/[^/]+.*|/root))");
    CPPUNIT_ASSERT_MESSAGE(failureMessage.c_str(), std::regex_match(homeStr, linuxHomePattern));
#endif
}

void TestUtility::testGetSyncTime() {
    {
        const SyncTime before = CommonUtility::getCurrentSyncTime();
        const SyncTime withZeroOffset = CommonUtility::getCurrentSyncTimeWithOffset(std::chrono::seconds(0));
        const SyncTime after = CommonUtility::getCurrentSyncTime();

        CPPUNIT_ASSERT(withZeroOffset >= before);
        CPPUNIT_ASSERT(withZeroOffset <= after);
    }

    {
        const auto offset = std::chrono::seconds(1);
        const SyncTime expectedOffset = std::chrono::duration_cast<std::chrono::seconds>(offset).count();

        const SyncTime before = CommonUtility::getCurrentSyncTime();
        const SyncTime withPositiveOffset = CommonUtility::getCurrentSyncTimeWithOffset(offset);

        CPPUNIT_ASSERT(withPositiveOffset >= before + expectedOffset);

        Utility::msleep(2000);

        const SyncTime after = CommonUtility::getCurrentSyncTime();
        CPPUNIT_ASSERT(withPositiveOffset < after);
    }

    {
        const auto offset = std::chrono::seconds(60);
        const SyncTime expectedOffset = std::chrono::duration_cast<std::chrono::seconds>(offset).count();

        const SyncTime before = CommonUtility::getCurrentSyncTime();
        const SyncTime withNegativeOffset = CommonUtility::getCurrentSyncTimeWithOffset(-offset);
        const SyncTime after = CommonUtility::getCurrentSyncTime();

        CPPUNIT_ASSERT(withNegativeOffset >= before - expectedOffset);
        CPPUNIT_ASSERT(withNegativeOffset <= after - expectedOffset);
    }
}

#if defined(KD_LINUX)
void TestUtility::testApplicationDirPath() {
    // Start this test binary through a symlink, as the AppImage AppRun does, and let it print the application directory.
    const LocalTemporaryDirectory tmpDir("testApplicationDirPath");
    const SyncPath linkPath = tmpDir.path() / "kDrive_test_common_link";
    std::filesystem::create_symlink(std::filesystem::read_symlink("/proc/self/exe"), linkPath);
    const auto deferRemoveLink = qScopeGuard([&linkPath] {
        std::error_code ec;
        std::filesystem::remove(linkPath, ec);
    });

    QProcess process;
    process.start(Path2QStr(linkPath), {QString::fromLatin1(printApplicationDirPathOption)});
    CPPUNIT_ASSERT(process.waitForFinished());
    CPPUNIT_ASSERT_EQUAL(0, process.exitCode());

    const QString applicationDirPath = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    CPPUNIT_ASSERT_EQUAL(QFileInfo("/proc/self/exe").canonicalPath().toStdString(), applicationDirPath.toStdString());
}

int32_t TestUtility::printApplicationDirPath() {
    int32_t argc = 1;
    char argv0[] = "kDrive_test_common";
    char *argv[] = {argv0, nullptr};
    const QCoreApplication app(argc, argv);
    std::cout << CommonUtility::applicationDirPath().toStdString() << std::endl;
    return 0;
}
#endif

} // namespace KDC
