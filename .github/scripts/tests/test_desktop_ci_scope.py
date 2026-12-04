import ast
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

from desktop_ci_scope import select_jobs

FULL_VALIDATION = dict(
    build_windows=True, build_windows_gui=False, build_linux=True, build_linux_gui=True, build_macos=True,
    server_tests=True,
)


class DesktopCIScopeTests(unittest.TestCase):
    def test_selected_build_failures_block_each_platform(self):
        workflow = (Path(__file__).resolve().parents[2] / "workflows/kdrive-desktop-ci.yml").read_text(encoding="utf-8")
        for platform in ("Windows", "Linux", "macOS"):
            build = "MacOS" if platform == "macOS" else platform
            build_section = workflow.split(f"  build-{build}:", 1)[1].split("\n  build-", 1)[0]
            test_section = workflow.split(f"  Test-{platform}:", 1)[1].split("\n  Test-", 1)[0]
            build_needs = re.search(r"    needs: ([^\n]+)", build_section).group(1)
            test_needs = re.search(r"    needs: ([^\n]+)", test_section).group(1)
            self.assertEqual(build_needs, "changes")
            self.assertEqual(test_needs, f"build-{build}")
            self.assertIn("needs.changes.outputs.server_tests", build_section)
            self.assertIn("needs.changes.result != 'success'", build_section)
            self.assertIn("if: ${{ !cancelled() && needs.changes.result != 'success' }}", build_section)
            condition = re.search(r"- name: Check prerequisites\n\s+if: ([^\n]+)", test_section).group(1)

            def fails(build_result, server_tests=""):
                values = {
                    f"needs.build-{build}.result": build_result,
                    f"needs.build-{build}.outputs.server_tests": server_tests,
                }

                def compare(match):
                    left = values[match.group(1)]
                    return str((left == match.group(3)) == (match.group(2) == "=="))

                expression = condition.removeprefix("${{ ").removesuffix(" }}").replace("!cancelled()", "True")
                expression = re.sub(r"(needs\.[\w.-]+) (==|!=) '([^']*)'", compare, expression)
                tree = ast.parse(expression.replace("&&", "and").replace("||", "or"), mode="eval")

                def evaluate(node):
                    if isinstance(node, ast.Constant) and isinstance(node.value, bool):
                        return node.value
                    if isinstance(node, ast.BoolOp) and isinstance(node.op, (ast.And, ast.Or)):
                        values = [evaluate(value) for value in node.values]
                        return all(values) if isinstance(node.op, ast.And) else any(values)
                    raise ValueError(f"Unexpected workflow condition: {ast.dump(node)}")

                return evaluate(tree.body)

            for result in ("failure", "cancelled"):
                with self.subTest(platform=platform, build_result=result):
                    self.assertTrue(fails(result))
            with self.subTest(platform=platform):
                self.assertTrue(fails("success"))
                self.assertTrue(fails("success", ""))
                self.assertFalse(fails("skipped"))
                self.assertFalse(fails("success", "true"))
                self.assertFalse(fails("success", "false"))

    def test_macos_gui_and_swift_tests_need_no_cpp_jobs(self):
        self.assertFalse(any(select_jobs([
            "src/gui4/macOS/kDrive/UI/View.swift",
            "src/gui4/macOS/kDriveTests/ViewTests.swift",
            "src/gui4/macOS/kDrive.xcodeproj/project.pbxproj",
            "src/gui4/macOS/kDrive/Assets.xcassets/icon.png",
        ]).values()))

    def test_macos_cmake_integration_needs_macos_build(self):
        for path in ("src/gui4/macOS/CMakeLists.txt", "src/gui4/macOS/build.cmake"):
            with self.subTest(path=path):
                self.assertEqual(select_jobs([path]), dict(
                    build_windows=False, build_windows_gui=False, build_linux=False, build_linux_gui=False, build_macos=True,
                    server_tests=False,
                ))

    def test_windows_gui_needs_windows_gui_build_only(self):
        self.assertEqual(select_jobs([
            "src/gui4/windows/kDrive client/kDrive client/MainWindow.xaml",
            "src/gui4/macOS/kDrive/UI/View.swift",
        ]), dict(
            build_windows=False, build_windows_gui=True, build_linux=False, build_linux_gui=False, build_macos=False,
            server_tests=False,
        ))

    @unittest.skip("TODO: Re-enable with the Linux GUI4-only route once linux-v4 is merged.")
    def test_linux_gui_needs_linux_gui_build_only(self):
        self.assertEqual(select_jobs([
            "src/gui4/linux/ui/windows/main/home/states/HomeUpToDateState.qml",
            "src/gui4/linux/CMakeLists.txt",
            "src/gui4/macOS/kDrive/UI/View.swift",
        ]), dict(
            build_windows=False, build_windows_gui=False, build_linux=False, build_linux_gui=True, build_macos=False,
            server_tests=False,
        ))

    def test_shared_or_unknown_changes_keep_full_validation(self):
        for path in (
            "src/libcommon/utility/types.h",
            "src/server/appserver.cpp",
            "test/libsyncengine/test.cpp",
            "src/gui4/CMakeLists.txt",
            "src/gui4/linux/main.cpp",  # TODO: Remove once linux-v4 is merged.
            "CMakeLists.txt",
            "version.json",
            "infomaniak-build-tools",
            ".github/workflows/kdrive-desktop-ci.yml",
            ".github/scripts/desktop_ci_scope.py",
            "new-component/file",
        ):
            with self.subTest(path=path):
                self.assertEqual(select_jobs([
                    "src/gui4/windows/kDrive client/kDrive client/MainWindow.xaml", path,
                ]), FULL_VALIDATION)

    def test_complete_diff_includes_renamed_server_path(self):
        with tempfile.TemporaryDirectory() as directory, tempfile.TemporaryDirectory() as artifacts:
            def git(*args):
                return subprocess.check_output(["git", "-C", directory, *args], env={
                    **os.environ,
                    "GIT_AUTHOR_NAME": "CI Test",
                    "GIT_AUTHOR_EMAIL": "ci@example.invalid",
                    "GIT_COMMITTER_NAME": "CI Test",
                    "GIT_COMMITTER_EMAIL": "ci@example.invalid",
                }).decode().strip()

            git("init", "--quiet")
            source = Path(directory, "src/server/shared.cpp")
            source.parent.mkdir(parents=True)
            source.write_text("shared code\n", encoding="utf-8")
            git("add", ".")
            git("commit", "--quiet", "-m", "Initial files")
            base = git("rev-parse", "HEAD")
            target = Path(directory, "src/gui4/macOS/File with spaces.swift")
            target.parent.mkdir(parents=True)
            source.rename(target)
            git("add", "-A")
            git("commit", "--quiet", "-m", "Move server file to GUI")
            # A later commit must not hide earlier server changes.
            Path(directory, "src/gui4/macOS/View.swift").write_text("new GUI\n", encoding="utf-8")
            git("add", ".")
            git("commit", "--quiet", "-m", "Update GUI")
            head = git("rev-parse", "HEAD")
            outputs = subprocess.check_output([
                "python3", str(Path(__file__).resolve().parents[1] / "desktop_ci_scope.py"),
                base, head,
            ], cwd=directory, env={
                **os.environ,
                "GITHUB_OUTPUT": str(Path(artifacts, "outputs")),
                "GITHUB_STEP_SUMMARY": str(Path(artifacts, "summary")),
            }).decode()
            self.assertEqual(
                dict(line.split("=", 1) for line in outputs.splitlines()),
                {name: str(enabled).lower() for name, enabled in FULL_VALIDATION.items()},
            )
            self.assertEqual(Path(artifacts, "outputs").read_text(encoding="utf-8"), outputs)
            target.unlink()
            git("add", "-A")
            git("commit", "--quiet", "-m", "Delete renamed file")
            deleted_paths = git("diff", "--name-only", "--no-renames", f"{base}...HEAD").splitlines()
            self.assertEqual(set(deleted_paths), {"src/server/shared.cpp", "src/gui4/macOS/View.swift"})
            self.assertEqual(select_jobs(deleted_paths), FULL_VALIDATION)


if __name__ == "__main__":
    unittest.main()
