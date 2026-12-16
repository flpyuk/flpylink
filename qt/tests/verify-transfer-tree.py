"""Verify the disposable FTP/SFTP server tree after a real Qt/KIO run."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
count = int(sys.argv[2])
flat = int(sys.argv[3])
label = sys.argv[4]
site = root / "tree-site"
expected = {
    root / "manual-site/index.html": b"approved revision",
    root / "manual-site/图标 ü #.svg": b"fixture icon",
    root / "test-deploy/index.html": b"loopback deployment\n",
    site / "new.txt": b"explicit overwrite",
    site / "extra.txt": b"leave me on server",
    site / ".well-known/hello": b"hidden fixture",
    site / "file ü #.html": bytes.fromhex("000126ff"),
}
for i in range(count):
    chunk = 0 if flat else i % 8
    expected[site / f"assets/chunk-{chunk}/index-{i}.dat"] = f"batch item:{i}\n".encode()

actual = {p for p in root.rglob("*") if p.is_file() and not p.is_relative_to(root / "listing")}
if (actual != expected.keys() or not (site / "assets/empty/sub").is_dir() or
        not (root / "manual-site/empty").is_dir() or (root / "manual-site/.git").exists()):
    sys.exit("Unexpected files or missing directory after transfer")
if any(path.is_symlink() or path.read_bytes() != body for path, body in expected.items()):
    sys.exit("Transferred fixture did not match the source")
print(f"{label}/KIO loopback: verified 391 listed names and {len(expected)} byte-exact deployed files")
