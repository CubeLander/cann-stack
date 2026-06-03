# Custom Operators

This directory is the source of truth for cann-stack-maintained custom CANN
operators.

The CANN source checkout under `$HUST_ASCEND_RUNTIME_ROOT/repos` is only a
build host. Do not treat files edited there as durable project state. To rebuild
a custom op from this repository:

```bash
scripts/cann-stack-stage-custom-op --op kv_cache_repack_example
scripts/cann-stack-build-ops ops-transformer --ops kv_cache_repack_example
scripts/cann-stack-stage-custom-op --op kv_cache_repack_example --unstage
```

The staging command copies the op into the matching CANN source repo and patches
that repo's build entry point when needed. The build command packages and
installs the op into the active overlay OPP.

For fast single-op iteration, build without installing the `.run` package and
copy the build artifacts into a dedicated overlay vendor:

```bash
scripts/cann-stack-stage-custom-op --op kv_cache_block_gather
scripts/cann-stack-build-ops --no-install -j 8 ops-transformer --ops kv_cache_block_gather
scripts/cann-stack-install-built-custom-op --op kv_cache_block_gather
eval "$(scripts/cann-stack-env --overlay "$HOME/.hust_ascend_runtime/overlays/current")"
```

This avoids the CPack/preinstall path, which can still build shared package
components from existing ops even when `--ops` narrows the generated AscendC
kernel target. The installed vendor defaults to `custom_zz_<op>` so its
`libcust_opapi.so` is earlier than older custom vendors in `LD_LIBRARY_PATH`.

Run `--unstage` after building if you want the CANN source checkout to return to
a clean, disposable build-host state.

Runtime activation still uses:

```text
ASCEND_OPP_PATH         official staging OPP
ASCEND_CUSTOM_OPP_PATH  overlay custom vendor OPP
```

That means the runtime does not need the CANN source checkout after the custom
operator package has been installed.

## KvCacheBlockGather Benchmark

`kv_cache_block_gather` benchmarks mapped-host random page gather into HBM and
compares it with host-driven per-page copies:

```bash
eval "$(scripts/cann-stack-env --overlay "$HOME/.hust_ascend_runtime/overlays/current")"
g++ -std=c++17 -O2 \
  cann-stack/custom-ops/kv_cache_block_gather/benchmarks/kv_cache_block_gather_benchmark.cpp \
  -I"$ASCEND_HOME_PATH/include" \
  -I"$HOME/.hust_ascend_runtime/overlays/current/opp/vendors/custom_zz_kv_cache_block_gather/op_api/include" \
  -L"$ASCEND_HOME_PATH/lib64" \
  -L"$HOME/.hust_ascend_runtime/overlays/current/opp/vendors/custom_zz_kv_cache_block_gather/op_api/lib" \
  -Wl,-rpath,"$ASCEND_HOME_PATH/lib64" \
  -Wl,-rpath,"$HOME/.hust_ascend_runtime/overlays/current/opp/vendors/custom_zz_kv_cache_block_gather/op_api/lib" \
  -lascendcl -lnnopbase -lcust_opapi \
  -o /tmp/kv_cache_block_gather_benchmark

/tmp/kv_cache_block_gather_benchmark 0 \
  --num-pages 4096 \
  --selected-blocks 4096 \
  --elems-per-block 16384 \
  --src-pattern random \
  --dst-pattern random \
  --warmup 3 \
  --iters 10
```
