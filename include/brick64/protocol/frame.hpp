// BRICK-64 host<->guest frame codec. Header-only, no allocation, no exceptions.
// Shared verbatim by the host VMM and the guest agent. See docs/PROTOCOL.md.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace brick64::protocol {

inline constexpr std::uint32_t kMagic = 0x42363446u;   // "B64F"
inline constexpr std::uint16_t kVersion = 1;
inline constexpr std::size_t kHeaderSize = 24;
inline constexpr std::size_t kTrailerSize = 4;
inline constexpr std::size_t kMaxPayload = 16 * 1024;
inline constexpr std::size_t kMaxFrame = kHeaderSize + kMaxPayload + kTrailerSize;
inline constexpr std::uint16_t kFlagsAllowed = 0x0001;   // bit0: FINAL

enum class MsgType : std::uint16_t {
  Hello = 1, Ready = 2, Ping = 3, Pong = 4, Exec = 5, Result = 6, Error = 7, Shutdown = 8,
  ShutdownAck = 9,
};
inline constexpr std::uint16_t kMaxType = 9;

enum class Status : std::uint8_t {
  Ok, NeedMore, BadMagic, BadVersion, BadType, BadFlags, TooLarge, BadChecksum,
  BadSequence, OutputTooSmall,
};

constexpr const char* to_string(Status s) noexcept {
  switch (s) {
    case Status::Ok: return "ok";
    case Status::NeedMore: return "need_more";
    case Status::BadMagic: return "bad_magic";
    case Status::BadVersion: return "bad_version";
    case Status::BadType: return "bad_type";
    case Status::BadFlags: return "bad_flags";
    case Status::TooLarge: return "too_large";
    case Status::BadChecksum: return "bad_checksum";
    case Status::BadSequence: return "bad_sequence";
    case Status::OutputTooSmall: return "output_too_small";
  }
  return "unknown";
}

struct Header {
  std::uint32_t magic = kMagic;
  std::uint16_t version = kVersion;
  std::uint16_t message_id = 0;
  std::uint16_t type = 0;
  std::uint16_t flags = 0;
  std::uint32_t length = 0;
  std::uint64_t sequence = 0;
};

struct FrameView {
  Header header{};
  std::span<const std::byte> payload{};  // borrows from the input buffer
};

namespace detail {
constexpr std::array<std::uint32_t, 256> make_crc32c_table() noexcept {
  std::array<std::uint32_t, 256> t{};
  for (std::uint32_t i = 0; i < 256; ++i) {
    std::uint32_t c = i;
    for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0x82F63B78u ^ (c >> 1)) : (c >> 1);
    t[i] = c;
  }
  return t;
}
inline constexpr auto kCrcTable = make_crc32c_table();

constexpr std::uint8_t u8(std::byte b) noexcept { return static_cast<std::uint8_t>(b); }
constexpr std::uint16_t ld16(const std::byte* p) noexcept {
  return static_cast<std::uint16_t>((u8(p[0]) << 8) | u8(p[1]));
}
constexpr std::uint32_t ld32(const std::byte* p) noexcept {
  return (std::uint32_t{u8(p[0])} << 24) | (std::uint32_t{u8(p[1])} << 16) |
         (std::uint32_t{u8(p[2])} << 8) | std::uint32_t{u8(p[3])};
}
constexpr std::uint64_t ld64(const std::byte* p) noexcept {
  return (std::uint64_t{ld32(p)} << 32) | ld32(p + 4);
}
constexpr void st16(std::byte* p, std::uint16_t v) noexcept {
  p[0] = std::byte(v >> 8); p[1] = std::byte(v & 0xffu);
}
constexpr void st32(std::byte* p, std::uint32_t v) noexcept {
  for (int i = 0; i < 4; ++i) p[i] = std::byte((v >> (24 - 8 * i)) & 0xffu);
}
constexpr void st64(std::byte* p, std::uint64_t v) noexcept {
  st32(p, static_cast<std::uint32_t>(v >> 32)); st32(p + 4, static_cast<std::uint32_t>(v));
}
}  // namespace detail

constexpr std::uint32_t crc32c(std::span<const std::byte> d, std::uint32_t crc = 0) noexcept {
  crc = ~crc;
  for (std::byte b : d) crc = detail::kCrcTable[(crc ^ detail::u8(b)) & 0xffu] ^ (crc >> 8);
  return ~crc;
}

