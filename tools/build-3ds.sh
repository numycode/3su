#!/usr/bin/env sh
# Builds 3su.3dsx inside the official devkitPro container, so no local
# devkitPro install is needed. Usage: tools/build-3ds.sh [make args]
set -eu
cd "$(dirname "$0")/.."
exec docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/src -w /src devkitpro/devkitarm make "$@"
