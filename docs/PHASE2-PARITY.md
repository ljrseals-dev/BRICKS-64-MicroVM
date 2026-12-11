# Phase-2 parity evidence

**Baseline:** `904df4ac44fe8d106b5dbd9ceaf02acd034a7a07`  
**Recorded workflow:** [microvm-proof run 48323218727](https://github.com/ljrseals-dev/BRICKS-64-MicroVM/actions/runs/48323218727)  
**Workflow result:** `success`  
**Policy:** This record carries forward the existing successful run. It does not trigger or imply a rerun.

## Result

The portable Phase-2 validation represented by the recorded CI run is **PASS**. Full Phase-2 parity is **NOT YET QUALIFIED** because the KVM-dependent and pinned-kernel stages were not executed. A portable CI pass must not be promoted into a claim that the guest runtime, guest ABI, or kernel/rootfs pipeline passed.

## Evidence matrix

| Area | Evidence / required proof | Status |
|---|---|---|
| Protocol framing and validation | `ctest --preset unit` in the recorded workflow | **PASS** |
| Host POSIX/system boundary | Sanitizer-enabled `sys_boundary` test in the recorded workflow | **PASS** |
| Host configuration and isolation unit checks | Unit CTest suite, including configuration and seccomp checks | **PASS** |
| Firecracker API transport | Sanitizer-enabled `firecracker_transport` CTest using a local mock AF_UNIX server | **PASS — mock transport only** |
| Kernel configuration policy | `scripts/verify-kernel.sh --audit-fragments-only` | **PASS — static audit only** |
| Fuzz harnesses | Fuzz target build and configured smoke runs in CI | **PASS — smoke scope only** |
| Raw-KVM guest boot and lifecycle | Full `scripts/proof-gate.sh` on a host with readable `/dev/kvm` | **NOT RUN** |
| In-guest ABI parity (M6) | One executable guest test for every row in `docs/ABI-CONTRACT.md`, via `tests/abi/run-abi.sh` | **NOT RUN** — guest test binary is not present; runner returns skip code 77 |
| Kernel source/build parity (M3) | Build both locked tracks from signature-verified offline source archives and approved configs | **BLOCKED** — `kernel.lock` still contains `PIN_REQUIRED` placeholders |
| Rootfs reproducibility (M4) | Build twice from the same qualified release inputs and compare outputs | **NOT RUN** in the recorded workflow |
| Cold-boot determinism (M6/M7) | Ten KVM cold boots and matching normalized console hashes | **NOT RUN** — requires KVM and prepared artifacts |
| Baseline/candidate benchmarks (M7) | Both benchmark manifests and threshold comparison report | **NOT RUN** |

## What the PASS means

The successful run establishes that the portable sanitizer/unit checks, host boundary checks, mock Firecracker transport test, static kernel-fragment audit, and configured fuzz smoke stage passed at the baseline commit above.

It does **not** establish:
- that a real Firecracker process booted a guest;
- that the raw-KVM backend booted a Linux guest;
- that any in-guest ABI test passed;
- that either kernel track was built from verified, pinned source;
- that rootfs reproducibility, cold-boot determinism, or benchmark thresholds passed.

The workflow currently leaves the full KVM proof job commented out. The full proof gate also exits with skip code 77 when `/dev/kvm` is unavailable. Kernel builds independently refuse the current placeholder pins.

## Acceptance rule

Keep the overall Phase-2 parity label at **NOT QUALIFIED** until all applicable rows above have fresh, attributable evidence from the required environment. Do not convert skipped, blocked, mock-only, or static-audit results into runtime parity passes.

The owner retains final authority to approve, reject, override, suspend, resume, or revoke any delegated action. No parity report authorizes an unattended host change or an automatic kernel upgrade.
