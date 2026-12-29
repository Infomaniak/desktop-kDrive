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

#include "testincludes.h"

#include "test_utility/localtemporarydirectory.h"

using namespace CppUnit;

namespace KDC {
class TestUploadHelpers : public CppUnit::TestFixture, public TestBase {
    public:
        CPPUNIT_TEST_SUITE(TestUploadHelpers);
        CPPUNIT_TEST(testCaptureUploadFileIdentity);
        CPPUNIT_TEST(testCheckUploadFileIdentityUnchanged);
        CPPUNIT_TEST(testCheckUploadFileIdentityAfterReplacement);
        CPPUNIT_TEST(testCheckUploadFileIdentitySkippedWhenUnknown);
        CPPUNIT_TEST(testCheckUploadFileIdentityAfterSymlinkSwap);
        CPPUNIT_TEST_SUITE_END();

    public:
        void setUp() override;
        void tearDown() override;

    private:
        void testCaptureUploadFileIdentity();
        void testCheckUploadFileIdentityUnchanged();
        void testCheckUploadFileIdentityAfterReplacement();
        void testCheckUploadFileIdentitySkippedWhenUnknown();
        void testCheckUploadFileIdentityAfterSymlinkSwap();

        LocalTemporaryDirectory _localTestDirPath{"testUploadHelpers"};
};
} // namespace KDC
