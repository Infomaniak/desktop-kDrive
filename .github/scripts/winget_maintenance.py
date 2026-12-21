"""Maintain an existing, single-installer WinGet package from kStore."""

import base64
import hashlib
import json
import os
import re
import subprocess
import tempfile
from dataclasses import dataclass
from email.utils import parseaddr
from pathlib import Path
from urllib.parse import quote, urlsplit
from urllib.request import Request, urlopen

import yaml


UPSTREAM = "microsoft/winget-pkgs"
BASE = "master"
VERSION = r"(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){0,3}"


def version_key(version):
    if not re.fullmatch(VERSION, version):
        raise ValueError(f"Expected a numeric WinGet version, got {version!r}")
    parts = tuple(map(int, version.split(".")))
    return parts + (0,) * (4 - len(parts))


def api(endpoint, *, method="GET", data=None, paginate=False):
    command = ["gh", "api", endpoint, "--method", method]
    if data is not None:
        command += ["--input", "-"]
    if paginate:
        command += ["--paginate", "--slurp"]
    response = subprocess.run(
        command, input=json.dumps(data) if data is not None else None,
        check=True, stdout=subprocess.PIPE, encoding="utf-8", timeout=120,
    ).stdout
    return json.loads(response) if response else None


def pages(endpoint):
    separator = "&" if "?" in endpoint else "?"
    return api(f"{endpoint}{separator}per_page=100", paginate=True)


def items(endpoint):
    return [item for page in pages(endpoint) for item in page]


def https(request, host=None):
    response = urlopen(request, timeout=60)
    final_url = urlsplit(response.url)
    if final_url.scheme != "https" or (host is not None and final_url.hostname != host):
        response.close()
        raise ValueError("Unexpected HTTPS response origin")
    return response


def notify(message):
    url = os.environ["KCHAT_WEBHOOK_URL"]
    if urlsplit(url).scheme != "https":
        raise ValueError("The kChat webhook must use HTTPS")
    request = Request(url, json.dumps({"text": message}).encode(),
                      {"Content-Type": "application/json"}, method="POST")
    with https(request, urlsplit(url).hostname):
        pass


@dataclass(frozen=True)
class Release:
    version: str
    url: str


def production_release(feed_url):
    if urlsplit(feed_url).scheme != "https":
        raise ValueError("The kStore feed must use HTTPS")
    with https(feed_url) as response:
        payload = json.load(response)
    metadata = payload["data"]
    if payload["result"] != "success" or metadata["channel"] != "production":
        raise ValueError("kStore did not return a production release")
    version = f"{metadata['tag']}.{metadata['build_version']}"
    version_key(version)
    return Release(version, metadata["download_link"])


def installer_sha256(release):
    parsed = urlsplit(release.url)
    if parsed.scheme != "https" or not parsed.hostname:
        raise ValueError("The installer URL must use HTTPS")
    sidecar = parsed._replace(path=parsed.path + ".sha256").geturl()
    with https(sidecar, parsed.hostname) as response:
        contents = response.read(1025)
    expected = contents.strip()
    if len(contents) > 1024 or not re.fullmatch(rb"[A-Fa-f0-9]{64}", expected):
        raise ValueError("The installer .sha256 sidecar does not contain a valid SHA-256 checksum")
    sha = hashlib.sha256()
    with https(release.url, parsed.hostname) as response:
        for chunk in iter(lambda: response.read(1024 * 1024), b""):
            sha.update(chunk)
    checksum = sha.hexdigest().upper()
    if checksum != expected.decode("ascii").upper():
        raise ValueError("The downloaded installer does not match its .sha256 sidecar")
    return checksum


def manifest_version(package_path, filename):
    parts = filename.removeprefix(package_path + "/").split("/")
    if filename.startswith(package_path + "/") and len(parts) == 2 and parts[1].endswith(".yaml"):
        if re.fullmatch(VERSION, parts[0]):
            return parts[0]
    return None


