#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
deps="$repo/.deps-terminal"
pkgs="$deps/pkgs"
srcroot="$deps/src"
mkdir -p "$pkgs" "$srcroot"
cd "$pkgs"

packages=(libqtermwidget-dev libqtermwidget6-2 qtermwidget-data)
apt download "${packages[@]}"
for deb in *.deb; do
  dpkg-deb -x "$deb" "$deps"
done

# Debian's QTermWidget only looks in /usr/share for keytabs on Linux. Remmina Qt
# keeps its runtime private, so rebuild the same QTermWidget release with a tiny
# fallback to applicationDirPath()/kb-layouts. No system package is modified.
cd "$srcroot"
rm -rf qtermwidget-* build-remmina
apt source qtermwidget >/dev/null
src="$(find . -maxdepth 1 -type d -name 'qtermwidget-*' | head -1)"
python3 - "$src" <<'PY'
from pathlib import Path
import sys
root=Path(sys.argv[1])
p=root/'CMakeLists.txt'
s=p.read_text()
s=s.replace('find_package(Qt6LinguistTools "${QT_MINIMUM_VERSION}" REQUIRED)\nfind_package(lxqt2-build-tools ${LXQTBT_MINIMUM_VERSION} REQUIRED)\n','')
for line in ['include(LXQtPreventInSourceBuilds)\n','include(LXQtTranslateTs)\n','include(LXQtCompilerSettings NO_POLICY_SCOPE)\n','include(LXQtCreatePkgConfigFile)\n']:
    s=s.replace(line,'')
start=s.find('lxqt_translate_ts(QTERMWIDGET_QM')
if start!=-1:
    end=s.find('\n)\n', start); s=s[:start]+s[end+3:]
s=s.replace('add_library(${QTERMWIDGET_LIBRARY_NAME} SHARED ${SRCS} ${MOCS} ${UI_SRCS} ${QTERMWIDGET_QM})','add_library(${QTERMWIDGET_LIBRARY_NAME} SHARED ${SRCS} ${MOCS} ${UI_SRCS})')
start=s.find('lxqt_create_pkgconfig_file(')
if start!=-1:
    end=s.find('\n)\n', start); s=s[:start]+s[end+3:]
s=s.replace('project(qtermwidget)\n','project(qtermwidget)\nset(CMAKE_CXX_STANDARD 17)\nset(CMAKE_CXX_STANDARD_REQUIRED ON)\n')
p.write_text(s)

p=root/'lib/tools.cpp'; s=p.read_text()
old='''#ifdef Q_OS_MAC\n    // subdir in the app location\n    d.setPath(QCoreApplication::applicationDirPath() + QLatin1String("/kb-layouts/"));\n    //qDebug() << d.path();\n    if (d.exists())\n        return QCoreApplication::applicationDirPath() + QLatin1String("/kb-layouts/");\n\n    d.setPath(QCoreApplication::applicationDirPath() + QLatin1String("/../Resources/kb-layouts/"));\n    if (d.exists())\n        return QCoreApplication::applicationDirPath() + QLatin1String("/../Resources/kb-layouts/");\n#endif\n'''
new='''    d.setPath(QCoreApplication::applicationDirPath() + QLatin1String("/kb-layouts/"));\n    if (d.exists())\n        return QCoreApplication::applicationDirPath() + QLatin1String("/kb-layouts/");\n#ifdef Q_OS_MAC\n    d.setPath(QCoreApplication::applicationDirPath() + QLatin1String("/../Resources/kb-layouts/"));\n    if (d.exists())\n        return QCoreApplication::applicationDirPath() + QLatin1String("/../Resources/kb-layouts/");\n#endif\n'''
if old not in s: raise SystemExit('QTermWidget keytab fallback patch target not found')
p.write_text(s.replace(old,new))
PY
cmake -S "$src" -B build-remmina -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$repo/.deps-qt/usr" -DCMAKE_INSTALL_PREFIX="$srcroot/install-remmina"
cmake --build build-remmina -j"$(nproc)"
cp build-remmina/libqtermwidget6.so.2.4.0 "$deps/usr/lib/x86_64-linux-gnu/libqtermwidget6.so.2.4.0"
echo "Patched private QTermWidget prepared in $deps"
