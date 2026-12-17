#!/usr/bin/env python3
"""Exercise real upgrades in disposable Docker Linux roots only."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def require(ok, message):
    if not ok:
        raise SystemExit(f"upgrade gate: {message}")


def output(*args, **kwargs):
    return subprocess.check_output(args, text=True, **kwargs).strip()


def installed():
    if distro == "debian13":
        return output("dpkg-query", "-W", "--showformat=${Version}", "flpylink")
    return output("pacman", "-Q", "flpylink").split()[1]


def install(path):
    if distro == "debian13":
        args = ["apt-get", "-o", "Acquire::Retries=5", "install", "-y", "--no-install-recommends"]
    else:
        args = ["pacman", "-U", "--noconfirm"]
    subprocess.run(args + [str(path)], check=True, stdout=subprocess.DEVNULL)


def probe(env, release):
    ui = output("/usr/bin/flpylink", "--version", env={**env, "QT_QPA_PLATFORM": "offscreen"}, timeout=20)
    require(ui == "FlpyLink " + release, f"unexpected installed GUI version {ui}")
    messages = [
        {"id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                                                    "clientInfo": {"name": "upgrade-smoke", "version": "1"}}},
        {"method": "notifications/initialized"},
        {"id": 2, "method": "tools/call", "params": {"name": "profile_list", "arguments": {}}},
        {"id": 3, "method": "tools/list"},
    ]
    wire = "".join(json.dumps({"jsonrpc": "2.0", **msg}) + "\n" for msg in messages)
    result = output("/usr/bin/flpylink", "mcp", input=wire, env=env, timeout=20)
    replies = {item["id"]: item["result"] for item in map(json.loads, result.splitlines())}
    require(replies[1]["serverInfo"]["version"] == release, "installed MCP version differs")
    require("upgrade-fixture" in str(replies[2]), "existing profile is no longer discoverable")
    if release != "0.20.1":
        require("file_list_page" in {tool["name"] for tool in replies[3]["tools"]},
                "new MCP entry point was not installed")


require(Path("/.dockerenv").exists() and os.getenv("FLPYLINK_UPGRADE_CONTAINER") == "1",
        "run bash ci/linux-packages.sh upgrade instead")
distro, filename = sys.argv[1:]
require(distro in {"archlinux", "debian13"}, "unknown target")
require(Path(filename).name == filename, "expected a package basename")
new = Path("/dist") / filename
deb = distro == "debian13"
old = Path("/previous.deb" if deb else "/previous.pkg.tar.zst")
digest = ("6bf3f8330806c4b844b72ef2d853b839628ad9e05885d928b49bed790da8796f" if deb else
          "f1326d70b2ae8b4fffb421ff3671609b4e0e08d5c84d1c2434217a4d16ef297f")
require(hashlib.sha256(old.read_bytes()).hexdigest() == digest,
        "public preview-0.20.1-rc.1 checksum mismatch")
install(old)
initial = installed()
require(initial == ("0.20.1" if deb else "0.20.1-1"), "wrong upgrade baseline")
if deb:
    target = output("dpkg-deb", "-f", str(new), "Version")
    subprocess.run(["dpkg", "--compare-versions", target, "gt", initial], check=True)
else:
    target = output("pacman", "-Qp", str(new)).split()[1]
    require(int(output("vercmp", target, initial)) > 0, "package version must increase")
with tempfile.TemporaryDirectory() as state:
    root = Path(state)
    env = dict(os.environ, HOME=state, XDG_CONFIG_HOME=state + "/.config", XDG_DATA_HOME=state + "/.local/share",
               DBUS_SESSION_BUS_ADDRESS="unix:path=" + state + "/no-dbus")
    files = {
        ".local/share/remmina/upgrade-fixture.remmina":
            "[remmina]\nname=upgrade-fixture\nprotocol=SSH\nserver=demo.invalid\nlabels=测试\ncustom_field=keep-me\n",
        ".config/remmina/remmina.pref": "[remmina_pref]\nhide_toolbar=true\n",
        ".config/Remmina/Remmina Qt.conf": "[frontend]\nshowMenuBar=true\n",
    }
    for name, body in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(body, encoding="utf-8")
    probe(env, "0.20.1")
    executables = (Path("/usr/bin/flpylink"), Path("/usr/libexec/remmina-qt/remmina-qt-mcp"))
    before = {binary: hashlib.sha256(binary.read_bytes()).digest() for binary in executables}
    install(new)
    require(installed() == target, "package database did not update")
    runtime = Path("/usr/libexec") / ("remmina-qt" if deb else "flpylink")
    for previous, binary in zip(executables, (executables[0], runtime / (runtime.name + "-mcp"))):
        require(before[previous] != hashlib.sha256(binary.read_bytes()).digest(),
                f"old binary remained in place: {binary}")
    info = (runtime / "flpylink-source.txt").read_text().splitlines()
    probe(env, dict(line.split("=", 1) for line in info)["version"])
    for name, body in files.items():
        require((root / name).read_bytes() == body.encode(), f"settings changed during upgrade: {name}")
subprocess.run(["bash", "/qt/tests/verify-linux-package.sh", "/"], check=True)
print(f"{distro}: {initial} -> {target}; replaced GUI/MCP, retained profile and both settings files")
