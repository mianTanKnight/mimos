#!/usr/bin/env bash

set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

args=(
    -machine q35
    -m 512M
    -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd
    -drive if=pflash,format=raw,file=OVMF_VARS_4M.fd
    -device qemu-xhci
    -drive if=none,id=bootdisk,format=raw,file=fat.img
    -device usb-storage,drive=bootdisk,bootindex=1
    -net none

    # Debug Console
    -debugcon file:debug.log
    -global isa-debugcon.iobase=0xe9
)

if [[ "${1:-}" == "debug" ]]; then
    args+=(
        -gdb tcp:127.0.0.1:1234
        -S
    )
fi

exec qemu-system-x86_64 "${args[@]}"