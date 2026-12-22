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

#include "testutility.h"
#include "test_utility/localtemporarydirectory.h"
#include "test_utility/testhelpers.h"
#include "config.h"

#include "libcommon/utility/utility.h" // CommonUtility::isSubDir

#include "log/log.h"
#include "io/iohelper.h"
#include "libcommonserver/utility/checksumverifier.h"

#include <Poco/DeflatingStream.h>
#include <Poco/URI.h>

#include <climits>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#if defined(KD_LINUX)
#include <sys/stat.h>
#endif

#if defined(KD_WINDOWS)
#include <Windows.h>
#include <ShObjIdl_core.h>
#include <ShlObj_core.h>
#endif

using namespace CppUnit;

namespace KDC {

namespace {

constexpr std::size_t inflaterReadSize = 32 * 1024; // Size of the reads of Poco::InflatingInputStream.

std::string gzip(const std::string &data) {
    std::ostringstream compressed;
    Poco::DeflatingOutputStream deflater(compressed, Poco::DeflatingStreamBuf::STREAM_GZIP);
    deflater << data;
    (void) deflater.close();
    return compressed.str();
}

// Deterministic incompressible data (xorshift32), so that the gzip content spans several reads of the inflater.
std::string pseudoRandomData(const std::size_t size) {
    uint32_t state = 42;
    std::string data(size, '\0');
    for (auto &c: data) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        c = static_cast<char>(state & 0xFF);
    }
    return data;
}

// Returns data whose gzip content size is exactly `targetSize`, or an empty string if none is found.
std::string dataWithGzipSize(const std::size_t targetSize) {
    std::size_t dataSize = targetSize - 200;
    for (int32_t attempt = 0; attempt < 20; ++attempt) {
        const auto compressedSize = gzip(pseudoRandomData(dataSize)).size();
        if (compressedSize == targetSize) return pseudoRandomData(dataSize);
        dataSize = compressedSize < targetSize ? dataSize + (targetSize - compressedSize) : dataSize - 1;
    }
    return {};
}

ExitInfo unzip(const std::string &compressed, std::string &data) {
    std::istringstream input(compressed);
    std::stringstream output;
    const auto exitInfo = Utility::unzipStream(input, output);
    data = output.str();
    return exitInfo;
}

bool unzipsTo(const std::string &compressed, const std::string &expectedData) {
    std::string data;
    return unzip(compressed, data) && data == expectedData;
}

bool isRejected(const std::string &compressed) {
    std::string data;
    return unzip(compressed, data) == ExitInfo(ExitCode::BackError, ExitCause::ApiErr);
}

} // namespace

void TestUtility::testFreeDiskSpace() {
    int64_t freeSpace;

#if defined(KD_MACOS) || defined(KD_LINUX)
    freeSpace = Utility::getFreeDiskSpace("/");
#elif defined(_WIN32)
    freeSpace = Utility::getFreeDiskSpace(R"(C:\)");
#endif

    std::cout << " freeSpace=" << freeSpace;
    CPPUNIT_ASSERT(freeSpace > 0);
}

void TestUtility::testIsCreationDateValid(void) {
    CPPUNIT_ASSERT_MESSAGE("Creation date should not be valid when it is 0.", !Utility::isCreationDateValid(0));
    // 443779200 correspond to "Tuesday 24 January 1984 08:00:00" which is a default date set by macOS
    CPPUNIT_ASSERT_MESSAGE("Creation date should not be valid when it is 443779200 (Default on MacOs).",
                           !Utility::isCreationDateValid(443779200));
    auto currentTime = std::chrono::system_clock::now();
    auto currentTimePoint = std::chrono::time_point_cast<std::chrono::seconds>(currentTime);
    auto currentTimestamp = currentTimePoint.time_since_epoch().count();

    for (int64_t i = 10; i < currentTimestamp; i += 2629743) { // step of one month
        CPPUNIT_ASSERT_MESSAGE("Creation date should be valid.", Utility::isCreationDateValid(i));
    }
    CPPUNIT_ASSERT_MESSAGE("Creation date should be valid.", Utility::isCreationDateValid(currentTimestamp));

    // This tests do not check the future date because it is not possible to create a file in the future.
    auto futureTimestamp = currentTimestamp + 3600;
    CPPUNIT_ASSERT_MESSAGE("Creation date should be valid when it is in the future. (Handle by the app).",
                           Utility::isCreationDateValid(futureTimestamp));
}

