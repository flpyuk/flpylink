#!/usr/bin/env python3
"""Hermetic smoke test for Remmina Qt's newline-delimited stdio MCP server."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

command = sys.argv[1:]
with tempfile.TemporaryDirectory(prefix="remmina-mcp-") as tmp:
    home = Path(tmp)
    profiles = home / "data" / "remmina"
    profiles.mkdir(parents=True)
    (home / "config").mkdir()
    profile = profiles / "agent-test.remmina"
    profile.write_text(
        "[remmina]\nname=MCP Hermetic Test\nprotocol=SSH\n"
        "server=example.invalid\nusername=agent\nssh_auth=1\n"
        "password=NEVER_LEAK_THIS_SECRET\nssh_passphrase=.\n",
        encoding="utf-8",
    )
    env = dict(os.environ, HOME=tmp, XDG_DATA_HOME=str(home / "data"),
               XDG_CONFIG_HOME=str(home / "config"))
    for key in ("DISPLAY", "WAYLAND_DISPLAY", "QT_QPA_PLATFORM"):
        env.pop(key, None)
    requests = [
        {"jsonrpc": "2.0", "id": 1, "method": "initialize",
         "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                    "clientInfo": {"name": "remmina-smoke", "version": "1"}}},
        {"jsonrpc": "2.0", "method": "notifications/initialized"},
        {"jsonrpc": "2.0", "id": 2, "method": "ping"},
        {"jsonrpc": "2.0", "id": 3, "method": "tools/list"},
        {"jsonrpc": "2.0", "id": 4, "method": "tools/call",
         "params": {"name": "profile_list", "arguments": {}}},
        {"jsonrpc": "2.0", "id": 5, "method": "tools/call",
         "params": {"name": "profile_show",
                    "arguments": {"profile": str(profile), "details": True}}},
        {"jsonrpc": "2.0", "id": 6, "method": "tools/call",
         "params": {"name": "session_view", "arguments": {"session_id": "not-real"}}},
        {"jsonrpc": "2.0", "id": 7, "method": "tools/call",
         "params": {"name": "session_send", "arguments": {}}},
        {"jsonrpc": "2.0", "id": 8, "method": "unknown"},
    ]
    wire = "".join(json.dumps(msg) + "\n" for msg in requests)
    process = subprocess.run(command, input=wire, capture_output=True, text=True,
                             env=env, timeout=12, check=True)
    assert "NEVER_LEAK_THIS_SECRET" not in process.stdout
    responses = [json.loads(line) for line in process.stdout.splitlines()]
    assert len(responses) == 8, responses
    by_id = {obj["id"]: obj for obj in responses}
    assert set(by_id) == set(range(1, 9))
    assert by_id[1]["result"]["protocolVersion"] == "2025-06-18"
    assert by_id[1]["result"]["serverInfo"]["name"] == "FlpyLink"
    names = {tool["name"] for tool in by_id[3]["result"]["tools"]}
    assert names == {"profile_list", "profile_show", "session_list", "session_view",
                     "session_send", "session_key", "session_close", "activity_list", "ssh_exec", "ssh_pty_start",
                     "ssh_pty_read", "ssh_pty_write", "ssh_pty_close", "sftp_ls",
                     "sftp_stat", "sftp_cat", "sftp_mkdir", "sftp_rm", "sftp_cp",
                     "sftp_mv", "sftp_get", "sftp_put", "tab_list", "file_list",
                     "file_stat", "file_mkdir", "file_upload", "file_download",
                     "file_status", "file_cancel", "file_upload_tree", "file_download_tree"}, names
    assert "FlpyLink" in by_id[1]["result"]["instructions"]
    assert "MCP Hermetic Test" in str(by_id[4])
    assert "example.invalid" in str(by_id[5])
    assert by_id[6]["result"]["isError"] is True
    assert by_id[7]["result"]["isError"] is True
    assert by_id[8]["error"]["code"] == -32601
print("FlpyLink MCP stdio smoke test passed")
