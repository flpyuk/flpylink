#!/usr/bin/env python3
"""Verify a single-architecture Qt app, without launching any of its programs."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import plistlib
import re
import struct
import subprocess
import sys
from typing import NamedTuple

# Mach-O loader.h: support the two *thin* little-endian 64-bit targets only.
EXECUTABLE, DYLIB, BUNDLE = 2, 6, 8
MAGIC = {bytes.fromhex(v) for v in ("feedface", "cefaedfe", "feedfacf", "cffaedfe",
                                   "cafebabe", "bebafeca", "cafebabf", "bfbafeca")}
PROGRAMS = ("remmina-qt", "remmina-qt-mcp", "remmina-qt-askpass", "kioworker", "dbus-daemon", "lftp")
LINKS = {"LC_LOAD_DYLIB", "LC_LOAD_WEAK_DYLIB", "LC_REEXPORT_DYLIB",
         "LC_LAZY_LOAD_DYLIB", "LC_LOAD_UPWARD_DYLIB"}


def require(condition, message):
    if not condition:
        raise ValueError(message)


class Image(NamedTuple):
    kind: int
    runpaths: tuple
    links: tuple


def output(*args):
    return subprocess.check_output(args, text=True, timeout=30, stderr=subprocess.STDOUT)


def read_image(path, arch, header):
    require(len(header) == 16 and header[:4] == bytes.fromhex("cffaedfe"),
            f"Expected a thin Mach-O image: {path}")
    kind = struct.unpack_from("<I", header, 12)[0]
    require(kind in {EXECUTABLE, DYLIB, BUNDLE}, f"Unsupported Mach-O file type: {path}")
    require(output("lipo", "-archs", str(path)).split() == [arch], f"Non-{arch} image: {path}")
    # otool -L includes a dylib's own LC_ID_DYLIB as though it were a
    # dependency. Inspect actual load commands, including re-exports, instead.
    listing = output("otool", "-l", str(path))
    runpaths, links, targets = [], [], []
    for block in re.split(r"^Load command [0-9]+\s*$", listing, flags=re.MULTILINE)[1:]:
        def field(name, pattern=r"\S+"):
            match = re.search(r"^\s*" + name + r"\s+(" + pattern + r")\s*$", block, re.MULTILINE)
            require(match, f"Missing {name} in a load command: {path}")
            return match.group(1)

        command = field("cmd")
        if command in LINKS or command in {"LC_ID_DYLIB", "LC_RPATH"}:
            value = field("path" if command == "LC_RPATH" else "name", r".+ \(offset \d+\)")
            value = value.rsplit(" (offset ", 1)[0]
            if command == "LC_RPATH":
                runpaths.append(value)
            elif command in LINKS:
                links.append(value)
            else:
                require(value.startswith(("@rpath/", "@loader_path/", "@executable_path/")),
                        f"Non-relocatable install name in {path}: {value}")
        elif command == "LC_BUILD_VERSION":
            require(field("platform").lower() in {"1", "macos", "platform_macos"},
                    f"Not a macOS image: {path}")
            targets.append(field("minos"))
        elif command == "LC_VERSION_MIN_MACOSX":
            targets.append(field("version"))
        elif command.startswith("LC_VERSION_MIN_"):
            raise ValueError(f"Not a macOS image: {path}")

    require(len(targets) == 1 and re.fullmatch(r"[0-9]+(?:\.[0-9]+){0,2}", targets[0]),
            f"Missing or ambiguous deployment target: {path}")
    minimum = tuple(map(int, targets[0].split(".")))
    require((1,) <= minimum <= (15, 0, 0), f"Cannot run on macOS 15.0: {path} needs {targets[0]}")
    return Image(kind, tuple(runpaths), tuple(links))


def system(path):
    return path.startswith(("/usr/lib/", "/System/Library/")) and os.path.normpath(path) == path


def verify_links(app, images, programs):
    # dyld inherits LC_RPATH down the chain of the loading executable.
    # A path on the GUI cannot rescue the MCP helper or the KIO subprocess.
    visited = set()
    root_paths = {}

    def visit(owner, host, inherited):
        if (owner, host) in visited:
            return
        visited.add((owner, host))

        def local(name):
            root, _, suffix = name.partition("/")
            initial = {"@loader_path": owner.parent, "@executable_path": host.parent}.get(root)
            require(initial, f"Non-portable load path in {owner}: {name}")
            resolved = (initial / suffix).resolve()
            require(resolved.is_relative_to(app), f"Load path escapes app in {owner}: {name}")
            return resolved

        image = images[owner]
        paths = tuple(local(r) for r in image.runpaths if r != "/usr/lib" and not system(r)) + inherited
        if owner == host:
            root_paths[host] = paths
        for link in image.links:
            if system(link):
                continue
            if link.startswith("@rpath/"):
                candidates = ((folder / link[7:]).resolve() for folder in paths)
                found = next((p for p in candidates if p.exists()), None)
            else:
                found = local(link)
            require(found in images and images[found].kind == DYLIB,
                    f"Unresolved dylib from {host.name} via {owner.name}: {link}")
            visit(found, host, paths)

    for path, image in images.items():
        if image.kind == EXECUTABLE:
            visit(path, path, ())
    plugins = app / "Contents/PlugIns"
    for path in images:
        if not path.is_relative_to(plugins):
            continue
        if path.is_relative_to(plugins / "kf6/kio"):
            hosts = ("kioworker",)
        elif path.is_relative_to(plugins / "platforms"):
            hosts = ("remmina-qt", "remmina-qt-askpass")
        else:
            hosts = ("remmina-qt",)
        for name in hosts:
            host = programs[name]
            visit(path, host, root_paths[host])

    # Libraries opened at runtime by name (notably QtDBus) are not necessarily
    # present in a static load graph. Check those from the GUI, not a union of
    # every helper's paths.
    reachable = {owner for owner, _ in visited}
    gui = programs["remmina-qt"]
    for path in images.keys() - reachable:
        visit(path, gui, root_paths[gui])


def inspect(app, arch, version, commit):
    require(app.name == "FlpyLink.app" and app.is_dir() and not app.is_symlink(),
            "Expected a real FlpyLink.app directory")
    app = app.resolve()
    contents = app / "Contents"
    bin_dir, plugins, resources = (contents / d for d in ("MacOS", "PlugIns", "Resources"))
    digest = hashlib.sha256()
    images = {}
    for path in sorted(app.rglob("*")):
        relative = str(path.relative_to(app))
        if path.is_symlink():
            link = os.readlink(path)
            require(not os.path.isabs(link) and path.resolve(strict=True).is_relative_to(app),
                    f"Broken or non-relocatable symlink: {relative}")
            entry = ("link", link)
        elif path.is_dir():
            entry = ("dir",)
        else:
            require(path.is_file(), f"Not a regular app file: {relative}")
            with path.open("rb") as stream:
                header = stream.read(16)
                content = hashlib.sha256(header)
                for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                    content.update(chunk)
            if header[:4] in MAGIC:
                images[path] = read_image(path, arch, header)
            entry = ("file", bool(path.stat().st_mode & 0o111), content.hexdigest())
        digest.update((json.dumps([relative, *entry]) + "\n").encode())

    info = plistlib.loads((contents / "Info.plist").read_bytes())
    expected = {"CFBundleIdentifier": "uk.flpy.FlpyLink", "CFBundleName": "FlpyLink",
                "CFBundlePackageType": "APPL", "CFBundleExecutable": "remmina-qt",
                "CFBundleIconFile": "FlpyLink.icns", "LSMinimumSystemVersion": "15.0",
                "CFBundleVersion": version, "CFBundleShortVersionString": version}
    for key, value in expected.items():
        require(info.get(key) == value, f"Incorrect {key}; expected {value}")

    programs = {name: bin_dir / name for name in PROGRAMS}
    for name, path in programs.items():
        require(path in images and images[path].kind == EXECUTABLE and os.access(path, os.X_OK),
                f"Missing or invalid native executable: {name}")
    alias = bin_dir / "flpylink"
    require(alias.is_symlink() and alias.resolve() == programs["remmina-qt"], "Broken flpylink launcher")
    require(not (bin_dir / "flpylink-mcp").exists(), "Standalone MCP alias must not be packaged")
    for path in [resources / n for n in ("FlpyLink.icns", "flpylink-bus.conf", "FlpyLink-LICENSE.txt", "MCP.md")] + [
            root / n for root in (bin_dir, resources)
            for n in ("kb-layouts/default.keytab", "color-schemes/BreezeModified.colorscheme")]:
        require(path.is_file() and path.stat().st_size, f"Missing runtime resource: {path.name}")
    require((resources / "flpylink-source.txt").read_bytes() == f"commit={commit}\n".encode(),
            "App is from a different source commit")

    def plugin(path):
        actual = path.resolve()
        return actual in images and images[actual].kind in {DYLIB, BUNDLE}

    for name in ("libqcocoa.dylib", "libqoffscreen.dylib"):
        require(plugin(plugins / "platforms" / name), f"Missing Qt platform plugin: {name}")
    for name in ("file", "ftp", "sftp"):
        require(any(plugin(plugins / "kf6/kio" / f"{prefix}{name}.{extension}")
                    for prefix in ("kio_", "libkio_", "", "lib") for extension in ("dylib", "so")),
                f"Missing KIO plugin: {name}")
    require(any(p.resolve() in images and images[p.resolve()].kind == DYLIB
                for p in (contents / "Frameworks").glob("libdbus-1*.dylib")), "Missing libdbus-1 client")
    verify_links(app, images, programs)
    return {"architecture": arch, "bundle_id": expected["CFBundleIdentifier"], "minimum_macos": "15.0",
            "source_commit": commit, "version": version, "macho_files": len(images),
            "bundle_sha256": digest.hexdigest()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("arch", choices=("arm64", "x86_64"))
    parser.add_argument("--version", required=True)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    require(re.fullmatch(r"[0-9a-f]{40}|[0-9a-f]{64}", args.commit), "Malformed source commit")
    require(re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", args.version), "Malformed version")
    report = inspect(args.app, args.arch, args.version, args.commit)
    if args.report:
        with args.report.open("x", encoding="utf-8") as handle:
            json.dump(report, handle, sort_keys=True, indent=2)
            handle.write("\n")
    print(f"{report['macho_files']} Mach-O files match {args.arch}; verified helpers, plugins, resources and load paths")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError, plistlib.InvalidFileException) as exc:
        sys.exit(f"macOS bundle verification failed: {exc}")