void TestUtility::testMsSleep() {
    auto start = std::chrono::high_resolution_clock::now();
    Utility::msleep(1000);
    auto end = std::chrono::high_resolution_clock::now();
    auto timeSpan = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    std::cout << " timeSpan=" << timeSpan.count();
    long long timeSpanCount = static_cast<long long>(timeSpan.count());
    CPPUNIT_ASSERT_GREATER((long long) (800), timeSpanCount);
    CPPUNIT_ASSERT_LESS((long long) (2000), timeSpanCount);
}

void TestUtility::testV2ws() {
    dbtype nullValue = std::monostate();
    CPPUNIT_ASSERT(Utility::v2ws(nullValue) == L"NULL");

    dbtype intValue(1234);
    CPPUNIT_ASSERT(Utility::v2ws(intValue) == L"1234");

    dbtype int64Value((int64_t) LLONG_MAX);
    CPPUNIT_ASSERT(Utility::v2ws(int64Value) == L"9223372036854775807");

    dbtype doubleValue(123.456789);
    CPPUNIT_ASSERT(Utility::v2ws(doubleValue) == L"123.456789");

    dbtype stringValue("hello");
    CPPUNIT_ASSERT(Utility::v2ws(stringValue) == L"hello");
}

void TestUtility::testGetLinuxDesktopType() {
    std::string currentDesktop;
#if defined(KD_LINUX)
    CPPUNIT_ASSERT(Utility::getLinuxDesktopType(currentDesktop));
    CPPUNIT_ASSERT(!currentDesktop.empty());
    return;
#endif
    CPPUNIT_ASSERT(!Utility::getLinuxDesktopType(currentDesktop));
}

void TestUtility::testStr2HexStr() {
    std::string hexStr;
    Utility::str2hexstr("0123[]{}", hexStr);
    CPPUNIT_ASSERT(hexStr == "303132335b5d7b7d");

    Utility::str2hexstr("0123[]{}", hexStr, true);
    CPPUNIT_ASSERT(hexStr == "303132335B5D7B7D");
}

void TestUtility::testStrHex2Str() {
    std::string str;
    Utility::strhex2str("303132335b5d7b7d", str);
    CPPUNIT_ASSERT(str == "0123[]{}");

    Utility::strhex2str("303132335B5D7B7D", str);
    CPPUNIT_ASSERT(str == "0123[]{}");
}

void TestUtility::testSplitStr() {
    std::vector<std::string> strList = Utility::splitStr("01234:abcd:56789", ':');
    CPPUNIT_ASSERT(strList[0] == "01234" && strList[1] == "abcd" && strList[2] == "56789");
}

void TestUtility::testJoinStr() {
    std::vector<std::string> strList = {"C'est", " ", "un ", "test!"};
    CPPUNIT_ASSERT(Utility::joinStr(strList) == "C'est un test!");
    CPPUNIT_ASSERT(Utility::joinStr(strList, '@') == "C'est@ @un @test!");
}

void TestUtility::testComputeMd5Hash() {
    std::vector<std::pair<std::string, std::string>> testCases = {
            {"", "d41d8cd98f00b204e9800998ecf8427e"},
            {"a", "0cc175b9c0f1b6a831c399e269772661"},
            {"abc", "900150983cd24fb0d6963f7d28e17f72"},
            {"abcdefghijklmnopqrstuvwxyz", "c3fcd3d76192e4007dfb496cca67e13b"},
            {"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789", "d174ab98d277d9f5a5611c2c9f419d9f"},
            {"12345678901234567890123456789012345678901234567890123456789012345678901234567890",
             "57edf4a22be3c955ac49da2e2107b67a"},
    };

    for (const auto &testCase: testCases) {
        CPPUNIT_ASSERT_EQUAL(testCase.second, Utility::computeMd5Hash(testCase.first));
        CPPUNIT_ASSERT_EQUAL(testCase.second, Utility::computeMd5Hash(testCase.first.c_str(), testCase.first.size()));
    }
}

void TestUtility::testXxHash() {
    SyncPath path = testhelpers::localTestDirPath() / "test_pictures/picture-1.jpg";
    std::ifstream file(path, std::ios::binary);
    std::ostringstream ostrm;
    ostrm << file.rdbuf();
    std::string data = ostrm.str();

    std::string contentHash = Utility::computeXxHash(data);

    CPPUNIT_ASSERT(contentHash == "5dcc477e35136516");
}

