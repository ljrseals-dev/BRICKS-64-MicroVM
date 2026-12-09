#include "brick64/vmm/jailer.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace brick64::vmm {

namespace {
bool write_file(const char* path, const char* text) noexcept {
  const int fd = open(path, O_WRONLY | O_CLOEXEC);
  if (fd < 0) return false;
  const std::size_t n = std::strlen(text);
  const bool ok = write(fd, text, n) == static_cast<ssize_t>(n);
  close(fd);
  return ok;
}
}  // namespace

bool refuse_if_root() noexcept {
  if (geteuid() == 0 || getuid() == 0) { errno = EPERM; return false; }
  return true;
}

bool scrub_environment() noexcept {
  if (clearenv() != 0) return false;
  umask(077);
  return prctl(PR_SET_DUMPABLE, 0) == 0 && prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0;
}

bool apply_rlimits() noexcept {
  const rlimit zero{0, 0};
  const rlimit nofile{32, 32};
  const rlimit nproc{1, 1};
  return setrlimit(RLIMIT_CORE, &zero) == 0 && setrlimit(RLIMIT_NOFILE, &nofile) == 0 &&
         setrlimit(RLIMIT_NPROC, &nproc) == 0 && setrlimit(RLIMIT_FSIZE, &zero) == 0;
}

bool enter_cgroup(const JailSpec& j) noexcept {
  if (j.cgroup.empty()) return true;   // operator chose not to delegate a cgroup
  char path[512], val[64];
  auto put = [&](const char* file, const char* v) {
    if (std::snprintf(path, sizeof(path), "%s/%s", j.cgroup.c_str(), file) >= static_cast<int>(sizeof(path))) return false;
    return write_file(path, v);
  };
  std::snprintf(val, sizeof(val), "%u", j.mem_max_mib * 1024u * 1024u);
  if (!put("memory.max", val)) return false;
  if (!put("memory.swap.max", "0")) return false;
  std::snprintf(val, sizeof(val), "%u 100000", j.cpu_quota_pct * 1000u);
  if (!put("cpu.max", val)) return false;
  std::snprintf(val, sizeof(val), "%u", j.pids_max);
  if (!put("pids.max", val)) return false;
  std::snprintf(val, sizeof(val), "%d", getpid());
  return put("cgroup.procs", val);
}

bool enter_namespaces_and_pivot(const JailSpec& j) noexcept {
  const uid_t uid = getuid();
  const gid_t gid = getgid();
  if (unshare(CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWNET | CLONE_NEWIPC | CLONE_NEWUTS) != 0) return false;
  char map[64];
  if (!write_file("/proc/self/setgroups", "deny")) return false;
  std::snprintf(map, sizeof(map), "0 %u 1", uid);
  if (!write_file("/proc/self/uid_map", map)) return false;
  std::snprintf(map, sizeof(map), "0 %u 1", gid);
  if (!write_file("/proc/self/gid_map", map)) return false;

  if (mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0) return false;
  if (mount("tmpfs", j.root.c_str(), "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=64k,mode=0700") != 0) return false;
  if (chdir(j.root.c_str()) != 0) return false;
  if (mkdir("old", 0700) != 0) return false;
  if (syscall(SYS_pivot_root, ".", "old") != 0) return false;
  if (chdir("/") != 0) return false;
  if (umount2("/old", MNT_DETACH) != 0) return false;
  if (rmdir("/old") != 0) return false;
  if (mount(nullptr, "/", nullptr, MS_REMOUNT | MS_BIND | MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, nullptr) != 0) return false;
  // Drop all capabilities inside the user namespace too.
  for (int cap = 0; cap <= 63; ++cap) prctl(PR_CAPBSET_DROP, cap, 0, 0, 0);
  return true;
}

bool close_all_fds_except(std::span<const int> keep) noexcept {
  DIR* d = opendir("/proc/self/fd");
  int buf[256]; std::size_t n = 0;
  if (d) {
    const int dfd = dirfd(d);
    while (dirent* e = readdir(d)) {
      if (e->d_name[0] == '.') continue;
      const int fd = std::atoi(e->d_name);
      if (fd == dfd) continue;
      bool k = false;
      for (int x : keep) k = k || (x == fd);
      if (!k && n < 256) buf[n++] = fd;
    }
    closedir(d);
  } else {
    for (int fd = 0; fd < 1024 && n < 256; ++fd) {
      bool k = false;
      for (int x : keep) k = k || (x == fd);
      if (!k) buf[n++] = fd;
    }
  }
  for (std::size_t i = 0; i < n; ++i) close(buf[i]);
  return true;
}

}  // namespace brick64::vmm
