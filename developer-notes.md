# Developer Notes

本文件记录 CANN stack 调查结论和后续逐包验证计划。目标是把当前仓库做成
driver 之上的 source-based stack orchestrator：不接管宿主驱动，不污染宿主
`/usr/local/Ascend/cann-*`，而是在隔离前缀中拉取、锁定、构建、安装和验证 CANN
用户态组件与上层框架。

## Current Boundary

当前机器不能随意卸载/加载 Ascend driver、复位设备或重启，因此 driver 不纳入第一阶段
自动化构建闭环。

第一阶段边界：

```text
host prerequisite:
  hardware
  firmware
  Linux kernel
  Ascend driver
  /dev/davinci*
  /dev/davinci_manager
  /dev/devmm_svm
  /dev/hisi_hdc
  npu-smi
  /usr/local/Ascend/driver/lib64

cann-stack managed:
  isolated CANN toolkit prefix
  runtime
  metadef
  ge
  graph-autofusion
  ops packages
  hcomm / hccl / hixl / shmem
  torch-npu
  torchair
  vllm-ascend
  recipes and smoke tests
```

Host driver is a capability to inspect, not something to mutate. `doctor` should check it read-only.

## Local Machine Facts

Observed on 2026-05-28:

- OS: openEuler 22.03 LTS
- Arch: `aarch64`
- Kernel: `5.10.0-60.18.0.50.oe2203.aarch64`
- Python: `3.9.9`
- CMake: `4.3.2`
- GCC: `10.3.1`
- NPU: 8 x `910B3` visible through `npu-smi`
- Current host CANN contamination:
  - `PYTHONPATH` points into `/usr/local/Ascend/cann-9.0.0`
  - `LD_LIBRARY_PATH` points into `/usr/local/Ascend/cann-9.0.0` and driver libs
  - `PATH` includes CANN toolkit tools from `/usr/local/Ascend/cann-9.0.0`

This confirms builds must run through a clean environment wrapper. The existing host CANN install can be
used as a reference for detection, but should not be implicitly consumed by `cann-stack build`.

## Isolation Rules

Build commands should start from a clean environment:

```bash
env -i \
  HOME="$HOME" \
  USER="$USER" \
  PATH=/usr/local/bin:/usr/bin:/bin \
  bash <component-build-wrapper>
```

Explicitly unset or overwrite:

- `ASCEND_HOME_PATH`
- `ASCEND_OPP_PATH`
- `ASCEND_AICPU_PATH`
- `TOOLCHAIN_DIR`
- `PYTHONPATH`
- `LD_LIBRARY_PATH`
- CANN-related `PATH` entries

Recommended managed prefixes:

```text
$HOME/.hust_ascend_runtime/cann/bootstrap/Ascend
$HOME/.hust_ascend_runtime/cann/staging/Ascend
$HOME/.hust_ascend_runtime/installer-home
$HOME/.hust_ascend_runtime/downloads
$HOME/.hust_ascend_runtime/extract
out/artifacts
out/logs
components
build
```

Install self-built `.run` packages only into a staging prefix, never into host `/usr/local/Ascend` by
default.

For the environment-overlay design that lets only selected source-built
artifacts override the official seed install, see
[`docs/overlay-environment.md`](docs/overlay-environment.md).

For CANN 8.5.0 source baseline resolution from upstream `release-management`
and `manifest`, see
[`docs/cann-baseline-resolution.md`](docs/cann-baseline-resolution.md). The
current source lock is
[`config/baselines/cann-8.5.0.sources.tsv`](config/baselines/cann-8.5.0.sources.tsv).

## Upstream Sources

Primary upstream entry points:

- CANN organization: <https://gitcode.com/cann>
- Manifest repo: <https://gitcode.com/cann/manifest>
- Release management: <https://gitcode.com/cann/release-management>

Important finding:

- `manifest/cann.xml` uses branch-like revisions such as `9.0.0`.
- `release-management/*/release-notes.md` maps packages to source tags such as `v9.0.0`.
- For some components, branch `9.0.0` and tag `v9.0.0` resolve to different commits.

Therefore `lock.yaml` must record exact commit SHAs, not only a version string.

## Stack Layers

```text
Host boundary
  driver / firmware / kernel / device nodes / npu-smi / driver libs
    |
Bootstrap CANN toolkit
  set_env.sh / headers / libs / compiler / CMake packages / ops metadata
    |
Runtime foundation
  runtime -> ACL/RT, device, stream, event, memory, task scheduling, profiling, dump, log
  metadef -> tensor, shape, data type, format, op registry, graph metadata, tiling context
    |
Graph and compiler
  ge -> ATC, GE compiler, GE executor, dflow executor
  graph-autofusion -> SuperKernel, Autofuse, fusion codegen
    |
Operators and communication
  asc-devkit -> Ascend C API and build support
  opbase -> common operator framework base
  ops-math / ops-nn / ops-cv / ops-transformer
  hcomm -> hccl -> hixl
  shmem
    |
Framework adapters
  torch-npu
  torchair
  vllm-ascend
    |
Recipes and tools
  cann-recipes-infer
  asc-tools
  oam-tools
  amct
```

