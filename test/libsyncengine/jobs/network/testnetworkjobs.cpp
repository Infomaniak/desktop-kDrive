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

#include "testnetworkjobs.h"
#include "jobs/network/kDrive_API/postfilemodificationdatejob.h"
#include "jobs/network/kDrive_API/copytodirectoryjob.h"
#include "jobs/network/kDrive_API/deletejob.h"
#include "jobs/network/kDrive_API/downloadjob.h"
#include "jobs/network/kDrive_API/duplicatejob.h"
#include "jobs/network/getavatarjob.h"
#include "jobs/network/kDrive_API/getfilesindirectoryjob.h"
#include "jobs/network/kDrive_API/getallfilesindirectoryjob.h"
#include "jobs/network/kDrive_API/getdriveslistjob.h"
#include "jobs/network/kDrive_API/getfileinfojob.h"
#include "jobs/network/infomaniak_API/getinfouserjob.h"
#include "jobs/network/kDrive_API/getinfodrivejob.h"
#include "jobs/network/kDrive_API/getthumbnailjob.h"
#include "jobs/network/kDrive_API/movejob.h"
#include "jobs/network/kDrive_API/renamejob.h"
#include "jobs/network/kDrive_API/getsizejob.h"
#include "jobs/syncjobmanager.h"
#include "requests/parameterscache.h"
#include "jobs/network/infomaniak_API/getappversionjob.h"
#include "jobs/network/directdownloadjob.h"
#include "jobs/network/kDrive_API/createdirjob.h"
#include "jobs/network/kDrive_API/checkhashmatchjob.h"
#include "jobs/network/kDrive_API/itemsexistjob.h"
#include "jobs/network/kDrive_API/postfilelinkjob.h"
#include "jobs/network/kDrive_API/searchjob.h"
#include "jobs/network/kDrive_API/listing/csvfullfilelistwithcursorjob.h"
#include "jobs/network/kDrive_API/listing/longpolljob.h"
#include "jobs/network/kDrive_API/upload/uploadjob.h"
#include "jobs/network/kDrive_API/upload/upload_session/driveuploadsession.h"
#include "jobs/network/kDrive_API/upload/upload_session/uploadsessionchunkjob.h"
#include "test_utility/timeouthelper.h"

#include "jobs/network/jobexceptions.h"

#include "libcommonserver/keychainmanager/keychainmanager.h"
#include "mocks/mockkeychainstorage.h"
#include "libcommonserver/utility/utility.h"
#include "libcommonserver/io/filestat.h"
#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/utility/jsonparserutility.h"

#include "libparms/db/parmsdb.h"

#include "mocks/libsyncengine/vfs/mockvfs.h"
#include "mocks/libcommonserver/db/mockdb.h"

#include "test_utility/localtemporarydirectory.h"
#include "test_utility/remotetemporarydirectory.h"
#include "test_utility/testhelpers.h"
#include "test_utility/iohelpertestutilities.h"
#include "update_detection/file_system_observer/snapshot/snapshotitem.h"

#include <sstream>
#include <fstream>
#include <future>
#include <QScopeGuard>
#include "jobs/network/kDrive_API/checkhashmatchjob.h"

using namespace CppUnit;

namespace KDC {

uint64_t TestNetworkJobs::_nbParallelThreads = 10;

namespace {
static const NodeId pictureDirRemoteId = "56851"; // test_ci/test_pictures
static const NodeId picture1RemoteId = "97373"; // test_ci/test_pictures/picture-1.jpg
static const NodeId testFileRemoteId = "97370"; // test_ci/test_networkjobs/test_download.txt
static const NodeId testFileRemoteRenameId = "97376"; // test_ci/test_networkjobs/test_rename*.txt
static const NodeId testFileSymlinkRemoteId = "4284808"; // test_ci/test_networkjobs/test_sl.log
static const NodeId testFolderSymlinkRemoteId = "4284810"; // test_ci/test_networkjobs/Test_sl
#if defined(KD_MACOS)
static const NodeId testAliasDnDRemoteId = "2023013"; // test_ci/test_networkjobs/test_alias_dnd
static const NodeId testAliasGoodRemoteId = "2017813"; // test_ci/test_networkjobs/test_alias_good.log
static const NodeId testAliasCorruptedRemoteId = "2017817"; // test_ci/test_networkjobs/test_alias_corrupted.log
#endif
static const NodeId testBigFileRemoteId = "97601"; // test_ci/big_file_dir/big_text_file.txt
static const NodeId testDummyDirRemoteId = "98648"; // test_ci/dummy_dir
static const NodeId testDummyFileRemoteId = "98649"; // test_ci/dummy_dir/picture.jpg

static const std::string desktopTeamTestDriveName = "kDrive Desktop Team";
static const std::string dummyDirName = "dummy_dir";
static const std::string dummyFileName = "picture.jpg";

SyncPath createUploadFile(const LocalTemporaryDirectory &directory) {
    const auto path = directory.path() / "upload.bin";
    std::ofstream file(path);
    CPPUNIT_ASSERT(file.put('x').good());
    file.close();
    CPPUNIT_ASSERT(file.good());
    return path;
}

std::shared_ptr<UploadSessionChunkJob> createUploadChunk(DriveDbId driveDbId, const SyncPath &path, uint32_t &mainCallbackCount) {
    auto chunk = std::make_shared<UploadSessionChunkJob>(UploadSessionType::Drive, driveDbId, path, SessionInfo{}, "x", 1, 1, 0);
    chunk->setMainCallback([&mainCallbackCount](UniqueId) { ++mainCallbackCount; });
    return chunk;
}

class GetAppVersionJobForTests final : public GetAppVersionJob {
    public:
        explicit GetAppVersionJobForTests(const std::string &appId) :
            GetAppVersionJob(DistributionChannel::Internal, appId) {}

        ExitInfo parseResponse(const std::string &response) {
            std::istringstream stream(response);
            return handleResponse(stream);
        }
};

Poco::JSON::Object buildVersionInfo(const std::string &channel, const bool includeTag = true) {
    Poco::JSON::Object versionObj;
    (void) versionObj.set("channel", channel);
    if (includeTag) {
        (void) versionObj.set("tag", "3.6.4");
    }
    (void) versionObj.set("build_version", 20240816);
    (void) versionObj.set("build_min_os_version", "10.15");
    (void) versionObj.set("download_link", "https://download.example.com/kDrive.pkg");
    (void) versionObj.set("checksum", "abcd1234");
    (void) versionObj.set("min_version", "3.6.0.0");

    return versionObj;
}

std::string buildAppVersionReply(const Poco::JSON::Object &versionInfoObj) {
    Poco::JSON::Object mainObj;
    (void) mainObj.set("result", "success");
    (void) mainObj.set("data", versionInfoObj);

    std::ostringstream out;
    mainObj.stringify(out);
    return out.str();
}
} // namespace

void TestNetworkJobs::setUp() {
    TestBase::start();
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ Set Up");

    initParmsDb();

    _cacheDirectory = std::make_shared<CacheDirectory>(_localParmsDbTempDir.path());

    const testhelpers::TestVariables testVariables;
    _remoteDirId = testVariables.remoteDirId;
}

void TestNetworkJobs::tearDown() {
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ Tear Down");

    if (!_dummyRemoteFileId.empty()) {
        DeleteJob job(_driveDbId, _dummyRemoteFileId, "", "", NodeType::File);
        job.setBypassCheck(true);
        job.runSynchronously();
    }
    if (!_dummyLocalFilePath.empty()) (void) IoHelper::deleteItem(_dummyLocalFilePath);

    ParmsDb::instance()->close();
    ParmsDb::reset();
    ParametersCache::reset();
    SyncJobManagerSingleton::instance()->stop();
    SyncJobManagerSingleton::clear();
    IoHelperTestUtilities::resetFunctions();
    TestBase::stop();

    DownloadJob::_getFreeDiskSpaceFn = [](const SyncPath &path) { return Utility::getFreeDiskSpace(path); };
}

bool TestNetworkJobs::existsInRemoteDirectory(const SyncName &fileName, const RemoteNodeId &remoteDirId,
                                              const NodeType nodeType) {
    GetAllFilesInDirectoryJob job(_driveDbId, remoteDirId, TranslationMode::V2ToV3);
    job.setListingConf({.dirOnly = (nodeType == NodeType::Directory)});
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), job.runSynchronously());
    RemoteNodeInfoList remoteNodeInfoList;
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), job.remoteNodeInfoList(remoteNodeInfoList));

    const auto fileNameQString = SyncName2QStr(fileName);
    const auto it = std::ranges::find_if(remoteNodeInfoList.begin(), remoteNodeInfoList.end(),
                                         [&fileNameQString](const NodeInfo &info) { return info.name() == fileNameQString; });

    return it != remoteNodeInfoList.end();
}


void TestNetworkJobs::testCreateDir() {
    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testCreateDir");

    const bool exists = existsInRemoteDirectory(remoteTmpDir.name(), _remoteDirId, NodeType::Directory);
    CPPUNIT_ASSERT(exists);
}

void TestNetworkJobs::testCopyToDir() {
    // Create test dir
    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testCopyToDir");

    const SyncName filename = Str("testCopyToDir_") + Str2SyncName(CommonUtility::generateRandomStringAlphaNum()) + Str(".txt");
    CopyToDirectoryJob job(_driveDbId, testFileRemoteId, remoteTmpDir.id(), filename);
    const ExitInfo exitInfo = job.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);

    const bool exists = existsInRemoteDirectory(filename, remoteTmpDir.id(), NodeType::File);
    CPPUNIT_ASSERT(exists);
}

void TestNetworkJobs::testDelete() {
    CPPUNIT_ASSERT(createTestFiles());

    // Delete file - Empty local id & path provided => canRun == false
    DeleteJob jobEmptyLocalFileId(_driveDbId, _dummyRemoteFileId, "", "", NodeType::File);
    CPPUNIT_ASSERT(!jobEmptyLocalFileId.canRun());

    // Delete file - A local file exists with the same path & id => canRun == false
    DeleteJob jobLocalFileExists(_driveDbId, _dummyRemoteFileId, _dummyLocalFileId, _dummyLocalFilePath, NodeType::File);
    CPPUNIT_ASSERT(!jobLocalFileExists.canRun());

    // Delete file - A local file exists with the same path but not the same id => canRun == true
    DeleteJob jobLocalFileSynonymExists(_driveDbId, _dummyRemoteFileId, "1234", _dummyLocalFilePath, NodeType::File);
    CPPUNIT_ASSERT(jobLocalFileSynonymExists.canRun());
    ExitCode exitCode = jobLocalFileSynonymExists.runSynchronously();
    CPPUNIT_ASSERT(exitCode == ExitCode::Ok);

    // Check that the file has been deleted
    const bool fileExists = existsInRemoteDirectory(_dummyFileName, testDummyDirRemoteId, NodeType::File);
    CPPUNIT_ASSERT(!fileExists);

    RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testDelete");
    const LocalTemporaryDirectory localTmpDir("testDelete");

    // Delete directory - Empty local id & path provided => canRun == false
    DeleteJob jobEmptyLocalDirId(_driveDbId, remoteTmpDir.id(), "", "", NodeType::Directory);
    CPPUNIT_ASSERT(!jobEmptyLocalDirId.canRun());

    // Delete directory - A local dir exists with the same path & id => canRun == false
    DeleteJob jobLocalDirExists(_driveDbId, remoteTmpDir.id(), localTmpDir.id(), localTmpDir.path(), NodeType::Directory);
    CPPUNIT_ASSERT(!jobLocalDirExists.canRun());

    // Delete directory - A local dir exists with the same path but not the same id => canRun == true
    DeleteJob jobLocalDirSynonymExists(_driveDbId, remoteTmpDir.id(), "1234", localTmpDir.path(), NodeType::Directory);
    CPPUNIT_ASSERT(jobLocalDirSynonymExists.canRun());
    ExitInfo exitInfo = jobLocalDirSynonymExists.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);

    // Check that the dir has been deleted
    const bool dirExists = existsInRemoteDirectory(remoteTmpDir.name(), _remoteDirId, NodeType::Directory);
    CPPUNIT_ASSERT(!dirExists);

    remoteTmpDir.setDeleted();
}

