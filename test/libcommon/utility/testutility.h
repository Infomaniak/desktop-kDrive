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

#include <cppunit/TestFixture.h>
#include <cppunit/extensions/HelperMacros.h>
#include "test_utility/testbase.h"
#include "libcommon/utility/types.h"

namespace KDC {

class TestUtility : public CppUnit::TestFixture, public TestBase {
        CPPUNIT_TEST_SUITE(TestUtility);
        CPPUNIT_TEST(testGetAppSupportDir);
        CPPUNIT_TEST(extractIntFromStrVersion);
        CPPUNIT_TEST(testIsVersionLower);
        CPPUNIT_TEST(testStringToAppStateValue);
        CPPUNIT_TEST(testArgsWriter);
        CPPUNIT_TEST(testCompressFile);
        CPPUNIT_TEST(testCurrentVersion);
        CPPUNIT_TEST(testGenerateRandomStringAlphaNum);
        CPPUNIT_TEST(testGenerateRandomNumber);
        CPPUNIT_TEST(testGenerateUuid);
        CPPUNIT_TEST(testLanguageCode);
        CPPUNIT_TEST(testIsSupportedLanguage);
        CPPUNIT_TEST(testStrToLanguage);
        CPPUNIT_TEST(testLogIfFail);
        CPPUNIT_TEST(testRelativePath);
        CPPUNIT_TEST(testSplitSyncName);
        CPPUNIT_TEST(testSplitSyncPath);
        CPPUNIT_TEST(testSplitPathFromSyncName);
        CPPUNIT_TEST(testComputeSyncNameNormalizations);
        CPPUNIT_TEST(testComputePathNormalizations);
#if defined(KD_WINDOWS)
        CPPUNIT_TEST(testGetLastErrorMessage);
#endif
        CPPUNIT_TEST(testStartsWith);
        CPPUNIT_TEST(testStartsWithInsensitive);
        CPPUNIT_TEST(testEndsWith);
        CPPUNIT_TEST(testEndsWithInsensitive);
        CPPUNIT_TEST(testContains);
        CPPUNIT_TEST(testToUpper);
        CPPUNIT_TEST(testToLower);
        CPPUNIT_TEST(testIsSameOrParentPath);
        CPPUNIT_TEST(testIsSafeItemName);
        CPPUNIT_TEST(testFixUnsafeName);
        CPPUNIT_TEST(testFixUnsafeNameFromPath);
        CPPUNIT_TEST(testFileSystemInfo);
        CPPUNIT_TEST(testFileSystemType);
        CPPUNIT_TEST(testModificationTimesAreEqual);
        CPPUNIT_TEST(testModificationTimesAreEqualForFileSystem);
        CPPUNIT_TEST(testS2ws);
        CPPUNIT_TEST(testWs2s);
        CPPUNIT_TEST(testLtrim);
        CPPUNIT_TEST(testRtrim);
        CPPUNIT_TEST(testTrim);
        CPPUNIT_TEST(testReadValueFromStruct);
        CPPUNIT_TEST(testWriteValueToStruct);
        CPPUNIT_TEST(testConvertFromBase64Str);
        CPPUNIT_TEST(testConvertToBase64Str);
        CPPUNIT_TEST(isLikeSomeError);
        CPPUNIT_TEST(testTempDirectoryPath);
        CPPUNIT_TEST(testLogDirectoryPath);
        CPPUNIT_TEST(testPathDepth);
        CPPUNIT_TEST(testHomeDirectoryPath);
        CPPUNIT_TEST(testGetSyncTime);
#if defined(KD_LINUX)
        CPPUNIT_TEST(testApplicationDirPath);
#endif
        CPPUNIT_TEST_SUITE_END();

    public:
#if defined(KD_LINUX)
        static constexpr const char *printApplicationDirPathOption = "--print-application-dir-path";
        // Child mode of testApplicationDirPath: prints CommonUtility::applicationDirPath().
        static int32_t printApplicationDirPath();
#endif
        void setUp(void) override { TestBase::start(); }
        void tearDown(void) override { TestBase::stop(); }

    protected:
        void testGetAppSupportDir();
        void extractIntFromStrVersion();
        void testIsVersionLower();
        void testStringToAppStateValue();
        void testArgsWriter();
        void testCompressFile();
        void testCurrentVersion();
        void testGenerateRandomStringAlphaNum();
        void testGenerateRandomNumber();
        void testGenerateUuid();
        void testLanguageCode();
        void testIsSupportedLanguage();
        void testStrToLanguage();
        void testLogIfFail();
        void testRelativePath();
        void testSplitSyncName();
        void testSplitSyncPath();
        void testSplitPathFromSyncName();
        void testComputeSyncNameNormalizations();
        void testComputePathNormalizations();

#if defined(KD_WINDOWS)
        void testGetLastErrorMessage();
#endif
        void testStartsWith();
        void testStartsWithInsensitive();
        void testEndsWith();
        void testEndsWithInsensitive();
        void testContains();
        void testToUpper();
        void testToLower();
        void testIsSameOrParentPath();
        void testIsSafeItemName();
        void testFixUnsafeName();
        void testFixUnsafeNameFromPath();
        void testFileSystemInfo();
        void testFileSystemType();
        void testModificationTimesAreEqual();
        void testModificationTimesAreEqualForFileSystem();
        void testS2ws();
        void testWs2s();
        void testLtrim();
        void testRtrim();
        void testTrim();
        void testReadValueFromStruct();
        void testWriteValueToStruct();
        void testConvertFromBase64Str();
        void testConvertToBase64Str();
        void isLikeSomeError();
        void testTempDirectoryPath();
        void testLogDirectoryPath();
        void testPathDepth();
        void testHomeDirectoryPath();
        void testGetSyncTime();
#if defined(KD_LINUX)
        void testApplicationDirPath();
#endif

    private:
        /* Generate all the possible path for a set of items and separators
         * result vector will contain all the generated paths, eg:
         *  itemsNames = {"Dir1", "Dir2", "Dir3"}
         *  separators = {'/', '\\'}
         *  result = {"Dir1/Dir2/Dir3/", "Dir1\\Dir2/Dir3/", "Dir1/Dir2\\Dir3", "Dir1/Dir2/Dir3\\", "Dir1\\Dir2\\Dir3",
         * "Dir1\\Dir2\\Dir3\\", ... }
         *
         * @param itemsNames: the list of items
         * @param separators: the list of separators
         * @param startWithSeparator: if the path should start with a separator
         * @param result: the list of generated paths
         */
        void generatePaths(const std::vector<std::string> &itemsNames, const std::vector<char> &separators,
                           bool startWithSeparator, std::vector<SyncPath> &result, const std::string &start = "", size_t pos = 0);
};


} // namespace KDC
