#!/usr/bin/env bash
set -euo pipefail

podman pod rm -f remmina-qt-test >/dev/null 2>&1 || true
echo "Removed remmina-qt-test pod."

echo "The Podman secret and test profiles are intentionally kept for repeat tests."
echo "Remove them manually only if you no longer need the test environment."
