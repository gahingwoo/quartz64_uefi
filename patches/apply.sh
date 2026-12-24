#!/usr/bin/env bash
#
# Apply this port's changes to the edk2 submodule.
#
# The patches are the setup UI changes of edk2-rk3576 (patches/ there,
# same file names and numbers): Simplified Chinese strings for the stock
# menus, the front page entries Shut Down and Reset All Settings, the
# display engine following the language, touch key help, mouse clicks
# in the menus, Yes/No popups that start on No, warning popups in red,
# UTF-8 on the serial console, Boot Settings first on the front page and in
# Boot Maintenance Manager. What each one does is described in
# edk2-rk3576 patches/README.md.
#
# 0026 makes the Boot Manager say that an entry did not start.
#
# Two are not UI changes. 0024 brings the eMMC back after a failed transfer
# (its host test, scripts/tests/emmc-host, is in edk2-rk3576). 0025 orders the
# DMA bounce buffer copies of the USB and eMMC controllers.
#
# edk2 is a submodule pinned to an upstream commit, so these are kept here
# and applied by build.sh before every build. Several patches touch the
# same lines, so whether the series is applied cannot be told patch by
# patch; a stamp in the submodule's git directory records the series last
# applied. When the series changes, the submodule's files are reset to the
# pin and the new series is applied, but only if the stamp shows that the
# local changes are this script's own.
#
# Usage: apply.sh [--check] [EDK2_ROOT]
#
#   --check    report only; exit 1 if the series is not applied
#   EDK2_ROOT  defaults to ../edk2 relative to this directory
#
# Based on edk2-rk3576 patches/apply.sh.
#
# Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
#

set -euo pipefail

PATCH_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EDK2_ROOT="${PATCH_DIR}/../edk2"
CHECK_ONLY=0

# The edk2 commit these were checked against (the submodule pin).
EXPECT_EDK2_SHA="b03a21a63e3bd001f52c527e5a57feddb53a690b"

while [ $# -gt 0 ]; do
  case "$1" in
    --check)   CHECK_ONLY=1 ;;
    -h|--help) sed -n '2,28p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *)         EDK2_ROOT="$1" ;;
  esac
  shift
done

if [ ! -d "${EDK2_ROOT}/MdeModulePkg" ]; then
  echo "error: ${EDK2_ROOT} does not look like an EDK2 tree" >&2
  exit 1
fi

echo " => edk2 patches (${EDK2_ROOT}, expected at ${EXPECT_EDK2_SHA})"

SERIES="$(cat "${PATCH_DIR}"/[0-9][0-9][0-9][0-9]-*.patch | sha256sum | cut -d ' ' -f 1)"
STAMP="$(git -C "${EDK2_ROOT}" rev-parse --absolute-git-dir)/rk356x-patches-applied"
APPLIED="$(cat "${STAMP}" 2>/dev/null || true)"

if [ "${APPLIED}" = "${SERIES}" ]; then
  echo "    already applied"
  exit 0
fi

if [ "${CHECK_ONLY}" = "1" ]; then
  echo "    NOT APPLIED"
  exit 1
fi

if [ -n "$(git -C "${EDK2_ROOT}" status --porcelain)" ]; then
  if [ -z "${APPLIED}" ]; then
    echo "error: ${EDK2_ROOT} has local changes that are not this script's" >&2
    echo "       commit or reset them, then run $0 again" >&2
    exit 1
  fi
  echo "    an older series is applied; resetting ${EDK2_ROOT}"
  git -C "${EDK2_ROOT}" checkout -q -- .
  git -C "${EDK2_ROOT}" clean -fdq
fi
rm -f "${STAMP}"

for patch in "${PATCH_DIR}"/[0-9][0-9][0-9][0-9]-*.patch; do
  name="$(basename "${patch}")"
  if ! patch -p1 -d "${EDK2_ROOT}" --forward --no-backup-if-mismatch -s <"${patch}"; then
    echo "error: failed to apply ${name}" >&2
    echo "       is the edk2 submodule at ${EXPECT_EDK2_SHA}?" >&2
    exit 1
  fi
  printf '    %s\n' "${name}"
done

echo "${SERIES}" >"${STAMP}"
