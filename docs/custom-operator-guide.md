# Custom Operator Authoring Guide

This guide covers the path from a new CANN operator to a callable
`torch.ops` entry and then into vLLM Ascend.

The practical path has three layers:

```text
CANN custom op package  op definition, tiling, kernel, aclnn API
torch binding           C++/Python wrapper exposed as torch.ops.*
vLLM integration         call site or CustomOp replacement inside vLLM Ascend
```

Use this together with `docs/operator-workflow.md`, which explains overlays,
runtime activation, and rollback.

## Start From a Contract

Define the Python-facing contract first:

```python
def add_example(x1: torch.Tensor, x2: torch.Tensor) -> torch.Tensor:
    ...
```

Write down:

- input tensors, output tensors, and scalar attributes
- supported dtypes and formats
- whether the op mutates an input
- dynamic-shape behavior
- expected fallback or reference implementation for tests
- where vLLM will call it

This contract should map cleanly to both the CANN `aclnn*` API and the
`torch.ops` schema.

## CANN Operator Structure

Use the checked-out CANN source example as the minimum template:

```text
$HOME/.hust_ascend_runtime/repos/cann-8.5.0/ops/ops-transformer/examples/add_example
```

Important files:

```text
op_host/add_example_def.cpp       OpDef inputs, outputs, dtype, format, SOC config
op_host/add_example_infershape.cpp
op_host/add_example_tiling.cpp    tiling data, tiling key, block dim, workspace
op_kernel/add_example.cpp         __global__ __aicore__ kernel entry
op_kernel/add_example.h           AscendC kernel implementation
op_kernel/*tiling*.h              tiling data and key definitions
examples/test_aclnn_add_example.cpp
```

The operator definition registers the op and points CANN at the kernel entry:

```cpp
class AddExample : public OpDef {
public:
    explicit AddExample(const char* name) : OpDef(name) {
        this->Input("x1").ParamType(REQUIRED)
            .DataType({ge::DT_FLOAT, ge::DT_INT32})
            .Format({ge::FORMAT_ND, ge::FORMAT_ND})
            .UnknownShapeFormat({ge::FORMAT_ND, ge::FORMAT_ND})
            .AutoContiguous();
        this->Input("x2").ParamType(REQUIRED)
            .DataType({ge::DT_FLOAT, ge::DT_INT32})
            .Format({ge::FORMAT_ND, ge::FORMAT_ND})
            .UnknownShapeFormat({ge::FORMAT_ND, ge::FORMAT_ND})
            .AutoContiguous();
        this->Output("y").ParamType(REQUIRED)
            .DataType({ge::DT_FLOAT, ge::DT_INT32})
            .Format({ge::FORMAT_ND, ge::FORMAT_ND})
            .UnknownShapeFormat({ge::FORMAT_ND, ge::FORMAT_ND})
            .AutoContiguous();

        OpAICoreConfig aicoreConfig;
        aicoreConfig.DynamicCompileStaticFlag(true)
            .DynamicFormatFlag(false)
            .DynamicRankSupportFlag(true)
            .DynamicShapeSupportFlag(true)
            .NeedCheckSupportFlag(false)
            .ExtendCfgInfo("opFile.value", "add_example");
        this->AICore().AddConfig("ascend910b", aicoreConfig);
    }
};
OP_ADD(AddExample);
```

The tiling file computes execution metadata and registers the tiling function:

```cpp
static ge::graphStatus AddExampleTilingFunc(gert::TilingContext* context) {
    // Validate shapes and dtypes.
    // Fill AddExampleTilingData.
    // Set block dim and tiling key.
    return ge::GRAPH_SUCCESS;
}

IMPL_OP_OPTILING(AddExample)
    .Tiling(AddExampleTilingFunc)
    .TilingParse<AddExampleCompileInfo>(TilingParseForAddExample);
```

The kernel entry consumes the generated tiling data:

