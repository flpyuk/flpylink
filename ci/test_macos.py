#!/usr/bin/env python3
"""Offline macOS policy regression tests; never launch a fixture.

Default: self-contained loader command stubs. Pass --llvm to compile small
SDK-free Mach-O fixtures with clang + ld64.lld and parse llvm-otool output
instead. Neither mode tests Cocoa, Qt, signing, a DMG or a Mac runner.
"""
from functools import lru_cache
import os
from pathlib import Path
import plistlib
import runpy
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
AUDIT = runpy.run_path(str(ROOT / "packaging/verify-macos-macho.py"))
INSPECT = AUDIT["inspect"]
VERSION = "1.2.3"
COMMIT = "4" * 40
DBUS = "@rpath/libdbus-1.3.dylib"
RPATH = "@executable_path/../Frameworks"
LLVM = False


@lru_cache(maxsize=32)
def native(arch, kind, rpath, minimum, link):
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        obj = root / "main.o"
        lib = root / "fixture.dylib"
        out = root / "image"
        platform = ["-arch", arch, "-platform_version", "macos", minimum, minimum]

        def compile_c(source):
            subprocess.run(["clang", "--target=" + arch + "-apple-macos" + minimum,
                            "-ffreestanding", "-c", "-x", "c", "-", "-o", str(obj)],
                           input=source, text=True, check=True)

        compile_c("int example(void) { return 7; }\n")
        subprocess.run(["ld64.lld", *platform, "-dylib", str(obj), "-install_name",
                        link or DBUS, "-o", str(lib)], check=True)
        if kind == 6:
            return lib.read_bytes()
        source = "extern int example(void); int main(void) { return example(); }\n" if link else (
            "int main(void) { return 0; }\n")
        compile_c(source)
        flags = ["-bundle"] if kind == 8 else ["-e", "_main"]
        if rpath:
            flags.extend(["-rpath", rpath])
        if link:
            flags.extend(["-undefined", "dynamic_lookup", str(lib)])
        subprocess.run(["ld64.lld", *platform, *flags, str(obj), "-o", str(out)], check=True)
        return out.read_bytes()


