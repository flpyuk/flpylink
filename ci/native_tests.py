#!/usr/bin/env python3
"""Gate Linux and macOS packages on the complete enabled and executed Qt test list."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
COMMON = frozenset("""
    sshagent-password-sftp-isolation sshagent-private-session-reuse flpylink-mcp-live-file-tabs
    remmina-mcp-stdio flpylink-mcp-subcommand remmina-mcp-remote-operations remote-text-editor-draft
    draft-diff-hunks
    kio-copy-list-smoke sftp-listing-animation-empty-cache remote-file-sftp-only-and-ftp-modes
    sessionwindow-groups-ssh-tabs sessionworkspace-ssh-files ssh-agent-shared-session
    terminal-preview-isolated terminal-default-is-dark terminal-keyboard-semantics
    ssh-askpass-in-window-dialog remmina-mcp-shared-gui-session remmina-mcp-shared-gui-session-fontless
    profileconnection-redacts-secrets profiledocument-preserves-fields session-activity-ownership-ui
    mcp-configuration-settings-ui profileeditor-protocol-tabs preferencesdocument-preserves-secrets
    mcp-connection-approval-dialog mcp-connection-requests
    ssh-monitor ssh-monitor-panel ssh-forward-panel
    selection-transition-does-not-crash
""".split())
# KWallet fixtures and the application-private Linux worker are not available
# on macOS. Their absence there is not evidence that native Keychain works.
REQUIRED = {"linux": COMMON | {"ssh-askpass-wallet-persistence", "sftp-separate-auth-workers", "mcp-desktop-discovery"},
            "macos": COMMON}


def inventory(tests, platform):
    names = {test["name"] for test in tests}
    if len(names) != len(tests):
        raise ValueError("Duplicate CTest names")
    missing = REQUIRED[platform] - names
    disabled = {test["name"] for test in tests if any(
        p["name"] == "DISABLED" and p["value"] for p in test.get("properties", []))}
    if missing or disabled:
        raise ValueError(f"Missing release tests: {sorted(missing)}; disabled tests: {sorted(disabled)}")
    return names


def check_results(suite, planned):
    cases = suite.findall(".//testcase")
    names = {case.get("name") for case in cases}
    if len(names) != len(cases) or names != planned:
        raise ValueError(f"JUnit must contain each planned test exactly once. Missing: {sorted(planned - names)}")
    failed = [case.get("name") for case in cases if case.get("status", "run") not in {"run", "passed"}
              or any(case.find(tag) is not None for tag in ("skipped", "failure", "error"))]
    if failed:
        raise ValueError(f"Skipped or failed release tests: {failed}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=REQUIRED)
    parser.add_argument("build", type=Path)
    parser.add_argument("--dbus", default="dbus-run-session")
    args = parser.parse_args()
    if {"darwin": "macos", "linux": "linux"}.get(sys.platform) != args.platform:
        parser.error(f"Cannot certify {args.platform} tests on {sys.platform}")
    build = args.build.resolve(strict=True)
    command = ["ctest", "--test-dir", str(build)]
    listing = subprocess.check_output(command + ["--show-only=json-v1"], timeout=45)
    planned = inventory(json.loads(listing)["tests"], args.platform)
    # A fresh JUnit path prevents an old test report concealing an incomplete
    # run. Never activate the maintainer's own bus, clipboard or SSH agent.
    with tempfile.TemporaryDirectory(dir="/tmp", prefix="flpy-") as home, \
            tempfile.TemporaryDirectory(dir=build, prefix=".ctest-") as reports:
        env = dict(os.environ, HOME=home, CFFIXED_USER_HOME=home, XDG_CONFIG_HOME=home + "/config",
                   XDG_DATA_HOME=home + "/data", XDG_CACHE_HOME=home + "/cache",
                   XDG_RUNTIME_DIR=home + "/run", QT_QPA_PLATFORM="offscreen", TMPDIR=home + "/tmp",
                   PYTHONNOUSERSITE="1")
        for key in ("SSH_AUTH_SOCK", "SSH_AGENT_PID", "SSH_ASKPASS", "DBUS_SESSION_BUS_ADDRESS",
                    "DISPLAY", "WAYLAND_DISPLAY", "PYTHONOPTIMIZE"):
            env.pop(key, None)
        for subdir in ("config", "cache", "data", "run", "tmp"):
            (Path(home) / subdir).mkdir(mode=0o700)
        report = Path(reports) / "flpylink-ctest.xml"
        bus = ROOT / "qt/tests/isolated-wallet-bus.conf"
        subprocess.run([args.dbus, f"--config-file={bus}", "--", *command, "--output-on-failure",
                        "--no-tests=error", "--timeout", "120", "--output-junit", str(report)],
                       env=env, check=True)
        check_results(ET.parse(report).getroot(), planned)
        report.replace(build / report.name)
    print(f"Verified {len(planned)} executed test cases on {args.platform}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError, ET.ParseError) as error:
        sys.exit(f"FlpyLink native test gate: {error}")