## Component Notes

### CANN Toolkit Bootstrap

Most source packages are not truly standalone. They expect an installed CANN toolkit for headers,
libraries, CMake package discovery, compiler/toolchain paths, and package metadata.

For `cann-stack`, model this as an explicit bootstrap input:

```yaml
external:
  cann_toolkit:
    version: "9.0.0"
    install_prefix: "$HOME/.hust_ascend_runtime/cann/bootstrap/Ascend"
    env_script: "$HOME/.hust_ascend_runtime/cann/bootstrap/Ascend/cann/set_env.sh"
  host_driver:
    readonly: true
    driver_lib64: "/usr/local/Ascend/driver/lib64"
    npu_smi: "/usr/local/bin/npu-smi"
```

Bootstrap is not currently a single source repository that we build first. Treat it as a seed binary
installation made from official CANN run packages, then progressively replace pieces in a mutable
staging prefix with source-built subpackages.

Bootstrap inputs for this host class:

- `Ascend-cann-toolkit_<version>_linux-aarch64.run`
- `Ascend-cann-910b-ops_<version>_linux-aarch64.run` for the local Ascend 910B class devices

Expected files after installation:

- `set_env.sh`
- `include/`, `pkg_inc/`, `lib64/`
- `lib64/cmake/asc-config.cmake` and related CMake packages
- `toolkit/toolchain/hcc`
- `compiler` and `tools/ccec_compiler` / `bisheng`
- `opp/` and `ASCEND_OPP_PATH`

Related source repositories:

- `manifest`: resolve source repositories and branches.
- `release-management`: map CANN versions to source tags and package compatibility.
- `cmake`: shared build, third-party, packaging, and install scripts. This is build infrastructure,
  not a standalone toolkit replacement.
- `runtime`: first source package to build against the bootstrap.
- `metadef`: depends on runtime package content.
- `ge`: depends on runtime, metadef, CMake packages, and toolkit metadata.
- `asc-devkit`: provides Ascend C APIs and CMake modules, but still depends on runtime, metadef,
  `ge-executor`, `opbase`, `bisheng-compiler`, and `tbe-tik` from an installed CANN tree.
- `opbase` and `ops-*`: depend on the toolkit compiler, Ascend C, GE/runtime/metadef libraries,
  and `ASCEND_OPP_PATH`.
- `hcomm`, `hccl`, `hixl`, `shmem`: communication packages. They are part of the broader installed
  CANN/ops surface and should be handled after the core runtime/graph/operator base is reproducible.

Recommended bootstrap/staging layout:

```text
$HOME/.hust_ascend_runtime/cann/bootstrap/Ascend/   # pristine seed install; never mutate after verification
$HOME/.hust_ascend_runtime/cann/staging/Ascend/     # mutable staging install; source-built packages overlay here
$HOME/.hust_ascend_runtime/installer-home/          # isolated HOME for Huawei installer metadata/logs
$HOME/.hust_ascend_runtime/downloads/               # official .run download cache
$HOME/.hust_ascend_runtime/extract/                 # temporary extraction/debug files
out/artifacts/                                      # built .run packages
out/logs/                                           # build and smoke logs
```

Bootstrap install flow:

```bash
BOOTSTRAP_ROOT="$HOME/.hust_ascend_runtime/cann/bootstrap/Ascend"
STAGE_ROOT="$HOME/.hust_ascend_runtime/cann/staging/Ascend"

mkdir -p "$BOOTSTRAP_ROOT" "$STAGE_ROOT"

./Ascend-cann-toolkit_9.0.0_linux-aarch64.run \
  --install --install-path="$BOOTSTRAP_ROOT" --quiet

./Ascend-cann-910b-ops_9.0.0_linux-aarch64.run \
  --install --install-path="$BOOTSTRAP_ROOT" --quiet

# Create the mutable staging tree by reinstalling the same seed packages, not by touching host CANN.
./Ascend-cann-toolkit_9.0.0_linux-aarch64.run \
  --install --install-path="$STAGE_ROOT" --quiet

./Ascend-cann-910b-ops_9.0.0_linux-aarch64.run \
  --install --install-path="$STAGE_ROOT" --quiet
```

The exact `set_env.sh` path can differ by package generation. Discover it instead of hardcoding:

```bash
find "$BOOTSTRAP_ROOT" -name set_env.sh -print
find "$STAGE_ROOT" -name set_env.sh -print
```

Observed installer quirks on this host:

- `cann-opbase` can mis-check a path component such as `workspace` as `/workspace`. On this machine,
  `/workspace` points to another user's private directory, so repository-local install prefixes fail.
  Keep generated install prefixes under `$HOME/.hust_ascend_runtime/cann`.
- `Ascend-cann-nnal` calls ATB/SIP installers that require `ASCEND_HOME_PATH` to point at the matching
  CANN tree. Source the just-installed prefix `set_env.sh` before installing ops and NNAL.