// The exact multiple case, the non-gzip content and the data after the gzip content used to loop forever, because the
// inflater had stopped while the input stream still had data to read. The truncated content used to be returned silently.
void TestUtility::testUnzipStream() {
    // Valid gzip content spanning several reads of the inflater.
    {
        const auto data = pseudoRandomData(3 * inflaterReadSize + 123);
        CPPUNIT_ASSERT(unzipsTo(gzip(data), data));
    }

    // Valid gzip content whose size is an exact multiple of the inflater read size: the last read does not reach EOF.
    {
        const auto data = dataWithGzipSize(3 * inflaterReadSize);
        CPPUNIT_ASSERT(!data.empty());
        CPPUNIT_ASSERT_EQUAL(3 * inflaterReadSize, gzip(data).size());
        CPPUNIT_ASSERT(unzipsTo(gzip(data), data));
    }

    // Content that is not gzip.
    CPPUNIT_ASSERT(isRejected(std::string(inflaterReadSize + 1000, 'a')));

    // Truncated gzip content.
    {
        const auto compressed = gzip(pseudoRandomData(2 * inflaterReadSize));
        CPPUNIT_ASSERT(isRejected(compressed.substr(0, compressed.size() / 2)));
    }

    // Valid gzip content without data. Hardcoded because Poco::DeflatingOutputStream writes nothing in this case.
    {
        const std::string compressed("\x1f\x8b\x08\0\0\0\0\0\0\x03\x03\0\0\0\0\0\0\0\0\0", 20);
        CPPUNIT_ASSERT(unzipsTo(compressed, ""));
    }

    // Gzip content truncated at every position: some of them end the inflater without error.
    for (const auto &data: {std::string("id,name\n"), pseudoRandomData(2000), std::string(100000, 'a')}) {
        const auto compressed = gzip(data);
        CPPUNIT_ASSERT(unzipsTo(compressed, data));
        for (std::size_t size = 0; size < compressed.size(); ++size) {
            CPPUNIT_ASSERT(isRejected(compressed.substr(0, size)));
        }
    }

    // Data after the gzip content, beyond what the inflater has already read, is ignored.
    CPPUNIT_ASSERT(unzipsTo(gzip("id,name\n") + std::string(2 * inflaterReadSize, 'a'), "id,name\n"));
}

void TestUtility::testErrId() {
    CPPUNIT_ASSERT_EQUAL(std::string("TES:") + std::to_string(__LINE__), ERR_ID);
}

void TestUtility::testIsSubDir() {
    SyncPath path1 = "A/AA/AAA";
    SyncPath path2 = "A/AA";
    CPPUNIT_ASSERT(CommonUtility::isSubDir(path2, path1));
    CPPUNIT_ASSERT(!CommonUtility::isSubDir(path1, path2));

    path1 = path2;
    CPPUNIT_ASSERT(CommonUtility::isSubDir(path2, path1));

    path1 = "A/AB/AAA";
    CPPUNIT_ASSERT(!CommonUtility::isSubDir(path2, path1));
}

void TestUtility::testIsDiskRootFolder() {
    SyncPath suggestedPath = "A/AA/AAA";
    CPPUNIT_ASSERT_EQUAL(false, CommonUtility::isDiskRootFolder("A/AA/AAA", suggestedPath));
    CPPUNIT_ASSERT_EQUAL(false, CommonUtility::isDiskRootFolder("/Users", suggestedPath));
    CPPUNIT_ASSERT_EQUAL(false, CommonUtility::isDiskRootFolder("/home", suggestedPath));

    SyncPath dummyPath;
    CPPUNIT_ASSERT_EQUAL_MESSAGE(suggestedPath.string(), true, CommonUtility::isDiskRootFolder("/", suggestedPath));
    CPPUNIT_ASSERT(suggestedPath.empty() || !CommonUtility::isDiskRootFolder(suggestedPath, dummyPath));

#if defined(KD_WINDOWS)
    CPPUNIT_ASSERT_EQUAL(false, CommonUtility::isDiskRootFolder("C:\\Users", suggestedPath));

    CPPUNIT_ASSERT_EQUAL_MESSAGE(suggestedPath.string(), true, CommonUtility::isDiskRootFolder("C:\\", suggestedPath));
    CPPUNIT_ASSERT(suggestedPath.empty() || !CommonUtility::isDiskRootFolder(suggestedPath, dummyPath));
#elif defined(KD_MACOS)
    CPPUNIT_ASSERT_EQUAL(false, CommonUtility::isDiskRootFolder("/Volumes/drivename/kDrive", suggestedPath));

    CPPUNIT_ASSERT_EQUAL_MESSAGE(suggestedPath.string(), true,
                                 CommonUtility::isDiskRootFolder("/Volumes/drivename", suggestedPath));
    CPPUNIT_ASSERT(suggestedPath.empty() || !CommonUtility::isDiskRootFolder(suggestedPath, dummyPath));
#else
    CPPUNIT_ASSERT_EQUAL(false, CommonUtility::isDiskRootFolder("/media/username/drivename/kDrive", suggestedPath));

    CPPUNIT_ASSERT_EQUAL_MESSAGE(suggestedPath.string(), true, CommonUtility::isDiskRootFolder("/media", suggestedPath));
    CPPUNIT_ASSERT(suggestedPath.empty() || !CommonUtility::isDiskRootFolder(suggestedPath, dummyPath));
    CPPUNIT_ASSERT_EQUAL_MESSAGE(suggestedPath.string(), true, CommonUtility::isDiskRootFolder("/media/username", suggestedPath));
    CPPUNIT_ASSERT(suggestedPath.empty() || !CommonUtility::isDiskRootFolder(suggestedPath, dummyPath));
    CPPUNIT_ASSERT_EQUAL_MESSAGE(suggestedPath.string(), true,
                                 CommonUtility::isDiskRootFolder("/media/username/drivename", suggestedPath));
    CPPUNIT_ASSERT(suggestedPath.empty() || !CommonUtility::isDiskRootFolder(suggestedPath, dummyPath));
#endif
}

