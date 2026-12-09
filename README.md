# BRICKS-64-MicroVM

Isolated Linux microVM runtime for the BRICK-64 LLM interpreter / tensor
workload. Child project of [`ljrseals-dev/Bricks-64`](https://github.com/ljrseals-dev/Bricks-64)
(baseline BRICK-OS v0.1.8); the C64-DOS simulator is not modified.

Goal: unikernel-like boundary, boot latency and footprint, with a **real
Linux kernel** and a **defined, tested ABI contract** (not "full POSIX").

- C++20 + CMake. No Rust, no telemetry, no network in the control plane.
- Raw KVM backend first; `Backend` interface ready for Firecracker.
- Logging: security events to stderr only. No content, no identifiers.

## Quick start (Linux)
```sh
cmake --preset asan-ubsan && cmake --build --preset asan-ubsan
ctest --preset unit                 # protocol, config, seccomp, kernel fragment audit
scripts/proof-gate.sh               # full gate; needs /dev/kvm + pinned kernels
```
Reports: `build/bench/report.json` and `report.csv`. Exit 0 = ACCEPT.

## Status
| Milestone | State |
|---|---|
| M0 architecture, contracts | done |
| M1 C++ foundation, config validation | done |
| M2 framed protocol, bounded buffers, fuzzers | done |
| M3 kernel pipeline | scripts done; versions must be pinned |
| M4 deterministic rootfs | done |
| M5 jailer/seccomp/cgroups | implemented; needs KVM-host validation |
| M6 ABI suite | contract written; in-guest tests pending |
| M7 benchmarks | harness done; needs KVM host |
| M8 LLM workload | not started |

See `docs/` for architecture, threat model, protocol, ABI contract, and upgrade policy.