- Use an isolated installer `HOME`, but expect some Huawei subpackages to still emit user-level logs under
  `/home/<user>/var/log/ascend_seclog`; these are logs, not host driver or system CANN mutations.

Clean-env verification:

```bash
env -i HOME="$HOME" USER="$USER" PATH="/usr/local/bin:/usr/bin:/bin" bash --noprofile --norc -lc '
  source "<bootstrap-set-env.sh>"
  printf "ASCEND_HOME_PATH=%s\n" "$ASCEND_HOME_PATH"
  printf "ASCEND_OPP_PATH=%s\n" "$ASCEND_OPP_PATH"
  command -v atc
  command -v bisheng
  test -d "$ASCEND_HOME_PATH/toolkit/toolchain/hcc"
  test -f "$ASCEND_HOME_PATH/lib64/cmake/asc-config.cmake"
  test -d "$ASCEND_OPP_PATH"
'
```

Source replacement flow:

```text
source pristine bootstrap env
build runtime package
install runtime .run into mutable staging prefix
source staging env
build metadef package
install metadef .run into mutable staging prefix
source staging env
build ge-executor / ge-compiler / dflow packages
install ge packages into mutable staging prefix
source staging env
build asc-devkit
install asc-devkit into mutable staging prefix
source staging env
build opbase, ops-math, ops-nn, ops-cv, ops-transformer
```

Do not try to build `asc-devkit` before `runtime`/`metadef`/`ge` are available in the active CANN
tree. Its `version.cmake` declares runtime and metadef as build dependencies, and runtime,
`ge-executor`, metadef, opbase, `bisheng-compiler`, and `tbe-tik` as run dependencies.

### runtime

Role:

- User-mode runtime foundation.
- Provides ACL/RT APIs, device/context/stream/event/memory/task scheduling, ACL graph, profiling,
  dump, log, and error manager.

Build entry:

```bash
source <managed-cann-prefix>/cann/set_env.sh
export CMAKE_TLS_VERIFY=0
bash build.sh --cann_3rd_lib_path=<third_party_cache>
```

Useful options:

- `-j<N>`
- `--build-type=Release|Debug`
- `--ascend_install_path=<path>`
- `--cann_3rd_lib_path=<path>`
- `--build_host_only`
- `--asan`
- `--cov`
- `--enable-sign`
- `--version <VERSION>`

Artifacts:

- `build_out/cann-npu-runtime_<version>_linux-<arch>.run`

Boundary:

- Build needs CANN toolkit bootstrap.
- Hardware is usually not required for build.
- Runtime smoke requires host driver and device nodes.

### metadef

Role:

- Metadata and shared ABI/API foundation for GE and ops.
- Defines Tensor, Shape, DataType, Format, op registration, graph interfaces, tiling/execution context.

Build entry:

```bash
source <managed-cann-prefix>/cann/set_env.sh
bash build.sh --cann_3rd_lib_path=<third_party_cache>
```

Useful options:

- `-j<N>`
- `--output_path=<path>`
- `--cann_3rd_lib_path=<path>`
- `--enable_symengine`
- `--build-type=Release|Debug`
- `--asan`
- `--cov`
- `--extra-cmake-args=ENABLE_BUILD_DEVICE=OFF,USE_CXX11_ABI=1`

Artifacts:

- `build_out/cann-metadef_<version>_linux.<arch>.run`
- Libraries include `libmetadef.so`, `libexe_graph.so`, `libopp_registry.so`, `librt2_registry.a`

Dependency:

```text
cann_toolkit -> runtime -> metadef
```

### ge

Role:

- Graph Engine: graph compile and execution core.
- Handles front-end graph adaptation, ATC/offline compile, GE compiler, GE executor, dflow executor.
- Consumes op definitions from ops packages and metadata from metadef.

Build entry:

```bash
source <managed-cann-prefix>/cann/set_env.sh
pip3 install -r requirements.txt
bash scripts/check_env.sh
bash build.sh \
  --ge_compiler \
  --ge_executor \
  --dflow \
  --build-type=Release \
  --output_path=<output_path> \
  --cann_3rd_lib_path=<third_party_cache> \
  --python_path=<python>
```

Useful options:

- `--ge_compiler`
- `--ge_executor`
- `--dflow`
- `--extra-cmake-args=ENABLE_BUILD_DEVICE=...,USE_CXX11_ABI=...`
- `--asan`
- `--cov`
- `--enable-sign`
- `--sign-script=<path>`

Artifacts:

- `build_out/cann-ge-compiler_<version>_<arch>.run`
- `build_out/cann-ge-executor_<version>_<arch>.run`
- `build_out/cann-dflow-executor_<version>_<arch>.run`

Notes:

- Device payloads from self-built packages may require signing or driver security verification settings.
- Do not install to host CANN tree by default.

### graph-autofusion

Role:

