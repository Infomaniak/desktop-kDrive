import hashlib
import io
import json
import os
import shutil
import subprocess
from unittest.mock import Mock

import pytest
import yaml

import winget_maintenance as winget


@pytest.mark.skipif(os.name == "nt" or not shutil.which("gpg"), reason="requires the Linux workflow signing tools")
def test_signed_commit_uses_bot_identity_and_preserves_parent(tmp_path):
    env = os.environ.copy()
    keyring = tmp_path / "test-keyring"
    keyring.mkdir(mode=0o700)
    identity = "Winget Test Bot <winget@example.test>"
    gpg = ["gpg", "--homedir", str(keyring), "--batch", "--pinentry-mode", "loopback", "--passphrase", "test-passphrase"]
    subprocess.run([*gpg, "--quick-generate-key", identity, "ed25519", "sign", "1d"], check=True)
    private_key = subprocess.check_output([*gpg, "--armor", "--export-secret-keys"], text=True)
    repo = tmp_path / "repo"
    repo.mkdir()
    winget.git(repo, env, "init", "--quiet")
    (repo / "old.yaml").write_text("old\n", encoding="utf-8")
    winget.git(repo, env, "add", "old.yaml")
    winget.git(repo, env, "-c", "user.name=Test", "-c", "user.email=test@example.test",
               "commit", "--no-gpg-sign", "-m", "Published manifest")
    parent = winget.git(repo, env, "rev-parse", "HEAD")

    commit = winget.signed_commit(repo, env, parent, "Update package", {"new.yaml": "new\n"}, ["old.yaml"],
                                  private_key, "test-passphrase")
    inspection_env = env | {"GNUPGHOME": str(keyring)}
    winget.git(repo, inspection_env, "-c", "gpg.program=gpg", "verify-commit", commit)
    assert winget.git(repo, env, "show", "-s", "--format=%P%n%an <%ae>%n%cn <%ce>", commit).splitlines() == [
        parent, identity, identity,
    ]
    assert winget.git(repo, env, "ls-tree", "--name-only", commit) == "new.yaml"
    assert winget.git(repo, env, "show", f"{commit}:new.yaml") == "new"


@pytest.mark.parametrize(("explicit", "target", "pending", "expected"), [
    (False, "4.0.9.9", "4.0.11.0", False),  # published 4.0.10.0, compare numerically
    (False, "4.0.11.0", "4.0.12.0", False),  # newer pending PR
    (False, "4.0.11.0", "4.0.10.1", True),
    (True, "4.0.11", "4.0.11.0", False),  # same version with trailing zero
    (True, "4.0.9.9", "4.0.11.0", True),  # explicitly requested unlisted version
])
def test_candidate_checks_published_and_pending_versions(monkeypatch, explicit, target, pending, expected):
    publisher = winget.Maintainer("Vendor.Application", "publisher/winget-pkgs")
    monkeypatch.setattr(publisher, "catalog", lambda: ("base", ["4.0.10.0"]))
    monkeypatch.setattr(publisher, "pending", lambda _: [({"html_url": "https://example.test/pr"}, [], {pending})])
    assert bool(publisher.candidate(winget.Release(target, ""), [], explicit)) is expected


def test_render_preserves_installer_options_and_updates_display_version():
    installer = """
PackageIdentifier: Vendor.Application
PackageVersion: 4.0.3.8
InstallerType: nullsoft
InstallerSwitches:
  Silent: /S /launch
Installers:
- Architecture: x64
  InstallerUrl: https://example.test/4.0.3.8.exe
  InstallerSha256: OLD
  AppsAndFeaturesEntries:
  - DisplayVersion: 4.0.3
    ProductCode: kDrive
ManifestType: installer
"""
    release = winget.Release("4.0.4.2", "https://example.test/4.0.4.2.exe")
    locale = "ManifestType: defaultLocale\nLicenseUrl: https://example.test/license\n"
    rendered = winget.render_manifests({"app.installer.yaml": installer, "app.locale.en-US.yaml": locale}, release, "NEW", 3)
    manifest = yaml.safe_load(rendered["app.installer.yaml"])
    assert manifest["PackageVersion"] == "4.0.4.2"
    assert yaml.safe_load(rendered["app.locale.en-US.yaml"])["LicenseUrl"] == "https://example.test/license"
    assert manifest["InstallerSwitches"]["Silent"] == "/S /launch"
    assert manifest["Installers"] == [{
        "Architecture": "x64", "InstallerUrl": release.url, "InstallerSha256": "NEW",
        "AppsAndFeaturesEntries": [{"DisplayVersion": "4.0.4", "ProductCode": "kDrive"}],
    }]


