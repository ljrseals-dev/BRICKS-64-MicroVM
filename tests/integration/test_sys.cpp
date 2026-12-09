#include "brick64/sys/posix_sys.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

int main() {
  std::uint64_t now = 0;
  if (bricks64::sys::MonotonicClock::now_ns(now) || now == 0U) return 1;

  char path[] = "/tmp/brick64-sys-test-XXXXXX";
  const int raw = ::mkstemp(path);
  if (raw < 0) return 2;
  if (::write(raw, "x", 1) != 1) { (void)::close(raw); (void)::unlink(path); return 3; }
  (void)::close(raw);

  bricks64::sys::UniqueFd fd;
  const auto ec = bricks64::sys::open_verified_regular_file(path, fd);
  (void)::unlink(path);
  if (ec || !fd || fd.get() < 0) return 4;

  std::array<char, 64> error{};
  bricks64::sys::format_error({}, error.data(), error.size());
  if (error[0] != 'o') return 5;
  return 0;
}