- Fusion acceleration component.
- Includes SuperKernel and Autofuse.
- Reduces launch/scheduling overhead and supports fusion codegen/auto tiling.

Build entry:

```bash
source <managed-cann-prefix>/cann/set_env.sh
pip3 install -r super_kernel/requirements-dev.txt
bash scripts/check_env.sh
bash build.sh --pkg \
  --cann_3rd_lib_path=<third_party_cache> \
  --output_path=<output_path> \
  --build-type=Release
```

Useful options:

- `-j<N>`
- `--no-autofuse`
- `-u` for UT
- `-s` for ST
- `--module=superkernel|autofuse_framework|autofuse_ascendc_api|autofuse_e2e`

Artifacts:

- `build_out/cann-graph-autofusion_<version>_linux-<arch>.run`
- `libascendsk.so`
- `superkernel-*.whl`
- Autofuse libraries and Python packages when enabled

### asc-devkit

Role:

- Ascend C API, headers, implementation files, CMake modules, examples, and build support.
- Used by operator repositories to compile AI Core / AI CPU kernels.

Build/artifact:

- `build_out/cann-asc-devkit_<version>_linux-<arch>.run`

Notes:

- Treat as optional overlay over the managed toolkit prefix.
- Operators depend on it through toolkit paths and CMake packages.

### ops packages

Repos:

- `ops-math`: math, conversion, random and tensor-like basic ops
- `ops-nn`: neural-network ops such as activation, convolution, matmul, norm, pooling, loss
- `ops-cv`: image and object detection ops
- `ops-transformer`: attention, FFN, GMM, MoE, MC2/MHC and LLM-oriented ops
- `opbase`: common framework base for ops

Build entry:

```bash
source <managed-cann-prefix>/cann/set_env.sh

# custom package, recommended for development
bash build.sh --pkg --soc=ascend910b --ops=<op1,op2> --vendor_name=custom -j16

# full package
bash build.sh --pkg --soc=ascend910b -j16

# static library package
bash build.sh --pkg --static --soc=ascend910b -j16

# example
bash build.sh --run_example <op> eager cust --vendor_name=custom
```

Important parameters:

- `--soc=ascend910b|ascend910_93|ascend950`
- `--ops=<comma-separated-op-list>`
- `--vendor_name=<name>`
- `--experimental`
- `--cann_3rd_lib_path=<path>`
- `--jit`
- `--static`
- `--build-type=Release|Debug`
- `--bisheng_flags=...`
- `--kernel_template_input=...`

Artifacts:

- Custom package: `build_out/cann-ops-<kind>-<vendor>_linux-<arch>.run`
- Full package: `build_out/cann-<soc>-ops-<kind>_<version>_linux-<arch>.run`
- Static package: `build_out/cann-<soc>-ops-<kind>-static_<version>_linux-<arch>.tar.gz`

Boundary:

- Build normally needs matching CANN toolkit.
- Running examples needs host driver, device nodes, and installed ops/runtime.
- CANN Simulator is toolkit-provided and can avoid real hardware in limited scenarios.

### hcomm

Role:

- Communication foundation for HCCL.
- Manages communication domains, resources, topology/control plane and data plane.

Build entry:

```bash
source <managed-cann-prefix>/cann/set_env.sh
bash build.sh --pkg \
  --cann_3rd_lib_path=<third_party_cache>
```

Useful options:

- `--pkg`
- `--pkg --full`
- `-p|--package-path=<cann-package-path>`
- `--cann_3rd_lib_path=<path>`
- `--build-type=Release|Debug`
- `--aicpu`
- `--build_aarch`
- signing parameters

Artifacts:

- `build_out/cann-hcomm_<version>_linux-<arch>.run`
- Device payloads such as `cann-hcomm-compat.tar.gz`, `cann-hccd-compat.tar.gz`,
  `aicpu_hcomm.tar.gz`

### hccl

Role:

- Collective communication library.
- Provides AllReduce, Broadcast, AllGather, ReduceScatter, AllToAll and related collectives.

Dependency:

```text
hcomm -> hccl
```

Build entry:

```bash
source <managed-cann-prefix>/cann/set_env.sh
bash build.sh --pkg \
  --cann_3rd_lib_path=<third_party_cache>
```

Useful options:

- `--pkg`
- `--pkg --full`
- `-p|--package-path=<cann-package-path>`
- `--cann_3rd_lib_path=<path>`
- `--static`
- `--aicpu`
- `--build_aarch`
- `--build-type=Release|Debug`
- signing parameters

Artifacts:

- `build_out/cann-hccl_<version>_linux-<arch>.run`
- Static packages when `--static` is used

Smoke candidates:

- Single-node HCCL all-reduce test through `oam-tools` or HCCL tests.

### hixl

Role:

- Huawei Xfer Library.
- One-sided transfer and LLM data distribution, useful for PD separation, KV cache transfer and RL
  parameter switching.

Dependency:

```text
hcomm -> hccl -> hixl
```

Build entry:

