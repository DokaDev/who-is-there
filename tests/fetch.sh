#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Get the tables of the machines of QEMU into build/tables/qemu. Needs the network, so it runs outside of the
# container. Every file is checked against tests/qemu-tables.sha256; what is there and right is kept.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
list=$root/tests/qemu-tables.sha256
out=$root/build/tables/qemu
from=https://raw.githubusercontent.com/qemu/qemu/v10.0.13/tests/data/acpi/x86

mkdir -p "$out"
cd "$out"
if sha256sum --check --status "$list" 2>/dev/null; then
    echo "fetch: all $(wc -l < "$list") tables are there"
    exit 0
fi
while read -r _ name; do
    printf 'url = "%s/%s"\noutput = "%s"\n' "$from" "$name" "$name"
done < "$list" | curl --config - --parallel --parallel-max 8 --create-dirs --fail --silent --show-error \
    --retry 3 --max-time 60
sha256sum --check --quiet "$list"
echo "fetch: got $(wc -l < "$list") tables"
