# Partial Overlay Environment

This note records how the managed CANN environment becomes active and where
source-built artifacts can be inserted so only selected components override the
official seed install.

## Current Model

The current installed layout is:

```text
$HOME/.hust_ascend_runtime/cann/bootstrap/Ascend
$HOME/.hust_ascend_runtime/cann/staging/Ascend
$HOME/.hust_ascend_runtime/downloads
$HOME/.hust_ascend_runtime/extract
$HOME/.hust_ascend_runtime/installer-home
```

`bootstrap` is the clean reference seed. Do not mutate it after verification.

`staging` is the mutable runtime tree. Source-built packages may overwrite or
augment this tree. If it breaks, rebuild it from official seed packages or from
`bootstrap` plus known overlays.

The default profile targets the vLLM Ascend 0.13 line:

```text
CANN 8.5.0
NNAL 8.5.0
torch 2.8.0
torch-npu 2.8.0
```

## Official CANN Environment

Sourcing:

```bash
source "$HOME/.hust_ascend_runtime/cann/staging/Ascend/cann-8.5.0/set_env.sh"
```

sets the main CANN roots:

```text
ASCEND_HOME_PATH=$HOME/.hust_ascend_runtime/cann/staging/Ascend/cann-8.5.0
ASCEND_TOOLKIT_HOME=$HOME/.hust_ascend_runtime/cann/staging/Ascend/cann-8.5.0
ASCEND_AICPU_PATH=$HOME/.hust_ascend_runtime/cann/staging/Ascend/cann-8.5.0
ASCEND_OPP_PATH=$HOME/.hust_ascend_runtime/cann/staging/Ascend/cann-8.5.0/opp
TOOLCHAIN_HOME=$HOME/.hust_ascend_runtime/cann/staging/Ascend/cann-8.5.0/toolkit
```

It also prepends CANN paths to:

```text
PATH
LD_LIBRARY_PATH
PYTHONPATH
CMAKE_PREFIX_PATH
```

Observed important entries:

```text
PATH:
  $ASCEND_HOME_PATH/bin
  $ASCEND_HOME_PATH/tools/ccec_compiler/bin
  $ASCEND_HOME_PATH/tools/profiler/bin
  $ASCEND_HOME_PATH/tools/ascend_system_advisor/asys
  $ASCEND_HOME_PATH/tools/show_kernel_debug_data
  $ASCEND_HOME_PATH/tools/msobjdump

LD_LIBRARY_PATH:
  $ASCEND_HOME_PATH/lib64
  $ASCEND_HOME_PATH/lib64/plugin/opskernel
  $ASCEND_HOME_PATH/lib64/plugin/nnengine
  $ASCEND_HOME_PATH/opp/built-in/op_impl/ai_core/tbe/op_tiling/lib/linux/<arch>
  $ASCEND_HOME_PATH/tools/aml/lib64
  $ASCEND_HOME_PATH/tools/aml/lib64/plugin
  /usr/local/Ascend/driver/lib64
  /usr/local/Ascend/driver/lib64/common
  /usr/local/Ascend/driver/lib64/driver

PYTHONPATH:
  $ASCEND_HOME_PATH/python/site-packages
  $ASCEND_HOME_PATH/opp/built-in/op_impl/ai_core/tbe

CMAKE_PREFIX_PATH:
  $ASCEND_HOME_PATH/toolkit/tools/tikicpulib/lib/cmake
  $ASCEND_HOME_PATH/lib64/cmake
```

## NNAL / ATB Environment

For vLLM Ascend, activate ATB after the CANN environment:

```bash
source "$HOME/.hust_ascend_runtime/cann/staging/Ascend/nnal/atb/set_env.sh"
```

This sets:

```text
ATB_HOME_PATH=$HOME/.hust_ascend_runtime/cann/staging/Ascend/nnal/atb/latest/atb/cxx_abi_<0|1>
```

and prepends:

```text
PATH:
  $ATB_HOME_PATH/bin

LD_LIBRARY_PATH:
  $ATB_HOME_PATH/lib
  $ATB_HOME_PATH/examples
  $ATB_HOME_PATH/tests/atbopstest
```

