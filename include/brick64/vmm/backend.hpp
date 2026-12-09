// Backend-neutral VMM interface. RawKvmBackend is the first implementation;
// a Firecracker/Cloud Hypervisor backend must implement the same contract.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include "brick64/vmm/config.hpp"

namespace brick64::vmm {

enum class BootStage : std::uint8_t {
  VmmStart = 0, KernelEntry = 1, InitStart = 2, AgentReady = 3, Count = 4,
};

struct BootTimeline {
  std::array<std::uint64_t, static_cast<std::size_t>(BootStage::Count)> ns{};
  void mark(BootStage s) noexcept;
};

enum class RunResult : std::uint8_t { GuestShutdown, GuestHalt, Fault, Timeout, ProtocolViolation };

struct PreparedFds {
  int kvm = -1;
  int kernel = -1;
  int initrd = -1;
  int serial_out = -1;   // console log sink (host-owned)
};

class Backend {
 public:
  virtual ~Backend() = default;
  virtual bool create(const VmConfig& cfg, const PreparedFds& fds) = 0;
  virtual RunResult run(std::uint64_t timeout_ms, BootTimeline& tl) = 0;
  // Host -> guest agent channel (bounded). Returns false on overflow.
  virtual bool send_to_agent(std::span<const std::byte> bytes) = 0;
};

std::uint64_t monotonic_ns() noexcept;

}  // namespace brick64::vmm
