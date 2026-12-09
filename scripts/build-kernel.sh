#!/usr/bin/env bash
# Reproducible kernel build. Offline: the tarball and its .sign must already
# be in kernel/sources/. Usage: scripts/build-kernel.sh <lts|mainline> [--approve]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TRACK=${1:?lts|mainline}; APPROVE=${2:-}
LOCK="$ROOT/kernel/manifests/kernel.lock"
VER=$(grep "^$TRACK.version=" "$LOCK" | cut -d= -f2)
SHA=$(grep "^$TRACK.sha256=" "$LOCK" | cut -d= -f2)
[[ "$VER$SHA" == *PIN_REQUIRED* ]] && { echo "kernel.lock: $TRACK not pinned"; exit 3; }
SRC="$ROOT/kernel/sources/linux-$VER.tar.xz"
echo "$SHA  $SRC" | sha256sum -c --quiet
xz -dc "$SRC" | gpgv --keyring "$ROOT/kernel/manifests/keyring.gpg" "$SRC.sign" - \
  || xz -dc "$SRC" | gpgv --keyring "$ROOT/kernel/manifests/keyring.gpg" "${SRC%.xz}.sign" -

export SOURCE_DATE_EPOCH=1767225600 KBUILD_BUILD_TIMESTAMP="@1767225600"
export KBUILD_BUILD_USER=brick64 KBUILD_BUILD_HOST=brick64 KBUILD_BUILD_VERSION=1
export LC_ALL=C TZ=UTC
OUT="$ROOT/build/kernel/$TRACK"; rm -rf "$OUT"; mkdir -p "$OUT"
tar -xJf "$SRC" -C "$OUT" --strip-components=1
for p in "$ROOT"/kernel/patches/*.patch; do [ -e "$p" ] && patch -d "$OUT" -p1 < "$p"; done
cd "$OUT"
make -s tinyconfig
./scripts/kconfig/merge_config.sh -m .config \
  "$ROOT/kernel/config/base.fragment" "$ROOT/kernel/config/virtio.fragment" \
  "$ROOT/kernel/config/security.fragment" "$ROOT/kernel/config/profiles/raw-kvm.fragment"
make -s olddefconfig
"$ROOT/scripts/verify-kernel.sh" --audit "$OUT/.config"
APPROVED="$ROOT/kernel/manifests/approved-$TRACK.config"
if [[ "$APPROVE" == "--approve" ]]; then
  grep '^CONFIG_' .config | sort > "$APPROVED"; echo "approved config written: review & commit it"
else
  [ -f "$APPROVED" ] || { echo "no approved config for $TRACK (run with --approve after review)"; exit 4; }
  diff -u "$APPROVED" <(grep '^CONFIG_' .config | sort) || { echo "config drift vs approved"; exit 5; }
fi
make -s -j"$(nproc)" bzImage
{
  echo "track=$TRACK"; echo "kernel_version=$VER"; echo "source_sha256=$SHA"
  echo "kernel_sha256=$(sha256sum arch/x86/boot/bzImage | cut -d' ' -f1)"
  echo "config_sha256=$(grep '^CONFIG_' .config | sort | sha256sum | cut -d' ' -f1)"
  echo "compiler_version=$(${CC:-gcc} --version | head -1)"
  echo "symbol_count=$(wc -l < System.map)"
} > "$ROOT/build/kernel/$TRACK.manifest"
cat "$ROOT/build/kernel/$TRACK.manifest"
