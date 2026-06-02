#include "kv_cache_repack_example.h"

enum class KvCacheRepackExampleTilingKey : uint32_t {
    TILING_KEY_FLOAT = 1,
};

template <uint32_t schMode>
__global__ __aicore__ void kv_cache_repack_example(
    GM_ADDR blockTable, GM_ADDR pages, GM_ADDR out, GM_ADDR workspace, GM_ADDR tiling)
{
    REGISTER_TILING_DEFAULT(KvCacheRepackExampleTilingData);
    GET_TILING_DATA_WITH_STRUCT(KvCacheRepackExampleTilingData, tilingData, tiling);
    if constexpr (schMode == static_cast<uint32_t>(KvCacheRepackExampleTilingKey::TILING_KEY_FLOAT)) {
        NsKvCacheRepackExample::KvCacheRepackExample<float> op;
        op.Init(blockTable, pages, out, workspace, tiling, &tilingData);
        op.Process();
    }
}
