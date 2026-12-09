// brick64-vmm: unprivileged supervisor + raw KVM VMM.
// Usage: brick64-vmm <vm.conf> <jail-root> [cgroup-dir] [--report out.json]
// Order: refuse root -> parse config -> open all host fds -> scrub env ->
// rlimits -> cgroup -> namespaces + pivot_root -> close fds -> create VM ->
// seccomp -> run. No network, no telemetry. Only security events go to stderr.
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#include "brick64/vmm/config.hpp"
#include "brick64/vmm/jailer.hpp"
#include "brick64/vmm/kvm_backend.hpp"
#include "brick64/vmm/seccomp.hpp"

using namespace brick64;

namespace {
[[noreturn]] void die(const char* what) {
  std::fprintf(stderr, "brick64-vmm: security: %s failed\n", what);
  _exit(2);
}
const char* result_name(vmm::RunResult r) {
  switch (r) {
    case vmm::RunResult::GuestShutdown: return "guest_shutdown";
    case vmm::RunResult::GuestHalt: return "guest_halt";
    case vmm::RunResult::Fault: return "fault";
    case vmm::RunResult::Timeout: return "timeout";
    case vmm::RunResult::ProtocolViolation: return "protocol_violation";
  }
  return "unknown";
}
}  // namespace

int main(int argc, char** argv) {
  vmm::BootTimeline tl;
  tl.mark(vmm::BootStage::VmmStart);
  if (argc < 3) { std::fprintf(stderr, "usage: brick64-vmm <vm.conf> <jail-root> [cgroup] [--report f]\n"); return 64; }
  if (!vmm::refuse_if_root()) die("refuse_if_root (run unprivileged)");

  const char* report_path = nullptr;
  const char* cgroup = "";
  for (int i = 3; i < argc; ++i) {
    if (std::strcmp(argv[i], "--report") == 0 && i + 1 < argc) report_path = argv[++i];
    else cgroup = argv[i];
  }

  char text[vmm::kMaxConfigBytes + 1];
  const int cfd = open(argv[1], O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (cfd < 0) die("open config");
  const ssize_t n = read(cfd, text, sizeof(text));
  close(cfd);
  if (n < 0 || static_cast<std::size_t>(n) > vmm::kMaxConfigBytes) die("config size");
  vmm::VmConfig cfg;
  const auto pr = vmm::parse_config(std::string_view(text, static_cast<std::size_t>(n)), cfg);
  if (pr.error != vmm::ConfigError::Ok) {
    std::fprintf(stderr, "brick64-vmm: config: %s at line %zu\n", vmm::to_string(pr.error), pr.line);
    return 65;
  }

  vmm::PreparedFds fds;
  fds.kvm = open("/dev/kvm", O_RDWR | O_CLOEXEC);
  fds.kernel = open(cfg.kernel.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  fds.initrd = open(cfg.initrd.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  fds.serial_out = STDOUT_FILENO;
  int rep = -1;
  if (report_path) rep = open(report_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (fds.kvm < 0) { std::fprintf(stderr, "brick64-vmm: /dev/kvm unavailable\n"); return 77; }
  if (fds.kernel < 0 || fds.initrd < 0) die("open kernel/initrd");

  vmm::JailSpec j;
  j.root = argv[2]; j.cgroup = cgroup;
  j.mem_max_mib = cfg.mem_max_mib; j.cpu_quota_pct = cfg.cpu_quota_pct; j.pids_max = cfg.pids_max;
  if (!vmm::scrub_environment()) die("scrub_environment");
  if (!vmm::apply_rlimits()) die("apply_rlimits");
  if (!vmm::enter_cgroup(j)) die("enter_cgroup");
  if (!vmm::enter_namespaces_and_pivot(j)) die("namespaces/pivot_root");
  const int keep[] = {STDOUT_FILENO, STDERR_FILENO, fds.kvm, fds.kernel, fds.initrd, rep};
  vmm::close_all_fds_except(keep);

  vmm::RawKvmBackend vm;
  if (!vm.create(cfg, fds)) die("kvm create");
  close(fds.kernel); close(fds.initrd);
  if (!vmm::install_seccomp(vmm::vmm_syscall_allowlist())) die("seccomp");

  const auto r = vm.run(30000, tl);
  if (rep >= 0) {
    char out[1024];
    const auto base = tl.ns[0];
    auto rel = [&](vmm::BootStage s) -> long long {
      const auto v = tl.ns[static_cast<std::size_t>(s)];
      return v ? static_cast<long long>((v - base) / 1000) : -1;
    };
    const int len = std::snprintf(out, sizeof(out),
      "{\"result\":\"%s\",\"boot_latency_us\":{\"kernel_entry\":%lld,\"init\":%lld,\"agent_ready\":%lld},"
      "\"shutdown_latency_us\":%lld,\"probe_rtt_us\":%llu,"
      "\"guest_clock_ns\":{\"ready\":%llu,\"shutdown_ack\":%llu,\"agent_runtime\":%llu},"
      "\"seccomp_allowlist\":%zu,\"seed\":%llu}\n",
      result_name(r), rel(vmm::BootStage::KernelEntry), rel(vmm::BootStage::InitStart),
      rel(vmm::BootStage::AgentReady),
      rel(vmm::BootStage::GuestShutdown) - rel(vmm::BootStage::ShutdownAck),
      static_cast<unsigned long long>(tl.probe_rtt_ns / 1000),
      static_cast<unsigned long long>(tl.guest_ready_ns),
      static_cast<unsigned long long>(tl.guest_shutdown_ns),
      static_cast<unsigned long long>(tl.guest_shutdown_ns >= tl.guest_ready_ns ? tl.guest_shutdown_ns - tl.guest_ready_ns : 0),
      vmm::vmm_syscall_allowlist().size(), static_cast<unsigned long long>(cfg.seed));
    if (len > 0) { ssize_t w = write(rep, out, static_cast<std::size_t>(len)); (void)w; }
  }
  if (r == vmm::RunResult::ProtocolViolation) std::fprintf(stderr, "brick64-vmm: security: protocol violation\n");
  return (r == vmm::RunResult::GuestShutdown || r == vmm::RunResult::GuestHalt) ? 0 : 1;
}
