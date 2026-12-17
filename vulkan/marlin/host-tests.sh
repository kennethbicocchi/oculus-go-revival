#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp -d)
trap 'rm -f "$out/test"; rmdir "$out"' EXIT
for fixture in test adapter pixels layout; do
    "${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror -pthread "$here/host-$fixture.c" \
        -ldl -o "$out/test"
    "$out/test"
done
