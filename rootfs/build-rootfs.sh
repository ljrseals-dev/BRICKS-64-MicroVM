#!/usr/bin/env bash
# Deterministic initramfs: fixed mtimes/uids, sorted entries, newc cpio, zstd.
# Usage: rootfs/build-rootfs.sh <build-dir> <out.cpio.zst>
set -euo pipefail
BUILD=${1:?build dir}; OUT=${2:?output}
export SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-1767225600}   # 2026-01-01T00:00:00Z
export LC_ALL=C TZ=UTC
STAGE=$(mktemp -d); trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE"/{sbin,proc,dev,tmp,etc}
install -m 0755 "$BUILD/b64-init"        "$STAGE/sbin/init"
install -m 0755 "$BUILD/b64-guest-agent" "$STAGE/sbin/b64-guest-agent"
ln -s sbin/init "$STAGE/init"
printf 'brick64\n' > "$STAGE/etc/hostname"
find "$STAGE" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
( cd "$STAGE" && find . -mindepth 1 -print0 | sort -z |
  cpio --null --create --format=newc --owner=0:0 --reproducible --quiet ) |
  zstd -19 -T1 --no-progress -q -o "$OUT" -f
sha256sum "$OUT" | tee "$OUT.sha256"
