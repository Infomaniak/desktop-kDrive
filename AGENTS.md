# kDrive Desktop — Root AGENTS.md

## Project Snapshot

C++20 desktop sync client for Infomaniak kDrive. Single-product monolith built with CMake + Conan 2. The repository
contains a background **server** daemon (`src/server/`) and v4 frontends
under `src/gui4/`. All sync logic lives in `src/libsyncengine/`. Targets macOS, Windows, and Linux.

All C++ code is in the `KDC` namespace.

## How to Use These Files

At the start of every session:

1. **Read this file** — universal conventions, security rules, and the component index below.
2. **Read the sub-AGENTS.md for each component you'll touch** — e.g. editing `src/libsyncengine/` → read [`src/libsyncengine/AGENTS.md`](src/libsyncengine/AGENTS.md) before writing any code.

Nearest file wins: the sub-AGENTS.md closest to the file you're editing takes precedence over this root file.

## Setup & Build

```bash
# Initialize submodules used by the build
git submodule update --init --recursive

# Install Conan 2 dependencies using the project wrapper script (run from repo root)
# Accepted build types: Debug | Release | RelWithDebInfo
infomaniak-build-tools/conan/build_dependencies.sh Debug

# Configure + build (example: macOS)
cmake -B build-macos -DCMAKE_BUILD_TYPE=Debug -DBUILD_UNIT_TESTS=ON
cmake --build build-macos --parallel

# Run a test binary
./build-macos/bin/kDrive_test_syncengine

# Format code (auto-applied by pre-commit hook)
clang-format -i <file>
```

## Universal Conventions

- **Language:** C++20. `#pragma once` for header guards. All code in `KDC` namespace.
- **Style:** Google-based clang-format, 4-space indent, 130-char line limit. Enforced by `.githooks/pre-commit`.
- **Formatting check before commit:** Check the formatting of touched files before every commit. C++ is covered by the clang-format pre-commit hook; macOS Swift code has no hook, so run `swiftformat` and `swiftlint lint` on touched files under `src/gui4/macOS/` first (config: `src/gui4/macOS/.swiftformat`). CI rejects unformatted Swift code.
- **Includes:** Relative to `src/` root — e.g., `#include "libcommon/utility/types.h"`.
- **Platform files:** Use suffixes `_mac.mm` / `_win.cpp` / `_linux.cpp` for platform-specific code.
- **Platform macros:** use project-defined `KD_MACOS`, `KD_WINDOWS`, and `KD_LINUX` instead of standard macros such as `__APPLE__`, `_WIN32`, or `__linux__`.
- **Logging:** `LOG_INFO`, `LOG_DEBUG`, `LOG_WARN`, `LOG_ERROR` from log4cplus. Never `std::cout`.
- **SonarCloud (new code):** use fixed-width integer types (`int8_t` / `int32_t` / `int64_t`) instead of built-in `int`; catch the most specific exception type (e.g. `Poco::Exception` when parsing IPC parameters, plus `CommonUtility::InvalidEnumerationValue` for enum parameters) instead of `std::exception`; mark intentionally discarded return values with `(void)`.
- **Commits:** Conventional commits format (`feat(scope):`, `fix(scope):`, `refactor(scope):`), validated by `.githooks/commit-msg`.
- **Branch naming:** No enforced convention currently.

## Pull Requests & Commits
- **Language:** All PR titles, PR descriptions, and commit messages must be written in **English**.
- **PR Title Format:** PR titles must follow the same Conventional Commits format as commit messages.
- **PR Description:** Before opening a PR, always use the `pr-description-writer` skill to prepare its title and description.
- **PR Target Branch:** Use `develop` as the default target branch unless the user explicitly asks for a different base branch.
- **PR Status:** Create the PR as **Draft** by default.
- **Branch creation (AI/automation):** If the user requests a PR but has not created a branch, create one with an appropriate name before opening the PR.
- **History rewriting (AI/automation):** Never amend, rebase, or force-push commits unless the user explicitly asks for it.
- **Commit & push:** Only commit and push when the user explicitly asks for it.
- **Commit Format:** Follow the project's semantic-commit validation rules defined in [`.github/workflows/semantic-commit.yml`](https://github.com/Infomaniak/.github/blob/main/.github/workflows/semantic-commit.yml).

## Security & Secrets

- Never commit API tokens, passwords, or credentials. Use env vars (`KDRIVE_TEST_CI_API_TOKEN`, etc.).
- Keychain access is managed by `libcommonserver/keychainmanager/`.
- Sentry DSN and signing secrets are injected by CI only.

## AGENTS.md Maintenance

Update the nearest `AGENTS.md` when conventions or workflows change; keep guidance scoped to its component.

## User Preferences & Auto-Correction

> **New Norms:** If the user corrects you (e.g., "Don't use X, use Y"), add that rule to the "Local norms" section
> immediately so you don't make the same mistake again.

