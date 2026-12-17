from os.path import join as pjoin
import os
import shlex

import shutil

from conan import ConanFile
from conan.errors import ConanInvalidConfiguration
from conan.tools.cmake import CMake, CMakeToolchain, CMakeDeps
from conan.tools.files import copy
from conan.tools.scm import Git

required_conan_version = ">=2"


class SentryNativeConan(ConanFile):
    name = "sentry"
    description = (
        "The Sentry Native SDK is an error and crash reporting client for native "
        "applications, optimized for C and C++. Sentry allows to add tags, "
        "breadcrumbs and arbitrary custom context to enrich error reports."
    )
    license = "MIT"
    topics = ("crashpad", "error-reporting", "crash-reporting")

    package_type = "library"
    settings = "os", "arch", "compiler", "build_type"

    options = {
        "shared": [True, False],
    }
    default_options = {"shared": True}

    def validate(self):
        if self.settings.os not in ("Macos", "Linux", "Windows"):
            raise ConanInvalidConfiguration(
                f"This recipe does not support yet {self.settings.os}."
            )
        if self.settings.os == "Linux" and str(self.settings.compiler) not in ("gcc", "clang"):
            raise ConanInvalidConfiguration(
                "On Linux, this recipe requires GCC or Clang because the Sentry/Crashpad build uses GCC/Clang-specific preprocessor extensions such as #include_next."
            )

    def requirements(self):
        if self.settings.os == "Linux":
            # zlib is required explicitly because Crashpad uses it for compression
            self.requires("zlib/[>=1.2.11 <2]", options={"shared": True})
            # Transport of the events. crashpad_handler does not link it: it loads the host libcurl.so.4 at runtime.
            # No CA bundle or path is built in: the one of the build machine is distribution specific (Debian path on
            # Ubuntu, missing on openSUSE or Fedora). libcurl falls back to the OpenSSL default paths, like the HTTPS
            # requests of the server.
            # The threaded resolver provides the AsynchDNS feature that the Sentry curl transport requires.
            self.requires("libcurl/8.24.0", options={
                "shared": False,
                "with_ca_bundle": False,
                "with_ca_path": False,
                "with_ca_fallback": True,
                "with_threaded_resolver": True,
                # Sentry and crashpad_handler only send HTTPS requests, possibly through a proxy.
                "with_dict": False,
                "with_file": False,
                "with_ftp": False,
                "with_gopher": False,
                "with_imap": False,
                "with_mqtt": False,
                "with_pop3": False,
                "with_rtsp": False,
                "with_smtp": False,
                "with_telnet": False,
                "with_tftp": False,
                "with_websockets": False,
            })

    def source(self):
        git = Git(self)
        git.clone(url="https://github.com/getsentry/sentry-native.git", target=".", hide_url=False,
                  args=["-b", str(self.version), "--recurse-submodules"])

    def _cache_variables(self):
        cache_variables = {
            "SENTRY_BACKEND": "crashpad",
            "SENTRY_BUILD_TESTS": "OFF",
            "SENTRY_BUILD_EXAMPLES": "OFF",
            "SENTRY_BUILD_SHARED_LIBS": "ON" if self.options.shared else "OFF",
        }
        if self.settings.os == "Linux":
            cache_variables["SENTRY_TRANSPORT"] = "curl"
        return cache_variables

    def generate(self):
        tc = CMakeToolchain(self)
        for key, value in self._cache_variables().items():
            tc.cache_variables[key] = value
        tc.generate()

        # Generate CMakeDeps to allow Sentry's CMake to find libcurl and zlib
        deps = CMakeDeps(self)
        deps.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure(variables=self._cache_variables())
        cmake.build(target="sentry")

    def package(self):
        copy(self, "LICENSE*", src=self.source_folder, dst=pjoin(self.package_folder, "licenses"))
        if self.settings.os == "Linux":
            # libunwind is vendored and statically linked into libsentry on Linux
            copy(self, "COPYING", src=pjoin(self.source_folder, "vendor", "libunwind"),
                 dst=pjoin(self.package_folder, "licenses", "libunwind"))
            # Crashpad and its third-party code are shipped in the AppImage (crashpad_handler)
            crashpad_folder = pjoin(self.source_folder, "external", "crashpad")
            copy(self, "LICENSE", src=crashpad_folder, dst=pjoin(self.package_folder, "licenses", "crashpad"))
            # The pattern applies to the path relative to third_party: the notices are in subfolders.
            copy(self, "*/LICENSE*", src=pjoin(crashpad_folder, "third_party"),
                 dst=pjoin(self.package_folder, "licenses", "crashpad", "third_party"))
        cmake = CMake(self)
        cmake.install()
        if self.settings.os == "Macos":
            dsym_path = os.path.join(self.package_folder, "lib", "libsentry.dylib.dSYM")
            if os.path.exists(dsym_path):
                shutil.rmtree(dsym_path)

        # On Linux, DWARF debug info is embedded directly in the ELF binary by default,
        # bloating crashpad_handler to ~21 MB. Symbols are not needed at runtime: minidumps
        # are symbolicated server-side using the main app's debug files.
        if self.settings.os == "Linux":
            crashpad_handler_path = os.path.join(self.package_folder, "bin", "crashpad_handler")
            if os.path.exists(crashpad_handler_path):
                strip_path = shutil.which("strip")
                if strip_path:
                    self.run(f"{shlex.quote(strip_path)} --strip-all {shlex.quote(crashpad_handler_path)}")
                else:
                    self.output.warning("strip not found; crashpad_handler debug symbols were not removed")

        # Remove auto-generated CMake config files (we use Conan's generated ones)
        cmake_dir = os.path.join(self.package_folder, "lib", "cmake", "sentry")
        shutil.rmtree(cmake_dir, ignore_errors=True)

        # Generate CMake module for crashpad_handler executable
        cmake_dir = os.path.join(self.package_folder, "lib", "cmake", "sentry")
        os.makedirs(cmake_dir, exist_ok=True)

        crashpad_handler_name = "crashpad_handler.exe" if self.settings.os == "Windows" else "crashpad_handler"
        crashpad_cmake_module = f'''# Generated by Conan for crashpad_handler executable

if (NOT TARGET sentry_crashpad::crashpad_handler)
    add_executable(sentry_crashpad::crashpad_handler IMPORTED)

    get_filename_component(_SENTRY_PKG_ROOT "${{CMAKE_CURRENT_LIST_DIR}}/../../.." ABSOLUTE)

    set_target_properties(sentry_crashpad::crashpad_handler PROPERTIES
        IMPORTED_LOCATION "${{_SENTRY_PKG_ROOT}}/bin/{crashpad_handler_name}"
        IMPORTED_LOCATION_RELEASE "${{_SENTRY_PKG_ROOT}}/bin/{crashpad_handler_name}"
        IMPORTED_LOCATION_DEBUG "${{_SENTRY_PKG_ROOT}}/bin/{crashpad_handler_name}"
        IMPORTED_LOCATION_RELWITHDEBINFO "${{_SENTRY_PKG_ROOT}}/bin/{crashpad_handler_name}"
    )

    unset(_SENTRY_PKG_ROOT)
endif()
'''
        with open(os.path.join(cmake_dir, "sentry-crashpad-handler.cmake"), "w") as f:
            f.write(crashpad_cmake_module)

    def package_info(self):
        self.cpp_info.set_property("cmake_file_name", "sentry")
        self.cpp_info.set_property("cmake_find_mode", "both")

        self.cpp_info.set_property("cmake_build_modules", [pjoin(self.package_folder, "lib", "cmake", "sentry",
                                                                 "sentry-crashpad-handler.cmake")])

        comp_sentry = self.cpp_info.components["sentry"]
        comp_sentry.set_property("cmake_target_name", "sentry::sentry")
        comp_sentry.libs = ["sentry"]

        # Linux-specific configuration
        if self.settings.os == "Linux":
            comp_sentry.exelinkflags = ["-Wl,-E,--build-id=sha1"]
            comp_sentry.sharedlinkflags = ["-Wl,-E,--build-id=sha1"]
            comp_sentry.system_libs = ["pthread", "dl"]

            comp_sentry.requires = ["zlib::zlib", "libcurl::curl"]
        else:
            comp_sentry.requires = []

        if self.settings.os == "Windows":
            comp_sentry.system_libs = ["dbghelp", "shlwapi", "version", "winhttp"]

        if self.settings.os == "Macos":
            comp_sentry.frameworks = ["CoreGraphics", "CoreText"]

        if not self.options.shared:
            comp_sentry.defines = ["SENTRY_BUILD_STATIC"]

        comp_crashpad = self.cpp_info.components["crashpad_handler"]
        comp_crashpad.bindirs = ["bin"]
        comp_crashpad.libs = []  # No libraries, it's an executable