// Decode one frame from the front of `in`. Length is validated against
// kMaxPayload BEFORE any payload byte is examined. On Ok, `consumed` is set.
constexpr Status decode(std::span<const std::byte> in, FrameView& out,
                        std::size_t& consumed) noexcept {
  consumed = 0;
  if (in.size() < kHeaderSize) return Status::NeedMore;
  const std::byte* p = in.data();
  Header h;
  h.magic = detail::ld32(p);
  if (h.magic != kMagic) return Status::BadMagic;
  h.version = detail::ld16(p + 4);
  if (h.version != kVersion) return Status::BadVersion;   // fail closed
  h.message_id = detail::ld16(p + 6);
  h.type = detail::ld16(p + 8);
  if (h.type == 0 || h.type > kMaxType) return Status::BadType;
  h.flags = detail::ld16(p + 10);
  if ((h.flags & ~kFlagsAllowed) != 0) return Status::BadFlags;
  h.length = detail::ld32(p + 12);
  if (h.length > kMaxPayload) return Status::TooLarge;
  h.sequence = detail::ld64(p + 16);
  const std::size_t total = kHeaderSize + std::size_t{h.length} + kTrailerSize;
  if (in.size() < total) return Status::NeedMore;
  const std::uint32_t want = detail::ld32(p + kHeaderSize + h.length);
  const std::uint32_t got = crc32c(in.first(kHeaderSize + h.length));
  if (want != got) return Status::BadChecksum;
  out.header = h;
  out.payload = in.subspan(kHeaderSize, h.length);
  consumed = total;
  return Status::Ok;
}

// Encode into caller-owned `out`. Returns bytes written (0 on error).
constexpr std::size_t encode(const Header& h_in, std::span<const std::byte> payload,
                             std::span<std::byte> out, Status& st) noexcept {
  if (payload.size() > kMaxPayload) { st = Status::TooLarge; return 0; }
  if (h_in.type == 0 || h_in.type > kMaxType) { st = Status::BadType; return 0; }
  if ((h_in.flags & ~kFlagsAllowed) != 0) { st = Status::BadFlags; return 0; }
  const std::size_t total = kHeaderSize + payload.size() + kTrailerSize;
  if (out.size() < total) { st = Status::OutputTooSmall; return 0; }
  std::byte* p = out.data();
  detail::st32(p, kMagic);
  detail::st16(p + 4, kVersion);
  detail::st16(p + 6, h_in.message_id);
  detail::st16(p + 8, h_in.type);
  detail::st16(p + 10, h_in.flags);
  detail::st32(p + 12, static_cast<std::uint32_t>(payload.size()));
  detail::st64(p + 16, h_in.sequence);
  for (std::size_t i = 0; i < payload.size(); ++i) p[kHeaderSize + i] = payload[i];
  detail::st32(p + kHeaderSize + payload.size(), crc32c(out.first(kHeaderSize + payload.size())));
  st = Status::Ok;
  return total;
}

// Strict per-direction sequence: first frame is 0, each next is +1. No wrap.
class SequenceTracker {
 public:
  constexpr bool accept(std::uint64_t s) noexcept {
    if (exhausted_ || s != next_) return false;
    if (next_ == UINT64_MAX) exhausted_ = true; else ++next_;
    return true;
  }
  constexpr std::uint64_t next() const noexcept { return next_; }
 private:
  std::uint64_t next_ = 0;
  bool exhausted_ = false;
};

// Fixed-capacity stream reassembler. No allocation; capacity = 2 frames.
class StreamDecoder {
 public:
  static constexpr std::size_t kCapacity = 2 * kMaxFrame;
  // Append bytes; returns false (and poisons) if the buffer would overflow.
  constexpr bool feed(std::span<const std::byte> data) noexcept {
    if (poisoned_) return false;
    if (data.size() > kCapacity - len_) { poisoned_ = true; return false; }
    for (std::size_t i = 0; i < data.size(); ++i) buf_[len_ + i] = data[i];
    len_ += data.size();
    return true;
  }
  // Pull next frame. The view is valid until the next call to next()/feed().
  constexpr Status next(FrameView& out) noexcept {
    if (poisoned_) return Status::BadMagic;
    compact();
    std::size_t used = 0;
    const Status s = decode(std::span<const std::byte>(buf_.data(), len_), out, used);
    if (s == Status::Ok) {
      if (!seq_.accept(out.header.sequence)) { poisoned_ = true; return Status::BadSequence; }
      pending_drop_ = used;
    } else if (s != Status::NeedMore) {
      poisoned_ = true;   // fail closed: never resynchronise on garbage
    }
    return s;
  }
  constexpr bool poisoned() const noexcept { return poisoned_; }
 private:
  constexpr void compact() noexcept {
    if (pending_drop_ == 0) return;
    for (std::size_t i = pending_drop_; i < len_; ++i) buf_[i - pending_drop_] = buf_[i];
    len_ -= pending_drop_;
    pending_drop_ = 0;
  }
  std::array<std::byte, kCapacity> buf_{};
  std::size_t len_ = 0;
  std::size_t pending_drop_ = 0;
  SequenceTracker seq_{};
  bool poisoned_ = false;
};

}  // namespace brick64::protocol
