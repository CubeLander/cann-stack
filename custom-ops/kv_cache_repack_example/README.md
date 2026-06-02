# kv_cache_repack_example

Milestone custom op for probing direct mapped-host reads from an AscendC kernel.

The verified data path is:

```text
mapped host region -> device-visible pointer -> aclTensor pages
HBM block_table -> AscendC page offset -> CopyIn -> UB -> CopyOut -> HBM dst
```

The op takes:

```text
block_table  int32 tensor in HBM, shape [selected_blocks]
pages        float tensor, shape [num_pages, elems_per_block]
out          float tensor in HBM, shape [selected_blocks, elems_per_block]
```

`pages` can point either to HBM or to a host allocation registered with
`aclrtHostRegister(..., ACL_HOST_REGISTER_MAPPED, &device_ptr)`. The kernel
does not consume a second-level pointer table; it reads source page ids from
`block_table` and computes offsets inside the single `pages` tensor.

Build and install through the CANN `ops-transformer` package host:

```bash
scripts/cann-stack-stage-custom-op --op kv_cache_repack_example
scripts/cann-stack-build-ops ops-transformer --ops kv_cache_repack_example
scripts/cann-stack-stage-custom-op --op kv_cache_repack_example --unstage
```

After installation, build and run the smoke from the repository root:

```bash
eval "$(cann-stack/scripts/cann-stack-env --overlay "$HOME/.hust_ascend_runtime/overlays/current")"
CUSTOM_OPP="${ASCEND_CUSTOM_OPP_PATH%%:*}"
g++ -std=c++17 cann-stack/drafts/kv-cache-repack-example-smoke.cpp \
  -I"$ASCEND_HOME_PATH/include" \
  -I"$CUSTOM_OPP/op_api/include" \
  -L"$ASCEND_HOME_PATH/lib64" \
  -L"$CUSTOM_OPP/op_api/lib" \
  -lascendcl -lnnopbase -lcust_opapi \
  -Wl,-rpath,"$ASCEND_HOME_PATH/lib64" \
  -Wl,-rpath,"$CUSTOM_OPP/op_api/lib" \
  -o /tmp/kv-cache-repack-example-smoke

/tmp/kv-cache-repack-example-smoke 0 \
  --num-pages 32 \
  --selected-blocks 64 \
  --elems-per-block 16384 \
  --pattern stride
```

Expected result:

```text
OK: repacked 64 host pages, 16384 floats/page through block table
```
