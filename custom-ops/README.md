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

Run `--unstage` after building if you want the CANN source checkout to return to
a clean, disposable build-host state.

Runtime activation still uses:

```text
ASCEND_OPP_PATH         official staging OPP
ASCEND_CUSTOM_OPP_PATH  overlay custom vendor OPP
```

That means the runtime does not need the CANN source checkout after the custom
operator package has been installed.