def render_manifests(sources, release, checksum, components):
    rendered = {}
    installer_count = 0
    display = ".".join(release.version.split(".")[:components]) if components else release.version
    for name, source in sources.items():
        manifest = yaml.safe_load(source)
        manifest["PackageVersion"] = release.version
        for field in ("ReleaseDate", "ReleaseNotes", "ReleaseNotesUrl"):
            manifest.pop(field, None)
        if manifest["ManifestType"] == "installer":
            installer_count += 1
            installers = manifest["Installers"]
            if len(installers) != 1 or any("SignatureSha256" in entry for entry in [manifest, *installers]):
                raise ValueError("Only one installer without a separate signature hash is supported")
            installer = installers[0]
            installer.pop("ReleaseDate", None)
            installer["InstallerUrl"] = release.url
            installer["InstallerSha256"] = checksum
            for entry in [manifest, installer]:
                for app in entry.get("AppsAndFeaturesEntries", []):
                    if "DisplayVersion" in app:
                        app["DisplayVersion"] = display
        schema = next((line for line in source.splitlines() if line.startswith("# yaml-language-server:")), "")
        rendered[name] = (schema + "\n\n" if schema else "") + yaml.safe_dump(
            manifest, sort_keys=False, allow_unicode=True, width=4096,
        )
    if installer_count != 1:
        raise ValueError("Expected exactly one WinGet installer manifest")
    return rendered


def git(cwd, env, *args):
    return subprocess.run(
        ["git", "-c", "core.hooksPath=/dev/null", *args], cwd=cwd, env=env,
        check=True, stdout=subprocess.PIPE, encoding="utf-8", timeout=120,
    ).stdout.strip()


def signing_identity(keyring, env):
    listing = subprocess.run(
        ["gpg", "--homedir", str(keyring), "--batch", "--with-colons", "--list-secret-keys"],
        env=env, check=True, stdout=subprocess.PIPE, timeout=30,
    ).stdout.splitlines()
    records = [line.split(b":") for line in listing]
    keys = [record for record in records if record[0] == b"sec"]
    if len(keys) != 1:
        raise ValueError("The WinGet signing secret must contain exactly one GPG private key")
    fingerprint = next(record[9].decode("ascii") for record in records if record[0] == b"fpr")
    for record in records:
        if record[0] != b"uid":
            continue
        uid = re.sub(rb"\\x([0-9a-fA-F]{2})", lambda match: bytes.fromhex(match[1].decode("ascii")), record[9])
        name, email = parseaddr(uid.decode("utf-8"))
        if name and email:
            return fingerprint, name, email
    raise ValueError("The WinGet GPG signing key must have a user ID with a name and email")


def signed_commit(cwd, env, expected_sha, title, additions, deletions, private_key, passphrase):
    with tempfile.TemporaryDirectory(prefix="winget-gpg-") as directory:
        keyring = Path(directory)
        env = env | {"GNUPGHOME": directory}
        try:
            subprocess.run(["gpg", "--batch", "--import"], env=env, input=private_key.encode(),
                           stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, check=True, timeout=30)
        except subprocess.CalledProcessError:
            raise ValueError("Could not import the WinGet GPG signing key") from None
        fingerprint, name, email = signing_identity(keyring, env)
        wrapper = keyring / "gpg-sign"
        wrapper.write_text(
            '#!/bin/sh\nexec gpg --batch --pinentry-mode loopback --passphrase-fd 3 "$@" 3<<EOF\n'
            '$WINGET_GPG_PASSPHRASE\nEOF\n',
            encoding="utf-8", newline="\n",
        )
        wrapper.chmod(0o700)
        git(cwd, env, "read-tree", expected_sha)
        for path in deletions:
            git(cwd, env, "update-index", "--force-remove", "--", path)
        manifest = keyring / "manifest"
        for path, text in additions.items():
            manifest.write_text(text, encoding="utf-8", newline="\n")
            blob = git(cwd, env, "hash-object", "-w", "--no-filters", str(manifest))
            git(cwd, env, "update-index", "--add", "--cacheinfo", "100644", blob, path)
        tree = git(cwd, env, "write-tree", "--missing-ok")
        signing_env = env | {
            "GIT_AUTHOR_NAME": name, "GIT_AUTHOR_EMAIL": email,
            "GIT_COMMITTER_NAME": name, "GIT_COMMITTER_EMAIL": email,
            "WINGET_GPG_PASSPHRASE": passphrase,
        }
        commit = git(cwd, signing_env, "-c", "gpg.format=openpgp", "-c", f"gpg.program={wrapper.as_posix()}",
                     "commit-tree", tree, "-p", expected_sha, f"-S{fingerprint}", "-m", title)
        git(cwd, env, "-c", "gpg.format=openpgp", "-c", "gpg.program=gpg", "verify-commit", commit)
        return commit


