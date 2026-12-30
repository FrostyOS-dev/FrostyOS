#!/bin/bash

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

# usage: check_copyright.sh
# Lists the kernel files where the copyright end year isn't the year the file was last modified.
# Exits with 1 if there are any. Files without a Frosty515 copyright are listed, but aren't an error.

cd "$(dirname "$0")/.." || exit 2

git() { command git -c core.quotePath=false "$@"; }

declare -A modified

# Committed files: newest commit is first, so only the first year seen for each file is kept
while IFS= read -r line; do
    case $line in
    "") ;;
    @*) year=${line#@} ;;
    *) [ -n "${modified[$line]}" ] || modified[$line]=$year ;;
    esac
done < <(git log --format=@%ad --date=format:%Y --name-only --no-renames -- kernel)

# Uncommitted files (unstaged, staged or untracked): use the date on disk
while IFS= read -r file; do
    [ -f "$file" ] && modified[$file]=$(date -r "$file" +%Y)
done < <(git diff --name-only --no-renames HEAD -- kernel; git ls-files --others --exclude-standard -- kernel)

wrong=0
while IFS= read -r file; do
    [ -f "$file" ] || continue # deleted files and submodules

    end=$(sed -nE '/.*Copyright.*([0-9]{4}) +Frosty515.*/{s//\1/p;q}' "$file")
    if [ -z "$end" ]; then
        echo "$file: no Frosty515 copyright"
    elif [ "$end" != "${modified[$file]}" ]; then
        echo "$file: ends in $end, last modified in ${modified[$file]}"
        wrong=$((wrong + 1))
    fi
done < <(git ls-files --cached --others --exclude-standard -- kernel)

echo "$wrong file(s) with the wrong year"
[ "$wrong" = 0 ]
