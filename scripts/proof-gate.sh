#!/usr/bin/env bash
# Proof gate. Fails fast. Usage:
#   scripts/proof-gate.sh                 baseline=lts candidate=mainline
#   scripts/proof-gate.sh --matrix        same, invoked from CTest
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BASE=${BASE:-lts}; CAND=${CAND:-mainline}
cd "$ROOT"
echo "[1/7] sanitizer build + unit tests"
cmake --preset asan-ubsan >/dev/null && cmake --build --preset asan-ubsan
ctest --preset unit
echo "[2/7] fuzz smoke (60s each, if clang available)"
if command -v clang++ >/dev/null; then
  cmake --preset fuzz >/dev/null && cmake --build --preset fuzz
  for f in vsock_parser_fuzz protocol_fuzz config_loader_fuzz; do
    build/fuzz/$f -max_total_time=60 -timeout=5 -rss_limit_mb=512 >/dev/null 2>&1 || { echo "fuzz: $f found a crash"; exit 1; }
  done
fi
[ -r /dev/kvm ] || { echo "no /dev/kvm: KVM stages skipped"; exit 77; }
echo "[3/7] release build"
cmake --preset release >/dev/null && cmake --build --preset release
echo "[4/7] kernels"
for t in "$BASE" "$CAND"; do scripts/build-kernel.sh "$t"; done
echo "[5/7] rootfs (built twice, hashes must match)"
mkdir -p build/rootfs
rootfs/build-rootfs.sh build/release build/rootfs/a.cpio.zst >/dev/null
rootfs/build-rootfs.sh build/release build/rootfs/initramfs.cpio.zst >/dev/null
cmp build/rootfs/a.cpio.zst build/rootfs/initramfs.cpio.zst || { echo "rootfs not reproducible"; exit 1; }
echo "[6/7] determinism + ABI"
tests/determinism/run-determinism.sh 10
tests/abi/run-abi.sh
echo "[7/7] benchmark + compare"
for t in "$BASE" "$CAND"; do scripts/benchmark.sh "$t"; done
echo "sanitizers=PASS" >> build/bench/$CAND.kv
echo "abi_tests=PASS" >> build/bench/$CAND.kv
echo "determinism=PASS" >> build/bench/$CAND.kv
build/release/b64-bench-compare build/bench/$BASE.kv build/bench/$CAND.kv \
  benchmarks/thresholds.kv build/bench/report.json build/bench/report.csv
echo "ACCEPT: build/bench/report.json"
