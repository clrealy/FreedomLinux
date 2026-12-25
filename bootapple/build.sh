#!/bin/bash
# Builds the Bad Apple player into overlay/. Only needed after changing badapple.c.   Needs: clang lld python3 console-setup-linux
set -e; cd "$(dirname "$(readlink -f "$0")")"
python3 - >font.h <<'P'
import gzip
f = gzip.open("/usr/share/consolefonts/Uni2-VGA16.psf.gz").read()[4:]
for c in range(32, 127): print("{" + ",".join(map(str, f[c * 16:c * 16 + 16])) + "},")
P
o=$(mktemp -d)
clang --target=x86_64-unknown-windows -Os -Wall -Wno-incompatible-pointer-types-discards-qualifiers -ffreestanding -fshort-wchar -mno-red-zone -mno-stack-arg-probe -c badapple.c -o "$o/b.o"
lld-link /subsystem:efi_application /entry:efi_main /nodefaultlib /Brepro /out:../overlay/usr/lib/freedom/badapple.efi "$o/b.o"
ls -l ../overlay/usr/lib/freedom/badapple.efi
