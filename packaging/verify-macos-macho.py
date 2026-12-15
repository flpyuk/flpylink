#!/usr/bin/env python3
"""Check that the bundle resolves each non-system Mach-O edge internally."""
from pathlib import Path
import re
import subprocess
import sys

app = Path(sys.argv[1]).resolve()
arch = sys.argv[2]
executables = app / "Contents" / "MacOS"
prefixes = ("/System/Library/", "/usr/lib/")
magic = {bytes.fromhex(value) for value in ("feedface", "cefaedfe", "feedfacf",
         "cffaedfe", "cafebabe", "bebafeca", "cafebabf", "bfbafeca")}


def output(*args):
    return subprocess.check_output(args, text=True, stderr=subprocess.STDOUT)


def inside(path):
    resolved = path.resolve()
    return resolved.is_relative_to(app) and resolved.is_file()


def runpaths(owner):
    """Use only LC_RPATH entries actually recorded in this Mach-O."""
    listing = output("otool", "-l", str(owner))
    result = set()
    for rpath in re.findall(r"^\s*path (.+) \(offset [0-9]+\)$", listing, re.MULTILINE):
        if rpath == "@loader_path" or rpath.startswith("@loader_path/"):
            folder = owner.parent / rpath[len("@loader_path"):].lstrip("/")
        elif rpath == "@executable_path" or rpath.startswith("@executable_path/"):
            folder = executables / rpath[len("@executable_path"):].lstrip("/")
        elif rpath == "/usr/lib" or rpath.startswith(prefixes):
            # System load commands are allowed without looking inside the dyld cache.
            continue
        else:
            sys.exit(f"Non-portable LC_RPATH in {owner.relative_to(app)}: {rpath}")
        if not folder.resolve().is_relative_to(app):
            sys.exit(f"LC_RPATH escapes the bundle in {owner.relative_to(app)}: {rpath}")
        result.add(folder)
    return result


def resolve(path, owner, paths):
    if path.startswith("@loader_path/"):
        return inside(owner.parent / path.removeprefix("@loader_path/"))
    if path.startswith("@executable_path/"):
        return inside(executables / path.removeprefix("@executable_path/"))
    if path.startswith("@rpath/"):
        subpath = path.removeprefix("@rpath/")
        return any(inside(folder / subpath) for folder in paths)
    return path.startswith(prefixes)


def macho_files():
    for path in app.rglob("*"):
        if path.is_file() and not path.is_symlink():
            with path.open("rb") as stream:
                if stream.read(4) in magic:
                    yield path


binaries = list(macho_files())
own_runpaths = {path: runpaths(path) for path in binaries}
host_runpaths = set().union(*(paths for path, paths in own_runpaths.items() if path.parent == executables))
for owner, paths in own_runpaths.items():
    # An app executable cannot inherit the GUI's runpath. Libraries and
    # plug-ins loaded by one of the packaged binaries can inherit its paths.
    if owner.parent != executables:
        paths = paths | host_runpaths
    if output("lipo", "-archs", str(owner)).split() != [arch]:
        sys.exit(f"Non-{arch} dependency: {owner.relative_to(app)}")
    dependencies = re.findall(r"^\s+([^\n]+?) \(compatibility version\b",
                              output("otool", "-L", str(owner)), re.MULTILINE)
    for dependency in dependencies:
        if not resolve(dependency, owner, paths):
            sys.exit(f"Non-portable dependency in {owner.relative_to(app)}: {dependency}")

if len(binaries) < 8:
    sys.exit("Bundle is missing native dependencies")
print(f"{len(binaries)} Mach-O files match {arch}; all dynamic links remain inside the app or macOS")
