#!/usr/bin/env bash
# The same no-tag entry point for maintainers and CI. Never install on the host.
set -euo pipefail
shopt -s nullglob
cd "$(dirname "$0")/.."
fail() { echo "FlpyLink: $*" >&2; exit 1; }
action="${1:-metadata}"
target="${2:-both}"
out="$(realpath -m "${FLPYLINK_DIST:-dist}")"
limits=()
if [[ "${CMAKE_BUILD_PARALLEL_LEVEL:-}" =~ ^[1-9][0-9]*$ ]]; then
    limits=(--cpus="$CMAKE_BUILD_PARALLEL_LEVEL")
fi
version="$(sed -n 's/^project(RemminaQtShell VERSION \([^ ]*\) LANGUAGES CXX)$/\1/p' qt/CMakeLists.txt)"
revision="$(sed -n 's/^pkgrel=//p' PKGBUILD)"
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && "$revision" =~ ^[1-9][0-9]*$ ]] || fail "invalid version"
[[ "$(sed -n 's/^pkgver=//p' PKGBUILD)" == "$version" ]] || fail "PKGBUILD / Qt version mismatch"
for field in "pkgver = $version" "pkgrel = $revision"; do
    grep -Fxq $'\t'"$field" .SRCINFO || fail "refresh .SRCINFO with makepkg --printsrcinfo"
done
if [[ "${GITHUB_REF:-}" == refs/tags/* ]]; then
    [[ "$GITHUB_REF" == "refs/tags/v$version" || "$GITHUB_REF" == "refs/tags/v$version-$revision" ]] ||
        fail "expected v$version or v$version-$revision"
fi
echo "FlpyLink $version (Arch revision $revision)"
case "$action" in
    metadata) exit 0 ;;
    build|check) git diff --quiet HEAD -- || fail "commit tracked changes first: builds use git archive HEAD" ;;
    verify|smoke) ;;
    *) fail "usage: $0 metadata|build|verify|smoke|check [debian13|archlinux|both]" ;;
esac

build() {
    mkdir -p "$out"
    # No .git, checkout credentials, old packages, or chown on the host workspace.
    local run=(docker run --rm "${limits[@]}" -i -e CMAKE_BUILD_PARALLEL_LEVEL -v "$out:/out" -w /src)
    if [[ "$1" == debian13 ]]; then
        git archive HEAD | "${run[@]}" debian:13 bash -euc '
            tar -xf -
            bash ci/debian13-build.sh
            cp dist/*.deb dist/*.deb.sha256 /out/
        '
    else
        git archive HEAD | "${run[@]}" archlinux:base-devel bash -euo pipefail -c '
            tar -xf -
            useradd -m builder
            chown -R builder:builder /src
            runuser -u builder -- env HOME=/home/builder makepkg --printsrcinfo | diff -u .SRCINFO -
            mapfile -t deps < <(sed -nE "s/^[[:space:]]*(check|make)?depends = (.*)$/\\2/p" .SRCINFO)
            pacman -Syu --noconfirm --needed -- "${deps[@]}" >/dev/null
            runuser -u builder -- env HOME=/home/builder makepkg --noconfirm --check --cleanbuild --clean
            mv flpylink-*.pkg.tar.zst /out/
            cd /out
            for pkg in flpylink-*.pkg.tar.zst; do sha256sum "$pkg" > "$pkg.sha256"; done
        '
    fi
}

smoke() {
    local run=(docker run --rm "${limits[@]}" -v "$out:/dist:ro" -v "$PWD/qt:/qt:ro")
    if [[ "$1" == debian13 ]]; then
        "${run[@]}" debian:13 bash -euc '
            export DEBIAN_FRONTEND=noninteractive
            apt-get -o Acquire::Retries=5 update >/dev/null
            apt-get -o Acquire::Retries=5 install -y --no-install-recommends "/dist/$1" python3 >/dev/null
            version="$(dpkg-query -W -f="\${Version}" flpylink)"
            test "$1" = "flpylink_${version}_amd64.deb"
            bash /qt/tests/verify-linux-package.sh /
        ' bash "$2"
    else
        "${run[@]}" archlinux:base bash -euc '
            pacman -Syu --noconfirm --needed python >/dev/null
            pacman -U --noconfirm "/dist/$1" >/dev/null
            version="$(pacman -Q flpylink)"
            test "$1" = "flpylink-${version#flpylink }-x86_64.pkg.tar.zst"
            bash /qt/tests/verify-linux-package.sh /
        ' bash "$2"
    fi
}

case "$target" in
    debian13|archlinux) platforms=("$target") ;;
    both) platforms=(debian13 archlinux) ;;
    *) fail "unknown platform: $target" ;;
esac
for platform in "${platforms[@]}"; do
    if [[ "$platform" == debian13 ]]; then
        package="flpylink_${version}_amd64.deb"
        suffix=deb
    else
        package="flpylink-$version-$revision-x86_64.pkg.tar.zst"
        suffix=pkg.tar.zst
    fi
    if [[ "$action" == build || "$action" == check ]]; then
        existing=("$out"/*."$suffix"{,.sha256})
        (( ${#existing[@]} == 0 )) || fail "existing $suffix output; select an empty FLPYLINK_DIST"
        build "$platform"
    fi
    (
        cd "$out"
        files=(*."$suffix"{,.sha256})
        [[ ${#files[@]} == 2 && -s "$package" && -f "$package.sha256" &&
           ! -L "$package" && ! -L "$package.sha256" ]] || fail "expected exactly $package and its SHA-256 file"
        # Compare the exact filename and digest without following paths supplied by the manifest.
        sha256sum "$package" | diff -u "$package.sha256" -
        echo "$package: SHA-256 OK"
    )
    if [[ "$action" == smoke || "$action" == check ]]; then smoke "$platform" "$package"; fi
done