def test_production_uses_kstore_download_link_without_a_checksum(monkeypatch):
    payload = {"result": "success", "data": {
        "tag": "4.0.4", "build_version": "2", "channel": "production",
        "download_link": "https://cdn.example.test/releases/kDrive-setup.exe",
    }}
    monkeypatch.setattr(winget, "https", lambda _: io.BytesIO(json.dumps(payload).encode()))
    assert winget.production_release("https://example.test/kstore") == winget.Release(
        "4.0.4.2", payload["data"]["download_link"],
    )


@pytest.mark.parametrize(("sidecar", "error"), [
    (hashlib.sha256(b"installer").hexdigest().encode() + b"\r\n", None),
    (b"0" * 64, "does not match"),
    (b"not a checksum", "does not contain a valid"),
])
def test_installer_is_verified_against_storage_sidecar(monkeypatch, sidecar, error):
    release = winget.Release("4.0.4.2", "https://example.test/app.exe")
    fetch = Mock(side_effect=[io.BytesIO(sidecar), io.BytesIO(b"installer")])
    monkeypatch.setattr(winget, "https", fetch)
    if error:
        with pytest.raises(ValueError, match=error):
            winget.installer_sha256(release)
    else:
        assert winget.installer_sha256(release) == hashlib.sha256(b"installer").hexdigest().upper()
    assert fetch.call_args_list[0].args == (release.url + ".sha256", "example.test")
    if error == "does not contain a valid":
        assert fetch.call_count == 1
    else:
        assert fetch.call_args_list[1].args == (release.url, "example.test")


@pytest.mark.parametrize(("review_endpoint", "editable"), [
    (None, True), ("reviews", False), ("comments", False),
])
def test_existing_pull_requires_no_reviews_or_inline_comments(monkeypatch, review_endpoint, editable):
    publisher = winget.Maintainer("Vendor.Application", "publisher/winget-pkgs")
    pull = {"number": 123, "state": "open", "head": {
        "ref": publisher.branch_prefix + "100-1", "sha": "tip", "repo": {"full_name": publisher.fork},
    }}
    files = [{"filename": f"{publisher.path}/4.0.4.2/Vendor.Application.yaml", "status": "added"}]
    monkeypatch.setattr(winget, "items", lambda endpoint: [{"id": 42}]
                        if endpoint.rsplit("/", 1)[-1] == review_endpoint else [])
    monkeypatch.setattr(winget, "api", lambda _: pull)
    assert publisher.review_free(pull, files, {"4.0.4.2"}) is editable


@pytest.mark.parametrize("existing", [None, {"draft": True}, {"draft": False}])
def test_submissions_are_left_as_drafts(monkeypatch, existing):
    publisher = winget.Maintainer("Vendor.Application", "publisher/winget-pkgs")
    monkeypatch.setenv("WINGET_DISPLAY_COMPONENTS", "0")
    monkeypatch.setenv("GITHUB_RUN_ID", "100")
    monkeypatch.setenv("GITHUB_RUN_ATTEMPT", "1")
    calls = []

    def api(endpoint, method="GET", data=None):
        calls.append((endpoint, method, data))
        return [] if endpoint.startswith(f"{publisher.upstream_api}/contents/") else {"html_url": "https://example.test/pr"}

    monkeypatch.setattr(winget, "api", api)
    monkeypatch.setattr(winget, "installer_sha256", lambda _: "SHA")
    monkeypatch.setattr(winget, "render_manifests", lambda *_: {})
    monkeypatch.setattr(publisher, "commit", lambda *_: calls.append(("commit",)))
    monkeypatch.setattr(publisher, "create_ref", lambda *_: None)
    monkeypatch.setattr(publisher, "review_free", lambda *_: True)
    pending = []
    if existing:
        existing |= {"number": 7, "node_id": "PR_7", "head": {"ref": "branch", "sha": "tip"}}
        pending = [(existing, [], {"4.0.4.1"})]

    action, _ = publisher.publish(winget.Release("4.0.4.2", "https://example.test/app.exe"), ("base", "4.0.4.1", pending))

    if existing is None:
        assert action == "opened"
        assert next(call[2] for call in calls if call[1:2] == ("POST",))["draft"] is True
    else:
        assert action == "updated"
        converted = [i for i, call in enumerate(calls) if call[0] == "graphql"]
        assert len(converted) == (0 if existing["draft"] else 1)
        assert not converted or converted[0] < calls.index(("commit",))


