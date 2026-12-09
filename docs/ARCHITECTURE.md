# Architecture

```
 HOST (unprivileged user)                       |  GUEST (KVM, 1 vCPU, fixed RAM)
                                                |
 brick64-vmm                                    |  Linux (tinyconfig + fragments)
  ├ config   operator file, strict k=v          |   └ /sbin/init (static, PID 1)
  ├ jailer   no root, clearenv, rlimits,        |       ├ ro rootfs, proc hidepid=2
  │          cgroup v2, user/mnt/net/ipc/uts ns,|       ├ seeds RNG from cmdline seed
  │          pivot_root into empty tmpfs        |       └ b64-guest-agent
  ├ fds      opened BEFORE jail, rest closed    |            └ frame codec (shared)
  ├ kvm      VM, memory, bzImage loader, vCPU   |
  ├ seccomp  13-syscall allowlist, KILL default |
  └ run loop ── COM1 console (out only) ────────┼──▶ ttyS0
              ── COM2 agent frames  ◀═══════════╪══▶ agent   (bounded, CRC, seq)
              ── 0x0b64 boot markers ◀──────────┼─── init/agent
           ════ TRUST BOUNDARY: everything right of │ is hostile ════
```

## Modules
| Module | Path | Depends on |
|---|---|---|
| protocol (header-only) | `include/brick64/protocol` | nothing |
| vmm-control | `src/vmm-control`, `include/brick64/vmm` | protocol |
| guest-agent | `src/guest-agent` | protocol |
| kernel-profile | `kernel/` | nothing (data + scripts) |
| rootfs-builder | `rootfs/` | guest-agent, init binaries |
| verification | `src/verification`, `tests`, `fuzz`, `benchmarks`, `scripts` | all, read-only |

The protocol is the only shared code. Kernel changes cannot change it; a
protocol change needs a `kVersion` bump, and old peers fail closed.

## Determinism
We claim **invariant-verified** repeated cold boots, not bit-exact replay.
Controls: pinned seed via `brick64.seed=`, `nokaslr`, fixed clocksource,
RDRAND/RDSEED hidden from guest CPUID, 1 vCPU, no network, no real-time clock
dependence in the workload. The check hashes console output with timestamps
stripped.

## Milestones
M0 contracts · M1 C++ foundation · M2 guest bridge · M3 kernel pipeline ·
M4 rootfs · M5 isolation · M6 verification · M7 benchmarking · M8 LLM workload.
No automatic kernel upgrades, no unattended host changes.
