// Forks a child, installs the VMM allowlist, calls a disallowed syscall
// (getpid) and expects SIGSYS. Returns 77 (skip) if seccomp is unavailable.
#include <csignal>
#include <cstdio>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include "brick64/vmm/seccomp.hpp"

int main() {
  const pid_t pid = fork();
  if (pid == 0) {
    if (!brick64::vmm::install_seccomp(brick64::vmm::vmm_syscall_allowlist())) _exit(77);
    syscall(SYS_getpid);
    _exit(0);   // reaching here means the filter did not fire
  }
  int st = 0;
  waitpid(pid, &st, 0);
  if (WIFEXITED(st) && WEXITSTATUS(st) == 77) { std::puts("seccomp: skipped"); return 77; }
  const bool killed = WIFSIGNALED(st) && WTERMSIG(st) == SIGSYS;
  std::puts(killed ? "seccomp: disallowed syscall killed (pass)" : "seccomp: FAIL");
  return killed ? 0 : 1;
}
