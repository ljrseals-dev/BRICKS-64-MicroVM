#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include "brick64/protocol/frame.hpp"
#include "brick64/vmm/backend.hpp"

namespace brick64::vmm {

// I/O ports exposed to the guest. Everything else reads 0 / is ignored.
inline constexpr std::uint16_t kCom1 = 0x3f8;     // console (output only)
inline constexpr std::uint16_t kCom2 = 0x2f8;     // agent channel
inline constexpr std::uint16_t kMarkerPort = 0x0b64; // boot-stage markers
inline constexpr std::uint8_t kMarkerShutdown = 0xff;

class RawKvmBackend final : public Backend {
 public:
  RawKvmBackend() = default;
  ~RawKvmBackend() override;
  RawKvmBackend(const RawKvmBackend&) = delete;
  RawKvmBackend& operator=(const RawKvmBackend&) = delete;

  bool create(const VmConfig& cfg, const PreparedFds& fds) override;
  RunResult run(std::uint64_t timeout_ms, BootTimeline& tl) override;
  bool send_to_agent(std::span<const std::byte> bytes) override;

  // Frames received from the guest agent (validated, sequenced).
  protocol::StreamDecoder& agent_rx() noexcept { return rx_; }

 private:
  bool load_bzimage(int kernel_fd, int initrd_fd, const VmConfig& cfg);
  bool setup_vcpu();
  bool handle_io(BootTimeline& tl, bool& stop, RunResult& why);

  int vm_ = -1, vcpu_ = -1, serial_out_ = -1;
  int kvm_ = -1;
  void* mem_ = nullptr;
  std::size_t mem_size_ = 0;
  void* run_ = nullptr;
  std::size_t run_size_ = 0;
  bool kernel_entered_ = false;
  bool agent_ready_ = false;
  bool probe_sent_ = false;
  bool shutdown_sent_ = false;
  bool shutdown_ack_ = false;
  std::uint16_t host_message_id_ = 1;
  std::uint64_t host_tx_sequence_ = 0;
  std::uint64_t probe_sent_ns_ = 0;

  protocol::StreamDecoder rx_{};
  std::array<std::byte, protocol::kMaxFrame> tx_{};
  std::size_t tx_len_ = 0, tx_pos_ = 0;
  bool tx_irq_pending_ = false;
};

}  // namespace brick64::vmm
