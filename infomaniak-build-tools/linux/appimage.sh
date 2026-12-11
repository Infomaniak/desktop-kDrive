#!/usr/bin/env bash

# Post-build steps of the Linux v4 AppImage, shared by the native and container release builds.

function appimage_extract_debug_symbols() (
    set -eo pipefail
    local bin_dir="$1"
    local dbg_dir="$2"
    shift 2

    for exe in "$@"; do
        env -u LD_LIBRARY_PATH objcopy --only-keep-debug "$bin_dir/$exe" "$dbg_dir/$exe.dbg"
        env -u LD_LIBRARY_PATH objcopy --strip-debug "$bin_dir/$exe"
        env -u LD_LIBRARY_PATH objcopy --add-gnu-debuglink="$dbg_dir/$exe.dbg" "$bin_dir/$exe"
    done
)

function appimage_strip_unneeded_symbols() (
    set -eo pipefail
    local app_dir="$1"
    local file

    while IFS= read -r -d '' file; do
        readelf -h "$file" >/dev/null 2>&1 || continue
        readelf -SW "$file" 2>/dev/null | grep -qE '[[:space:]]\.(z?debug)_|[[:space:]]\.symtab[[:space:]]' || continue
        echo "Stripping unneeded symbols: $file"
        env -u LD_LIBRARY_PATH objcopy --strip-unneeded "$file"
    done < <(find "$app_dir/usr" -type f -print0)
)

