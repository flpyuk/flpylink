#!/usr/bin/env python3
"""Offline release checks. These tests never invoke gh, Docker, or a macOS runner."""
import hashlib
import json
from pathlib import Path
import runpy
import sys
import tempfile
import unittest
from unittest.mock import patch

from release import PLATFORMS, ROOT, Release


class Gates(unittest.TestCase):
    def setUp(self):
        state = tempfile.TemporaryDirectory()
        self.addCleanup(state.cleanup)
        self.dist = Path(state.name)
        self.candidate = Release.checkout(ref="refs/heads/main")
        self.version = self.candidate.version

    def tagged(self, tag):
        return Release.checkout(ref="refs/tags/" + tag)

    def packages(self, release):
        # Format stubs for manifest logic only. Real installation and upgrades
        # run independently, from the GitHub Actions package artifacts.
        for platform in PLATFORMS:
            name = release.filename(platform)
            prefix = b"!<arch>\n" if platform == "debian13" else bytes.fromhex("28b52ffd")
            payload = prefix + b"test" * 2048
            (self.dist / name).write_bytes(payload)
            (self.dist / (name + ".sha256")).write_text(f"{hashlib.sha256(payload).hexdigest()}  {name}\n")
            release.check_package(self.dist, platform, record=True)

    def test_routes(self):
        suffix = "" if self.candidate.revision == 1 else f"-{self.candidate.revision}"
        stable = self.tagged(f"v{self.version}{suffix}")
        preview = self.tagged(f"preview-{self.version}-rc.2")
        self.assertIn("~rc.2", preview.filename("debian13"))
        self.assertIn("rc2-", preview.filename("archlinux"))
        for release in (self.candidate, preview, stable):
            for event in ("pull_request", "workflow_dispatch", ""):
                self.assertEqual(release.publish_plan(event), [])
            self.assertNotIn("--clobber", release.publish_plan("push"))
        self.assertEqual(self.candidate.publish_plan("push"), [])
        self.assertIn("--latest=false", preview.publish_plan("push"))
        self.assertIn("--prerelease", preview.publish_plan("push"))
        self.assertNotIn("--prerelease", stable.publish_plan("push"))
        self.assertIn("--verify-tag", stable.publish_plan("push"))
        self.assertEqual(stable.commit, preview.commit)
        self.assertEqual(preview.commit, self.candidate.commit)

    def test_bad_tags(self):
        for tag in ("v9.99.987", "v" + self.version + "-0", "v" + self.version + "-1",
                    "preview-" + self.version,
                    "preview-" + self.version + "-rc.0", "preview-" + self.version + "-rc.10000",
                    "preview-" + self.version + "-rc.01", "beta", "v" + self.version + "-broken"):
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                self.tagged(tag)

    def test_packaging_only_revision_updates_both_systems(self):
        r = Release(self.version, 3, self.candidate.commit, self.candidate.epoch)
        self.assertIn(self.version + "-3_", r.filename("debian13"))
        self.assertIn(self.version + "-3-", r.filename("archlinux"))

    def test_complete_reproducible_manifest(self):
        r = self.candidate
        self.packages(r)
        assets = r.bundle(self.dist, create=True)
        self.assertEqual(len(assets), 6)
        manifest = self.dist / "release-manifest.json"
        original = manifest.read_bytes()
        parsed = json.loads(original)
        self.assertEqual({row["platform"] for row in parsed["artifacts"]}, set(PLATFORMS))
        self.assertEqual(parsed["source_commit"], r.commit)
        self.assertEqual(r.bundle(self.dist, create=True), assets)
        self.assertEqual(manifest.read_bytes(), original)
        self.assertEqual(r.bundle(self.dist), assets)
        self.assertIn(hashlib.sha256(original).hexdigest(), (self.dist / "SHA256SUMS").read_text())

    def test_internal_macos_metadata_is_not_a_release(self):
        for arch in ("arm64", "x86_64"):
            with self.subTest(arch=arch):
                folder = self.dist / arch
                folder.mkdir()
                name = f"FlpyLink-{self.version}-macos-{arch}-internal.dmg"
                path = folder / name
                payload = b"fixture" * 100 + b"koly" + bytes(508)
                path.write_bytes(payload)
                (folder / (name + ".sha256")).write_text(f"{hashlib.sha256(payload).hexdigest()}  {name}\n")
                self.assertEqual(self.candidate.internal_macos(folder, arch, record=True), name)
                manifest = json.loads((folder / (name + ".build.json")).read_text())
                self.assertEqual(manifest["channel"], "internal")
                self.assertEqual(manifest["source_commit"], self.candidate.commit)
                self.assertFalse(manifest["notarized"])
                self.assertEqual(self.candidate.internal_macos(folder, arch), name)
                with self.assertRaises(ValueError):
                    self.tagged(f"preview-{self.version}-rc.1").internal_macos(folder, arch)
                with self.assertRaises(ValueError):
                    self.candidate.bundle(folder)
                path.write_bytes(b"invalid" * 100)
                with self.assertRaises(ValueError):
                    self.candidate.internal_macos(folder, arch)

    def test_mixed_source_commits(self):
        r = self.candidate
        self.packages(r)
        record = self.dist / (r.filename("archlinux") + ".build.json")
        record.write_text(record.read_text().replace(r.commit, "0" * len(r.commit)))
        with self.assertRaises(ValueError):
            r.bundle(self.dist, create=True)
        self.assertFalse((self.dist / "release-manifest.json").exists())

    def test_noncanonical_checksum(self):
        self.packages(self.candidate)
        path = self.dist / (self.candidate.filename("debian13") + ".sha256")
        path.write_text(path.read_text() + "unrelated entry\n")
        with self.assertRaises(ValueError):
            self.candidate.bundle(self.dist, create=True)

    def test_corrupt_or_linked_binary(self):
        r = self.candidate
        self.packages(r)
        path = self.dist / r.filename("archlinux")
        saved = self.dist / "copy"
        path.rename(saved)
        path.symlink_to(saved)
        with self.assertRaises(ValueError):
            r.check_package(self.dist, "archlinux")
        path.unlink()
        path.write_bytes(saved.read_bytes() + b"extra")
        with self.assertRaises(ValueError):
            r.check_package(self.dist, "archlinux")

    def test_reject_stale_files_or_manifest(self):
        r = self.candidate
        self.packages(r)
        old = self.dist / "stale.deb"
        old.write_bytes(b"old")
        with self.assertRaises(ValueError):
            r.bundle(self.dist, create=True)
        old.unlink()
        stale = self.dist / "SHA256SUMS"
        stale.write_bytes(b"old")
        with self.assertRaises(ValueError):
            r.bundle(self.dist, create=True)
        self.assertEqual(stale.read_bytes(), b"old")

    def test_missing_platform_never_assembles(self):
        self.packages(self.candidate)
        (self.dist / self.candidate.filename("debian13")).unlink()
        with self.assertRaises(ValueError):
            self.candidate.bundle(self.dist, create=True)