```cpp
template <uint32_t schMode>
__global__ __aicore__ void add_example(
    GM_ADDR x, GM_ADDR y, GM_ADDR z, GM_ADDR workspace, GM_ADDR tiling) {
    REGISTER_TILING_DEFAULT(AddExampleTilingData);
    GET_TILING_DATA_WITH_STRUCT(AddExampleTilingData, tilingData, tiling);
    NsAddExample::AddExample<float> op;
    op.Init(x, y, z, &tilingData);
    op.Process();
}
```

## AscendC Kernel Work Model

The `op_kernel/add_example.h` implementation is a compact example of the
AscendC dataflow used by many elementwise kernels:

```text
GM input          global memory tensor for the whole input
block offset      per-AICore slice selected by GetBlockIdx()
CopyIn            GM -> UB local tensor
Compute           vector instruction over UB local tensors
CopyOut           UB local tensor -> GM output
```

Each AICore owns one slice of the input. In `Init`, the example computes:

```cpp
blockLength_ = tilingData->totalLength / AscendC::GetBlockNum();
tileNum_ = tilingData->tileNum;
tileLength_ = blockLength_ / tileNum_ / BUFFER_NUM;
```

Then it binds the current core's GM window:

```cpp
inputGMX.SetGlobalBuffer((__gm__ T*)x + blockLength_ * AscendC::GetBlockIdx(),
                         blockLength_);
```

The important mental model is that `TQue` is not a cross-core work queue. It is
a per-core pipeline queue between local stages. `DataCopy` moves bytes between
GM and UB, while `EnQue` and `DeQue` publish and consume UB buffers between
pipeline stages.

The example's three stages are:

```cpp
void CopyIn(int32_t progress) {
    LocalTensor<T> xLocal = inputQueueX.AllocTensor<T>();
    LocalTensor<T> yLocal = inputQueueY.AllocTensor<T>();
    DataCopy(xLocal, inputGMX[progress * tileLength_], tileLength_);
    DataCopy(yLocal, inputGMY[progress * tileLength_], tileLength_);
    inputQueueX.EnQue(xLocal);
    inputQueueY.EnQue(yLocal);
}

void Compute(int32_t progress) {
    LocalTensor<T> xLocal = inputQueueX.DeQue<T>();
    LocalTensor<T> yLocal = inputQueueY.DeQue<T>();
    LocalTensor<T> zLocal = outputQueueZ.AllocTensor<T>();
    Add(xLocal, yLocal, zLocal, tileLength_);
    outputQueueZ.EnQue(zLocal);
    inputQueueX.FreeTensor(xLocal);
    inputQueueY.FreeTensor(yLocal);
}

void CopyOut(int32_t progress) {
    LocalTensor<T> zLocal = outputQueueZ.DeQue<T>();
    DataCopy(outputGMZ[progress * tileLength_], zLocal, tileLength_);
    outputQueueZ.FreeTensor(zLocal);
}
```

`EnQue` matters because the queue owns buffer readiness and lifetime. After
`CopyIn` fills a UB tensor, `EnQue` makes it visible to `Compute`. `Compute`
uses `DeQue` to wait for a ready input buffer, writes an output UB tensor, and
then `EnQue`s that output for `CopyOut`. After a stage is done with a tensor,
it calls `FreeTensor` so the buffer can be reused.

`BUFFER_NUM = 2` is the double-buffer shape. The loop count is
`tileNum_ * BUFFER_NUM`, so each logical tile is split across two pipeline
buffers. In a real kernel this lets DMA and vector compute overlap when the
scheduler can pipeline the stages:

```text
buffer 0: CopyIn tile N+1 while Compute tile N while CopyOut tile N-1
buffer 1: alternating storage for the next in-flight tile
```

The template keeps the arithmetic simple and assumes the total length divides
cleanly by block count, tile count, and buffer count. Production kernels should
add tail handling, alignment checks, dtype/format constraints, and shape
validation in tiling and host-side checks.

