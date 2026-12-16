#!/usr/bin/env bash
# A green but reduced suite is not a release test.
set -euo pipefail
build="${1:?expected a CMake build directory}"
ctest --test-dir "$build" --show-only=json-v1 | python3 -c '
import json, sys
required = {"remmina-mcp-stdio", "flpylink-mcp-subcommand", "remmina-mcp-remote-operations",
            "flpylink-mcp-live-file-tabs", "ssh-askpass-in-window-dialog",
            "remmina-mcp-shared-gui-session", "remmina-mcp-shared-gui-session-fontless",
            "selection-transition-does-not-crash", "remote-text-editor-draft",
            "kio-copy-list-smoke", "sftp-separate-auth-workers", "sftp-listing-animation-empty-cache", "remote-file-sftp-only-and-ftp-modes",
            "sessionwindow-groups-ssh-tabs", "sessionworkspace-ssh-files", "ssh-agent-shared-session",
            "terminal-default-is-dark", "terminal-keyboard-semantics", "terminal-preview-isolated",
            "sshagent-password-sftp-isolation", "sshagent-private-session-reuse", "ssh-askpass-wallet-persistence",
            "profileconnection-redacts-secrets", "profiledocument-preserves-fields",
            "session-activity-ownership-ui", "mcp-configuration-settings-ui", "profileeditor-protocol-tabs", "preferencesdocument-preserves-secrets"}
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
    ctest --test-dir "$build" --output-on-failure --no-tests=error --timeout 120 \
        --output-junit "$(realpath "$build")/flpylink-ctest.xml"
python3 - "$build/flpylink-ctest.xml" <<'PY'
import sys
import xml.etree.ElementTree as ET
cases = ET.parse(sys.argv[1]).findall(".//testcase")
omitted = [case.get("name") for case in cases if case.find("skipped") is not None
           or case.get("status", "run") not in {"run", "passed"}]
if not cases or omitted:
    sys.exit(f"Release tests cannot be skipped: {omitted}")
print(f"Verified {len(cases)} executed test cases")
PY
