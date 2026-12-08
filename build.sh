#!/usr/bin/env bash

set -euo pipefail

# Run from the script directory
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

# Discover source files
shopt -s nullglob
sources=( *.asm *.c)

if (( ${#sources[@]} == 0 )); then
    echo "Error: no source files found." >&2
    exit 1
fi

mkdir -p build

output=build/BOOTX64.EFI

# Remove previous executable
rm -f -- "$output"

objects=()

# Compile source files
for src in "${sources[@]}"; do

    obj="build/${src}.obj"

    case "$src" in

        *.asm)
            echo "[NASM] $src -> $obj"

            nasm -f win64 \
                "$src" \
                -o "$obj"
            ;;

        *.c)
            echo "[CLANG] $src -> $obj"

            clang \
                --target=x86_64-pc-windows-msvc \
                -ffreestanding \
                -fno-stack-protector \
                -Wall -Wextra \
                "${OPT_LEVEL:--O0}" \
                -c "$src" \
                -o "$obj"
            ;;

    esac

    objects+=("$obj")

done

# Link object files
echo "[LINK] $output"

lld-link \
    /machine:x64 \
    /subsystem:efi_application \
    /entry:efi_main \
    /nodefaultlib \
    "/out:$output" \
    "${objects[@]}"

mcopy -o -i fat.img \
    build/BOOTX64.EFI \
    ::/EFI/BOOT/

# Check result
echo "[OK] Build complete."

file "$output"