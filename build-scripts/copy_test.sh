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

# usage: copy_test.sh [-d <dir in the OS>] <file>...
# Copies files (test program sources, binaries, ...) into the OS image, in /root by default.
# Files that are already there with the same contents are left alone, so the image is only rebuilt when needed.

# Exit on error
set -e

script_dir=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$script_dir/.." && pwd)

fail() { echo "error: $1" >&2; exit 1; }
usage="usage: copy_test.sh [-d <dir in the OS>] <file>..."

dir=root
while getopts d: opt; do
    case $opt in
        d) dir=${OPTARG#/} ;;
        *) fail "$usage" ;;
    esac
done
shift $((OPTIND - 1))
[ $# -gt 0 ] || fail "$usage"

for f in "$@"; do
    [ -f "$f" ] || fail "$f is not a file"
done

# The stage is used rather than the sysroot because it has priority in make_image.sh, and jinx never touches it
stage=$root/build/os/stage
[ -d "$stage" ] || fail "$stage not found, run build.sh first"
mkdir -p "$stage/$dir"

for f in "$@"; do
    dest=$stage/$dir/$(basename "$f")
    name=/${dest#"$stage"/}
    if cmp -s "$f" "$dest"; then
        echo "unchanged: $name"
    else
        cp "$f" "$dest"
        echo "copied:    $name"
    fi
done
