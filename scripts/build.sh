#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
variant="${DOOR_CASE:-boot}"
case "$variant" in
    boot) out=out; fault=() ;;
    vm_user_file) out=out/vm_user_file; fault=(-DDOOR_VM_USER_FILE=1) ;;
    vm_keyboard) out=out/vm_keyboard; fault=(-DDOOR_VM_KEYBOARD=1) ;;
    vm_desktop|vm_desktop_fhd|vm_desktop_lab)
        out=out/"$variant"; fault=(-DDOOR_VM_KEYBOARD=1 -DDOOR_VM_DESKTOP=1)
        if [[ "$variant" == vm_desktop_lab ]]; then fault+=(-DDOOR_VM_USER_FILE=1); fi
        if [[ "$variant" == vm_desktop_fhd ]]; then fault+=(-DDOOR_DESKTOP_FHD=1); fi
        ;;
    ud) out=out/ud; fault=(-DDOOR_FAULT_VECTOR=6) ;;
    np) out=out/np; fault=(-DDOOR_FAULT_VECTOR=11) ;;
    pf) out=out/pf; fault=(-DDOOR_FAULT_VECTOR=14) ;;
    user_read) out=out/user_read; fault=(-DDOOR_USER_TEST=1) ;;
    user_nx) out=out/user_nx; fault=(-DDOOR_USER_TEST=2) ;;
    user_ud) out=out/user_ud; fault=(-DDOOR_USER_TEST=3) ;;
    user_de) out=out/user_de; fault=(-DDOOR_USER_TEST=4) ;;
    *) printf 'Unknown DOOR_CASE: %s\n' "$variant" >&2; exit 2 ;;
esac
mkdir -p "$out/staging"
# Keep the intermediate ESP outside the ISO tree.
rm -f "$out/esp.img" "$out/door.iso"
flags=(--target=x86_64-pc-windows-msvc -std=c11 -O2 -ffreestanding
       -fno-builtin -fno-stack-protector -mno-red-zone -Wall -Wextra -Werror)
clang "${flags[@]}" "${fault[@]}" -c src/boot.c -o "$out/boot.obj"
clang "${flags[@]}" -c src/task_journal.c -o "$out/task_journal.obj"
clang "${flags[@]}" -c src/page_pool.c -o "$out/page_pool.obj"
clang "${flags[@]}" -c src/memory_map.c -o "$out/memory_map.obj"
clang --target=x86_64-pc-windows-msvc "${fault[@]}" -c src/kernel_entry.S -o "$out/kernel_entry.obj"
clang "${flags[@]}" "${fault[@]}" -c src/interrupts.c -o "$out/interrupts.obj"
clang "${flags[@]}" -c src/timer.c -o "$out/timer.obj"
clang "${flags[@]}" "${fault[@]}" -c src/paging.c -o "$out/paging.obj"
clang "${flags[@]}" -c src/segments.c -o "$out/segments.obj"
clang "${flags[@]}" "${fault[@]}" -c src/keyboard.c -o "$out/keyboard.obj"
artwork=()
if [[ "$variant" == vm_desktop* ]]; then artwork=(--desktop); fi
python3 scripts/make_runtime_artwork.py "$out" "${artwork[@]}"
clang --target=x86_64-pc-windows-msvc -c "$out/runtime-artwork.S" -o "$out/runtime-artwork.obj"
clang "${flags[@]}" "${fault[@]}" -c src/framebuffer.c -o "$out/framebuffer.obj"
clang "${flags[@]}" -c src/fat16.c -o "$out/fat16.obj"
clang "${flags[@]}" -c src/pe_info.c -o "$out/pe_info.obj"
clang "${flags[@]}" -c src/user_file.c -o "$out/user_file.obj"
clang "${flags[@]}" "${fault[@]}" -c src/console.c -o "$out/console.obj"
clang "${flags[@]}" -c src/pci.c -o "$out/pci.obj"
clang "${flags[@]}" -c src/virtio_blk.c -o "$out/virtio_blk.obj"
clang "${flags[@]}" -c src/initramfs.c -o "$out/initramfs.obj"
python3 scripts/mkinitramfs.py "$out/initramfs_data.h"
clang "${flags[@]}" -I "$out" -c src/boot_files.c -o "$out/boot_files.obj"
lld-link /subsystem:efi_application /entry:efi_main /nodefaultlib \
  /machine:x64 /out:"$out/BOOTX64.EFI" "$out/boot.obj" "$out/task_journal.obj" "$out/page_pool.obj" "$out/memory_map.obj" "$out/kernel_entry.obj" "$out/interrupts.obj" "$out/timer.obj" "$out/paging.obj" "$out/segments.obj" "$out/console.obj" "$out/initramfs.obj" "$out/boot_files.obj" "$out/pci.obj" "$out/virtio_blk.obj" "$out/fat16.obj" "$out/framebuffer.obj" "$out/runtime-artwork.obj" "$out/keyboard.obj" "$out/user_file.obj" "$out/pe_info.obj"
truncate -s 16M "$out/esp.img"
mkfs.vfat -n DOOR_EFI "$out/esp.img" >/dev/null
mmd -i "$out/esp.img" ::/EFI ::/EFI/BOOT
mcopy -i "$out/esp.img" "$out/BOOTX64.EFI" ::/EFI/BOOT/BOOTX64.EFI
cp "$out/esp.img" "$out/staging/esp.img"
xorriso -as mkisofs -V DOOR_M0 -e esp.img -no-emul-boot \
  -o "$out/door.iso" "$out/staging"
sha256sum "$out/door.iso" | tee "$out/door.iso.sha256"
