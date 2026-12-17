#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
build="${1:-$repo/build-debian13}"
out="${2:-$repo/dist}"
version="$(sed -n 's/^project(RemminaQtShell VERSION \([^ ]*\).*/\1/p' "$repo/qt/CMakeLists.txt")"
revision="$(sed -n 's/^pkgrel=//p' "$repo/PKGBUILD")"
[[ "$revision" =~ ^[1-9][0-9]*$ ]] || { echo "Invalid package revision" >&2; exit 2; }
if [[ ${FLPYLINK_PREVIEW_NUMBER:-0} != 0 ]]; then
  [[ $FLPYLINK_PREVIEW_NUMBER =~ ^[1-9][0-9]{0,3}$ ]] || exit 2
  version+="~rc.$FLPYLINK_PREVIEW_NUMBER"
fi
# A packaging-only release must also be upgradable by apt.
if (( revision > 1 )); then version="$version-$revision"; fi
arch="$(dpkg --print-architecture)"
work="$(mktemp -d)"
stage="$work/root"
trap 'rm -rf "$work"' EXIT

if [[ -z "$version" || ! -x "$build/remmina-qt" ]]; then
  echo "A configured FlpyLink build is required before packaging." >&2
  exit 2
fi

mkdir -p "$stage" "$out"
DESTDIR="$stage" cmake --install "$build" --prefix /usr
mkdir -p "$stage/usr/bin"
ln -s ../libexec/remmina-qt/remmina-qt "$stage/usr/bin/remmina-qt"
ln -s ../libexec/remmina-qt/remmina-qt "$stage/usr/bin/flpylink"
ln -s ../libexec/remmina-qt/remmina-qt-mcp "$stage/usr/bin/remmina-qt-mcp"

mkdir -p "$stage/usr/share/icons/hicolor"
for size in 16x16 22x22 24x24 32x32 48x48 64x64 72x72 96x96 128x128 256x256 512x512 scalable; do
  [[ -d "$repo/data/desktop/$size" ]] && cp -a "$repo/data/desktop/$size" "$stage/usr/share/icons/hicolor/"
done
mkdir -p "$stage/usr/share/mime/packages" "$stage/usr/share/doc/remmina-qt"
cp "$repo/data/desktop/org.remmina.Remmina-mime.xml" \
   "$stage/usr/share/mime/packages/org.remmina.Remmina.xml"
cp "$repo/packaging/copyright" "$stage/usr/share/doc/remmina-qt/copyright"

mkdir -p "$work/debian" "$stage/DEBIAN"
cat > "$work/debian/control" <<CONTROL
Source: flpylink
Section: net
Priority: optional
Maintainer: ifloppy <ifloppy@users.noreply.github.com>
Standards-Version: 4.7.0

Package: flpylink
Architecture: any
Description: FlpyLink, a remote workspace for people and agents
CONTROL

mapfile -t elf_files < <(find "$stage/usr" -type f -exec file {} + | awk -F: '/ELF .*dynamically linked/ {print $1}')
shlib_line=""
if ((${#elf_files[@]})); then
  args=()
  for file in "${elf_files[@]}"; do args+=("-e$file"); done
  shlib_line="$(cd "$work" && dpkg-shlibdeps --ignore-missing-info -l"$stage/usr/libexec/remmina-qt" -O "${args[@]}" 2>/dev/null | sed -n 's/^shlibs:Depends=//p')"
fi
manual_deps="kio6, kio-extras, qtermwidget-data, openssh-client, socat, lftp, systemd, util-linux"
depends="$manual_deps"
[[ -n "$shlib_line" ]] && depends="$shlib_line, $manual_deps"
depends="$(printf '%s\n' "$depends" | tr ',' '\n' | sed 's/^[[:space:]]*//;s/[[:space:]]*$//' | awk 'NF && !seen[$0]++ { if (n++) printf ", "; printf "%s", $0 } END { print "" }')"
installed_size="$(du -sk "$stage/usr" | awk '{print $1}')"

cat > "$stage/DEBIAN/control" <<CONTROL
Package: flpylink
Version: $version
Section: net
Priority: optional
Architecture: $arch
Maintainer: ifloppy <ifloppy@users.noreply.github.com>
Depends: $depends
Suggests: fonts-noto-cjk, fonts-dejavu-core
Provides: remmina-qt (= $version)
Conflicts: remmina-qt, remmina, remmina-common
Replaces: remmina-qt, remmina, remmina-common
Homepage: https://github.com/flpyuk/flpylink
Installed-Size: $installed_size
Description: FlpyLink, a remote workspace for people and agents
 Native Qt client compatible with Remmina profiles and Secret Service
 credentials. SSH, SFTP, RDP and VNC sessions run inside the Qt session window.
CONTROL

cat > "$stage/DEBIAN/postinst" <<'EOF_POST'
#!/bin/sh
set -e
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q /usr/share/applications || true
command -v update-mime-database >/dev/null 2>&1 && update-mime-database /usr/share/mime || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
exit 0
EOF_POST
cat > "$stage/DEBIAN/postrm" <<'EOF_POST'
#!/bin/sh
set -e
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q /usr/share/applications || true
command -v update-mime-database >/dev/null 2>&1 && update-mime-database /usr/share/mime || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
exit 0
EOF_POST
chmod 0755 "$stage/DEBIAN/postinst" "$stage/DEBIAN/postrm"

package="$out/flpylink_${version}_${arch}.deb"
dpkg-deb --build --root-owner-group "$stage" "$package" >/dev/null
(cd "$out" && sha256sum "$(basename "$package")" > "$(basename "$package").sha256")
echo "$package"
