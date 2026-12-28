#!/bin/sh

# Copyright (©) 2026  Frosty515

# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.

# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.

# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.

# usage: build_test.sh <source>... [gcc/g++ options]
# Builds a test program for FrostyOS on the host, with the same options as Userland/CMakeLists.txt.
# g++ is used if there are any C++ sources, otherwise gcc. All arguments are passed on to it.
# Without -o, the program is put next to the first source file, e.g. test/foo.c -> test/foo

# Exit on error
set -e

script_dir=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$script_dir/.." && pwd)

fail() { echo "error: $1" >&2; exit 1; }

toolchain=$root/build/toolchain/usr/local/bin/x86_64-frostyos-
sysroot=$root/build/sysroot

compiler=gcc
std=c23
first=
output=
for arg in "$@"; do
    case "$arg" in
        -o*|-c|-S|-E) output=given ;;
        -*) ;;
        *.cpp|*.cc|*.cxx) compiler=g++; std=c++23; first=${first:-$arg} ;;
        *.c) first=${first:-$arg} ;;
    esac
done
[ -n "$first" ] || fail "usage: build_test.sh <source>... [gcc/g++ options]"

[ -x "$toolchain$compiler" ] || fail "$toolchain$compiler not found, run build.sh first"
[ -d "$sysroot/data/include" ] || fail "$sysroot has no headers, run build.sh first"

[ -n "$output" ] || set -- "$@" -o "${first%.*}"

exec "$toolchain$compiler" --sysroot="$sysroot" -isystem "$root/kernel/headers" -std=$std \
    -g -Wall -Wextra -Wpedantic -fstack-protector -O2 "$@"