void TestNetworkJobs::testDownload() {
    {
        const LocalTemporaryDirectory temporaryDirectory("tmp");
        const LocalTemporaryDirectory temporaryDirectorySync("syncDir", _localTempDir.path());
        SyncPath localDestFilePath = temporaryDirectorySync.path() / "test_file.txt";

        _cacheDirectory = std::make_shared<CacheDirectory>(temporaryDirectorySync.path());

        const auto epochNow = std::chrono::system_clock::now().time_since_epoch();
        auto creationTimeIn = std::chrono::duration_cast<std::chrono::seconds>(epochNow);
        auto modificationTimeIn = creationTimeIn + std::chrono::minutes(1);
        int64_t sizeOut = 0;
        // Download (CREATE propagation)
        {
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testFileRemoteId, localDestFilePath, 0,
                                                          creationTimeIn.count(), modificationTimeIn.count(), false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            const ExitCode exitCode = job.runSynchronously();
            sizeOut = job.size();
            CPPUNIT_ASSERT(exitCode == ExitCode::Ok);
        }

        // Check that the file has been copied
        CPPUNIT_ASSERT(std::filesystem::exists(localDestFilePath));

        // Check that the tmp file has been deleted
        CPPUNIT_ASSERT(std::filesystem::is_empty(temporaryDirectory.path()));

        // Check file content
        {
            std::ifstream ifs(localDestFilePath.string().c_str());
            std::string content((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
            CPPUNIT_ASSERT(content == "test");
        }

        // Check file dates and size
        {
            FileStat fileStat;
            IoError ioError = IoError::Success;
            IoHelper::getFileStat(localDestFilePath, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive);
            CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
#if defined(KD_MACOS) or defined(KD_WINDOWS)
            CPPUNIT_ASSERT_EQUAL(fileStat.creationTime, creationTimeIn.count());
#endif
            CPPUNIT_ASSERT_EQUAL(fileStat.modificationTime, modificationTimeIn.count());
            CPPUNIT_ASSERT_EQUAL(fileStat.size, sizeOut);
        }

        // Get nodeid
        NodeId nodeId;
        CPPUNIT_ASSERT(IoHelper::getNodeId(localDestFilePath, nodeId));

        // Download again (EDIT propagation)
        {
            modificationTimeIn += std::chrono::minutes(1);
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testFileRemoteId, localDestFilePath, 0,
                                                          creationTimeIn.count(), modificationTimeIn.count(), false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            const ExitCode exitCode = job.runSynchronously();
            sizeOut = job.size();
            CPPUNIT_ASSERT(exitCode == ExitCode::Ok);
        }

        // Check file content
        {
            std::ifstream ifs(localDestFilePath.string().c_str());
            std::string content((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
            CPPUNIT_ASSERT(content == "test");
        }

        // Check file dates and size
        {
            FileStat fileStat;
            IoError ioError = IoError::Success;
            IoHelper::getFileStat(localDestFilePath, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive);
            CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
#if defined(KD_MACOS) or defined(KD_WINDOWS)
            CPPUNIT_ASSERT_EQUAL(fileStat.creationTime, creationTimeIn.count());
#endif
            CPPUNIT_ASSERT_EQUAL(fileStat.modificationTime, modificationTimeIn.count());
            CPPUNIT_ASSERT_EQUAL(fileStat.size, sizeOut);
        }

        // Check that the node id has not changed
        NodeId nodeId2;
        CPPUNIT_ASSERT(IoHelper::getNodeId(localDestFilePath, nodeId2));
        CPPUNIT_ASSERT(nodeId == nodeId2);

        // Download again but as an EDIT to be propagated on a hydrated placeholder
#if defined(KD_MACOS)
        {
            // Set file status
            IoError ioError = IoError::Success;
            CPPUNIT_ASSERT(
                    IoHelper::setXAttrValue(localDestFilePath, litesync_attrs::status, litesync_attrs::statusOffline, ioError));
            CPPUNIT_ASSERT(ioError == IoError::Success);
        }
#endif

        {
            auto vfs = std::make_shared<MockVfs<VfsOff>>(VfsSetupParams(Log::instance()->getLogger()));
            vfs->setMockForceStatus([]([[maybe_unused]] const SyncPath & /*path*/,
                                       [[maybe_unused]] const VfsStatus & /*vfsStatus*/) -> ExitInfo { return ExitCode::Ok; });

            DownloadJob job(vfs, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testFileRemoteId, localDestFilePath, 0,
                                                          creationTimeIn.count(), modificationTimeIn.count(), false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            const ExitCode exitCode = job.runSynchronously();
            CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitCode);
            CPPUNIT_ASSERT_EQUAL(true, job._isHydrated);
            sizeOut = job.size();
        }

        // Check file content
        {
            std::ifstream ifs(localDestFilePath.string().c_str());
            std::string content((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
            CPPUNIT_ASSERT(content == "test");
        }

        // Check file dates
        {
            FileStat fileStat;
            IoError ioError = IoError::Success;
            IoHelper::getFileStat(localDestFilePath, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive);
            CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
#if defined(KD_MACOS) or defined(KD_WINDOWS)
            CPPUNIT_ASSERT_EQUAL(fileStat.creationTime, creationTimeIn.count());
#endif
            CPPUNIT_ASSERT_EQUAL(fileStat.modificationTime, modificationTimeIn.count());
            CPPUNIT_ASSERT_EQUAL(fileStat.size, sizeOut);
        }

        // Check that the node id has not changed
        CPPUNIT_ASSERT(IoHelper::getNodeId(localDestFilePath, nodeId2));
        CPPUNIT_ASSERT(nodeId == nodeId2);

#if defined(KD_MACOS)
        {
            // Check that the file is still hydrated
            IoError ioError = IoError::Success;
            std::string value;
            CPPUNIT_ASSERT(IoHelper::getXAttrValue(localDestFilePath, litesync_attrs::status, value, ioError));
            CPPUNIT_ASSERT(ioError == IoError::Success);
            CPPUNIT_ASSERT(value == litesync_attrs::statusOffline);
        }
#endif

        // Download again (EDIT propagation) but cache directory has been deleted
        {
            SyncPath cacheDirectoryPath;
            CPPUNIT_ASSERT(_cacheDirectory->path(cacheDirectoryPath));
            (void) IoHelper::deleteItem(cacheDirectoryPath);

            modificationTimeIn += std::chrono::minutes(1);
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testFileRemoteId, localDestFilePath, 0,
                                                          creationTimeIn.count(), modificationTimeIn.count(), false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, job.runSynchronously().code());
        }

#if defined(KD_WINDOWS)
        // Download again but local file is now hidden
        IoHelper::setFileHidden(localDestFilePath, true);
        {
            modificationTimeIn += std::chrono::minutes(1);
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testFileRemoteId, localDestFilePath, 0,
                                                          creationTimeIn.count(), modificationTimeIn.count(), false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, job.runSynchronously().code());

            // Check that the file is still hidden
            bool isHidden = false;
            IoError ioError = IoError::Unknown;
            CPPUNIT_ASSERT(IoHelper::checkIfIsHiddenFile(localDestFilePath, isHidden, ioError));
            CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
            CPPUNIT_ASSERT(isHidden);
        }
#endif
    }

    // Cross Device Link
    {
        const LocalTemporaryDirectory temporaryDirectory("tmp");
        const LocalTemporaryDirectory temporaryDirectorySync("syncDir", _localTempDir.path());
        _cacheDirectory = std::make_shared<CacheDirectory>(temporaryDirectorySync.path());
        SyncPath localDestFilePath = temporaryDirectorySync.path() / "test_file.txt";
        std::function<void(const SyncPath &srcPath, const SyncPath &destPath, std::error_code &ec)> MockRename =
                []([[maybe_unused]] const SyncPath &, [[maybe_unused]] const SyncPath &, std::error_code &ec) {
#if defined(KD_WINDOWS)
                    ec = std::make_error_code(static_cast<std::errc>(ERROR_NOT_SAME_DEVICE));
#else
                    ec = std::make_error_code(std::errc::cross_device_link);
#endif
                };
        IoHelperTestUtilities::setRename(MockRename);
        // CREATE
        {
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testFileRemoteId, localDestFilePath, 0, 0, 0, true},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            const ExitCode exitCode = job.runSynchronously();
            CPPUNIT_ASSERT_GREATER(int64_t{-1}, job.size());
            CPPUNIT_ASSERT(exitCode == ExitCode::Ok);
        }

        // Check that the file has been copied
        CPPUNIT_ASSERT(std::filesystem::exists(localDestFilePath));

        // Check that the tmp file has been deleted
        CPPUNIT_ASSERT(std::filesystem::is_empty(temporaryDirectory.path()));

        // Check file content
        {
            std::ifstream ifs(localDestFilePath.string().c_str());
            std::string content((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
            CPPUNIT_ASSERT(content == "test");
        }

        // EDIT
        {
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testFileRemoteId, localDestFilePath, 0, 0, 0, false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            const ExitCode exitCode = job.runSynchronously();
            CPPUNIT_ASSERT_GREATER(int64_t{-1}, job.size());
            CPPUNIT_ASSERT(exitCode == ExitCode::Ok);
        }

        // Check that the tmp file has been deleted
        CPPUNIT_ASSERT(std::filesystem::is_empty(temporaryDirectory.path()));

        // Check file content
        {
            std::ifstream ifs(localDestFilePath.string().c_str());
            std::string content((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
            CPPUNIT_ASSERT(content == "test");
        }

        IoHelperTestUtilities::resetFunctions();
    }

    // Not Enough disk space (simulated by injecting a tiny free disk space)
    {
        const LocalTemporaryDirectory temporaryDirectory("tmp");
        const SyncPath local9MoFilePath = temporaryDirectory.path() / "9Mo.txt";
        const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testDownload");
        std::ofstream ofs(local9MoFilePath, std::ios::binary);
        ofs << std::string(9 * 1000000, 'a');
        ofs.close();

        // Upload file
        UploadJobCreate uploadJob(_driveDbId, temporaryDirectory.path(), local9MoFilePath.filename(), Str2SyncName("9Mo.txt"),
                                  remoteTmpDir.id(), testhelpers::defaultTime, testhelpers::defaultTime);
        (void) uploadJob.runSynchronously();
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, uploadJob.exitInfo().code());

        const LocalTemporaryDirectory destDirectory("dest");
        const auto cacheDirectory = std::make_shared<CacheDirectory>(destDirectory.path());

        // Simulate a disk with only 8Mo of free space, whatever the path.
        DownloadJob::_getFreeDiskSpaceFn = [](const SyncPath &) -> int64_t { return 8 * 1000000; };

        // Not Enough disk space (destination dir)
        {
            // Trying to download a file with size 9Mo on a disk with only 8Mo free should fail with SystemError,
            // NotEnoughDiskSpace.
            const SyncPath localDestFilePath = destDirectory.path() / "9Mo.txt";
            DownloadJob downloadJob(
                    nullptr, cacheDirectory,
                    DownloadJob::FileDownloadInfo{_driveDbId, remoteTmpDir.id(), localDestFilePath, 0, 0, 0, false},
                    DownloadJob::DateTimePolicy::ApplyDateTime);

            (void) downloadJob.runSynchronously();
            CPPUNIT_ASSERT_EQUAL(int64_t{-1}, downloadJob.size());
            CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::NotEnoughDiskSpace), downloadJob.exitInfo());
        }

        // Restore the default free disk space function.
        DownloadJob::_getFreeDiskSpaceFn = [](const SyncPath &path) { return Utility::getFreeDiskSpace(path); };
    }

    // Empty file
    {
        const LocalTemporaryDirectory temporaryDirectory("tmp");
        const SyncPath local0bytesFilePath = temporaryDirectory.path() / "0bytes.txt";
        const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testDownload0bytesFile");
        std::ofstream(local0bytesFilePath).close();

        // Upload file
        UploadJobCreate uploadJob(_driveDbId, temporaryDirectory.path(), local0bytesFilePath.filename(),
                                  Str2SyncName("0bytes.txt"), remoteTmpDir.id(), 0, 0);
        uploadJob.runSynchronously();
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, uploadJob.exitInfo().code());
        const NodeId remote0bytesFileId = uploadJob.nodeId();
        const LocalTemporaryDirectory temporaryDirectorySync("syncDir", _localTempDir.path());
        _cacheDirectory = std::make_shared<CacheDirectory>(temporaryDirectorySync.path());
        const SyncPath localDestFilePath = temporaryDirectorySync.path() / "empty_file.txt";
        // Download an empty file
        {
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, remote0bytesFileId, localDestFilePath, 0, 0, 0, false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            (void) job.runSynchronously();
            CPPUNIT_ASSERT_EQUAL(int64_t{0}, job.size());
            CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, job.exitInfo().code());
        }
        // Check that the file has been copied
        CPPUNIT_ASSERT(std::filesystem::exists(localDestFilePath));
    }

    // File symlink
    {
        const LocalTemporaryDirectory temporaryDirectory("tmp");
        const LocalTemporaryDirectory temporaryDirectorySync("syncDir", _localTempDir.path());
        _cacheDirectory = std::make_shared<CacheDirectory>(temporaryDirectorySync.path());
        SyncPath localDestFilePath = temporaryDirectorySync.path() / "test_sl";

        const auto epochNow = std::chrono::system_clock::now().time_since_epoch();
        auto creationTimeIn = std::chrono::duration_cast<std::chrono::seconds>(epochNow);
        auto modificationTimeIn = creationTimeIn + std::chrono::minutes(1);

        // Download a file symlink
        {
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testFileSymlinkRemoteId, localDestFilePath, 0,
                                                          creationTimeIn.count(), modificationTimeIn.count(), false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            const ExitCode exitCode = job.runSynchronously();
            CPPUNIT_ASSERT_GREATER(int64_t{-1}, job.size());
            CPPUNIT_ASSERT(exitCode == ExitCode::Ok);
        }

        // Check that the file has been copied
        bool exists = false;
        IoError error = IoError::Success;
        CPPUNIT_ASSERT(IoHelper::checkIfPathExists(localDestFilePath, exists, error, IoHelper::PathCheckOption::Insensitive) &&
                       exists);

        // Check that the tmp file has been deleted
        CPPUNIT_ASSERT(std::filesystem::is_empty(temporaryDirectory.path()));

        // Check file dates
        {
            FileStat fileStat;
            IoError ioError = IoError::Success;
            IoHelper::getFileStat(localDestFilePath, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive);
            CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
#if defined(KD_MACOS) or defined(KD_WINDOWS)
            CPPUNIT_ASSERT_EQUAL(fileStat.creationTime, creationTimeIn.count());
#endif
            CPPUNIT_ASSERT_EQUAL(fileStat.modificationTime, modificationTimeIn.count());
        }
    }

    // Folder symlink
    {
        const LocalTemporaryDirectory temporaryDirectory("tmp");
        const LocalTemporaryDirectory temporaryDirectorySync("syncDir", _localTempDir.path());
        _cacheDirectory = std::make_shared<CacheDirectory>(temporaryDirectorySync.path());
        SyncPath localDestFilePath = temporaryDirectorySync.path() / "Test_sl";

        const auto epochNow = std::chrono::system_clock::now().time_since_epoch();
        auto creationTimeIn = std::chrono::duration_cast<std::chrono::seconds>(epochNow);
        auto modificationTimeIn = creationTimeIn + std::chrono::minutes(1);

        // Download a folder symlink
        {
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testFolderSymlinkRemoteId, localDestFilePath, 0,
                                                          creationTimeIn.count(), modificationTimeIn.count(), false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            const ExitCode exitCode = job.runSynchronously();
            CPPUNIT_ASSERT_GREATER(int64_t{-1}, job.size());
            CPPUNIT_ASSERT(exitCode == ExitCode::Ok);
        }

        // Check that the file has been copied
        bool exists = false;
        IoError error = IoError::Success;
        CPPUNIT_ASSERT(IoHelper::checkIfPathExists(localDestFilePath, exists, error, IoHelper::PathCheckOption::Insensitive) &&
                       exists);

        // Check that the tmp file has been deleted
        CPPUNIT_ASSERT(std::filesystem::is_empty(temporaryDirectory.path()));

        // Check file dates
        {
            FileStat fileStat;
            IoError ioError = IoError::Success;
            IoHelper::getFileStat(localDestFilePath, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive);
            CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
#if defined(KD_MACOS) or defined(KD_WINDOWS)
            CPPUNIT_ASSERT_EQUAL(fileStat.creationTime, creationTimeIn.count());
#endif
            CPPUNIT_ASSERT_EQUAL(fileStat.modificationTime, modificationTimeIn.count());
        }
    }

#if defined(KD_MACOS)
    {
        const LocalTemporaryDirectory temporaryDirectory("tmp");
        const LocalTemporaryDirectory temporaryDirectorySync("syncDir", _localTempDir.path());
        _cacheDirectory = std::make_shared<CacheDirectory>(temporaryDirectorySync.path());
        SyncPath localDestFilePath = temporaryDirectorySync.path() / "test_alias_good";

        const auto epochNow = std::chrono::system_clock::now().time_since_epoch();
        auto creationTimeIn = std::chrono::duration_cast<std::chrono::seconds>(epochNow);
        auto modificationTimeIn = creationTimeIn + std::chrono::minutes(1);

        // Download a valid alias
        {
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testAliasGoodRemoteId, localDestFilePath, 0,
                                                          creationTimeIn.count(), modificationTimeIn.count(), false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            const ExitCode exitCode = job.runSynchronously();
            CPPUNIT_ASSERT_GREATER(int64_t{-1}, job.size());
            CPPUNIT_ASSERT(exitCode == ExitCode::Ok);
        }

        // Check that the file has been copied
        CPPUNIT_ASSERT(std::filesystem::exists(localDestFilePath));

        // Check that the tmp file has been deleted
        CPPUNIT_ASSERT(std::filesystem::is_empty(temporaryDirectory.path()));

        // Check file dates
        {
            FileStat fileStat;
            IoError ioError = IoError::Success;
            IoHelper::getFileStat(localDestFilePath, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive);
            CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
            CPPUNIT_ASSERT_EQUAL(fileStat.creationTime, creationTimeIn.count());
            CPPUNIT_ASSERT_EQUAL(fileStat.modificationTime, modificationTimeIn.count());
        }
    }

    {
        const LocalTemporaryDirectory temporaryDirectory("tmp");
        const LocalTemporaryDirectory temporaryDirectorySync("syncDir", _localTempDir.path());
        _cacheDirectory = std::make_shared<CacheDirectory>(temporaryDirectorySync.path());
        SyncPath localDestFilePath = temporaryDirectorySync.path() / "test_alias_dnd";

        // Download an invalid alias (not imported by the desktop app)
        {
            DownloadJob job(nullptr, _cacheDirectory,
                            DownloadJob::FileDownloadInfo{_driveDbId, testAliasDnDRemoteId, localDestFilePath, 0, 0, 0, false},
                            DownloadJob::DateTimePolicy::ApplyDateTime);
            const ExitCode exitCode = job.runSynchronously();
            CPPUNIT_ASSERT(exitCode == ExitCode::Ok);
        }

        // Check that the file has been copied
        CPPUNIT_ASSERT(std::filesystem::exists(localDestFilePath));

        // Check that the tmp file has been deleted
        CPPUNIT_ASSERT(std::filesystem::is_empty(temporaryDirectory.path()));
    }

    {
        const LocalTemporaryDirectory temporaryDirectory("tmp");
        const LocalTemporaryDirectory temporaryDirectorySync("syncDir", _localTempDir.path());
        _cacheDirectory = std::make_shared<CacheDirectory>(temporaryDirectorySync.path());
        SyncPath localDestFilePath = temporaryDirectorySync.path() / "test_alias_corrupted";

        // Download an invalid alias (corrupted)
        {
            DownloadJob job(
                    nullptr, _cacheDirectory,
                    DownloadJob::FileDownloadInfo{_driveDbId, testAliasCorruptedRemoteId, localDestFilePath, 0, 0, 0, false},
                    DownloadJob::DateTimePolicy::ApplyDateTime);
            const ExitCode exitCode = job.runSynchronously();
            CPPUNIT_ASSERT(exitCode == ExitCode::SystemError);
        }

        // Check that the file has NOT been copied
        CPPUNIT_ASSERT(!std::filesystem::exists(localDestFilePath));

        // Check that the tmp file has been deleted
        CPPUNIT_ASSERT(std::filesystem::is_empty(temporaryDirectory.path()));
    }
#endif
}

void TestNetworkJobs::testDownloadHasEnoughSpace() {
    const LocalTemporaryDirectory temporaryDirectory("tmp");
    const auto &logger = Log::instance()->getLogger();

    // Save the default free disk space function to restore it at the end.
    const auto defaultFreeDiskSpaceFn = DownloadJob::_getFreeDiskSpaceFn;

    // Simulate a disk with only 8Mo of free space for the small partition path.
    const SyncPath smallPartitionPath = temporaryDirectory.path() / "small";
    const auto simulatedFreeSpace = [&smallPartitionPath](const SyncPath &path) {
        return path == smallPartitionPath ? 8 * 1000000 : Utility::getFreeDiskSpace(path);
    };
    DownloadJob::_getFreeDiskSpaceFn = simulatedFreeSpace;

    // Enough disk space on both paths
    CPPUNIT_ASSERT(DownloadJob::hasEnoughPlace(temporaryDirectory.path(), temporaryDirectory.path(), 9000000, logger));

    // Enough disk space on destination path, but not on tmp path
    CPPUNIT_ASSERT(!DownloadJob::hasEnoughPlace(temporaryDirectory.path(), smallPartitionPath, 9000000, logger));

    // Enough disk space on tmp path, but not on destination path
    CPPUNIT_ASSERT(!DownloadJob::hasEnoughPlace(smallPartitionPath, temporaryDirectory.path(), 9000000, logger));

    // Not enough disk space on both paths
    CPPUNIT_ASSERT(!DownloadJob::hasEnoughPlace(smallPartitionPath, smallPartitionPath, 9000000, logger));

    // Restore the default free disk space function.
    DownloadJob::_getFreeDiskSpaceFn = defaultFreeDiskSpaceFn;
}

void TestNetworkJobs::testSearch() {
    SearchJob job(_driveDbId, "test");
    CPPUNIT_ASSERT(job.runSynchronously());
    CPPUNIT_ASSERT(!job.searchResults().empty());
    CPPUNIT_ASSERT(!job.cursor().empty());
}

void TestNetworkJobs::testDownloadAborted() {
    const LocalTemporaryDirectory temporaryDirectory("testDownloadAborted", _localTempDir.path());
    _cacheDirectory = std::make_shared<CacheDirectory>(temporaryDirectory.path());
    const SyncPath localDestFilePath = temporaryDirectory.path() / "test_download";
    auto job = std::make_shared<DownloadJob>(
            nullptr, _cacheDirectory,
            DownloadJob::FileDownloadInfo{_driveDbId, testBigFileRemoteId, localDestFilePath, 0, 0, 0, false},
            DownloadJob::DateTimePolicy::ApplyDateTime);
    SyncJobManagerSingleton::instance()->queueAsyncJob(job);

    int counter = 0;
    while (!job->isRunning()) {
        Utility::msleep(10);
        CPPUNIT_ASSERT_LESS(500, ++counter); // Wait at most 5sec
    }
    job->abort();

    Utility::msleep(1000); // Wait 1sec
    job.reset();

    CPPUNIT_ASSERT(!std::filesystem::exists(localDestFilePath));
}

void TestNetworkJobs::testGetAvatar() {
    GetInfoUserJob job(_userDbId);
    ExitCode exitCode = job.runSynchronously();
    CPPUNIT_ASSERT(exitCode == ExitCode::Ok);

    CPPUNIT_ASSERT(job.jsonRes());
    const std::string avatarUrl = job.avatarUrl();

    GetAvatarJob avatarJob(avatarUrl);
    exitCode = avatarJob.runSynchronously();
    CPPUNIT_ASSERT(exitCode == ExitCode::Ok);

    CPPUNIT_ASSERT(avatarJob.avatar());
    CPPUNIT_ASSERT(!avatarJob.avatar().get()->empty());
}

void TestNetworkJobs::testGetDriveList() {
    GetDrivesListJob job(_userDbId);
    job.runSynchronously();
    const ExitCode exitCode = job.runSynchronously();
    CPPUNIT_ASSERT(exitCode == ExitCode::Ok);

    bool found = false;
    Poco::JSON::Array::Ptr data = job.jsonRes()->getArray("data");
    for (size_t i = 0; i < data->size(); i++) {
        Poco::JSON::Object::Ptr obj = data->getObject(static_cast<unsigned int>(i));
        std::string name = obj->get("drive_name");
        found = name == desktopTeamTestDriveName;
        if (found) {
            break;
        }
    }
    CPPUNIT_ASSERT(found);
}

void TestNetworkJobs::testGetFileInfo() {
    {
        GetFileInfoJob job(_driveDbId, testFileRemoteId);
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, job.runSynchronously().code());
        CPPUNIT_ASSERT(job.jsonRes());
        CPPUNIT_ASSERT(job.path().empty());
    }

    // The returned path is relative to the remote drive root.
    {
        GetFileInfoJob jobWithPath(_driveDbId, testFileRemoteId);
        jobWithPath.setWithPath(true);
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, jobWithPath.runSynchronously().code());

        const auto expectedPath =
                SyncPath("Common documents") / "Test kDrive" / "test_ci" / "test_networkjobs" / "test_download.txt";
        CPPUNIT_ASSERT_EQUAL(expectedPath, jobWithPath.path());
    }

    // The returned path is empty if the job requests info on the remote drive root.
    {
        GetFileInfoJob jobWithPath(_driveDbId, "1"); // The identifier of the remote root drive is always 1.
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, jobWithPath.runSynchronously().code());
        jobWithPath.setWithPath(true);
        CPPUNIT_ASSERT(jobWithPath.path().empty());
    }
}