void TestUtility::testCheckIfDirEntryIsManaged() {
    LocalTemporaryDirectory tempDir;
    SyncPath path = tempDir.path() / "test.txt";
    std::ofstream file(path);
    file << "test";
    file.close();

    bool isManaged = false;
    IoError ioError = IoError::Success;
    std::filesystem::recursive_directory_iterator entry(tempDir.path());

    // Check with an existing file (managed)
    CPPUNIT_ASSERT(Utility::checkIfDirEntryIsManaged(*entry, isManaged, ioError));
    CPPUNIT_ASSERT(isManaged);
    CPPUNIT_ASSERT_EQUAL_MESSAGE(toString(ioError) + "!=" + toString(IoError::Success), IoError::Success, ioError);

    // Check with a symlink on a directory (managed)
    const SyncPath testDir = tempDir.path() / "testDir";
    (void) std::filesystem::create_directory(testDir);
    std::filesystem::create_symlink(testDir, tempDir.path() / "testSymLink");
    std::filesystem::create_directory_symlink(testDir, tempDir.path() / "testSymLinkDir");
    for (auto it = std::filesystem::recursive_directory_iterator(tempDir.path());
         it != std::filesystem::recursive_directory_iterator(); ++it) {
        isManaged = false;
        ioError = IoError::Unknown;
        CPPUNIT_ASSERT(Utility::checkIfDirEntryIsManaged(*entry, isManaged, ioError));
        CPPUNIT_ASSERT(isManaged);
        CPPUNIT_ASSERT_EQUAL_MESSAGE(toString(ioError) + "!=" + toString(IoError::Success), IoError::Success, ioError);
    }

    // Check with a dangling symlink (managed)
    std::filesystem::create_symlink(tempDir.path() / "non_existing_file.png", tempDir.path() / "danglingSymLink");
    std::filesystem::create_directory_symlink(tempDir.path() / "non_existing_directory", tempDir.path() / "danglingSymLinkDir§");
    for (auto it = std::filesystem::recursive_directory_iterator(tempDir.path());
         it != std::filesystem::recursive_directory_iterator(); ++it) {
        isManaged = false;
        ioError = IoError::Unknown;
        CPPUNIT_ASSERT(Utility::checkIfDirEntryIsManaged(*entry, isManaged, ioError));
        CPPUNIT_ASSERT(isManaged);
        CPPUNIT_ASSERT_EQUAL_MESSAGE(toString(ioError) + "!=" + toString(IoError::Success), IoError::Success, ioError);
    }

    // Check with a directory
    isManaged = false;
    entry = std::filesystem::recursive_directory_iterator(tempDir.path());
    CPPUNIT_ASSERT(Utility::checkIfDirEntryIsManaged(*entry, isManaged, ioError));
    CPPUNIT_ASSERT(isManaged);
    CPPUNIT_ASSERT_EQUAL_MESSAGE(toString(ioError) + "!=" + toString(IoError::Success), IoError::Success, ioError);

    // A symbolic link on a file with too many levels of indirection.
    testhelpers::createSymLinkLoop(tempDir.path() / "file1.txt", tempDir.path() / "file2.txt", NodeType::File);
    for (auto it = std::filesystem::recursive_directory_iterator(tempDir.path());
         it != std::filesystem::recursive_directory_iterator(); ++it) {
        isManaged = false;
        ioError = IoError::Unknown;
        CPPUNIT_ASSERT(Utility::checkIfDirEntryIsManaged(*entry, isManaged, ioError));
        CPPUNIT_ASSERT(isManaged);
        CPPUNIT_ASSERT_EQUAL_MESSAGE(toString(ioError) + "!=" + toString(IoError::Success), IoError::Success, ioError);
    }

    // A symbolic link on a folder with too many levels of indirection.
    testhelpers::createSymLinkLoop(tempDir.path() / "folder1", tempDir.path() / "folder2", NodeType::Directory);
    for (auto it = std::filesystem::recursive_directory_iterator(tempDir.path());
         it != std::filesystem::recursive_directory_iterator(); ++it) {
        isManaged = false;
        ioError = IoError::Unknown;
        CPPUNIT_ASSERT(Utility::checkIfDirEntryIsManaged(*entry, isManaged, ioError));
        CPPUNIT_ASSERT(isManaged);
        CPPUNIT_ASSERT_EQUAL_MESSAGE(toString(ioError) + "!=" + toString(IoError::Success), IoError::Success, ioError);
    }
}

