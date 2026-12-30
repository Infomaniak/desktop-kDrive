# macOS GUI Refonte — Swift Front-End

## Package Identity
macOS GUI written in Swift 6. Hybrid SwiftUI + AppKit app.
Three Xcode targets: `kDriveCore` (server bridge + cache), `kDriveCoreUI` (design system + shared UI), `kDrive` (main app).
Communicates with the C++ server daemon exclusively over **XPC** — no sync logic here.

## Setup & Run
```bash
# Open project in Xcode
open src/gui4/macOS/kDrive.xcodeproj

# Build for testing (separate from the generic CMake flow)
cd src/gui4/macOS && xcodebuild -scheme kDrive -destination "platform=macOS,arch=arm64" build-for-testing

# Run tests (all)
xcodebuild test -project src/gui4/macOS/kDrive.xcodeproj -scheme kDrive -destination "platform=macOS"

# Run SwiftLint
cd src/gui4/macOS && swiftlint lint

# Run SwiftLint auto-correct
cd src/gui4/macOS && swiftlint --fix
```

Requires an Xcode shipping Swift tools >= 6.2 (pinned `swift-foundation` 0.1.0 fails to resolve otherwise). If the selected toolchain is older, prefix commands with `DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer` instead of changing `xcode-select`. The `Swiftlint` build phase runs through `mise` and fails if the project's `mise.toml` files are untrusted — run `mise trust <path-to-mise.toml>` once.

Leave Xcode selection to the machine operator. Build scripts use the existing `xcode-select` selection or explicitly supplied `DEVELOPER_DIR`; do not select an installation, enforce an exact Xcode version, or switch Xcode inside build commands.

## Architecture (3 targets)

```
kDriveCore/          ← server bridge: XPC, cache, DTOs, signals
kDriveCoreUI/        ← shared UI: design tokens, AppKit components, SwiftUI components
kDrive/              ← main app: VCs, ViewModels, SwiftUI views, router
kDriveResources/     ← assets, colors, images, localizable strings
kDriveTests/         ← unit tests
```

## Patterns & Conventions

### IPC with C++ server (XPC)
All server calls go through `XPCQueryFetcher`, injected via DI. Never call XPC directly from a VC or View.

```
// Pattern for a Job (kDriveCore/ServerBridge/Jobs/):
let query = MyQuery(param: value)
let request = await RequestMessage<MyQuery>(num: RequestNum.MY_REQUEST, body: query)
let response = try await queryFetcher.query(request, responseType: CallbackMessage<MyResponse>.self)
```

- Jobs are grouped by domain: `UtilityJobs.swift`, `SyncJobs.swift`, `DriveJobs.swift`, `NodeJobs.swift`, `UserJobs.swift`
- DO: Add new jobs to the appropriate `*Jobs.swift` file
- DON'T: Create one-off job calls outside the `Jobs/` folder

### Cache (CoherentCache)
Hierarchy: **User → Account → Drive → Synchro**. Always async actor-based.

```swift
// Inject and use:
@LazyInjectService private var coherentCache: CoherentCache
let synchro = await coherentCache.getSynchro(synchroDbId: id)

// Observe reactively (property wrapper in @MainActor class):
@ObservedSynchro(synchroDbId: id) var synchro: Synchro?
```

- `ObservedXxx` property wrappers (in `Cache/Observation/`) wrap Combine publishers for reactive observation
- `CoherentCacheObservable` provides `usersPublisher` — use extension methods (`.synchroPublisher(...)`, `.allSynchrosPublisher()`, etc.)
- DO: Use `ObservedXxx` wrappers or `usersPublisher` chains for reactive UI updates
- DON'T: Poll the cache — subscribe reactively

### Dependency Injection (InfomaniakDI)
```swift
@LazyInjectService private var coherentCache: CoherentCache   // lazy, used in classes
@InjectService var service: MyService                          // immediate, used in functions
```
Services are registered at app startup. Check `AppDelegate` or the DI setup file for registration.
- Prefer `@LazyInjectService` and `@InjectService` over constructor injection, including for coherent-cache cleanup.
- Register caches through separate lifecycle and observation protocols.

