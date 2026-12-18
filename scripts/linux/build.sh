#!/usr/bin/env bash
# Compila e testa no Linux (desenvolvimento e CI). Uso: scripts/linux/build.sh [--skip-tests]
set -euo pipefail
cd "$(dirname "$0")/../.."

if [[ -z "${VCPKG_ROOT:-}" || ! -x "${VCPKG_ROOT}/vcpkg" ]]; then
    if [[ ! -x .vcpkg/vcpkg ]]; then
        echo "==> Baixando vcpkg em .vcpkg"
        [[ -d .vcpkg ]] || git clone https://github.com/microsoft/vcpkg .vcpkg
        ./.vcpkg/bootstrap-vcpkg.sh -disableMetrics
    fi
    export VCPKG_ROOT="$PWD/.vcpkg"
fi

cmake --preset linux
cmake --build --preset linux
if [[ "${1:-}" != "--skip-tests" ]]; then
    ctest --preset linux
fi
