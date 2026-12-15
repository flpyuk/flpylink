#!/usr/bin/env bash
# Verify public launchers and MCP protocol from an extracted Arch package.
set -euo pipefail

package="$(realpath "${1:?usage: $0 flpylink.pkg.tar.zst}")"
tests="$(cd "$(dirname "$0")" && pwd)"
state="$(mktemp -d)"
trap 'rm -rf -- "$state"' EXIT
bsdtar -xf "$package" -C "$state"
bash "$tests/verify-linux-package.sh" "$state"