void TestNetworkJobs::testGetFilesInDirectory() {
    {
        GetFilesInDirectoryJob job(_driveDbId, pictureDirRemoteId, {}, TranslationMode::V2ToV3);
        const ExitInfo exitInfo = job.runSynchronously();
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);

        RemoteNodeInfoList nodeInfoList;
        const ExitInfo nodeInfoExitInfo = job.nodeInfoList(nodeInfoList);
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), nodeInfoExitInfo);
        CPPUNIT_ASSERT_EQUAL(size_t{5}, nodeInfoList.size());
    }
    {
        const RemoteTemporaryDirectory tmpRemoteDir(_driveDbId, _remoteDirId, "testGetFileList");
        for (uint16_t i = 0; i < 11; i++) {
            CreateDirJob job(_driveDbId, tmpRemoteDir.id(), Str2SyncName(std::to_string(i)));
            (void) job.runSynchronously();
        }

        Cursor cursor;
        for (auto page = 1; page <= 2; ++page) {
            GetFilesInDirectoryJob job(_driveDbId, tmpRemoteDir.id(), cursor, TranslationMode::V2ToV3);
            job.setListingConf({.limit = 10});
            (void) job.runSynchronously();
            cursor = job.cursor();
            RemoteNodeInfoList nodeInfoList;
            const ExitInfo nodeInfoExitInfo = job.nodeInfoList(nodeInfoList);
            CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), nodeInfoExitInfo);
            if (page == 1) {
                CPPUNIT_ASSERT_EQUAL(size_t{10}, nodeInfoList.size());
            } else {
                CPPUNIT_ASSERT_EQUAL(size_t{1}, nodeInfoList.size());
            }
        }
    }
}

