#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=out/vm_user_file/apps
mkdir -p "$out"
for fixture in OK SPIN FAULT; do
    clang --target=x86_64-unknown-none-elf -I src "-DDOOR_APP_$fixture" \
        -c apps/file_probe.S -o "$out/$fixture.o"
    objcopy -O binary -j .text "$out/$fixture.o" "$out/$fixture.bin"
    python3 scripts/wrap_test_app.py "$out/$fixture.bin" "$out/$fixture.APP"
done
