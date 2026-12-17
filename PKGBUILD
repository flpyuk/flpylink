pkgname=flpylink
pkgver=0.21.0
pkgrel=3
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
  'socat>=1.8.0.0'
  'curl'
  'libssh'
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

  # Keep private helpers beside the GUI. Only the flpylink command is public.
  local runtime="$pkgdir/usr/libexec/flpylink" suffix
  mv "$pkgdir/usr/libexec/remmina-qt" "$runtime"
  for suffix in '' -askpass -mcp; do
    mv "$runtime/remmina-qt$suffix" "$runtime/flpylink$suffix"
  done
  mv "$pkgdir/usr/share/doc/remmina-qt" "$pkgdir/usr/share/doc/flpylink"
  rm "$pkgdir/usr/share/applications/org.remmina.RemminaQt.desktop"
  install -d "$pkgdir/usr/bin"
  ln -s ../libexec/flpylink/flpylink "$pkgdir/usr/bin/flpylink"

  install -Dm644 \
    "$startdir/data/desktop/org.remmina.Remmina-mime.xml" \
    "$pkgdir/usr/share/mime/packages/org.remmina.Remmina.xml"
  install -Dm644 \
    "$startdir/LICENSE" \
    "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
}