void TestNetworkJobs::testCheckHashMatch() {
    // Download picture-1.jpg once to use as a valid local reference file
    const LocalTemporaryDirectory tmpDir("testGetFileHashMatch", _localTempDir.path());
    _cacheDirectory = std::make_shared<CacheDirectory>(tmpDir.path());
    const SyncPath validLocalFile = tmpDir.path() / "picture-1.jpg";
    {
        DownloadJob downloadJob(nullptr, _cacheDirectory,
                                DownloadJob::FileDownloadInfo{_driveDbId, picture1RemoteId, validLocalFile, 0, 0, 0, false},
                                DownloadJob::DateTimePolicy::ApplyDateTime);
        const ExitInfo exitInfo = downloadJob.runSynchronously();
        CPPUNIT_ASSERT_MESSAGE(toString(exitInfo), exitInfo);
    }
    CPPUNIT_ASSERT(std::filesystem::exists(validLocalFile));

    FileStat validFileStat;
    IoError ioError = IoError::Success;
    CPPUNIT_ASSERT(IoHelper::getFileStat(validLocalFile, &validFileStat, ioError, IoHelper::PathCheckOption::Insensitive));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    const int64_t validSize = validFileStat.size;

    // Create a tampered copy (wrong local content, same remote node)
    const SyncPath tamperedLocalFile = tmpDir.path() / "picture-1-tampered.jpg";
    CPPUNIT_ASSERT(std::filesystem::copy_file(validLocalFile, tamperedLocalFile));
    {
        std::ofstream ofs(tamperedLocalFile, std::ios::binary | std::ios::app);
        ofs << "corrupted";
    }

    // Create a dummy file that has the same size as the valid file (to bypass size check but fail hash)
    const SyncPath sameSizeDifferentContentFile = tmpDir.path() / "picture-1-same-size.jpg";
    {
        std::ofstream ofs(sameSizeDifferentContentFile, std::ios::binary);
        ofs << std::string(static_cast<size_t>(validSize), 'X');
    }

    // Create an empty file (wrong size → should skip API call and trigger download)
    const SyncPath emptyLocalFile = tmpDir.path() / "picture-1-empty.jpg";
    std::ofstream(emptyLocalFile).close();

    struct TestCase {
            std::string name;
            SyncPath localFile;
            NodeId remoteNodeId;
            int64_t localSize;
            int64_t remoteSize;
            bool expectedShouldDownload;
            ExitCode expectedExitCode;
    };

    const std::vector<TestCase> testCases = {
            // Both hash and size match → file is in sync
            {"MatchingHashAndSize", validLocalFile, picture1RemoteId, validSize, validSize, false, ExitCode::Ok},

            // Local file is corrupted but size is provided as matching → hash mismatch detected
            {"LocalFileTampered_SizeForcedMatch", tamperedLocalFile, picture1RemoteId, validSize, validSize, true, ExitCode::Ok},

            // Wrong remote node ID → API returns a different hash → mismatch
            {"WrongRemoteNodeId", validLocalFile, testFileRemoteId, validSize, validSize, true, ExitCode::Ok},

            // Sizes differ → job aborts immediately, no API call, shouldDownload stays true
            {"SizeMismatch_EmptyLocal", emptyLocalFile, picture1RemoteId, 0, validSize, true, ExitCode::Ok},

            // Same size, different content → passes size check, hash mismatch detected
            {"SameSizeDifferentContent", sameSizeDifferentContentFile, picture1RemoteId, validSize, validSize, true,
             ExitCode::Ok},
    };

    for (const auto &tc: testCases) {
        CheckHashMatchJob job(_driveDbId, tc.localFile, tc.remoteNodeId, tc.remoteSize);
        job.runSynchronously();
        CPPUNIT_ASSERT_EQUAL_MESSAGE(tc.name + ": unexpected exit code", tc.expectedExitCode, job.exitInfo().code());
        CPPUNIT_ASSERT_EQUAL_MESSAGE(tc.name + ": unexpected shouldDownload", tc.expectedShouldDownload, !job.hashMatch());
    }
}

void TestNetworkJobs::testFullFileListWithCursorCsv() {
    {
        CsvFullFileListWithCursorJob job(_driveDbId, RemoteNodeId{"3"}, CsvFullFileListWithCursorJob::FolderType::Regular, {},
                                         CsvFullFileListWithCursorJob::Zip::Off);
        const ExitInfo exitInfo = job.runSynchronously();
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);

        const std::string cursor = job.getCursor();
        CPPUNIT_ASSERT(!cursor.empty());

        Count counter = 0;
        RemoteSnapshotItem item;
        bool error = false;
        bool ignore = false;
        bool eof = false;
        while (job.getItem(item, error, ignore, eof)) {
            if (ignore) continue;
            if (item.parentId() == pictureDirRemoteId) ++counter;
        }

        CPPUNIT_ASSERT_EQUAL(Count{5}, counter);
        CPPUNIT_ASSERT(eof);
    }
}

void TestNetworkJobs::testFullFileListWithCursorCsvZip() {
    {
        CsvFullFileListWithCursorJob job(_driveDbId, RemoteNodeId{"3"}, CsvFullFileListWithCursorJob::FolderType::Regular, {},
                                         CsvFullFileListWithCursorJob::Zip::On);
        const ExitInfo exitInfo = job.runSynchronously();
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);

        const std::string cursor = job.getCursor();
        CPPUNIT_ASSERT(!cursor.empty());

        Count counter = 0;
        RemoteSnapshotItem item;
        bool error = false;
        bool ignore = false;
        bool eof = false;
        while (job.getItem(item, error, ignore, eof)) {
            if (ignore) continue;
            if (item.parentId() == pictureDirRemoteId) ++counter;
        }

        CPPUNIT_ASSERT_EQUAL(Count{5}, counter);
        CPPUNIT_ASSERT(eof);
    }

    // Send a request that violates validation rules and make sure the reply is correctly decompressed.
    {
        CsvFullFileListWithCursorJob job(_driveDbId, RemoteNodeId{"invalid"}, CsvFullFileListWithCursorJob::FolderType::SyncRoot,
                                         /*blacklist*/ {}, CsvFullFileListWithCursorJob::Zip::On);
        const ExitInfo exitInfo = job.runSynchronously();
        CPPUNIT_ASSERT(!exitInfo);

        CPPUNIT_ASSERT(job.hasErrorApi());
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::InvalidSync, ExitCause::SyncDirAccessError), job.exitInfo());
    }
}

void TestNetworkJobs::testFullFileListWithCursorCsvBlacklist() {
    CsvFullFileListWithCursorJob job(_driveDbId, RemoteNodeId{"1"}, CsvFullFileListWithCursorJob::FolderType::SyncRoot,
                                     {pictureDirRemoteId}, CsvFullFileListWithCursorJob::Zip::On);
    const ExitInfo exitInfo = job.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);

    const std::string cursor = job.getCursor();
    CPPUNIT_ASSERT(!cursor.empty());

    Count counter = 0;
    RemoteSnapshotItem item;
    bool error = false;
    bool ignore = false;
    bool eof = false;
    while (job.getItem(item, error, ignore, eof)) {
        if (ignore) continue;
        if (item.parentId() == pictureDirRemoteId) ++counter;
    }

    CPPUNIT_ASSERT_EQUAL(Count{0}, counter);
    CPPUNIT_ASSERT(eof);
}

void TestNetworkJobs::testFullFileListWithCursorMissingEof() {
    CsvFullFileListWithCursorJob job(_driveDbId, "1", CsvFullFileListWithCursorJob::FolderType::SyncRoot);
    const ExitInfo exitInfo = job.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);

    const std::string cursor = job.getCursor();
    CPPUNIT_ASSERT(!cursor.empty());

    Count counter = 0;
    RemoteSnapshotItem item;
    bool error = false;
    bool ignore = false;
    bool eof = false;
    // Call getItem only once to simulate a truncated CSV file
    job.getItem(item, error, ignore, eof);
    if (item.parentId() == pictureDirRemoteId) ++counter;

    CPPUNIT_ASSERT_LESS(Count{5}, counter);
    CPPUNIT_ASSERT(!eof);
}

void TestNetworkJobs::testGetInfoUser() {
    GetInfoUserJob job(_userDbId);
    const ExitCode exitCode = job.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitCode);

    if (testhelpers::isRunningOnCI()) {
        CPPUNIT_ASSERT_EQUAL(std::string("John Doe"), job.name());
        CPPUNIT_ASSERT_EQUAL(std::string("john.doe@nogafam.ch"), job.email());
        CPPUNIT_ASSERT_EQUAL(false, job.isStaff());
    }
}

void TestNetworkJobs::testGetInfoDrive() {
    GetInfoDriveJob job(_driveDbId);
    const ExitCode exitCode = job.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitCode);

    CPPUNIT_ASSERT_EQUAL(std::string("kDrive Desktop Team"), job.name());
    CPPUNIT_ASSERT_EQUAL(std::string("pro"), job.packInfo().name());
    CPPUNIT_ASSERT(!job.packInfo().isFree());
    // The API documents this quota as text: check the real shape.
    CPPUNIT_ASSERT(job.sharedLinkQuota() > 0);
}

void TestNetworkJobs::testGetInfoDriveSharedLinkQuota() {
    class GetInfoDriveJobMock final : public GetInfoDriveJob {
        public:
            using GetInfoDriveJob::GetInfoDriveJob;
            using GetInfoDriveJob::handleJsonResponse;
    };

    const auto replyBody = [](const std::string &quotaJson) {
        return R"({"result":"success","data":{"name":"drive","size":1000,"account_admin":true,"account_id":1,)"
               R"("is_locked":false,"used_size":10)" +
               quotaJson + "}}";
    };

    {
        GetInfoDriveJobMock job(_driveDbId);
        CPPUNIT_ASSERT(job.handleJsonResponse(replyBody(R"(,"quota":{"shared_link":{"current":3,"max":1000}})")));
        CPPUNIT_ASSERT_EQUAL(int64_t{1000}, job.sharedLinkQuota());
    }
    // The quota is optional: the drive info must still load without it.
    {
        GetInfoDriveJobMock job(_driveDbId);
        CPPUNIT_ASSERT(job.handleJsonResponse(replyBody("")));
        CPPUNIT_ASSERT_EQUAL(int64_t{0}, job.sharedLinkQuota());
    }
}

void TestNetworkJobs::testThumbnail() {
    GetThumbnailJob job(_driveDbId, picture1RemoteId.c_str(), 50);
    const ExitCode exitCode = job.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitCode);

    CPPUNIT_ASSERT(!job.octetStreamRes().empty());
}

void TestNetworkJobs::testDuplicateRenameMove() {
    // Create the file to be duplicated inside a temporary remote directory.
    const RemoteTemporaryDirectory remoteSourceTmpDir(_driveDbId, _remoteDirId, "testDuplicateRenameMoveSource");

    const SyncName filename =
            Str("file_to_duplicate_") + Str2SyncName(CommonUtility::generateRandomStringAlphaNum()) + Str(".txt");
    CopyToDirectoryJob copyFileJob(_driveDbId, testFileRemoteId, remoteSourceTmpDir.id(), filename);
    const ExitCode copyFileJobExitCode = copyFileJob.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, copyFileJobExitCode);

    // Duplicate the uploaded file
    DuplicateJob dupJob(_driveDbId, copyFileJob.nodeId(), Str("test_duplicate.txt"));
    const ExitCode duplicateJobExitCode = dupJob.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, duplicateJobExitCode);

    NodeId dupFileId;
    if (dupJob.jsonRes()) {
        Poco::JSON::Object::Ptr dataObj = dupJob.jsonRes()->getObject(dataKey);
        if (dataObj) {
            dupFileId = dataObj->get(idKey).toString();
        }
    }

    CPPUNIT_ASSERT(!dupFileId.empty());

    // Move
    const RemoteTemporaryDirectory remoteTargetTmpDir(_driveDbId, _remoteDirId, "testDuplicateRenameMoveTarget");
    MoveJob moveJob(_driveDbId, "", dupFileId, remoteTargetTmpDir.id());
    moveJob.setBypassCheck(true);
    const ExitCode moveExitCode = moveJob.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, moveExitCode);

    GetFilesInDirectoryJob fileListJob(_driveDbId, remoteTargetTmpDir.id(), {}, TranslationMode::V2ToV3);
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), fileListJob.runSynchronously());

    Poco::JSON::Object::Ptr resObj = fileListJob.jsonRes();
    CPPUNIT_ASSERT(resObj);
    Poco::JSON::Array::Ptr dataArray = resObj->getArray(dataKey);
    CPPUNIT_ASSERT_EQUAL(dupFileId, NodeId(dataArray->getObject(0)->get(idKey).convert<std::string>()));
    CPPUNIT_ASSERT_EQUAL(std::string("test_duplicate.txt"), dataArray->getObject(0)->get(nameKey).convert<std::string>());
}
void TestNetworkJobs::testRename() {
    // Rename
    const SyncName filename = Str("test_rename_") + Str2SyncName(CommonUtility::generateRandomStringAlphaNum()) + Str(".txt");
    RenameJob reNameJob(_driveDbId, testFileRemoteRenameId, filename);
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), reNameJob.runSynchronously());

    // Check the name has changed
    GetFileInfoJob fileInfoJob(_driveDbId, testFileRemoteRenameId);
    ExitCode exitCode = fileInfoJob.runSynchronously();
    CPPUNIT_ASSERT(exitCode == ExitCode::Ok);

    Poco::JSON::Object::Ptr dataObj = fileInfoJob.jsonRes()->getObject(dataKey);
    SyncName name;
    if (dataObj) {
        name = Str2SyncName(dataObj->get(nameKey).toString());
    }
    CPPUNIT_ASSERT(name == filename);
}

void TestNetworkJobs::testUpload(const SyncTime creationTimeIn, const SyncTime modificationTimeIn, SyncTime &creationTimeOut,
                                 SyncTime &modificationTimeOut) {
    const LocalTemporaryDirectory temporaryDirectory("testUpload");
    const SyncPath localFilePath = temporaryDirectory.path() / Str("test_file.txt");
    testhelpers::generateOrEditTestFile(localFilePath);
    (void) IoHelper::setFileDates(localFilePath, creationTimeIn, modificationTimeIn, false);

    bool exist = false;
    FileStat fileStat;
    IoHelper::getFileStat(localFilePath, &fileStat, exist, IoHelper::PathCheckOption::Insensitive);

    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testUpload");
    const SyncName remoteFileName = Str("remote_file.txt");
    UploadJobCreate job(_driveDbId, temporaryDirectory.path(), localFilePath.filename(), remoteFileName, remoteTmpDir.id(),
                        creationTimeIn, modificationTimeIn);
    ExitCode exitCode = job.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), ExitInfo(exitCode));
    CPPUNIT_ASSERT_EQUAL(fileStat.size, job.size());

    GetFileInfoJob fileInfoJob(_driveDbId, job.nodeId());
    exitCode = fileInfoJob.runSynchronously();
    CPPUNIT_ASSERT(exitCode == ExitCode::Ok);

    Poco::JSON::Object::Ptr dataObj = fileInfoJob.jsonRes()->getObject(dataKey);
    std::string name;
    if (dataObj) {
        (void) JsonParserUtility::extractValue(dataObj, nameKey, name, false);
        (void) JsonParserUtility::extractValue(dataObj, createdAtKey, creationTimeOut, false);
        (void) JsonParserUtility::extractValue(dataObj, lastModifiedAtKey, modificationTimeOut, false);
    }
    CPPUNIT_ASSERT_EQUAL(SyncName2Str(remoteFileName), name);
}

