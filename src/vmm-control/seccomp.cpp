// Hand-built seccomp-BPF (no libseccomp). x86-64 only; fails closed on any
// other architecture. Default action: SECCOMP_RET_KILL_PROCESS.
#include "brick64/vmm/seccomp.hpp"

#include <array>
#include <cstddef>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>

namespace brick64::vmm {

namespace {
constexpr std::array kAllow = {
  SYS_ioctl,          // KVM_RUN and friends (vcpu/vm fds only by construction)
  SYS_read, SYS_write, SYS_pread64,
  SYS_close,
  SYS_clock_gettime,
  SYS_futex,
  SYS_rt_sigreturn, SYS_rt_sigprocmask,
  SYS_munmap, SYS_madvise,
  SYS_exit, SYS_exit_group,
};
}  // namespace

std::span<const int> vmm_syscall_allowlist() noexcept {
  static constexpr auto kInts = [] {
    std::array<int, kAllow.size()> a{};
    for (std::size_t i = 0; i < kAllow.size(); ++i) a[i] = static_cast<int>(kAllow[i]);
    return a;
  }();
  return kInts;
}

bool install_seccomp(std::span<const int> allow) noexcept {
  constexpr std::size_t kMax = 64;
  if (allow.size() > kMax) return false;
  sock_filter prog[kMax + 6];
  std::size_t n = 0;
  prog[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch));
  prog[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_X86_64, 1, 0);
  prog[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
  prog[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr));
  for (std::size_t i = 0; i < allow.size(); ++i) {
    // If equal: jump forward to the ALLOW at the end; else fall through.
    const auto jt = static_cast<unsigned char>(allow.size() - i);
    prog[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, static_cast<unsigned>(allow[i]), jt, 0);
  }
  prog[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
  prog[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
  sock_fprog fprog{static_cast<unsigned short>(n), prog};
  if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return false;
  return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &fprog) == 0;
}

}  // namespace brick64::vmm
