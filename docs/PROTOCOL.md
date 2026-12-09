# Host ↔ guest frame protocol v1

All integers big-endian. Header 24 bytes, trailer 4 bytes.

| Offset | Size | Field | Rule |
|---|---|---|---|
| 0 | 4 | magic | `0x42363446` ("B64F") else `BadMagic` |
| 4 | 2 | version | must equal 1 else `BadVersion` (fail closed) |
| 6 | 2 | message_id | correlates request/response |
| 8 | 2 | type | 1..8 else `BadType` |
| 10 | 2 | flags | only bit0 (FINAL) allowed |
| 12 | 4 | length | ≤ 16384 else `TooLarge`, checked before payload |
| 16 | 8 | sequence | strictly 0,1,2,… per direction, no wrap |
| 24 | N | payload | opaque bytes, never a path |
| 24+N | 4 | crc32c | Castagnoli over bytes [0, 24+N) |

Types: 1 Hello · 2 Ready · 3 Ping · 4 Pong · 5 Exec · 6 Result · 7 Error · 8 Shutdown · 9 ShutdownAck.

Shutdown lifecycle: guest sends `Ready` with an 8-byte big-endian guest `CLOCK_MONOTONIC` timestamp; host sends `Ping` with an 8-byte host timestamp; guest echoes it in `Pong`; host then sends `Shutdown`; guest replies `ShutdownAck` with its guest monotonic timestamp and exits. Guest PID 1 reaps the agent and powers off. The host accepts the shutdown marker / KVM shutdown only after a valid `ShutdownAck`. Host and guest clock values are separate domains: compare only within each domain; use host timestamps for end-to-end latency.

Buffers: the stream decoder holds at most 2 × 16412 bytes. Overflow, a bad
frame, or a bad sequence **poisons** the stream; there is no resync. The host
then stops the VM (`protocol_violation`).

Ownership: a decoded payload is a view into the decoder buffer, valid until
the next `feed()`/`next()`. No allocation anywhere in the codec.

Transport: raw-KVM backend uses COM2 (0x2f8) data/LSR registers. The
Firecracker backend will carry the same frames over virtio-vsock.
