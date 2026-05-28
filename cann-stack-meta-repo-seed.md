# CANN Stack Meta Repo Seed

这份文件是新仓库的种子说明。目标不是 fork CANN 上游仓库，也不是把所有
upstream 代码塞进一个 monorepo，而是做一个可复现的 source-based stack
orchestrator：用声明式配置拉取上游源码、固定版本、本地替换、应用补丁、按依赖顺序
编译，并跑通一个最小推理系统。

## Working Name

候选名：

- `cann-stack`
- `ascend-infer-stack`
- `cann-source-stack`
- `ascend-stack-lab`

建议第一版用 `cann-stack`。名字短，表达的是 CANN 组件栈，而不是某个单点框架。

## Problem

当前 Ascend/CANN 推理环境的主要成本不只是安装 CANN 包，而是整条链路缺少可复现的
版本、构建和验证入口：

- CANN runtime、GE、HCCL、算子库、torch-npu、vLLM-Ascend 等组件分散在多个上游。
- 组件之间存在隐式版本矩阵，文档和真实可编译组合经常不同步。
- 开发者自己的修改通常散落在本地 checkout 或 fork 中，很难和整栈验证绑定。
- 环境配置、编译步骤、驱动挂载、Python 依赖、模型 smoke test 依赖人工经验。
- 出问题时很难判断是 upstream ref、patch、编译参数、宿主机驱动还是运行时配置导致。

## Goal

做一个 meta repo，让用户从一份 stack 配置出发，可以完成：

```bash
cann-stack fetch --profile profiles/atlas-a2-vllm.yaml
cann-stack build
cann-stack doctor
cann-stack run smoke/qwen2.5-0.5b
```

第一阶段的目标是：

- 可配置 upstream URL 和 ref。
- 可用本地源码目录 override 任意组件。
- 可为任意组件挂 patch queue。
- 生成 lock file，记录实际使用的 commit、patch checksum、构建参数和镜像 digest。
- 统一构建目录和产物目录。
- 跑通一个最小推理 smoke test。
- 失败时输出足够明确的诊断信息，而不是只留一堆编译日志。

## Non-Goals

第一阶段明确不做：

- 不 fork 全部上游。
- 不承诺从裸机安装 NPU 驱动。宿主机驱动、固件、设备节点仍作为前置条件。
- 不同时覆盖训练、推理、算子开发、profiling 全部场景。
- 不一开始支持所有芯片和所有 OS。
- 不做通用包管理器。
- 不把大型模型、构建产物、profile 数据提交到仓库。

## MVP Scope

建议第一版只支持一条推理链路：

- 硬件：先选一类当前最容易拿到的 Ascend 机器，例如 Atlas A2 或 Atlas A3。
- 系统：固定一个 Linux 发行版和架构。
- 框架：优先选择 `vLLM-Ascend` 或 `Transformers + torch-npu`，不要同时做两条主线。
- 模型：使用一个小模型做 smoke test，另保留一个较大模型作为可选验证。
- 构建：先保证源码拉取、Python/C++ 依赖、torch-npu/vLLM 扩展编译和推理启动可复现。

MVP 验收标准：

- 新机器在宿主机驱动已安装、NPU 设备可见的前提下，可以按 README 从零拉源码、构建镜像、
  编译目标组件，并跑通 smoke test。
- `lock.yaml` 足以复现同一次构建。
- 修改某个组件的 `local_override` 后，重新构建会使用本地改动。
- patch 应用失败、ref 不存在、驱动不匹配、设备不可见、Python 依赖冲突等错误有明确提示。

## Repository Shape

建议新仓库结构：

```text
cann-stack/
  README.md
  stack.yaml
  lock.yaml
  profiles/
    atlas-a2-vllm.yaml
    atlas-a3-vllm.yaml
  components/
    README.md
  patches/
    runtime/
    ge/
    torch-npu/
    vllm-ascend/
  recipes/
    smoke/
      qwen2_5_0_5b.yaml
  docker/
    Dockerfile.builder
    Dockerfile.runtime
    compose.yaml
  scripts/
    cann-stack
  src/
    cann_stack/
      cli.py
      manifest.py
      lockfile.py
      fetch.py
      patch.py
      build.py
      doctor.py
      run.py
      graph.py
  docs/
    architecture.md
    component-contract.md
    troubleshooting.md
```

