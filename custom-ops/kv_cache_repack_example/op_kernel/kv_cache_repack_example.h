#ifndef KV_CACHE_REPACK_EXAMPLE_H
#define KV_CACHE_REPACK_EXAMPLE_H

#include "kernel_operator.h"
#include "kernel_tiling/kernel_tiling.h"
#include "kv_cache_repack_example_tiling_data.h"
#include "kv_cache_repack_example_tiling_key.h"

namespace NsKvCacheRepackExample {

using namespace AscendC;

constexpr int32_t BUFFER_NUM = 2;

template <typename T>
class KvCacheRepackExample {
public:
    __aicore__ inline KvCacheRepackExample() {}

    __aicore__ inline void Init(GM_ADDR blockTable, GM_ADDR pages, GM_ADDR out,
        GM_ADDR workspace, GM_ADDR tiling,
        const KvCacheRepackExampleTilingData* tilingData);
    __aicore__ inline void Process();

private:
    __aicore__ inline void CopyBlock(int64_t dstBlockIdx);

private:
    TPipe pipe_;
    TQue<QuePosition::VECIN, BUFFER_NUM> inputQueue_;
    TQue<QuePosition::VECOUT, BUFFER_NUM> outputQueue_;

    GlobalTensor<int32_t> blockTableGM_;
    GlobalTensor<T> pagesGM_;
    GlobalTensor<T> outGM_;

    int64_t selectedBlocks_ = 0;
    int64_t elemsPerBlock_ = 0;
    int64_t tileElems_ = 0;
};

template <typename T>
__aicore__ inline void KvCacheRepackExample<T>::Init(
    GM_ADDR blockTable, GM_ADDR pages, GM_ADDR out, GM_ADDR workspace,
    GM_ADDR tiling, const KvCacheRepackExampleTilingData* tilingData)
{
    selectedBlocks_ = tilingData->selectedBlocks;
    elemsPerBlock_ = tilingData->elemsPerBlock;
    tileElems_ = tilingData->tileElems;
    (void)workspace;
    (void)tiling;

    blockTableGM_.SetGlobalBuffer((__gm__ int32_t*)blockTable, selectedBlocks_);
    pagesGM_.SetGlobalBuffer((__gm__ T*)pages);
    outGM_.SetGlobalBuffer((__gm__ T*)out, selectedBlocks_ * elemsPerBlock_);

    pipe_.InitBuffer(inputQueue_, BUFFER_NUM, tileElems_ * sizeof(T));
    pipe_.InitBuffer(outputQueue_, BUFFER_NUM, tileElems_ * sizeof(T));
}

template <typename T>
__aicore__ inline void KvCacheRepackExample<T>::CopyBlock(int64_t dstBlockIdx)
{
    int32_t srcPageIdx = blockTableGM_.GetValue(dstBlockIdx);
    int64_t srcBase = static_cast<int64_t>(srcPageIdx) * elemsPerBlock_;
    int64_t dstBase = dstBlockIdx * elemsPerBlock_;

    int64_t copied = 0;
    while (copied < elemsPerBlock_) {
        int64_t remain = elemsPerBlock_ - copied;
        int64_t copyElems = remain < tileElems_ ? remain : tileElems_;

        LocalTensor<T> inLocal = inputQueue_.AllocTensor<T>();
        DataCopy(inLocal, pagesGM_[srcBase + copied], copyElems);
        inputQueue_.EnQue(inLocal);

        inLocal = inputQueue_.DeQue<T>();
        LocalTensor<T> outLocal = outputQueue_.AllocTensor<T>();
        Adds(outLocal, inLocal, static_cast<T>(0), copyElems);
        outputQueue_.EnQue(outLocal);
        inputQueue_.FreeTensor(inLocal);

        outLocal = outputQueue_.DeQue<T>();
        DataCopy(outGM_[dstBase + copied], outLocal, copyElems);
        outputQueue_.FreeTensor(outLocal);

        copied += copyElems;
    }
}

template <typename T>
__aicore__ inline void KvCacheRepackExample<T>::Process()
{
    for (int64_t block = static_cast<int64_t>(AscendC::GetBlockIdx()); block < selectedBlocks_;
         block += static_cast<int64_t>(AscendC::GetBlockNum())) {
        CopyBlock(block);
    }
}

} // namespace NsKvCacheRepackExample

#endif