void TestNetworkJobs::testUpload() {
    const auto epochNow = std::chrono::system_clock::now().time_since_epoch();
    const auto creationTimeIn = std::chrono::duration_cast<std::chrono::seconds>(epochNow);
    auto modificationTimeIn = creationTimeIn;
    SyncTime creationTimeOut = 0;
    SyncTime modificationTimeOut = 0;

    testUpload(creationTimeIn.count(), modificationTimeIn.count(), creationTimeOut, modificationTimeOut);
    CPPUNIT_ASSERT_EQUAL(creationTimeIn.count(), creationTimeOut);
    CPPUNIT_ASSERT_EQUAL(modificationTimeIn.count(), modificationTimeOut);

    // Upload job but the local file has a modification far in the future (more than 24h).
    modificationTimeIn += std::chrono::days(10);
    testUpload(creationTimeIn.count(), modificationTimeIn.count(), creationTimeOut, modificationTimeOut);
    CPPUNIT_ASSERT_LESS(modificationTimeIn.count(), modificationTimeOut);
}

class MockUploadJobEdit : public UploadJobEdit {
    public:
        using UploadJobEdit::UploadJobEdit;

        bool uploadPerformed() const { return _uploadPerformed; }

    protected:
        ExitInfo handleResponse(std::istream &is) override {
            _uploadPerformed = true;
            return UploadJobEdit::handleResponse(is);
        }

    private:
        bool _uploadPerformed = false;
};

void TestNetworkJobs::testUploadChecksum() {
    // Upload a file, then modify its content and re-upload it with UploadJobEdit.
    // The hash will differ, so the job must perform a real upload and return a valid node ID.
    const LocalTemporaryDirectory localTmpDir("testUploadChecksum");
    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testUploadChecksum");

    const SyncPath localFilePath = localTmpDir.path() / "test_checksum.txt";
    testhelpers::generateOrEditTestFile(localFilePath);

    const auto epochNow = std::chrono::system_clock::now().time_since_epoch();
    const SyncTime creationTime = std::chrono::duration_cast<std::chrono::seconds>(epochNow).count();
    SyncTime modificationTime = creationTime;

    // Initial upload (CREATE)
    NodeId nodeId;
    int64_t uploadedSize = 0;
    {
        UploadJobCreate createJob(_driveDbId, localTmpDir.path(), localFilePath.filename(), localFilePath.filename().native(),
                                  remoteTmpDir.id(), creationTime, modificationTime);
        const ExitInfo exitInfo = createJob.runSynchronously();
        CPPUNIT_ASSERT_MESSAGE(toString(exitInfo), exitInfo);
        nodeId = createJob.nodeId();
        CPPUNIT_ASSERT(!nodeId.empty());
        uploadedSize = createJob.size();

        // Verify server-side checksum and client-side checksum match for the uploaded file ( file size < 100MB → "xxhash" format)
        CheckHashMatchJob verifyJob(_driveDbId, localFilePath, nodeId, uploadedSize);
        verifyJob.runSynchronously();
        CPPUNIT_ASSERT_EQUAL_MESSAGE("Hash mismatch", true, verifyJob.hashMatch());
    }

    // Modify the local file content so the hash no longer matches the remote
    testhelpers::generateOrEditTestFile(localFilePath);
    modificationTime += 10;

    // EDIT upload — checksum mismatch expected → must upload
    {
        MockUploadJobEdit editJob(_driveDbId, localTmpDir.path(), localFilePath.filename(), nodeId, creationTime,
                                  modificationTime, uploadedSize);
        const ExitInfo exitInfo = editJob.runSynchronously();
        CPPUNIT_ASSERT_MESSAGE(toString(exitInfo), exitInfo);
        CPPUNIT_ASSERT_MESSAGE("Hash mismatch: a real upload should have occurred", editJob.uploadPerformed());
        CPPUNIT_ASSERT_EQUAL(nodeId, editJob.nodeId());
        CPPUNIT_ASSERT_EQUAL(modificationTime, editJob.modificationTime());
        uploadedSize = editJob.size();
    }

    // EDIT upload — same file content
    modificationTime += 10;
    {
        MockUploadJobEdit editJob(_driveDbId, localTmpDir.path(), localFilePath.filename(), nodeId, creationTime,
                                  modificationTime, uploadedSize);
        const ExitInfo exitInfo = editJob.runSynchronously();
        CPPUNIT_ASSERT_MESSAGE(toString(exitInfo), exitInfo);
        // No real upload: hash matched, only the modification date was updated
        CPPUNIT_ASSERT_MESSAGE("Hash match: upload must have been skipped", !editJob.uploadPerformed());
        CPPUNIT_ASSERT_EQUAL(nodeId, editJob.nodeId());
        // The modification time must reflect the server-confirmed value via PostFileModificationDateJob
        CPPUNIT_ASSERT_EQUAL(modificationTime, editJob.modificationTime());
    }

    // Verify server-side modification time
    {
        GetFileInfoJob verifyJob(_driveDbId, nodeId);
        CPPUNIT_ASSERT(verifyJob.runSynchronously());
        CPPUNIT_ASSERT_EQUAL(modificationTime, verifyJob.modificationTime());
    }
}

void TestNetworkJobs::testUploadSessionChecksum() {
    if (!testhelpers::isExtendedTest()) return;

    // Upload a file, then modify its content and re-upload using the EDIT constructor.
    // The hash will differ, so the job must perform a real upload and return a valid node ID.
    const LocalTemporaryDirectory localTmpDir("testUploadSessionChecksum");
    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testUploadSessionChecksum");
    const SyncPath localFilePath = localTmpDir.path() / "test_checksum.txt";
    testhelpers::generateTestFile(localFilePath, 101 * 1024 * 1024, testhelpers::TestFileGenerationMode::PseudoRandom);

    const auto epochNow = std::chrono::system_clock::now().time_since_epoch();
    const SyncTime creationTime = std::chrono::duration_cast<std::chrono::seconds>(epochNow).count();
    SyncTime modificationTime = creationTime;

    // Initial upload (CREATE)
    NodeId nodeId;
    int64_t uploadedSize = 0;
    {
        DriveUploadSession createJob(_driveDbId, nullptr, localTmpDir.path(), localFilePath.filename(),
                                     localFilePath.filename().native(), remoteTmpDir.id(), creationTime, modificationTime, 2);
        const ExitInfo exitInfo = createJob.runSynchronously();
        CPPUNIT_ASSERT_MESSAGE(toString(exitInfo), exitInfo);
        nodeId = createJob.nodeId();
        CPPUNIT_ASSERT(!nodeId.empty());
        uploadedSize = createJob.size();

        // Verify server-side checksum and client-side checksum match for the uploaded file ( file size > 100MB → "N:xxhash"
        // format)
        CheckHashMatchJob verifyJob(_driveDbId, localFilePath, nodeId, uploadedSize);
        verifyJob.runSynchronously();
        CPPUNIT_ASSERT_EQUAL_MESSAGE("Hash mismatch", true, verifyJob.hashMatch());
    }

    // Modify the local file content but keep the same content length so the hash no longer matches the remote
    testhelpers::generateTestFile(localFilePath, 101 * 1024 * 1024, testhelpers::TestFileGenerationMode::PseudoRandom);
    modificationTime += 10;

    // EDIT upload — checksum mismatch expected → must upload
    {
        DriveUploadSession editJob(_driveDbId, nullptr, localTmpDir.path(), localFilePath.filename(), nodeId, modificationTime, 2,
                                   uploadedSize);
        const ExitInfo exitInfo = editJob.runSynchronously();
        CPPUNIT_ASSERT_MESSAGE(toString(exitInfo), exitInfo);
        // A real upload must have occurred: progress should be greater than 0 and the returned node ID must be non-empty
        CPPUNIT_ASSERT(editJob.getProgress() > 0);
        CPPUNIT_ASSERT(!editJob.nodeId().empty());
        CPPUNIT_ASSERT_EQUAL(modificationTime, editJob.modificationTime());
        uploadedSize = editJob.size();
    }

    // EDIT upload — same file content, only the modification time differs → must skip upload
    modificationTime += 10;
    {
        DriveUploadSession editJob(_driveDbId, nullptr, localTmpDir.path(), localFilePath.filename(), nodeId, modificationTime, 2,
                                   uploadedSize);
        const ExitInfo exitInfo = editJob.runSynchronously();
        CPPUNIT_ASSERT_MESSAGE(toString(exitInfo), exitInfo);
        // No real upload: progress should be 0 and the returned node ID must be non-empty
        CPPUNIT_ASSERT(editJob.getProgress() == 0);
        CPPUNIT_ASSERT(!editJob.nodeId().empty());

        // The modification time must reflect the server-confirmed value via PostFileModificationDateJob
        CPPUNIT_ASSERT_EQUAL(modificationTime, editJob.modificationTime());
    }

    // Verify server-side modification time
    {
        GetFileInfoJob verifyJob(_driveDbId, nodeId);
        CPPUNIT_ASSERT(verifyJob.runSynchronously());
        CPPUNIT_ASSERT_EQUAL(modificationTime, verifyJob.modificationTime());
    }
}

void TestNetworkJobs::testDriveUploadSessionWithSizeMismatchError() {
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDriveUploadSessionWithSizeMismatchError");

    const std::string context = "testDriveUploadSessionWithSizeMismatchError";
    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, context);
    const LocalTemporaryDirectory localTmpDir(context);
    const SyncPath localFilePath = testhelpers::generateBigFile(localTmpDir.path(), 20);

    DriveUploadSession job(_driveDbId, nullptr, localTmpDir.path(), localFilePath.filename(), localFilePath.filename().native(),
                           remoteTmpDir.id(), testhelpers::defaultTime, testhelpers::defaultTime, 2);

    {
        std::ofstream os(localFilePath, std::ios_base::app);
        os << "Increase the size of the file to be uploaded.";
    }

    const auto exitInfo = job.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::SystemError, exitInfo.code());
    CPPUNIT_ASSERT_EQUAL(ExitCause::FileAccessError, exitInfo.cause());
    CPPUNIT_ASSERT(job.isCancelled());
    CPPUNIT_ASSERT(job.isAborted());
}

void TestNetworkJobs::testDriveUploadSessionWithNullChunkSizeError() {
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDriveUploadSessionWithNullChunkSizeError");

    const std::string context = "testDriveUploadSessionWithNullChunkSizeError";
    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, context);
    const LocalTemporaryDirectory localTmpDir(context);
    const SyncPath localFilePath = testhelpers::generateBigFile(localTmpDir.path(), 20);

    DriveUploadSession job(_driveDbId, nullptr, localTmpDir.path(), localFilePath.filename(), localFilePath.filename().native(),
                           remoteTmpDir.id(), testhelpers::defaultTime, testhelpers::defaultTime, 2);

    {
        std::ofstream os(localFilePath);
        os << "Overwrite the file content.";
    }

    const auto exitInfo = job.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::SystemError, exitInfo.code());
    CPPUNIT_ASSERT_EQUAL(ExitCause::FileAccessError, exitInfo.cause());
    CPPUNIT_ASSERT(job.isCancelled());
    CPPUNIT_ASSERT(job.isAborted());
}


void TestNetworkJobs::testUploadAborted() {
    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testUploadAborted");
    const LocalTemporaryDirectory temporaryDirectory("testUploadAborted");
    const SyncPath localFilePath = testhelpers::generateBigFile(temporaryDirectory.path(), 97);

    auto job = std::make_shared<UploadJobCreate>(_driveDbId, temporaryDirectory.path(), localFilePath.filename(),
                                                 localFilePath.filename().native(), remoteTmpDir.id(), 0, 0);
    SyncJobManagerSingleton::instance()->queueAsyncJob(job);

    int counter = 0;
    while (!job->isRunning()) {
        Utility::msleep(10);
        CPPUNIT_ASSERT_LESS(500, ++counter); // Wait at most 5sec
    }
    job->abort();

    // Wait for job to finish
    while (!SyncJobManagerSingleton::instance()->isJobFinished(job->jobId())) {
        Utility::msleep(100);
    }

    const auto newNodeId = job->nodeId();
    CPPUNIT_ASSERT(newNodeId.empty());

    job.reset();
}

void TestNetworkJobs::testDriveUploadSessionConstructorException() {
    if (!testhelpers::isExtendedTest()) return;

    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testDriveUploadSessionConstructorException");
    const SyncPath localFilePath = testhelpers::localTestDirPath();
    // The constructor of DriveUploadSession will attempt to retrieve the file size of directory.

    CPPUNIT_ASSERT_THROW_MESSAGE("DriveUploadSession() didn't throw as expected",
                                 DriveUploadSession(_driveDbId, nullptr, localFilePath.parent_path(), localFilePath.filename(),
                                                    localFilePath.filename().native(), remoteTmpDir.id(),
                                                    testhelpers::defaultTime, testhelpers::defaultTime, 1),
                                 std::runtime_error);
}

