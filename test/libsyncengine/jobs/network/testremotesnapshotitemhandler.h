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
#include "libsyncengine/testbasewithparmsdb.h"

#include "keychainmanager/apitoken.h"
#include "utility/types.h"

using namespace CppUnit;

namespace KDC {

class TestRemoteSnapshotItemHandler : public CppUnit::TestFixture, public TestBaseWithParmsDb {
    public:
        CPPUNIT_TEST_SUITE(TestRemoteSnapshotItemHandler);
        CPPUNIT_TEST(testUpdateItem);
        CPPUNIT_TEST(testToCsvString);
        CPPUNIT_TEST(testGetItem);
        CPPUNIT_TEST(testGetItemWithCorruptedItem);
        CPPUNIT_TEST(testGetItemWithForgedRowsInName);
        CPPUNIT_TEST(testGetItemOnTruncatedReply);
        CPPUNIT_TEST(testReplyIsComplete);
        CPPUNIT_TEST_SUITE_END();

    public:
        void setUp() override;
        void tearDown() override { TestBase::stop(); }

    protected:
        void testUpdateItem();
        void testToCsvString();
        void testGetItem();
        void testGetItemWithCorruptedItem();
        void testGetItemWithForgedRowsInName();
        void testGetItemOnTruncatedReply();
        void testReplyIsComplete();
};

namespace snapshotitem_checker {
struct Result {
        bool success{true};
        std::string message;
};
} // namespace snapshotitem_checker

} // namespace KDC
