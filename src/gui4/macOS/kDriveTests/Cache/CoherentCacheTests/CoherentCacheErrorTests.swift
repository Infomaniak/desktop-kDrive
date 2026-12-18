/*
 Infomaniak kDrive - Desktop
 Copyright (C) 2023-2026 Infomaniak Network SA

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

import Foundation
@testable import kDriveCore
import OrderedCollections
import Testing

struct CoherentCacheErrorTests {
    // MARK: Login Error

    @Test(.timeLimit(.minutes(1)))
    func setLoginErrorInSynchro() async throws {
        // GIVEN
        let user = CacheData.expectedUser
        let cache = ServerCoherentCache()
        await cache.addUser(user)
        #expect(await cache.getUser(dbId: CacheData.expectedUserDbId) == user)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        #expect(await cache.getAccount(accountDbId: CacheData.expectedAccountDbId,
                                       userDbId: CacheData.expectedUserDbId) == CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        #expect(await cache.getDrive(driveDbId: CacheData.expectedDriveDbId) == CacheData.expectedDrive)
        try await cache.addSynchro(CacheData.expectedSynchro)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) == CacheData.expectedSynchro)

        // WHEN
        try await cache.addOrUpdateError(CacheData.expectedLoginError)

        // THEN
        guard let fetchedSynchro = await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) else {
            Issue.record("Synchro not found")
            return
        }

        #expect(fetchedSynchro.dbId == CacheData.expectedSynchroDbId)
        #expect(fetchedSynchro.latestError == .loggingError)
        #expect(fetchedSynchro.errors.values.first == CacheData.expectedLoginError)
        #expect(await cache.serverErrors.count == 0)
    }

    @Test(.timeLimit(.minutes(1)))
    func keepFirstErrorInSynchro() async throws {
        // GIVEN
        let user = CacheData.expectedUser
        let cache = ServerCoherentCache()
        await cache.addUser(user)
        #expect(await cache.getUser(dbId: CacheData.expectedUserDbId) == user)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        #expect(await cache.getAccount(accountDbId: CacheData.expectedAccountDbId,
                                       userDbId: CacheData.expectedUserDbId) == CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        #expect(await cache.getDrive(driveDbId: CacheData.expectedDriveDbId) == CacheData.expectedDrive)
        try await cache.addSynchro(CacheData.expectedSynchro)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) == CacheData.expectedSynchro)

        // WHEN
        try await cache.addOrUpdateError(CacheData.expectedAsleepError)
        try await cache.addOrUpdateError(CacheData.expectedDriveAccessError)

        // THEN
        guard let fetchedSynchro = await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) else {
            Issue.record("Synchro not found")
            return
        }

        #expect(fetchedSynchro.dbId == CacheData.expectedSynchroDbId)
        #expect(fetchedSynchro.latestError == .asleep, "Expecting the first error set to stick until resolution")
        #expect(fetchedSynchro.errors.values.first == CacheData.expectedAsleepError)
        #expect(fetchedSynchro.errors.count == 2)
        #expect(await cache.serverErrors.count == 0)
    }

    @Test(.timeLimit(.minutes(1)))
    func resolveOneOfManyErrorInSynchro() async throws {
        // GIVEN
        let user = CacheData.expectedUser
        let cache = ServerCoherentCache()
        await cache.addUser(user)
        #expect(await cache.getUser(dbId: CacheData.expectedUserDbId) == user)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        #expect(await cache.getAccount(accountDbId: CacheData.expectedAccountDbId,
                                       userDbId: CacheData.expectedUserDbId) == CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        #expect(await cache.getDrive(driveDbId: CacheData.expectedDriveDbId) == CacheData.expectedDrive)
        try await cache.addSynchro(CacheData.expectedSynchro)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) == CacheData.expectedSynchro)

        try await cache.addOrUpdateError(CacheData.expectedAsleepError)
        try await cache.addOrUpdateError(CacheData.expectedDriveAccessError)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId)?.errors.count == 2)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId)?.latestError == .asleep)

        // WHEN
        try await cache.removeError(CacheData.expectedAsleepErrorDbId)

        // THEN
        guard let fetchedSynchro = await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) else {
            Issue.record("Synchro not found")
            return
        }

        #expect(fetchedSynchro.dbId == CacheData.expectedSynchroDbId)
        #expect(fetchedSynchro.latestError == .accessDenied,
                "Expecting the remaining error to be set as the latest on resolution")
        #expect(fetchedSynchro.errors.values.first == CacheData.expectedDriveAccessError)
        #expect(fetchedSynchro.errors.count == 1)
        #expect(await cache.serverErrors.count == 0)
    }

    @Test(.timeLimit(.minutes(1)))
    func loginErrorPreemptsDriveAccessErrorInSynchro() async throws {
        // GIVEN
        let cache = try await makeCacheWithSynchro()

        // WHEN: a revoked token is first reported as a drive access error, then as an invalid token
        try await cache.addOrUpdateError(CacheData.expectedDriveAccessError)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId)?.latestError == .accessDenied)
        try await cache.addOrUpdateError(CacheData.expectedLoginError)

        // THEN
        let fetchedSynchro = try #require(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId))
        #expect(fetchedSynchro.latestError == .loggingError)
        #expect(fetchedSynchro.errors.count == 2)
    }

    @Test(.timeLimit(.minutes(1)))
    func loginErrorPreemptsDriveAccessErrorInUpdateErrors() async throws {
        // GIVEN
        let cache = try await makeCacheWithSynchro()

        // WHEN
        try await cache.updateErrors([CacheData.expectedDriveAccessError, CacheData.expectedLoginError])

        // THEN
        let fetchedSynchro = try #require(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId))
        #expect(fetchedSynchro.latestError == .loggingError)
    }

    @Test(.timeLimit(.minutes(1)))
    func loginErrorPreemptsOlderErrorsOnResolution() async throws {
        // GIVEN
        let cache = try await makeCacheWithSynchro()
        try await cache.addOrUpdateError(CacheData.expectedAsleepError)
        try await cache.addOrUpdateError(CacheData.expectedDriveAccessError)
        try await cache.addOrUpdateError(CacheData.expectedLoginError)

        // WHEN
        try await cache.removeError(CacheData.expectedAsleepErrorDbId)

        // THEN
        let fetchedSynchro = try #require(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId))
        #expect(fetchedSynchro.latestError == .loggingError,
                "Expecting the login error to win over the older remaining drive access error")
        #expect(fetchedSynchro.errors.count == 2)
    }

    @Test(.timeLimit(.minutes(1)))
    func disconnectedUserBlocksSynchroWithLoginErrorWithoutSynchroError() async throws {
        // GIVEN: the token is found invalid outside of any synchro, so only the user is reported as disconnected
        let cache = try await makeCacheWithSynchro()
        var disconnectedUser = CacheData.expectedUser
        disconnectedUser.isConnected = false

        // WHEN
        await cache.updateUser(disconnectedUser, updateOptions: .updateSignal)

        // THEN
        let synchroContext = try #require(await cache.getSynchroContext(CacheData.expectedSynchroDbId))
        #expect(synchroContext.synchro.latestError == nil)
        #expect(synchroContext.blockingError == .loggingError)
    }

    @Test(.timeLimit(.minutes(1)))
    func disconnectedUserLoginErrorPreemptsSynchroError() async throws {
        // GIVEN
        let cache = try await makeCacheWithSynchro()
        try await cache.addOrUpdateError(CacheData.expectedDriveAccessError)
        #expect(await cache.getSynchroContext(CacheData.expectedSynchroDbId)?.blockingError == .accessDenied)

        // WHEN
        var disconnectedUser = CacheData.expectedUser
        disconnectedUser.isConnected = false
        await cache.updateUser(disconnectedUser, updateOptions: .updateSignal)

        // THEN
        #expect(await cache.getSynchroContext(CacheData.expectedSynchroDbId)?.blockingError == .loggingError)
    }

    @Test(.timeLimit(.minutes(1)))
    func updateLoginErrorInSynchro() async throws {
        // GIVEN
        let user = CacheData.expectedUser
        let cache = ServerCoherentCache()
        await cache.addUser(user)
        #expect(await cache.getUser(dbId: CacheData.expectedUserDbId) == user)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        #expect(await cache.getAccount(accountDbId: CacheData.expectedAccountDbId,
                                       userDbId: CacheData.expectedUserDbId) == CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        #expect(await cache.getDrive(driveDbId: CacheData.expectedDriveDbId) == CacheData.expectedDrive)
        try await cache.addSynchro(CacheData.expectedSynchro)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) == CacheData.expectedSynchro)

        try await cache.addOrUpdateError(CacheData.expectedLoginError)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId)?.latestError == .loggingError)

        // WHEN
        try await cache.addOrUpdateError(CacheData.updatedLoginError)

        // THEN
        guard let fetchedSynchro = await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) else {
            Issue.record("Synchro not found")
            return
        }

        #expect(fetchedSynchro.dbId == CacheData.expectedSynchroDbId)
        #expect(fetchedSynchro.latestError == .loggingError)
        #expect(fetchedSynchro.errors.values.first != CacheData.expectedLoginError)
        #expect(fetchedSynchro.errors.values.first == CacheData.updatedLoginError)
        #expect(fetchedSynchro.errors.values.count == 1)
        #expect(await cache.serverErrors.count == 0)
    }

    @Test(.timeLimit(.minutes(1)))
    func removeErrorInSynchro() async throws {
        // GIVEN
        let user = CacheData.expectedUser
        let cache = ServerCoherentCache()
        await cache.addUser(user)
        #expect(await cache.getUser(dbId: CacheData.expectedUserDbId) == user)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        #expect(await cache.getAccount(accountDbId: CacheData.expectedAccountDbId,
                                       userDbId: CacheData.expectedUserDbId) == CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        #expect(await cache.getDrive(driveDbId: CacheData.expectedDriveDbId) == CacheData.expectedDrive)
        try await cache.addSynchro(CacheData.expectedSynchro)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) == CacheData.expectedSynchro)

        try await cache.addOrUpdateError(CacheData.expectedLoginError)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId)?.latestError == .loggingError)

        // WHEN
        try await cache.removeError(CacheData.expectedLoginErrorDbId)

        // THEN
        guard let fetchedSynchro = await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) else {
            Issue.record("Synchro not found")
            return
        }

        #expect(fetchedSynchro.dbId == CacheData.expectedSynchroDbId)
        #expect(fetchedSynchro.latestError == nil)
        #expect(fetchedSynchro.errors.values.isEmpty == true)
        #expect(await cache.serverErrors.count == 0)
    }

    // MARK: Server Error

    @Test(.timeLimit(.minutes(1)))
    func setServerErrorInSynchro() async throws {
        // GIVEN
        let user = CacheData.expectedUser
        let cache = ServerCoherentCache()
        await cache.addUser(user)
        #expect(await cache.getUser(dbId: CacheData.expectedUserDbId) == user)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        #expect(await cache.getAccount(accountDbId: CacheData.expectedAccountDbId,
                                       userDbId: CacheData.expectedUserDbId) == CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        #expect(await cache.getDrive(driveDbId: CacheData.expectedDriveDbId) == CacheData.expectedDrive)
        try await cache.addSynchro(CacheData.expectedSynchro)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) == CacheData.expectedSynchro)

        // WHEN
        try await cache.addOrUpdateError(CacheData.expectedServerError)

        // THEN
        #expect(await cache.serverErrors.count == 1)
        #expect(await cache.serverErrors.values.first == CacheData.expectedServerError)
        #expect(await cache.serverErrors[CacheData.expectedServerErrorDbId] == CacheData.expectedServerError)

        guard let fetchedSynchro = await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) else {
            Issue.record("Synchro not found")
            return
        }

        #expect(fetchedSynchro.dbId == CacheData.expectedSynchroDbId)
        #expect(fetchedSynchro.latestError == nil)
        #expect(fetchedSynchro.errors.values.count == 0)
    }

    @Test(.timeLimit(.minutes(1)))
    func updateServerErrorInSynchro() async throws {
        // GIVEN
        let user = CacheData.expectedUser
        let cache = ServerCoherentCache()
        await cache.addUser(user)
        #expect(await cache.getUser(dbId: CacheData.expectedUserDbId) == user)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        #expect(await cache.getAccount(accountDbId: CacheData.expectedAccountDbId,
                                       userDbId: CacheData.expectedUserDbId) == CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        #expect(await cache.getDrive(driveDbId: CacheData.expectedDriveDbId) == CacheData.expectedDrive)
        try await cache.addSynchro(CacheData.expectedSynchro)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) == CacheData.expectedSynchro)

        try await cache.addOrUpdateError(CacheData.expectedServerError)
        #expect(await cache.serverErrors.count == 1)

        // WHEN
        try await cache.addOrUpdateError(CacheData.updatedServerError)

        // THEN
        #expect(await cache.serverErrors.count == 1)
        #expect(await cache.serverErrors.values.first == CacheData.updatedServerError)
        #expect(await cache.serverErrors.values.first != CacheData.expectedServerError)
        #expect(await cache.serverErrors[CacheData.expectedServerErrorDbId] == CacheData.updatedServerError)
        #expect(await cache.serverErrors[CacheData.expectedServerErrorDbId] != CacheData.expectedServerError)

        guard let fetchedSynchro = await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) else {
            Issue.record("Synchro not found")
            return
        }

        #expect(fetchedSynchro.dbId == CacheData.expectedSynchroDbId)
        #expect(fetchedSynchro.latestError == nil)
        #expect(fetchedSynchro.errors.values.count == 0)
    }

    @Test(.timeLimit(.minutes(1)))
    func removeServerErrorInSynchro() async throws {
        // GIVEN
        let user = CacheData.expectedUser
        let cache = ServerCoherentCache()
        await cache.addUser(user)
        #expect(await cache.getUser(dbId: CacheData.expectedUserDbId) == user)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        #expect(await cache.getAccount(accountDbId: CacheData.expectedAccountDbId,
                                       userDbId: CacheData.expectedUserDbId) == CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        #expect(await cache.getDrive(driveDbId: CacheData.expectedDriveDbId) == CacheData.expectedDrive)
        try await cache.addSynchro(CacheData.expectedSynchro)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) == CacheData.expectedSynchro)

        try await cache.addOrUpdateError(CacheData.expectedServerError)
        #expect(await cache.serverErrors.count == 1)

        // WHEN
        try await cache.removeError(CacheData.expectedServerErrorDbId)

        // THEN
        #expect(await cache.serverErrors.count == 0)

        guard let fetchedSynchro = await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) else {
            Issue.record("Synchro not found")
            return
        }

        #expect(fetchedSynchro.dbId == CacheData.expectedSynchroDbId)
        #expect(fetchedSynchro.latestError == nil)
        #expect(fetchedSynchro.errors.values.count == 0)
    }

    // MARK: Idempotent removal

    @Test(.timeLimit(.minutes(1)))
    func removeErrorIsIdempotentWhenErrorIsAlreadyAbsent() async throws {
        // GIVEN: the server dispatches signals on a concurrent thread pool, so the same error can be
        // reported removed more than once (a recurring error is replaced by addError after an item
        // resolution) or removed while the cache never saw it (bulk refresh). Neither case is a cache
        // inconsistency: removing an absent error must be a benign no-op.
        let cache = try await makeCacheWithSynchro()
        try await cache.addOrUpdateError(CacheData.expectedLoginError)

        // WHEN
        try await cache.removeError(CacheData.expectedLoginErrorDbId)

        // THEN: removing the same error again does not throw and leaves the cache untouched
        try await cache.removeError(CacheData.expectedLoginErrorDbId)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId)?.errors.isEmpty == true)

        // WHEN: removing an error that was never in the cache does not throw either
        try await cache.removeError(999_999)

        // THEN
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId)?.errors.isEmpty == true)
        #expect(await cache.serverErrors.isEmpty)
    }

    @Test(.timeLimit(.minutes(1)))
    func removeServerErrorIsIdempotentWhenErrorIsAlreadyAbsent() async throws {
        // GIVEN
        let cache = try await makeCacheWithSynchro()
        try await cache.addOrUpdateError(CacheData.expectedServerError)
        try await cache.removeError(CacheData.expectedServerErrorDbId)
        #expect(await cache.serverErrors.isEmpty)

        // WHEN: the server reports the same server-level error removed a second time
        try await cache.removeError(CacheData.expectedServerErrorDbId)

        // THEN: no throw, and the rest of the cache stays untouched
        #expect(await cache.serverErrors.isEmpty)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId)?.errors.isEmpty == true)
    }

    // MARK: Remove all Errors

    @Test(.timeLimit(.minutes(1)))
    func removeAllErrorsInSynchro() async throws {
        // GIVEN
        let user = CacheData.expectedUser
        let cache = ServerCoherentCache()
        await cache.addUser(user)
        #expect(await cache.getUser(dbId: CacheData.expectedUserDbId) == user)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        #expect(await cache.getAccount(accountDbId: CacheData.expectedAccountDbId,
                                       userDbId: CacheData.expectedUserDbId) == CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        #expect(await cache.getDrive(driveDbId: CacheData.expectedDriveDbId) == CacheData.expectedDrive)
        try await cache.addSynchro(CacheData.expectedSynchro)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) == CacheData.expectedSynchro)

        try await cache.addOrUpdateError(CacheData.expectedLoginError)
        try await cache.addOrUpdateError(CacheData.expectedServerError)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId)?.latestError == .loggingError)
        #expect(await cache.serverErrors.count == 1)

        // WHEN
        await cache.clearErrors()

        // THEN
        #expect(await cache.serverErrors.count == 0)

        guard let fetchedSynchro = await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) else {
            Issue.record("Synchro not found")
            return
        }

        #expect(fetchedSynchro.dbId == CacheData.expectedSynchroDbId)
        #expect(fetchedSynchro.latestError == nil)
        #expect(fetchedSynchro.errors.count == 0)
    }

    @Test(.timeLimit(.minutes(1)))
    func setInvalidTokenWithUnknownCauseInSynchro() async throws {
        // GIVEN
        let user = CacheData.expectedUser
        let cache = ServerCoherentCache()
        await cache.addUser(user)
        #expect(await cache.getUser(dbId: CacheData.expectedUserDbId) == user)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        #expect(await cache.getAccount(accountDbId: CacheData.expectedAccountDbId,
                                       userDbId: CacheData.expectedUserDbId) == CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        #expect(await cache.getDrive(driveDbId: CacheData.expectedDriveDbId) == CacheData.expectedDrive)
        try await cache.addSynchro(CacheData.expectedSynchro)
        #expect(await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) == CacheData.expectedSynchro)

        // WHEN — InvalidToken with Unknown cause (as returned by handleDriveUnauthorizedResponse
        //        when access token is empty, e.g. remote disconnection)
        try await cache.addOrUpdateError(CacheData.expectedInvalidTokenUnknownError)

        // THEN — should be interpreted as a logging error (reconnection page), not nil
        guard let fetchedSynchro = await cache.getSynchro(synchroDbId: CacheData.expectedSynchroDbId) else {
            Issue.record("Synchro not found")
            return
        }

        #expect(fetchedSynchro.dbId == CacheData.expectedSynchroDbId)
        #expect(fetchedSynchro.latestError == .loggingError,
                "InvalidToken with Unknown cause should map to loggingError for reconnection")
        #expect(fetchedSynchro.errors.values.first == CacheData.expectedInvalidTokenUnknownError)
        #expect(await cache.serverErrors.count == 0)
    }

    // MARK: Helpers

    private func makeCacheWithSynchro() async throws -> ServerCoherentCache {
        let cache = ServerCoherentCache()
        await cache.addUser(CacheData.expectedUser)
        try await cache.addOrUpdateAccount(CacheData.expectedAccount)
        try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
        try await cache.addSynchro(CacheData.expectedSynchro)
        return cache
    }
}
