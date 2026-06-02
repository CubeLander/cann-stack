#include "log/log.h"
#include "register/op_impl_registry.h"

namespace ops {
static constexpr int64_t IDX_0 = 0;

static ge::graphStatus InferDataTypeKvCacheRepackExample(gert::InferDataTypeContext* context)
{
    OP_LOGD(context->GetNodeName(), "Begin InferDataTypeKvCacheRepackExample");
    context->SetOutputDataType(IDX_0, ge::DT_FLOAT);
    OP_LOGD(context->GetNodeName(), "End InferDataTypeKvCacheRepackExample");
    return ge::GRAPH_SUCCESS;
}

IMPL_OP(KvCacheRepackExample).InferDataType(InferDataTypeKvCacheRepackExample);
} // namespace ops