It also sets ATB and LCCL behavior variables such as:

```text
ATB_STREAM_SYNC_EVERY_KERNEL_ENABLE
ATB_OPSRUNNER_KERNEL_CACHE_LOCAL_COUNT
ATB_OPSRUNNER_KERNEL_CACHE_GLOABL_COUNT
ATB_WORKSPACE_MEM_ALLOC_ALG_TYPE
ATB_MATMUL_SHUFFLE_K_ENABLE
LCCL_DETERMINISTIC
LCCL_PARALLEL
```

Do not blindly source both `nnal/atb/set_env.sh` and `nnal/asdsip/set_env.sh`
for the same shell unless a specific workload requires that combination.

## Partial Overlay Strategy

The activation order should be:

```bash
source "$STAGING_ASCEND/cann-8.5.0/set_env.sh"
source "$STAGING_ASCEND/nnal/atb/set_env.sh"

OVERLAY="$HOME/.hust_ascend_runtime/overlays/current"
export PATH="$OVERLAY/bin:$PATH"
export LD_LIBRARY_PATH="$OVERLAY/lib64:$OVERLAY/lib:$LD_LIBRARY_PATH"
export PYTHONPATH="$OVERLAY/python/site-packages:$PYTHONPATH"
export CMAKE_PREFIX_PATH="$OVERLAY/cmake:$CMAKE_PREFIX_PATH"
```

This lets source-built artifacts override official files only when the dynamic
loader, Python import system, CMake discovery, or shell command lookup sees an
identical name earlier in the path.

Recommended overlay directories:

```text
$HOME/.hust_ascend_runtime/overlays/current/bin
$HOME/.hust_ascend_runtime/overlays/current/lib64
$HOME/.hust_ascend_runtime/overlays/current/lib
$HOME/.hust_ascend_runtime/overlays/current/python/site-packages
$HOME/.hust_ascend_runtime/overlays/current/cmake
$HOME/.hust_ascend_runtime/overlays/current/opp
$HOME/.hust_ascend_runtime/overlays/current/atb
```

## Component-Specific Notes

### Shared Libraries and Tools

For `.so` files and command-line tools, path precedence is usually enough:

```bash
export LD_LIBRARY_PATH="$OVERLAY/lib64:$OVERLAY/lib:$LD_LIBRARY_PATH"
export PATH="$OVERLAY/bin:$PATH"
```

This is suitable for small experiments with self-built libraries and tools,
provided ABI compatibility is maintained.

### Python Packages

For CANN Python packages or generated Python helpers:

```bash
export PYTHONPATH="$OVERLAY/python/site-packages:$PYTHONPATH"
```

The active Python environment still needs its own package management for
`torch`, `torch-npu`, `vllm`, and `vllm-ascend`.

### OPP and Ops Packages

`ASCEND_OPP_PATH` should remain pointed at the official staging OPP directory
for runtime:

```text
$ASCEND_HOME_PATH/opp
```

Source-built custom-op packages can still be installed into the active overlay:

```text
$HOME/.hust_ascend_runtime/overlays/current/opp
```

The overlay OPP area is useful for package installation, manifesting, and
rollback, but it is not used as `ASCEND_OPP_PATH` at runtime. ACL runtime
registries have failed on an OPP root made from a symlink view, including a
minimal NPU transpose failing with `Transpose OP tiling_funcs NULL`.

Activation should instead source each overlay vendor environment:

```bash
for vendor_env in "$OVERLAY"/opp/vendors/*/bin/set_env.bash; do
  source "$vendor_env"
done
```

Those vendor scripts populate `ASCEND_CUSTOM_OPP_PATH`, op-api libraries, and
related search paths while the official staging OPP remains the baseline.
See `docs/operator-workflow.md` for the end-to-end edit, build, install, and
verify workflow.

This matters most for `opbase`, `ops_math`, `ops_nn`, and `ops_transformer`.
For vLLM Ascend, `ops_transformer`, `ops_nn`, and `ops_math` are likely the
first useful targets.

