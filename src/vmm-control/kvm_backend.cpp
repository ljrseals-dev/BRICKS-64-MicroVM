// Raw KVM backend: x86-64, single vCPU, Linux boot protocol (bzImage 64-bit
// entry), no PCI, no network. Guest I/O is limited to two UART-like ports and
// a boot-marker port; every other exit is a fault.
#include "brick64/vmm/kvm_backend.hpp"

#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <linux/kvm.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace brick64::vmm {

std::uint64_t monotonic_ns() noexcept {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
  return static_cast<std::uint64_t>(ts.tv_sec) * 1000000000ull + static_cast<std::uint64_t>(ts.tv_nsec);
}

void BootTimeline::mark(BootStage s) noexcept {
  auto& slot = ns[static_cast<std::size_t>(s)];
  if (slot == 0) slot = monotonic_ns();
}

namespace {
constexpr std::uint64_t kBootParams = 0x7000;
constexpr std::uint64_t kCmdline = 0x20000;
constexpr std::uint64_t kPml4 = 0x9000;
constexpr std::uint64_t kKernelLoad = 0x100000;
constexpr std::uint64_t kGdt = 0x500;

bool read_exact(int fd, void* dst, std::size_t n, off_t off) {
  auto* p = static_cast<std::uint8_t*>(dst);
  while (n) {
    const ssize_t r = pread(fd, p, n, off);
    if (r <= 0) return false;
    p += r; n -= static_cast<std::size_t>(r); off += r;
  }
  return true;
}
std::uint64_t load_u64_be(std::span<const std::byte> bytes) {
  std::uint64_t value = 0;
  for (std::byte b : bytes) value = (value << 8) | std::to_integer<std::uint8_t>(b);
  return value;
}

void store_u64_be(std::uint64_t value, std::span<std::byte, 8> bytes) {
  for (std::size_t i = 0; i < bytes.size(); ++i)
    bytes[i] = std::byte((value >> (56u - static_cast<unsigned>(i) * 8u)) & 0xffu);
}

std::uint64_t fd_size(int fd) {
  struct stat st{};
  return (fstat(fd, &st) == 0 && st.st_size > 0) ? static_cast<std::uint64_t>(st.st_size) : 0;
}
}  // namespace

RawKvmBackend::~RawKvmBackend() {
  if (run_) munmap(run_, run_size_);
  if (mem_) munmap(mem_, mem_size_);
  if (vcpu_ >= 0) close(vcpu_);
  if (vm_ >= 0) close(vm_);
}

