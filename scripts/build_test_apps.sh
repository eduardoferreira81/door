#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=out/vm_user_file/apps
mkdir -p "$out"
for fixture in OK SPIN FAULT DATA; do
    clang --target=x86_64-unknown-none-elf -I src "-DDOOR_APP_$fixture" \
        -c apps/file_probe.S -o "$out/$fixture.o"
    objcopy -O binary -j .text "$out/$fixture.o" "$out/$fixture.bin"
    if [[ "$fixture" == DATA ]]; then
        python3 scripts/wrap_test_app.py "$out/$fixture.bin" "$out/$fixture.APP" --data
    else
        python3 scripts/wrap_test_app.py "$out/$fixture.bin" "$out/$fixture.APP"
    fi
done

clang --target=x86_64-pc-windows-msvc -I src -c apps/pe_lab.S -o "$out/pe_lab.obj"
# 64 KiB-aligned preferred base; the first section begins at DOOR_USER_TEXT.
# Disable facilities which the lab does not load.
lld-link /machine:x64 /subsystem:console /nodefaultlib /entry:door_pe_entry \
    /base:0x00007F7FFFFF0000 /align:65536 /filealign:512 /fixed /dynamicbase:no \
    /out:"$out/DOORPE.EXE" "$out/pe_lab.obj"
lld-link /machine:x64 /subsystem:console /nodefaultlib /entry:door_pe_entry \
    /base:0x0000000140000000 /align:65536 /filealign:512 /fixed /dynamicbase:no \
    /out:"$out/BADBASE.EXE" "$out/pe_lab.obj"