### Local Norms
- Avoid introducing Qt APIs in new server code when standard C++ suffices; remove Qt dependencies incrementally.
- When making an updated AppImage executable, add only the owner's execute permission (`u+x`) and preserve existing permissions.
- Shared macOS CI pool owners allow global DerivedData cleanup because SSD space is constrained; prefer project-scoped `xcodebuild clean` when sufficient, rather than assuming global cleanup is prohibited.
- When Xcode discovery fails, inspect candidate paths and unsuppressed command errors before concluding Xcode is not installed on a runner.
- macOS UI and server builds use Xcode 27. Keep local scripts on the operator-selected Xcode; use `.github/actions/setup_xcode` in desktop CI jobs. macOS unit test jobs only run prebuilt binaries and need no Xcode setup; redesigned Swift UI tests stay on the iOS runners with `Xcode-Latest.app`.
- Migrate macOS `desktop-kdrive` jobs (M2-3) to `[self-hosted, iOS, Powerful]` incrementally: Release build warnings, extended tests and the macOS release build (`build-MacOS` in `kdrive-desktop-release.yml`) run there. The release build gets its signing identities, provisioning profiles and Sparkle key from the `macos-release` environment secrets through a job-local keychain (`.github/actions/setup_macos_signing`, cleaned up by `cleanup_macos_signing`); never install release credentials in a shared runner's login keychain. Leave Linux `desktop-kdrive` runners unchanged. Keep Xcode 27 explicit for macOS builds.
- Let `.github/actions/setup_xcode` export the verified Xcode path after checkout; a nonexistent job-wide `DEVELOPER_DIR` also breaks Apple's Git during checkout.
- Pin macOS build tools such as Conan in the root `mise.toml`; use Mise in the macOS build action rather than installing Conan with pip there. Keep existing local `.venv` builds working.
- For job-local Mise tools, export `MISE_DATA_DIR` before setup; `mise-action`'s `mise_dir` alone only relocates the executable, not the tool installations.
- GitHub macOS validation builds use `infomaniak-build-tools/macos/ci.xcconfig` through `XCODE_XCCONFIG_FILE` to avoid requiring Mac Development certificates on shared runners. Never apply this unsigned configuration to distribution release builds.
- In CI, refresh Conan dependencies on every run with `--update` while keeping `--build=missing`; local builds opt in.
- Authenticate Qt in CI using `QT_ACCOUNT_EMAIL` and `QT_ACCOUNT_PASSWORD`, with `--no-save-account`; keep INI authentication for local builds.
- Keep ad hoc Conan recipe verification scripts local; do not include them in a PR unless explicitly requested.
- For `PR.md`, follow the `pr-description-writer` skill's bilingual format: French in `<details>`, then English. Keep the title in English.
- Start the description after the Conventional Commit prefix with an uppercase letter, e.g. `fix(scope): Correct log level handling`.
- Add only tests that provide meaningful value; avoid trivial checks that merely mirror the implementation. Simple test code is welcome when it protects meaningful behavior or catches regressions.
- In CI, refresh Conan dependencies on every run with `--update` while keeping `--build=missing`; local builds opt in.
- Authenticate Qt in CI using `QT_ACCOUNT_EMAIL` and `QT_ACCOUNT_PASSWORD`, with `--no-save-account`; keep INI authentication for local builds.
- Keep ad hoc Conan recipe verification scripts local; do not include them in a PR unless explicitly requested.
- For `PR.md`, follow the `pr-description-writer` skill's bilingual format: French in `<details>`, then English. Keep the title in English.
- In versioned documentation such as `AGENTS.md`, use repo-relative paths, not hardcoded absolute filesystem paths.
- For project crash lookups, use the self-hosted Sentry instance at `https://sentry-desktop.infomaniak.com`, not Sentry SaaS.
- For dependency builds, use `infomaniak-build-tools/conan/build_dependencies.sh <Debug|Release|RelWithDebInfo>` rather than direct `conan install` so the project-specific environment is set correctly.
- Never rewrite commit history (amend, rebase, force-push) unless explicitly asked by the user.
- Only commit and push when explicitly asked by the user.
- When importing GUI translations from Loco, only keep keys actually referenced by the GUI code; never add a translation just because the key exists in Loco. Unused Loco keys are removed from the imported files and reappear on every import until the code starts using them.
- Do not modify the recovery updater as part of Linux v4 GUI release work unless the user explicitly requests it.
- For Linux v4 release work, package the recovery updater as a separate AppImage and never include its binary or
  AppImage in the main kDrive AppImage. Limit recovery updater changes to build and packaging fixes unless explicitly
  requested.
<!-- Add project-specific user corrections here -->
- **No `k` prefix for constants** — the codebase names constants in snake_case (e.g. `maxItemNameOccurrences`);
  the Google-style `k` prefix is not widespread in the code.
