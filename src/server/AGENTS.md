# server — Background Server Process

## Package Identity

Long-running background daemon that owns all sync state. Communicates with the GUI process via IPC (XPC on macOS, TCP
sockets on Windows/Linux). Communicates with shell extensions via XPC on macOS, named pipes on Windows/Linux. Loads the
VFS plugin, manages auto-updates, and dispatches GUI-requested operations via typed job objects.

## Key Files

- IPC communication manager: `src/server/comm/guicommserver.h` (GUI socket layer),
  `src/server/comm/socketcommserver.h` (low-level socket)
- GUI job dispatcher: `src/server/comm/guijobs/`
- VFS plugin manager: `src/server/vfs/`
- Auto-updater (macOS Sparkle): `src/server/updater/sparkleupdater.h`
- Auto-updater (Windows): `src/server/updater/windowsupdater.h`
- Auto-updater (Linux): `src/server/updater/linuxupdater.h`
- Migration from legacy config: `src/server/migration/`
- `kdrive://open/...` URL handler (open a synced item from a browser link, hydrating/downloading it first if needed): `src/server/fileopeninghandler.{h,cpp}`

## kdrive:// URL scheme
The `kdrive` scheme is registered at server startup by `Utility::registerLoginRedirection()` (registry keys on Windows, `lsregister` on macOS, `.desktop` + `xdg-mime` on Linux). Incoming URLs reach the server as a command-line argument (Windows/Linux, forwarded to the running instance through the `QtSingleApplication` message channel) or as a `QEvent::FileOpen` caught by `UrlSchemeEventFilter` (macOS). Two hosts are handled:
- `kdrive://auth-desktop?...` — OAuth login redirect (see `AppServer::onAuthorizationCodeReceived`).
- `kdrive://open/user/<user id>/drive/<drive id>/file/<node id>` — open an item of a sync identified by the server-side user id, drive id, and node id of the item (see `FileOpeningHandler`; rejected on Linux).

On Linux, the desktop integration (`.desktop`, autostart entry, icons, `xdg-mime`) runs on every start: write it with `Utility::writeFileIfChanged()` and run the desktop commands only after a change. Desktops reload it on every write, and a window shown meanwhile loses its icon.

## IPC Architecture

The GUI sends typed **job requests** to the server over the IPC channel. Each capability is a separate job class.

Platform breakdown:

- **macOS** → XPC (`GuiCommServer extends XPCCommServer`, see `xpccommserver_mac.h`)
- **Windows / Linux** → TLS over TCP socket (`GuiCommServer extends SocketCommServer`, see `socketcommserver.h`)
    - `SocketCommServer` uses `Poco::Net::SecureServerSocket` (TLS 1.2+) with a runtime-generated self-signed RSA
      certificate

```bash
# Find all GUI-facing job classes
rg -n "class .*Job" src/server/comm/guijobs/ -g "*.h"
```

Pattern: `src/server/comm/guijobs/abstractguijob.{h,cpp}` — each job has a `run()` method that performs the operation
and sends a typed response back to the GUI.

## Patterns & Conventions
- **IPC messages** are defined in `src/libcommon/comm.h`. Any new message type must be added there and handled symmetrically in both `src/server/comm/guijobs/guijobfactory.cpp` and the corresponding v4 frontend.
- **VFS plugin** is loaded dynamically at runtime. VFS-related code must guard against the plugin being absent (`if (_vfs)`).
- macOS LiteSync permission checks query Endpoint Security initialization over XPC. Do not read `TCC.db` or require
  Full Disk Access for the Server merely to validate the extension; distinguish an XPC failure from denied approval.
  The permissions job preserves the enabled state on probe failure and reports a separate `liteSyncExtStatus`
  (0 authorized, 1 denied, 2 unavailable), allowing onboarding to retry without requesting activation again.
  The permissions job and AppServer share one status check. Run it on a worker: the system extension listing is synchronous.
  A `Ready` reply can restore the Mac VFS independently of the sync engine. Resume only syncs stopped or deferred
  for LiteSync, after rechecking the owner's login and the sync's persisted pause state.
- **Platform-specific server code** follows the `_mac.mm` / `_win.cpp` / `_linux.cpp` suffix convention (see `src/server/appserver_mac.mm`).
- **Platform macros:** use project-defined `KD_MACOS`, `KD_WINDOWS`, and `KD_LINUX` instead of standard macros such as `__APPLE__`, `_WIN32`, or `__linux__`.
- **Logging:** use `LOG_*` macros with the `server` logger name.
- DO: Add new server-side features as a new `Job` class in `src/server/comm/guijobs/`.
- DON'T: Call sync engine internals directly from IPC handlers. Use the `SyncPal` public API.

## JIT Index Hints

```bash
# Find IPC message definitions
rg -n "enum.*Msg|struct.*Msg" src/libcommon/comm.h

# Find XPC-specific code
rg -ln "xpc" src/server/ -g "*.mm" -g "*.h"

# Find updater logic
rg -n "class.*Updater" src/server/updater/ -g "*.h"

# Find VFS integration points
rg -n "vfs|Vfs|VFS" src/server/ -g "*.h" -l
```

## Common Gotchas

- macOS uses **XPC** exclusively for GUI IPC; Windows/Linux use TLS over TCP sockets. They are separate implementations —
  changes to IPC logic may need to be applied to both `xpccommserver_mac.mm` and `socketcommserver.cpp`.
- The server process starts before the GUI; never assume GUI is alive when handling server-side events.
- VFS mode (LiteSync) changes the file representation on disk; IO operations in VFS mode must go through the VFS plugin
  API, not direct `std::filesystem` calls.

## Pre-PR Checks

```bash
cmake --build build-macos --target kDrive_test_server && ./build-macos/bin/kDrive_test_server
```
