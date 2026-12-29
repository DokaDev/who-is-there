#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Fetch the collection of tables of real machines at a fixed commit into build/real/collection:
#   tools/real/fetch.sh
# Runs on the host, the container has no network. About 250 MiB. Nothing is checked out: 2 GiB of text
# stay packed, take-apart.py reads them from there.
set -eu
commit=d6d30c6ef6f45506567f25a302c64f009d8f5f4e
root=$(cd "$(dirname "$0")/../.." && pwd)
into=$root/build/real/collection
if [ ! -d "$into/.git" ]; then
    mkdir -p "$into"
    git -C "$into" init -q
fi
git -C "$into" cat-file -e "$commit^{commit}" 2>/dev/null ||
    git -C "$into" fetch -q --depth 1 https://github.com/linuxhw/ACPI "$commit"
git -C "$into" update-ref refs/heads/fixed "$commit"
echo "$commit"
