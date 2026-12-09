#pragma once
#include <cstdint>
#include <span>
#include <string>

namespace brick64::vmm {

struct JailSpec {
  std::string root;          // empty dir owned by host operator
  std::string cgroup;        // pre-delegated cgroup v2 dir, may be empty
  std::uint32_t mem_max_mib = 256;
  std::uint32_t cpu_quota_pct = 100;
  std::uint32_t pids_max = 16;
};

// Each step returns false and leaves errno set on failure. Caller aborts.
bool scrub_environment() noexcept;                       // clearenv, umask 077
bool apply_rlimits() noexcept;                           // no core, nofile, nproc
bool enter_cgroup(const JailSpec& j) noexcept;           // memory/cpu/pids caps
bool enter_namespaces_and_pivot(const JailSpec& j) noexcept; // userns,mntns,netns,ipc,uts + pivot_root
bool close_all_fds_except(std::span<const int> keep) noexcept;
bool refuse_if_root() noexcept;                          // supervisor must be unprivileged

}  // namespace brick64::vmm
