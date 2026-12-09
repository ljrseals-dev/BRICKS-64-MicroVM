#include "brick64/vmm/firecracker_client.hpp"

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <limits>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <utility>

namespace bricks64::vmm {
namespace {

constexpr std::size_t kMaxResponseBytes = 1024U * 1024U;
constexpr int kIoTimeoutMs = 3000;
constexpr std::size_t kMaxHeaderBytes = 16U * 1024U;

std::error_code errno_error() noexcept {
  const int saved_errno = errno;
  return {saved_errno, std::generic_category()};
}

bool valid_token(std::string_view s) noexcept {
  if (s.empty()) return false;
  for (const unsigned char c : s) {
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
          (c >= '0' && c <= '9') || c == '-')) return false;
  }
  return true;
}

bool valid_path(std::string_view s) noexcept {
  if (s.empty() || s.front() != '/' || s.find("..") != std::string_view::npos) return false;
  for (const unsigned char c : s) {
    if (c < 0x21U || c > 0x7eU || c == '\r' || c == '\n') return false;
  }
  return true;
}

std::string json_escape(std::string_view input) {
  static constexpr char hex[] = "0123456789abcdef";
  std::string out;
  out.reserve(input.size() + 8U);
  for (const unsigned char c : input) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20U) {
          out += "\\u00";
          out.push_back(hex[(c >> 4U) & 0x0fU]);
          out.push_back(hex[c & 0x0fU]);
        } else {
          out.push_back(static_cast<char>(c));
        }
    }
  }
  return out;
}

std::error_code wait_fd(int fd, short events, std::chrono::steady_clock::time_point deadline) noexcept {
  struct pollfd pfd {fd, events, 0};
  for (;;) {
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) return std::make_error_code(std::errc::timed_out);
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
    const int timeout = remaining > kIoTimeoutMs ? kIoTimeoutMs : static_cast<int>(remaining);
    const int rc = ::poll(&pfd, 1, timeout);
    if (rc > 0) {
      if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0 &&
          (pfd.revents & events) == 0) {
        return std::make_error_code(std::errc::connection_reset);
      }
      return {};
    }
    if (rc == 0) return std::make_error_code(std::errc::timed_out);
    if (errno != EINTR) return errno_error();
  }
}

bool parse_decimal(std::string_view s, std::size_t& out) noexcept {
  if (s.empty()) return false;
  std::size_t value = 0;
  for (const char c : s) {
    if (c < '0' || c > '9') return false;
    const std::size_t digit = static_cast<std::size_t>(c - '0');
    if (value > (std::numeric_limits<std::size_t>::max() - digit) / 10U) return false;
    value = value * 10U + digit;
  }
  out = value;
  return true;
}

