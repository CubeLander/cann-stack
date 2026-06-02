# Operator Development Workflow

This document describes the supported workflow for changing or adding CANN
operators and making those changes visible to the managed vLLM Ascend runtime.
For a lower-level guide to authoring a new operator and exposing it through
`torch.ops`, see `docs/custom-operator-guide.md`.

The current default path is a custom-operator overlay:

```text
official staging CANN/OPP  stable baseline
source repos                editable CANN source checkouts
overlay OPP                 built custom-op packages for experiments
runtime env                 staging baseline plus custom OPP vendors
```

The workflow is designed to keep host `/usr/local/Ascend` and the managed
staging prefix untouched by source experiments.

## Concepts

### OPP

OPP is the CANN operator package tree. It contains the metadata and runtime
payloads that CANN uses to find operators, tiling functions, TBE code, AI Core
kernels, and custom vendor packages.

Common OPP areas include:

```text
op_proto      operator prototypes and registration metadata
op_impl       operator implementations
op_tiling     tiling implementations and libraries
vendors       vendor-scoped custom operator packages
```

### Staging OPP

The official baseline OPP comes from the managed CANN staging install:

```text
$HOME/.hust_ascend_runtime/cann/staging/Ascend/cann-8.5.0/opp
```

Runtime activation keeps:

```bash
ASCEND_OPP_PATH=$HOME/.hust_ascend_runtime/cann/staging/Ascend/cann-8.5.0/opp
```

This is intentional. ACL runtime registries have failed when `ASCEND_OPP_PATH`
was pointed at a symlink-based overlay view, including built-in `Transpose`
tiling lookup failures.

### Custom OPP

Source-built custom operators are installed into the active overlay:

```text
$HOME/.hust_ascend_runtime/overlays/current/opp/vendors/<vendor>
```

Runtime activation sources each vendor environment:

```bash
for vendor_env in "$OVERLAY"/opp/vendors/*/bin/set_env.bash; do
  source "$vendor_env"
done
```

Those scripts populate:

```bash
ASCEND_CUSTOM_OPP_PATH
LD_LIBRARY_PATH
```

This means the stable runtime shape is:

```text
ASCEND_OPP_PATH         official staging OPP
ASCEND_CUSTOM_OPP_PATH  overlay custom vendor OPP
```

## One-Time Setup

Bootstrap CANN/NNAL and install the Python build dependencies:

```bash
scripts/cann-stack-bootstrap bootstrap
scripts/cann-stack-python-env install
```

Create or adopt an overlay workspace:

```bash
scripts/cann-stack-overlay list
scripts/cann-stack-overlay create exp-a
scripts/cann-stack-overlay switch exp-a
```

If `overlays/current` already exists as a real directory from earlier work,
adopt it once:

```bash
scripts/cann-stack-overlay adopt-current baseline
```

Check the active environment:

```bash
eval "$(scripts/cann-stack-vllm-env)"
scripts/cann-stack-doctor --vllm
```

Expected OPP shape:

```text
ascend_opp:   .../cann/staging/Ascend/cann-8.5.0/opp
custom_opp:   .../overlays/current/opp/vendors/<vendor>
```

## Source Checkout

The source repos are managed under:

```text
$HOME/.hust_ascend_runtime/repos/cann-8.5.0
```

List the locked CANN 8.5.0 baseline:

```bash
scripts/cann-stack-repos list
```

Clone the vLLM-relevant operator repos:

```bash
scripts/cann-stack-repos clone opbase ops-math ops-nn ops-transformer
```

Check local state:

```bash
scripts/cann-stack-repos status
```

For vLLM Ascend work, start with these repos unless a concrete failure points
elsewhere:

```text
opbase
ops-math
ops-nn
ops-transformer
```

## Edit, Build, Install

Make source changes in the checkout, for example:

```text
$HOME/.hust_ascend_runtime/repos/cann-8.5.0/ops/ops-transformer
```

For cann-stack-maintained custom operators, keep the durable source in this
repository instead:

```text
cann-stack/custom-ops/<op_name>
```

Then stage it into the CANN source checkout used as the package build host:

```bash
scripts/cann-stack-stage-custom-op --op kv_cache_repack_example
```

This copies the op into the corresponding source repo and patches that repo's
build entry point when needed. The source checkout remains disposable build
state; `custom-ops/` is the project-maintained source of truth.

Build and install a narrow operator package into the active overlay:

```bash
scripts/cann-stack-build-ops ops-transformer --ops add_example
```

For the KV cache mapped-host probe op:

```bash
scripts/cann-stack-build-ops ops-transformer --ops kv_cache_repack_example
```

After the package is installed into the overlay, remove the staged source from
the CANN checkout if you want the checkout to remain clean:

```bash
scripts/cann-stack-stage-custom-op --op kv_cache_repack_example --unstage
```

Build and install the default vLLM-relevant operator set:

```bash
scripts/cann-stack-build-ops
```

The build script:

- clones missing source repos when needed
- builds packages with the managed CANN environment
- installs generated `.run` packages into `$OVERLAY/opp`
- records installs in `$OVERLAY/.cann-stack/installs.tsv`

Inspect the active overlay:

```bash
scripts/cann-stack-overlay summary
```

The install manifest is the first place to check that your local source state
was captured:

```bash
tail -n 5 "$HOME/.hust_ascend_runtime/overlays/current/.cann-stack/installs.tsv"
```

The `dirty` column is `1` when the package was built from local changes that
were not committed in the source checkout.

## Activate and Verify

After installing an operator package, enter the runtime again:

```bash
eval "$(scripts/cann-stack-vllm-env)"
scripts/cann-stack-doctor --vllm
```

For a quick import and device check:

```bash
scripts/cann-stack-vllm-env check
```

For an end-to-end vLLM Ascend check, run the TraceLoom smoke workload with a
known local model and free NPUs:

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

Use `npu-smi info` before choosing devices. OOM from a busy physical NPU is not
an operator-overlay failure.

## Rollback and Experiments

Use overlays as experiment boundaries:

```bash
scripts/cann-stack-overlay create exp-b
scripts/cann-stack-overlay switch exp-b
```

Switch back to a known-good overlay:

```bash
scripts/cann-stack-overlay switch baseline
eval "$(scripts/cann-stack-vllm-env)"
scripts/cann-stack-doctor --vllm
```

The staging tree remains the rollback baseline. Do not edit staging directly
for normal operator experiments.

## Current Boundary

The supported path is custom vendor injection through `ASCEND_CUSTOM_OPP_PATH`.
This is suitable for adding custom operators and for source builds that package
as custom OPP vendors.

Replacing an official built-in operator in the staging OPP is a different
problem. It may require a full copied OPP root or a full CANN view root rather
than the current symlink overlay. Do not point `ASCEND_OPP_PATH` at the overlay
OPP view for normal runtime use; that has already broken ACL tiling registry
lookup for built-in operators.

If a change must override a built-in operator, treat it as a separate
experiment and document:

- which official OPP files are replaced
- whether staging was modified
- how to restore the official files
- which minimal NPU op and vLLM smoke tests passed