The generated or packaged API is the `aclnn*` pair:

```cpp
aclnnAddExampleGetWorkspaceSize(x1, x2, y, &workspaceSize, &executor);
aclnnAddExample(workspace, workspaceSize, executor, stream);
```

## Build and Install the CANN Op

Build and install one example op into the active overlay:

```bash
scripts/cann-stack-build-ops ops-transformer --ops add_example
```

The package is installed under:

```text
$HOME/.hust_ascend_runtime/overlays/current/opp/vendors/<vendor>
```

Re-enter the runtime:

```bash
eval "$(scripts/cann-stack-vllm-env)"
scripts/cann-stack-doctor --vllm
```

Check that `ASCEND_CUSTOM_OPP_PATH` contains the overlay vendor path.

## Test the CANN API First

Before touching PyTorch or vLLM, run an ACLNN-level test. The local template is:

```text
ops/ops-transformer/examples/add_example/examples/test_aclnn_add_example.cpp
```

That test shows the raw flow:

```cpp
aclInit(nullptr);
aclrtSetDevice(deviceId);
aclrtCreateStream(&stream);

aclTensor* x1 = ...;
aclTensor* x2 = ...;
aclTensor* y = ...;

uint64_t workspaceSize = 0;
aclOpExecutor* executor = nullptr;
aclnnAddExampleGetWorkspaceSize(x1, x2, y, &workspaceSize, &executor);
aclnnAddExample(workspaceAddr, workspaceSize, executor, stream);
aclrtSynchronizeStream(stream);
```

Only move to `torch.ops` after this level works.

## Add a Torch Binding

To call the custom CANN op from PyTorch, add a C++ binding that:

1. Accepts `at::Tensor` inputs.
2. Allocates output tensors.
3. Converts tensors to ACLNN arguments.
4. Calls the `aclnn*GetWorkspaceSize` and `aclnn*` pair on the current NPU
   stream.
5. Registers a `torch.ops` schema.

vLLM Ascend already has the pattern in its source checkout:

```text
<vllm-ascend>/csrc/torch_binding.cpp
<vllm-ascend>/csrc/aclnn_torch_adapter/op_api_common.h
```

The key helper is `EXEC_NPU_CMD(aclnnApiName, ...)`, which looks up the ACLNN
symbol from the active op-api library, allocates workspace, and runs the op on
`c10_npu::getCurrentNPUStream()`.

A minimal binding has this shape:

```cpp
#include <torch/library.h>
#include "aclnn_torch_adapter/op_api_common.h"

namespace my_ops {

at::Tensor add_example(const at::Tensor& x1, const at::Tensor& x2) {
    TORCH_CHECK(x1.sizes() == x2.sizes(), "shape mismatch");
    at::Tensor y = at::empty_like(x1);
    EXEC_NPU_CMD(aclnnAddExample, x1, x2, y);
    return y;
}

}  // namespace my_ops

TORCH_LIBRARY(_C_myops, ops) {
    ops.def("add_example(Tensor x1, Tensor x2) -> Tensor");
    ops.impl("add_example", torch::kPrivateUse1, &my_ops::add_example);
}
```

After the extension module is imported, Python can call:

```python
torch.ops._C_myops.add_example(x1, x2)
```

For code that lives inside `vllm-ascend`, the existing namespace is
`_C_ascend`, loaded by:

```python
import vllm_ascend.vllm_ascend_C
```

Existing vLLM Ascend Python wrappers call it like:

```python
torch.ops._C_ascend.npu_add_rms_norm_bias(...)
torch.ops._C_ascend.npu_moe_init_routing_custom(...)
```

## Add a Meta or Fake Implementation

vLLM uses `torch.compile` and ACL graph capture. A custom op needs a fake or
Meta implementation so tracing can infer shapes without running the real NPU
kernel.

For a C++ registered op, add a Python Meta registration:

```python
import torch
from torch.library import Library

lib = Library("_C_myops", "IMPL")

def add_example_meta(x1: torch.Tensor, x2: torch.Tensor):
    return torch.empty_like(x1)

lib.impl("add_example", add_example_meta, "Meta")
```

For vLLM-level Python custom ops, use `direct_register_custom_op`:

```python
import torch
from vllm.utils.torch_utils import direct_register_custom_op

def _add_example_impl(x1: torch.Tensor, x2: torch.Tensor):
    return torch.ops._C_myops.add_example(x1, x2)

def _add_example_fake(x1: torch.Tensor, x2: torch.Tensor):
    return torch.empty_like(x1)

direct_register_custom_op(
    op_name="my_add_example",
    op_func=_add_example_impl,
    fake_impl=_add_example_fake,
    mutates_args=[],
    dispatch_key="PrivateUse1",
)
```

That exposes:

```python
torch.ops.vllm.my_add_example(x1, x2)
```

If the operator mutates an input, mark it in both the `torch.ops` schema and
`mutates_args`.

## Wire It Into vLLM Ascend

There are two common integration points.

### Direct Call in an Existing Ascend Layer

If the operator is an implementation detail of an Ascend layer, add a small
Python wrapper and call it from `vllm_ascend/ops/...`.

Example shape:

```python
def add_example(x1: torch.Tensor, x2: torch.Tensor) -> torch.Tensor:
    return torch.ops._C_myops.add_example(x1, x2)
```

Then call that wrapper from the relevant vLLM Ascend layer implementation.

### Replace a vLLM CustomOp Class

If the operator replaces a vLLM layer-level operation, follow the
`register_ascend_customop` pattern in `vllm_ascend/utils.py`:

```python
from vllm.model_executor.custom_op import CustomOp

class AscendMyOp(CustomOp):
    def forward(self, x1: torch.Tensor, x2: torch.Tensor) -> torch.Tensor:
        return torch.ops._C_myops.add_example(x1, x2)

CustomOp.register_oot(_decorated_op_cls=AscendMyOp, name="MyOp")
```

Existing vLLM Ascend registers replacements for layer names such as
`RMSNorm`, `FusedMoE`, `RotaryEmbedding`, and linear layers.

The current managed host environment installs `vllm-ascend==0.13.0` as a Python
package. For persistent C++ binding work, use a vLLM Ascend source checkout and
install it editable into the managed vLLM environment after the binding changes
are in place.

## End-to-End Smoke

Use a small NPU tensor test before vLLM:

```bash
eval "$(scripts/cann-stack-vllm-env)"
python - <<'PY'
import torch
import torch_npu
import my_extension  # imports the TORCH_LIBRARY registration

torch.npu.set_device(0)
x1 = torch.ones((32, 4, 4, 4), device="npu", dtype=torch.float32)
x2 = torch.ones_like(x1)
y = torch.ops._C_myops.add_example(x1, x2)
torch.npu.synchronize()
torch.testing.assert_close(y.cpu(), torch.full_like(y.cpu(), 2.0))
print("ok", y.shape, y.dtype)
PY
```

Then run the TraceLoom vLLM smoke from `docs/operator-workflow.md`.

## Debug Checklist

If the op is not found:

- confirm the extension module was imported before `torch.ops.*` access
- confirm the CANN package was installed under `$OVERLAY/opp/vendors`
- confirm `ASCEND_CUSTOM_OPP_PATH` points at that vendor directory
- confirm `LD_LIBRARY_PATH` includes the vendor `op_api/lib`
- confirm the ACLNN symbol names match the C++ binding

If `torch.compile` or ACL graph capture fails:

- add or fix the Meta/fake implementation
- verify mutating arguments are marked correctly
- avoid data-dependent Python control flow around the custom op

If a built-in operator starts failing, check that `ASCEND_OPP_PATH` still points
at the official staging OPP, not the overlay view.