void TestNetworkJobs::testDriveUploadSessionSynchronous() {
    if (!testhelpers::isExtendedTest()) return;

    // Create a file
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDriveUploadSessionSynchronous Create");

    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testDriveUploadSessionSynchronous");
    const LocalTemporaryDirectory localTmpDir("testDriveUploadSessionSynchronous");
    const SyncPath localFilePath = testhelpers::generateBigFile(localTmpDir.path(), 97);
    bool exist = false;
    FileStat fileStat;
    IoHelper::getFileStat(localFilePath, &fileStat, exist, IoHelper::PathCheckOption::Insensitive);

    DriveUploadSession driveUploadSessionJobCreate(_driveDbId, nullptr, localTmpDir.path(), localFilePath.filename(),
                                                   localFilePath.filename().native(), remoteTmpDir.id(), fileStat.creationTime,
                                                   fileStat.modificationTime, 1);
    ExitCode exitCode = driveUploadSessionJobCreate.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitCode);
    CPPUNIT_ASSERT_EQUAL(fileStat.creationTime, driveUploadSessionJobCreate.creationTime());
    CPPUNIT_ASSERT_EQUAL(fileStat.modificationTime, driveUploadSessionJobCreate.modificationTime());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(97 * 1000000), driveUploadSessionJobCreate.size());
    CPPUNIT_ASSERT(!driveUploadSessionJobCreate.nodeId().empty());

    // Update a file
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDriveUploadSessionSynchronous Edit");

    testhelpers::generateOrEditTestFile(localFilePath);
    IoHelper::getFileStat(localFilePath, &fileStat, exist, IoHelper::PathCheckOption::Insensitive);

    DriveUploadSession driveUploadSessionJobEdit(_driveDbId, nullptr, localTmpDir.path(), localFilePath.filename(),
                                                 driveUploadSessionJobCreate.nodeId(), fileStat.modificationTime, 1);
    exitCode = driveUploadSessionJobEdit.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitCode);
    CPPUNIT_ASSERT_EQUAL(fileStat.creationTime, driveUploadSessionJobEdit.creationTime());
    CPPUNIT_ASSERT_EQUAL(fileStat.modificationTime, driveUploadSessionJobEdit.modificationTime());
    CPPUNIT_ASSERT_EQUAL(fileStat.size, driveUploadSessionJobEdit.size());
    CPPUNIT_ASSERT(!driveUploadSessionJobEdit.nodeId().empty());
}

void TestNetworkJobs::testDriveUploadSessionAsynchronous() {
    // Create a file
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDriveUploadSessionAsynchronousCreate");

    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testDriveUploadSessionAsynchronous");
    const LocalTemporaryDirectory localTmpDir("testDriveUploadSessionASynchronous");
    const SyncPath localFilePath = testhelpers::generateBigFile(localTmpDir.path(), 97);

    DriveUploadSession driveUploadSessionJobCreate(_driveDbId, nullptr, localTmpDir.path(), localFilePath.filename(),
                                                   localFilePath.filename().native(), remoteTmpDir.id(), testhelpers::defaultTime,
                                                   testhelpers::defaultTime, 3);
    auto exitInfo = driveUploadSessionJobCreate.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitInfo.code());
    CPPUNIT_ASSERT_EQUAL(testhelpers::defaultTime, driveUploadSessionJobCreate.modificationTime());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(97 * 1000000), driveUploadSessionJobCreate.size());
    CPPUNIT_ASSERT(!driveUploadSessionJobCreate.nodeId().empty());

    // Edit a file
    testhelpers::generateOrEditTestFile(localFilePath);

    bool exist = false;
    FileStat fileStat;
    IoHelper::getFileStat(localFilePath, &fileStat, exist, IoHelper::PathCheckOption::Insensitive);

    DriveUploadSession driveUploadSessionJobEdit(_driveDbId, nullptr, localTmpDir.path(), localFilePath.filename(),
                                                 driveUploadSessionJobCreate.nodeId(), testhelpers::defaultTime + 1, 3);
    exitInfo = driveUploadSessionJobEdit.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitInfo.code());
    CPPUNIT_ASSERT_EQUAL(testhelpers::defaultTime + 1, driveUploadSessionJobEdit.modificationTime());
    CPPUNIT_ASSERT_EQUAL(fileStat.size, driveUploadSessionJobEdit.size());
    CPPUNIT_ASSERT(!driveUploadSessionJobEdit.nodeId().empty());
}

void TestNetworkJobs::testDefuncted() { // Create a file
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDefuncted");

    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testDefuncted");
    const LocalTemporaryDirectory localTmpDir("testDefuncted");
    const SyncPath localFilePath = testhelpers::generateBigFile(localTmpDir.path(), 97);

    ExitCode exitCode = ExitCode::Unknown;
    NodeId newNodeId;
    const SyncName remoteFileName = Str("remote_file.txt");
    const uint64_t initialNbParallelThreads = _nbParallelThreads;
    while (_nbParallelThreads > 0) {
        LOG_DEBUG(Log::instance()->getLogger(), "$$$$$ testDefuncted - " << _nbParallelThreads << " threads");
        DriveUploadSession driveUploadSessionJob(_driveDbId, nullptr, localTmpDir.path(), localFilePath.filename(),
                                                 remoteFileName, remoteTmpDir.id(), testhelpers::defaultTime,
                                                 testhelpers::defaultTime, _nbParallelThreads);
        exitCode = driveUploadSessionJob.runSynchronously();
        if (exitCode == ExitCode::Ok) {
            newNodeId = driveUploadSessionJob.nodeId();
            break;
        } else if (exitCode == ExitCode::NetworkError &&
                   driveUploadSessionJob.exitInfo().cause() == ExitCause::SocketsDefuncted) {
            LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDefuncted - Sockets defuncted by kernel");
            // Decrease upload session max parallel jobs
            if (_nbParallelThreads > 1) {
                _nbParallelThreads = static_cast<uint64_t>(std::floor(static_cast<double>(_nbParallelThreads) / 2.0));
            } else {
                break;
            }
        } else {
            break;
        }
    }
    _nbParallelThreads = initialNbParallelThreads;
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitCode);

    GetFilesInDirectoryJob fileListJob(_driveDbId, remoteTmpDir.id(), {}, TranslationMode::V2ToV3);
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), fileListJob.runSynchronously());

    Poco::JSON::Object::Ptr resObj = fileListJob.jsonRes();
    CPPUNIT_ASSERT(resObj);
    Poco::JSON::Array::Ptr dataArray = resObj->getArray(dataKey);
    CPPUNIT_ASSERT(dataArray->getObject(0)->get(idKey) == newNodeId);
    CPPUNIT_ASSERT(dataArray->getObject(0)->get(nameKey) == SyncName2Str(remoteFileName));
}

void TestNetworkJobs::testDriveUploadSessionSynchronousAborted() {
    if (!testhelpers::isExtendedTest()) return;

    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDriveUploadSessionSynchronousAborted");

    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testDriveUploadSessionSynchronousAborted");
    const LocalTemporaryDirectory temporaryDirectory("testDriveUploadSessionSynchronousAborted");
    const SyncPath localFilePath = testhelpers::generateBigFile(temporaryDirectory.path(), 97);

    LOG_DEBUG(Log::instance()->getLogger(),
              "$$$$$ testDriveUploadSessionSynchronousAborted - " << _nbParallelThreads << " threads");

    auto DriveUploadSessionJob = std::make_shared<DriveUploadSession>(
            _driveDbId, nullptr, temporaryDirectory.path(), localFilePath.filename(), localFilePath.filename().native(),
            remoteTmpDir.id(), testhelpers::defaultTime, testhelpers::defaultTime, 1);
    SyncJobManagerSingleton::instance()->queueAsyncJob(DriveUploadSessionJob);

    Count counter = 0;
    while (!DriveUploadSessionJob->isRunning()) {
        Utility::msleep(10);
        CPPUNIT_ASSERT_LESS(Count{500}, ++counter); // Wait at most 5sec
    }
    DriveUploadSessionJob->abort();

    Utility::msleep(1000); // Wait 1sec

    NodeId newNodeId = DriveUploadSessionJob->nodeId();
    CPPUNIT_ASSERT(newNodeId.empty());
}

void TestNetworkJobs::testDriveUploadSessionAsynchronousAborted() {
    if (!testhelpers::isExtendedTest()) return;

    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDriveUploadSessionAsynchronousAborted");

    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testDriveUploadSessionAsynchronousAborted");
    const LocalTemporaryDirectory temporaryDirectory("testDriveUploadSessionAsynchronousAborted");
    const SyncPath localFilePath = testhelpers::generateBigFile(temporaryDirectory.path(), 97);

    auto driveUploadSessionJob = std::make_shared<DriveUploadSession>(
            _driveDbId, nullptr, temporaryDirectory.path(), localFilePath.filename(), localFilePath.filename().native(),
            remoteTmpDir.id(), testhelpers::defaultTime, testhelpers::defaultTime, _nbParallelThreads);
    SyncJobManagerSingleton::instance()->queueAsyncJob(driveUploadSessionJob);

    int counter = 0;
    while (static_cast<int>(driveUploadSessionJob->state()) <= static_cast<int>(DriveUploadSession::StateStartUploadSession)) {
        Utility::msleep(10);
        CPPUNIT_ASSERT_LESS(500, ++counter); // Wait at most 5sec
    }

    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDriveUploadSessionAsynchronousAborted - Abort");
    driveUploadSessionJob->abort();

    Utility::msleep(1000); // Wait 1sec

    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDriveUploadSessionAsynchronousAborted - Check jobs");
    GetFilesInDirectoryJob fileListJob(_driveDbId, remoteTmpDir.id(), {}, TranslationMode::V2ToV3);
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), fileListJob.runSynchronously());

    const Poco::JSON::Object::Ptr resObj = fileListJob.jsonRes();
    CPPUNIT_ASSERT(resObj);
    const Poco::JSON::Array::Ptr dataArray = resObj->getArray(dataKey);
    CPPUNIT_ASSERT(dataArray);
    CPPUNIT_ASSERT(dataArray->empty());
}

void TestNetworkJobs::testUploadSessionCancelDetachesQueuedChunks() {
    const LocalTemporaryDirectory directory;
    const auto path = createUploadFile(directory);
    DriveUploadSession session(_driveDbId, nullptr, path.parent_path(), path.filename(), path.filename().native(), "", 0, 0, 2);
    uint32_t mainCallbackCount = 0;
    const auto chunk = createUploadChunk(_driveDbId, path, mainCallbackCount);
    uint32_t additionalCallbackCount = 0;
    chunk->setAdditionalCallback([&additionalCallbackCount](UniqueId) { ++additionalCallbackCount; });
    session._ongoingChunkJobs.emplace(chunk->jobId(), chunk);
    session._threadCounter = 1;

    // No remote session has started. Local callbacks must still be detached on this early-return path.
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), session.cancelSession());
    CPPUNIT_ASSERT(chunk->isAborted());
    CPPUNIT_ASSERT(session._ongoingChunkJobs.empty());
    CPPUNIT_ASSERT_EQUAL(uint64_t{0}, session._threadCounter);
    CPPUNIT_ASSERT(!chunk->isRunning());

    // Dispatch completion directly without starting a network request.
    chunk->callback(chunk->jobId());
    CPPUNIT_ASSERT_EQUAL(uint32_t{1}, mainCallbackCount);
    CPPUNIT_ASSERT_EQUAL(uint32_t{0}, additionalCallbackCount);
}

void TestNetworkJobs::testUploadSessionDestructionDetachesLateCallback() {
    const LocalTemporaryDirectory directory;
    const auto path = createUploadFile(directory);
    uint32_t mainCallbackCount = 0;
    const auto chunk = createUploadChunk(_driveDbId, path, mainCallbackCount);
    uint32_t additionalCallbackCount = 0;
    chunk->setAdditionalCallback([&additionalCallbackCount](UniqueId) { ++additionalCallbackCount; });
    {
        DriveUploadSession session(_driveDbId, nullptr, path.parent_path(), path.filename(), path.filename().native(), "", 0, 0,
                                   2);
        session._ongoingChunkJobs.emplace(chunk->jobId(), chunk);
        session._threadCounter = 1;
    }

    // The job manager can retain a chunk after its parent session has been destroyed.
    CPPUNIT_ASSERT(chunk->isAborted());
    chunk->callback(chunk->jobId());
    CPPUNIT_ASSERT_EQUAL(uint32_t{1}, mainCallbackCount);
    CPPUNIT_ASSERT_EQUAL(uint32_t{0}, additionalCallbackCount);
}

void TestNetworkJobs::testUploadSessionCancelWaitsForCallback() {
    const LocalTemporaryDirectory directory;
    const auto path = createUploadFile(directory);
    DriveUploadSession session(_driveDbId, nullptr, path.parent_path(), path.filename(), path.filename().native(), "", 0, 0, 2);
    uint32_t mainCallbackCount = 0;
    const auto chunk = createUploadChunk(_driveDbId, path, mainCallbackCount);
    std::promise<void> entered;
    std::promise<bool> release;
    auto released = release.get_future();
    chunk->setAdditionalCallback([&entered, &released, &session](const UniqueId id) {
        entered.set_value();
        if (released.get()) session.uploadChunkCallback(id);
    });
    session._ongoingChunkJobs.emplace(chunk->jobId(), chunk);
    session._threadCounter = 1;

    auto completing = std::async(std::launch::async, [chunk] { chunk->callback(chunk->jobId()); });
    auto releaseOnFailure = qScopeGuard([&release] { release.set_value(false); });
    CPPUNIT_ASSERT(entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    auto canceling = std::async(std::launch::async, [&session] { return session.cancelSession(); });

    // Wait until cancellation has removed the chunk and released the session lock.
    // If it holds the lock while detaching, let the callback exit without trying to acquire it.
    const bool removed = TimeoutHelper::waitFor(
            [&session] {
                const std::unique_lock lock(session._mutex, std::try_to_lock);
                return lock.owns_lock() && session._ongoingChunkJobs.empty();
            },
            std::chrono::seconds(5), std::chrono::milliseconds(1));
    const auto status = canceling.wait_for(std::chrono::milliseconds(50));
    release.set_value(removed);
    releaseOnFailure.dismiss();

    completing.get();
    CPPUNIT_ASSERT_EQUAL(uint32_t{1}, mainCallbackCount);
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), canceling.get());
    CPPUNIT_ASSERT(removed);
    CPPUNIT_ASSERT(status == std::future_status::timeout);
    CPPUNIT_ASSERT(session._ongoingChunkJobs.empty());
}

