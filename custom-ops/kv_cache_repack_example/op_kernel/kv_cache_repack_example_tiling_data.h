#ifndef KV_CACHE_REPACK_EXAMPLE_TILING_DATA_H
#define KV_CACHE_REPACK_EXAMPLE_TILING_DATA_H

#include <cstdint>

struct KvCacheRepackExampleTilingData {
    int64_t selectedBlocks;
    int64_t elemsPerBlock;
    int64_t tileElems;
};

#endif

