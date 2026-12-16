#!/usr/bin/env python3
"""Bind Linux artifacts to one Git revision. Only the explicit publish command uses the network."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from dataclasses import dataclass

ROOT = Path(__file__).resolve().parents[1]
PLATFORMS = ("debian13", "archlinux")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def encode(data):
    return (json.dumps(data, sort_keys=True, indent=2, ensure_ascii=False) + "\n").encode()


def exact(path, payload, create=False):
    """Treat manifests as data, never as lists of filesystem paths to follow."""
    if create and not path.exists() and not path.is_symlink():
        with path.open("xb") as stream:
            stream.write(payload)
    require(not path.is_symlink() and path.is_file(), f"missing or linked {path.name}")
    require(path.stat().st_size == len(payload) and path.read_bytes() == payload,
            f"wrong content in {path.name}; check the digest, commit and version")


def read_record(path):
    require(isinstance(path, Path) and not path.is_symlink() and path.is_file()
            and 0 < path.stat().st_size <= 8192, "expected a small regular inspection record")
    value = json.loads(path.read_bytes())
    require(isinstance(value, dict), "expected an object in the inspection record")
    return value


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


@dataclass(frozen=True)
class Release:
    version: str
    revision: int
    commit: str
    epoch: int
    channel: str = "candidate"
    tag: str = ""
    preview: int = 0

    @classmethod
    def checkout(cls, root=ROOT, ref=None):
        def read(name):
            return (root / name).read_text(encoding="utf-8")

        def unique(pattern, contents, field):
            found = re.findall(pattern, contents, re.MULTILINE)
            require(len(found) == 1, f"invalid or ambiguous {field}")
            return found[0]

        version = unique(r"^project\(RemminaQtShell VERSION (\d+\.\d+\.\d+) LANGUAGES CXX\)$",
                         read("qt/CMakeLists.txt"), "Qt version")
        pkgbuild = read("PKGBUILD")
        require(unique(r"^pkgver=(.+)$", pkgbuild, "pkgver") == version, "PKGBUILD version mismatch")
        revision = int(unique(r"^pkgrel=([1-9]\d*)$", pkgbuild, "pkgrel"))
        for key, value in (("pkgver", version), ("pkgrel", str(revision)), ("provides", "remmina-qt=" + version)):
            require(unique(r"^\t" + key + r" = (.+)$", read(".SRCINFO"), key) == value,
                    f"refresh .SRCINFO ({key})")
        ref = os.getenv("GITHUB_REF", "") if ref is None else ref
        tag, channel, preview = "", "candidate", 0
        if ref.startswith("refs/tags/"):
            tag = ref.removeprefix("refs/tags/")
            # Do not let vX.Y.Z and vX.Y.Z-1 publish equal package versions.
            stable_tag = f"v{version}" if revision == 1 else f"v{version}-{revision}"
            rc = re.fullmatch(rf"preview-{re.escape(version)}-rc\.([1-9][0-9]{{0,3}})", tag)
            if rc:
                channel, preview = "preview", int(rc[1])
            else:
                require(tag == stable_tag, "tag does not match the candidate version and package revision")
                channel = "stable"
        commit, epoch = subprocess.check_output(
            ["git", "-C", str(root), "show", "-s", "--format=%H %ct", "HEAD"], text=True).split()
        require(re.fullmatch(r"[a-f0-9]{40,64}", commit) and epoch.isdigit(), "invalid Git source")
        return cls(version, revision, commit, int(epoch), channel, tag, preview)

    def filename(self, platform):
        require(platform in PLATFORMS, "unknown package target")
        if platform == "archlinux":
            rc = f"rc{self.preview}" if self.preview else ""
            return f"flpylink-{self.version}{rc}-{self.revision}-x86_64.pkg.tar.zst"
        rev = "" if self.revision == 1 else f"-{self.revision}"
        rc = f"~rc.{self.preview}" if self.preview else ""
        return f"flpylink_{self.version}{rc}{rev}_amd64.deb"

    def source(self):
        return {"project": "FlpyLink", "version": self.version, "package_revision": self.revision,
                "source_commit": self.commit, "source_date_epoch": self.epoch,
                "channel": self.channel, "tag": self.tag or None, "preview_number": self.preview or None}

    def publish_plan(self, event):
        # A manual dispatch *on a tag* still cannot publish. Never use an
        # upload --clobber fallback: a pre-existing release is a hard stop.
        if event != "push" or self.channel == "candidate":
            return []
        args = ["gh", "release", "create", self.tag, "--repo", "flpyuk/flpylink",
                "--title", f"FlpyLink {self.tag}", "--verify-tag", "--generate-notes"]
        if self.channel == "preview":
            args.extend(["--prerelease", "--latest=false"])
        return args

    def check_package(self, dist, platform, record=False):
        name = self.filename(platform)
        path = dist / name
        require(not path.is_symlink() and path.is_file() and path.stat().st_size >= 4096,
                f"missing, linked or empty {name}")
        magic = b"!<arch>\n" if platform == "debian13" else bytes.fromhex("28b52ffd")
        with path.open("rb") as stream:
            require(stream.read(len(magic)) == magic, f"unexpected package format for {name}")
        digest = sha256(path)
        exact(dist / (name + ".sha256"), f"{digest}  {name}\n".encode())
        item = {"filename": name, "platform": platform, "architecture":
                "amd64" if platform == "debian13" else "x86_64",
                "size_bytes": path.stat().st_size, "sha256": digest}
        exact(dist / (name + ".build.json"), encode({**self.source(), "artifact": item}), record)
        return item

    def internal_macos(self, dist, arch, record=False, inspection=None):
        """Keep ad-hoc artifacts out of both Linux channels, even on a tag."""
        require(self.channel == "candidate" and arch in {"arm64", "x86_64"},
                "expected an internal single-architecture Mac candidate")
        name = f"FlpyLink-{self.version}-macos-{arch}-internal.dmg"
        path = dist / name
        require(not path.is_symlink() and path.is_file() and path.stat().st_size > 512,
                f"missing or linked {name}")
        # A UDIF trailer is a format check only. hdiutil, codesign and the
        # relocated Qt/KIO checks must still run on the native Mac.
        with path.open("rb") as stream:
            stream.seek(-512, os.SEEK_END)
            require(stream.read(4) == b"koly", "expected a UDIF disk image")
        digest = sha256(path)
        exact(dist / (name + ".sha256"), f"{digest}  {name}\n".encode())
        allowed = {name, name + ".sha256", name + ".build.json"}
        require({item.name for item in dist.iterdir()} <= allowed, "stale internal Mac output")
        build = dist / (name + ".build.json")
        # A UDIF trailer alone says nothing about the CPU or source inside.
        # Require the mounted app's report. This is build evidence, not a
        # substitute for independently verifying a publisher signature.
        report = read_record(inspection) if record else read_record(build).get("inspection")
        require(isinstance(report, dict), "missing mounted-app inspection")
        count = report.get("macho_files")
        tree = report.get("bundle_sha256")
        require(type(count) is int and count >= 12 and isinstance(tree, str)
                and re.fullmatch(r"[a-f0-9]{64}", tree), "invalid bundle digest or component count")
        require(report == {"architecture": arch, "bundle_id": "uk.flpy.FlpyLink",
                           "minimum_macos": "15.0", "version": self.version,
                           "source_commit": self.commit, "macho_files": count, "bundle_sha256": tree},
                "Mac inspection is for a different CPU, source or app version")
        item = {"schema": 2, **self.source(), "channel": "internal", "signing": "ad-hoc",
                "inspection": report,
                "notarized": False, "artifact": {"filename": name, "platform": "macos",
                "architecture": arch, "size_bytes": path.stat().st_size, "sha256": digest}}
        exact(build, encode(item), record)
        return name

    def bundle(self, dist, create=False):
        # Both packages and their immutable per-build records must be present
        # before any candidate is written. Do not glob until after validation.
        items = [self.check_package(dist, platform) for platform in PLATFORMS]
        assets = [item["filename"] + suffix for item in items for suffix in ("", ".sha256")]
        assets.extend(["release-manifest.json", "SHA256SUMS"])
        legal = set(assets) | {item["filename"] + ".build.json" for item in items}
        extra = {path.name for path in dist.iterdir()} - legal
        require(not extra, "unexpected files in candidate directory; start with an empty FLPYLINK_DIST")
        manifest = encode({"schema": 1, **self.source(), "artifacts": items})
        sums = "".join(f'{item["sha256"]}  {item["filename"]}\n' for item in items)
        sums += f"{hashlib.sha256(manifest).hexdigest()}  release-manifest.json\n"
        # Refuse to overwrite any existing, inconsistent data.
        for name, data in (("release-manifest.json", manifest), ("SHA256SUMS", sums.encode())):
            path = dist / name
            if path.exists() or path.is_symlink():
                exact(path, data)
        exact(dist / "release-manifest.json", manifest, create)
        exact(dist / "SHA256SUMS", sums.encode(), create)
        return assets


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("plan", "record", "verify", "bundle", "assets", "dry-run", "publish",
                                           "record-macos", "verify-macos"))
    parser.add_argument("dist", nargs="?", type=Path, default=ROOT / "dist")
    parser.add_argument("platform", choices=(*PLATFORMS, "arm64", "x86_64"), nargs="?")
    parser.add_argument("--inspection", type=Path, help="mounted-bundle report, only for record-macos")
    args = parser.parse_args()
    if args.action != "record-macos":
        require(not args.inspection, "--inspection is only for record-macos")
    if args.action in ("record-macos", "verify-macos"):
        if args.action == "record-macos":
            require(sys.platform == "darwin" and os.uname().machine == args.platform and args.inspection,
                    "record-macos requires a native Mac and a mounted-app inspection")
        candidate = Release.checkout(ref="")
        print(candidate.internal_macos(args.dist, args.platform, args.action == "record-macos", args.inspection))
        return
    if args.action in ("record", "verify"):
        require(args.platform in PLATFORMS, "specify a supported Linux platform")
    else:
        require(args.platform is None, "this command takes no platform argument")
    release = Release.checkout()
    if args.action == "plan":
        print(release.version, release.revision, release.commit, release.epoch, release.preview,
              *(release.filename(p) for p in PLATFORMS), sep="\n")
    elif args.action in ("dry-run", "publish"):
        event = os.getenv("GITHUB_EVENT_NAME", "")
        command = release.publish_plan(event)
        if args.action == "dry-run":
            print(encode({**release.source(), "packages": [release.filename(p) for p in PLATFORMS],
                          "event": event, "command": command}).decode().rstrip())
            return
        require(command and os.getenv("GITHUB_ACTIONS") == "true" and
                os.getenv("GITHUB_REPOSITORY") == "flpyuk/flpylink" and
                os.getenv("GITHUB_SHA") == release.commit,
                "publishing requires a matching push to the upstream tag")
        # No shell interpolation, no path from a downloaded checksum file.
        assets = [str(args.dist / name) for name in release.bundle(args.dist)]
        # A tag could have moved while packages were being built. Check the
        # resolved commit as well as gh's --verify-tag existence guard.
        current = subprocess.check_output(
            ["gh", "api", f"repos/flpyuk/flpylink/commits/{release.tag}", "--jq", ".sha"],
            text=True).strip()
        require(current == release.commit, "upstream tag moved after checkout")
        subprocess.run(command + assets, check=True)
    elif args.action in ("record", "verify"):
        item = release.check_package(args.dist, args.platform, args.action == "record")
        print(f'{item["filename"]}: SHA-256 and source revision verified')
    else:
        for name in release.bundle(args.dist, args.action == "bundle"):
            print(args.dist / name)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"FlpyLink release check failed: {error}")
