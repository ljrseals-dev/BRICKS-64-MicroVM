#!/usr/bin/env bash
# N cold boots with pinned seed, fixed clocksource, no KASLR, RDRAND/RDSEED
# hidden. Compares a hash of the console output with timestamps stripped.
# "Invariant-verified", not bit-exact replay (see docs/ARCHITECTURE.md).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
N=${1:-5}
[ -r /dev/kvm ] || { echo "no /dev/kvm"; exit 77; }
[ -f "$ROOT/build/bench/lts.conf" ] || { echo "run scripts/benchmark.sh lts first"; exit 77; }
JAIL=$(mktemp -d); trap 'rm -rf "$JAIL"' EXIT
first=""
for i in $(seq "$N"); do
  h=$("$ROOT/build/release/brick64-vmm" "$ROOT/build/bench/lts.conf" "$JAIL" 2>/dev/null |
      sed -E 's/[0-9]+\.[0-9]+//g' | sha256sum | cut -d' ' -f1)
  [ -z "$first" ] && first=$h
  [ "$h" = "$first" ] || { echo "determinism: boot $i diverged"; exit 1; }
done
echo "determinism: $N boots invariant ($first)"