void TestUtility::testFormatStdError() {
    const std::error_code ec;
    std::wstring result = Utility::formatStdError(ec);
    CPPUNIT_ASSERT_MESSAGE("The error message should contain 'error: 0'",
                           result.find(L"error: 0") != std::wstring::npos || result.find(L"code: 0") != std::wstring::npos);
    CPPUNIT_ASSERT_MESSAGE("The error message should contain a description.", result.length() > 15);

    const SyncPath path = "A/AA";
    result = Utility::formatStdError(path, ec);
    CPPUNIT_ASSERT_MESSAGE("The error message should contain 'error: 0'",
                           result.find(L"error: 0") != std::wstring::npos || result.find(L"code: 0") != std::wstring::npos);
    CPPUNIT_ASSERT_MESSAGE("The error message should contain a description.", (result.length() - path.native().length()) > 20);
    CPPUNIT_ASSERT_MESSAGE("The error message should contain the path.",
                           result.find(CommonUtility::s2ws(path.string())) != std::wstring::npos);
}

void TestUtility::testFormatIoError() {
    {
        const IoError ioError = IoError::Success;
        const SyncPath path = "A/AA";
        const std::wstring result = Utility::formatIoError(path, ioError);
        CPPUNIT_ASSERT_MESSAGE("The error message should contain 'err='...''",
                               result.find(L"err='Success'") != std::wstring::npos);
        CPPUNIT_ASSERT_MESSAGE("The error message should contain a description.",
                               (result.length() - path.native().length()) > 20);
        CPPUNIT_ASSERT_MESSAGE("The error message should contain the path.",
                               result.find(CommonUtility::s2ws(path.string())) != std::wstring::npos);
    }

    {
        const IoError ioError = IoError::Success;
        const QString path = "A/AA";
        const std::wstring result = Utility::formatIoError(path, ioError);
        CPPUNIT_ASSERT_MESSAGE("The error message should contain 'err='...''",
                               result.find(L"err='Success'") != std::wstring::npos);
        CPPUNIT_ASSERT_MESSAGE("The error message should contain a description.",
                               (result.length() - path.toStdWString().length()) > 20);
        CPPUNIT_ASSERT_MESSAGE("The error message should contain the path.",
                               result.find(path.toStdWString()) != std::wstring::npos);
    }
}

void TestUtility::testFormatSyncName() {
    const SyncName name = Str("FileA.txt");
    CPPUNIT_ASSERT(Utility::formatSyncName(name).find(SyncName2WStr(name)) != std::wstring::npos);
}

void TestUtility::testFormatPath() {
    const QString path = "A/AA";
    CPPUNIT_ASSERT(Utility::formatPath(path).find(path.toStdWString()) != std::wstring::npos);
}

void TestUtility::testFormatSyncPath() {
    const SyncPath path = "A/AA";
    CPPUNIT_ASSERT(Utility::formatSyncPath(path).find(CommonUtility::s2ws(path.string())) != std::wstring::npos);
}

void TestUtility::testFormatRequest() {
    const std::string uri("http://www.example.com");
    const std::string code = "404";
    const std::string description = "Not Found";
    const std::string result = Utility::formatRequest(Poco::URI(uri), code, description);
    CPPUNIT_ASSERT(result.find(uri) != std::string::npos);
    CPPUNIT_ASSERT(result.find(code) != std::string::npos);
    CPPUNIT_ASSERT(result.find(description) != std::string::npos);
}

void TestUtility::testNormalizedSyncName() {
    SyncName normalizedName;
    CPPUNIT_ASSERT(Utility::normalizedSyncName(SyncName(), normalizedName) && normalizedName.empty());

    // The two Unicode normalizations coincide.
    bool equal = false;
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str(""), equal) && equal);
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("a"), equal) && equal);
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("@"), equal) && equal);
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("$"), equal) && equal);
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("!"), equal) && equal);

    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("abcd"), equal) && equal);
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("(1234%)"), equal) && equal);

    // The two Unicode normalizations don't coincide.
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("à"), equal) && !equal);
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("é"), equal) && !equal);
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("è"), equal) && !equal);
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("ê"), equal) && !equal);
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("ü"), equal) && !equal);
    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("ö"), equal) && !equal);

    CPPUNIT_ASSERT(checkNfcAndNfdNamesEqual(Str("aöe"), equal) && !equal);
}

