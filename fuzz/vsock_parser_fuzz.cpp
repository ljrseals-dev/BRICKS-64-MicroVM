#include "brick64/protocol/frame.hpp"
extern "C" int LLVMFuzzerTestOneInput(const unsigned char* d, std::size_t n) {
  namespace p = brick64::protocol;
  p::FrameView f; std::size_t used = 0;
  auto in = std::as_bytes(std::span(d, n));
  if (p::decode(in, f, used) == p::Status::Ok) {
    if (used > n || f.payload.size() > p::kMaxPayload) __builtin_trap();
    // Round-trip: re-encode must reproduce the consumed bytes exactly.
    std::array<std::byte, p::kMaxFrame> out{};
    p::Status st{};
    const auto m = p::encode(f.header, f.payload, out, st);
    if (m != used) __builtin_trap();
    for (std::size_t i = 0; i < m; ++i) if (out[i] != in[i]) __builtin_trap();
  }
  return 0;
}
