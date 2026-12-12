#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
firmware="${OVMF_CODE:-/usr/share/OVMF/OVMF_CODE_4M.fd}"
vars_template="${OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}"
variant="${DOOR_CASE:-boot}"
fault_suffix=
recover_user=false
case "$variant" in
  boot) out=out; vector= ;;
  ud) out=out/ud; vector=0000000000000006; error=0000000000000000 ;;
  np) out=out/np; vector=000000000000000b; error=000000000000020a ;;
  pf) out=out/pf; vector=000000000000000e; error=0000000000000000
      fault_suffix=' cr2=ffff800000001000' ;;
  user_read) out=out/user_read; vector=000000000000000e; error=0000000000000005
      fault_suffix=' cr2=ffff800000000000'; recover_user=true ;;
  user_nx) out=out/user_nx; vector=000000000000000e; error=0000000000000015
      fault_suffix=' cr2=00007f8000001ff8'; recover_user=true ;;
  user_ud) out=out/user_ud; vector=0000000000000006; error=0000000000000000
      recover_user=true ;;
  user_de) out=out/user_de; vector=0000000000000000; error=0000000000000000
      recover_user=true ;;
  *) printf 'Unknown DOOR_CASE: %s\n' "$variant" >&2; exit 2 ;;
esac
media="${DOOR_BOOT_MEDIA:-cdrom}"
case "$media" in
  cdrom) boot=(-cdrom "${1:-$out/door.iso}" -boot order=d) ;;
  usb)
    if [[ "$variant" != boot ]]; then
      printf 'O boot USB usa apenas a imagem padrão.\n' >&2
      exit 2
    fi
    image="${1:-$out/door-usb.img}"
    if [[ ! -f "$image" ]]; then
      printf 'Imagem USB não encontrada: %s\n' "$image" >&2
      exit 2
    fi
    boot=(-boot strict=on -device qemu-xhci,id=doorxhci
      -drive "if=none,id=doorusb,format=raw,readonly=on,file=$image"
      -device usb-storage,bus=doorxhci.0,drive=doorusb,removable=on,bootindex=1)
    ;;
  *) printf 'Mídia desconhecida: %s\n' "$media" >&2; exit 2 ;;
esac
out="${DOOR_SMOKE_LOGDIR:-$out}"
memory="${DOOR_VM_MEMORY:-256M}"
if [[ ! "$memory" =~ ^[1-9][0-9]*M$ ]]; then
  printf 'Invalid DOOR_VM_MEMORY: %s\n' "$memory" >&2
  exit 2
fi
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
qemu-system-x86_64 -machine q35,accel=tcg -m "$memory" \
  -drive "if=pflash,format=raw,readonly=on,file=$firmware" \
  -drive "if=pflash,format=raw,file=$vars" "${boot[@]}" \
  -display none -monitor none -nic none -serial "file:$serial" \
  -no-reboot >"$qemu_log" 2>&1 &
pid=$!
cleanup() { kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true; rm -f "$vars"; }
trap cleanup EXIT

has_line() { grep -Fxq "$1" <<< "$log"; }
ready='DOOR_KERNEL_READY after ExitBootServices'
while (( SECONDS < budget )); do
  # Command substitution strips trailing newlines. Append a sentinel so an
  # in-flight serial line cannot be mistaken for a complete diagnostic.
  log="$(tr -d '\r' < "$serial"; printf '.')"
  log="${log%.}"
  if [[ "$log" == *$'\n'* ]]; then log="${log%$'\n'*}"; else log=; fi
  if grep -Fq DOOR_BOOT_FAILED <<< "$log" || ! kill -0 "$pid" 2>/dev/null; then break; fi
  if has_line 'DOOR_PAGE_POOL_OK 16x4KiB' &&
     has_line 'DOOR_CONVENTIONAL_POOL_OK 64x4KiB' &&
     has_line 'DOOR_KERNEL_STACK_OK 32KiB' &&
     has_line 'DOOR_IDT_OK breakpoint returned twice' &&
     has_line 'DOOR_SEGMENTS_OK private GDT and TSS' &&
     has_line 'DOOR_IST_OK 16KiB emergency stack' &&
     has_line 'DOOR_PAGING_OK new CR3 and 4KiB alias' &&
     grep -Eq '^DOOR_PAGING_OWNED frames=[0-9a-f]{16}$' <<< "$log" &&
     ! has_line 'DOOR_PAGING_OWNED frames=0000000000000000' &&
     has_line 'DOOR_TIMER_OK periodic APIC interrupts' &&
     has_line 'DOOR_USER_OK ring3 returned through TSS stack' &&
     has_line 'DOOR_USER_REGS_OK clean GPR x87 SSE' &&
     has_line 'DOOR_SYSCALL_OK version echo unknown' &&
     has_line 'DOOR_SCHEDULER_OK round robin and fault cleanup' &&
     has_line 'DOOR_PREEMPTION_OK timer stopped two spinning tasks' &&
     has_line 'DOOR_MIXED_RUNQUEUE_OK preempted and cooperative tasks' &&
     grep -Eq '^DOOR_MEMMAP_OK conventional_pages=[0-9a-f]{16}$' <<< "$log" &&
     ! has_line 'DOOR_MEMMAP_OK conventional_pages=0000000000000000'; then
    if [[ "$recover_user" == true ]]; then
      if grep -q '^DOOR_FATAL ' <<< "$log"; then break; fi
      if has_line "$ready"; then
        if has_line 'DOOR_USER_RECOVERED second task exited' &&
           grep -Eq "^DOOR_USER_FAULT vector=$vector error=$error rip=00007f800000[0-9a-f]{4}$fault_suffix$" <<< "$log"; then
          grep '^DOOR_USER_FAULT ' <<< "$log"
          printf 'Door recuperou o kernel e iniciou outra tarefa (%s).\n' "$variant"
          exit 0
        fi
        break
      fi
    elif [[ "$variant" == boot ]]; then
      if grep -q '^DOOR_FATAL ' <<< "$log"; then break; fi
      if has_line "$ready"; then
        printf '%s\n' "$SECONDS" > "$out/boot-seconds.txt"
        printf 'Door iniciou em %s s após assumir o controle do UEFI (mídia: %s).\n' "$SECONDS" "$media"
        exit 0
      fi
    else
      if has_line "$ready"; then break; fi
      if grep -Eq "^DOOR_FATAL vector=$vector error=$error rip=[0-9a-f]{16}$fault_suffix$" <<< "$log" &&
         ! grep -Eq 'rip=0000000000000000( |$)' <<< "$log"; then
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
