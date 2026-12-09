#include <cstdio>
#include "brick64/vmm/config.hpp"
using namespace brick64::vmm;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
static ConfigError e(const char* t) { VmConfig c; return parse_config(t, c).error; }

int main() {
  VmConfig c;
  const char* good = "# vm\nkernel=/opt/b64/bzImage\ninitrd=/opt/b64/initramfs.cpio\nmem_mib=128\nseed=42\n";
  CHECK(parse_config(good, c).error == ConfigError::Ok && c.mem_mib == 128 && c.seed == 42);
  CHECK(e("kernel=/a\n") == ConfigError::MissingKey);
  CHECK(e("kernel=/a\ninitrd=/b\nfoo=1\n") == ConfigError::UnknownKey);
  CHECK(e("kernel=/a\nkernel=/b\n") == ConfigError::DuplicateKey);
  CHECK(e("kernel=../etc/shadow\ninitrd=/b\n") == ConfigError::BadValue);
  CHECK(e("kernel=/a/../b\ninitrd=/b\n") == ConfigError::BadValue);
  CHECK(e("kernel=/a\ninitrd=/b\nmem_mib=99999\n") == ConfigError::OutOfRange);
  CHECK(e("kernel=/a\ninitrd=/b\nmem_mib=12x\n") == ConfigError::BadValue);
  CHECK(e("kernel=/a\ninitrd=/b\nvcpus=2\n") == ConfigError::OutOfRange);
  CHECK(e("kernel=/a\ninitrd=/b\nmem_mib=512\nmem_max_mib=256\n") == ConfigError::OutOfRange);
  CHECK(e("novalue\n") == ConfigError::Syntax);
  std::string huge(kMaxConfigBytes + 1, '#');
  CHECK(e(huge.c_str()) == ConfigError::TooLarge);
  std::printf(fails ? "config: %d failures\n" : "config: all passed\n", fails);
  return fails ? 1 : 0;
}
