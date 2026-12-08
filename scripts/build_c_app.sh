#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=out/vm_user_file/apps
mkdir -p "$out"
cc=(clang --target=x86_64-unknown-none-elf -I src)
"${cc[@]}" -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector \
    -fno-asynchronous-unwind-tables -fno-unwind-tables -fpie -mno-red-zone \
    -c apps/hello.c -o "$out/hello.o"
"${cc[@]}" -c apps/crt0.S -o "$out/crt0.o"
"${cc[@]}" -E -P -x c apps/user.ld.S -o "$out/user.ld"
ld.lld -m elf_x86_64 -T "$out/user.ld" --no-dynamic-linker \
    -o "$out/hello.elf" "$out/crt0.o" "$out/hello.o"
objcopy -O binary -j .text "$out/hello.elf" "$out/hello.text"
objcopy -O binary -j .data "$out/hello.elf" "$out/hello.data"
python3 scripts/wrap_test_app.py "$out/hello.text" "$out/HELLOC.APP" \
    --entry 0 --data-file "$out/hello.data"
