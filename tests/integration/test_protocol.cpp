#include <cstdio>
#include <cstring>
#include "brick64/protocol/frame.hpp"
namespace p = brick64::protocol;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

// Known-answer: CRC32C("123456789") = 0xE3069283.
constexpr std::array<std::byte, 9> kCrcKnownAnswer{
  std::byte{0x31}, std::byte{0x32}, std::byte{0x33}, std::byte{0x34}, std::byte{0x35},
  std::byte{0x36}, std::byte{0x37}, std::byte{0x38}, std::byte{0x39}};
static_assert(p::crc32c(kCrcKnownAnswer) == 0xE3069283u);

int main() {
  std::array<std::byte, p::kMaxFrame> buf{};
  const char msg[] = "hello";
  p::Header h; h.type = 3; h.message_id = 7; h.sequence = 0;
  p::Status st{};
  const auto n = p::encode(h, std::as_bytes(std::span(msg, 5)), buf, st);
  CHECK(st == p::Status::Ok && n == p::kHeaderSize + 5 + p::kTrailerSize);
  CHECK(buf[0] == std::byte{0x42} && buf[3] == std::byte{0x46});   // big-endian magic

  p::FrameView f; std::size_t used = 0;
  CHECK(p::decode(std::span(buf.data(), n), f, used) == p::Status::Ok && used == n);

  CHECK(f.header.message_id == 7 && f.payload.size() == 5);
  CHECK(std::memcmp(f.payload.data(), msg, 5) == 0);

  // ShutdownAck is a first-class, validated control message.
  h.type = static_cast<std::uint16_t>(p::MsgType::ShutdownAck);
  std::array<std::byte, p::kMaxFrame> ack_buf{};
  const auto ack_n = p::encode(h, {}, ack_buf, st);
  CHECK(st == p::Status::Ok && ack_n == p::kHeaderSize + p::kTrailerSize);
  CHECK(p::decode(std::span(ack_buf.data(), ack_n), f, used) == p::Status::Ok);
  CHECK(f.header.type == static_cast<std::uint16_t>(p::MsgType::ShutdownAck));
  h.type = 3;

  for (std::size_t k = 0; k < n; ++k)                               // every truncation
    CHECK(p::decode(std::span(buf.data(), k), f, used) == p::Status::NeedMore || k >= p::kHeaderSize);

  auto bad = buf; bad[24] ^= std::byte{1};
  CHECK(p::decode(std::span(bad.data(), n), f, used) == p::Status::BadChecksum);
  bad = buf; bad[5] = std::byte{2};
  CHECK(p::decode(std::span(bad.data(), n), f, used) == p::Status::BadVersion);
  bad = buf; bad[0] = std::byte{0};
  CHECK(p::decode(std::span(bad.data(), n), f, used) == p::Status::BadMagic);
  bad = buf; bad[12] = std::byte{0xff};                             // huge length, rejected pre-read
  CHECK(p::decode(std::span(bad.data(), p::kHeaderSize), f, used) == p::Status::TooLarge);
  bad = buf; bad[10] = std::byte{0x80};
  CHECK(p::decode(std::span(bad.data(), n), f, used) == p::Status::BadFlags);

  std::array<std::byte, 8> tiny{};
  CHECK(p::encode(h, {}, tiny, st) == 0 && st == p::Status::OutputTooSmall);

  // Stream: two frames, sequence 0 then 1 accepted; replay rejected.
  p::StreamDecoder sd;
  h.sequence = 1;
  std::array<std::byte, p::kMaxFrame> b2{};
  const auto n2 = p::encode(h, {}, b2, st);
  CHECK(sd.feed(std::span(buf.data(), n)) && sd.feed(std::span(b2.data(), n2)));
  CHECK(sd.next(f) == p::Status::Ok && sd.next(f) == p::Status::Ok && sd.next(f) == p::Status::NeedMore);
  CHECK(sd.feed(std::span(b2.data(), n2)) && sd.next(f) == p::Status::BadSequence && sd.poisoned());

  p::StreamDecoder big;
  std::array<std::byte, p::StreamDecoder::kCapacity + 1> flood{};
  CHECK(!big.feed(flood) && big.poisoned());

  std::printf(fails ? "protocol: %d failures\n" : "protocol: all passed\n", fails);
  return fails ? 1 : 0;
}