function appimage_copy_runtime_dependencies() (
    set -eo pipefail
    local source_lib_dir="$1"
    local app_dir="$2"
    shift 2

    local report
    report="$(LD_LIBRARY_PATH="$source_lib_dir:$app_dir/usr/lib" ldd "$@")"
    if grep -q 'not found' <<<"$report"; then
        echo "Unable to resolve the recovery updater runtime:" >&2
        grep 'not found' <<<"$report" >&2
        exit 1
    fi

    local -a runtime_libraries=()
    mapfile -t runtime_libraries < <(
        awk \
            '$2 == "=>" && $3 ~ /^\// && $3 !~ /^\/lib(64)?\// && $3 !~ /^\/usr\/lib(64)?\// {
                print $3
            }' <<<"$report" | sort -u
    )
    ((${#runtime_libraries[@]} > 0)) || {
        echo "No bundled runtime dependency found for the recovery updater" >&2
        exit 1
    }

    local library
    local library_dir
    local library_name
    local stem
    for library in "${runtime_libraries[@]}"; do
        library_dir="${library%/*}"
        library_name="${library##*/}"
        stem="${library_name%%.so*}.so"
        find "$library_dir" -maxdepth 1 \( -type f -o -type l \) -name "$stem*" \
            -exec cp -P -t "$app_dir/usr/lib" -- {} +
    done

    report="$(LD_LIBRARY_PATH="$app_dir/usr/lib" ldd "$@")"
    if grep -qE 'not found|/\.conan2/|=> /usr/local/lib' <<<"$report"; then
        echo "Recovery updater runtime is not self-contained:" >&2
        grep -E 'not found|/\.conan2/|=> /usr/local/lib' <<<"$report" >&2
        exit 1
    fi
)

function appimage_prepare_recovery_updater_appdir() (
    set -eo pipefail
    local main_app_dir="$1"
    local updater_app_dir="$2"
    local updater_icon="$3"
    local updater_bin="$main_app_dir/usr/bin/kDriveRecoveryUpdater"

    if [[ -z "$updater_app_dir" || "$updater_app_dir" == "/" ]]; then
        echo "Unsafe recovery updater AppDir: '$updater_app_dir'" >&2
        exit 1
    fi

    rm -rf "$updater_app_dir"
    mkdir -p \
        "$updater_app_dir/usr/bin" \
        "$updater_app_dir/usr/lib" \
        "$updater_app_dir/usr/plugins/platforms" \
        "$updater_app_dir/usr/plugins/wayland-graphics-integration-client" \
        "$updater_app_dir/usr/plugins/wayland-shell-integration"

    cp "$updater_bin" "$updater_app_dir/usr/bin/kDriveRecoveryUpdater"
    cp "$main_app_dir/usr/bin/qt.conf" "$updater_app_dir/usr/bin/qt.conf"

    local plugin
    local -a plugins=(
        usr/plugins/platforms/libqxcb.so
        usr/plugins/platforms/libqwayland.so
        usr/plugins/wayland-graphics-integration-client/libqt-plugin-wayland-egl.so
        usr/plugins/wayland-shell-integration/libxdg-shell.so
    )
    for plugin in "${plugins[@]}"; do
        cp -P "$main_app_dir/$plugin" "$updater_app_dir/${plugin%/*}/"
    done

    cp "$updater_icon" "$updater_app_dir/kDriveRecoveryUpdater.png"
    cat > "$updater_app_dir/kDriveRecoveryUpdater.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=kDriveRecoveryUpdater
Exec=kDriveRecoveryUpdater
Icon=kDriveRecoveryUpdater
Categories=Utility;
EOF

    local -a runtime_files=("$updater_app_dir/usr/bin/kDriveRecoveryUpdater")
    for plugin in "${plugins[@]}"; do
        runtime_files+=("$updater_app_dir/$plugin")
    done
    appimage_copy_runtime_dependencies "$main_app_dir/usr/lib" "$updater_app_dir" "${runtime_files[@]}"
)

function appimage_check_recovery_updater_appdir() (
    set -eo pipefail
    local app_dir="$1"
    local -a required=(
        usr/bin/kDriveRecoveryUpdater
        usr/bin/qt.conf
        usr/plugins/platforms/libqxcb.so
        usr/plugins/platforms/libqwayland.so
        usr/plugins/wayland-graphics-integration-client/libqt-plugin-wayland-egl.so
        usr/plugins/wayland-shell-integration/libxdg-shell.so
        kDriveRecoveryUpdater.desktop
        kDriveRecoveryUpdater.png
    )
    local failures=0
    local path

    for path in "${required[@]}"; do
        [[ -e "$app_dir/$path" ]] || {
            echo "Missing from recovery updater AppDir: $path" >&2
            failures=1
        }
    done

    if [[ -f "$app_dir/usr/bin/qt.conf" ]] && ! grep -qx 'Prefix = ..' "$app_dir/usr/bin/qt.conf"; then
        echo "Unexpected recovery updater qt.conf content" >&2
        failures=1
    fi

    local -a runtime_files=()
    [[ -f "$app_dir/usr/bin/kDriveRecoveryUpdater" ]] && \
        runtime_files+=("$app_dir/usr/bin/kDriveRecoveryUpdater")
    while IFS= read -r -d '' path; do
        runtime_files+=("$path")
    done < <(find "$app_dir/usr/plugins" -type f -name '*.so*' -print0 2>/dev/null)

    if ((${#runtime_files[@]} > 0)); then
        local report
        report="$(LD_LIBRARY_PATH="$app_dir/usr/lib" ldd "${runtime_files[@]}" 2>/dev/null || true)"
        if grep -qE 'not found|/\.conan2/|=> /usr/local/lib|=> /(usr/)?lib[^ ]*/libQt6' <<<"$report"; then
            echo "Recovery updater runtime is incomplete:" >&2
            grep -E 'not found|/\.conan2/|=> /usr/local/lib|=> /(usr/)?lib[^ ]*/libQt6' <<<"$report" >&2
            failures=1
        fi
    fi

    exit "$failures"
)

function check_main_appdir_updater_separation() (
    set -eo pipefail
    local app_dir="$1"
    local failures=0

    if [[ -e "$app_dir/usr/bin/kDriveRecoveryUpdater" ]]; then
        echo "Recovery updater binary must not be present in the main AppDir" >&2
        failures=1
    fi

    local updater_appimage
    while IFS= read -r -d '' updater_appimage; do
        echo "Recovery updater AppImage must not be present in the main AppDir: $updater_appimage" >&2
        failures=1
    done < <(find "$app_dir" -type f -name 'kDriveRecoveryUpdater*.AppImage' -print0)

    exit "$failures"
)

function appimage_create_linuxdeploy_resolver() (
    set -eo pipefail
    local app_dir="$1"
    local resolver_dir
    resolver_dir="$(mktemp -d)"

    local library
    local library_name
    while IFS= read -r -d '' library; do
        library_name="${library##*/}"
        case "$library_name" in
            libc.so*|libgcc_s.so*|libjpeg.so*|libm.so*|libpng*.so*|libstdc++.so*|libz.so*) continue ;;
        esac
        ln -sfn "$(readlink -f "$library")" "$resolver_dir/$library_name"
    done < <(find "$app_dir/usr/lib" -maxdepth 1 \( -type f -o -type l \) -print0)

    printf '%s\n' "$resolver_dir"
)

function appimage_prepare_appdir() (
    set -eo pipefail
    if [[ -z "$1" || "$1" == "/" ]]; then
        echo "Unsafe AppDir: '$1'" >&2
        exit 1
    fi
    cd "$1"

    # The recovery updater is packaged separately from the main AppImage.
    rm -f usr/bin/kDriveRecoveryUpdater

    # Remove development files installed by submodules such as keychain.
    rm -rf usr/include usr/lib/cmake usr/lib/pkgconfig etc
    rm -f usr/lib/*.a

    # Qt deploys every Quick Controls style, but the client only loads Fusion and its Basic fallback.
    local style
    for style in FluentWinUI3 Imagine Material Universal; do
        rm -rf "usr/qml/QtQuick/Controls/$style"
        rm -f usr/lib/libQt6QuickControls2"$style".so* usr/lib/libQt6QuickControls2"$style"StyleImpl.so*
    done

    # Plugins only used without a display server, inside Qt-based compositors or by embedded Wayland shells.
    rm -rf usr/plugins/generic
    rm -f usr/plugins/wayland-graphics-integration-client/*-server.so
    rm -f usr/plugins/wayland-shell-integration/{libfullscreen-shell-v1,libivi-shell,libqt-shell}.so

    local triplet
    triplet="$(uname -m)-linux-gnu"
    if [[ -d "usr/lib/$triplet" && -n "$(ls -A "usr/lib/$triplet")" ]]; then
        echo "Unexpected multiarch library directory 'usr/lib/$triplet'" >&2
        exit 1
    fi

    # Keep the GLib runtime coherent. linuxdeploy's exclusion rules may leave libglib on the host while deploying GIO,
    # GObject and GModule from the build system. Mixing those releases corrupts GLib callbacks at runtime.
    cp -P /usr/lib/"$triplet"/lib{glib-2.0,gio-2.0,gobject-2.0,gmodule-2.0,ffi}.so.* usr/lib/

    # AppClientLinux points GIO_MODULE_DIR here while running from an AppImage.
    mkdir -p usr/lib/gio/modules
    if compgen -G "/usr/lib/$triplet/gio/modules/*.so" >/dev/null; then
        cp -P "/usr/lib/$triplet/gio/modules/"*.so usr/lib/gio/modules/
    fi

    local icon_name
    icon_name="$(sed -n 's/^Icon=//p' usr/share/applications/kDrive.desktop)"
    if [[ -z "$icon_name" || "$icon_name" == */* || "$icon_name" == *$'\n'* ]]; then
        echo "Invalid application icon in kDrive.desktop: '$icon_name'" >&2
        exit 1
    fi
    local icon_path="usr/share/icons/hicolor/256x256/apps/$icon_name.png"
    [[ -f "$icon_path" ]] || {
        echo "Missing desktop application icon: $icon_path" >&2
        exit 1
    }
    ln -sfn "$icon_path" "$icon_name.png"
    ln -sfn "$icon_name.png" .DirIcon
)

function appimage_check_appdir() (
    set -eo pipefail
    cd "$1"

    local icon_name
    icon_name="$(sed -n 's/^Icon=//p' usr/share/applications/kDrive.desktop)"
    local -a required=(
        usr/bin/{kDrive,kdrive_qml,crashpad_handler,qt.conf,sync-exclude.lst,sync-folder-rules.csv,openssl.cnf}
        usr/lib/{libQt6Core.so.6,libQt6Quick.so.6,libQt6WaylandClient.so.6,libsentry.so,libssl.so.3,libcrypto.so.3}
        usr/lib/{libglib-2.0.so.0,libgio-2.0.so.0,libgobject-2.0.so.0,libgmodule-2.0.so.0,libffi.so.8}
        usr/plugins/platforms/{libqxcb.so,libqwayland.so}
        usr/plugins/platforminputcontexts/{libcomposeplatforminputcontextplugin.so,libibusplatforminputcontextplugin.so}
        usr/plugins/wayland-graphics-integration-client/libqt-plugin-wayland-egl.so
        usr/plugins/wayland-shell-integration/libxdg-shell.so
        usr/plugins/xcbglintegrations/libqxcb-glx-integration.so
        usr/plugins/tls/libqopensslbackend.so
        usr/plugins/imageformats/libqsvg.so
        usr/plugins/iconengines/libqsvgicon.so
        usr/plugins/networkinformation/libqnetworkmanager.so
        usr/plugins/platformthemes/libqxdgdesktopportal.so
        usr/qml/QtQuick/{Dialogs,VectorImage}/qmldir
        usr/qml/QtQuick/Controls/{Fusion,Basic}/qmldir
        usr/qml/Qt/labs/lottieqt/VectorImageHelpers/qmldir
        usr/translations/qt_fr.qm
        usr/share/kDrive_server/i18n/client_fr.qm
        usr/share/applications/kDrive.desktop
        "usr/share/icons/hicolor/256x256/apps/$icon_name.png"
        "$icon_name.png"
        .DirIcon
    )
    local -a forbidden=(
        usr/bin/kDriveRecoveryUpdater
        usr/plugins/platformthemes/libqgtk3.so
        usr/plugins/qmltooling
        usr/plugins/sqldrivers
        usr/qml/QtQuick/Controls/{FluentWinUI3,Imagine,Material,Universal}
        usr/plugins/generic
        kDriveRecoveryUpdater*.AppImage
    )
    local missing=0
    local path

    for path in "${required[@]}"; do
        [[ -e "$path" ]] || {
            echo "Missing from AppDir: $path" >&2
            missing=1
        }
    done

    for path in "${forbidden[@]}"; do
        [[ ! -e "$path" ]] || {
            echo "Unexpected in AppDir: $path" >&2
            missing=1
        }
    done

    grep -qx 'Prefix = ..' usr/bin/qt.conf || {
        echo "Unexpected qt.conf content" >&2
        missing=1
    }
    cmp -s .DirIcon "usr/share/icons/hicolor/256x256/apps/$icon_name.png" || {
        echo ".DirIcon does not match the installed desktop application icon" >&2
        missing=1
    }
    exit "$missing"
)

function appimage_linuxdeploy_deploy() (
    set -eo pipefail
    local app_dir="$1"
    local linuxdeploy_help
    linuxdeploy_help="$(env -u LD_LIBRARY_PATH linuxdeploy --help 2>&1 || true)"
    grep -q -- '--deploy-deps-only' <<<"$linuxdeploy_help" || {
        echo "linuxdeploy does not support --deploy-deps-only" >&2
        exit 1
    }

    local -a deps_only=()
    local dir
    while IFS= read -r dir; do
        # The platform theme deliberately uses the host portal stack.
        [[ "$dir" == "$app_dir/usr/plugins/platformthemes" ]] && continue
        deps_only+=(--deploy-deps-only "$dir")
    done < <(find "$app_dir/usr/plugins" "$app_dir/usr/qml" "$app_dir/usr/lib/gio/modules" \
        -type f -name '*.so*' -printf '%h\n' | sort -u)

    local resolver_dir
    resolver_dir="$(appimage_create_linuxdeploy_resolver "$app_dir")"
    trap 'rm -rf "$resolver_dir"' EXIT

    # Keep linuxdeploy itself on the host libpng/libz while exposing the other
    # bundled libraries to its dependency resolver.
    LD_LIBRARY_PATH="$resolver_dir" NO_STRIP=1 linuxdeploy --appdir "$app_dir" \
        -e "$app_dir/usr/bin/kDrive" \
        -d "$app_dir/usr/share/applications/kDrive.desktop" \
        "${deps_only[@]}" -v1
)

function appimage_linuxdeploy_recovery_updater() (
    set -eo pipefail
    local app_dir="$1"
    local linuxdeploy_help
    linuxdeploy_help="$(env -u LD_LIBRARY_PATH linuxdeploy --help 2>&1 || true)"
    grep -q -- '--deploy-deps-only' <<<"$linuxdeploy_help" || {
        echo "linuxdeploy does not support --deploy-deps-only" >&2
        exit 1
    }

    # Keep linuxdeploy itself on the host libpng/libz while exposing the other
    # bundled libraries to its dependency resolver. Loading the AppDir's libpng
    # or libz into linuxdeploy makes the ARM64 build crash.
    local resolver_dir
    resolver_dir="$(appimage_create_linuxdeploy_resolver "$app_dir")"
    trap 'rm -rf "$resolver_dir"' EXIT

    local -a runtime_files=("$app_dir/usr/bin/kDriveRecoveryUpdater")
    local -a deps_only=()
    local dir
    while IFS= read -r dir; do
        deps_only+=(--deploy-deps-only "$dir")
    done < <(find "$app_dir/usr/plugins" -type f -name '*.so*' -printf '%h\n' | sort -u)

    local file
    while IFS= read -r -d '' file; do
        runtime_files+=("$file")
    done < <(find "$app_dir/usr/plugins" -type f -name '*.so*' -print0)

    local report
    report="$(LD_LIBRARY_PATH="$resolver_dir" ldd "${runtime_files[@]}")"
    if grep -q 'not found' <<<"$report"; then
        echo "linuxdeploy cannot resolve the prepared recovery updater runtime:" >&2
        grep 'not found' <<<"$report" >&2
        exit 1
    fi

    # The Qt plugin deploys every available plugin, including optional SQL drivers.
    # Deploy only the recovery updater and the explicitly staged plugin directories.
    LD_LIBRARY_PATH="$resolver_dir" NO_STRIP=1 linuxdeploy --appdir "$app_dir" \
        -e "$app_dir/usr/bin/kDriveRecoveryUpdater" \
        -d "$app_dir/kDriveRecoveryUpdater.desktop" \
        -i "$app_dir/kDriveRecoveryUpdater.png" \
        "${deps_only[@]}" -v1
)

function appimage_verify_bundle() (
    set -eo pipefail
    export LC_ALL=C # avoid 'Shared library: ' to be translated
    local app_dir="$1"
    local failures=0
    local glibc_floor=""
    local glibcxx_floor=""
    local file
    local verify_bundled_glib=0

    # Oldest supported system: Ubuntu 22.04 on amd64, Ubuntu 24.04 on arm64.
    local glibc_ceiling="GLIBC_2.35"
    local glibcxx_ceiling="GLIBCXX_3.4.30"
    if [[ "$(uname -m)" == "aarch64" ]]; then
        glibc_ceiling="GLIBC_2.39"
        glibcxx_ceiling="GLIBCXX_3.4.33"
    fi

    # Libraries the bundle may take from the host: glibc, the GCC runtime, libraries of priority "required" on
    # Ubuntu, and graphics, display or desktop session libraries that must match the host and come with any desktop.
    local -a host_libraries=(
        ld-linux-x86-64.so.2 ld-linux-aarch64.so.1 libc.so.6 libm.so.6 libdl.so.2 libpthread.so.0 libresolv.so.2
        libstdc++.so.6 libgcc_s.so.1 libgmp.so.10 libgpg-error.so.0 libcom_err.so.2 libuuid.so.1
        libGL.so.1 libEGL.so.1 libX11.so.6 libX11-xcb.so.1 libxcb.so.1 libwayland-client.so.0 libfontconfig.so.1
        libfreetype.so.6 libglib-2.0.so.0 libSM.so.6 libICE.so.6
    )
    local allowed_libraries
    allowed_libraries="$(printf '%s\n' "${host_libraries[@]}"
        find "$app_dir/usr" \( -type f -o -type l \) -name '*.so*' -printf '%f\n')"

    if compgen -G "$app_dir/usr/lib/libglib-2.0.so*" >/dev/null ||
        compgen -G "$app_dir/usr/lib/libgio-2.0.so*" >/dev/null ||
        compgen -G "$app_dir/usr/lib/libgobject-2.0.so*" >/dev/null ||
        compgen -G "$app_dir/usr/lib/libgmodule-2.0.so*" >/dev/null; then
        verify_bundled_glib=1
    fi

    while IFS= read -r -d '' file; do
        readelf -h "$file" >/dev/null 2>&1 || continue

        if readelf -d "$file" | sed -n 's/.*R\(UN\)\{0,1\}PATH.*\[\(.*\)\]/\2/p' | tr ':' '\n' | grep -q '^/'; then
            echo "Absolute RUNPATH: $file" >&2
            failures=1
        fi
        if readelf -d "$file" | grep -q 'Shared library: \[libOpenGL\.so\.0\]'; then
            echo "Unsupported host dependency on libOpenGL.so.0: $file" >&2
            failures=1
        fi

        local host_needed
        host_needed="$(readelf -d "$file" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' |
            grep -vxF -f <(printf '%s\n' "$allowed_libraries") || true)"
        if [[ -n "$host_needed" ]]; then
            echo "Library neither bundled nor allowed from the host: $file" >&2
            echo "$host_needed" >&2
            failures=1
        fi

        local report
        report="$(env -u LD_LIBRARY_PATH ldd "$file" 2>/dev/null || true)"
        if grep -q 'not found' <<<"$report"; then
            echo "Unresolved dependency: $file" >&2
            grep 'not found' <<<"$report" >&2
            failures=1
        fi
        if grep -qE '\.conan2/|=> /(usr/)?lib[^ ]*/libQt6' <<<"$report"; then
            echo "Library resolved outside the AppDir: $file" >&2
            grep -E '\.conan2/|=> /(usr/)?lib[^ ]*/libQt6' <<<"$report" >&2
            failures=1
        fi
        if ((verify_bundled_glib)) &&
            grep -qE '=> /(usr/)?lib[^ ]*/lib(glib-2\.0|gio-2\.0|gobject-2\.0|gmodule-2\.0)\.so' <<<"$report"; then
            echo "GLib runtime resolved outside the AppDir: $file" >&2
            grep -E '=> /(usr/)?lib[^ ]*/lib(glib-2\.0|gio-2\.0|gobject-2\.0|gmodule-2\.0)\.so' <<<"$report" >&2
            failures=1
        fi

        local symbol_versions
        local file_glibc
        local file_glibcxx
        symbol_versions="$(objdump -T "$file" 2>/dev/null || true)"
        file_glibc="$(grep -oE 'GLIBC_[0-9.]+' <<<"$symbol_versions" | sort -V | tail -1 || true)"
        file_glibcxx="$(grep -oE 'GLIBCXX_[0-9.]+' <<<"$symbol_versions" | sort -V | tail -1 || true)"
        if [[ -n "$file_glibc" && "$(printf '%s\n%s\n' "$file_glibc" "$glibc_ceiling" | sort -V | tail -1)" != "$glibc_ceiling" ]]; then
            echo "Requires $file_glibc, above the supported $glibc_ceiling: $file" >&2
            failures=1
        fi
        if [[ -n "$file_glibcxx" && "$(printf '%s\n%s\n' "$file_glibcxx" "$glibcxx_ceiling" | sort -V | tail -1)" != "$glibcxx_ceiling" ]]; then
            echo "Requires $file_glibcxx, above the supported $glibcxx_ceiling: $file" >&2
            failures=1
        fi
        glibc_floor="$(printf '%s\n%s\n' "$glibc_floor" "$file_glibc" | sort -V | tail -1)"
        glibcxx_floor="$(printf '%s\n%s\n' "$glibcxx_floor" "$file_glibcxx" | sort -V | tail -1)"
    done < <(find "$app_dir/usr" -type f -print0)

    echo "Bundle floor: ${glibc_floor:-none} / ${glibcxx_floor:-none} (supported: $glibc_ceiling / $glibcxx_ceiling)"
    exit "$failures"
)