class MacMetadata(unittest.TestCase):
    """Feed synthetic otool/lipo output into the real validator on Linux."""
    def exercise(self, arch="arm64", native="arm64", library="@rpath/lib0.dylib",
                 search="@executable_path/../Frameworks"):
        with tempfile.TemporaryDirectory() as state:
            app = Path(state) / "Test App.app"
            exe, libs = app / "Contents/MacOS", app / "Contents/Frameworks"
            exe.mkdir(parents=True)
            libs.mkdir()
            for item in [exe / "FlpyLink", *(libs / f"lib{i}.dylib" for i in range(7))]:
                item.write_bytes(bytes.fromhex("cffaedfe"))

            def metadata(argv, **kwargs):
                if argv[:2] == ("lipo", "-archs"):
                    return native + "\n"
                if argv[:2] == ("otool", "-l"):
                    return f"  cmd LC_RPATH\n   path {search} (offset 12)\n"
                self.assertEqual(argv[:2], ("otool", "-L"))
                return f"image:\n\t{library} (compatibility version 1.0.0, current version 1.0.0)\n"

            script = str(ROOT / "packaging/verify-macos-macho.py")
            with patch.object(sys, "argv", [script, str(app), arch]), \
                    patch("subprocess.check_output", side_effect=metadata):
                runpy.run_path(script)

    def test_macos_valid_metadata(self):
        self.exercise()
        self.exercise(arch="x86_64", native="x86_64", library="/usr/lib/libSystem.B.dylib")

    def test_macos_missing_library_wrong_cpu_or_nonportable_search_path(self):
        for args in ({"library": "@rpath/missing.dylib"}, {"native": "x86_64"},
                     {"search": "/opt/homebrew/lib"}, {"library": "/usr/local/lib/host-only.dylib"}):
            with self.subTest(args=args), self.assertRaises(SystemExit):
                self.exercise(**args)


if __name__ == "__main__":
    unittest.main(verbosity=2)
