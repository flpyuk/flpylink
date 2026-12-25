#!/usr/bin/env python3
"""Exercise MCP against offscreen FlpyLink with fake SSH and offline profiles."""
import json
import os
import re
import shutil
import signal
import socket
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

def session_rows():
    listing = rpc("tools/call", {"name": "session_list", "arguments": {}})
    assert not listing["isError"], listing
    return {row["id"]: row for row in json.loads(listing["content"][0]["text"])}

def tab_rows():
    result = rpc("tools/call", {"name": "tab_list"})
    assert not result["isError"], result
    return {row["tab_id"]: row for row in result["structuredContent"]["tabs"]}

def open_session(selector):
    return rpc("tools/call", {"name": "session_open", "arguments": {"profile": str(selector)}})

def check_opened(result, protocol):
    assert not result["isError"], result
    opened = result["structuredContent"]
    assert opened == json.loads(result["content"][0]["text"]), result
    assert opened["ok"] is True and opened["managed"] is True, opened
    assert opened["visibility"] == "visible" and opened["state"] == "starting", opened
    tab = tab_rows()[opened["tab_id"]]
    assert opened["protocol"] == tab["protocol"] == protocol, (opened, tab)
    assert opened["source"] == tab["origin"] == "mcp", (opened, tab)
    assert tab["visible"] and tab["selected"], tab
    return opened, tab

