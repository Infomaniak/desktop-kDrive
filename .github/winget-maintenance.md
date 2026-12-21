# WinGet package maintenance

[`winget-kdrive.yml`](workflows/winget-kdrive.yml) checks kStore production every 15 minutes, Monday to Friday from
08:00 to 20:00 (Europe/Zurich), on the default branch. The
**Run workflow** button accepts an exact installer version (including its build number); leave it blank for the current
production release. Manual runs also submit versions previously rejected by the team. An explicit version can submit an
unpublished older release without replacing a newer submission.

## Set up the publisher

1. Provision a public fork of `microsoft/winget-pkgs` under the publisher account and set `WINGET_PUBLISHER_FORK` in the
   caller repository's Actions variables to its `owner/repository`. The kDrive workflow is disabled until this is set.
2. Set `WINGET_GITHUB_COM_TOKEN` to a publisher credential that can create branches, commits and tags in the fork and
   open and edit its pull requests in the public upstream repository. A classic PAT with `public_repo` from the
   publisher account can be used if permitted by organization policy. The caller repository's `GITHUB_TOKEN` cannot
   publish across repositories.
3. Set `KCHAT_WEBHOOK_URL` to the notification channel's incoming webhook.
4. Configure `INFOMANIAK_BOT_GPG_PRIVATE_KEY` (armored) and `INFOMANIAK_BOT_GPG_PASSPHRASE`. Register the matching
   public key and verify the key's primary email on the bot's GitHub account so commits show as Verified.

## What happens on a run

- The workflow compares numeric versions with the published WinGet catalog and with manifest paths in open WinGet pull
  requests that name the package ID in the title or body. When there is no update it does not download the installer.
- When a scheduled run finds a new release, it publishes it right away as a draft PR; the team review below decides
  whether it goes forward. Versions rejected by the team are skipped by scheduled runs.
- The publisher takes the production installer URL from kStore and uses the URL template only for explicitly selected
  versions. It verifies the downloaded installer against the `.sha256` sidecar next to it in storage.
  It regenerates manifests from the latest published version without rewriting the license URL.
  It can replace an older submission it owns if there have been no reviews or inline review comments; otherwise it
  opens a separate PR. It does not change submissions from other publishers. It checks the current PR head before
  updating and GitHub rejects the push if that head has changed. New and updated submissions both use GPG-signed
  commits; signing failures stop the push.
- Submissions are opened as draft PRs, and an updated submission is returned to draft. The PR description and the
  kChat message explain the review commands. The team's latest review on `microsoft/winget-pkgs` decides on the next
  check:
  - **Approve** on the current commit, by one of the configured `approvers`: the PR is marked ready for the WinGet
    maintainers and kChat is notified.
  - **Request changes**, by any configured approver: the PR is closed, the version is rejected, and kChat is told that
    it will not be retried unless the workflow is run manually. A change request takes precedence over approvals;
    dismissing it cancels it.
  Reviewed PRs are no longer updated; a newer release opens a separate PR.
- kChat reports PR creation and updates, then reports merges on a subsequent check. The fork's
  `winget-ci/<package>/pulls/*` tags are merge-notification receipts, removed after reporting the merge or detecting a
  closure without merge. Keep them even if the corresponding PR branch is deleted. Merge delivery is at least once
  if a run is interrupted between posting and deleting a receipt. The `winget-ci/<package>/cancel/*` tags record
  rejected versions. To re-enable automatic submission of a rejected version, delete just its tag.

GitHub schedules are best effort; they can be delayed. Reviews and merges are detected on the next scheduled check or
manual run.

## Reuse for another project

Call [`winget-maintenance.yml`](workflows/winget-maintenance.yml) from the project's own `schedule` and
`workflow_dispatch` workflow. Use one caller per package. For cross-repository calls, pin the workflow to a commit
SHA and pass that same SHA in `scripts-ref`. Supply the package ID, publisher fork, public kStore production URL,
and manual installer URL template containing `{version}`. Each installer must have a sibling `.sha256` file
containing its hexadecimal SHA-256 digest. Pass the publisher token, kChat webhook, `gpg-private-key`, and
`gpg-passphrase` as secrets.
The optional `display-version-components` input can shorten the installed app's display version.

The workflow supports existing packages with dotted numeric versions and a single installer without a separate
signature hash. It copies the current manifest metadata, so unrelated packaging changes, new architectures, and
first-time WinGet submissions should be made separately.