- Keep `AGENTS.md` short and focused on user preferences and non-obvious guidance; do not repeat what can be derived from source code.
- Desktop CI skips C++ jobs for macOS GUI4-only changes (validated by `macos-redesign.yml`), except CMake integration changes, which require the macOS build. Windows GUI4-only changes run `build-Windows` in GUI-only mode; the full Windows build takes precedence and currently compiles the legacy GUI instead. Linux GUI4-only changes run `build-Linux` in GUI-only mode (`build-ci-amd64.sh --gui-only`). All other paths retain full validation.
- Prefer documentation for private implementation methods in the `.cpp` file rather than the header.
- Preserve the local filesystem observer's root path as supplied, including any trailing separator.
  Identify direct children using their sync-relative paths.
- Do not introduce raw `int` in new code when a named fixed-width type fits the use case (e.g. `uint8_t`, `int32_t`, ...).
- Do not run `clang-format` on `CMakeLists.txt` files (it can break formatting/structure unexpectedly in this project).
- Linux v4 always bundles Qt, so it may use private Qt APIs (`Qt6::GuiPrivate`), as for the Wayland shadow margin;
  recheck them on every Qt upgrade.
- For any branch named `linux-v4/*`: create it from `linux-v4/main`, and compute diffs against `linux-v4/main` by
  default. `linux-v4/main` is the feature-integration branch regularly rebased on `develop`.

## JIT Index

### Source Libraries

- Common types/utilities: `src/libcommon/` → [see AGENTS.md](src/libcommon/AGENTS.md)
- Server utilities + platform I/O: `src/libcommonserver/` → [see AGENTS.md](src/libcommonserver/AGENTS.md)
- Parameters database: `src/libparms/` → [see AGENTS.md](src/libparms/AGENTS.md)
- Sync engine (core): `src/libsyncengine/` → [see AGENTS.md](src/libsyncengine/AGENTS.md)
- GUI (Linux Qt/QML redesign for v4): `src/gui4/linux/` → [see AGENTS.md](src/gui4/linux/AGENTS.md) (authoritative for
  Linux v4)
- GUI (macOS Swift redesign for v4): `src/gui4/macOS/` → [see AGENTS.md](src/gui4/macOS/AGENTS.md)
  - Built/tested separately from `src/gui4/macOS/kDrive.xcodeproj`; do not assume coverage from the generic CMake macOS build.
- GUI (Windows WinUI3 redesign for v4): `src/gui4/windows/` → [see AGENTS.md](src/gui4/windows/AGENTS.md)
  - Wired into the Windows CMake build through `src/gui4/CMakeLists.txt` (`if(WIN32)` custom `dotnet` build target).
- Background server process: `src/server/` → [see AGENTS.md](src/server/AGENTS.md)

### Tests
- Test infrastructure overview: `test/` → [see AGENTS.md](test/AGENTS.md)
- Sync engine tests: `test/libsyncengine/` → [see AGENTS.md](test/libsyncengine/AGENTS.md)

### Infrastructure
- Shell extensions (macOS/Windows): `extensions/` → [see AGENTS.md](extensions/AGENTS.md)
- Conan dependencies & recipes: `infomaniak-build-tools/conan/` → [see AGENTS.md](infomaniak-build-tools/conan/AGENTS.md)
- Sentry crash and log root-cause analysis: `.agents/skills/kdrive-sentry-rca/`
- Pull request title and bilingual `PR.md` description: `.agents/skills/pr-description-writer/`
- Translation updates and completion, invoked explicitly only ("use the translation skill"), scoped to the current PR by default (GUI via Loco/mcp-loco, server via Qt lupdate): `.agents/skills/update-translations/`

### Legal & Licensing

- Third-party licenses and attributions: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)
- Project license: [`LICENSE`](LICENSE) (GPL v3)

### Quick Find Commands

```bash
# Find a class definition
rg -n "class ClassName" src/

# Find all usages of a type
rg -n "TypeName" src/ -g "*.h" -g "*.cpp"

# Find IPC job for a feature
rg -n "class .*Job" src/server/comm/guijobs/ -g "*.h"

# Find platform-specific implementation
rg -ln "platform" src/ -g "*_mac.mm" -g "*_win.cpp"

# Find test for a class
rg -rn "TestClassName" test/
```

## Definition of Done

- Code compiles on all 3 platforms (CI validates).
- `clang-format` reports no diff on touched files.
- New logic has a corresponding test in `test/`.
- No hardcoded credentials or platform-specific paths in shared code.
- New dependencies licenses are documented in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
- Relevant CI passes: `kdrive-desktop-ci.yml` and any touched platform-specific workflow (for example `macos-redesign.yml` when editing `src/gui4/macOS/`).
