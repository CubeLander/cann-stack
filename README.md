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
- `vllm-ascend == 0.13.0`
- `vllm == 0.13.0+empty`, installed editable from the vLLM source commit in
  the profile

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

The runtime keeps `ASCEND_OPP_PATH` pointed at the official staging OPP tree.
Overlay custom-op packages are activated through vendor `set_env.bash` files,
which populate `ASCEND_CUSTOM_OPP_PATH` and related library paths.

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

Install the Python runtime used by vLLM Ascend and create the vLLM runtime venv:

```bash
scripts/cann-stack-runtime-python install
scripts/cann-stack-vllm-env install
scripts/cann-stack-vllm-env check
```

`cann-stack-runtime-python` installs a uv-managed CPython under
`$HOME/.hust_ascend_runtime/python/uv`. The vLLM env deliberately does not reuse
the CANN TBE/opc Python 3.9 dependency venv.

The vLLM install mirrors the TraceLoom `quay.io/ascend/vllm-ascend:v0.13.0-openeuler`
environment: `vllm-ascend==0.13.0`, `torch==2.8.0+cpu`,
`torch-npu==2.8.0.post2`, and editable vLLM source built with
`VLLM_TARGET_DEVICE=empty` as `vllm==0.13.0+empty`. This avoids the PyPI
`vllm==0.13.0` CUDA dependency metadata that asks for `torch==2.9.0`.

## Expected Workflow

Keep the stack split into four areas:

```text
bootstrap/staging  official CANN/NNAL baseline, not edited by source work
repos              source checkouts and local edits
overlays           built artifacts that should override staging
python             CANN build deps and vLLM runtime virtual environments
```

For normal vLLM work, enter one stable runtime environment:

```bash
eval "$(scripts/cann-stack-vllm-env)"
scripts/cann-stack-doctor --vllm
```

This activates staging CANN, staging ATB, the selected overlay, and the vLLM
runtime venv. It intentionally does not include the CANN TBE/opc Python 3.9
build-dependency venv.

Local vLLM source edits should be made under
`$HOME/.hust_ascend_runtime/repos/vllm/vllm-0.13.0`. Re-run
`scripts/cann-stack-vllm-env install` after changing dependencies or rebuilding
editable metadata; ordinary Python source edits are picked up by the editable
install in the active venv.

Manage overlay workspaces explicitly:

```bash
scripts/cann-stack-overlay list
scripts/cann-stack-overlay create exp-a
scripts/cann-stack-overlay switch exp-a
scripts/cann-stack-overlay summary
```

If `overlays/current` already exists as a real directory from early experiments,
adopt it once before switching overlays:

```bash
scripts/cann-stack-overlay adopt-current baseline
```

To test a source change, edit the checkout under
`$HOME/.hust_ascend_runtime/repos/cann-8.5.0`, build only the relevant source
package, and install the package into the active overlay:

```bash
scripts/cann-stack-build-ops ops-transformer --ops add_example
eval "$(scripts/cann-stack-vllm-env)"
scripts/cann-stack-doctor --vllm
```

For cann-stack-maintained custom ops, keep the durable source under
`custom-ops/` and stage it into the CANN checkout only when building:

```bash
scripts/cann-stack-stage-custom-op --op kv_cache_repack_example
scripts/cann-stack-build-ops ops-transformer --ops kv_cache_repack_example
scripts/cann-stack-stage-custom-op --op kv_cache_repack_example --unstage
```

`cann-stack-build-ops` records each overlay install in
`$OVERLAY/.cann-stack/installs.tsv`, including repo, commit, dirty state, ops
filter, package path, and package sha256. The official staging tree remains the
rollback baseline; switching overlays is the way to move between experiments.
See `docs/operator-workflow.md` for the full operator development workflow,
including the `ASCEND_OPP_PATH` and `ASCEND_CUSTOM_OPP_PATH` boundary. See
`docs/custom-operator-guide.md` for the lower-level path from a new CANN op to
`torch.ops` and vLLM.

For an end-to-end host-native smoke, reuse TraceLoom's workload with the active
environment. The current Qwen3-8B check has been verified outside Docker with
TP=4 on four free NPUs:

```bash
eval "$(scripts/cann-stack-vllm-env)"
export ASCEND_RT_VISIBLE_DEVICES=1,4,6,7
export HCCL_OP_EXPANSION_MODE=AIV
export VLLM_PLUGINS=ascend
export VLLM_ASCEND_WORKER_NARROW_VISIBLE_DEVICES=1
export VLLM_WORKER_MULTIPROC_METHOD=spawn
python /home/jingyuan/workspace/imonitor/traceloom/examples/workloads/vllm_ascend_smoke.py \
  --model /data/models/models--Qwen--Qwen3-8B/snapshots/b968826d9c46dd6066d109eabc6255188de91218 \
  --tp 4 --pp 1 --max-model-len 1024 --max-tokens 1 --min-tokens 0 \
  --batch-size 1 --rounds 1 --dispatch-mode round --dtype bfloat16
```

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