bool RawKvmBackend::create(const VmConfig& cfg, const PreparedFds& fds) {
  kvm_ = fds.kvm;
  serial_out_ = fds.serial_out;
  if (ioctl(kvm_, KVM_GET_API_VERSION, 0) != KVM_API_VERSION) return false;
  vm_ = ioctl(kvm_, KVM_CREATE_VM, 0);
  if (vm_ < 0) return false;
  if (ioctl(vm_, KVM_SET_TSS_ADDR, 0xfffbd000ul) < 0) return false;
  std::uint64_t idmap = 0xfffbc000ull;
  if (ioctl(vm_, KVM_SET_IDENTITY_MAP_ADDR, &idmap) < 0) return false;
  if (ioctl(vm_, KVM_CREATE_IRQCHIP, 0) < 0) return false;
  kvm_pit_config pit{};
  if (ioctl(vm_, KVM_CREATE_PIT2, &pit) < 0) return false;

  mem_size_ = std::size_t{cfg.mem_mib} << 20;
  mem_ = mmap(nullptr, mem_size_, PROT_READ | PROT_WRITE,
              MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (mem_ == MAP_FAILED) { mem_ = nullptr; return false; }
  madvise(mem_, mem_size_, MADV_DONTDUMP);
  kvm_userspace_memory_region region{};
  region.slot = 0;
  region.guest_phys_addr = 0;
  region.memory_size = mem_size_;
  region.userspace_addr = reinterpret_cast<std::uint64_t>(mem_);
  if (ioctl(vm_, KVM_SET_USER_MEMORY_REGION, &region) < 0) return false;

  if (!load_bzimage(fds.kernel, fds.initrd, cfg)) return false;
  vcpu_ = ioctl(vm_, KVM_CREATE_VCPU, 0);
  if (vcpu_ < 0) return false;
  const int sz = ioctl(kvm_, KVM_GET_VCPU_MMAP_SIZE, 0);
  if (sz <= 0) return false;
  run_size_ = static_cast<std::size_t>(sz);
  run_ = mmap(nullptr, run_size_, PROT_READ | PROT_WRITE, MAP_SHARED, vcpu_, 0);
  if (run_ == MAP_FAILED) { run_ = nullptr; return false; }
  return setup_vcpu();
}

bool RawKvmBackend::load_bzimage(int kfd, int ifd, const VmConfig& cfg) {
  auto* mem = static_cast<std::uint8_t*>(mem_);
  std::uint8_t setup[0x4000];
  const std::uint64_t ksize = fd_size(kfd);
  if (ksize < sizeof(setup) || !read_exact(kfd, setup, sizeof(setup), 0)) return false;
  if (std::memcmp(setup + 0x202, "HdrS", 4) != 0) return false;           // boot protocol magic
  std::uint16_t proto = 0; std::memcpy(&proto, setup + 0x206, 2);
  if (proto < 0x020c) return false;                                         // need >= 2.12
  std::uint8_t setup_sects = setup[0x1f1] ? setup[0x1f1] : 4;
  const std::uint64_t setup_bytes = (std::uint64_t{setup_sects} + 1) * 512;
  if (setup_bytes >= ksize) return false;
  const std::uint64_t pm_size = ksize - setup_bytes;
  if (kKernelLoad + pm_size >= mem_size_ / 2) return false;

  std::memset(mem + kBootParams, 0, 4096);
  std::memcpy(mem + kBootParams + 0x1f1, setup + 0x1f1, 0x202 + setup[0x201] - 0x1f1);
  auto* bp = mem + kBootParams;
  bp[0x210] = 0xff;                         // type_of_loader: undefined
  bp[0x211] |= 0x01 | 0x80;                 // LOADED_HIGH | CAN_USE_HEAP
  std::uint16_t heap = 0xfe00; std::memcpy(bp + 0x224, &heap, 2);
  std::uint32_t cl = static_cast<std::uint32_t>(kCmdline); std::memcpy(bp + 0x228, &cl, 4);
  const std::size_t cl_len = cfg.cmdline.size();
  if (cl_len > 255) return false;
  std::memcpy(mem + kCmdline, cfg.cmdline.data(), cl_len);
  mem[kCmdline + cl_len] = 0;

  if (!read_exact(kfd, mem + kKernelLoad, pm_size, static_cast<off_t>(setup_bytes))) return false;

  const std::uint64_t isize = fd_size(ifd);
  std::uint32_t initrd_max = 0x37ffffff; std::memcpy(&initrd_max, setup + 0x22c, 4);
  std::uint64_t top = mem_size_ < initrd_max ? mem_size_ : initrd_max;
  if (isize == 0 || isize > top / 2) return false;
  const std::uint64_t iaddr = (top - isize) & ~0xfffull;
  if (iaddr <= kKernelLoad + pm_size) return false;
  if (!read_exact(ifd, mem + iaddr, isize, 0)) return false;
  std::uint32_t ia = static_cast<std::uint32_t>(iaddr), is = static_cast<std::uint32_t>(isize);
  std::memcpy(bp + 0x218, &ia, 4); std::memcpy(bp + 0x21c, &is, 4);

  // e820: low RAM, then RAM above 1 MiB.
  struct E820 { std::uint64_t addr, size; std::uint32_t type; } __attribute__((packed));
  E820 map[2] = {{0, 0x9fc00, 1}, {0x100000, mem_size_ - 0x100000, 1}};
  bp[0x1e8] = 2;
  std::memcpy(bp + 0x2d0, map, sizeof(map));

  // Identity-mapped 1 GiB using 2 MiB pages for long mode entry.
  auto* pml4 = reinterpret_cast<std::uint64_t*>(mem + kPml4);
  auto* pdpt = reinterpret_cast<std::uint64_t*>(mem + kPml4 + 0x1000);
  auto* pd = reinterpret_cast<std::uint64_t*>(mem + kPml4 + 0x2000);
  std::memset(pml4, 0, 0x3000);
  pml4[0] = (kPml4 + 0x1000) | 0x3;
  pdpt[0] = (kPml4 + 0x2000) | 0x3;
  for (std::uint64_t i = 0; i < 512; ++i) pd[i] = (i << 21) | 0x83;

  auto* gdt = reinterpret_cast<std::uint64_t*>(mem + kGdt);
  gdt[0] = 0; gdt[1] = 0;
  gdt[2] = 0x00af9b000000ffffull;   // 0x10: 64-bit code
  gdt[3] = 0x00cf93000000ffffull;   // 0x18: data
  return true;
}

bool RawKvmBackend::setup_vcpu() {
  // Pin a minimal CPUID set: copy supported, strip hypervisor-visible extras.
  alignas(kvm_cpuid2) std::uint8_t cpuid_buf[sizeof(kvm_cpuid2) + 100 * sizeof(kvm_cpuid_entry2)]{};
  auto* cpuid = reinterpret_cast<kvm_cpuid2*>(cpuid_buf);
  cpuid->nent = 100;
  if (ioctl(kvm_, KVM_GET_SUPPORTED_CPUID, cpuid) < 0) return false;
  auto entries = std::span<kvm_cpuid_entry2>(
      reinterpret_cast<kvm_cpuid_entry2*>(cpuid_buf + sizeof(kvm_cpuid2)), cpuid->nent);
  for (std::uint32_t i = 0; i < cpuid->nent; ++i) {
    auto& e = entries[i];
    if (e.function == 1) e.ecx &= ~(1u << 30);         // hide RDRAND (controlled entropy)
    if (e.function == 7 && e.index == 0) e.ebx &= ~(1u << 18);  // hide RDSEED
  }
  if (ioctl(vcpu_, KVM_SET_CPUID2, cpuid) < 0) return false;

  kvm_sregs s{};
  if (ioctl(vcpu_, KVM_GET_SREGS, &s) < 0) return false;
  s.gdt.base = kGdt; s.gdt.limit = 4 * 8 - 1;
  kvm_segment code{}; code.base = 0; code.limit = 0xffffffff; code.selector = 0x10;
  code.present = 1; code.type = 11; code.dpl = 0; code.db = 0; code.s = 1; code.l = 1; code.g = 1;
  kvm_segment data = code; data.type = 3; data.selector = 0x18; data.l = 0; data.db = 1;
  s.cs = code; s.ds = s.es = s.fs = s.gs = s.ss = data;
  s.cr3 = kPml4;
  s.cr4 = 1u << 5;                      // PAE
  s.cr0 = 0x80000001u | (1u << 4);      // PG | PE | ET
  s.efer = (1u << 8) | (1u << 10);      // LME | LMA
  if (ioctl(vcpu_, KVM_SET_SREGS, &s) < 0) return false;

  kvm_regs r{};
  r.rflags = 2;
  r.rip = kKernelLoad + 0x200;          // 64-bit entry point
  r.rsi = kBootParams;
  r.rsp = kBootParams;
  return ioctl(vcpu_, KVM_SET_REGS, &r) >= 0;
}

bool RawKvmBackend::send_to_agent(std::span<const std::byte> bytes) {
  if (tx_pos_ < tx_len_) return false;            // one frame in flight max
  if (bytes.size() > tx_.size()) return false;
  std::memcpy(tx_.data(), bytes.data(), bytes.size());
  tx_len_ = bytes.size(); tx_pos_ = 0;
  return true;
}

bool RawKvmBackend::handle_io(BootTimeline& tl, bool& stop, RunResult& why) {
  auto* run = static_cast<kvm_run*>(run_);
  auto* data = reinterpret_cast<std::uint8_t*>(run) + run->io.data_offset;
  const std::uint16_t port = run->io.port;
  const std::size_t n = std::size_t{run->io.size} * run->io.count;
  if (n > 4096) { why = RunResult::Fault; stop = true; return false; }
  const bool out = run->io.direction == KVM_EXIT_IO_OUT;

  if (port == kMarkerPort && out && n >= 1) {
    switch (data[0]) {
      case 1: tl.mark(BootStage::KernelEntry); break;
      case 2: tl.mark(BootStage::InitStart); break;
      case 3: tl.mark(BootStage::AgentReady); break;
      case kMarkerShutdown:
        if (!shutdown_ack_) { why = RunResult::ProtocolViolation; }
        else { tl.mark(BootStage::GuestShutdown); why = RunResult::GuestShutdown; }
        stop = true;
        break;
      default: break;
    }
    return true;
  }
  if (port == kCom1) {                         // console: THR out only, LSR says ready
    if (out) { if (serial_out_ >= 0) { ssize_t w = write(serial_out_, data, n); (void)w; } }
    else std::memset(data, 0, n);
    if (!kernel_entered_) { kernel_entered_ = true; tl.mark(BootStage::KernelEntry); }
    return true;
  }
  if (port >= kCom1 && port < kCom1 + 8) {
    if (!out) std::memset(data, port == kCom1 + 5 ? 0x60 : 0, n);
    return true;
  }
  if (port == kCom2) {                         // agent data register
    if (out) {
      if (!rx_.feed(std::span<const std::byte>(reinterpret_cast<std::byte*>(data), n))) {
        why = RunResult::ProtocolViolation; stop = true; return false;
      }
      protocol::FrameView frame;
      protocol::Status status{};
      while ((status = rx_.next(frame)) == protocol::Status::Ok) {
        const auto type = static_cast<protocol::MsgType>(frame.header.type);
        if (type == protocol::MsgType::Ready && !agent_ready_ && frame.header.message_id == 0 && frame.payload.size() == 8) {
          tl.guest_ready_ns = load_u64_be(frame.payload);
          tl.mark(BootStage::AgentReady);
          agent_ready_ = true;
          std::array<std::byte, 8> ping_payload{};
          probe_sent_ns_ = monotonic_ns();
          store_u64_be(probe_sent_ns_, ping_payload);
          protocol::Header h{}; h.type = static_cast<std::uint16_t>(protocol::MsgType::Ping);
          h.message_id = host_message_id_++; h.sequence = host_tx_sequence_++;
          std::array<std::byte, protocol::kMaxFrame> encoded{};
          protocol::Status enc_status{};
          const std::size_t encoded_size = protocol::encode(h, ping_payload, encoded, enc_status);
          if (enc_status != protocol::Status::Ok || !send_to_agent(std::span<const std::byte>(encoded.data(), encoded_size))) {
            why = RunResult::ProtocolViolation; stop = true; return false;
          }
          probe_sent_ = true;
        } else if (type == protocol::MsgType::Pong && agent_ready_ && probe_sent_ && !shutdown_sent_ &&
                   frame.header.message_id == static_cast<std::uint16_t>(host_message_id_ - 1) &&
                   frame.payload.size() == 8 && load_u64_be(frame.payload) == probe_sent_ns_) {
          const std::uint64_t now = monotonic_ns();
          tl.probe_rtt_ns = now >= probe_sent_ns_ ? now - probe_sent_ns_ : 0;
          protocol::Header h{}; h.type = static_cast<std::uint16_t>(protocol::MsgType::Shutdown);
          h.message_id = host_message_id_++; h.sequence = host_tx_sequence_++;
          std::array<std::byte, protocol::kMaxFrame> encoded{};
          protocol::Status enc_status{};
          const std::size_t encoded_size = protocol::encode(h, {}, encoded, enc_status);
          if (enc_status != protocol::Status::Ok || !send_to_agent(std::span<const std::byte>(encoded.data(), encoded_size))) {
            why = RunResult::ProtocolViolation; stop = true; return false;
          }
          shutdown_sent_ = true;
        } else if (type == protocol::MsgType::ShutdownAck && shutdown_sent_ && !shutdown_ack_ &&
                   frame.header.message_id == static_cast<std::uint16_t>(host_message_id_ - 1) && frame.payload.size() == 8) {
          tl.guest_shutdown_ns = load_u64_be(frame.payload);
          tl.mark(BootStage::ShutdownAck);
          shutdown_ack_ = true;
        } else {
          why = RunResult::ProtocolViolation; stop = true; return false;
        }
      }
      if (status != protocol::Status::NeedMore) { why = RunResult::ProtocolViolation; stop = true; return false; }
    } else {
      for (std::size_t i = 0; i < n; ++i)
        data[i] = tx_pos_ < tx_len_ ? static_cast<std::uint8_t>(tx_[tx_pos_++]) : 0;
    }
    return true;
  }
  if (port == kCom2 + 5 && !out) {             // LSR: bit0 data ready, bits 5/6 tx empty
    for (std::size_t i = 0; i < n; ++i) data[i] = static_cast<std::uint8_t>(0x60 | (tx_pos_ < tx_len_ ? 1 : 0));
    return true;
  }
  if (!out) std::memset(data, 0xff, n);        // unknown port: floating bus
  return true;
}

RunResult RawKvmBackend::run(std::uint64_t timeout_ms, BootTimeline& tl) {
  // Refuse an uninitialized/partially-created vCPU. create() may fail after
  // acquiring some KVM resources; the destructor owns their cleanup.
  if (vcpu_ < 0 || run_ == nullptr || run_size_ < sizeof(kvm_run)) {
    return RunResult::Fault;
  }

  // Saturate instead of allowing timeout_ms * 1e6 or start + duration to
  // wrap. A wrapped deadline would turn a bounded guest run into an
  // effectively unbounded one.
  constexpr std::uint64_t kNsPerMs = 1000000ULL;
  const std::uint64_t start_ns = monotonic_ns();
  if (start_ns == 0) return RunResult::Fault;
  const std::uint64_t max_ns = UINT64_MAX;
  const std::uint64_t duration_ns =
      timeout_ms > (max_ns - start_ns) / kNsPerMs
          ? max_ns - start_ns
          : timeout_ms * kNsPerMs;
  const std::uint64_t deadline = start_ns + duration_ns;

  auto* run = static_cast<kvm_run*>(run_);
  RunResult why = RunResult::Fault;
  bool stop = false;
  while (!stop) {
    const std::uint64_t now_ns = monotonic_ns();
    if (now_ns == 0) return RunResult::Fault;
    if (now_ns >= deadline) return RunResult::Timeout;
    if (ioctl(vcpu_, KVM_RUN, 0) < 0) {
      if (errno == EINTR || errno == EAGAIN) continue;
      return RunResult::Fault;
    }
    switch (run->exit_reason) {
      case KVM_EXIT_IO:
        if (!handle_io(tl, stop, why) && !stop) return RunResult::Fault;
        break;
      case KVM_EXIT_HLT:
        return shutdown_ack_ ? RunResult::GuestHalt : RunResult::ProtocolViolation;
      case KVM_EXIT_SHUTDOWN:
        if (!shutdown_ack_) return RunResult::ProtocolViolation;
        tl.mark(BootStage::GuestShutdown);
        return RunResult::GuestShutdown;   // clean guest power-off after ACK
      case KVM_EXIT_MMIO:
        if (!run->mmio.is_write) std::memset(run->mmio.data, 0xff, sizeof(run->mmio.data));
        break;                                                   // no MMIO devices
      default: return RunResult::Fault;
    }
  }
  return why;
}

}  // namespace brick64::vmm
