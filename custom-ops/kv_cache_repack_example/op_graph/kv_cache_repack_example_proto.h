#ifndef OPS_OP_PROTO_INC_KV_CACHE_REPACK_EXAMPLE_H_
#define OPS_OP_PROTO_INC_KV_CACHE_REPACK_EXAMPLE_H_

#include "graph/operator_reg.h"
#include "graph/types.h"

namespace ge {

REG_OP(KvCacheRepackExample)
    .INPUT(block_table, TensorType({DT_INT32}))
    .INPUT(pages, TensorType({DT_FLOAT}))
    .OUTPUT(out, TensorType({DT_FLOAT}))
    .OP_END_FACTORY_REG(KvCacheRepackExample)

} // namespace ge

#endif // OPS_OP_PROTO_INC_KV_CACHE_REPACK_EXAMPLE_H_