void TestNetworkJobs::testGetAppVersionInfo() {
    const auto appUid = "1234567890";
    // Without user IDs
    {
        GetAppVersionJob job(DistributionChannel::Internal, appUid);
        job.runSynchronously();
        CPPUNIT_ASSERT(!job.hasHttpError());
        CPPUNIT_ASSERT_EQUAL(AbstractTokenNetworkJob::ApiType::InternalUnauthenticated, job._apiType);
        CPPUNIT_ASSERT(job.versionInfo().isValid());
    }
    // With 1 user ID
    {
        User user;
        bool found = false;
        ParmsDb::instance()->selectUser(_userDbId, user, found);

        GetAppVersionJob job(DistributionChannel::Internal, appUid, {user.userId()});
        job.runSynchronously();
        CPPUNIT_ASSERT(!job.hasHttpError());
        CPPUNIT_ASSERT_EQUAL(AbstractTokenNetworkJob::ApiType::Internal, job._apiType);
        CPPUNIT_ASSERT(job.versionInfo().isValid());
    }
    // Invalid distribution channel
    {
        GetAppVersionJob job(DistributionChannel::Unknown, appUid);
        job.runSynchronously();
        CPPUNIT_ASSERT(job.hasHttpError());
        CPPUNIT_ASSERT(!job.versionInfo().isValid());
    }
}

void TestNetworkJobs::testGetAppVersionInfoParsingEdgeCases() {
    const auto appUid = "1234567890";

    // Valid "production" channel response: parsing succeeds and version info is valid.
    {
        GetAppVersionJobForTests job(appUid);
        Poco::JSON::Object versionInfoObj = buildVersionInfo(toString(DistributionChannel::Prod));

        const ExitInfo exitInfo = job.parseResponse(buildAppVersionReply(versionInfoObj));
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitInfo.code());
        CPPUNIT_ASSERT(job.versionInfo().isValid());
    }

    // Missing required fields in the reply: parsing fails with MissingReplyData and version info is invalid.
    {
        GetAppVersionJobForTests job(appUid);
        Poco::JSON::Object versionInfoObj = buildVersionInfo(toString(DistributionChannel::Prod), false);

        const ExitInfo exitInfo = job.parseResponse(buildAppVersionReply(versionInfoObj));
        CPPUNIT_ASSERT_EQUAL(ExitCode::BackError, exitInfo.code());
        CPPUNIT_ASSERT_EQUAL(ExitCause::MissingReplyData, exitInfo.cause());
        CPPUNIT_ASSERT(!job.versionInfo().isValid());
    }

    // Unknown distribution channel: parsing succeeds but version info is invalid due to unrecognised channel.
    {
        GetAppVersionJobForTests job(appUid);
        Poco::JSON::Object versionInfoObj = buildVersionInfo("unknown-channel");

        const ExitInfo exitInfo = job.parseResponse(buildAppVersionReply(versionInfoObj));
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitInfo.code());
        CPPUNIT_ASSERT_EQUAL(DistributionChannel::Unknown, job.versionInfo().channel);
        CPPUNIT_ASSERT(!job.versionInfo().isValid());
    }
}

void TestNetworkJobs::testDirectDownload() {
    const LocalTemporaryDirectory temporaryDirectory("testDirectDownload");
    SyncPath localDestFilePath = temporaryDirectory.path() / "testInstaller.exe";

    DirectDownloadJob job(localDestFilePath,
                          "https://download.storage.infomaniak.com/drive/desktopclient/kDrive-3.6.1.20240604.exe");
    job.runSynchronously();
    CPPUNIT_ASSERT(std::filesystem::exists(localDestFilePath));
    CPPUNIT_ASSERT_EQUAL(119771744, static_cast<int>(std::filesystem::file_size(localDestFilePath)));
}

bool TestNetworkJobs::createTestFiles() {
    _dummyFileName = Str("test_file_") + Str2SyncName(CommonUtility::generateRandomStringAlphaNum(10));

    // Create local test file
    SyncPath dummyLocalFilePath = testhelpers::localTestDirPath() / dummyDirName / dummyFileName;
    _dummyLocalFilePath = testhelpers::localTestDirPath() / dummyDirName / _dummyFileName;

    CPPUNIT_ASSERT(std::filesystem::copy_file(dummyLocalFilePath, _dummyLocalFilePath));

    // Extract local file ID
    FileStat fileStat;
    IoError ioError = IoError::Success;
    IoHelper::getFileStat(_dummyLocalFilePath, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive);
    CPPUNIT_ASSERT_EQUAL_MESSAGE(toString(ioError) + "!=" + toString(IoError::Success), IoError::Success, ioError);
    _dummyLocalFileId = std::to_string(fileStat.inode);

    // Create remote test file
    CopyToDirectoryJob job(_driveDbId, testDummyFileRemoteId, testDummyDirRemoteId, _dummyFileName);
    const ExitCode exitCode = job.runSynchronously();
    CPPUNIT_ASSERT(exitCode == ExitCode::Ok);

    // Extract remote file ID
    if (job.jsonRes()) {
        Poco::JSON::Object::Ptr dataObj = job.jsonRes()->getObject(dataKey);
        if (dataObj) {
            _dummyRemoteFileId = dataObj->get(idKey).toString();
        }
    }

    if (_dummyRemoteFileId.empty()) {
        return false;
    }

    return true;
}

void TestNetworkJobs::testGetInfoUserTrialsOn401Error() {
    class GetInfoUserJobMock final : public GetInfoUserJob {
        public:
            explicit GetInfoUserJobMock(const UserDbId userDbId, const ApiToken &apiToken) :
                GetInfoUserJob(userDbId),
                _apiToken(apiToken) {}
            [[nodiscard]] Poco::Net::HTTPResponse httpResponse() const override {
                return Poco::Net::HTTPResponse(Poco::Net::HTTPResponse::HTTP_UNAUTHORIZED);
            }

            // /!\ The base class constructor will not call this override.
            // This method can only be called after the derived class constructor has completed.
            ApiToken loadApiToken() override { return _apiToken; }

        private:
            ApiToken _apiToken;
    };

    // Without refresh token.
    {
        GetInfoUserJobMock job(_userDbId, _apiToken);
        const auto exitInfo = job.runSynchronously();
        CPPUNIT_ASSERT_EQUAL(ExitCode::InvalidToken, exitInfo.code());
    }
    // With refresh token
    {
        _apiToken.setRefreshToken("123");
        GetInfoUserJobMock jobUpdateCache(_userDbId, _apiToken);
        (void) jobUpdateCache.runSynchronously(); // Run once just to update the refresh token in cache.
        CPPUNIT_ASSERT_EQUAL(0, jobUpdateCache.trials());

        GetInfoUserJobMock job(_userDbId, _apiToken);
        const auto exitInfo = job.runSynchronously();
        CPPUNIT_ASSERT_EQUAL(ExitCode::InvalidToken, exitInfo.code());
        CPPUNIT_ASSERT_EQUAL(0, job.trials());
    }
}

void TestNetworkJobs::clearAccessTokenCache() {
    // Clear the keychain key to test when there is no token in db/cache.
    AbstractTokenNetworkJob::clearCache();

    User user;
    bool found = false;
    CPPUNIT_ASSERT(ParmsDb::instance()->selectUser(_userDbId, user, found));
    CPPUNIT_ASSERT(found);
    user.setKeychainKey({});
    CPPUNIT_ASSERT(ParmsDb::instance()->updateUser(user, found));
    CPPUNIT_ASSERT(found);
}

void TestNetworkJobs::testGetInfoDriveOn401Error() {
    class GetInfoDriveJobMock final : public GetInfoDriveJob {
        public:
            explicit GetInfoDriveJobMock(const DriveDbId driveDbId) :
                GetInfoDriveJob(driveDbId) {}

            [[nodiscard]] Poco::Net::HTTPResponse httpResponse() const override {
                return Poco::Net::HTTPResponse(Poco::Net::HTTPResponse::HTTP_UNAUTHORIZED);
            }
    };

    GetInfoDriveJobMock jobWithToken(_driveDbId);
    const auto exitInfo = jobWithToken.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::BackError, exitInfo.code());
    CPPUNIT_ASSERT_EQUAL_MESSAGE(toString(exitInfo), ExitInfo(ExitCode::BackError, ExitCause::DriveAccessError), exitInfo);

    clearAccessTokenCache();

    CPPUNIT_ASSERT_EQUAL(0, jobWithToken.trials());

    GetInfoDriveJobMock jobWithoutToken(_driveDbId);
    const auto exitInfoWithoutToken = jobWithoutToken.runSynchronously();
    CPPUNIT_ASSERT_EQUAL_MESSAGE(toString(exitInfoWithoutToken), ExitCode::InvalidToken, exitInfoWithoutToken.code());
    CPPUNIT_ASSERT_EQUAL(0, jobWithoutToken.trials());
}

void TestNetworkJobs::testExists() {
    const NodeId dummyId("1234567890");
    const auto ids = {pictureDirRemoteId, picture1RemoteId, dummyId};
    ItemsExistJob job(_driveDbId, ids);
    job.runSynchronously();
    IoError ioError = IoError::Unknown;
    CPPUNIT_ASSERT(job.exists(pictureDirRemoteId, ioError));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT(job.exists(picture1RemoteId, ioError));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT(!job.exists(dummyId, ioError));
    CPPUNIT_ASSERT_EQUAL(IoError::NoSuchFileOrDirectory, ioError);
    CPPUNIT_ASSERT(!job.exists("0987654321", ioError));
    CPPUNIT_ASSERT_EQUAL(IoError::InvalidArgument, ioError);
}

void TestNetworkJobs::testGetAllFilesInDirectory() {
    const LocalTemporaryDirectory temporaryDirectory("testGetAllFilesInDirectory");
    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testGetAllFilesInDirectory");

    std::vector<int64_t> testFileSizes;

    for (const auto &fileName: {Str("test_file_A.txt"), Str("test_file_B.txt")}) {
        const SyncPath localFilePath = temporaryDirectory.path() / fileName;
        testhelpers::generateOrEditTestFile(localFilePath);

        const auto epochNow = std::chrono::system_clock::now().time_since_epoch();
        const auto creationTimeIn = std::chrono::duration_cast<std::chrono::seconds>(epochNow);
        auto modificationTimeIn = creationTimeIn;
        (void) IoHelper::setFileDates(localFilePath, creationTimeIn.count(), modificationTimeIn.count(), false);

        bool exists = false;
        FileStat fileStat;
        IoHelper::getFileStat(localFilePath, &fileStat, exists, IoHelper::PathCheckOption::Insensitive);

        testFileSizes.push_back(fileStat.size);
        UploadJobCreate job(_driveDbId, localFilePath.parent_path(), localFilePath.filename(), localFilePath.filename().native(),
                            remoteTmpDir.id(), creationTimeIn.count(), modificationTimeIn.count());
        const ExitInfo exitInfo = job.runSynchronously();
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);
    }

    const RemoteTemporaryDirectory remoteSubDir(_driveDbId, remoteTmpDir.id(), "testGetAllFilesInDirectory");

    GetAllFilesInDirectoryJob listFilesInDirectoryJob(DriveDbId{_driveDbId}, RemoteNodeId{remoteTmpDir.id()});
    listFilesInDirectoryJob.setListingConf({.dirOnly = true});

    auto exitInfo = listFilesInDirectoryJob.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);
    CPPUNIT_ASSERT_EQUAL(size_t{1}, listFilesInDirectoryJob.v3RemoteNodeInfoList().size());
    CPPUNIT_ASSERT(listFilesInDirectoryJob.v3RemoteNodeInfoList().at(0).path().isEmpty());
    const auto subDirName = SyncName2QStr(remoteSubDir.name());
    CPPUNIT_ASSERT(subDirName == listFilesInDirectoryJob.v3RemoteNodeInfoList().at(0).name());

    listFilesInDirectoryJob.setListingConf({.dirOnly = false});
    exitInfo = listFilesInDirectoryJob.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);
    CPPUNIT_ASSERT_EQUAL(size_t{3}, listFilesInDirectoryJob.v3RemoteNodeInfoList().size());
    CPPUNIT_ASSERT(listFilesInDirectoryJob.v3RemoteNodeInfoList().at(0).path().isEmpty());
    CPPUNIT_ASSERT(listFilesInDirectoryJob.v3RemoteNodeInfoList().at(1).path().isEmpty());
    CPPUNIT_ASSERT(listFilesInDirectoryJob.v3RemoteNodeInfoList().at(2).path().isEmpty());

    std::set<QString> expectedNames{"test_file_A.txt", "test_file_B.txt", subDirName};
    std::set<QString> names;
    for (const auto &nodeInfo: listFilesInDirectoryJob.v3RemoteNodeInfoList()) names.emplace(nodeInfo.name());

    CPPUNIT_ASSERT(expectedNames == names);

    listFilesInDirectoryJob.setListingConf({.withPath = true, .dirOnly = false});
    exitInfo = listFilesInDirectoryJob.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);
    CPPUNIT_ASSERT_EQUAL(size_t{3}, listFilesInDirectoryJob.v3RemoteNodeInfoList().size());

    const NodeInfo &nodeInfo1 = listFilesInDirectoryJob.v3RemoteNodeInfoList().at(0);
    CPPUNIT_ASSERT(nodeInfo1.path().endsWith(nodeInfo1.name()));
    CPPUNIT_ASSERT(!nodeInfo1.nodeId().isEmpty());
    const auto parentNodeId = QString::fromStdString(remoteTmpDir.id());
    CPPUNIT_ASSERT(nodeInfo1.parentNodeId() == parentNodeId);
    CPPUNIT_ASSERT_EQUAL(qint64{-1}, nodeInfo1.size()); // Not computed because it is expensive.

    const NodeInfo &nodeInfo2 = listFilesInDirectoryJob.v3RemoteNodeInfoList().at(1);
    CPPUNIT_ASSERT(nodeInfo2.path().endsWith(nodeInfo2.name()));
    CPPUNIT_ASSERT(!nodeInfo2.nodeId().isEmpty());
    CPPUNIT_ASSERT(nodeInfo2.parentNodeId() == parentNodeId);
    CPPUNIT_ASSERT_EQUAL(qint64{testFileSizes.at(0)}, nodeInfo2.size());

    const NodeInfo &nodeInfo3 = listFilesInDirectoryJob.v3RemoteNodeInfoList().at(2);
    CPPUNIT_ASSERT(nodeInfo3.path().endsWith(nodeInfo3.name()));
    CPPUNIT_ASSERT(!nodeInfo3.nodeId().isEmpty());
    CPPUNIT_ASSERT(nodeInfo3.parentNodeId() == parentNodeId);
    CPPUNIT_ASSERT_EQUAL(qint64{testFileSizes.at(1)}, nodeInfo3.size());

    // The backend issues an HTTP error 422 if `limit` is less than 5.
    listFilesInDirectoryJob.setListingConf({.withPath = true, .dirOnly = false, .limit = 1});
    exitInfo = listFilesInDirectoryJob.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::BackError, ExitCause::HttpErr), exitInfo);
    CPPUNIT_ASSERT_EQUAL(size_t{0}, listFilesInDirectoryJob.v3RemoteNodeInfoList().size());

    listFilesInDirectoryJob.setListingConf({.withPath = true, .dirOnly = false, .limit = 5});
    exitInfo = listFilesInDirectoryJob.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);
    CPPUNIT_ASSERT_EQUAL(size_t{3}, listFilesInDirectoryJob.v3RemoteNodeInfoList().size());
}