`components/` 是 checkout 工作区，不应该提交上游源码。可以提交
`components/README.md` 和 `.gitignore`，实际源码由 `fetch` 命令拉取。

## Manifest Design

`stack.yaml` 描述默认组件栈：

```yaml
schema: cann-stack/v1

workspace:
  source_dir: components
  build_dir: build
  install_dir: out/install
  cache_dir: .cache/cann-stack

toolchain:
  python: "3.11"
  cmake: ">=3.24"
  ninja: true

components:
  runtime:
    kind: git
    url: https://gitcode.com/cann/runtime.git
    ref: main
    patches:
      - patches/runtime/0001-example.patch
    build:
      type: cmake
      args:
        - -DCMAKE_BUILD_TYPE=Release

  ge:
    kind: git
    url: https://gitcode.com/cann/ge.git
    ref: main
    depends_on:
      - runtime
    build:
      type: cmake

  torch_npu:
    kind: git
    url: https://gitee.com/ascend/pytorch.git
    ref: master
    depends_on:
      - runtime
      - ge
    local_override: null
    build:
      type: python
      command:
        - python
        - setup.py
        - bdist_wheel

  vllm_ascend:
    kind: git
    url: https://github.com/vllm-project/vllm-ascend.git
    ref: main
    depends_on:
      - torch_npu
    local_override: null
    build:
      type: python
      command:
        - pip
        - install
        - -e
        - .
```

`profiles/*.yaml` 覆盖硬件、系统、组件 ref 和运行参数：

```yaml
extends: ../stack.yaml

target:
  name: atlas-a2-vllm
  chip: ascend-910b
  os: ubuntu-22.04
  arch: aarch64

overrides:
  components:
    runtime:
      ref: v8.5.0
    ge:
      ref: v8.5.0
    vllm_ascend:
      ref: v0.9.0-ascend

runtime:
  devices:
    - /dev/davinci0
    - /dev/davinci_manager
    - /dev/devmm_svm
    - /dev/hisi_hdc
  mounts:
    - /usr/local/Ascend/driver/lib64:/usr/local/Ascend/driver/lib64:ro
    - /usr/local/bin/npu-smi:/usr/local/bin/npu-smi:ro
```

本地开发者覆盖文件建议命名为 `local.yaml`，默认不提交：

```yaml
overrides:
  components:
    vllm_ascend:
      local_override: ../vllm-ascend
    torch_npu:
      local_override: ../pytorch
```

## Lock File

`lock.yaml` 由工具生成，不手写。它记录解析后的精确状态：

```yaml
schema: cann-stack-lock/v1
generated_at: "2026-05-28T00:00:00Z"
profile: profiles/atlas-a2-vllm.yaml

components:
  runtime:
    url: https://gitcode.com/cann/runtime.git
    ref: v8.5.0
    commit: 0123456789abcdef
    patches:
      - path: patches/runtime/0001-example.patch
        sha256: abcdef

  vllm_ascend:
    url: https://github.com/vllm-project/vllm-ascend.git
    ref: v0.9.0-ascend
    commit: fedcba9876543210
    local_override: ../vllm-ascend
```

## Command Surface

建议 CLI：

```bash
cann-stack fetch --profile profiles/atlas-a2-vllm.yaml
cann-stack patch
cann-stack build
cann-stack build vllm_ascend
cann-stack doctor
cann-stack run smoke/qwen2_5_0_5b.yaml
cann-stack lock update
cann-stack clean build
```

各命令职责：

- `fetch`：解析 manifest/profile/local override，拉取或更新源码。
- `patch`：按组件应用 patch queue，并检测 patch 是否已应用或冲突。
- `build`：按依赖拓扑构建组件，产物进入统一 install dir。
- `doctor`：检查宿主机驱动、设备节点、CANN 环境变量、NPU SMI、Python、PyTorch、torch-npu。
- `run`：按 recipe 启动 smoke test 或推理服务。
- `lock`：生成、更新、校验 lock file。
- `clean`：清理 build/install/cache 中的可再生产物。

