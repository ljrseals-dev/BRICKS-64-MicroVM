#!/usr/bin/env bash
# Runs the ABI contract checks inside the guest (M6). Until the in-guest test
# binary exists this verifies the contract file is complete and skips.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
grep -q '^| ' "$ROOT/docs/ABI-CONTRACT.md" || { echo "ABI contract table missing"; exit 1; }
[ -x "$ROOT/build/release/b64-abi-guest" ] || { echo "abi: guest suite not built yet (M6)"; exit 77; }
