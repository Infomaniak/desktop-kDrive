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
#include "syncpal/syncpal.h"
#include "test_classes/testsituationgenerator.h"

namespace KDC {

class TestOperationGeneratorWorker : public CppUnit::TestFixture, public TestBase {
    public:
        CPPUNIT_TEST_SUITE(TestOperationGeneratorWorker);
        CPPUNIT_TEST(testCreateOp);
        CPPUNIT_TEST(testCreateOpWithPseudoConflict);
        CPPUNIT_TEST(testMoveOp);
        CPPUNIT_TEST(testMoveOpWithPseudoConflict);
        CPPUNIT_TEST(testMoveOpWithPseudoConflictButDifferentEncoding);
        CPPUNIT_TEST(testEditOp);
        CPPUNIT_TEST(testEditOpWithPseudoConflict);
        CPPUNIT_TEST(testDeleteFileOp);
        CPPUNIT_TEST(testDeleteFolderOp);
        CPPUNIT_TEST(testDeleteOpWithPseudoConflict);
        CPPUNIT_TEST(testMoveEditOps);
        CPPUNIT_TEST(testEditChangeShouldBePropagated);
        CPPUNIT_TEST(testStaleQueueAfterRestart);
        CPPUNIT_TEST_SUITE_END();

    public:
        void setUp() override;
        void tearDown() override;

    protected:
        void testCreateOp();
        void testCreateOpWithPseudoConflict();
        void testMoveOp();
        void testMoveOpWithPseudoConflict();
        void testMoveOpWithPseudoConflictButDifferentEncoding();
        void testEditOp();
        void testEditOpWithPseudoConflict();
        void testDeleteFileOp();
        void testDeleteFolderOp();
        void testDeleteOpWithPseudoConflict();
        void testMoveEditOps();
        void testEditChangeShouldBePropagated();
        void testStaleQueueAfterRestart();

    private:
        std::shared_ptr<SyncPal> _syncPal = nullptr;
        TestSituationGenerator _situationGenerator;
};

} // namespace KDC
