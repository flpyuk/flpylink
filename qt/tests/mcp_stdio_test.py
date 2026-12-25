#!/usr/bin/env python3
"""Hermetic smoke test for FlpyLink's newline-delimited stdio MCP server."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

command = sys.argv[1:]
with tempfile.TemporaryDirectory(prefix="remmina-mcp-") as tmp:
    home = Path(tmp)
    # The production legacy fallback works on both XDG and Cocoa.
    profiles = home / ".local" / "share" / "remmina"
    profiles.mkdir(parents=True)
    (home / "config").mkdir()
    profile = profiles / "agent-test.remmina"
    profile.write_text(
        "[remmina]\nname=MCP Hermetic Test\nprotocol=SSH\n"
        "server=example.invalid\nusername=agent\nssh_auth=1\n"
        "password=NEVER_LEAK_THIS_SECRET\nssh_passphrase=.\n",
        encoding="utf-8",
    )
    (profiles / "files.remmina").write_text(
        "[remmina]\nname=Assets East\nprotocol=SFTP\ngroup=Production\n"
        "server=hidden.invalid\nusername=private-user\n",
        encoding="utf-8",
    )
    env = dict(os.environ, HOME=tmp, XDG_DATA_HOME=str(home / "data"),
               XDG_CONFIG_HOME=str(home / "config"),
               REMMINA_QT_HEADLESS_PTY="1", REMMINA_QT_SSH="/usr/bin/false",
               DBUS_SESSION_BUS_ADDRESS=f"unix:path={home / 'no-dbus.sock'}")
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
        {"jsonrpc": "2.0", "id": 9, "method": "tools/call",
         "params": {"name": "tab_list", "arguments": {}}},
        {"jsonrpc": "2.0", "id": 10, "method": "tools/call",
         "params": {"name": "file_list", "arguments": {"tab_id": "unavailable"}}},
        {"jsonrpc": "2.0", "id": 11, "method": "tools/call",
         "params": {"name": "session_open", "arguments": {"profile": "MCP Hermetic Test"}}},
    ]
    filters = {
        "all": {"query": "   ", "protocol": ""},
        "combined": {"query": "  eAsT   prod  ft ", "protocol": "  SfTp "},
        "different": {"query": "east", "protocol": "SSH"},
        "exact": {"protocol": "FTP"},
        "private": {"query": "private-user"},
        "server": {"query": "hidden.invalid"},
    }
    for label, args in filters.items():
        requests.append({"jsonrpc": "2.0", "id": label, "method": "tools/call",
                         "params": {"name": "profile_list", "arguments": args}})
    # A typo in preview must be caught before a request can reach the desktop.
    # Unknown argument names, values and tool names are never diagnostic text.
    invalid = [
        ("file_upload_tree", {"tab_id": "x", "local_path": "/tmp/files", "preveiw": True},
         "unexpected_argument", "preview"),
        ("file_mkdir", {"tab_id": "x", "remote_path": "test", "preview": "true"},
         "invalid_preview", "boolean"),
        ("profile_list", {"query": ["SSH"]}, "invalid_query", "string"),
        ("session_open", {}, "invalid_profile", "non-empty"),
        ("session_open", {"profile": "    "}, "invalid_profile", "profile_list"),
        ("session_open_status", {}, "invalid_request_id", "non-empty"),
        ("session_open_status", {"request_id": "id", "approve": True}, "unexpected_argument", "request_id"),
        ("session_open", {"profile": "sample", "password": "NEVER_LEAK_THIS_SECRET"},
         "unexpected_argument", "profile"),
        ("session_send", {"session_id": "test", "text": ""}, "invalid_text", "non-empty"),
        ("file_list", {"tab_id": "x", "page_size": 1.5}, "invalid_page_size", "250"),
        ("profile_list", {"NEVER_LEAK_THIS_SECRET": "ignored"}, "unexpected_argument", "query"),
        ("profile_show", {"profile": "sample", "password": "NEVER_LEAK_THIS_SECRET"},
         "unexpected_argument", "details"),
        ("ssh_exec", {"profile": "absent", "command": "id", "timeout_ms": 120001},
         "invalid_timeout_ms", "120000"),
        ("file_NEVER_LEAK_THIS_SECRET", {}, "unknown_tool", "tools/list"),
    ]
    for i, (name, args, _, _) in enumerate(invalid):
        requests.append({"jsonrpc": "2.0", "id": f"invalid-{i}", "method": "tools/call",
                         "params": {"name": name, "arguments": args}})
    wire = "".join(json.dumps(msg) + "\n" for msg in requests)
    process = subprocess.run(command, input=wire, capture_output=True, text=True,
                             env=env, timeout=12, check=True)
    assert "NEVER_LEAK_THIS_SECRET" not in process.stdout + process.stderr
    responses = [json.loads(line) for line in process.stdout.splitlines()]
    expected_ids = {request["id"] for request in requests if "id" in request}
    assert len(responses) == len(expected_ids)
    by_id = {obj["id"]: obj for obj in responses}
    assert set(by_id) == expected_ids
    assert by_id[1]["result"]["protocolVersion"] == "2025-06-18"
    assert by_id[1]["result"]["serverInfo"]["name"] == "FlpyLink"
    if expected_version := os.environ.get("FLPYLINK_PACKAGE_VERSION"):
        assert by_id[1]["result"]["serverInfo"]["version"] == expected_version
    names = {tool["name"] for tool in by_id[3]["result"]["tools"]}
    assert names == {"profile_list", "profile_show", "session_list", "session_open", "session_open_status", "session_view",
                     "session_send", "session_key", "session_close", "activity_list", "ssh_exec", "ssh_pty_start",
                     "ssh_pty_read", "ssh_pty_write", "ssh_pty_close", "sftp_ls",
                     "sftp_stat", "sftp_cat", "sftp_mkdir", "sftp_rm", "sftp_cp",
                     "sftp_mv", "sftp_get", "sftp_put", "tab_list", "file_list", "file_list_page",
                     "file_stat", "file_mkdir", "file_upload", "file_download",
                     "file_status", "file_cancel", "file_upload_tree", "file_download_tree"}, names
    assert all(term in by_id[1]["result"]["instructions"] for term in
               ("FlpyLink", "session_list", "session_open", "profile_list", "tab_list", "preview=true", "file_status"))

    def profile_rows(request_id):
        body = by_id[request_id]["result"]
        assert not body["isError"]
        return json.loads(body["content"][0]["text"])

    files = {"name": "Assets East", "group": "Production", "protocol": "SFTP"}
    assert profile_rows("all") == profile_rows(4)
    assert sorted(profile_rows(4), key=lambda row: row["name"]) == [
        files, {"name": "MCP Hermetic Test", "group": "", "protocol": "SSH"}]
    assert profile_rows("combined") == [files]
    assert all(profile_rows(key) == [] for key in ("different", "exact", "private", "server"))
    for i, (_, _, code, hint) in enumerate(invalid):
        body = by_id[f"invalid-{i}"]["result"]
        info = body["structuredContent"]
        assert body["isError"] and not info["ok"] and info["reason_code"] == code
        assert hint in info["error"] == body["content"][0]["text"]
    assert "example.invalid" in str(by_id[5])
    assert by_id[6]["result"]["isError"] is True
    assert by_id[7]["result"]["structuredContent"]["reason_code"] == "invalid_session_id"
    assert by_id[8]["error"]["code"] == -32601
    tabs = by_id[9]["result"]
    assert json.loads(tabs["content"][0]["text"]) == []
    assert tabs["structuredContent"] == {"tabs": [], "reason_code": "desktop_unavailable"}
    no_host = by_id[10]["result"]
    assert no_host["isError"] and not no_host["structuredContent"]["ok"]
    assert no_host["structuredContent"]["reason_code"] == "desktop_unavailable"
    # Even explicitly enabled headless PTYs must never replace a visible tab.
    assert by_id[11]["result"]["isError"]
    assert by_id[11]["result"]["structuredContent"]["reason_code"] == "desktop_unavailable"
    opener = next(t for t in by_id[3]["result"]["tools"] if t["name"] == "session_open")
    assert not opener["annotations"]["readOnlyHint"] and opener["annotations"]["openWorldHint"]
    assert opener["inputSchema"]["required"] == ["profile"]
    assert set(opener["inputSchema"]["properties"]) == {"profile"}
    assert all(p in opener["description"] for p in ("SSH", "SFTP", "FTP", "RDP", "VNC", "tab_id"))
    poll = next(t for t in by_id[3]["result"]["tools"] if t["name"] == "session_open_status")
    assert poll["annotations"]["readOnlyHint"] and set(poll["inputSchema"]["properties"]) == {"request_id"}
    assert "session_open_status" in by_id[1]["result"]["instructions"]
    descriptions = {tool["name"]: tool["description"] for tool in by_id[3]["result"]["tools"]}
    props = {tool["name"]: tool["inputSchema"]["properties"] for tool in by_id[3]["result"]["tools"]}
    assert set(props["profile_list"]) == {"query", "protocol"}
    assert props["session_send"]["text"]["minLength"] == 1
    assert "mcp-headless" in descriptions["session_list"]
    assert props["sftp_get"]["destination"]["description"].startswith("LOCAL")
    assert props["sftp_put"]["source"]["description"].startswith("LOCAL")
    for name in ("sftp_cp", "sftp_mv"):
        assert all(props[name][path]["description"].startswith("REMOTE") for path in ("source", "destination"))
    for name in ("file_list", "file_upload_tree", "file_download_tree"):
        assert props[name]["remote_path"]["default"] == "."
    assert all(field in descriptions["tab_list"] for field in
               ("file_agent_allowed", "file_agent_local_allowed", "file_agent_remote_root", "file_agent_local_root"))
    assert all(hint in descriptions["file_list"] for hint in ("250", "truncated", "file_stat", "file_list_page", "next_offset"))
    assert all(hint in descriptions["file_list_page"] for hint in ("job_id", "has_more", "listing_expired"))
    for name in ("file_upload_tree", "file_download_tree"):
        assert all(hint in descriptions[name] for hint in ("preview", "file_status", "local_path", "resolved_remote_path"))
print("FlpyLink MCP stdio smoke test passed")
