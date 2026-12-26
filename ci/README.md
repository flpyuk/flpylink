# Builds and verification

[Documentation](../docs/README.md) / Continuous integration

The [Linux workflow](../.github/workflows/debian13.yml) builds and verifies Debian 13 and Arch Linux packages. The [macOS workflow](../.github/workflows/macos.yml) produces internal candidates on manual dispatch. Run the commands below from the repository root.

[Offline checks](#offline-checks) · [Native tests](#native-tests) · [Linux workflow](#linux-workflow) · [Release guide](../docs/RELEASES.md)

## Offline checks

For changes to version metadata, package names, checksums or release channels, start here. These checks use Git and Python and do not build packages or publish releases.

```bash
bash ci/linux-packages.sh metadata
python3 -B ci/test-release.py
```

For macOS packaging changes, `python3 -B ci/test_macos.py --llvm` also inspects Mach-O fixtures using LLVM tools. A [native macOS build](../docs/MACOS.md) is a separate check.

## Native tests

After [building the Qt client](../qt/README.md#build) on Linux, run the same suite as the package builders.

```bash
bash ci/test-linux.sh build-qt
```

The [test runner](native_tests.py) compares CTest's inventory with the required names. It uses a temporary home, an isolated D-Bus session and Qt's offscreen platform. Each configured test must appear exactly once in a fresh JUnit report and pass.

If the inventory check fails, run `ctest --test-dir build-qt -N` and check which features CMake enabled. For a failing test, copy its name into the filter in this example.

```bash
ctest --test-dir build-qt --output-on-failure -R '^ssh-monitor-panel$'
```

For behavior that needs a compositor or a real file server, see the optional [Wayland check](../docs/RELEASES.md#optional-native-wayland-check) and [isolated file transfers](../docs/RELEASES.md#isolated-file-transfers).

## Linux workflow

| Stage | What it checks |
| --- | --- |
| Preflight | Qt, `PKGBUILD` and `.SRCINFO` versions agree. The release plan and shell scripts pass their checks. |
| Build | Each distribution builds the same Git commit, runs its native suite and packages the client. |
| Clean install | A fresh container checks the package checksum, dependencies, desktop launcher and shared GUI/MCP sessions. |
| Upgrade | Each package manager upgrades from a pinned baseline. The check compares a synthetic profile and preferences before and after the upgrade. |
| Candidate | [Release tooling](release.py) checks source and package identity, then assembles both packages, checksums and a manifest. |

For a pull request or branch build, download the **`flpylink-linux-candidate`** artifact from a single [workflow run](https://github.com/flpyuk/flpylink/actions/workflows/debian13.yml). Compare `source_commit` in `release-manifest.json` with the reviewed commit. Only a matching tag push to `flpyuk/flpylink` can publish a release.

The [release guide](../docs/RELEASES.md) covers local Docker builds, upgrade fixtures and publication checks. The [historical Dockerfiles](dockerfiles/) belong to upstream GTK Remmina. FlpyLink builds use [`linux-packages.sh`](linux-packages.sh).
