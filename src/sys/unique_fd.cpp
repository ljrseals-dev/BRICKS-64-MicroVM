#include "brick64/sys/posix_sys.hpp"

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace bricks64::sys {

UniqueFd::~UniqueFd() noexcept { reset(); }

UniqueFd::UniqueFd(UniqueFd&& other) noexcept : fd_(other.release()) {}

UniqueFd& UniqueFd::operator=(UniqueFd&& other) noexcept {
  if (this != &other) {
    reset();
    fd_ = other.release();
  }
  return *this;
}

int UniqueFd::release() noexcept {
  const int current = fd_;
  fd_ = -1;
  return current;
}

void UniqueFd::reset(int next_fd) noexcept {
  if (fd_ == next_fd) return;
  const int saved_errno = errno;
  if (fd_ >= 0) {
    // On Linux, do not retry close() after EINTR: the descriptor may already
    // have been released and reused by another thread.
    (void)::close(fd_);
  }
  fd_ = next_fd;
  errno = saved_errno;
}

std::error_code open_verified_regular_file(const char* path, UniqueFd& out_fd) noexcept {
  out_fd.reset();
  if (path == nullptr || path[0] == '\0') {
    return std::make_error_code(std::errc::invalid_argument);
  }

  const int raw_fd = ::open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (raw_fd < 0) {
    const int saved_errno = errno;
    return {saved_errno, std::generic_category()};
  }

  UniqueFd candidate{raw_fd};
  struct stat st {};
  if (::fstat(candidate.get(), &st) != 0) {
    const int saved_errno = errno;
    return {saved_errno, std::generic_category()};
  }
  if (!S_ISREG(st.st_mode)) {
    return std::make_error_code(std::errc::invalid_argument);
  }
  out_fd = std::move(candidate);
  return {};
}

void format_error(std::error_code ec, char* buf, std::size_t buf_len) noexcept {
  if (buf == nullptr || buf_len == 0) return;
  if (!ec) {
    (void)::snprintf(buf, buf_len, "ok");
    return;
  }
  (void)::snprintf(buf, buf_len, "%s:%d", ec.category().name(), ec.value());
}

}  // namespace bricks64::sys