function appimage_collect_licenses() (
    set -eo pipefail
    local app_dir="$1"
    local conan_folder="$2"
    local src_dir="$3"

    local manifest
    manifest="$(find "$conan_folder" -name 'kdrive_third_party.json' -print -quit 2>/dev/null)"
    [[ -f "$manifest" ]] || {
        echo "Conan third-party manifest not found under '$conan_folder'" >&2
        exit 1
    }

    # Ships usr/share/doc/kDrive and fails when a bundled file has no known origin or license.
    env -u LD_LIBRARY_PATH python3 "$src_dir/infomaniak-build-tools/linux/appimage_licenses.py" \
        --app-dir "$app_dir" --manifest "$manifest" --source-dir "$src_dir"
)

function appimage_package() (
    set -eo pipefail
    env -u LD_LIBRARY_PATH linuxdeploy --list-plugins 2>&1 | grep -qw appimage || {
        echo "linuxdeploy-plugin-appimage is not available" >&2
        exit 1
    }

    env -u LD_LIBRARY_PATH NO_STRIP=1 linuxdeploy --appdir "$1" --output appimage -v1
)

# linuxdeploy downloads the AppImage runtime: fails when it is not the one the shipped notices describe.
function appimage_check_runtime() (
    set -eo pipefail
    local appimage="$1"
    local src_dir="$2"

    env -u LD_LIBRARY_PATH python3 "$src_dir/infomaniak-build-tools/linux/appimage_licenses.py" \
        --check-runtime "$appimage"
)
