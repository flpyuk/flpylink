#!/usr/bin/env python3
"""Exercise MCP against an actual offscreen Remmina Qt GUI and fake SSH PTY."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

app_path, mcp_path = sys.argv[1:3]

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
    result = subprocess.run([mcp_path], input="".join(json.dumps(x) + "\n" for x in requests),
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
    fake_ssh.write_text("#!/bin/sh\nprintf 'READY_MCP_GUI\\n'\n"
                        "while IFS= read -r line; do printf 'MCP_ECHO:%s\\n' \"$line\"; done\n")
    fake_ssh.chmod(0o700)
    profile = profiles / "test.remmina"
    profile.write_text("[remmina]\nname=MCP GUI Integration\n"
                       "protocol=SSH\nserver=example.invalid\n"
                       "username=agent\nssh_auth=1\n", encoding="utf-8")
    env = dict(os.environ, HOME=directory, XDG_CONFIG_HOME=str(base / "config"),
               XDG_DATA_HOME=str(base / "data"), REMMINA_QT_SSH=str(fake_ssh),
               QT_QPA_PLATFORM="offscreen", LANG="C.UTF-8")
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
        finally:
            gui.terminate()
            try:
                gui.wait(timeout=3)
            except subprocess.TimeoutExpired:
                gui.kill()
                gui.wait(timeout=3)

print("Remmina MCP GUI shared-session smoke test passed")