class Maintainer:
    def __init__(self, package, fork, approvers=()):
        if not re.fullmatch(r"[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)+", package):
            raise ValueError("Invalid WinGet package identifier")
        if not re.fullmatch(r"[A-Za-z0-9-]+/[A-Za-z0-9_.-]+", fork):
            raise ValueError("Configure WINGET_PUBLISHER_FORK with the publisher fork's owner/repository")
        self.package = package
        self.fork = fork
        self.owner = fork.split("/")[0]
        self.path = f"manifests/{package[0].lower()}/{package.replace('.', '/')}"
        self.tags = f"tags/winget-ci/{package}"
        self.branch_prefix = f"winget-ci/{package}/"
        self.upstream_api = f"repos/{UPSTREAM}"
        self.fork_api = f"repos/{fork}"
        self.approvers = {login.lower() for login in approvers}

    def verify_fork(self):
        repo = api(self.fork_api)
        if not repo["fork"] or repo["source"]["full_name"].lower() != UPSTREAM.lower():
            raise ValueError(f"The publisher repository must be a fork of {UPSTREAM}")
        return repo["default_branch"]

    def refs(self, prefix):
        return items(f"{self.fork_api}/git/matching-refs/{prefix}")

    def create_ref(self, path, sha):
        api(f"{self.fork_api}/git/refs", method="POST", data={"ref": f"refs/{path}", "sha": sha})

    def delete_ref(self, path):
        api(f"{self.fork_api}/git/refs/{path}", method="DELETE")

    def tracked_pulls(self):
        open_pulls = []
        for tag in self.refs(f"{self.tags}/pulls/"):
            ref = tag["ref"].removeprefix("refs/")
            branch = self.branch_prefix + ref.rsplit("/", 1)[-1]
            head = quote(f"{self.owner}:{branch}", safe="")
            pulls = items(f"{self.upstream_api}/pulls?state=all&head={head}&base={BASE}")
            if not pulls:
                # The publisher records the ref before opening the PR.
                self.delete_ref(ref)
                continue
            if len(pulls) != 1:
                raise ValueError(f"Expected a single tracked pull request for {branch}")
            pull = pulls[0]
            if pull["state"] == "open":
                if self.apply_team_review(pull, ref):
                    continue
                open_pulls.append(pull)
                continue
            if pull["merged_at"]:
                notify(f"**{self.package}**: WinGet merged [{pull['title']}]({pull['html_url']}).")
            self.delete_ref(ref)
        return open_pulls

    def team_review(self, pull):
        """Return the team's decision on the pull request as (state, reviewer), or (None, None)."""
        latest = {}
        for review in items(f"{self.upstream_api}/pulls/{pull['number']}/reviews"):
            if review["user"] and review["state"] in {"APPROVED", "CHANGES_REQUESTED", "DISMISSED"}:
                latest[review["user"]["login"].lower()] = review
        team = [review for login, review in latest.items() if login in self.approvers]
        # A pending change request takes precedence over any approval.
        for review in team:
            if review["state"] == "CHANGES_REQUESTED":
                return "CHANGES_REQUESTED", review["user"]["login"]
        for review in team:
            if review["state"] == "APPROVED" and review["commit_id"] == pull["head"]["sha"]:
                return "APPROVED", review["user"]["login"]
        return None, None

    def apply_team_review(self, pull, tracking_ref):
        """Act on the team's review; return True when the pull request was closed."""
        state, reviewer = self.team_review(pull)
        if state == "APPROVED" and pull["draft"]:
            api("graphql", method="POST", data={
                "query": "mutation ($id: ID!) { markPullRequestReadyForReview(input: {pullRequestId: $id}) "
                         "{ pullRequest { isDraft } } }",
                "variables": {"id": pull["node_id"]},
            })
            pull["draft"] = False
            notify(f"**{self.package}**: {reviewer} approved [{pull['title']}]({pull['html_url']}); "
                   f"it is now ready for review by the WinGet maintainers.")
        if state != "CHANGES_REQUESTED":
            return False

        files = items(f"{self.upstream_api}/pulls/{pull['number']}/files")
        versions = sorted({manifest_version(self.path, entry["filename"]) for entry in files} - {None},
                          key=version_key)
        for version in versions:
            if not self.is_suppressed(version):
                self.create_ref(self.suppression_ref(version), pull["head"]["sha"])
        api(f"{self.upstream_api}/pulls/{pull['number']}", method="PATCH", data={"state": "closed"})
        listed = ", ".join(versions) or "this version"
        notify(f"**{self.package} {listed}**: {reviewer} requested changes on "
               f"[{pull['title']}]({pull['html_url']}), so the pull request was closed. "
               f"{listed} will not be retried automatically; run the workflow manually to submit it again.")
        self.delete_ref(tracking_ref)
        return True

    def suppression_ref(self, version):
        return f"{self.tags}/cancel/{version}"

    def is_suppressed(self, version):
        ref = self.suppression_ref(version)
        return any(entry["ref"] == f"refs/{ref}" for entry in self.refs(ref))

    def catalog(self):
        head = api(f"{self.upstream_api}/git/ref/heads/{BASE}")["object"]["sha"]
        entries = api(f"{self.upstream_api}/contents/{self.path}?ref={head}")
        versions = [entry["name"] for entry in entries
                    if entry["type"] == "dir" and re.fullmatch(VERSION, entry["name"])]
        if not versions:
            raise ValueError(f"No numeric manifest versions found for {self.package}")
        return head, versions

    def pending(self, tracked):
        query = quote(f'repo:{UPSTREAM} is:pr is:open base:{BASE} "{self.package}" in:title,body')
        found = {pull["number"]: pull for pull in tracked}
        for page in pages(f"search/issues?q={query}"):
            if page["incomplete_results"] or page["total_count"] > 1000:
                raise RuntimeError(f"Incomplete GitHub search for {self.package} pull requests")
            for result in page["items"]:
                if result["number"] not in found:
                    pull = api(f"{self.upstream_api}/pulls/{result['number']}")
                    if pull["state"] == "open":
                        found[pull["number"]] = pull
        pending = []
        for pull in found.values():
            files = items(f"{self.upstream_api}/pulls/{pull['number']}/files")
            versions = {manifest_version(self.path, entry["filename"]) for entry in files
                        if entry["status"] in {"added", "modified", "renamed"}}
            versions.discard(None)
            if versions:
                pending.append((pull, files, versions))
        return pending

    def candidate(self, release, tracked, explicit):
        head, published = self.catalog()
        latest = max(published, key=version_key)
        target = version_key(release.version)
        if (not explicit and target <= version_key(latest)) or any(
            target == version_key(version) for version in published
        ):
            print(f"{release.version} needs no submission (latest published: {latest}).", flush=True)
            return None
        pending = self.pending(tracked)
        for pull, _, versions in pending:
            if any(target == version_key(v) or (not explicit and target < version_key(v)) for v in versions):
                print(f"{release.version} is covered by {pull['html_url']}.", flush=True)
                return None
        return head, latest, pending

    def review_free(self, pull, files, versions):
        head = pull["head"]
        if not head["repo"] or head["repo"]["full_name"].lower() != self.fork.lower():
            return False
        if not head["ref"].startswith(self.branch_prefix) or len(versions) != 1:
            return False
        if not all(entry["status"] == "added" and manifest_version(self.path, entry["filename"]) in versions
                   for entry in files):
            return False
        endpoint = f"{self.upstream_api}/pulls/{pull['number']}"
        if items(f"{endpoint}/reviews") or items(f"{endpoint}/comments"):
            return False
        current = api(endpoint)
        return current["state"] == "open" and current["head"]["sha"] == head["sha"]

    def publish(self, release, candidate):
        base_sha, latest, pending = candidate
        template_path = f"{self.path}/{latest}"
        sources = {}
        for entry in api(f"{self.upstream_api}/contents/{template_path}?ref={base_sha}"):
            if entry["type"] == "file" and entry["name"].endswith(".yaml"):
                blob = api(f"{self.upstream_api}/git/blobs/{entry['sha']}")
                sources[entry["name"]] = base64.b64decode(blob["content"]).decode("utf-8-sig")
        rendered = render_manifests(
            sources, release, installer_sha256(release), int(os.environ["WINGET_DISPLAY_COMPONENTS"]),
        )
        title = f"New version: {self.package} version {release.version}"
        body = (
            "Updates the previous published manifests and verifies the installer against its .sha256 sidecar.\n\n"
            "---\n"
            f"**Note for the {self.package} publishers:** this draft is managed by an automation. "
            "On the latest commit, **Approve** to mark it ready for review by the WinGet maintainers, "
            "or **Request changes** to close it. A closed version is not resubmitted automatically; "
            "only a manual run of the publishing workflow can submit it again."
        )
        for pull, files, versions in sorted(pending, key=lambda entry: entry[0]["number"], reverse=True):
            if max(map(version_key, versions)) >= version_key(release.version):
                continue
            if self.review_free(pull, files, versions):
                if not pull["draft"]:
                    api("graphql", method="POST", data={
                        "query": "mutation ($id: ID!) { convertPullRequestToDraft(input: {pullRequestId: $id}) "
                                 "{ pullRequest { isDraft } } }",
                        "variables": {"id": pull["node_id"]},
                    })
                self.commit(pull["head"]["ref"], pull["head"]["sha"], title, rendered, release.version,
                            [entry["filename"] for entry in files])
                updated = api(f"{self.upstream_api}/pulls/{pull['number']}", method="PATCH",
                              data={"title": title, "body": body})
                return "updated", updated["html_url"]

        suffix = f"{os.environ['GITHUB_RUN_ID']}-{os.environ['GITHUB_RUN_ATTEMPT']}"
        branch = self.branch_prefix + suffix
        self.create_ref(f"heads/{branch}", base_sha)
        self.commit(branch, base_sha, title, rendered, release.version, [])
        self.create_ref(f"{self.tags}/pulls/{suffix}", base_sha)
        pull = api(f"{self.upstream_api}/pulls", method="POST", data={
            "base": BASE, "head": f"{self.owner}:{branch}", "title": title, "body": body,
            "maintainer_can_modify": True,
            "draft": True,
        })
        return "opened", pull["html_url"]

    def commit(self, branch, expected_sha, title, rendered, version, deletions):
        env = os.environ.copy()
        private_key = env.pop("WINGET_GPG_PRIVATE_KEY")
        passphrase = env.pop("WINGET_GPG_PASSPHRASE")
        env.pop("KCHAT_WEBHOOK_URL", None)
        env["GIT_TERMINAL_PROMPT"] = "0"
        credentials = ("-c", "credential.helper=", "-c", "credential.helper=!gh auth git-credential")
        ref = f"refs/heads/{branch}"
        remote = f"https://github.com/{self.fork}.git"
        additions = {f"{self.path}/{version}/{name}": text for name, text in rendered.items()}
        with tempfile.TemporaryDirectory(prefix="winget-git-") as directory:
            cwd = Path(directory)
            git(cwd, env, "init", "--quiet")
            git(cwd, env, *credentials, "fetch", "--no-tags", "--depth=1", "--filter=blob:none", remote, ref)
            if git(cwd, env, "rev-parse", "FETCH_HEAD") != expected_sha:
                raise ValueError(f"WinGet branch {branch} changed before signing")
            signing_env = {key: value for key, value in env.items() if key != "GH_TOKEN"}
            commit = signed_commit(cwd, signing_env, expected_sha, title, additions, deletions, private_key, passphrase)
            git(cwd, env, *credentials, "push", f"--force-with-lease={ref}:{expected_sha}", remote, f"{commit}:{ref}")