def test_canceled_schedule_is_suppressed_but_manual_dispatch_can_publish(monkeypatch):
    env = {
        "GH_TOKEN": "dummy", "KCHAT_WEBHOOK_URL": "https://example.test/hook",
        "WINGET_GPG_PRIVATE_KEY": "dummy", "WINGET_GPG_PASSPHRASE": "dummy", "WINGET_APPROVERS": "reviewer",
        "WINGET_PACKAGE": "Vendor.Application", "WINGET_FORK": "publisher/winget-pkgs",
        "WINGET_MANUAL_INSTALLER_URL": "https://example.test/{version}.exe",
        "WINGET_KSTORE_URL": "https://example.test/feed", "WINGET_VERSION": "",
        "GITHUB_EVENT_NAME": "schedule", "GITHUB_SERVER_URL": "https://github.com",
        "GITHUB_REPOSITORY": "publisher/source", "GITHUB_RUN_ID": "42",
    }
    for key, value in env.items():
        monkeypatch.setenv(key, value)
    publisher = winget.Maintainer(env["WINGET_PACKAGE"], env["WINGET_FORK"])
    release = winget.Release("4.0.4.2", "https://example.test/4.0.4.2.exe")
    refs = set()
    monkeypatch.setattr(winget, "Maintainer", lambda *_: publisher)
    monkeypatch.setattr(winget, "production_release", lambda *_: release)
    monkeypatch.setattr(winget, "api", lambda _: {"object": {"sha": "tip"}})
    monkeypatch.setattr(publisher, "verify_fork", lambda: "master")
    monkeypatch.setattr(publisher, "tracked_pulls", list)
    monkeypatch.setattr(publisher, "candidate", lambda *_, **__: ("tip", "4.0.4.1", []))
    monkeypatch.setattr(publisher, "refs", lambda _: [{"ref": f"refs/{ref}"} for ref in refs])
    monkeypatch.setattr(publisher, "create_ref", lambda ref, _: refs.add(ref))
    monkeypatch.setattr(publisher, "delete_ref", refs.remove)
    publish = Mock(return_value=("opened", "https://example.test/pr"))
    monkeypatch.setattr(publisher, "publish", publish)
    notify = Mock()
    monkeypatch.setattr(winget, "notify", notify)

    def cancel(wait):
        assert wait == 600
        assert "https://github.com/publisher/source/actions/runs/42" in notify.call_args.args[0]
        raise KeyboardInterrupt

    monkeypatch.setattr(winget.time, "sleep", cancel)
    with pytest.raises(KeyboardInterrupt):
        winget.main()
    winget.main()
    publish.assert_not_called()
    assert notify.call_count == 1

    monkeypatch.setenv("GITHUB_EVENT_NAME", "workflow_dispatch")
    monkeypatch.setenv("WINGET_VERSION", release.version)
    winget.main()
    publish.assert_called_once_with(release, ("tip", "4.0.4.1", []))


def review(login, state, commit="tip"):
    return {"user": {"login": login}, "state": state, "commit_id": commit}


@pytest.mark.parametrize(("reviews", "ready"), [
    ([review("Desktop-Dev", "APPROVED")], True),
    ([review("outsider", "APPROVED")], False),
    ([review("desktop-dev", "APPROVED", commit="old")], False),
    ([review("desktop-dev", "APPROVED"), review("desktop-dev", "CHANGES_REQUESTED")], False),
    ([review("desktop-dev", "APPROVED"), review("desktop-dev", "COMMENTED")], True),
])
def test_team_approval_of_current_head_marks_draft_ready(monkeypatch, reviews, ready):
    publisher = winget.Maintainer("Vendor.Application", "publisher/winget-pkgs", ["desktop-dev"])
    tag = f"refs/{publisher.tags}/pulls/100-1"
    pull = {"number": 7, "node_id": "PR_7", "state": "open", "draft": True, "title": "New version",
            "html_url": "https://example.test/pr", "head": {"sha": "tip"}}
    monkeypatch.setattr(publisher, "refs", lambda _: [{"ref": tag}])
    monkeypatch.setattr(winget, "items", lambda endpoint: reviews if endpoint.endswith("/reviews") else [pull])
    api = Mock()
    monkeypatch.setattr(winget, "api", api)
    notify = Mock()
    monkeypatch.setattr(winget, "notify", notify)

    assert publisher.tracked_pulls() == [pull]

    assert api.called is ready
    assert notify.called is ready
    assert pull["draft"] is not ready
    if ready:
        assert "markPullRequestReadyForReview" in api.call_args.kwargs["data"]["query"]


def test_merge_receipt_is_retained_until_notification_succeeds(monkeypatch):
    publisher = winget.Maintainer("Vendor.Application", "publisher/winget-pkgs")
    ref = f"{publisher.tags}/pulls/100-1"
    pull = {"state": "closed", "merged_at": "2026-01-01", "title": "New version",
            "html_url": "https://example.test/pr"}
    monkeypatch.setattr(publisher, "refs", lambda _: [{"ref": f"refs/{ref}"}])
    monkeypatch.setattr(winget, "items", lambda _: [pull])
    delete_ref = Mock()
    monkeypatch.setattr(publisher, "delete_ref", delete_ref)
    notify = Mock(side_effect=[OSError("webhook unavailable"), None])
    monkeypatch.setattr(winget, "notify", notify)
    with pytest.raises(OSError):
        publisher.tracked_pulls()
    delete_ref.assert_not_called()
    publisher.tracked_pulls()
    delete_ref.assert_called_once_with(ref)