std::error_code parse_response(std::string& raw, HttpResponse& out) {
  const auto split = raw.find("\r\n\r\n");
  if (split == std::string::npos || split > kMaxHeaderBytes) {
    return std::make_error_code(std::errc::protocol_error);
  }
  const std::string_view headers(raw.data(), split);
  const auto line_end = headers.find("\r\n");
  const auto status_line = headers.substr(0, line_end);
  if (!(status_line.starts_with("HTTP/1.1 ") || status_line.starts_with("HTTP/1.0 ")) ||
      status_line.size() < 12U) {
    return std::make_error_code(std::errc::protocol_error);
  }
  const auto code_text = status_line.substr(9U, 3U);
  std::size_t code = 0;
  if (!parse_decimal(code_text, code) || code < 100U || code > 599U ||
      (status_line.size() > 12U && status_line[12U] != ' ')) {
    return std::make_error_code(std::errc::protocol_error);
  }

  bool has_length = false;
  std::size_t content_length = 0;
  std::size_t pos = line_end == std::string_view::npos ? headers.size() : line_end + 2U;
  while (pos < headers.size()) {
    const auto end = headers.find("\r\n", pos);
    const auto line = headers.substr(pos, end == std::string_view::npos ? headers.size() - pos : end - pos);
    const auto colon = line.find(':');
    if (colon == std::string_view::npos || colon == 0U) return std::make_error_code(std::errc::protocol_error);
    std::string name(line.substr(0, colon));
    for (char& ch : name) {
      if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    auto value = line.substr(colon + 1U);
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
    if (name == "transfer-encoding") return std::make_error_code(std::errc::not_supported);
    if (name == "content-length") {
      std::size_t parsed = 0;
      if (has_length || !parse_decimal(value, parsed)) return std::make_error_code(std::errc::protocol_error);
      content_length = parsed;
      has_length = true;
    }
    pos = end == std::string_view::npos ? headers.size() : end + 2U;
  }

  const std::size_t body_offset = split + 4U;
  const std::size_t available = raw.size() - body_offset;
  if (static_cast<int>(code) == 204 || static_cast<int>(code) == 304) content_length = 0, has_length = true;
  if (!has_length || content_length > kMaxResponseBytes || available != content_length) {
    return std::make_error_code(std::errc::protocol_error);
  }
  out.status_code = static_cast<int>(code);
  out.body.assign(raw.data() + body_offset, content_length);
  return {};
}

}  // namespace

FirecrackerClient::FirecrackerClient(std::string socket_path, uid_t expected_peer_uid)
    : socket_path_(std::move(socket_path)),
      expected_peer_uid_(expected_peer_uid == static_cast<uid_t>(-1) ? ::geteuid() : expected_peer_uid) {}

std::error_code FirecrackerClient::connect_unix(sys::UniqueFd& out_fd, std::chrono::steady_clock::time_point deadline) const noexcept {
  out_fd.reset();
  struct sockaddr_un addr {};
  if (socket_path_.empty() || socket_path_.front() != '/' ||
      socket_path_.find('\\0') != std::string::npos ||
      socket_path_.size() >= sizeof(addr.sun_path)) {
    return std::make_error_code(std::errc::filename_too_long);
  }
  addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path, socket_path_.data(), socket_path_.size());
  addr.sun_path[socket_path_.size()] = '\0';

  const int raw = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (raw < 0) return errno_error();
  sys::UniqueFd candidate{raw};
  const auto length = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + socket_path_.size() + 1U);
  if (::connect(candidate.get(), reinterpret_cast<const sockaddr*>(&addr), length) != 0) {
    if (errno != EINPROGRESS && errno != EAGAIN && errno != EINTR) return errno_error();
    if (auto ec = wait_fd(candidate.get(), POLLOUT, deadline)) return ec;
    int socket_error = 0;
    socklen_t error_len = static_cast<socklen_t>(sizeof(socket_error));
    if (::getsockopt(candidate.get(), SOL_SOCKET, SO_ERROR, &socket_error, &error_len) != 0) return errno_error();
    if (socket_error != 0) return {socket_error, std::generic_category()};
  }

  struct ucred peer {};
  socklen_t peer_len = static_cast<socklen_t>(sizeof(peer));
  if (::getsockopt(candidate.get(), SOL_SOCKET, SO_PEERCRED, &peer, &peer_len) != 0) return errno_error();
  if (peer.uid != expected_peer_uid_) return std::make_error_code(std::errc::permission_denied);
  out_fd = std::move(candidate);
  return {};
}

std::error_code FirecrackerClient::write_all(int fd, std::string_view data, std::chrono::steady_clock::time_point deadline) noexcept {
  std::size_t sent = 0;
  while (sent < data.size()) {
    const ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
    if (n < 0) {
      if (errno == EINTR) continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        if (auto ec = wait_fd(fd, POLLOUT, deadline)) return ec;
        continue;
      }
      return errno_error();
    }
    if (n == 0) return std::make_error_code(std::errc::broken_pipe);
    sent += static_cast<std::size_t>(n);
  }
  return {};
}

