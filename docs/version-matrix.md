# Version Matrix

This file records the vLLM Ascend stack line we intentionally target.

## Confirmed Lines

| vllm-ascend line | CANN | NNAL | torch | torch-npu | Source |
| --- | --- | --- | --- | --- | --- |
| `v0.13.0` | `8.5.0` | `8.5.0` | `2.8.0` | `2.8.0` | https://docs.vllm.ai/projects/ascend/en/v0.13.0/installation.html |
| `v0.18.0` | `9.0.0` | `9.0.0` | `2.9.0` | `2.9.0.post2` | https://docs.vllm.ai/projects/ascend/en/v0.18.0/installation.html |
| `latest/main` on 2026-05-28 | `9.0.0` | `9.0.0` | `2.10.0` | `2.10.0` | https://docs.vllm.ai/projects/ascend/en/latest/installation.html |

## Decision

The first runnable profile is `profiles/atlas-a2-910b-vllm-v0.13.0.env`.
It targets `vllm-ascend v0.13.0`, where `CANN == 8.5.0` is the documented
requirement. Do not generalize that to newer vllm-ascend lines.
