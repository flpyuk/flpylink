#!/usr/bin/env python3
"""Exercise MCP against an actual offscreen Remmina Qt GUI and fake SSH PTY."""
import json
import os
import re
import shutil
import signal
from pathlib import Path
import subprocess
import sys
import tempfile
import time

app_path, mcp_path = sys.argv[1:3]
mcp_command = [mcp_path, "mcp"] if "--mcp-subcommand" in sys.argv[3:] else [mcp_path]

def rpc(method, params=None):
    requests = [
        {"jsonrpc": "2.0", "id": 1, "method": "initialize",
         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                    "clientInfo": {"name": "mcp-gui-test", "version": "1"}}},
        {"jsonrpc": "2.0", "method": "notifications/initialized"},
        {"jsonrpc": "2.0", "id": 2, "method": method},
    ]
    if params is not None:
        requests[-1]["params"] = params
    result = subprocess.run(mcp_command, input="".join(json.dumps(x) + "\n" for x in requests),
                            capture_output=True, text=True, check=True, timeout=8, env=env)
    output = [json.loads(line) for line in result.stdout.splitlines()]
    assert len(output) == 2, (output, result.stderr)
    assert output[1]["id"] == 2
    return output[1]["result"]

with tempfile.TemporaryDirectory(prefix="remmina-mcp-gui-") as directory:
    base = Path(directory)
    profiles = base / "data" / "remmina"
    profiles.mkdir(parents=True)
    (base / "config").mkdir()
    fake_ssh = base / "fake-ssh"
    fake_ssh.write_text("#!/bin/sh\nprintf 'READY_MCP_GUI PID=%s\\n' \"$$\"\n"
                        "while IFS= read -r line; do\n"
                        "  [ \"$line\" != unified-key ] || trap '' HUP\n"
                        "  printf 'MCP_ECHO:%s\\n' \"$line\"\n"
                        "done\n")
    fake_ssh.chmod(0o700)
    profile = profiles / "test.remmina"
    profile.write_text("[remmina]\nname=MCP GUI Integration\n"
                       "protocol=SSH\nserver=example.invalid\n"
                       "username=agent\nssh_auth=1\n", encoding="utf-8")
    env = dict(os.environ, HOME=directory, XDG_CONFIG_HOME=str(base / "config"),
               XDG_DATA_HOME=str(base / "data"), REMMINA_QT_SSH=str(fake_ssh),
               QT_QPA_PLATFORM="offscreen", LANG="C.UTF-8")
    # Also exercise a minimal runner without installed terminal fonts. Qt's
    # fallback metrics vary, making tiny, unshown terminal viewports fail.
    if "--fontless" in sys.argv[3:]:
        fonts = base / "no-fonts"
        fonts.mkdir()
        fontconfig = base / "fonts.conf"
        fontconfig.write_text(f'<fontconfig><dir>{fonts}</dir></fontconfig>', encoding="utf-8")
        env["FONTCONFIG_FILE"] = str(fontconfig)
    runtime = base / "runtime"
    runtime.mkdir(mode=0o700)
    env["XDG_RUNTIME_DIR"] = str(runtime)
    with open(base / "gui.log", "w", encoding="utf-8") as log:
        gui = subprocess.Popen([app_path, str(profile)], stdout=log, stderr=log, env=env)
        try:
            session_id = None
            for _ in range(100):
                assert gui.poll() is None, (base / "gui.log").read_text()
                listing = rpc("tools/call", {"name": "session_list", "arguments": {}})
                if not listing["isError"]:
                    sessions = json.loads(listing["content"][0]["text"])
                    if sessions:
                        session_id = sessions[0]["id"]
                        break
                time.sleep(0.07)
            assert session_id, (base / "gui.log").read_text()

            def view():
                content = rpc("tools/call", {"name": "session_view",
                                            "arguments": {"session_id": session_id}})
                assert not content["isError"], content
                return content["content"][0]["text"]

            for _ in range(80):
                if "READY_MCP_GUI" in view():
                    break
                time.sleep(0.07)
            assert "READY_MCP_GUI" in view()

            send = rpc("tools/call", {"name": "session_send",
                                     "arguments": {"session_id": session_id, "text": "mcp integration"}})
            assert not send["isError"], send
            key = rpc("tools/call", {"name": "session_key",
                                    "arguments": {"session_id": session_id, "key": "Enter"}})
            assert not key["isError"], key
            for _ in range(80):
                if "MCP_ECHO:mcp integration" in view():
                    break
                time.sleep(0.07)
            assert "MCP_ECHO:mcp integration" in view(), view()
            missing = rpc("tools/call", {"name": "session_view",
                                          "arguments": {"session_id": "stale-session"}})
            assert missing["isError"] is True
            # Every rpc() launches a fresh MCP process. The managed PTY must
            # outlive the creating stdio client and remain visible to the GUI.
            start = rpc("tools/call", {"name": "ssh_pty_start",
                                       "arguments": {"profile": str(profile)}})
            assert not start["isError"], start
            managed = json.loads(start["content"][0]["text"])
            assert managed["managed"] is True, managed
            mid = managed["session_id"]
            assert mid.startswith("ssh-") and mid != session_id
            listing = rpc("tools/call", {"name": "session_list", "arguments": {}})
            sessions = json.loads(listing["content"][0]["text"])
            by_id = {entry["id"]: entry for entry in sessions}
            assert by_id[session_id]["source"] == "gui", by_id
            assert by_id[mid]["source"] == "mcp", by_id
            assert by_id[mid]["input_owner"] == "mcp", by_id
            def managed_call(name, **kwargs):
                return rpc("tools/call", {"name": name, "arguments": {"session_id": mid, **kwargs}})
            out = ""
            for _ in range(60):
                r = managed_call("ssh_pty_read")
                assert not r["isError"], r
                out += json.loads(r["content"][0]["text"])["output"]
                if "READY_MCP_GUI" in out: break
                time.sleep(0.06)
            assert "READY_MCP_GUI" in out, out
            # Another client starts at its own cursor and sees retained output.
            independent = managed_call("ssh_pty_read")
            assert "READY_MCP_GUI" in json.loads(independent["content"][0]["text"])["output"], independent
            written = managed_call("ssh_pty_write", text="unified-pty\n")
            assert not written["isError"], written
            for _ in range(60):
                r = managed_call("session_view")
                assert not r["isError"], r
                if "MCP_ECHO:unified-pty" in r["content"][0]["text"]: break
                time.sleep(0.06)
            assert "MCP_ECHO:unified-pty" in r["content"][0]["text"], (
                r, managed_call("ssh_pty_read"), gui.poll(), (base / "gui.log").read_text())
            # A second operation uses the same terminal, not a second connection.
            assert not managed_call("session_send", text="unified-key")["isError"]
            assert not managed_call("session_key", key="Enter")["isError"]
            for _ in range(60):
                r = managed_call("session_view")
                if "MCP_ECHO:unified-key" in r["content"][0]["text"]: break
                time.sleep(0.06)
            assert "MCP_ECHO:unified-key" in r["content"][0]["text"], r
            # GUI-created sessions retain the previous visible-screen-only policy.
            assert rpc("tools/call", {"name": "ssh_pty_read",
                       "arguments": {"session_id": session_id}})["isError"]
            pty_output = json.loads(managed_call("ssh_pty_read")["content"][0]["text"])["output"]
            pty_pid = re.search(r"READY_MCP_GUI PID=(\d+)", pty_output).group(1)
            def pty_alive():
                try:
                    os.kill(int(pty_pid), 0)
                    return True
                except ProcessLookupError:
                    return False

            assert pty_alive(), pty_output
            closed = managed_call("ssh_pty_close")
            assert not closed["isError"], (closed, gui.poll(), (base / "gui.log").read_text())
            listing = rpc("tools/call", {"name": "session_list", "arguments": {}})
            assert not listing["isError"], (listing, gui.poll(), (base / "gui.log").read_text())
            closed_ids = {e["id"] for e in json.loads(listing["content"][0]["text"])}
            assert mid not in closed_ids and session_id in closed_ids, listing
            # The fake child ignores SIGHUP. Verify it is actually reaped
            # while the original GUI tab continues working.
            for _ in range(100):
                if not pty_alive(): break
                time.sleep(0.025)
            assert not pty_alive(), "closed PTY child still running"
            assert "MCP_ECHO:mcp integration" in view()
        finally:
            gui.terminate()
            try:
                gui.wait(timeout=3)
            except subprocess.TimeoutExpired:
                gui.kill()
                gui.wait(timeout=3)

    # The Linux fixture supplies a synthetic DISPLAY for automatic startup.
    # macOS must test this separately in a logged-in Aqua session; an
    # offscreen run still covers an already-running GUI and both SSH modes.
    if sys.platform != "darwin" and shutil.which("dbus-send"):
        env["DISPLAY"] = ":remmina-test-offscreen"
        pid = None
        try:
            start = rpc("tools/call", {"name": "ssh_pty_start", "arguments": {"profile": str(profile)}})
            # Fetch the owner PID on this isolated test bus for cleanup even
            # when the subsequent assertions fail.
            reply = subprocess.run(["dbus-send", "--session", "--print-reply",
                "--dest=org.freedesktop.DBus", "/org/freedesktop/DBus",
                "org.freedesktop.DBus.GetConnectionUnixProcessID",
                "string:org.remmina.RemminaQt"], env=env, capture_output=True, text=True)
            match = re.search(r"uint32\s+(\d+)", reply.stdout)
            if match: pid = int(match.group(1))
            assert not start["isError"], start
            assert pid, reply.stderr
            mid = json.loads(start["content"][0]["text"])["session_id"]
            listing = rpc("tools/call", {"name": "session_list", "arguments": {}})
            by_id = {e["id"]: e for e in json.loads(listing["content"][0]["text"])}
            assert by_id[mid]["source"] == "mcp" and by_id[mid]["visibility"] == "hidden", by_id
            # D-Bus attach is the same operation the manager's Open Terminal
            # button invokes; it reveals the existing widget without reconnecting.
            attached = subprocess.run(["dbus-send", "--session", "--print-reply",
                "--dest=org.remmina.RemminaQt", "/RemminaQt",
                "org.remmina.RemminaQt.agentSessionAttach", "string:" + mid],
                env=env, capture_output=True, text=True)
            assert "boolean true" in attached.stdout, attached.stderr
            listing = rpc("tools/call", {"name": "session_list", "arguments": {}})
            by_id = {e["id"]: e for e in json.loads(listing["content"][0]["text"])}
            assert by_id[mid]["visibility"] == "visible", by_id
            assert not rpc("tools/call", {"name": "session_close", "arguments": {"session_id": mid}})["isError"]
        finally:
            if pid:
                try: os.kill(pid, signal.SIGTERM)
                except ProcessLookupError: pass

print("Remmina MCP GUI shared-session smoke test passed")