void TestNetworkJobs::testPostFileModificationDate() {
    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testPostFileModificationDate");
    const LocalTemporaryDirectory localTmpDir("testPostFileModificationDate");
    using namespace std::chrono;
    const auto nowTimeStamp = system_clock::now().time_since_epoch();
    const SyncTime pastModificationDateSec = duration_cast<seconds>(nowTimeStamp - hours(1)).count();
    const SyncTime valideFutureModificationDate = duration_cast<seconds>(nowTimeStamp + hours(1)).count();
    const SyncTime invalidFutureModificationDate = duration_cast<seconds>(nowTimeStamp + hours(25)).count();
    const SyncTime nowTimeStampSec = duration_cast<seconds>(nowTimeStamp).count();

    struct TestCase {
            std::string fileName;
            SyncTime timestampToPost;
            std::string targetNodeIdOverride; // non-empty overrides the uploaded node's ID
            bool expectSuccess;
            SyncTime expectedServerValue;
    };

    const std::vector<TestCase> testCases = {
            // clang-format off
            // fileName                   timestampToPost         targetOverride    expectSuccess  expectedServerValue
            {"test_valid.txt",            pastModificationDateSec,           "",     true,        pastModificationDateSec},
            {"test_valid_future.txt",     valideFutureModificationDate,      "",     true,        valideFutureModificationDate},
            {"test_nonExistent.txt",      pastModificationDateSec,           "0",    false,       nowTimeStampSec},
            {"test_zero.txt",             0,                                 "",     true,        static_cast<SyncTime>(0)},
            // clang-format on
    };

    for (const auto &testCase: testCases) {
        const SyncPath localFilePath = localTmpDir.path() / testCase.fileName;
        testhelpers::generateOrEditTestFile(localFilePath);
        UploadJobCreate uploadJob(_driveDbId, localFilePath.parent_path(), localFilePath.filename(),
                                  localFilePath.filename().native(), remoteTmpDir.id(), nowTimeStampSec, nowTimeStampSec);
        ExitInfo exitInfo = uploadJob.runSynchronously();
        CPPUNIT_ASSERT_MESSAGE(toString(exitInfo), exitInfo);
        const NodeId nodeId = uploadJob.nodeId();
        CPPUNIT_ASSERT(!nodeId.empty());
        const std::string targetId = testCase.targetNodeIdOverride.empty() ? nodeId : testCase.targetNodeIdOverride;
        PostFileModificationDateJob testJob(_driveDbId, targetId, testCase.timestampToPost);
        exitInfo = testJob.runSynchronously();
        CPPUNIT_ASSERT_MESSAGE(toString(exitInfo), exitInfo.operator bool() == testCase.expectSuccess);

        // Verify the modification date on the server.
        GetFileInfoJob verifyJob(_driveDbId, nodeId);
        CPPUNIT_ASSERT(verifyJob.runSynchronously());
        if (testCase.expectSuccess) {
            CPPUNIT_ASSERT_EQUAL_MESSAGE(testCase.fileName + ": lastModifiedAt() should match server value",
                                         verifyJob.modificationTime(), testJob.lastModifiedAt());
        }
    }

    // A timestamp more than 24h in the future is capped by the server to its current time.
    // We only know the capped value is strictly less than what we sent.
    {
        const SyncPath localFilePath = localTmpDir.path() / "test_future.txt";
        testhelpers::generateOrEditTestFile(localFilePath);
        UploadJobCreate uploadJob(_driveDbId, localFilePath.parent_path(), localFilePath.filename(),
                                  localFilePath.filename().native(), remoteTmpDir.id(), nowTimeStampSec, nowTimeStampSec);
        const ExitInfo uploadExitInfo = uploadJob.runSynchronously();
        CPPUNIT_ASSERT_MESSAGE(toString(uploadExitInfo), uploadExitInfo);
        const NodeId nodeId = uploadJob.nodeId();
        CPPUNIT_ASSERT(!nodeId.empty());
        PostFileModificationDateJob testJob(_driveDbId, nodeId, invalidFutureModificationDate);
        CPPUNIT_ASSERT(testJob.runSynchronously());

        GetFileInfoJob verifyJob(_driveDbId, nodeId);
        CPPUNIT_ASSERT(verifyJob.runSynchronously());
        CPPUNIT_ASSERT_LESS(invalidFutureModificationDate, verifyJob.modificationTime());
        CPPUNIT_ASSERT_EQUAL(testJob.lastModifiedAt(), verifyJob.modificationTime());
    }
}

void TestNetworkJobs::testDownloadChecksumHandling() {
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ testDownloadChecksumHandling");

    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _remoteDirId, "testDownloadChecksumHandling");
    const LocalTemporaryDirectory localTmpDir("testDownloadChecksumHandling");
    _cacheDirectory = std::make_shared<CacheDirectory>(localTmpDir.path());

    // Both content versions have the same size so the size check passes and hash comparison is reached.
    constexpr size_t fileSize = 64;
    const std::string contentV1(fileSize, 'A');
    const std::string contentV2(fileSize, 'B');
    const SyncTime initialModTime = testhelpers::defaultTime;
    const SyncTime updatedModTime = initialModTime + 3600; // 1 hour later

    // Upload v1.
    const SyncPath localFileV1 = localTmpDir.path() / "file_v1.txt";
    {
        std::ofstream ofs(localFileV1, std::ios::binary);
        ofs << contentV1;
    }
    UploadJobCreate uploadV1(_driveDbId, localTmpDir.path(), localFileV1.filename(), localFileV1.filename().native(),
                             remoteTmpDir.id(), initialModTime, initialModTime);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, uploadV1.runSynchronously().code());
    const NodeId remoteFileId = uploadV1.nodeId();
    CPPUNIT_ASSERT(!remoteFileId.empty());

    // Download v1 (CREATE) to establish the local copy.
    const SyncPath localDestFile = localTmpDir.path() / "file_local.txt";
    {
        DownloadJob downloadCreate(
                nullptr, _cacheDirectory,
                DownloadJob::FileDownloadInfo{_driveDbId, remoteFileId, localDestFile, static_cast<int64_t>(fileSize),
                                              initialModTime, initialModTime, true},
                DownloadJob::DateTimePolicy::ApplyDateTime);
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, downloadCreate.runSynchronously().code());
    }
    CPPUNIT_ASSERT(std::filesystem::exists(localDestFile));

    // Verify the initial modification time was applied.
    {
        FileStat fileStat;
        IoError ioError = IoError::Success;
        CPPUNIT_ASSERT(IoHelper::getFileStat(localDestFile, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive));
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
        CPPUNIT_ASSERT_EQUAL(initialModTime, fileStat.modificationTime);
    }

    // --- Case 1: same content, date mismatch ---
    // CheckHashMatchJob detects a hash match → no re-download, but the date must be corrected.
    {
        DownloadJob downloadSameContent(
                nullptr, _cacheDirectory,
                DownloadJob::FileDownloadInfo{_driveDbId, remoteFileId, localDestFile, static_cast<int64_t>(fileSize),
                                              initialModTime, updatedModTime, false},
                DownloadJob::DateTimePolicy::ApplyDateTime);
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, downloadSameContent.runSynchronously().code());
        CPPUNIT_ASSERT_MESSAGE("Hash and size match — file should NOT be re-downloaded", !downloadSameContent.shouldDownload());
    }

    // Modification time must have been updated without touching the content.
    {
        FileStat fileStat;
        IoError ioError = IoError::Success;
        CPPUNIT_ASSERT(IoHelper::getFileStat(localDestFile, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive));
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
        CPPUNIT_ASSERT_EQUAL_MESSAGE("Modification time should have been updated without re-downloading", updatedModTime,
                                     fileStat.modificationTime);
    }
    {
        std::ifstream ifs(localDestFile, std::ios::binary);
        const std::string actualContent((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        CPPUNIT_ASSERT_EQUAL_MESSAGE("File content must be unchanged after date-only correction", contentV1, actualContent);
    }

    // --- Case 2: content mismatch (v2 uploaded), same size ---
    // CheckHashMatchJob detects a hash mismatch → file must be re-downloaded.
    const SyncPath localFileV2 = localTmpDir.path() / "file_v2.txt";
    {
        std::ofstream ofs(localFileV2, std::ios::binary);
        ofs << contentV2;
    }
    UploadJobEdit uploadV2(_driveDbId, localTmpDir.path(), localFileV2.filename(), remoteFileId, initialModTime, updatedModTime);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, uploadV2.runSynchronously().code());

    // Local file still holds v1, remote now holds v2: mismatch must trigger a download.
    {
        DownloadJob downloadMismatch(
                nullptr, _cacheDirectory,
                DownloadJob::FileDownloadInfo{_driveDbId, remoteFileId, localDestFile, static_cast<int64_t>(fileSize),
                                              initialModTime, updatedModTime, false},
                DownloadJob::DateTimePolicy::IgnoreDateTime);
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, downloadMismatch.runSynchronously().code());
        CPPUNIT_ASSERT_MESSAGE("Checksum mismatch should trigger a download", downloadMismatch.shouldDownload());
    }

    // File content must have been updated to v2.
    {
        std::ifstream ifs(localDestFile, std::ios::binary);
        const std::string actualContent((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        CPPUNIT_ASSERT_EQUAL_MESSAGE("File content should have been updated to v2", contentV2, actualContent);
    }
}

void TestNetworkJobs::testLongPollJobWithoutToken() {
    LongPollJob jobWithToken(_driveDbId, "dummy_cursor_content");
    const auto exitInfo = jobWithToken.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::BackError, exitInfo.code());
    CPPUNIT_ASSERT_EQUAL_MESSAGE(toString(exitInfo), ExitInfo(ExitCode::BackError, ExitCause::HttpErr), exitInfo);

    clearAccessTokenCache();

    CPPUNIT_ASSERT_THROW_MESSAGE("LongPollJob did not throw as expected", LongPollJob(_driveDbId, "dummy_cursor_content"),
                                 EmptyTokenError);
}

void TestNetworkJobs::testPostFileLinkErrorCauses() {
    using Response = Poco::Net::HTTPResponse;

    class PostFileLinkJobMock final : public PostFileLinkJob {
        public:
            PostFileLinkJobMock(const DriveDbId driveDbId, const Response::HTTPStatus status) :
                PostFileLinkJob(driveDbId, "dummy_node_id"),
                _status(status) {}

            [[nodiscard]] Response httpResponse() const override { return Response(_status); }

            ExitInfo handleErrorCode(const std::string &errorCode) {
                return handleError(R"({"result":"error","error":{"code":")" + errorCode + R"("}})", Poco::URI());
            }

        private:
            Response::HTTPStatus _status;
    };

    const auto checkCause = [this](const Response::HTTPStatus status, const std::string &errorCode,
                                   const ExitCause expectedCause) {
        PostFileLinkJobMock job(_driveDbId, status);
        const auto exitInfo = job.handleErrorCode(errorCode);
        CPPUNIT_ASSERT_EQUAL_MESSAGE(errorCode, ExitInfo(ExitCode::BackError, expectedCause), exitInfo);
    };

    checkCause(Response::HTTP_BAD_REQUEST, "limit_exceeded_error", ExitCause::ShareLinkLimitReached);
    checkCause(Response::HTTP_BAD_REQUEST, "permission_denied", ExitCause::HttpErrForbidden);
    checkCause(Response::HTTP_FORBIDDEN, "forbidden_error", ExitCause::HttpErrForbidden);
    checkCause(Response::HTTP_FORBIDDEN, "access_denied", ExitCause::HttpErrForbidden);
    // Used to fetch the existing link instead of creating a new one.
    checkCause(Response::HTTP_BAD_REQUEST, "file_share_link_already_exists", ExitCause::ShareLinkAlreadyExists);
    checkCause(Response::HTTP_BAD_REQUEST, "unknown_error_code", ExitCause::HttpErr);
    // A 404 keeps the cause given by the base class, whatever the error code.
    checkCause(Response::HTTP_NOT_FOUND, "forbidden_error", ExitCause::NotFound);
}
} // namespace KDC
