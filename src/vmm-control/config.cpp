#include "brick64/vmm/config.hpp"

#include <array>
#include <charconv>

namespace brick64::vmm {

const char* to_string(ConfigError e) noexcept {
  switch (e) {
    case ConfigError::Ok: return "ok";
    case ConfigError::TooLarge: return "too_large";
    case ConfigError::LineTooLong: return "line_too_long";
    case ConfigError::Syntax: return "syntax";
    case ConfigError::UnknownKey: return "unknown_key";
    case ConfigError::DuplicateKey: return "duplicate_key";
    case ConfigError::BadValue: return "bad_value";
    case ConfigError::OutOfRange: return "out_of_range";
    case ConfigError::MissingKey: return "missing_key";
  }
  return "unknown";
}

namespace {

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}

template <typename T>
ConfigError parse_uint(std::string_view v, T lo, T hi, T& out) {
  if (v.empty()) return ConfigError::BadValue;
  T tmp{};
  auto [p, ec] = std::from_chars(v.data(), v.data() + v.size(), tmp, 10);
  if (ec != std::errc{} || p != v.data() + v.size()) return ConfigError::BadValue;
  if (tmp < lo || tmp > hi) return ConfigError::OutOfRange;
  out = tmp;
  return ConfigError::Ok;
}

bool safe_path(std::string_view v) {
  if (v.empty() || v.front() != '/' || v.size() > 255) return false;
  for (char c : v) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                    c == '/' || c == '.' || c == '_' || c == '-';
    if (!ok) return false;
  }
  return v.find("..") == std::string_view::npos;
}

bool safe_cmdline(std::string_view v) {
  if (v.size() > 255) return false;
  for (char c : v) if (c < 0x20 || c > 0x7e) return false;
  return true;
}

enum Key : unsigned { kVcpus, kMem, kKernel, kInitrd, kCmdline, kSeed, kMemMax, kCpu, kPids, kKeyCount };
constexpr std::array<std::string_view, kKeyCount> kKeys = {
  "vcpus", "mem_mib", "kernel", "initrd", "cmdline", "seed", "mem_max_mib", "cpu_quota_pct", "pids_max"};

}  // namespace

ConfigResult parse_config(std::string_view text, VmConfig& out) {
  if (text.size() > kMaxConfigBytes) return {ConfigError::TooLarge, 0};
  VmConfig cfg;
  std::array<bool, kKeyCount> seen{};
  std::size_t lineno = 0;
  while (!text.empty()) {
    ++lineno;
    const auto nl = text.find('\n');
    std::string_view line = text.substr(0, nl);
    text = (nl == std::string_view::npos) ? std::string_view{} : text.substr(nl + 1);
    if (line.size() > kMaxLine) return {ConfigError::LineTooLong, lineno};
    line = trim(line);
    if (line.empty() || line.front() == '#') continue;
    const auto eq = line.find('=');
    if (eq == std::string_view::npos) return {ConfigError::Syntax, lineno};
    const auto key = trim(line.substr(0, eq));
    const auto val = trim(line.substr(eq + 1));
    unsigned k = kKeyCount;
    for (unsigned i = 0; i < kKeyCount; ++i) if (kKeys[i] == key) k = i;
    if (k == kKeyCount) return {ConfigError::UnknownKey, lineno};
    if (seen[k]) return {ConfigError::DuplicateKey, lineno};
    seen[k] = true;
    ConfigError e = ConfigError::Ok;
    switch (k) {
      case kVcpus: e = parse_uint<std::uint32_t>(val, 1, 1, cfg.vcpus); break;  // v0.1: 1 vCPU
      case kMem: e = parse_uint<std::uint32_t>(val, 32, 4096, cfg.mem_mib); break;
      case kKernel: if (!safe_path(val)) e = ConfigError::BadValue; else cfg.kernel = val; break;
      case kInitrd: if (!safe_path(val)) e = ConfigError::BadValue; else cfg.initrd = val; break;
      case kCmdline: if (!safe_cmdline(val)) e = ConfigError::BadValue; else cfg.cmdline = val; break;
      case kSeed: e = parse_uint<std::uint64_t>(val, 0, UINT64_MAX, cfg.seed); break;
      case kMemMax: e = parse_uint<std::uint32_t>(val, 32, 8192, cfg.mem_max_mib); break;
      case kCpu: e = parse_uint<std::uint32_t>(val, 1, 100, cfg.cpu_quota_pct); break;
      case kPids: e = parse_uint<std::uint32_t>(val, 1, 64, cfg.pids_max); break;
      default: e = ConfigError::UnknownKey;
    }
    if (e != ConfigError::Ok) return {e, lineno};
  }
  if (!seen[kKernel] || !seen[kInitrd]) return {ConfigError::MissingKey, 0};
  if (cfg.mem_max_mib < cfg.mem_mib) return {ConfigError::OutOfRange, 0};
  out = cfg;
  return {ConfigError::Ok, 0};
}

}  // namespace brick64::vmm
