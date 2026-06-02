#include <algorithm>
#include <cstdint>
#include <set>

#include "examples/kv_cache_repack_example/op_kernel/kv_cache_repack_example_tiling_data.h"
#include "examples/kv_cache_repack_example/op_kernel/kv_cache_repack_example_tiling_key.h"
#include "log/log.h"
#include "register/op_impl_kernel_registry.h"
#include "tiling_base/tiling_templates_registry.h"

namespace optiling {

namespace {
constexpr uint32_t WS_SYS_SIZE = 16U * 1024U * 1024U;
constexpr int64_t DEFAULT_TILE_ELEMS = 1024;
constexpr uint32_t IDX_BLOCK_TABLE = 0;
constexpr uint32_t IDX_PAGES = 1;
constexpr uint32_t IDX_OUT = 0;
} // namespace

struct KvCacheRepackExampleCompileInfo {
};

static ge::graphStatus GetPlatformInfo(gert::TilingContext* context, int64_t& coreNum)
{
    fe::PlatFormInfos* platformInfoPtr = context->GetPlatformInfo();
    OP_CHECK_NULL_WITH_CONTEXT(context, platformInfoPtr);
    auto ascendcPlatform = platform_ascendc::PlatformAscendC(platformInfoPtr);
    coreNum = ascendcPlatform.GetCoreNumAiv();
    OP_CHECK_IF(coreNum == 0, OP_LOGE(context, "coreNum is 0"), return ge::GRAPH_FAILED);
    return ge::GRAPH_SUCCESS;
}

static ge::graphStatus GetWorkspaceSize(gert::TilingContext* context)
{
    size_t* currentWorkspace = context->GetWorkspaceSizes(1);
    OP_CHECK_NULL_WITH_CONTEXT(context, currentWorkspace);
    currentWorkspace[0] = WS_SYS_SIZE;
    return ge::GRAPH_SUCCESS;
}

static ge::graphStatus GetShapeInfo(
    gert::TilingContext* context, int64_t& selectedBlocks, int64_t& elemsPerBlock)
{
    auto blockTableShape = context->GetInputShape(IDX_BLOCK_TABLE);
    OP_CHECK_NULL_WITH_CONTEXT(context, blockTableShape);
    auto pagesShape = context->GetInputShape(IDX_PAGES);
    OP_CHECK_NULL_WITH_CONTEXT(context, pagesShape);
    auto outShape = context->GetOutputShape(IDX_OUT);
    OP_CHECK_NULL_WITH_CONTEXT(context, outShape);

    auto blockTableStorageShape = blockTableShape->GetStorageShape();
    auto pagesStorageShape = pagesShape->GetStorageShape();
    auto outStorageShape = outShape->GetStorageShape();

    OP_CHECK_IF(blockTableStorageShape.GetDimNum() != 1,
        OP_LOGE(context, "block_table must be 1D, got %zuD", blockTableStorageShape.GetDimNum()),
        return ge::GRAPH_FAILED);
    OP_CHECK_IF(outStorageShape.GetDimNum() < 1,
        OP_LOGE(context, "out must have at least 1 dimension"), return ge::GRAPH_FAILED);

    selectedBlocks = blockTableStorageShape.GetDim(0);
    OP_CHECK_IF(selectedBlocks <= 0, OP_LOGE(context, "selectedBlocks must be positive"), return ge::GRAPH_FAILED);
    OP_CHECK_IF(outStorageShape.GetDim(0) != selectedBlocks,
        OP_LOGE(context, "out dim0 %ld must equal selectedBlocks %ld", outStorageShape.GetDim(0), selectedBlocks),
        return ge::GRAPH_FAILED);

    int64_t outElems = 1;
    for (size_t i = 0; i < outStorageShape.GetDimNum(); ++i) {
        outElems *= outStorageShape.GetDim(i);
    }
    OP_CHECK_IF(outElems % selectedBlocks != 0,
        OP_LOGE(context, "out element count %ld is not divisible by selectedBlocks %ld", outElems, selectedBlocks),
        return ge::GRAPH_FAILED);

    elemsPerBlock = outElems / selectedBlocks;
    OP_CHECK_IF(elemsPerBlock <= 0, OP_LOGE(context, "elemsPerBlock must be positive"), return ge::GRAPH_FAILED);
    OP_CHECK_IF(elemsPerBlock % 8 != 0,
        OP_LOGE(context, "elemsPerBlock %ld must be a multiple of 8 float elements for this smoke op", elemsPerBlock),
        return ge::GRAPH_FAILED);

    int64_t pageElems = 1;
    for (size_t i = 0; i < pagesStorageShape.GetDimNum(); ++i) {
        pageElems *= pagesStorageShape.GetDim(i);
    }
    OP_CHECK_IF(pageElems < elemsPerBlock,
        OP_LOGE(context, "pages element count %ld must be at least one block of %ld elements", pageElems, elemsPerBlock),
        return ge::GRAPH_FAILED);
    OP_CHECK_IF(pageElems % elemsPerBlock != 0,
        OP_LOGE(context, "pages element count %ld must be divisible by elemsPerBlock %ld", pageElems, elemsPerBlock),
        return ge::GRAPH_FAILED);

    return ge::GRAPH_SUCCESS;
}

static ge::graphStatus CheckDtypes(gert::TilingContext* context)
{
    auto pageDesc = context->GetInputDesc(IDX_PAGES);
    OP_CHECK_NULL_WITH_CONTEXT(context, pageDesc);
    auto blockTableDesc = context->GetInputDesc(IDX_BLOCK_TABLE);
    OP_CHECK_NULL_WITH_CONTEXT(context, blockTableDesc);
    auto outDesc = context->GetOutputDesc(IDX_OUT);
    OP_CHECK_NULL_WITH_CONTEXT(context, outDesc);

    OP_CHECK_IF(pageDesc->GetDataType() != ge::DT_FLOAT,
        OP_LOGE(context, "pages dtype must be float"), return ge::GRAPH_FAILED);
    OP_CHECK_IF(blockTableDesc->GetDataType() != ge::DT_INT32,
        OP_LOGE(context, "block_table dtype must be int32"), return ge::GRAPH_FAILED);
    OP_CHECK_IF(outDesc->GetDataType() != ge::DT_FLOAT,
        OP_LOGE(context, "out dtype must be float"), return ge::GRAPH_FAILED);
    return ge::GRAPH_SUCCESS;
}

static ge::graphStatus KvCacheRepackExampleTilingFunc(gert::TilingContext* context)
{
    int64_t coreNum = 0;
    OP_CHECK_IF(GetPlatformInfo(context, coreNum) != ge::GRAPH_SUCCESS,
        OP_LOGE(context, "GetPlatformInfo failed"), return ge::GRAPH_FAILED);
    OP_CHECK_IF(CheckDtypes(context) != ge::GRAPH_SUCCESS,
        OP_LOGE(context, "CheckDtypes failed"), return ge::GRAPH_FAILED);

    int64_t selectedBlocks = 0;
    int64_t elemsPerBlock = 0;
    OP_CHECK_IF(GetShapeInfo(context, selectedBlocks, elemsPerBlock) != ge::GRAPH_SUCCESS,
        OP_LOGE(context, "GetShapeInfo failed"), return ge::GRAPH_FAILED);
    OP_CHECK_IF(GetWorkspaceSize(context) != ge::GRAPH_SUCCESS,
        OP_LOGE(context, "GetWorkspaceSize failed"), return ge::GRAPH_FAILED);

    KvCacheRepackExampleTilingData* tiling = context->GetTilingData<KvCacheRepackExampleTilingData>();
    OP_CHECK_NULL_WITH_CONTEXT(context, tiling);
    OP_CHECK_IF(memset_s(tiling, sizeof(KvCacheRepackExampleTilingData), 0, sizeof(KvCacheRepackExampleTilingData)) != EOK,
        OP_LOGE(context, "set tiling data failed"), return ge::GRAPH_FAILED);
    tiling->selectedBlocks = selectedBlocks;
    tiling->elemsPerBlock = elemsPerBlock;
    tiling->tileElems = std::min<int64_t>(DEFAULT_TILE_ELEMS, elemsPerBlock);

    context->SetBlockDim(static_cast<uint32_t>(std::min<int64_t>(coreNum, selectedBlocks)));
    context->SetTilingKey(GET_TPL_TILING_KEY(KV_CACHE_REPACK_EXAMPLE_FLOAT_MODE));
    return ge::GRAPH_SUCCESS;
}

static ge::graphStatus TilingParseForKvCacheRepackExample(gert::TilingParseContext*)
{
    return ge::GRAPH_SUCCESS;
}

IMPL_OP_OPTILING(KvCacheRepackExample)
    .Tiling(KvCacheRepackExampleTilingFunc)
    .TilingParse<KvCacheRepackExampleCompileInfo>(TilingParseForKvCacheRepackExample);

} // namespace optiling
