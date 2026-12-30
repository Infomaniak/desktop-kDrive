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

#include "initialsituationsetter.h"

#include "syncpal/syncpal.h"

#include "test_utility/testhelpers.h"

#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/log/log.h"
#include "jobs/network/kDrive_API/createdirjob.h"
#include "jobs/network/kDrive_API/upload/uploadjob.h"

#include <Poco/JSON/Array.h>
#include <Poco/JSON/Parser.h>
#include <Poco/JSON/Stringifier.h>

#include <chrono>
#include <fstream>
#include <sstream>

namespace KDC {

//
// ─────────────────────────────────────────────────
// Situation
// ─────────────────────────────────────────────────
//

Situation::Situation(const SyncName &jsonDescription) {
    try {
        Poco::JSON::Parser parser;
        _jsonObject = parser.parse(SyncName2Str(jsonDescription)).extract<Poco::JSON::Object::Ptr>();
    } catch (Poco::Exception &) {
        throw SituationGeneratorException("Invalid Situation JSON");
    }
}

Situation::Situation(const SyncPath &filePath) {
    const std::ifstream file(filePath, std::ios::binary);
    if (!file) throw SituationGeneratorException("Situation::Situation: unable to open file: " + filePath.string());

    std::ostringstream buffer;
    buffer << file.rdbuf();
    *this = Situation(Str2SyncName(buffer.str()));
}

const Poco::JSON::Object::Ptr &Situation::jsonObject() const noexcept {
    return _jsonObject;
}

bool Situation::operator==(const Situation &other) const noexcept {
    std::ostringstream oss;
    Poco::JSON::Stringifier::stringify(_jsonObject, oss, /*indent=*/0);
    std::ostringstream otherOss;
    Poco::JSON::Stringifier::stringify(other._jsonObject, otherOss, /*indent=*/0);
    return oss.str() == otherOss.str();
}

void Situation::log() const {
    std::ostringstream oss;
    Poco::JSON::Stringifier::stringify(_jsonObject, oss, 2);
    LOGW_INFO(Log::instance()->getLogger(), CommonUtility::s2ws(oss.str()));
}

//
// ─────────────────────────────────────────────────
// InitialSituationSetter
// ─────────────────────────────────────────────────
//

InitialSituationSetter::InitialSituationSetter(const std::shared_ptr<SyncPal> syncPal) {
    setSyncpal(syncPal);
}

void InitialSituationSetter::setSyncpal(const std::shared_ptr<SyncPal> syncPal) {
    _syncPal = syncPal;

    _remoteNodeIds.clear();
    if (_syncPal) {
        _remoteNodeIds[{}] = *_syncPal->syncDb()->rootNode().nodeIdRemote();
    }
}

bool InitialSituationSetter::run(const SyncName &localJsonDescription, const SyncName &remoteJsonDescription) {
    if (!_syncPal) return false;

    try {
        const Situation localSituation{localJsonDescription};
        const Situation remoteSituation{remoteJsonDescription};
        generateInitialSituation(localSituation, remoteSituation);

        return true;
    } catch (const SituationGeneratorException &e) {
        LOG_WARN(Log::instance()->getLogger(), "InitialSituationSetter::run: " << e.what());
        return false;
    }
}

void InitialSituationSetter::generateInitialSituation(const Situation &localSituation, const Situation &remoteSituation) {
    if (!_syncPal) throw SituationGeneratorException("Invalid parameters!");

    // Captured once and reused for every item on both sides (see _now's declaration for why).
    _now = static_cast<SyncTime>(std::chrono::system_clock::to_time_t(std::chrono::system_clock::now()));

    generateSituation(localSituation, ReplicaSide::Local);
    generateSituation(remoteSituation, ReplicaSide::Remote);
}

void InitialSituationSetter::generateSituation(const Situation &situation, const ReplicaSide side) {
    const auto &obj = situation.jsonObject();
    if (obj->isArray("content")) {
        addItem(side, obj->getArray("content"), {});
    } else {
        // No "content" array: legacy format, where the object's own keys are the items.
        addItem(side, obj);
    }
}

void InitialSituationSetter::addItem(const ReplicaSide side, Poco::JSON::Object::Ptr obj, const SyncName &parentId /*= {}*/) {
    std::vector<std::string> keys;
    obj->getNames(keys);

    for (const auto &key: keys) {
        const NodeType type = obj->isObject(key) ? NodeType::Directory : NodeType::File;
        const auto keyName = Str2SyncName(key);
        ItemDesc desc;
        desc.type = type;
        desc.id = parentId.empty() ? keyName : parentId + Str("/") + keyName;
        desc.name = keyName;
        desc.size = type == NodeType::File ? testhelpers::defaultFileSize : testhelpers::defaultDirSize;
        addItem(side, desc, parentId);

        if (obj->isObject(key)) {
            const auto &childObj = obj->getObject(key);
            addItem(side, childObj, desc.id);
        }
    }
}

void InitialSituationSetter::addItem(const ReplicaSide side, Poco::JSON::Array::Ptr arr, const SyncName &parentId) {
    for (uint32_t i = 0; i < arr->size(); ++i) {
        const auto &itemObj = arr->getObject(i);
        if (!itemObj) throw SituationGeneratorException("Extended format: each 'content' element must be an object");

        const auto typeStr = itemObj->optValue<std::string>("type", "File");
        const NodeType type = (typeStr == "Directory") ? NodeType::Directory : NodeType::File;
        const auto nameStr = itemObj->optValue<std::string>("name", "");
        if (nameStr.empty()) throw SituationGeneratorException("Extended format: missing 'name' field");

        const auto lowerName = Str2SyncName(CommonUtility::toLower(nameStr));

        ItemDesc desc;
        desc.type = type;
        desc.id = parentId.empty() ? lowerName : parentId + Str("/") + lowerName;
        desc.name = Str2SyncName(nameStr);
        desc.size = itemObj->optValue<int64_t>(
                "size", type == NodeType::File ? testhelpers::defaultFileSize : testhelpers::defaultDirSize);
        if (desc.size < 0) throw SituationGeneratorException("'size' must be non-negative");
        addItem(side, desc, parentId);

        if (type == NodeType::Directory && itemObj->isArray("content")) {
            addItem(side, itemObj->getArray("content"), desc.id);
        }
    }
}

void InitialSituationSetter::addItem(const ReplicaSide side, const ItemDesc &desc, const SyncName &parentId) {
    if (side == ReplicaSide::Local) {
        insertLocalItem(desc, parentId);
    } else {
        insertRemoteItem(desc, parentId);
    }
}

void InitialSituationSetter::insertLocalItem(const ItemDesc &desc, const SyncName &parentId) {
    const SyncPath namePath(desc.name);
    if (namePath.is_absolute() || namePath.filename() != namePath || namePath.empty()) {
        throw SituationGeneratorException("Invalid item name: '" + SyncName2Str(desc.name) + "'");
    }

    SyncPath parentRelPath;
    if (!parentId.empty()) {
        try {
            parentRelPath = _localItemPaths.at(parentId);
        } catch (const std::out_of_range &) {
            throw SituationGeneratorException("Unknown parent item id: '" + SyncName2Str(parentId) + "'");
        }
    }
    const SyncPath relPath = parentRelPath / namePath;
    _localItemPaths[desc.id] = relPath;
    const SyncPath localRoot = _syncPal->localPath().lexically_normal();
    const SyncPath fullPath = (localRoot / relPath).lexically_normal();

    // Ensure the resulting path stays within the local sync root (guards against traversal via "..").
    if (!CommonUtility::isSubDir(localRoot, fullPath)) {
        throw SituationGeneratorException("Item path escapes the local sync root: '" + fullPath.string() + "'");
    }

    IoError ioError = IoError::Success;
    if (desc.type == NodeType::Directory) {
        (void) IoHelper::createDirectory(fullPath, true, ioError);
    } else {
        testhelpers::generateTestFile(fullPath);
        if (desc.size > 0) testhelpers::setTestFileSize(fullPath, static_cast<uint64_t>(desc.size));
        (void) IoHelper::setFileDates(fullPath, _now, _now, false);
    }
}

SyncPath InitialSituationSetter::localFilePathForUpload(const ItemDesc &desc) {
    if (const auto it = _localItemPaths.find(desc.id); it != _localItemPaths.end()) {
        const SyncPath localPath = _syncPal->localPath() / it->second;
        std::error_code ec;
        if (std::filesystem::is_regular_file(localPath, ec) &&
            std::filesystem::file_size(localPath, ec) == static_cast<std::uintmax_t>(desc.size) && !ec) {
            return localPath;
        }
    }

    const SyncPath namePath(desc.name);
    if (namePath.is_absolute() || namePath.filename() != namePath || namePath.empty()) {
        throw SituationGeneratorException("Invalid item name: '" + SyncName2Str(desc.name) + "'");
    }

    // Remote-only item: no local counterpart was generated, create a scratch file to upload from.
    const LocalTemporaryDirectory &uploadScratchDir =
            _uploadScratchDir ? *_uploadScratchDir : _uploadScratchDir.emplace("InitialSituationSetterUpload");
    const SyncPath scratchRoot = uploadScratchDir.path().lexically_normal();
    const SyncPath scratchPath = (scratchRoot / namePath).lexically_normal();

    // Ensure the resulting path stays within the scratch directory (guards against traversal via "..").
    if (!CommonUtility::isSubDir(scratchRoot, scratchPath)) {
        throw SituationGeneratorException("Item path escapes the scratch directory: '" + scratchPath.string() + "'");
    }

    testhelpers::generateTestFile(scratchPath);
    if (desc.size > 0) testhelpers::setTestFileSize(scratchPath, static_cast<uint64_t>(desc.size));
    return scratchPath;
}

NodeId InitialSituationSetter::remoteParentId(const SyncName &parentId) const {
    try {
        return _remoteNodeIds.at(parentId);
    } catch (const std::out_of_range &) {
        throw SituationGeneratorException("Unknown parent item id: '" + SyncName2Str(parentId) + "'");
    }
}

void InitialSituationSetter::insertRemoteItem(const ItemDesc &desc, const SyncName &parentId) {
    if (_remoteNodeIds.at({}).empty()) return;

    try {
        const NodeId parentRemoteId = remoteParentId(parentId);
        if (desc.type == NodeType::Directory) {
            CreateDirJob job(_syncPal->driveDbId(), parentRemoteId, desc.name);
            const ExitInfo exitInfo = job.runSynchronously();
            if (!exitInfo) {
                throw SituationGeneratorException("Failed to create remote directory '" + SyncName2Str(desc.name) +
                                                  "': " + std::string(exitInfo));
            }
            _remoteNodeIds[desc.id] = job.nodeId();
        } else {
            const SyncPath localFilePath = localFilePathForUpload(desc);
            // Use the same fixed timestamp as the local side (see _now) so both copies of the same logical
            // item, as well as sibling items, share consistent creation/modification times.
            UploadJobCreate job(_syncPal->driveDbId(), localFilePath.parent_path(), localFilePath.filename(), desc.name,
                                parentRemoteId, _now, _now);
            const ExitInfo exitInfo = job.runSynchronously();
            if (!exitInfo) {
                throw SituationGeneratorException("Failed to upload remote file '" + SyncName2Str(desc.name) +
                                                  "': " + std::string(exitInfo));
            }
            _remoteNodeIds[desc.id] = job.nodeId();
        }
    } catch (const SituationGeneratorException &e) {
        LOG_WARN(Log::instance()->getLogger(), "InitialSituationSetter::insertRemoteItem: " << e.what());
        throw;
    } catch (const std::exception &e) {
        throw SituationGeneratorException(std::string("Failed to insert remote item: ") + e.what());
    }
}

} // namespace KDC
