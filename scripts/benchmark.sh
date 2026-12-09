#!/usr/bin/env bash
# Collect metrics for one kernel track into build/bench/<track>.kv
# Usage: scripts/benchmark.sh <track> [boots=20]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TRACK=${1:?track}; BOOTS=${2:-20}
[ -r /dev/kvm ] || { echo "no /dev/kvm: skipping"; exit 77; }
VMM="$ROOT/build/release/brick64-vmm"
OUT="$ROOT/build/bench"; mkdir -p "$OUT"
CONF="$OUT/$TRACK.conf"; JAIL=$(mktemp -d)
cat > "$CONF" <<EOF
kernel=$ROOT/build/kernel/$TRACK/arch/x86/boot/bzImage
initrd=$ROOT/build/rootfs/initramfs.cpio.zst
mem_mib=128
mem_max_mib=192
seed=1234
cmdline=console=ttyS0 panic=-1 printk.time=0 clocksource=tsc tsc=reliable nokaslr brick64.seed=1234 quiet
EOF
: > "$OUT/$TRACK.boots"
for i in $(seq "$BOOTS"); do
  /usr/bin/time -f '%M' -o "$OUT/rss.$i" "$VMM" "$CONF" "$JAIL" --report "$OUT/r.$i.json" >/dev/null
  python3 -c "import json,sys;d=json.load(open('$OUT/r.$i.json'))['boot_latency_us'];print(d['kernel_entry'],d['init'],d['agent_ready'])" >> "$OUT/$TRACK.boots"
done
pct() { sort -n | awk -v p="$1" '{a[NR]=$1} END{i=int((NR-1)*p/100)+1; print a[i]}'; }
M="$ROOT/build/kernel/$TRACK.manifest"
{
  grep -E '^(kernel_version|source_sha256|kernel_sha256|compiler_version|symbol_count)=' "$M"
  echo "rootfs_sha256=$(cut -d' ' -f1 "$ROOT/build/rootfs/initramfs.cpio.zst.sha256")"
  echo "boot_agent_ready_p50_us=$(awk '{print $3}' "$OUT/$TRACK.boots" | pct 50)"
  echo "boot_agent_ready_p99_us=$(awk '{print $3}' "$OUT/$TRACK.boots" | pct 99)"
  echo "boot_kernel_entry_p50_us=$(awk '{print $1}' "$OUT/$TRACK.boots" | pct 50)"
  echo "vmm_peak_rss_kib=$(cat "$OUT"/rss.* | sort -n | tail -1)"
  echo "bzimage_bytes=$(stat -c %s "$ROOT/build/kernel/$TRACK/arch/x86/boot/bzImage")"
  echo "seccomp_allowlist=$(python3 -c "import json;print(json.load(open('$OUT/r.1.json'))['seccomp_allowlist'])")"
  echo "vmm_binary_bytes=$(stat -c %s "$VMM")"
} > "$OUT/$TRACK.kv"
rm -rf "$JAIL"; echo "wrote $OUT/$TRACK.kv"
