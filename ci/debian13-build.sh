#!/usr/bin/env bash
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive

apt-get -o Acquire::Retries=5 update
apt-get -o Acquire::Retries=5 install -y --no-install-recommends \
  build-essential cmake pkg-config dpkg-dev file \
  qt6-base-dev qt6-base-dev-tools \
  libkf6kio-dev libkf6coreaddons-dev kio6 kio-extras \
  libqtermwidget-dev qtermwidget-data \
  freerdp3-dev libvncserver-dev \
  libsecret-1-dev libglib2.0-dev \
  openssh-client sshfs systemd util-linux fuse3 \
  desktop-file-utils shared-mime-info hicolor-icon-theme

rm -rf build-debian13 dist
cmake -S qt -B build-debian13 \
  -DCMAKE_BUILD_TYPE=Release \
  -DREMMINA_KIO_DEPS=/nonexistent \
  -DREMMINA_QTERMWIDGET_DEPS=/nonexistent \
  -DREMMINA_FREERDP_DEPS=/nonexistent \
  -DREMMINA_VNC_DEPS=/nonexistent \
  -DREMMINA_SECRET_DEPS=/nonexistent
cmake --build build-debian13 -j"$(nproc)"
ctest --test-dir build-debian13 --output-on-failure
./packaging/build-deb.sh build-debian13 dist

dpkg-deb --info dist/*.deb
sha256sum -c dist/*.deb.sha256
