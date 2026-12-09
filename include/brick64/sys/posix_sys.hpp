#pragma once

#include <cstddef>
#include <cstdint>
#include <system_error>

namespace bricks64::sys {

class UniqueFd final {
 public:
  UniqueFd() noexcept = default;
  explicit UniqueFd(int fd) noexcept : fd_(fd) {}
  ~UniqueFd() noexcept;

  UniqueFd(const UniqueFd&) = delete;
  UniqueFd& operator=(const UniqueFd&) = delete;
  UniqueFd(UniqueFd&& other) noexcept;
  UniqueFd& operator=(UniqueFd&& other) noexcept;

  [[nodiscard]] int get() const noexcept { return fd_; }
  [[nodiscard]] explicit operator bool() const noexcept { return fd_ >= 0; }
  [[nodiscard]] int release() noexcept;
  void reset(int next_fd = -1) noexcept;

 private:
  int fd_{-1};
};

struct MonotonicClock final {
  [[nodiscard]] static std::error_code now_ns(std::uint64_t& out_ns) noexcept;
};

// The caller owns the NUL-terminated path. O_NOFOLLOW protects the final
// component; callers requiring a no-symlink parent walk must use a trusted
// directory fd and openat-style policy outside this helper.
[[nodiscard]] std::error_code open_verified_regular_file(
    const char* path, UniqueFd& out_fd) noexcept;

// Allocation-free, caller-buffer formatter. Deliberately reports numeric
// category/value instead of calling error_code::message(), which may allocate.
void format_error(std::error_code ec, char* buf, std::size_t buf_len) noexcept;

}  // namespace bricks64::sys
