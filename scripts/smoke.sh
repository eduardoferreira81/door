#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
firmware="${OVMF_CODE:-/usr/share/OVMF/OVMF_CODE_4M.fd}"
vars_template="${OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}"
iso="${1:-out/door.iso}"
budget="${DOOR_BOOT_TIMEOUT:-60}"
serial=out/serial.log
qemu_log=out/qemu.log
mkdir -p out
: > "$serial"
: > "$qemu_log"
rm -f out/boot-seconds.txt
vars="$(mktemp)"
trap 'rm -f "$vars"' EXIT
cp "$vars_template" "$vars"
SECONDS=0
qemu-system-x86_64 -machine q35,accel=tcg -m 256M \
  -drive "if=pflash,format=raw,readonly=on,file=$firmware" \
  -drive "if=pflash,format=raw,file=$vars" -cdrom "$iso" -boot order=d \
  -display none -monitor none -nic none -serial "file:$serial" \
  -no-reboot >"$qemu_log" 2>&1 &
pid=$!
cleanup() { kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true; rm -f "$vars"; }
trap cleanup EXIT

while (( SECONDS < budget )); do
  if tr -d '\r' < "$serial" | grep -Fx 'DOOR_KERNEL_READY after ExitBootServices' >/dev/null &&
     tr -d '\r' < "$serial" | grep -Fx 'DOOR_PAGE_POOL_OK 16x4KiB' >/dev/null &&
     tr -d '\r' < "$serial" | grep -Fx 'DOOR_KERNEL_STACK_OK 32KiB' >/dev/null &&
     tr -d '\r' < "$serial" | grep -Fx 'DOOR_IDT_OK breakpoint returned twice' >/dev/null &&
     tr -d '\r' < "$serial" | grep -Fx 'DOOR_TIMER_OK periodic APIC interrupts' >/dev/null; then
    printf '%s\n' "$SECONDS" > out/boot-seconds.txt
    printf 'Door iniciou em %s s após assumir o controle do UEFI.\n' "$SECONDS"
    exit 0
  fi
  if grep -Fq DOOR_BOOT_FAILED "$serial" || ! kill -0 "$pid" 2>/dev/null; then break; fi
  sleep 0.25
done
printf 'Door não confirmou o boot pós-UEFI.\n' >&2
cat "$qemu_log" "$serial" >&2
exit 1
