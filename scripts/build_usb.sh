#!/usr/bin/env bash
# Build only a regular image file. This script never accepts a device path.
set -euo pipefail
cd "$(dirname "$0")/.."
out=out
efi="$out/BOOTX64.EFI"
if [[ ! -f "$efi" ]]; then
  printf 'Compile a imagem padrão antes: bash scripts/build.sh\n' >&2
  exit 2
fi
tmp="$(mktemp -d "$out/usb.XXXXXXXX")"
trap 'rm -rf -- "$tmp"' EXIT
image="$tmp/door-usb.img"
esp="$tmp/esp.fat"
# 1 MiB alignment and a full 64 MiB FAT32 ESP; leave room for the backup GPT.
first=2048
count=$((64 * 1024 * 1024 / 512))
last=$((first + count - 1))
offset=$((first * 512))
truncate -s 66M "$image"
sgdisk --clear --new="1:$first:$last" --typecode=1:ef00 \
  --change-name=1:DOOR_EFI "$image"
sgdisk --verify "$image"
truncate -s 64M "$esp"
mkfs.vfat -F 32 -S 512 -n DOOR_EFI "$esp" >/dev/null
mmd -i "$esp" ::/EFI ::/EFI/BOOT
mcopy -i "$esp" "$efi" ::/EFI/BOOT/BOOTX64.EFI
dd if="$esp" of="$image" bs=1M seek=1 conv=notrunc status=none
# Read via the partition offset in the final image, not just the ESP fixture.
mcopy -i "$image@@$offset" ::/EFI/BOOT/BOOTX64.EFI "$tmp/verify.efi"
cmp "$efi" "$tmp/verify.efi"
mv -fT -- "$image" "$out/door-usb.img"
sha256sum "$out/door-usb.img" | tee "$out/door-usb.img.sha256"
