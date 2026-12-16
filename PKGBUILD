pkgname=flpylink
pkgver=0.21.0
pkgrel=1
# Only a validated preview tag sets this. The checked-in .SRCINFO always
# describes the base version; vercmp orders 0.x.yrcN before 0.x.y.
if [[ ${FLPYLINK_PREVIEW_NUMBER:-0} != 0 ]]; then
  [[ $FLPYLINK_PREVIEW_NUMBER =~ ^[1-9][0-9]{0,3}$ ]] || return 1
  pkgver+="rc$FLPYLINK_PREVIEW_NUMBER"
fi
pkgdesc='FlpyLink, a remote workspace for people and agents'
arch=('x86_64')
url='https://github.com/flpyuk/flpylink'
license=('GPL-2.0-or-later')
depends=(
  'qt6-base'
  'kio'
  'kio-extras'
  'qtermwidget'
  'freerdp'
  'libvncserver'
  'libsecret'
  'glib2'
  'openssh'
  'lftp'
  'systemd'
  'util-linux'
)
makedepends=(
  'cmake'
  'ninja'
)
# The selection test compares rendered connection names, not just geometry.
checkdepends=('python' 'dbus' 'noto-fonts-cjk')
optdepends=(
  'noto-fonts-cjk: Chinese interface text on minimal desktops'
  'ttf-dejavu: Fixed-pitch terminal font on minimal desktops'
)
provides=("remmina-qt=$pkgver")
conflicts=('remmina-qt' 'remmina')
replaces=('remmina-qt')
options=('!debug')

# This PKGBUILD is part of the source tree and packages the checked-out revision.
# Keep makepkg's generated source/build/package trees away from the project's
# tracked top-level src/ directory so `makepkg -si` is safe from the repo root.
BUILDDIR="$startdir/.makepkg"

build() {
  cmake -S "$startdir/qt" -B "$srcdir/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_INSTALL_LIBEXECDIR=libexec \
    -DBUILD_TESTING=ON \
    -DREMMINA_KIO_DEPS=/nonexistent \
    -DREMMINA_QTERMWIDGET_DEPS=/nonexistent \
    -DREMMINA_FREERDP_DEPS=/nonexistent \
    -DREMMINA_VNC_DEPS=/nonexistent \
    -DREMMINA_SECRET_DEPS=/nonexistent
  cmake --build "$srcdir/build"
}

check() {
  bash "$startdir/ci/test-linux.sh" "$srcdir/build"
}

package() {
  DESTDIR="$pkgdir" cmake --install "$srcdir/build"

  install -d "$pkgdir/usr/bin"
  ln -s ../libexec/remmina-qt/remmina-qt "$pkgdir/usr/bin/remmina-qt"
  ln -s ../libexec/remmina-qt/remmina-qt "$pkgdir/usr/bin/flpylink"
  ln -s ../libexec/remmina-qt/remmina-qt-mcp "$pkgdir/usr/bin/remmina-qt-mcp"

  install -d "$pkgdir/usr/share/icons/hicolor"
  local size
  for size in 16x16 22x22 24x24 32x32 48x48 64x64 72x72 96x96 128x128 256x256 512x512 scalable; do
    if [[ -d "$startdir/data/desktop/$size" ]]; then
      cp -a "$startdir/data/desktop/$size" "$pkgdir/usr/share/icons/hicolor/"
    fi
  done

  # Upstream theme directories may be group-writable (775), but standard
  # system hicolor directories are 755. Avoid pacman permission warnings.
  find "$pkgdir/usr/share/icons/hicolor" -type d -exec chmod 755 {} +

  install -Dm644 \
    "$startdir/data/desktop/org.remmina.Remmina-mime.xml" \
    "$pkgdir/usr/share/mime/packages/org.remmina.Remmina.xml"
  install -Dm644 \
    "$startdir/LICENSE" \
    "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
}
