# Contributing to Remmina Qt

Thanks for helping with the Qt migration. This repository is an independent fork of Remmina; contributions to the Qt frontend should be submitted here on GitHub, while fixes that belong to the original Remmina project may also be appropriate upstream.

## Development setup

The primary development target is Debian Sid with Qt 6 / KDE Frameworks 6.

```bash
./dev/bootstrap-qt-deps.sh
./dev/build-qt.sh
ctest --test-dir build-qt --output-on-failure
./dev/run-qt.sh
```

The bootstrap scripts prepare repository-private build dependencies and should not replace system Qt/KF6 installations.

## Pull requests

1. Fork `ifloppy/remmina-qt` on GitHub.
2. Create a focused branch from `main`.
3. Keep commits scoped and explain user-visible behavior changes.
4. Run the regression suite before opening a pull request.
5. Document new profile keys, credential paths or protocol behavior.
## Compatibility rules

Profile and credential changes require extra care:

- preserve unknown `.remmina` keys;
- keep writes atomic and retain the `.bak` safety behavior;
- never log or print real saved passwords in tests;
- never place passwords/passphrases in argv or externally visible URLs;
- keep `group=` and `labels=` compatible with upstream Remmina;
- avoid destructive migrations without a rollback path.

Read [docs/SECURITY.md](docs/SECURITY.md) before modifying Secret Service, SSH askpass, KIO SFTP or SSHFS code.

## Protocol migration

Native protocol pages belong inside the shared Qt `SessionWindow`. New implementations should avoid cross-process GTK embedding and should separate network/protocol worker activity from GUI-thread painting/input handling.

The next major target is native RDP through FreeRDP 3; see [docs/ROADMAP.md](docs/ROADMAP.md).

## Upstream attribution

This repository retains Remmina's source history and GPL notices. Do not remove upstream author/copyright notices from inherited files. If a change is primarily a bug fix to upstream Remmina rather than the Qt migration, consider contributing the equivalent fix to <https://gitlab.com/Remmina/Remmina> as well.