void TestUtility::testNormalizedSyncPath() {
    SyncPath normalizedPath;
    CPPUNIT_ASSERT(Utility::normalizedSyncPath("a/b/c", normalizedPath) && normalizedPath == SyncPath("a/b/c"));
    CPPUNIT_ASSERT(Utility::normalizedSyncPath("/a/b/c", normalizedPath) && normalizedPath == SyncPath("/a/b/c"));
#if defined(KD_WINDOWS)
    CPPUNIT_ASSERT(Utility::normalizedSyncPath(R"(a\b\c)", normalizedPath) && normalizedPath == SyncPath("a/b/c"));
    CPPUNIT_ASSERT(Utility::normalizedSyncPath(R"(\a\b\c)", normalizedPath) && normalizedPath == SyncPath("/a/b/c"));
    CPPUNIT_ASSERT(Utility::normalizedSyncPath("/a\\b/c", normalizedPath) && normalizedPath == SyncPath("/a/b/c"));
#else
    CPPUNIT_ASSERT(Utility::normalizedSyncPath("/a\\b/c", normalizedPath) && normalizedPath != SyncPath("/a/b/c"));
#endif
}

bool TestUtility::checkNfcAndNfdNamesEqual(const SyncName &name, bool &equal) {
    equal = false;

    SyncName nfcNormalized;
    if (!Utility::normalizedSyncName(name, nfcNormalized)) {
        return false;
    }
    SyncName nfdNormalized;
    if (!Utility::normalizedSyncName(name, nfdNormalized, UnicodeNormalization::NFD)) {
        return false;
    }
    equal = (nfcNormalized == nfdNormalized);
    return true;
}

void TestUtility::testUserName() {
    std::string userName(Utility::userName());
    LOG_DEBUG(Log::instance()->getLogger(), "userName=" << userName);

#if defined(KD_WINDOWS)
    const char *value = std::getenv("USERPROFILE");
    CPPUNIT_ASSERT(value);
    const SyncPath homeDir(value);
    LOGW_DEBUG(Log::instance()->getLogger(), L"homeDir=" << Utility::formatSyncPath(homeDir));

    if (homeDir.filename().native() == std::wstring(L"systemprofile")) {
        // CI execution
        CPPUNIT_ASSERT_EQUAL(std::string("SYSTEM"), userName);
    } else {
        CPPUNIT_ASSERT_EQUAL(SyncName2Str(homeDir.filename().native()), userName);
    }
#else
    const char *value = std::getenv("HOME");
    CPPUNIT_ASSERT(value);
    const SyncPath homeDir(value);
    LOGW_DEBUG(Log::instance()->getLogger(), L"homeDir=" << Utility::formatSyncPath(homeDir));
    CPPUNIT_ASSERT_EQUAL(homeDir.filename().native(), userName);
#endif
}

void TestUtility::testTryCreateTmpDir() {
    const LocalTemporaryDirectory tmpDir;
    const auto cacheDirectory = std::make_shared<CacheDirectory>(tmpDir.path());

    CPPUNIT_ASSERT(Utility::tryCreateTmpDir(cacheDirectory));
    CPPUNIT_ASSERT(Utility::tryCreateTmpDir(cacheDirectory, Str("test name")));

    // Make sure the item are correctly removed from the tmp dir
    IoHelper::DirectoryIterator dir;
    auto ioError = IoError::Unknown;
    SyncPath cacheDirectoryPath;
    CPPUNIT_ASSERT(cacheDirectory->path(cacheDirectoryPath));

    CPPUNIT_ASSERT(IoHelper::getDirectoryIterator(cacheDirectoryPath, true, ioError, dir));

    DirectoryEntry entry;
    bool endOfDirectory = false;
    auto counter = 0;
    while (dir.next(entry, endOfDirectory, ioError) && !endOfDirectory) {
        if (entry.is_directory()) counter++; // Count only directories to ignore ".DS_Store" files
    }
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT_EQUAL(0, counter);

    // Try to create a tmp dir but a directory already exist with the same name
    const SyncName testDirName = Str("testDir");
    CPPUNIT_ASSERT(IoHelper::createDirectory(cacheDirectoryPath / testDirName, false, ioError));
    CPPUNIT_ASSERT(Utility::tryCreateTmpDir(cacheDirectory, testDirName));

#if defined(KD_MACOS)
    {
        // Remove access rights.
        ioError = IoError::Unknown;
        CPPUNIT_ASSERT(IoHelper::setRights(cacheDirectoryPath, false, false, false, ioError));
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::TmpDirAccessError),
                             Utility::tryCreateTmpDir(cacheDirectory));

        // Add back access rights.
        CPPUNIT_ASSERT(IoHelper::setRights(cacheDirectoryPath, true, true, true, ioError));
        CPPUNIT_ASSERT(Utility::tryCreateTmpDir(cacheDirectory));
    }
