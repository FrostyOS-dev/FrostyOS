#!/bin/sh
# usage: make_image.sh <boot-dir> <iso> <rootfs> <overlay-dir>...
set -e
boot=$1; iso=$2; rootfs=$3; shift 3
mkdir -p "$rootfs" "$(dirname "$iso")" "$boot/FrostyOS"

# Later overlays have priority, but rsync uses the first source that has a file, so reverse them.
# This has to be a single rsync: with one per overlay, a file that is in two of them gets
# overwritten by each in turn, which looks like a change on every run.
first=1
for src in "$@"; do
    [ -z "$first" ] || set --
    first=
    set -- "$src/" "$@"
done

# Only left behind if a run stops after updating the rootfs but before the initramfs is done
pending=$rootfs.pending
interrupted=
[ ! -f "$pending" ] || interrupted=1
touch "$pending"

changed=$(rsync -aHi "$@" "$rootfs"/ | grep '^[>c<*]' || true)

[ ! -d "$rootfs/root" ] || chmod 750 "$rootfs/root"
[ ! -d "$rootfs/tmp" ] || chmod 1777 "$rootfs/tmp"

manifest=$(cd "$(dirname "$0")" && pwd)/x86_64/ownership.txt

tar_file=$boot/FrostyOS/initramfs.tar
if [ -n "$changed$interrupted" ] || [ ! -f "$tar_file" ] || { [ -f "$manifest" ] && [ "$manifest" -nt "$tar_file" ]; }; then
    entries=$(mktemp); excludes=$(mktemp)
    trap 'rm -f "$entries" "$excludes"' EXIT

    # strip comments and blank lines
    [ -f "$manifest" ] && grep -v '^[[:space:]]*\(#\|$\)' "$manifest" > "$entries" || true
    while read -r path uid gid; do echo "$path"; done < "$entries" > "$excludes"

    rm -f "$tar_file.tmp"

    # pass 1: everything as root, except the listed paths
    (cd "$rootfs" && tar -c --no-auto-compress --hard-dereference --owner=0 --group=0 \
        --anchored --exclude-from="$excludes" -f "$tar_file.tmp" *)

    # pass 2: append each listed path with its own owner
    while read -r path uid gid; do
        (cd "$rootfs" && tar -r --no-auto-compress --hard-dereference \
            --owner="$uid" --group="$gid" -f "$tar_file.tmp" "$path")
    done < "$entries"

    mv "$tar_file.tmp" "$tar_file"
fi
rm -f "$pending"

if [ ! -f "$iso" ] || [ -n "$(find "$boot" -type f -newer "$iso" -print -quit)" ]; then
    rm -f "$iso.tmp"
    xorriso -report_about SORRY -as mkisofs -quiet --efi-boot limine-uefi-cd.bin -efi-boot-part --efi-boot-image --protective-msdos-label "$boot" -o "$iso.tmp"
    mv "$iso.tmp" "$iso"
fi
