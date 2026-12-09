// Host-operator VM configuration (never guest supplied). Strict key=value.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace brick64::vmm {

inline constexpr std::size_t kMaxConfigBytes = 4096;
inline constexpr std::size_t kMaxLine = 512;

enum class ConfigError : std::uint8_t {
  Ok, TooLarge, LineTooLong, Syntax, UnknownKey, DuplicateKey, BadValue, OutOfRange,
  MissingKey,
};
const char* to_string(ConfigError e) noexcept;

struct VmConfig {
  std::uint32_t vcpus = 1;
  std::uint32_t mem_mib = 128;
  std::string kernel;     // host path, opened before jailing
  std::string initrd;
  std::string cmdline = "console=ttyS0 panic=-1 printk.time=0";
  std::uint64_t seed = 0;
  std::uint32_t mem_max_mib = 256;   // cgroup memory.max
  std::uint32_t cpu_quota_pct = 100; // cgroup cpu.max
  std::uint32_t pids_max = 16;
};

struct ConfigResult {
  ConfigError error = ConfigError::Ok;
  std::size_t line = 0;
};

ConfigResult parse_config(std::string_view text, VmConfig& out);

}  // namespace brick64::vmm