#endif
}

void TestUtility::testTryCreateTmpFile() {
    const LocalTemporaryDirectory tmpDir;
    const auto cacheDirectory = std::make_shared<CacheDirectory>(tmpDir.path());

    CPPUNIT_ASSERT(Utility::tryCreateTmpFile(cacheDirectory));
    CPPUNIT_ASSERT(Utility::tryCreateTmpFile(cacheDirectory, Str("test name")));

    // Make sure the item are correctly removed from the tmp dir
    IoHelper::DirectoryIterator dir;
    auto ioError = IoError::Unknown;
    SyncPath cacheDirectoryPath;
    CPPUNIT_ASSERT(cacheDirectory->path(cacheDirectoryPath));
    CPPUNIT_ASSERT(IoHelper::getDirectoryIterator(cacheDirectoryPath, true, ioError, dir));

    DirectoryEntry entry;
    bool endOfDirectory = false;
    auto counter = 0;
    while (dir.next(entry, endOfDirectory, ioError) && !endOfDirectory) {
        if (entry.is_directory()) counter++; // Count only directories to ignore ".DS_Store" files
    }
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT_EQUAL(0, counter);

    // Try to create a tmp file but a file already exist with the same name but different capitalization.
    testhelpers::generateTestFile(cacheDirectoryPath / Str("TestFile"));
    CPPUNIT_ASSERT(Utility::tryCreateTmpFile(cacheDirectory, Str("testFile")));

    {
        // Remove access rights.
        ioError = IoError::Unknown;
        CPPUNIT_ASSERT(IoHelper::setRights(cacheDirectoryPath, false, false, false, ioError));
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::TmpDirAccessError),
                             Utility::tryCreateTmpFile(cacheDirectory));

        // Add back access rights.
        CPPUNIT_ASSERT(IoHelper::setRights(cacheDirectoryPath, true, true, true, ioError));
        CPPUNIT_ASSERT(Utility::tryCreateTmpFile(cacheDirectory));
    }
}

void TestUtility::testTryCreateTmpItemWithUnsafeName() {
    // A remote name such as "..\0x" is truncated at the NUL character by native APIs and would resolve to the sync root.
    const LocalTemporaryDirectory syncDir;
    const auto cacheDirectory = std::make_shared<CacheDirectory>(syncDir.path());
    const SyncPath canaryPath = syncDir.path() / Str("canary.txt");
    testhelpers::generateTestFile(canaryPath);

    const std::vector<SyncName> unsafeNames = {SyncName(Str("..\0x"), 4),
                                               SyncName(Str("..\0"), 3),
                                               SyncName(Str(".\0x"), 3),
                                               SyncName(Str("a\0b"), 3),
                                               Str(".."),
                                               Str("."),
                                               Str("../x")};
    for (const auto &name: unsafeNames) {
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::InvalidName),
                             Utility::tryCreateTmpFile(cacheDirectory, name));
#if defined(KD_MACOS)
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::InvalidName),
                             Utility::tryCreateTmpDir(cacheDirectory, name));
#endif
        CPPUNIT_ASSERT(std::filesystem::exists(canaryPath));
    }
}

void TestUtility::testExtractChecksum() {
    const std::string digest = "d853495427d7ac19334d3ee5a0ef1ce33b66c2e6ae12f08293022c4a5673d9df";

    // `sha256sum` output, as published next to the installers.
    CPPUNIT_ASSERT_EQUAL(digest, ChecksumVerifier::extractChecksum(digest + "  kDrive-3.8.9.2-amd64.AppImage\n"));
    CPPUNIT_ASSERT_EQUAL(digest, ChecksumVerifier::extractChecksum(digest));
    CPPUNIT_ASSERT_EQUAL(digest, ChecksumVerifier::extractChecksum("\r\n\t " + digest + "\r\n"));

    CPPUNIT_ASSERT_EQUAL(std::string{}, ChecksumVerifier::extractChecksum(""));
    CPPUNIT_ASSERT_EQUAL(std::string{}, ChecksumVerifier::extractChecksum(" \r\n\t"));
}

