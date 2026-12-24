#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
#
# Build Platform/QemuTest and boot it in QEMU, once per test of test.py.
#
#   scripts/tests/qemu-boot/run.sh [build|test] [test ...]
#
# With no argument: both.  Results: Build/qemu-boot/<test>/.
# EDK2_DIR  an EDK2 checkout to patch, default the submodule edk2
#
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
EXTRAS="$ROOT/edk2-extras"
WHAT="${1:-all}"
[ $# -eq 0 ] || shift

[ -f "$EXTRAS/ExtrasPkg/ExtrasPkg.dec" ] || git -C "$ROOT" submodule -q update --init --depth=1 edk2-extras

if [ "$WHAT" != test ]; then
    export EDK2_DIR="${EDK2_DIR:-$ROOT/edk2}"
    [ -f "$EDK2_DIR/edksetup.sh" ] || git -C "$ROOT" submodule -q update --init --depth=1 edk2
    export WORKSPACE_DIR="$ROOT" TEST_PACKAGES="$ROOT/edk2-rockchip:$EXTRAS" PREPARE_EDK2="$ROOT/patches/apply.sh"
    # As long as a real one: the list shows it beside the logo.
    export FIRMWARE_VER="v2.3-tspi1m.5-12-g0123456"
    "$EXTRAS/QemuTestPkg/Scripts/build.sh" Platform/QemuTest/QemuTest.dsc
fi

if [ "$WHAT" != build ]; then
    FV="$ROOT/Build/QemuTest/DEBUG_GCC/FV"
    PYTHONPATH="$EXTRAS/QemuTestPkg/Scripts" python3 "$ROOT/scripts/tests/qemu-boot/test.py" \
        --code "$FV/QEMU_EFI.fd" --vars "$FV/QEMU_VARS.fd" --out "$ROOT/Build/qemu-boot" --budget 900 "$@"
fi