def main():
    required = ("GH_TOKEN", "KCHAT_WEBHOOK_URL", "WINGET_GPG_PRIVATE_KEY", "WINGET_GPG_PASSPHRASE")
    for name in required:
        if not os.environ.get(name):
            raise ValueError(f"Missing required secret: {name}")
    approvers = re.split(r"[\s,]+", os.environ["WINGET_APPROVERS"].strip())
    if not all(re.fullmatch(r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})", login) for login in approvers):
        raise ValueError("WINGET_APPROVERS must list GitHub logins separated by commas or whitespace")
    maintainer = Maintainer(os.environ["WINGET_PACKAGE"], os.environ["WINGET_FORK"], approvers)
    maintainer.verify_fork()
    tracked = maintainer.tracked_pulls()
    feed_url = os.environ["WINGET_KSTORE_URL"]
    requested = os.environ["WINGET_VERSION"].strip()
    if requested:
        version_key(requested)
        release = Release(requested, os.environ["WINGET_MANUAL_INSTALLER_URL"].format(version=requested))
    else:
        release = production_release(feed_url)
    if os.environ["GITHUB_EVENT_NAME"] == "schedule" and maintainer.is_suppressed(release.version):
        print(f"{release.version} was rejected by the team; only a manual run can submit it.")
        return
    candidate = maintainer.candidate(release, tracked, explicit=bool(requested))
    if not candidate:
        return
    action, url = maintainer.publish(release, candidate)
    print(f"WinGet pull request {action}: {url}", flush=True)
    notify(f"**{maintainer.package} {release.version}**: WinGet draft pull request {action}. "
           f"[Review the changes]({url}/files): **Approve** marks it ready for the WinGet maintainers, "
           f"**Request changes** closes it and stops automatic retries of this version.")


if __name__ == "__main__":
    main()
