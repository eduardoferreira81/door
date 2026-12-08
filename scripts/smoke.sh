#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
firmware="${OVMF_CODE:-/usr/share/OVMF/OVMF_CODE_4M.fd}"
vars_template="${OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}"
variant="${DOOR_CASE:-boot}"
case "$variant" in
  boot) out=out; vector= ;;
  ud) out=out/ud; vector=0000000000000006; error=0000000000000000 ;;
  np) out=out/np; vector=000000000000000b; error=000000000000020a ;;
  *) printf 'Unknown DOOR_CASE: %s\n' "$variant" >&2; exit 2 ;;
esac
iso="${1:-$out/door.iso}"
budget="${DOOR_BOOT_TIMEOUT:-60}"
serial="$out/serial.log"
qemu_log="$out/qemu.log"
mkdir -p "$out"
: > "$serial"
: > "$qemu_log"
rm -f "$out/boot-seconds.txt"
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

has_line() { grep -Fxq "$1" <<< "$log"; }
ready='DOOR_KERNEL_READY after ExitBootServices'
while (( SECONDS < budget )); do
  log="$(tr -d '\r' < "$serial")"
  if grep -Fq DOOR_BOOT_FAILED <<< "$log" || ! kill -0 "$pid" 2>/dev/null; then break; fi
  if has_line 'DOOR_PAGE_POOL_OK 16x4KiB' &&
     has_line 'DOOR_KERNEL_STACK_OK 32KiB' &&
     has_line 'DOOR_IDT_OK breakpoint returned twice' &&
     has_line 'DOOR_TIMER_OK periodic APIC interrupts' &&
     grep -Eq '^DOOR_MEMMAP_OK conventional_pages=[0-9a-f]{16}
    if [[ "$variant" == boot ]]; then
      if grep -q '^DOOR_FATAL ' <<< "$log"; then break; fi
      if has_line "$ready"; then
        printf '%s\n' "$SECONDS" > "$out/boot-seconds.txt"
        printf 'Door iniciou em %s s após assumir o controle do UEFI.\n' "$SECONDS"
        exit 0
      fi
    else
      if has_line "$ready"; then break; fi
      if grep -Eq "^DOOR_FATAL vector=$vector error=$error rip=[[:xdigit:]]{16}$" <<< "$log" &&
         ! grep -q 'rip=0000000000000000$' <<< "$log"; then
        grep '^DOOR_FATAL ' <<< "$log"
        exit 0
      fi
      if grep -q '^DOOR_FATAL ' <<< "$log"; then break; fi
    fi
  fi
  sleep 0.25
done
printf 'O teste do Door não confirmou o resultado esperado (%s).\n' "$variant" >&2
cat "$qemu_log" "$serial" >&2
exit 1
 <<< "$log" &&
     ! has_line 'DOOR_MEMMAP_OK conventional_pages=0000000000000000'; then
    if [[ "$variant" == boot ]]; then
      if grep -q '^DOOR_FATAL ' <<< "$log"; then break; fi
      if has_line "$ready"; then
        printf '%s\n' "$SECONDS" > "$out/boot-seconds.txt"
        printf 'Door iniciou em %s s após assumir o controle do UEFI.\n' "$SECONDS"
        exit 0
      fi
    else
      if has_line "$ready"; then break; fi
      if grep -Eq "^DOOR_FATAL vector=$vector error=0000000000000000 rip=[[:xdigit:]]{16}$" <<< "$log" &&
         ! grep -q 'rip=0000000000000000$' <<< "$log"; then
        grep '^DOOR_FATAL ' <<< "$log"
        exit 0
      fi
    fi
  fi
  sleep 0.25
done
printf 'O teste do Door não confirmou o resultado esperado (%s).\n' "$variant" >&2
cat "$qemu_log" "$serial" >&2
exit 1