with tempfile.TemporaryDirectory(prefix="remmina-mcp-gui-") as directory, socket.socket() as offline:
    # Reserve the port without listening. Even a failed guard cannot send a
    # native connection to an existing service or to a remote host.
    offline.bind(("127.0.0.1", 0))
    endpoint = f"127.0.0.1:{offline.getsockname()[1]}"
    base = Path(directory)
    # This directory is discovered on both XDG desktops and macOS.
    profiles = base / ".local" / "share" / "remmina"
    profiles.mkdir(parents=True)
    (base / "config").mkdir()
    fake_ssh = base / "fake-ssh"
    fake_ssh.write_text("#!/bin/sh\nprintf 'READY_MCP_GUI PID=%s\\n' \"$$\"\n"
                        "while IFS= read -r line; do\n"
                        "  [ \"$line\" != unified-key ] || trap '' HUP\n"
                        "  printf 'MCP_ECHO:%s\\n' \"$line\"\n"
                        "done\n")
    fake_ssh.chmod(0o700)

    def save_profile(name, protocol, auth=0, extra=""):
        path = profiles / f"{name}.remmina"
        path.write_text(f"[remmina]\nname={name}\nprotocol={protocol}\nserver={endpoint}\n"
                        f"username=agent\nssh_auth={auth}\n{extra}", encoding="utf-8")
        return path

    profile = save_profile("MCP GUI Integration", "SSH", auth=1)
    files = save_profile("Virtual files", "SFTP", auth=2)
    tunnel = save_profile("Tunnel", "SSH", auth=2, extra="ssh_tunnel_enabled=1\n")
    spice = save_profile("Unsupported", "SPICE")
    keyless = save_profile("No key", "SFTP", auth=1)
    gateway = save_profile("Gateway", "RDP", extra="gateway_server=example.invalid\n")
    duplicate = save_profile("Duplicate", "SSH", auth=2)
    shutil.copyfile(duplicate, profiles / "duplicate-name.remmina")
    password_profiles = {p: save_profile("Missing " + p, p) for p in ("SFTP", "SSH", "FTP", "RDP", "VNC")}
    outside = base / "outside.remmina"
    shutil.copyfile(profile, outside)
    env = dict(os.environ, HOME=directory, CFFIXED_USER_HOME=directory, XDG_CONFIG_HOME=str(base / "config"),
               XDG_DATA_HOME=str(profiles.parent), REMMINA_QT_SSH=str(fake_ssh),
               QT_QPA_PLATFORM="offscreen", LANG="C.UTF-8", REMMINA_CREDENTIAL_BACKEND="kwallet",
               REMMINA_QT_TEST_NO_PROMPT="1")
    for key in ("SSH_AUTH_SOCK", "SSH_AGENT_PID", "SSH_ASKPASS"):
        env.pop(key, None)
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

            def view(sid=session_id):
                content = rpc("tools/call", {"name": "session_view",
                                            "arguments": {"session_id": sid}})
                assert not content["isError"], content
                return content["content"][0]["text"]

            def wait_for_text(sid, text):
                for _ in range(80):
                    screen = view(sid)
                    if text in screen:
                        return
                    time.sleep(0.07)
                raise AssertionError((sid, text, screen))

            wait_for_text(session_id, "READY_MCP_GUI")
            send = rpc("tools/call", {"name": "session_send",
                                     "arguments": {"session_id": session_id, "text": "mcp integration"}})
            assert not send["isError"], send
            key = rpc("tools/call", {"name": "session_key",
                                    "arguments": {"session_id": session_id, "key": "Enter"}})
            assert not key["isError"], key
            wait_for_text(session_id, "MCP_ECHO:mcp integration")
            missing = rpc("tools/call", {"name": "session_view",
                                          "arguments": {"session_id": "stale-session"}})
            assert missing["isError"] is True

            # The outside file contains a valid profile but is not saved in
            # any discovery directory. Invalid calls must leave no extra tabs.
            for selector, reason in (("missing-profile", "profile_not_found"),
                                     ("Duplicate", "ambiguous_profile"),
                                     (outside, "profile_not_found"),
                                     (tunnel, "unsupported_tunnel"),
                                     (spice, "unsupported_protocol")):
                rejected = open_session(selector)
                assert rejected["isError"] and rejected["structuredContent"]["reason_code"] == reason, rejected
            unavailable = set()
            pending = None
            for protocol, path in password_profiles.items():
                result = open_session(path)
                data = result["structuredContent"]
                reason = data["reason_code"]
                if reason == "unsupported_protocol" and protocol != "SSH":
                    unavailable.add(protocol)
                elif pending is None:
                    assert not result["isError"] and data["state"] == "awaiting_confirmation", result
                    assert "tab_id" not in data and reason == "credential_unavailable", result
                    assert str(path) not in str(result) and endpoint not in str(result)
                    pending = data
                    assert open_session(path)["structuredContent"] == pending
                else:
                    assert result["isError"] and reason == "confirmation_busy", result
            poll = {"name": "session_open_status", "arguments": {"request_id": pending["request_id"]}}
            assert rpc("tools/call", poll)["structuredContent"] == pending
            poll["arguments"]["request_id"] = "stale"
            assert rpc("tools/call", poll)["structuredContent"]["reason_code"] == "request_not_found"
            if "RDP" not in unavailable:
                assert open_session(gateway)["structuredContent"]["reason_code"] == "unsupported_gateway"
            # Background commands never ask the GUI for a connection decision.
            failed = rpc("tools/call", {"name": "ssh_pty_start",
                                        "arguments": {"profile": str(password_profiles["SSH"])}})
            assert failed["isError"], failed
            assert set(tab_rows()) == set(session_rows()) == {session_id}

            # Every call starts a new client. Opening the same profile again
            # must leave the original terminal and input ownership untouched.
            opened, tab = check_opened(open_session("MCP GUI Integration"), "SSH")
            sid = opened["session_id"]
            assert sid != session_id and opened["tab_id"] == tab["session_id"] == sid, opened
            rows = session_rows()
            assert set(rows) == {session_id, sid} and rows[sid]["profile"] == "MCP GUI Integration", rows
            assert rows[sid]["visibility"] == "visible" and rows[sid]["source"] == "mcp", rows
            assert opened["input_owner"] == rows[sid]["input_owner"] == "mcp", rows
            wait_for_text(sid, "READY_MCP_GUI")
            for name, args in (("session_send", {"text": "open"}), ("session_key", {"key": "Enter"})):
                sent = rpc("tools/call", {"name": name, "arguments": {"session_id": sid, **args}})
                assert not sent["isError"], sent
            wait_for_text(sid, "MCP_ECHO:open")
            closed = rpc("tools/call", {"name": "session_close", "arguments": {"session_id": sid}})
            assert not closed["isError"] and set(session_rows()) == {session_id}, closed
            assert "MCP_ECHO:mcp integration" in view()

            # Every rpc() launches a fresh MCP process. The managed PTY must
            # outlive the creating stdio client and remain visible to the GUI.
            start = rpc("tools/call", {"name": "ssh_pty_start",
                                       "arguments": {"profile": str(profile)}})
            assert not start["isError"], start
            managed = json.loads(start["content"][0]["text"])
            assert managed["managed"] is True, managed
            mid = managed["session_id"]
            assert mid.startswith("ssh-") and mid != session_id
            by_id = session_rows()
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
            remaining = session_rows()
            assert mid not in remaining and session_id in remaining, remaining
            # The fake child ignores SIGHUP. Verify it is actually reaped
            # while the original GUI tab continues working.
            for _ in range(100):
                if not pty_alive(): break
                time.sleep(0.025)
            assert not pty_alive(), "closed PTY child still running"
            assert "MCP_ECHO:mcp integration" in view()

            # Opening a saved SFTP path creates a file tab, without granting
            # file access or adding an SSH terminal. Login can still fail.
            reply = open_session(files)
            if "SFTP" in unavailable:
                assert reply["isError"] and reply["structuredContent"]["reason_code"] == "unsupported_protocol", reply
            else:
                opened, tab = check_opened(reply, "SFTP")
                assert not {"session_id", "input_owner"}.intersection(opened), opened
                assert not {"session_id", "input_owner"}.intersection(tab), tab
                assert not tab["file_agent_allowed"] and not tab["file_agent_local_allowed"], tab
                assert not tab["file_session_ready"] and not opened["reused"], tab
                reuse = open_session("Virtual files")["structuredContent"]
                assert reuse["reused"] and reuse["tab_id"] == opened["tab_id"], reuse
                assert set(tab_rows()) == {session_id, opened["tab_id"]}
            assert set(session_rows()) == {session_id}
        finally:
            gui.terminate()
            try:
                gui.wait(timeout=3)
            except subprocess.TimeoutExpired:
                gui.kill()
                gui.wait(timeout=3)

    # Stage a private GUI with a fake wallet helper. Only the reserved loopback
    # port is used. A successful response means a tab exists, not a login.
    if sys.platform.startswith("linux") and "--fontless" not in sys.argv:
        original = Path(app_path).resolve()
        staged = base / original.name
        shutil.copy2(original, staged)
        helper = base / (original.name + "-askpass")
        helper.write_text("""#!/bin/sh
test "$REMMINA_ASKPASS_NO_PROMPT" = 1 || exit 1
test "$REMMINA_SECRET_KEY" = password || exit 1
case "$1" in
    --check) exit 0 ;;
    --lookup) printf 'fixture-only' ;;
    *) exit 1 ;;
esac
""")
        helper.chmod(0o700)
        settings = base / "config" / "Remmina" / "Remmina Qt.conf"
        settings.parent.mkdir(exist_ok=True)
        settings.write_text("[ai]\nglobalAccess=true\n")
        libs = [str(original.parent)]
        if env.get("LD_LIBRARY_PATH"):
            libs.append(env["LD_LIBRARY_PATH"])
        stage_env = dict(env, LD_LIBRARY_PATH=os.pathsep.join(libs))
        with open(base / "staged.log", "w", encoding="utf-8") as log:
            gui = subprocess.Popen([staged, "--session-manager"], stdout=log, stderr=log, env=stage_env)
            try:
                for _ in range(100):
                    assert gui.poll() is None, (base / "staged.log").read_text()
                    if "reason_code" not in rpc("tools/call", {"name": "tab_list"})["structuredContent"]:
                        break
                    time.sleep(0.05)
                for protocol in ("SFTP", "FTP", "RDP", "VNC"):
                    if protocol in unavailable:
                        continue
                    path = save_profile("Saved " + protocol, protocol, extra="flpylink_proxy=direct\n")
                    opened, tab = check_opened(open_session(path), protocol)
                    assert "session_id" not in opened and "session_id" not in tab
                    if protocol in ("SFTP", "FTP"):
                        assert tab["file_agent_global"] and not tab["file_session_ready"], tab
                        blocked = rpc("tools/call", {"name": "file_list", "arguments": {"tab_id": opened["tab_id"]}})
                        assert blocked["isError"] and blocked["structuredContent"]["reason_code"] == "file_session_not_ready", blocked
                if "SFTP" not in unavailable:
                    request = open_session(keyless)["structuredContent"]
                    assert request["state"] == "awaiting_confirmation" and request["reason_code"] == "private_key_unavailable"
                assert not session_rows()
                # Count all MCP-created tabs when enforcing the shared cap.
                for _ in range(8 - len(tab_rows())):
                    check_opened(open_session(profile), "SSH")
                limit = open_session(profile)
                assert limit["isError"] and limit["structuredContent"]["reason_code"] == "session_limit", limit
                assert len(tab_rows()) == 8
            finally:
                gui.terminate()
                gui.wait(timeout=5)
        assert "fixture-only" not in (base / "staged.log").read_text()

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
            by_id = session_rows()
            assert by_id[mid]["source"] == "mcp" and by_id[mid]["visibility"] == "hidden", by_id
            # D-Bus attach is the same operation the manager's Open Terminal
            # button invokes; it reveals the existing widget without reconnecting.
            attached = subprocess.run(["dbus-send", "--session", "--print-reply",
                "--dest=org.remmina.RemminaQt", "/RemminaQt",
                "org.remmina.RemminaQt.agentSessionAttach", "string:" + mid],
                env=env, capture_output=True, text=True)
            assert "boolean true" in attached.stdout, attached.stderr
            by_id = session_rows()
            assert by_id[mid]["visibility"] == "visible", by_id
            assert not rpc("tools/call", {"name": "session_close", "arguments": {"session_id": mid}})["isError"]
            opened, tab = check_opened(open_session(profile), "SSH")
            assert opened["session_id"] != mid
            assert not rpc("tools/call", {"name": "session_close",
                                          "arguments": {"session_id": opened["session_id"]}})["isError"]
        finally:
            if pid:
                try: os.kill(pid, signal.SIGTERM)
                except ProcessLookupError: pass

print("Remmina MCP GUI shared-session smoke test passed")
