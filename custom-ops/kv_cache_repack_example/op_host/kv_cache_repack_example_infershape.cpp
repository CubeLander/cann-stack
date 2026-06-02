#include "log/log.h"
#include "register/op_impl_registry.h"

namespace ops {
static constexpr int64_t IDX_0 = 0;

static ge::graphStatus InferShapeKvCacheRepackExample(gert::InferShapeContext* context)
{
    OP_LOGD(context->GetNodeName(), "Begin InferShapeKvCacheRepackExample");

    const gert::Shape* outShape = context->GetOutputShape(IDX_0);
    OP_CHECK_NULL_WITH_CONTEXT(context, outShape);

    OP_LOGD(context->GetNodeName(), "End InferShapeKvCacheRepackExample");
    return ge::GRAPH_SUCCESS;
}

IMPL_OP_INFERSHAPE(KvCacheRepackExample).InferShape(InferShapeKvCacheRepackExample);
} // namespace ops