```bash
source <managed-cann-prefix>/cann/set_env.sh
bash build.sh \
  --cann_3rd_lib_path=<third_party_cache> \
  --output_path=<output_path> \
  --build_type=Release
```

Useful options:

- `--examples`
- `--asan`
- `--cov`
- `--enable-sign`
- `--sign-script=<path>`

Artifacts:

- `build_out/cann-hixl_<version>_linux-<arch>.run`
- `libcann_hixl.so`
- `libllm_datadist.so`

### shmem

Role:

- Symmetric memory communication library.
- Provides host/device API, RMA and synchronization.

Build entry:

```bash
source <managed-cann-prefix>/cann/set_env.sh
bash scripts/build.sh
bash scripts/build.sh -package
bash scripts/build.sh -python_extension
```

Useful options:

- `-examples`
- `-debug`
- `-full`
- `-enable_rdma`
- `-rdma_backend XSCALE`
- `-soc_type Ascend950`
- `-enable_simt`
- `-use_cxx11_abi0|1`
- `-cann`

Artifacts:

- `install/lib/libshmem.so`
- `install/lib/libshmem_utils.so`
- bootstrap plugins
- `SHMEM_<version>_linux-<arch>.run`
- `dist/shmem-*.whl`

### torch-npu

Repo:

- Usually `https://github.com/Ascend/pytorch.git`

Role:

- PyTorch NPU backend.
- Provides `.npu()`, NPU device integration, operator adaptation, distributed HCCL, profiling.

Build entry example:

```bash
git clone --depth 1 -b v2.10.0-26.0.0 https://github.com/Ascend/pytorch.git
cd pytorch
cd ci/docker/ARM
docker build -t manylinux-builder:v1 .
docker run -it -v /path/pytorch:/home/pytorch manylinux-builder:v1 bash
cd /home/pytorch
bash ci/build.sh --python=3.11 --torch=2.10.0
```

Useful options:

- `--python=<version>`
- `--torch=<version>`
- `--disable_torchair`
- `--disable_rpc`
- `--enable_lto`
- `--enable_pgo`

Artifacts:

- `dist/*.whl`

Version coupling:

- Strongly coupled with PyTorch and CANN versions.
- Do not infer compatibility from latest README only; lock by release branch/tag matrix.

### torchair

Role:

- PyTorch graph-mode integration with GE.
- Converts PyTorch Dynamo/FX graph into GE graph and executes through GE.

Build entry:

```bash
git submodule update --init --recursive
TARGET_PYTHON_PATH=<python> NO_ASCEND_SDK=1 bash ./configure
mkdir build
cd build
cmake ..
make torchair -j8
```

Alternative:

```bash
bash build.sh -c -j8
bash build.sh -i
```

Artifacts:

- `build/dist/dist/torchair-*.whl`
- `output/torchair-*.whl`

### vllm-ascend

Role:

- vLLM hardware plugin for Ascend NPU.
- Integrates vLLM workers/model execution/ACL graph/custom AscendC or ACLNN kernels with CANN.

Build entry:

```bash
source <managed-cann-prefix>/ascend-toolkit/set_env.sh
source <managed-nnal-prefix>/atb/set_env.sh

git clone --depth 1 --branch <vllm-version> https://github.com/vllm-project/vllm
cd vllm
VLLM_TARGET_DEVICE=empty pip install -e .
cd ..

git clone --depth 1 --branch <matched-version> https://github.com/vllm-project/vllm-ascend.git
cd vllm-ascend
git submodule update --init --recursive
SOC_VERSION=ascend910b1 pip install -e .
```

Important parameters:

- `SOC_VERSION=ascend910b1` for Atlas A2 / 910B class
- `SOC_VERSION=ascend910_9391` for Atlas A3 class
- `ASCEND_HOME_PATH`
- `CXX_COMPILER`
- `C_COMPILER`

Smoke:

```python
from vllm import LLM, SamplingParams

llm = LLM(model="Qwen/Qwen3-0.6B")
sampling = SamplingParams(temperature=0.8, top_p=0.95)
outputs = llm.generate(["Hello, my name is"], sampling)
print(outputs[0].outputs[0].text)
```

MVP recommendation:

- Start with `vLLM-Ascend + Qwen/Qwen3-0.6B`.
- This is lighter than `cann-recipes-infer`, whose Qwen recipes start around 7B/8B.

### cann-recipes-infer

Role:

- Model-level inference recipes and optimized examples.
- Good for second-stage validation after core smoke passes.

Typical use:

```bash
git clone https://gitcode.com/cann/cann-recipes-infer.git
cd cann-recipes-infer
pip3 install -r ./models/qwen/requirements.txt
# configure executor/scripts/set_env.sh and model yaml
bash executor/scripts/infer.sh --model qwen --yaml qwen3_8b_1tp.yaml
```

### asc-tools

Role:

- Ascend C development and debug tools.
- CPU debug, NPU check, `msobjdump`, `show_kernel_debug_data`.

Build entry:

```bash
source <managed-cann-prefix>/cann/set_env.sh
bash build.sh --pkg
bash build.sh --test
```

