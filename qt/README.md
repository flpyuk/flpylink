# Remmina Qt Shell

This directory contains the experimental Qt 6 / KDE frontend for Remmina.
It is intentionally built as a standalone target so the existing GTK frontend
and protocol plugins can continue to evolve without destabilizing each other.

## Current stage

- Reads existing `.remmina` profiles without touching password fields.
- Provides a Qt Widgets/Breeze main window with groups, search, sorting and actions.
- Exports a native `QMenuBar`; Plasma Global Menu picks it up automatically.
- Delegates connect/new/edit operations to an existing Remmina executable.

## Development

```bash
./dev/bootstrap-qt-deps.sh   # no sudo; private project dependencies
./dev/build-qt.sh
./dev/run-qt.sh
```

Set `REMMINA_BACKEND=/path/to/remmina` to test another backend build.
