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

# usage: jinx.sh <command> [args...]
# Runs jinx on the same build directory that build.sh uses. See "jinx.sh help" for the commands.

# Exit on error
set -e

script_dir=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$script_dir/.." && pwd)

fail() { echo "error: $1" >&2; exit 1; }

jinx=$root/Userland/jinx-sources/jinx/jinx
build=$root/.jinx-build

[ -x "$jinx" ] || fail "$jinx not found, are the submodules checked out?"

# Don't run "jinx init" here: the superbuild has to create this file itself, or its own init step fails
case "$1" in
    ""|help|--help|version|--version) ;;
    *) [ -f "$build/.jinx-parameters" ] || fail "jinx isn't initialised yet, run build.sh first" ;;
esac

# jinx has to run from its build directory, so make the sysroot given to "install" absolute first
if [ "$1" = install ]; then
    shift
    force=
    if [ "$1" = -f ]; then force=-f; shift; fi
    [ $# -gt 0 ] || fail "usage: jinx.sh install [-f] <sysroot> <package>..."
    case "$1" in
        /*) sysroot=$1 ;;
        *) sysroot=$PWD/$1 ;;
    esac
    shift
    set -- install $force "$sysroot" "$@"
fi

[ ! -d "$build" ] || cd "$build"
exec "$jinx" "$@"