## Build Model

每个组件需要声明构建契约：

- source dir
- build dir
- install dir
- env
- dependencies
- configure command
- build command
- install command
- produced artifacts
- smoke validation

组件构建失败时，日志要落在稳定路径：

```text
logs/
  runtime/configure.log
  runtime/build.log
  torch_npu/build.log
  vllm_ascend/build.log
```

## Docker Strategy

第一版建议分 builder 和 runtime 两类镜像：

- builder 镜像：包含编译工具链、Python、CMake、Ninja、系统依赖、CANN 构建依赖。
- runtime 镜像：只包含运行推理所需产物、Python wheel、模型服务依赖。

宿主机驱动和设备节点仍通过挂载进入容器。这个边界必须在 README 里写清楚，避免误导用户
以为容器能替代驱动安装。

## Patch Strategy

patch queue 是 meta repo 的核心能力之一：

- 小修改优先以 patch 存在 meta repo 中。
- 长期修改可以放在开发者自己的 fork 或本地 override。
- patch 文件名使用序号和短描述。
- 每个 patch 旁边需要记录 upstream 目标 ref、原因、是否计划 upstream。

示例：

```text
patches/vllm-ascend/
  README.md
  0001-fix-build-with-cann-8-5.patch
  0002-add-smoke-test-env-guard.patch
```

## Smoke Tests

第一批 smoke test 不追求性能，只追求证明整栈可用：

- NPU device visible。
- `npu-smi info` 可用。
- Python 可 import `torch`、`torch_npu`、目标推理框架。
- 一个最小 tensor op 在 NPU 上执行成功。
- 一个小模型能完成一次 prefill + decode。
- 输出 token 文本和基本 latency 指标。

后续再加：

- 单机多卡 HCCL smoke。
- vLLM serving smoke。
- 关键融合算子存在性检查。
- profiler smoke。

## Risks

主要风险：

- 上游开源组件还在快速变化，构建接口可能频繁变。
- 某些关键二进制、驱动、固件、闭源依赖无法从源码重建。
- CANN 组件之间的真实版本矩阵不完整，需要靠实测积累。
- 不同芯片代际、OS、Python、PyTorch 组合会快速膨胀。
- 硬件 CI 成本高，没有 NPU 的普通 CI 只能覆盖 manifest、fetch、patch、无硬件 build。

应对方式：

- 第一版只支持一个 profile。
- lock file 必须严肃维护。
- 每次新增 profile 都要配套 smoke test。
- CI 分成无硬件 CI 和硬件 nightly。
- 文档明确哪些部分可源码构建，哪些部分是宿主机前置条件。

## First Milestone

里程碑 1：meta repo 骨架可运行。

- `stack.yaml`、`profiles/atlas-a2-vllm.yaml`、`local.yaml.example`。
- Python CLI 骨架。
- manifest merge 和 lock file 生成。
- git fetch/local override。
- patch apply/check。
- fake component build 测试。

里程碑 2：跑通 NPU doctor。

- 检查设备节点。
- 检查 driver path。
- 检查 `npu-smi info`。
- 检查 Python、PyTorch、torch-npu import。
- 输出 profile compatibility report。

里程碑 3：跑通第一条真实推理 smoke。

- 拉取目标上游版本。
- 构建或安装必要组件。
- 启动小模型推理。
- 生成 smoke report。

## Open Questions

- 第一条主线选 `vLLM-Ascend` 还是 `Transformers + torch-npu`？
- 第一版硬件 profile 选 Atlas A2 还是 Atlas A3？
- 是否需要同时支持 GitCode/Gitee/GitHub mirror fallback？
- lock file 是否提交到仓库，还是每个 profile 单独提交 lock？
- 构建产物用本地 `out/`，还是直接产出 wheel/deb/rpm/container image？
- 是否要把 TraceLoom profiler smoke 作为后续 recipe 接进来？