class MacMetadata(unittest.TestCase):
    def setUp(self):
        state = tempfile.TemporaryDirectory()
        self.addCleanup(state.cleanup)
        self.root = Path(state.name)
        self.dumps = {}
        original = AUDIT["output"]

        def output(tool, option, path):
            if LLVM:
                return original("llvm-" + tool, option, path)
            arch, dump = self.dumps[Path(path).read_bytes()]
            return arch if tool == "lipo" else dump

        context = patch.dict(INSPECT.__globals__, output=output)
        context.start()
        self.addCleanup(context.stop)
        self.app = self.root / "Moved app" / "FlpyLink.app"
        self.contents = self.app / "Contents"
        self.binary = self.contents / "MacOS"
        self.lib = self.contents / "Frameworks/libdbus-1.3.dylib"
        self.plugins = self.contents / "PlugIns"
        self.resources = self.contents / "Resources"
        self.info = self.contents / "Info.plist"

    def image(self, path, kind=2, arch="arm64", rpath=RPATH, minimum="15.0", link=DBUS):
        path.parent.mkdir(parents=True, exist_ok=True)
        if LLVM:
            data = native(arch, kind, rpath, minimum, link)
        else:
            data = struct.pack("<IIII", 0xfeedfacf, 0, 0, kind) + repr((arch, rpath, minimum, link)).encode()
            dump = f"Load command 0\n      cmd LC_BUILD_VERSION\n platform 1\n    minos {minimum}\n"
            if rpath:
                dump += f"Load command 1\n cmd LC_RPATH\n path {rpath} (offset 12)\n"
            if link:
                cmd = "LC_ID_DYLIB" if kind == 6 else "LC_LOAD_DYLIB"
                dump += f"Load command 2\n cmd {cmd}\n name {link} (offset 24)\n"
            self.dumps[data] = (arch, dump)
        path.write_bytes(data)
        path.chmod(0o755)

    def layout(self, arch="arm64"):
        for name in AUDIT["PROGRAMS"]:
            self.image(self.binary / name, arch=arch)
        (self.binary / "flpylink").symlink_to("remmina-qt")
        self.image(self.lib, 6, arch, rpath="")
        for name in ("platforms/libqcocoa.dylib", "platforms/libqoffscreen.dylib",
                     "kf6/kio/kio_file.so", "kf6/kio/kio_ftp.so", "kf6/kio/sftp.so"):
            self.image(self.plugins / name, 8, arch, rpath="")
        self.info.write_bytes(plistlib.dumps({
            "CFBundleIdentifier": "uk.flpy.FlpyLink", "CFBundleName": "FlpyLink",
            "CFBundlePackageType": "APPL", "CFBundleExecutable": "remmina-qt",
            "CFBundleIconFile": "FlpyLink.icns", "LSMinimumSystemVersion": "15.0",
            "CFBundleVersion": VERSION, "CFBundleShortVersionString": VERSION}))
        for root in (self.resources, self.binary):
            for name in ("kb-layouts/default.keytab", "color-schemes/BreezeModified.colorscheme"):
                path = root / name
                path.parent.mkdir(parents=True)
                path.write_bytes(b"fixture")
        for name in ("FlpyLink.icns", "flpylink-bus.conf", "FlpyLink-LICENSE.txt", "MCP.md"):
            (self.resources / name).write_bytes(b"fixture")
        (self.resources / "flpylink-source.txt").write_text(f"commit={COMMIT}\n")

    def inspect(self, arch="arm64"):
        return INSPECT(self.app, arch, VERSION, COMMIT)

    def test_components_and_relocation(self):
        for arch in ("arm64", "x86_64"):
            self.layout(arch)
            result = self.inspect(arch)
            self.assertEqual(result["architecture"], arch)
            self.assertEqual(result["macho_files"], 12)
            clone = self.root / arch / "Read only DMG" / "FlpyLink.app"
            shutil.copytree(self.app, clone, symlinks=True)
            self.assertEqual(result, INSPECT(clone, arch, VERSION, COMMIT))
            (clone / "Contents/Resources/MCP.md").write_bytes(b"altered")
            self.assertNotEqual(result, INSPECT(clone, arch, VERSION, COMMIT))
            shutil.rmtree(self.app)

    def test_old_eight_image_false_positive(self):
        for index in range(8):
            self.image(self.binary / f"unused{index}")
        self.lib.parent.mkdir()
        self.lib.write_text("not a dynamic library")
        with self.assertRaises((ValueError, FileNotFoundError)):
            self.inspect()

    def test_non_binary_dependencies_or_missing_workers(self):
        self.layout()
        self.lib.write_text("not a dynamic library")
        with self.assertRaisesRegex(ValueError, "libdbus-1"):
            self.inspect()
        self.image(self.lib, 6, rpath="")
        (self.plugins / "kf6/kio/sftp.so").unlink()
        with self.assertRaisesRegex(ValueError, "Missing KIO plugin: sftp"):
            self.inspect()

    def test_lookup_cannot_inherit_other_executable_paths(self):
        self.layout()
        self.image(self.binary / "kioworker", rpath="", link="")
        with self.assertRaisesRegex(ValueError, "Unresolved dylib from kioworker"):
            self.inspect()

    def test_bad_cpu_minimum_or_dev_prefix(self):
        self.layout()
        for bad, reason in [({"arch": "x86_64"}, "Non-arm64"), ({"minimum": "16.0"}, "15.0"),
                            ({"link": "@rpath/missing.dylib"}, "Unresolved dylib"),
                            ({"link": "/usr/local/lib/host-only.dylib"}, "Non-portable"),
                            ({"rpath": "/opt/homebrew/lib"}, "Non-portable"),
                            ({"rpath": "@loader_path/../../.."}, "escapes app")]:
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, reason):
                self.image(self.binary / "lftp", **bad)
                self.inspect()

    def test_required_launchers_and_resources(self):
        self.layout()
        for path, error in ((self.binary / "remmina-qt-mcp", "executable"),
                            (self.binary / "remmina-qt-askpass", "executable"),
                            (self.binary / "kb-layouts/default.keytab", "resource"),
                            (self.plugins / "platforms/libqcocoa.dylib", "platform plugin")):
            saved = self.root / "parked"
            path.rename(saved)
            with self.subTest(path=path), self.assertRaisesRegex(ValueError, error):
                self.inspect()
            saved.rename(path)
        (self.binary / "flpylink-mcp").symlink_to("remmina-qt-mcp")
        with self.assertRaisesRegex(ValueError, "Standalone"):
            self.inspect()

    def test_dangling_and_external_links(self):
        self.layout()
        external = self.root / "shared.dylib"
        external.write_bytes(self.lib.read_bytes())
        alias = self.lib.parent / "host.dylib"
        for target in ("missing.dylib", external, os.path.relpath(external, self.lib.parent)):
            alias.symlink_to(target)
            with self.subTest(target=target), self.assertRaises((ValueError, FileNotFoundError)):
                self.inspect()
            alias.unlink()

    def test_source_stamp_and_bundle_identity(self):
        self.layout()
        for key in ("CFBundleVersion", "LSMinimumSystemVersion", "CFBundleExecutable", "CFBundleIdentifier"):
            original = self.info.read_bytes()
            info = plistlib.loads(original)
            info[key] = "incorrect"
            self.info.write_bytes(plistlib.dumps(info))
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, key):
                self.inspect()
            self.info.write_bytes(original)
        (self.resources / "flpylink-source.txt").write_text("commit=other\n")
        with self.assertRaisesRegex(ValueError, "different source"):
            self.inspect()


if __name__ == "__main__":
    if "--llvm" in sys.argv:
        sys.argv.remove("--llvm")
        LLVM = True
        for program in ("clang", "ld64.lld", "llvm-lipo", "llvm-otool"):
            if not shutil.which(program):
                sys.exit(f"Missing requested LLVM tool: {program}")
        print("Checking non-running Mach-O fixtures; not a native macOS build.", flush=True)
    unittest.main(verbosity=2)