void TestUtility::testIsLiteSyncExtError() {
    const ExitInfo notAllowed(ExitCode::SystemError, ExitCause::LiteSyncNotAllowed);
    const ExitInfo notRunning(ExitCode::SystemError, ExitCause::LiteSyncExtNotRunning);
    const ExitInfo notReady(ExitCode::SystemError, ExitCause::LiteSyncExtNotReady);
    const ExitInfo unableToStart(ExitCode::SystemError, ExitCause::UnableToStartVfs);

#if defined(KD_MACOS)
    CPPUNIT_ASSERT(Utility::isLiteSyncExtError(notAllowed));
    CPPUNIT_ASSERT(Utility::isLiteSyncExtError(notRunning));
    CPPUNIT_ASSERT(Utility::isLiteSyncExtError(notReady));
#else
    CPPUNIT_ASSERT(!Utility::isLiteSyncExtError(notAllowed));
    CPPUNIT_ASSERT(!Utility::isLiteSyncExtError(notRunning));
    CPPUNIT_ASSERT(!Utility::isLiteSyncExtError(notReady));
#endif
    CPPUNIT_ASSERT(!Utility::isLiteSyncExtError(unableToStart));
}

#if defined(KD_MACOS) || defined(KD_LINUX)
void TestUtility::testEscapePath() {
    // Test simple path without special characters
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/test"), Utility::escapePath(SyncPath("/tmp/test")));

    // Test path with single quotes — each ' is replaced by '\'' (4 chars: quote, backslash, quote, quote)
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/test'\\''file"), Utility::escapePath(SyncPath("/tmp/test'file")));
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/'\\''quoted'\\''path"), Utility::escapePath(SyncPath("/tmp/'quoted'path")));

    // Test path with multiple single quotes
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/test'\\'''\\''file"), Utility::escapePath(SyncPath("/tmp/test''file")));
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/'\\''test'\\''file'\\''path"), Utility::escapePath(SyncPath("/tmp/'test'file'path")));

    // Test path with spaces and other characters (no quotes, so unchanged)
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/test file"), Utility::escapePath(SyncPath("/tmp/test file")));
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/test;command"), Utility::escapePath(SyncPath("/tmp/test;command")));
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/test&command"), Utility::escapePath(SyncPath("/tmp/test&command")));
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/test|command"), Utility::escapePath(SyncPath("/tmp/test|command")));
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/test$(command)"), Utility::escapePath(SyncPath("/tmp/test$(command)")));

    // Test path with quote followed by semicolon (injection attempt - quote gets escaped)
    CPPUNIT_ASSERT_EQUAL(std::string("/tmp/test'\\''; rm -rf /"), Utility::escapePath(SyncPath("/tmp/test'; rm -rf /")));
}
#endif

#if defined(KD_LINUX)
void TestUtility::testWriteFileIfChanged() {
    const LocalTemporaryDirectory tempDir;
    const SyncPath path = tempDir.path() / "kDrive.desktop";
    const auto readFile = [&path] {
        std::ifstream file{path, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    };
    // A rewrite replaces the file with a new one: its inode tells whether it was written.
    const auto inode = [&path] {
        struct stat fileStat {};
        CPPUNIT_ASSERT_EQUAL(0, stat(path.c_str(), &fileStat));
        return fileStat.st_ino;
    };

    bool changed = false;
    CPPUNIT_ASSERT(Utility::writeFileIfChanged(path, "Exec=/old/kDrive.AppImage\n", changed));
    CPPUNIT_ASSERT(changed);
    CPPUNIT_ASSERT_EQUAL(std::string("Exec=/old/kDrive.AppImage\n"), readFile());
    const auto firstInode = inode();

    // Same content, as on every start: the file is left untouched.
    CPPUNIT_ASSERT(Utility::writeFileIfChanged(path, "Exec=/old/kDrive.AppImage\n", changed));
    CPPUNIT_ASSERT(!changed);
    CPPUNIT_ASSERT_EQUAL(firstInode, inode());

    // New AppImage path, as after an update: the file is replaced, without a leftover temporary file.
    CPPUNIT_ASSERT(Utility::writeFileIfChanged(path, "Exec=/new/kDrive.AppImage\n", changed));
    CPPUNIT_ASSERT(changed);
    CPPUNIT_ASSERT_EQUAL(std::string("Exec=/new/kDrive.AppImage\n"), readFile());
    CPPUNIT_ASSERT_EQUAL(size_t{1}, static_cast<size_t>(std::distance(std::filesystem::directory_iterator(tempDir.path()),
                                                                      std::filesystem::directory_iterator())));
}
#endif

} // namespace KDC