### Tests
- Use native Swift Testing (`import Testing`, `@Test`, `#expect`) instead of XCTest.
- Override and restore shared DI factories and cached instances directly; avoid test-only production initializers.
- Isolate shared-DI tests: `.serialized` does not serialize unrelated suites.

### ViewModels & Views
- ViewModels are `@MainActor final class` conforming to `ObservableObject`
- ViewControllers (AppKit `NSViewController`) host SwiftUI views via `NSHostingView`
- Nibless AppKit controllers must inherit from `BaseViewController` (in `kDriveCoreUI/UI/AppKit/Controllers/`), which explicitly creates the root view: default `NSViewController.loadView()` can crash trying to load a nib on macOS 12/13. Use it for empty placeholders too; SwiftLint rejects direct `NSViewController` inheritance/construction. Genuine nib-backed exceptions require a narrowly scoped lint disable with an explanation.
- Example ViewModel: `kDrive/UI/Controllers/MainWindow/MainView/MainViewModel.swift`
- Create toolbars with `NSToolbar(identifier:)`; parameterless `NSToolbar()` can crash on macOS 12 and is rejected by SwiftLint. AppKit synchronizes toolbars sharing an identifier, so use distinct identifiers (e.g. a UUID per instance) for independent toolbars.
- Use `ToolbarImageItem` for toolbar items showing asset catalog (non-symbol) images: below macOS 26 (no Liquid Glass), AppKit stretches them to 32 pt.
- Use `IKForm` / `IKSection` instead of `Form` / `Section`: `.formStyle(.grouped)` needs macOS 13, and a plain `Form` renders as centered, unstyled rows on macOS 12. Wrap rows in an `IKSection` so they get a card on macOS 12.
- Example VC: `kDrive/UI/Controllers/MainWindow/MainView/MainViewController.swift`

### Navigation / Router
`MainViewRouter` manages the main window (injected via DI):
```swift
@LazyInjectService private var router: MainViewRouter
router.setCurrentTab(.home)       // switch tab
router.append(.activityError)     // push detail
router.removeLast()               // pop detail
```
Tabs: `.home` · `.activities` · `.storage` · `.blockingError`

### Onboarding Flow
`OnboardingFlowCoordinator` drives the onboarding steps:
- Steps: `login → drivesSelection → permissions(MacOSPermission) → synchronization → appReady`
- Reference: `kDrive/UI/Controllers/MainWindow/Onboarding/OnboardingFlowCoordinator.swift`

### UI Models (UIXxx)
DTOs from the server are never used directly in Views. Map them to `UIXxx` structs first:
- `UISynchro`, `UISynchroContext`, `UIDrive`, `UIUser`, `UIAccount`, `UIBlockingError`
- Mappers live in `kDriveCoreUI/Models/UIs/Mappers/`
- DO: `let uiSynchro = UISynchro(synchro: serverSynchro)`
- DON'T: Pass raw `Synchro` DTO to a SwiftUI View

### Design Tokens (kDriveCoreUI/Tokens/)
Never hardcode colors, spacing, or radii. Use tokens:
```swift
// Colors (semantic, light/dark aware)
ColorToken.Text.primary.asColor          // SwiftUI Color
ColorToken.Surface.secondary.asNSColor   // NSColor

// Spacing
AppPadding.page          // 24pt page margin
AppPadding.padding16

// Radius
AppRadius.large

// Icons/images
AppIconSize.medium
```

### Signals (server-push)
Server sends unsolicited signals decoded by `XPCSignalHandler` → dispatched to domain handlers:
- `AccountSignalHandler`, `DriveSignalHandler`, `SynchroSignalHandler`, `UserSignalHandler`, `UtilitySignalHandler`
- Signal DTOs in `kDriveCore/ServerBridge/Signal/DTOs/`

