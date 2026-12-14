#!/usr/bin/env bash
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
"$repo/dev/build-qt.sh"

cmake --install "$repo/build-qt" --prefix "$HOME/.local"
mkdir -p "$HOME/.local/bin"
ln -sfn ../libexec/remmina-qt/remmina-qt "$HOME/.local/bin/flpylink"
ln -sfn ../libexec/remmina-qt/remmina-qt "$HOME/.local/bin/remmina-qt"

if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database "$HOME/.local/share/applications" || true
fi
if command -v kbuildsycoca6 >/dev/null 2>&1; then
  kbuildsycoca6 >/dev/null 2>&1 || true
fi

echo "Installed FlpyLink to $HOME/.local/libexec/remmina-qt/remmina-qt"
echo "Launcher: $HOME/.local/bin/flpylink"
echo "MCP: $HOME/.local/bin/flpylink mcp"
echo "Desktop entry: $HOME/.local/share/applications/uk.flpy.FlpyLink.desktop"
