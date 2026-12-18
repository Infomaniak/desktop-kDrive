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


#include "testdirectdownloadjob.h"

#include "jobs/network/directdownloadjob.h"
#include "libparms/db/parmsdb.h"
#include "mocks/libcommonserver/db/mockdb.h"
#include "version.h"

#include <sstream>
#include <string>
#include <string_view>

namespace KDC {

namespace {

constexpr auto url = "https://example.com/kDrive-4.0.0.100-amd64.AppImage.sha256";
constexpr std::string_view sidecar =
        "d853495427d7ac19334d3ee5a0ef1ce33b66c2e6ae12f08293022c4a5673d9df  kDrive-4.0.0.100-amd64.AppImage\n";

} // namespace

void TestDirectDownloadJob::setUp() {
    TestBase::start();
    // Network jobs read the parameters when they are built.
    (void) ParmsDb::instance(_localTempDir.path() / MockDb::makeDbMockFileName(), KDRIVE_VERSION_STRING, true, true);
}

void TestDirectDownloadJob::tearDown() {
    ParmsDb::reset();
    TestBase::stop();
}

void TestDirectDownloadJob::testDownloadInMemory() {
    DirectDownloadJob job(url, static_cast<std::streamsize>(sidecar.size()));
    std::istringstream reply{std::string(sidecar)};

    CPPUNIT_ASSERT(job.handleResponse(reply));
    CPPUNIT_ASSERT_EQUAL(std::string(sidecar), job.content());
    CPPUNIT_ASSERT(job.getDestinationFilePath().empty());
}

void TestDirectDownloadJob::testDownloadInMemoryTooLarge() {
    // A reply larger than the limit is rejected, not truncated.
    DirectDownloadJob job(url, static_cast<std::streamsize>(sidecar.size()) - 1);
    std::istringstream reply{std::string(sidecar)};

    const auto exitInfo = job.handleResponse(reply);
    CPPUNIT_ASSERT_EQUAL(ExitCode::BackError, exitInfo.code());
    CPPUNIT_ASSERT_EQUAL(ExitCause::InvalidSize, exitInfo.cause());
    CPPUNIT_ASSERT(job.content().empty());
}

} // namespace KDC
