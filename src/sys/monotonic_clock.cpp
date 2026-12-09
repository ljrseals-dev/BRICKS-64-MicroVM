#include "brick64/sys/posix_sys.hpp"

#include <cerrno>
#include <ctime>
#include <limits>

namespace bricks64::sys {

std::error_code MonotonicClock::now_ns(std::uint64_t& out_ns) noexcept {
  out_ns = 0;
  struct timespec ts {};
  if (::clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
    const int saved_errno = errno;
    return {saved_errno, std::generic_category()};
  }
  if (ts.tv_sec < 0 || ts.tv_nsec < 0 || ts.tv_nsec >= 1'000'000'000L) {
    return std::make_error_code(std::errc::invalid_argument);
  }

  const auto seconds = static_cast<std::uint64_t>(ts.tv_sec);
  constexpr std::uint64_t kNsPerSecond = 1'000'000'000ULL;
  if (seconds > (std::numeric_limits<std::uint64_t>::max() -
                 static_cast<std::uint64_t>(ts.tv_nsec)) / kNsPerSecond) {
    return std::make_error_code(std::errc::value_too_large);
  }
  out_ns = seconds * kNsPerSecond + static_cast<std::uint64_t>(ts.tv_nsec);
  return {};
}

}  // namespace bricks64::sys
