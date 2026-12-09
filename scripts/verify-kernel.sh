#!/usr/bin/env bash
# --audit <.config>          fail if denylisted options are y/m or required options are absent
# --audit-fragments-only     fail if fragments violate policy (CI-safe, no kernel tree)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DENY=$(grep -v '^#' "$ROOT/kernel/config/denylist.txt" | sed '/^$/d')
check_deny() {
  local f=$1 bad=0
  for o in $DENY; do
    if grep -Eq "^$o=(y|m)$" "$f"; then echo "DENIED: $o in $f"; bad=1; fi
  done
  return "$bad"
}
check_required() {
  local f=$1
  if ! grep -qx 'CONFIG_NET_NS=y' "$f"; then
    echo "REQUIRED: CONFIG_NET_NS=y missing from $f"; return 1
  fi
}
case "${1:-}" in
  --audit)
    f=${2:?config}
    check_deny "$f" && check_required "$f" && echo "kernel audit: pass"
    ;;
  --audit-fragments-only)
    rc=0
    for f in "$ROOT"/kernel/config/base.fragment "$ROOT"/kernel/config/virtio.fragment \
             "$ROOT"/kernel/config/security.fragment "$ROOT"/kernel/config/profiles/raw-kvm.fragment; do
      check_deny "$f" || rc=1
    done
    check_required "$ROOT/kernel/config/security.fragment" || rc=1
    [ "$rc" -eq 0 ] && echo "fragment audit: pass"
    exit "$rc"
    ;;
  *) echo "usage: $0 --audit <.config> | --audit-fragments-only"; exit 64 ;;
esac
