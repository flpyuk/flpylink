#!/usr/bin/env bash
# Bootstrap official Craft and native Qt/KDE dependencies in a runner-only
# prefix. Local builders may instead supply an existing matching prefix.
set -euo pipefail
[[ "$(uname -s)" == Darwin ]] || { echo "macOS only" >&2; exit 2; }
prefix="${1:?expected a new Craft prefix}"
[[ ! -e "$prefix" ]] || { echo "Craft prefix already exists: $prefix" >&2; exit 2; }
state="$(mktemp -d)"
trap 'rm -rf -- "$state"' EXIT
craft=bc01638767bddde4e821d6685e98d839bc11d57b
lxqt=0f56cd400d2afcb6f16d4ca88538ed716439c2c2
qterm=4ca192e5d7dc12fe2a06371d3a374d8fa86165af

fetch() {
    local repo="$1" rev="$2" dest="$3"
    mkdir "$dest"
    curl --fail --location --retry 3 "https://codeload.github.com/$repo/tar.gz/$rev" -o "$state/input.tar.gz"
    tar -xf "$state/input.tar.gz" --strip-components=1 -C "$dest"
}
fetch KDE/craft "$craft" "$state/craft"
python3 "$state/craft/setup/CraftBootstrap.py" --prefix "$prefix" --use-defaults --localDev "$state/craft"
# Craft provides a single Qt6 ABI for KIO and any dependent frameworks.
set +u
source "$prefix/craft/craftenv.sh"
set -u
for blueprint in libs/qt6/qttools libs/dbus kde/frameworks/tier3/kio \
                 kde/kdenetwork/kio-extras libs/freerdp libs/libvncserver; do
    craft "$blueprint"
done
fetch lxqt/lxqt-build-tools "$lxqt" "$state/lxqt"
fetch lxqt/qtermwidget "$qterm" "$state/qterm"
for dep in lxqt qterm; do
    cmake -S "$state/$dep" -B "$state/$dep-build" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_PREFIX_PATH="$prefix" \
        -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
        -DBUILD_TESTING=OFF
    cmake --build "$state/$dep-build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
    cmake --install "$state/$dep-build"
done
# Preserve a dependency inventory for review, not a claim that the upstream
# Craft package cache is byte-reproducible across dates.
printf 'Craft bootstrap %s\nLXQt tools %s\nQTermWidget %s\n' "$craft" "$lxqt" "$qterm"