std::error_code FirecrackerClient::read_response_bounded(
    int fd, std::size_t max_bytes, HttpResponse& out_resp, std::chrono::steady_clock::time_point deadline) {
  out_resp = {};
  std::string raw;
  raw.reserve(4096U);
  std::array<char, 4096> buf{};
  for (;;) {
    const ssize_t n = ::recv(fd, buf.data(), buf.size(), 0);
    if (n == 0) break;
    if (n < 0) {
      if (errno == EINTR) continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        if (auto ec = wait_fd(fd, POLLIN, deadline)) return ec;
        continue;
      }
      return errno_error();
    }
    const auto chunk = static_cast<std::size_t>(n);
    if (chunk > max_bytes - raw.size()) return std::make_error_code(std::errc::file_too_large);
    raw.append(buf.data(), chunk);
  }
  return parse_response(raw, out_resp);
}

std::error_code FirecrackerClient::send_request(
    std::string_view method, std::string_view path,
    std::string_view json_body, HttpResponse& out_resp) const {
  out_resp = {};
  if (!valid_token(method) || !valid_path(path) ||
      method.size() > 16U || path.size() > 256U ||
      json_body.size() > kMaxResponseBytes) {
    return std::make_error_code(std::errc::invalid_argument);
  }

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kIoTimeoutMs);
  sys::UniqueFd sock;
  if (auto ec = connect_unix(sock, deadline)) return ec;

  char header[512]{};
  const int count = std::snprintf(header, sizeof(header),
      "%.*s %.*s HTTP/1.1\r\nHost: localhost\r\nAccept: application/json\r\n"
      "Content-Type: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
      static_cast<int>(method.size()), method.data(),
      static_cast<int>(path.size()), path.data(), json_body.size());
  if (count < 0 || static_cast<std::size_t>(count) >= sizeof(header)) {
    return std::make_error_code(std::errc::message_size);
  }
  std::string request(header, static_cast<std::size_t>(count));
  request.append(json_body);
  if (auto ec = write_all(sock.get(), request, deadline)) return ec;
  return read_response_bounded(sock.get(), kMaxResponseBytes, out_resp, deadline);
}

std::error_code FirecrackerClient::put_machine_config(const MachineConfig& cfg, HttpResponse& out_resp) const {
  if (cfg.vcpu_count == 0U || cfg.mem_size_mib < 1U) return std::make_error_code(std::errc::invalid_argument);
  char body[192]{};
  const int n = std::snprintf(body, sizeof(body),
      R"({"vcpu_count":%u,"mem_size_mib":%u,"smt":%s})",
      cfg.vcpu_count, cfg.mem_size_mib, cfg.smt ? "true" : "false");
  if (n < 0 || static_cast<std::size_t>(n) >= sizeof(body)) return std::make_error_code(std::errc::message_size);
  return send_request("PUT", "/machine-config", std::string_view(body, static_cast<std::size_t>(n)), out_resp);
}

std::error_code FirecrackerClient::put_boot_source(const BootSource& boot, HttpResponse& out_resp) const {
  if (boot.kernel_image_path.empty() || boot.kernel_image_path.front() != '/' ||
      boot.kernel_image_path.size() > 4096U || boot.boot_args.size() > 4096U) {
    return std::make_error_code(std::errc::invalid_argument);
  }
  const std::string kernel = json_escape(boot.kernel_image_path);
  const std::string args = json_escape(boot.boot_args);
  std::string body;
  body.reserve(kernel.size() + args.size() + 64U);
  body += R"({"kernel_image_path":")";
  body += kernel;
  body += R"(","boot_args":")";
  body += args;
  body += R"("})";
  return send_request("PUT", "/boot-source", body, out_resp);
}

std::error_code FirecrackerClient::start_instance(HttpResponse& out_resp) const {
  return send_request("PUT", "/actions", R"({"action_type":"InstanceStart"})", out_resp);
}

}  // namespace bricks64::vmm
