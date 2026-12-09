#pragma once
#include <cstddef>
#include <span>

namespace brick64::vmm {

// Syscalls the VMM run loop needs after setup. Anything else: KILL_PROCESS.
std::span<const int> vmm_syscall_allowlist() noexcept;
bool install_seccomp(std::span<const int> allow) noexcept;

}  // namespace brick64::vmm
