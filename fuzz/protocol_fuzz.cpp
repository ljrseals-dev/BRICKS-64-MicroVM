// Stream-level fuzzing: arbitrary chunking into the fixed-capacity decoder.
#include "brick64/protocol/frame.hpp"
extern "C" int LLVMFuzzerTestOneInput(const unsigned char* d, std::size_t n) {
  namespace p = brick64::protocol;
  static p::StreamDecoder sd;
  sd = p::StreamDecoder{};
  std::size_t i = 0;
  while (i < n) {
    const std::size_t chunk = 1 + (d[i] % 64);
    const std::size_t take = (n - i - 1) < chunk ? (n - i - 1) : chunk;
    if (!sd.feed(std::as_bytes(std::span(d + i + 1, take)))) break;
    i += take + 1;
    p::FrameView f;
    p::Status s;
    while ((s = sd.next(f)) == p::Status::Ok)
      if (f.payload.size() > p::kMaxPayload) __builtin_trap();
    if (s != p::Status::NeedMore && !sd.poisoned()) __builtin_trap();
    if (sd.poisoned()) break;
  }
  return 0;
}