MVP status:

- Optional. Useful for operator development profiles.

### oam-tools

Role:

- Fault collection, system inspection, AI Core error analysis, profiling analysis, HCCL tests.

Build entry:

```bash
bash build.sh
bash build.sh --cann_3rd_lib_path=<third_party_cache>
bash build.sh -u
bash build.sh -u --component msprof
```

Useful doctor/smoke commands:

```bash
npu-smi info
asys info
asys health
asys collect --output <output_dir>
python3 msaicerr.py -e -dev 0
```

MVP status:

- Do not block core build.
- Reuse read-only diagnostics in `doctor` when available.

### amct

Role:

- Ascend Model Compression Toolkit.
- Quantization/compression and low-bit custom ops.

Build entry:

```bash
pip3 install -r requirements.txt
bash build.sh --torch
pip3 install build_out/amct_pytorch-*.tar.gz --user
```

MVP status:

- Optional. Add later as quantization/compression recipes.

## Version Strategy

Do not use `master` for reproducible builds.

Preferred source of truth:

1. `release-management/<cann-version>/release-notes.md`
2. `manifest/cann.xml`
3. per-repo `version.cmake`
4. exact Git commit resolved into `lock.yaml`

Lock file should record:

- source URL
- requested ref
- resolved commit
- branch vs tag mode
- CANN cohort version
- toolkit version
- ops version
- driver/HDK compatible versions
- architecture and OS
- third-party artifact URLs/checksums
- build arguments
- environment variables
- produced artifact paths and sha256
- install prefix
- installed key file manifest

## Build Contract Shape

Proposed component contract:

```yaml
components:
  runtime:
    kind: source_package
    source:
      url: https://gitcode.com/cann/runtime.git
      ref: v9.0.0
    depends_on:
      - cann_toolkit
    build:
      entry: build.sh
      args:
        - --cann_3rd_lib_path={third_party_cache}
        - --ascend_install_path={cann_prefix}/cann
      env:
        ASCEND_HOME_PATH: "{cann_prefix}/cann"
      clean_env: true
    install:
      strategy: staging_install
      prefix: "{staging_prefix}"
    artifacts:
      run_packages:
        - build_out/cann-*.run
```

Package install strategies:

- `package_only`: build package but do not install.
- `staging_install`: install into managed `$HOME/.hust_ascend_runtime/cann/staging/Ascend`.
- `host_install`: install into host CANN tree; must require explicit user confirmation and should not be
  part of shared-machine workflows.

## Repository Workflow Design

This repository is a development workspace, not just a reproducible installer. Developers should be able
to fork one or more upstream CANN components, point `cann-stack` at those forks or local checkouts, build
only the affected part of the stack, and run targeted smoke tests without mutating the host CANN install.

### Workspace Model

Recommended working tree:

```text
cann-stack/
  stack.yaml                 # baseline component graph
  lock.yaml                  # resolved commits and artifact checksums
  local.yaml                 # ignored local overrides
  profiles/
    atlas-a2-910b-vllm.yaml
    atlas-a2-910b-cann-dev.yaml
  components/                # managed upstream/fork checkouts
    runtime/
    metadef/
    ge/
    ops/ops-math/
    ops/ops-nn/
    hcomm/
    hccl/
    vllm-ascend/
  worktrees/                 # optional user worktrees for active development
    ops-nn-my-feature/
  patches/                   # small meta-repo patch queues
    runtime/
    ops-nn/
  build/                     # per-component build dirs
  out/
    ascend-root/             # managed staging CANN prefix
    artifacts/               # .run/.whl/.tar.gz outputs
    logs/                    # stable build and smoke logs
  .cache/
    cann-stack/              # repo-local metadata only; not CANN install trees
```

`components/` is managed by `cann-stack fetch`. Developers can either:

- edit a managed checkout directly,
- point a component to an existing local checkout,
- point a component to their fork URL/ref,
- use `worktrees/` for active feature branches,
- or carry small changes as patch files in `patches/<component>/`.

### Override Types

Support three override levels, in increasing priority:

1. `stack.yaml`: project baseline.
2. `profiles/*.yaml`: machine/task profile overrides.
3. `local.yaml`: developer-specific overrides, ignored by git.

Example `local.yaml`:

```yaml
overrides:
  components:
    ops_nn:
      source:
        url: https://gitcode.com/myname/ops-nn.git
        ref: feature/my-op-fix
      local_override: ../ops-nn

    vllm_ascend:
      source:
        url: git@github.com:myname/vllm-ascend.git
        ref: debug-910b-build
      local_override: ../vllm-ascend

build:
  jobs: 16
  keep_going: false
```

Rules:

- `local_override` wins over `source.url/ref` for source path selection.
- If `local_override` is set, `lock.yaml` records the local path, current commit, dirty status, and
  optionally the upstream/fork remote URL.
- Dirty local checkouts are allowed for developer builds, but release/reproducible builds should fail
  unless `--allow-dirty` is explicitly set.
