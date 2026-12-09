# Guest ABI contract

The supported Linux ABI is exactly what is listed here. Everything else is
unsupported even if it happens to work. Each row maps to a kconfig reason
and (M6) an in-guest test.

| Feature | Kconfig | Reason | Test |
|---|---|---|---|
| ELF static & dynamic exec, `#!` scripts | BINFMT_ELF, BINFMT_SCRIPT | interpreter launch | abi/exec |
| futex, epoll, eventfd, POSIX timers | FUTEX, EPOLL, EVENTFD, POSIX_TIMERS | threads, event loops in runtime | abi/sync |
| mmap / shared memory | SHMEM, TMPFS | tensor buffers | abi/mmap |
| AF_UNIX sockets | NET, UNIX | local IPC only | abi/unix |
| proc, sys, devtmpfs | PROC_FS, SYSFS, DEVTMPFS | libc and runtime expectations | abi/fs |
| squashfs (zstd), initramfs (zstd) | SQUASHFS_ZSTD, RD_ZSTD | read-only rootfs | abi/rootfs |
| seccomp, user/pid/ipc/uts ns, cgroups | security.fragment | in-guest sandboxing of the model | abi/sandbox |

Not supported: AF_INET/AF_INET6, io_uring, BPF, userfaultfd, kernel modules,
kexec, block devices (raw-KVM v0.1), multiple vCPUs (v0.1).
