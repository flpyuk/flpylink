#!/usr/bin/env bash
set -euo pipefail

rm -f "$HOME/.local/bin/flpylink" "$HOME/.local/bin/remmina-qt"
rm -rf "$HOME/.local/libexec/remmina-qt"
rm -f "$HOME/.local/share/applications/org.remmina.RemminaQt.desktop" "$HOME/.local/share/applications/uk.flpy.FlpyLink.desktop"
rm -f "$HOME/.local/share/icons/hicolor/scalable/apps/uk.flpy.FlpyLink.svg"
rm -f "$HOME/.local/share/icons/hicolor/128x128/apps/uk.flpy.FlpyLink.png"

if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database "$HOME/.local/share/applications" || true
fi
if command -v kbuildsycoca6 >/dev/null 2>&1; then
  kbuildsycoca6 >/dev/null 2>&1 || true
fi

echo "Removed the user-local FlpyLink installation."
