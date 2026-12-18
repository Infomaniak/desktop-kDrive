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

using namespace CppUnit;

namespace KDC {
class TestNode : public CppUnit::TestFixture, public TestBase {
        CPPUNIT_TEST_SUITE(TestNode);
        CPPUNIT_TEST(testIsParentValid);
        CPPUNIT_TEST(testIsParentOf);
        CPPUNIT_TEST(testMoveTo);
        CPPUNIT_TEST(testMoveToSameChildId);
        CPPUNIT_TEST_SUITE_END();

    public:
        void setUp(void) override { TestBase::start(); }
        void tearDown(void) override { TestBase::stop(); }

    protected:
        void testIsParentValid();
        void testIsParentOf();
        void testMoveTo();
        void testMoveToSameChildId();
};

} // namespace KDC