### Localization
Supported languages are listed in `.import_loco.yml`; keep `UIAppLanguage` and its server mappings aligned with them.
Strings live in `kDriveResources/Localizable/<lang>.lproj/`.
```swift
// Use NSLocalizedString with a key from the resource bundle
NSLocalizedString("key", bundle: .kDriveResources, comment: "")
```

#### Plural keys in Loco
Plural strings are exported to `.stringsdict`. Loco maps plural forms by **position** in the locale's CLDR form list, not by name, so name the Loco plural assets as follows:
- Singular: `<key>`, no suffix.
- Simple plural: `<key>-plural` (`other` in two-form languages, `few` in Polish).
- Extra forms, only needed by languages like Polish: `<key>-plural-many` and `<key>-plural-other`. There is no `-plural-few` asset; Polish `few` is `-plural`.

Every plural key must define the singular and `-plural` forms; two-form languages leave `-plural-many`/`-plural-other` blank. Polish maps `<key>` = `one`, `-plural` = `few`, `-plural-many` = `many`, `-plural-other` = `other`. When adding a language, check its form order in Loco first (e.g. Arabic starts with `zero`).

### Logging file rotation
The app writes to an active `<date>_kDrive_client.log` in `~/Library/Logs/kDrive` (real home, matching
the C++ server's `CommonUtility::logDirectoryPath`). `<date>` is the session creation time
(`yyyyMMdd_HHmm`, matching the server's `LOGFILE_TIME_FORMAT` and `<date>_kDrive.log` naming).
`LogFileWriter` rolls it by size, mirroring the C++ `CustomRollingFileAppender`:
- Rotates when the active file grows past `maxFileSize` (500 MiB, `CommonUtility::logMaxSize`).
- On rotation the active file becomes `<date>_kDrive_client.log.0.gz` and existing backups shift up
  (`.0` → `.1`, …). Backups beyond `maxBackupIndex` (4, i.e. `.0`…`.4`) are deleted.
- Backups are gzip-compressed via `GzipCompressor`, which streams through the system `zlib`
  (`import zlib`; the `kDriveCore` target links `libz.tbd`). Output is `gunzip`-compatible.
- Keep the active file's `.log` extension — `LogUploadJob` keys on it to include the live log in
  non-archived uploads.

## Key Files
- XPC query entry point: `kDriveCore/ServerBridge/XPC/XPCQueryFetcher.swift`
- XPC connection: `kDriveCore/ServerBridge/XPC/XPCConnectionManager.swift`
- Logging facade/service: `kDriveCore/Utils/IKLogger.swift`, `kDriveCore/Logging/LogService.swift`
- Log file rotation + gzip: `kDriveCore/Logging/LogFileWriter.swift`, `kDriveCore/Logging/GzipCompressor.swift`
- Cache protocol: `kDriveCore/ServerBridge/Cache/CoherentCache.swift`
- Cache (server impl): `kDriveCore/ServerBridge/Cache/ServerCoherentCache.swift`
- Color tokens: `kDriveCoreUI/Tokens/ColorToken.swift`
- Sidebar model: `kDriveCoreUI/Models/SidebarItem.swift`
- Main router: `kDrive/UI/Controllers/MainWindow/MainView/MainViewRouter.swift`
- Main ViewModel: `kDrive/UI/Controllers/MainWindow/MainView/MainViewModel.swift`
- Onboarding coordinator: `kDrive/UI/Controllers/MainWindow/Onboarding/OnboardingFlowCoordinator.swift`

## JIT Index Hints
```bash
# Find a Job function
rg -n "func " src/gui4/macOS/kDriveCore/ServerBridge/Jobs/

# Find a signal handler
rg -n "class .*SignalHandler" src/gui4/macOS/kDriveCore/

# Find DI service registration
rg -n "SimpleResolver\|register(" src/gui4/macOS/kDrive/

# Find all ObservedXxx property wrappers
rg -n "@propertyWrapper" src/gui4/macOS/kDriveCore/ServerBridge/Cache/Observation/

# Find SwiftUI views
rg -n "struct .*View.*: View" src/gui4/macOS/kDrive/UI/Views/

# Find all RequestNum usages
rg -n "RequestNum\." src/gui4/macOS/kDriveCore/

# Find localization key usages
rg -n "NSLocalizedString" src/gui4/macOS/kDrive/
```

## Local norms
- Reproduce shutdown signals before changing signal handling; do not suppress Sentry reports as a shutdown fix.
- Keep the possible server-crash notion in server connection-loss diagnostics; connection loss is a useful crash indicator.
- Derive state from existing sources of truth rather than maintaining redundant flags. For example, infer whether refresh work is active from its task handle instead of a separate boolean.
- Derive selection-dependent state declaratively with Combine (e.g. `$currentSynchroContext` → id → `removeDuplicates()` → per-selection publisher → `switchToLatest()` → `assign(to:)`) instead of filtering a shared stream with "ignore next update" flags or heuristic guards.
- Do not display progress text or a progress indicator for unknown sync steps on Home or Activities.

## Common Gotchas
- `@MainActor` is required on all ViewModels — missing it causes runtime warnings in Swift 6 strict concurrency.
- Signal handlers update the cache; the cache then publishes via Combine. Never update UI directly from a signal handler.
- `RequestMessage.init` is `async` (uses actor for ID generation) — always `await` it.
- XPC data is base64-encoded for binary payloads — use `@Base64Coded*` property wrappers (in `XPC/DTOs/PropertyWrappers/`) for `URL`, `String`, `Data`, `NSColor`.
- AppKit views (`NSView`) needing SwiftUI content: wrap with `NSHostingView<ContentView>`.
- SwiftLint's `unused_import` analyzer rule is active — remove unused imports before committing.
- The project has a `kDrive` scheme that runs `kDriveTests`; there is no separate `kDriveTests` scheme.
- Expose C/Objective-C headers through `kDriveCore.h` and the target's `publicHeaders` list; framework targets cannot combine a Clang module with a Swift bridging header.
- Project-level `LM_SKIP_METADATA_EXTRACTION=YES` skips unused App Intents metadata tasks in Debug/Release, including CI and CMake invocations. This internal setting was verified with Xcode 26.5; recheck after Xcode upgrades and remove it for targets introducing App Intents.
- C++ enums bridged through `CppInterop` that live in the `KDC` namespace (cstypes.h) are only usable inside the kDriveCore target: reading a kDriveCore struct member typed with one from the app or test targets fails with `has no member`. Mirror them as pure Swift enums for anything crossing the framework boundary (see `FileOpeningStatusPhase`); top-level enums from comm.h (`SignalNum`, `RequestNum`) have no such restriction.
- New files under `kDriveTests/` are not picked up automatically: register them (Swift file + JSON fixture) in the `Exceptions for "kDriveTests" folder in "kDriveTests" target` membershipExceptions list of `kDrive.xcodeproj/project.pbxproj`, or they will not be compiled or run.
- `SWIFT_APPROACHABLE_CONCURRENCY = YES` in Xcode 27.x also enables `NonisolatedNonsendingByDefault` (SE-0461): async function types then mangle as `nonisolated(nonsending)` (`yyYaYCc...`), which the macOS 12 Swift runtime (5.7.x) cannot resolve — SIGSEGV while registering such metadata (observed with kDrive 4.1.0 on macOS 12.7.6). Keep the explicit `SWIFT_UPCOMING_FEATURE_NONISOLATED_NONSENDING_BY_DEFAULT = NO` next to it in every target configuration until `MACOSX_DEPLOYMENT_TARGET` is at least 13.0; `SwiftConcurrencyBuildSettingsTests` guards this.

## Pre-PR Checks
```bash
# Lint
cd src/gui4/macOS && swiftlint lint

# Format check (CI runs swiftformat --lint on the whole folder; apply fixes with swiftformat .)
cd src/gui4/macOS && swiftformat --lint .
```

Check formatting before each commit, not only before a PR: CI fails on any file that does not pass `swiftformat --lint`.

# Build + test
xcodebuild test -project src/gui4/macOS/kDrive.xcodeproj -scheme kDrive -destination 'platform=macOS'
```
