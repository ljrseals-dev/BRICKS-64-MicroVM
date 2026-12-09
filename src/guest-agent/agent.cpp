// BRICK-64 guest agent. Static, single-threaded, zero heap allocation after
// init. Talks to the host over COM2 (port I/O) using the shared frame codec.
// The agent never receives or opens host paths; it only answers Ping, reports
// Ready, and runs the single fixed workload entry point on Exec.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <sys/io.h>
#include <time.h>
#include <unistd.h>

#include "brick64/protocol/frame.hpp"

namespace p = brick64::protocol;

namespace {
constexpr unsigned short kCom2 = 0x2f8;
constexpr unsigned short kMarker = 0x0b64;

std::array<std::byte, p::kMaxFrame> g_tx{};
std::array<std::byte, 512> g_chunk{};
p::StreamDecoder g_rx{};
std::uint64_t g_tx_seq = 0;

std::uint64_t guest_monotonic_ns() {
  timespec ts{};
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return static_cast<std::uint64_t>(ts.tv_sec) * 1000000000ull +
         static_cast<std::uint64_t>(ts.tv_nsec);
}

std::array<std::byte, 8> encode_u64(std::uint64_t value) {
  std::array<std::byte, 8> out{};
  for (std::size_t i = 0; i < out.size(); ++i)
    out[i] = std::byte((value >> (56u - static_cast<unsigned>(i) * 8u)) & 0xffu);
  return out;
}

bool tx(p::MsgType t, std::uint16_t id, std::span<const std::byte> payload) {
  p::Header h; h.type = static_cast<std::uint16_t>(t); h.message_id = id;
  h.flags = 1; h.sequence = g_tx_seq++;
  p::Status st{};
  const std::size_t n = p::encode(h, payload, g_tx, st);
  if (st != p::Status::Ok || n == 0) return false;
  for (std::size_t i = 0; i < n; ++i) outb(static_cast<unsigned char>(g_tx[i]), kCom2);
  return true;
}

std::size_t rx_chunk() {
  std::size_t n = 0;
  while (n < g_chunk.size() && (inb(kCom2 + 5) & 1)) g_chunk[n++] = std::byte(inb(kCom2));
  return n;
}

void fail(std::uint16_t id, p::Status s) {
  const char* m = p::to_string(s);
  tx(p::MsgType::Error, id, std::as_bytes(std::span(m, std::strlen(m))));
}
}  // namespace

int main() {
  if (ioperm(kCom2, 8, 1) != 0 || ioperm(kMarker, 1, 1) != 0) return 1;
  outb(3, kMarker);                                     // AgentReady marker
  const auto ready_time = encode_u64(guest_monotonic_ns());
  if (!tx(p::MsgType::Ready, 0, ready_time)) return 2;
  // ---- no allocation past this point ----
  for (;;) {
    const std::size_t n = rx_chunk();
    if (n == 0) { usleep(200); continue; }
    if (!g_rx.feed(std::span<const std::byte>(g_chunk.data(), n))) { fail(0, p::Status::TooLarge); break; }
    p::FrameView f;
    p::Status s;
    while ((s = g_rx.next(f)) == p::Status::Ok) {
      switch (static_cast<p::MsgType>(f.header.type)) {
        case p::MsgType::Ping: tx(p::MsgType::Pong, f.header.message_id, f.payload); break;
        case p::MsgType::Shutdown: {
          if (!f.payload.empty()) { fail(f.header.message_id, p::Status::BadFlags); break; }
          const auto shutdown_time = encode_u64(guest_monotonic_ns());
          // PID 1 reaps this process and performs the final guest power-off.
          // The ACK is written first so the host can distinguish a clean
          // protocol shutdown from a timeout or guest crash.
          return tx(p::MsgType::ShutdownAck, f.header.message_id, shutdown_time) ? 0 : 3;
        }
        case p::MsgType::Exec: {
          // M8 hook: the LLM interpreter is launched by init, not by the
          // agent. Exec only acknowledges; the payload is never a path.
          const char ack[] = "accepted";
          tx(p::MsgType::Result, f.header.message_id, std::as_bytes(std::span(ack, sizeof(ack) - 1)));
          break;
        }
        default: fail(f.header.message_id, p::Status::BadType); break;
      }
    }
    if (s != p::Status::NeedMore) { fail(0, s); break; }   // fail closed
  }
  return 1;
}
