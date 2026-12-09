#pragma once

#include "brick64/sys/posix_sys.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>
#include <sys/types.h>

namespace bricks64::vmm {

struct MachineConfig final {
  std::uint32_t vcpu_count{1};
  std::uint32_t mem_size_mib{128};
  bool smt{false};
};

struct BootSource final {
  std::string kernel_image_path;
  std::string boot_args{"console=ttyS0 reboot=k panic=1 pci=off"};
};

struct HttpResponse final {
  int status_code{0};
  std::string body;
};

// Bounded HTTP/1.1 client for a local Firecracker AF_UNIX API socket.
// It owns transport only; it does not own or implement KVM, vCPUs, or devices.
class FirecrackerClient final {
 public:
  explicit FirecrackerClient(std::string socket_path, uid_t expected_peer_uid = static_cast<uid_t>(-1));

  [[nodiscard]] std::error_code put_machine_config(
      const MachineConfig& cfg, HttpResponse& out_resp) const;
  [[nodiscard]] std::error_code put_boot_source(
      const BootSource& boot, HttpResponse& out_resp) const;
  [[nodiscard]] std::error_code start_instance(HttpResponse& out_resp) const;
  [[nodiscard]] std::error_code send_request(
      std::string_view method, std::string_view path,
      std::string_view json_body, HttpResponse& out_resp) const;

 private:
  std::string socket_path_;
  uid_t expected_peer_uid_;

  [[nodiscard]] std::error_code connect_unix(sys::UniqueFd& out_fd, std::chrono::steady_clock::time_point deadline) const noexcept;
  [[nodiscard]] static std::error_code write_all(int fd, std::string_view data, std::chrono::steady_clock::time_point deadline) noexcept;
  [[nodiscard]] static std::error_code read_response_bounded(
      int fd, std::size_t max_bytes, HttpResponse& out_resp,\n      std::chrono::steady_clock::time_point deadline);
};

}  // namespace bricks64::vmm
