#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
firmware="${OVMF_CODE:-/usr/share/OVMF/OVMF_CODE_4M.fd}"
vars_template="${OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}"
iso="${1:-out/door.iso}"
vars="$(mktemp)"
trap 'rm -f "$vars"' EXIT
cp "$vars_template" "$vars"
qemu-system-x86_64 -machine q35,accel=tcg -m 256M \
  -drive "if=pflash,format=raw,readonly=on,file=$firmware" \
  -drive "if=pflash,format=raw,file=$vars" -cdrom "$iso" -boot order=d \
  -display none -monitor none -nic none -serial stdio -no-reboot
