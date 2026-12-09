#include <string_view>
#include "brick64/vmm/config.hpp"
extern "C" int LLVMFuzzerTestOneInput(const unsigned char* d, std::size_t n) {
  brick64::vmm::VmConfig c;
  const auto r = brick64::vmm::parse_config(std::string_view(reinterpret_cast<const char*>(d), n), c);
  if (r.error == brick64::vmm::ConfigError::Ok) {
    if (c.kernel.empty() || c.kernel.find("..") != std::string::npos) __builtin_trap();
    if (c.mem_mib > c.mem_max_mib || c.vcpus != 1) __builtin_trap();
  }
  return 0;
}
