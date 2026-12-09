# Threat model

Attacker: fully compromised guest (kernel and userspace). Asset: the host.

| STRIDE | Threat | Mitigation |
|---|---|---|
| Spoofing | Guest impersonates host messages / replays frames | Per-direction sequence tracker, no wrap, poison on mismatch |
| Tampering | Malformed or oversized frames | Length checked vs `kMaxPayload` before payload access; CRC32C; fixed 2-frame buffer |
| Tampering | Guest-supplied host paths | No message type carries a path; host files opened from operator config before jailing |
| Repudiation | Silent failures | Explicit `Status` enum; VMM exit codes; security events logged (no content) |
| Info disclosure | Host env / fds leak into VMM | `clearenv`, close all fds except allowlist, `PR_SET_DUMPABLE=0`, `MADV_DONTDUMP` |
| Info disclosure | Host RNG entropy read by guest | RDRAND/RDSEED hidden; guest seeded only from pinned seed |
| DoS | Memory / CPU / pid exhaustion | Fixed guest RAM; cgroup `memory.max`, `swap.max=0`, `cpu.max`, `pids.max`; run timeout |
| DoS | Port I/O flood | Per-exit size cap 4 KiB; RX overflow ⇒ protocol violation ⇒ VM stopped |
| Elevation | VMM escape via KVM bug | VMM is unprivileged, in user+mount+net ns, pivoted into empty ro tmpfs, seccomp KILL default |
| Elevation | Guest kernel modules / kexec / BPF | Disabled in kconfig and enforced by `denylist.txt` audit |
| Egress | Network | No NIC device; `CONFIG_INET=n`; VMM in empty net namespace |

Out of scope (v0.1): side channels (Spectre-class), host kernel hardening, physical access.
