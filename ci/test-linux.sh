#!/usr/bin/env bash
# A green but reduced suite is not a release test.
set -euo pipefail
build="${1:?expected a CMake build directory}"
ctest --test-dir "$build" --show-only=json-v1 | python3 -c '
import json, sys
required = {"remmina-mcp-stdio", "flpylink-mcp-subcommand", "remmina-mcp-remote-operations",
            "flpylink-mcp-live-file-tabs", "ssh-askpass-in-window-dialog",
            "remmina-mcp-shared-gui-session", "remmina-mcp-shared-gui-session-fontless"}
tests = json.load(sys.stdin)["tests"]
enabled = {t["name"] for t in tests if not any(
    p["name"] == "DISABLED" and p["value"] for p in t["properties"])}
if required - enabled:
    sys.exit("Missing release tests (check Python, D-Bus and QTermWidget): " +
             ", ".join(sorted(required - enabled)))
'
# In particular, never activate the maintainer's own desktop wallet.
bus="$(cd "$(dirname "$0")/.." && pwd)/qt/tests/isolated-wallet-bus.conf"
dbus-run-session --config-file="$bus" -- \
    ctest --test-dir "$build" --output-on-failure --no-tests=error
