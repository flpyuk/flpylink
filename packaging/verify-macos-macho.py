#!/usr/bin/env python3
"""Check that the bundle resolves each non-system Mach-O edge internally."""
from pathlib import Path
import re
import subprocess
import sys

app = Path(sys.argv[1]).resolve()
arch = sys.argv[2]
frameworks = app / "Contents" / "Frameworks"
executables = app / "Contents" / "MacOS"
prefixes = ("/System/Library/", "/usr/lib/")
magic = {bytes.fromhex(value) for value in ("feedface", "cefaedfe", "feedfacf",
         "cffaedfe", "cafebabe", "bebafeca", "cafebabf", "bfbafeca")}


def output(*args):
    return subprocess.check_output(args, text=True, stderr=subprocess.STDOUT)


def inside(path):
    resolved = path.resolve()
    return resolved.is_relative_to(app) and resolved.is_file()


def resolve(path, owner):
    if path.startswith("@loader_path/"):
        return inside(owner.parent / path.removeprefix("@loader_path/"))
    if path.startswith("@executable_path/"):
        return inside(executables / path.removeprefix("@executable_path/"))
    if path.startswith("@rpath/"):
        subpath = path.removeprefix("@rpath/")
        paths = [frameworks]
        listing = output("otool", "-l", str(owner))
        for rpath in re.findall(r"^\s*path (.+) \(offset [0-9]+\)$", listing, re.MULTILINE):
            if rpath.startswith("@loader_path/"):
                paths.append(owner.parent / rpath.removeprefix("@loader_path/"))
            elif rpath.startswith("@executable_path/"):
                paths.append(executables / rpath.removeprefix("@executable_path/"))
        return any(inside(path / subpath) for path in paths)
    return path.startswith(prefixes)


seen = 0
for owner in app.rglob("*"):
    if not owner.is_file() or owner.is_symlink():
        continue
    with owner.open("rb") as stream:
        if stream.read(4) not in magic:
            continue
    seen += 1
    if output("lipo", "-archs", str(owner)).split() != [arch]:
        sys.exit(f"Non-{arch} dependency: {owner.relative_to(app)}")
    paths = re.findall(r"^\s+([^\n]+?) \(compatibility version\b",
                       output("otool", "-L", str(owner)), re.MULTILINE)
    for dependency in paths:
        if not resolve(dependency, owner):
            sys.exit(f"Non-portable dependency in {owner.relative_to(app)}: {dependency}")

if seen < 8:
    sys.exit("Bundle is missing native dependencies")
print(f"{seen} Mach-O files match {arch}; all dynamic links remain inside the app or macOS")
