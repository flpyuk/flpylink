#!/usr/bin/env bash
# The same no-tag entry point for maintainers and CI. Never install on the host.
set -euo pipefail
shopt -s nullglob
cd "$(dirname "$0")/.."
fail() { echo "FlpyLink: $*" >&2; exit 1; }
(( $# <= 2 )) || fail "expected an action and at most one Linux target"
action="${1:-metadata}"
target="${2:-both}"
case "$target" in
    debian13|archlinux) platforms=("$target") ;;
    both) platforms=(debian13 archlinux) ;;
    *) fail "unknown platform: $target" ;;
esac
if [[ "$action" == bundle && "$target" != both ]]; then fail "Linux bundles require both platforms"; fi
out="$(realpath -m "${FLPYLINK_DIST:-dist}")"
limits=()
if [[ "${CMAKE_BUILD_PARALLEL_LEVEL:-}" =~ ^[1-9][0-9]*$ ]]; then
    limits=(--cpus="$CMAKE_BUILD_PARALLEL_LEVEL")
fi
plan="$(python3 ci/release.py plan)"
mapfile -t release <<< "$plan"
(( ${#release[@]} == 7 )) || fail "invalid release plan"
version="${release[0]}"
revision="${release[1]}"
export FLPYLINK_SOURCE_COMMIT="${release[2]}" SOURCE_DATE_EPOCH="${release[3]}" FLPYLINK_PREVIEW_NUMBER="${release[4]}"
echo "FlpyLink $version (package revision $revision, source $FLPYLINK_SOURCE_COMMIT)"
case "$action" in
    metadata) exit 0 ;;
    build|check)
        git diff --quiet "$FLPYLINK_SOURCE_COMMIT" -- || fail "commit tracked changes first: builds use git archive"
        [[ -z "$(git ls-files --others --exclude-standard -- qt/src qt/tests packaging ci .github/workflows)" ]] ||
            fail "untracked sources would be missing from the package"
        ;;
    verify|smoke|upgrade) ;;
    bundle) python3 ci/release.py bundle "$out"; exit 0 ;;
    *) fail "usage: $0 metadata|build|verify|smoke|upgrade|check|bundle [debian13|archlinux|both]" ;;
esac