- A local override must never be overwritten by `fetch`.
- `fetch --update` should update managed checkouts only.

### Patch Queue

Patch queues are for small, reviewable changes that belong to the meta workflow.

```text
patches/ops-nn/
  README.md
  0001-fix-build-with-cann-9.0.0.patch
  0002-add-smoke-op-toggle.patch
```

Patch metadata should record:

- target component
- target upstream ref or commit
- reason
- whether the patch is temporary
- upstream PR/MR link if one exists

Patch behavior:

- `cann-stack patch` applies patches after fetch and before build.
- Patch application is idempotent where possible.
- Failed patch application must stop the build with a clear component/path/error.
- `lock.yaml` records patch path and sha256.

### Branch/Fork Development Flow

Typical flow for editing one component:

```bash
# 1. Resolve the baseline stack.
cann-stack fetch --profile profiles/atlas-a2-910b-cann-dev.yaml
cann-stack lock update

# 2. Attach a local checkout or fork.
cp local.yaml.example local.yaml
$EDITOR local.yaml

# 3. Verify source selection.
cann-stack status
cann-stack doctor build-env

# 4. Build only the target package and its required dependencies.
cann-stack build ops_nn --package-mode custom --ops add --vendor-name cannstack

# 5. Install into managed staging prefix only.
cann-stack install ops_nn --prefix "$HOME/.hust_ascend_runtime/cann/staging/Ascend"

# 6. Run focused smoke.
cann-stack run smoke/op-add

# 7. Iterate locally.
cann-stack build ops_nn
cann-stack run smoke/op-add

# 8. When ready, publish from the component fork, not from cann-stack.
cd ../ops-nn
git push myfork feature/my-op-fix
```

`cann-stack` should report enough status to make it obvious which source is being used:

```text
ops_nn:
  source: local override ../ops-nn
  git remote: git@gitcode.com:myname/ops-nn.git
  branch: feature/my-op-fix
  commit: abcdef123
  dirty: yes
  patches: none
  build status: last failed at 2026-05-28T...
```

### Build and Install Flow

Separate build, package, install, and smoke. Do not treat a successful compile as a usable stack.

```text
fetch -> patch -> build -> package -> install into staging prefix -> doctor stack -> smoke
```

Recommended commands:

```bash
cann-stack fetch --profile <profile>
cann-stack lock update
cann-stack patch
cann-stack build runtime
cann-stack install runtime --prefix "$HOME/.hust_ascend_runtime/cann/staging/Ascend"
cann-stack doctor stack
cann-stack run smoke/runtime-acl
```

Build output policy:

- Every component writes logs to `out/logs/<component>/`.
- Every component writes artifacts to `out/artifacts/<component>/`.
- Build directories are per-component under `build/<component>/`.
- Staging install is under `$HOME/.hust_ascend_runtime/cann/staging/Ascend`.
- Host install is disabled unless a command explicitly opts in.

### Incremental Build Semantics

`cann-stack` should compute affected components from:

- source commit changes,
- dirty local override status,
- patch checksum changes,
- build argument changes,
- dependency artifact changes,
- managed toolkit prefix changes.

Useful commands:

```bash
cann-stack status
cann-stack diff-lock
cann-stack build --changed
cann-stack build --from runtime
cann-stack build ops_nn --no-deps
cann-stack clean build ops_nn
cann-stack clean install
```

Default behavior:

- If a dependency's installed artifact changed, downstream components are stale.
- If only docs changed in a component, build can be skipped only when the component contract declares
  a safe skip rule.
- `--no-deps` is allowed for expert iteration, but the build log should record that dependencies were
  not rebuilt.

### Lock File Modes

Developer mode and reproducible mode should be distinct.

Developer lock entries may include local state:

```yaml
components:
  ops_nn:
    source:
      url: https://gitcode.com/cann/ops-nn.git
      requested_ref: v9.0.0
      resolved_commit: 0413e303e6cd1986b592c3e039f2579ac0f10b62
    local_override:
      path: ../ops-nn
      commit: abcdef123
      branch: feature/my-op-fix
      dirty: true
    patches: []
```

Release/reproducible locks should require:

- no dirty local overrides,
- exact commits for all components,
- exact third-party checksums,
- exact build args,
- artifact sha256,
- staging install file manifest.

### Profiles

Profiles should encode target hardware and workflow intent.

Examples:

```text
profiles/atlas-a2-910b-cann-dev.yaml
profiles/atlas-a2-910b-vllm.yaml
profiles/atlas-a2-910b-ops-dev.yaml
profiles/atlas-a2-910b-comm-dev.yaml
profiles/no-hardware-build-only.yaml
```

Profile fields:

