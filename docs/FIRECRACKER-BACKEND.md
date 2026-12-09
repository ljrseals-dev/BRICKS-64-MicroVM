# Optional Firecracker API transport

The Firecracker client is an optional sibling control-plane transport. It does
not share the raw-KVM vCPU loop and does not implement KVM ioctls, guest memory,
virtqueues, or device emulation. Firecracker owns those responsibilities in
its own process.

Build it explicitly:

```sh
cmake -S . -B build/firecracker -G Ninja -DB64_BUILD_FIRECRACKER=ON -DB64_BUILD_GUEST=OFF
cmake --build build/firecracker
ctest --test-dir build/firecracker --output-on-failure
```

The client connects only to a caller-specified AF_UNIX socket. It uses a
nonblocking socket, a single three-second request deadline, a 1 MiB response
limit, strict HTTP status/header framing, and Linux peer-credential UID
verification (the effective UID by default). Transfer-Encoding is rejected;
responses must provide Content-Length, except bodyless 204/304 responses.
The socket path must be provisioned by the operator with restrictive
directory and socket permissions.

The client exposes machine configuration, boot-source configuration, and
InstanceStart. Process spawning, jailer setup, block-device registration,
guest-readiness measurement, and lifecycle rollback are intentionally not
implemented by this transport module. Raw KVM remains the default backend.
