# CANN Baseline Source Resolution

This note records the investigation of CANN `release-management` and
`manifest` for the 8.5.0 baseline used by vLLM Ascend 0.13.

## Repositories Checked

Official entry points:

```text
https://gitcode.com/cann/release-management.git
https://gitcode.com/cann/manifest.git
```

Local investigation clones were made under `/tmp`:

```text
/tmp/cann-release-management
/tmp/cann-manifest
```

## Findings

`release-management` has only a `master` branch. Its directory layout includes:

```text
8.5.0/release-plan.md
8.5.0/release-notes.md
8.5.0-beta.1/release-plan.md
8.5.0-beta.1/release-notes.md
9.0.0/release-plan.md
9.0.0/release-notes.md
```

For `8.5.0`, `release-notes.md` records package download and compatibility
information, but unlike some beta and later releases it does not include a full
source-tag compatibility table.

The actual multi-repo source list comes from `manifest`.

`manifest` has both:

```text
refs/heads/8.5.0
refs/tags/v8.5.0
```

and both resolve to the same manifest commit:

```text
2dccad63ab46db3ecef9a32c0aeaeb0f7fb969e6
```

The `cann.xml` in that manifest sets:

```xml
<default remote="origin" revision="8.5.0" sync-c="true" sync-j="4"/>
```

and every project also has `revision="8.5.0"`.

## Important Trap

Most component repositories have both an `8.5.0` branch and a `v8.5.0` tag,
but the commits are not the same. Example:

```text
runtime:
  refs/heads/8.5.0 -> a421ea8ebdffc4e603ddeb443f1f5dafd6f1d5a1
  refs/tags/v8.5.0^{} -> c741ed4fd53c92c455545ba8f17f45bda5440942

ops-transformer:
  refs/heads/8.5.0 -> 8fff8f9279086404073e2b38e51474792cae9e7b
  refs/tags/v8.5.0^{} -> 6ead121aded45355043b502756b6592fd7c30b14
```

Therefore the baseline must not infer `v8.5.0` when the manifest says
`8.5.0`.

For our baseline, treat `manifest@2dccad6` plus each project's
`refs/heads/8.5.0` resolved commit as the source of truth. Record exact commit
SHAs in a lock file so future branch movement does not change the baseline.

The current lock is:

```text
config/baselines/cann-8.5.0.sources.tsv
```

It records:

```text
name
manifest_path
url
revision
revision_commit
release_tag
release_tag_commit
```

The tag fields are kept for comparison only. Build and clone workflows should
checkout `revision_commit`.

## Local Repo Policy

Keep the user's local source locations separate from the baseline lock.

Recommended default:

```text
$HOME/.hust_ascend_runtime/repos/cann-8.5.0
```

The repository symlink:

```text
<project-root>/.hust_ascend_runtime
```

is only a git-ignored convenience link to inspect generated artifacts and cloned
source trees.

Users may later override individual repo paths or URLs, for example to use a
fork, but that override should not modify the baseline lock.

## Next Implementation Steps

Add a source management command that reads
`config/baselines/cann-8.5.0.sources.tsv`:

```bash
scripts/cann-stack-repos status
scripts/cann-stack-repos clone
scripts/cann-stack-repos clone ops-transformer
```

Expected behavior:

- default clone root is `$HOME/.hust_ascend_runtime/repos/cann-8.5.0`
- clone each repo to its manifest path
- checkout the exact `revision_commit` in detached HEAD mode
- skip existing repos by default
- refuse to overwrite dirty worktrees
- allow users to override URL/path later through a separate local config
