#!/bin/sh
# builds & runs the host tests of the battery core against a mock port, needs only a C compiler
# usage: tests/run.sh

set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -O1 -fsanitize=address,undefined \
    -I"$here/../include" "$here/test_batt.c" "$here/../src/batt_sense.c" -o "$out/test_batt"
"$out/test_batt"
