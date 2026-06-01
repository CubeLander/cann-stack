# cann-stack

Source-oriented Ascend stack orchestration workspace.

The first milestone is the CANN bootstrap step: install the official binary
foundation into isolated prefixes so later source-built packages can overlay
that staging tree without touching host `/usr/local/Ascend`.

## Current Target

Default profile:

```bash
profiles/atlas-a2-910b-vllm-v0.13.0.env
```

This intentionally targets the `vllm-ascend v0.13.0` line:

- `CANN == 8.5.0`
- `NNAL == 8.5.0`
- `torch == 2.8.0`
- `torch-npu == 2.8.0`

Newer vllm-ascend lines require different CANN versions. See
`docs/version-matrix.md`.

## Bootstrap Commands

Dry-run the selected profile:

```bash
scripts/cann-stack-bootstrap status
```

Check installation prerequisites:

```bash
scripts/cann-stack-bootstrap preflight
```

Download official run packages:

```bash
scripts/cann-stack-bootstrap fetch
```

Before installing, the current Linux user must be an active member of the
Ascend driver group:

```bash
id
getent group HwHiAiUser
```

If the user is not in `HwHiAiUser`, add it outside this script and start a new
login shell:

```bash
sudo usermod -aG HwHiAiUser "$USER"
```

The script intentionally does not use `--install-for-all`. That mode can make
the Huawei installer require world-traversable parent directories such as
`/home/<user>` with mode `755`, which is not acceptable for this temporary,
per-user stack. The default mode is a per-user isolated install into
`$HOME/.hust_ascend_runtime/cann`. The script also runs Huawei installers with an
isolated `HOME` under `$HOME/.hust_ascend_runtime/installer-home` so per-user installer metadata stays
with the temporary stack.

If group membership was just added and the current shell has not picked it up
yet, run commands through the active Ascend driver group:

```bash
sg HwHiAiUser -c 'scripts/cann-stack-bootstrap preflight'
sg HwHiAiUser -c 'scripts/cann-stack-bootstrap bootstrap'
```

Install the immutable bootstrap prefix and mutable staging prefix:

```bash
scripts/cann-stack-bootstrap bootstrap
```

Verify both prefixes through a clean environment:

```bash
scripts/cann-stack-bootstrap verify
```

Install the Python packages required by CANN TBE/opc source-op builds into a
runtime-managed venv:

```bash
scripts/cann-stack-python-env install
```

Activate the managed staging CANN + ATB environment in the current shell:

```bash
eval "$(scripts/cann-stack-env)"
```

Activate it with a source-built overlay taking precedence:

```bash
scripts/cann-stack-opp-view
eval "$(scripts/cann-stack-env --overlay "$HOME/.hust_ascend_runtime/overlays/current")"
```

Run a quick overlay precedence smoke test:

```bash
scripts/cann-stack-overlay-smoke
```

Inspect the resolved activation inputs without changing the current shell:

```bash
scripts/cann-stack-env summary
scripts/cann-stack-env check
```

`cann-stack-env` keeps CANN on `/usr/bin/python3.9` but prepends the managed
venv's `site-packages` when it exists. This avoids making conda part of the
default runtime boundary while still providing the Python modules needed by
source-built custom ops.

Use another profile:

```bash
scripts/cann-stack-bootstrap --profile profiles/atlas-a2-910b-vllm-latest.env status
```

## Safety Boundary

This step does not install, uninstall, reload, or reset the host driver. It only
reads host driver state through `npu-smi` and driver library paths. CANN packages
are installed under:

```text
$HOME/.hust_ascend_runtime/cann/bootstrap/Ascend
$HOME/.hust_ascend_runtime/cann/staging/Ascend
$HOME/.hust_ascend_runtime/installer-home
```

Downloaded `.run` packages are cached under this repository's
`$HOME/.hust_ascend_runtime/downloads`. Temporary extraction/debug files belong
under `$HOME/.hust_ascend_runtime/extract`.

Override all generated paths by setting:

```bash
HUST_ASCEND_RUNTIME_ROOT=/path/to/runtime-root scripts/cann-stack-bootstrap status
```

The bootstrap script refuses to install into `/usr/local/Ascend`.
