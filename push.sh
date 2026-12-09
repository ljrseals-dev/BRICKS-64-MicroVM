#!/usr/bin/env bash
# Create the EMPTY repo ljrseals-dev/BRICK-64-MicroVM on GitHub first, then run this.
set -euo pipefail
cd "$(dirname "$0")"
chmod +x scripts/*.sh rootfs/*.sh tests/*/*.sh
git init -q 2>/dev/null || true
git checkout -B m0-m2-foundation
git add -A
git commit -qm "M0-M2: architecture, C++20 control plane, framed guest protocol, proof gate scaffolding"
git remote remove origin 2>/dev/null || true
git remote add origin git@github.com:ljrseals-dev/BRICK-64-MicroVM.git
git push -u origin m0-m2-foundation