```yaml
target:
  name: atlas-a2-910b
  soc: ascend910b
  soc_version: ascend910b1
  arch: aarch64
  os: openeuler-22.03

host_driver:
  readonly: true
  required_devices:
    - /dev/davinci0
    - /dev/davinci_manager
    - /dev/devmm_svm
    - /dev/hisi_hdc

cann:
  version: "9.0.0"
  toolkit_prefix: "$HOME/.hust_ascend_runtime/cann/bootstrap/Ascend"
  staging_prefix: "$HOME/.hust_ascend_runtime/cann/staging/Ascend"

workflow:
  default_install_strategy: staging_install
  allow_host_install: false
  allow_dirty: true
```

### Safety Rules for Shared Machines

Hard rules:

- Never uninstall, upgrade, or overwrite host driver.
- Never load/unload Ascend kernel modules.
- Never write to host `/usr/local/Ascend/cann-*` unless `host_install` is explicitly requested.
- Never source host CANN implicitly during build.
- Always print the effective `ASCEND_HOME_PATH`, `ASCEND_OPP_PATH`, `LD_LIBRARY_PATH`, and selected
  component source before build.
- Hardware smoke must support device selection, for example `ASCEND_RT_VISIBLE_DEVICES=0`.

### Upstream Contribution Flow

For larger component changes, the canonical change should live in the user's component fork, not in
`cann-stack`.

Use:

- `local_override` for active development,
- component fork branch for review,
- patch queue for temporary stack glue,
- lock file to reproduce the integrated test state.

Suggested workflow:

```text
develop in component fork
  -> build through cann-stack staging prefix
  -> smoke through cann-stack
  -> submit PR/MR to upstream component
  -> keep temporary cann-stack patch only if needed
  -> remove patch once upstream lands
  -> update lock to upstream commit/tag
```

`cann-stack` should be able to generate a compact integration report:

```bash
cann-stack report --since-lock
```

Report contents:

- changed components
- local overrides and dirty state
- patch list and checksums
- build artifacts
- smoke results
- host driver/toolkit versions

### MVP Command Surface

Minimum useful developer commands:

```bash
cann-stack fetch --profile <profile>
cann-stack status
cann-stack lock update
cann-stack doctor host-driver
cann-stack doctor build-env
cann-stack patch
cann-stack build [component]
cann-stack install [component] --prefix "$HOME/.hust_ascend_runtime/cann/staging/Ascend"
cann-stack run <recipe>
cann-stack clean build [component]
cann-stack report
```

## Doctor Plan

`doctor host-driver` should be read-only:

- `npu-smi info`
- device nodes existence and permissions
- `/usr/local/Ascend/driver/lib64`
- `hccn_tool` if communication tests are requested
- driver version info
- chip type and count

`doctor build-env` should check:

- clean environment wrapper
- Python, CMake, GCC
- toolkit bootstrap prefix
- `ASCEND_HOME_PATH`
- `ASCEND_OPP_PATH`
- `set_env.sh`
- required CMake packages
- third-party cache availability

`doctor stack` should check managed prefix:

- `libascendcl.so`
- `libruntime.so`
- `libmetadef.so`
- GE libraries
- ops install info
- HCCL/HCOMM/HIXL libraries if enabled
- Python imports for `torch`, `torch_npu`, `vllm`, `vllm_ascend`

## Suggested Verification Order

Start narrow and keep each package independently reproducible.

1. `manifest` and `release-management`
   - Fetch and parse component list.
   - Resolve refs to commits.
   - Generate initial lock.

2. Host driver doctor
   - Read-only checks only.
   - Confirm devices, driver libs, and `npu-smi`.

3. Toolkit bootstrap
   - Install or point to an isolated toolkit prefix.
   - Verify clean env sources only that prefix.

4. `runtime`
   - Build `package_only`.
   - Install into staging prefix.
   - Check key libraries and `share/info/runtime/version.info`.

5. `metadef`
   - Build against staged runtime.
   - Install into staging prefix.

6. `ge`
   - Build `ge_executor` first, then `ge_compiler`, then `dflow` if needed.
   - Keep install staging-only.

7. `asc-devkit`
   - Build or verify from toolkit.
   - Needed before serious ops work.

8. One small ops package
   - Prefer a custom single-op build from `ops-math` or `ops-nn`.
   - Use `--pkg --soc=ascend910b --ops=<small-op> --vendor_name=cannstack`.

9. Communication
   - `hcomm`, then `hccl`.
   - Hardware smoke only after package build succeeds.

10. `torch-npu`
    - Build wheel for a fixed PyTorch/CANN matrix.
    - Run minimal tensor `.npu()` smoke.

11. `vllm-ascend`
    - Build editable or wheel against the fixed matrix.
    - Run Qwen/Qwen3-0.6B smoke.

12. Optional extensions
    - `hixl`
    - `shmem`
    - `graph-autofusion`
    - `torchair`
    - `oam-tools`
    - `asc-tools`
    - `amct`
    - `cann-recipes-infer`

## Verification Log

Use this section to append actual package verification results.

Template:

```text
Date:
Component:
Source URL:
Requested ref:
Resolved commit:
CANN toolkit prefix:
Build command:
Install strategy:
Artifacts:
Result:
Failure mode:
Notes:
```