### Runtime / GE / HCCL / Compiler

Some components are found by fixed paths under `ASCEND_HOME_PATH`, not only by
generic search paths. For these components, overlay choices are:

1. Install or copy self-built outputs directly into the mutable `staging` CANN
   tree.
2. Generate a full CANN view root where most files symlink to `staging`, while
   selected paths point at source-built artifacts. Then point `ASCEND_HOME_PATH`,
   `ASCEND_TOOLKIT_HOME`, `ASCEND_AICPU_PATH`, and `ASCEND_OPP_PATH` at that
   view.

The first option is simpler for early development. The second option is cleaner
for reproducibility and rollback, but requires more tooling.

Avoid starting with `runtime`, `ge`, or `hccl` unless there is a specific need:
their ABI and host-driver coupling are higher risk than ops-level overlays.

## Environment Activation Script

The activation command prints shell exports for the managed staging tree plus an
optional overlay:

```bash
scripts/cann-stack-python-env install
scripts/cann-stack-env
scripts/cann-stack-env --overlay "$HOME/.hust_ascend_runtime/overlays/current"
scripts/cann-stack-env --shell bash
scripts/cann-stack-env summary
scripts/cann-stack-env check
```

Current behavior:

- start from clean assumptions and avoid host CANN contamination
- source staging CANN 8.5.0
- source staging NNAL ATB
- prepend the managed Python venv's `site-packages` when it exists
- prepend overlay `bin`, `lib64`, `lib`, `python/site-packages`, and `cmake`
- keep `ASCEND_OPP_PATH` on the official staging OPP
- source overlay OPP vendor `bin/set_env.bash` files so custom vendors populate
  `ASCEND_CUSTOM_OPP_PATH` and op API libraries
- print a concise summary for `doctor`

For CANN 8.5.0 source-op builds, the Python packages found necessary so far are
recorded in `config/python/cann-8.5.0-build-requirements.txt`: `absl-py`,
`attrs`, `cloudpickle`, `decorator>=5.1`, `ml-dtypes`, `mpmath`, `psutil`,
`scipy`, `sympy`, and `tornado`. Keep these in the runtime-managed venv under
`$HOME/.hust_ascend_runtime/python/cann-8.5.0-py39` unless there is a concrete
reason to use conda; conda should be treated as a fallback because replacing the
interpreter environment can also change library resolution and ABI behavior.

The vLLM runtime uses a separate Python. Current openEuler 22.03 LTS repositories
on this machine do not provide `python3.10` or `python3.11`, so
`scripts/cann-stack-runtime-python install` installs a uv-managed CPython under
`$HOME/.hust_ascend_runtime/python/uv`. `scripts/cann-stack-vllm-env install`
then creates `$HOME/.hust_ascend_runtime/python/vllm-ascend-0.13.0-py310` and
installs `vllm-ascend==0.13.0`.

The vLLM package is intentionally not installed from the PyPI
`vllm==0.13.0` wheel metadata. That metadata asks for CUDA-oriented
dependencies including `torch==2.9.0`, while the Ascend runtime here uses
`torch==2.8.0+cpu` and `torch-npu==2.8.0.post2`. To mirror the known-working
TraceLoom container, `scripts/cann-stack-vllm-env install` clones the vLLM
source commit recorded in the profile and installs it editable with:

```bash
VLLM_TARGET_DEVICE=empty VLLM_VERSION_OVERRIDE=0.13.0+empty \
  python -m pip install --no-build-isolation --no-deps -e .
```

That source checkout lives under
`$HOME/.hust_ascend_runtime/repos/vllm/vllm-0.13.0`.

Follow with a `doctor` command that verifies:

- active user is in `HwHiAiUser`
- host driver and device nodes are visible
- `ASCEND_HOME_PATH` points to managed staging, not host CANN
- `ASCEND_OPP_PATH` is valid
- `ATB_HOME_PATH` is valid
- `atc`, compiler tools, CANN libs, and ATB libs resolve from expected paths