build() (
    mkdir -p "$out"
    local stage
    stage="$(mktemp -d)"
    trap 'rm -rf -- "$stage"' EXIT
    # Builders may write only into an empty, temporary output mount. Publish
    # the exact validated triplet as this user, never root-owned files from a
    # container or an entire previous distribution directory.
    local run=(docker run --rm "${limits[@]}" -i -e CMAKE_BUILD_PARALLEL_LEVEL -e FLPYLINK_SOURCE_COMMIT -e SOURCE_DATE_EPOCH -e FLPYLINK_PREVIEW_NUMBER -v "$stage:/out" -w /src)
    if [[ "$1" == debian13 ]]; then
        git archive "$FLPYLINK_SOURCE_COMMIT" | "${run[@]}" debian:13 bash -euc '
            tar -xf -
            bash ci/debian13-build.sh
            cp dist/*.deb dist/*.deb.sha256 /out/
        '
    else
        git archive "$FLPYLINK_SOURCE_COMMIT" | "${run[@]}" archlinux:base-devel bash -euo pipefail -c '
            tar -xf -
            useradd -m builder
            chown -R builder:builder /src
            runuser -u builder -- env -u FLPYLINK_PREVIEW_NUMBER HOME=/home/builder makepkg --printsrcinfo | diff -u .SRCINFO -
            mapfile -t deps < <(sed -nE "s/^[[:space:]]*(check|make)?depends = (.*)$/\\2/p" .SRCINFO)
            pacman -Syu --noconfirm --needed -- "${deps[@]}" >/dev/null
            runuser -u builder -- env HOME=/home/builder FLPYLINK_SOURCE_COMMIT="$FLPYLINK_SOURCE_COMMIT" FLPYLINK_PREVIEW_NUMBER="$FLPYLINK_PREVIEW_NUMBER" \
                SOURCE_DATE_EPOCH="$SOURCE_DATE_EPOCH" CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-2}" \
                makepkg --noconfirm --check --cleanbuild --clean
            mv flpylink-*.pkg.tar.zst /out/
            cd /out
            for pkg in flpylink-*.pkg.tar.zst; do sha256sum "$pkg" > "$pkg.sha256"; done
        '
    fi
    python3 ci/release.py record "$stage" "$1"
    set -C
    for name in "$2"{,.sha256,.build.json}; do
        cat -- "$stage/$name" > "$out/$name"
    done
)

# Mount only test sources from the package commit, never the active editor's
# working tree or absent files from ignored folders.
if [[ "$action" == check || "$action" == smoke || "$action" == upgrade ]]; then
    tests="$(mktemp -d)"
    trap 'rm -rf -- "$tests"' EXIT
    git archive "$FLPYLINK_SOURCE_COMMIT" -- qt/CMakeLists.txt qt/tests | tar -xf - -C "$tests"
fi

smoke() {
    local run=(docker run --rm "${limits[@]}" -e FLPYLINK_SOURCE_COMMIT -e SOURCE_DATE_EPOCH -e FLPYLINK_PREVIEW_NUMBER --mount "type=bind,src=$out/$2,dst=/dist/$2,readonly" -v "$tests/qt:/qt:ro")
    if [[ "$1" == debian13 ]]; then
        "${run[@]}" debian:13 bash -euc '
            export DEBIAN_FRONTEND=noninteractive
            apt-get -o Acquire::Retries=5 update >/dev/null
            apt-get -o Acquire::Retries=5 install -y --no-install-recommends "/dist/$1" python3 dbus-bin dbus-daemon >/dev/null
            version="$(dpkg-query -W -f="\${Version}" flpylink)"
            test "$1" = "flpylink_${version}_amd64.deb"
            bash /qt/tests/verify-linux-package.sh /
        ' bash "$2"
    else
        "${run[@]}" archlinux:base bash -euc '
            pacman -Syu --noconfirm --needed python dbus >/dev/null
            pacman -U --noconfirm "/dist/$1" >/dev/null
            version="$(pacman -Q flpylink)"
            test "$1" = "flpylink-${version#flpylink }-x86_64.pkg.tar.zst"
            bash /qt/tests/verify-linux-package.sh /
        ' bash "$2"
    fi
}

upgrade() {
    local previous="${FLPYLINK_UPGRADE_FROM:?set FLPYLINK_UPGRADE_FROM to the downloaded preview-0.20.1-rc.1 directory}"
    local host guest
    if [[ "$1" == debian13 ]]; then
        host=flpylink_0.20.1_amd64.deb
        guest=/previous.deb
    else
        host=flpylink-0.20.1-1-x86_64.pkg.tar.zst
        guest=/previous.pkg.tar.zst
    fi
    [[ -f "$previous/$host" && ! -L "$previous/$host" ]] || fail "missing public baseline $host"
    local run=(docker run --rm "${limits[@]}" -e FLPYLINK_SOURCE_COMMIT -e SOURCE_DATE_EPOCH
               -e FLPYLINK_PREVIEW_NUMBER -e FLPYLINK_UPGRADE_CONTAINER=1
               --mount "type=bind,src=$out/$2,dst=/dist/$2,readonly" -v "$tests/qt:/qt:ro" -v "$(realpath "$previous/$host"):$guest:ro")
    if [[ "$1" == debian13 ]]; then
        "${run[@]}" debian:13 bash -euc '
            export DEBIAN_FRONTEND=noninteractive
            apt-get -o Acquire::Retries=5 update >/dev/null
            apt-get -o Acquire::Retries=5 install -y --no-install-recommends python3 dbus-bin dbus-daemon >/dev/null
            python3 /qt/tests/upgrade_linux.py debian13 "$1"
        ' bash "$2"
    else
        "${run[@]}" archlinux:base bash -euc '
            pacman -Syu --noconfirm --needed python dbus >/dev/null
            python3 /qt/tests/upgrade_linux.py archlinux "$1"
        ' bash "$2"
    fi
}

for platform in "${platforms[@]}"; do
    if [[ "$platform" == debian13 ]]; then
        package="${release[5]}"
        suffix=deb
    else
        package="${release[6]}"
        suffix=pkg.tar.zst
    fi
    if [[ "$action" == build || "$action" == check ]]; then
        existing=("$out"/*."$suffix"{,.sha256,.build.json})
        (( ${#existing[@]} == 0 )) || fail "existing $suffix output; select an empty FLPYLINK_DIST"
        build "$platform" "$package"
    fi
    python3 ci/release.py verify "$out" "$platform"
    files=("$out"/*."$suffix"{,.sha256,.build.json})
    (( ${#files[@]} == 3 )) || fail "unexpected or stale $suffix files"
    if [[ "$action" == smoke || "$action" == check ]]; then smoke "$platform" "$package"; fi
    if [[ "$action" == upgrade ]]; then upgrade "$platform" "$package"; fi
done
if [[ "$action" == check && "$target" == both ]]; then
    python3 ci/release.py bundle "$out"
fi
