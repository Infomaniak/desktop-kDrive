#!/usr/bin/env python3
"""Select desktop CI jobs from the complete PR diff, defaulting to full validation."""

import argparse
import os
from pathlib import PurePosixPath
import subprocess


def select_jobs(paths):
    jobs = dict(
        build_windows=False, build_windows_gui=False, build_linux=False, build_linux_gui=False, build_macos=False,
        server_tests=False,
    )
    for path in paths:
        if path.startswith("src/gui4/macOS/"):
            # Xcode validates the GUI separately; CMake integration still needs a desktop build.
            if PurePosixPath(path).name == "CMakeLists.txt" or path.endswith(".cmake"):
                jobs["build_macos"] = True
        elif path.startswith("src/gui4/windows/"):
            # The Windows C++ build compiles the legacy GUI; the WinUI client has its own .NET build.
            jobs["build_windows_gui"] = True
        # TODO: Re-enable once linux-v4 is merged: develop's Linux CMake graph does not define kdrive_qml yet.
        # elif path.startswith("src/gui4/linux/"):
        #     # The GUI only links libcommon, so neither the server nor the server tests are needed.
        #     jobs["build_linux_gui"] = True
        else:
            # Shared code, tests, build tooling and unknown paths must not lose coverage.
            jobs = dict.fromkeys(jobs, True)
            break
    if jobs["build_windows"]:
        # build-Windows will build the WinUI client once the legacy GUI is removed; never run both.
        jobs["build_windows_gui"] = False
    return jobs


def changed_paths(base, head):
    changed = subprocess.check_output(
        ["git", "diff", "--name-only", "--no-renames", "-z", f"{base}...{head}", "--"]
    )
    return [os.fsdecode(path) for path in changed.split(b"\0") if path]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base")
    parser.add_argument("head")
    args = parser.parse_args()
    jobs = select_jobs(changed_paths(args.base, args.head))

    outputs = "".join(f"{name}={str(enabled).lower()}\n" for name, enabled in jobs.items())
    print(outputs, end="")
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
        output.write(outputs)
    with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as summary:
        summary.write("## Desktop CI scope\n\n| Jobs | Run |\n| --- | --- |\n")
        for name, enabled in jobs.items():
            summary.write(f"| {name} | {'yes' if enabled else 'no'} |\n")
        summary.write("\nThe macOS GUI is validated separately by `macos-redesign.yml`.\n")


if __name__ == "__main__":
    main()
