# Kernel upgrade policy

1. Pin the version and the tarball sha256 in `kernel/manifests/kernel.lock`. Verify the signature against the offline keyring.
2. Run `scripts/build-kernel.sh <track>`. Drift from `approved-<track>.config` fails the build. Re-approve only after a human has reviewed the diff.
3. Run `scripts/proof-gate.sh` with `BASE` set to the current track and `CAND` set to the new one. A REJECT blocks the upgrade.
4. **Stop rule:** if a new kernel version or feature needs changes to the VM layout (memory map, boot params, devices, ports) or to the protocol, do not patch it in. Write a refactor proposal first, and land it as its own change with its own proof-gate run.
5. Upgrades never happen automatically and never change the host unattended.
