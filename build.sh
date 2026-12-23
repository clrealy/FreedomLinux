#!/bin/bash
# Builds a Freedom Linux ISO.   sudo ./build.sh free     sudo ./build.sh nonfree     sudo ./build.sh both
# Needs: mmdebstrap squashfs-tools xorriso mtools dosfstools librsvg2-bin debian-archive-keyring  (Debian or Ubuntu)
set -eo pipefail
cd "$(dirname "$(readlink -f "$0")")"; TOP=$PWD VER=1.0 SUITE=trixie MIRROR=${MIRROR:-https://deb.debian.org/debian}
[[ $EUID == 0 ]] || { echo "run it with sudo"; exit 1; }
[[ $1 == both ]] && { "$0" free; exec "$0" nonfree; }
case $1 in free) comp="main" name="Free" ;; nonfree) comp="main contrib non-free non-free-firmware" name="Non-Free" ;; *) echo "free, nonfree or both?"; exit 1 ;; esac
W=$TOP/work/$1 OUT=$TOP/out; mkdir -p "$OUT" "$W"
# a new folder every time, so nothing old ever has to be deleted
B=$(mktemp -d "$W/build.XXXX") R=$B/root I=$B/iso; mkdir -p "$I"/{live,boot/grub/i386-pc,EFI/BOOT}
KEY=/usr/share/keyrings/debian-archive-keyring.gpg
pk=$(grep -hv '^#' packages.txt $([[ $1 == nonfree ]] && echo packages-nonfree.txt) | tr -s ' \n' ',,' | sed 's/,$//')
echo ":: getting Debian $SUITE ($comp)"
mmdebstrap --mode=root --variant=important --architectures=amd64 --keyring="$KEY" --aptopt='Acquire::Retries "5"' --include="$pk" \
  --essential-hook='echo "locales locales/default_environment_locale select en_US.UTF-8" | chroot "$1" debconf-set-selections; echo "locales locales/locales_to_be_generated multiselect en_US.UTF-8 UTF-8" | chroot "$1" debconf-set-selections' \
  "$SUITE" "$R" "deb $MIRROR $SUITE $comp" "deb $MIRROR $SUITE-updates $comp" "deb https://security.debian.org/debian-security $SUITE-security $comp" >"$W/debian.log" 2>&1 || { tail -20 "$W/debian.log"; exit 1; }

echo ":: making it Freedom"
S=$R/usr/share
mkdir -p "$S/wallpapers/Freedom/contents/images" "$S/icons/hicolor/scalable/apps" "$S/pixmaps"
rsvg-convert -w 2560 art/wallpaper.svg -o "$S/wallpapers/Freedom/contents/images/2560x1600.png"
rsvg-convert -w 1024 art/wallpaper.svg -o "$S/wallpapers/Freedom/contents/images/grub.png"
rsvg-convert -w 512 art/logo.svg -o "$S/pixmaps/freedom-logo.png"; cp art/logo.svg "$S/icons/hicolor/scalable/apps/freedom-logo.svg"
cp -r --no-preserve=ownership overlay/. "$R/"; install -m755 installer/freedom-install installer/freedom-installer "$R/usr/lib/freedom/"
sed -i "s/Freedom Linux 1.0\"/Freedom Linux $VER ($name)\"/" "$R/usr/lib/freedom/os-release"; echo "VARIANT=\"$name\"" >>"$R/usr/lib/freedom/os-release"
[[ ! -f $R/etc/apt/sources.list ]] || mv "$R/etc/apt/sources.list" "$B/"
cat >"$R/etc/apt/sources.list.d/debian.sources" <<S
# Straight from Debian. Freedom has no repo of its own.
Types: deb
URIs: https://deb.debian.org/debian
Suites: $SUITE $SUITE-updates
Components: $comp
Signed-By: $KEY

Types: deb
URIs: https://security.debian.org/debian-security
Suites: $SUITE-security
Components: $comp
Signed-By: $KEY
S
mkdir -p "$R/etc/flatpak/remotes.d"; [[ $1 == free ]] || cp flathub.flatpakrepo "$R/etc/flatpak/remotes.d/"   # Flathub has closed apps, so not on Free
mount --bind /dev "$R/dev"; mount -t proc proc "$R/proc"; trap 'umount "$R/dev" "$R/proc" 2>/dev/null' EXIT
c() { chroot "$R" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin LANG=C.UTF-8 DEBIAN_FRONTEND=noninteractive "$@"; }
# diverted, so a Debian update can't rename the system back
c dpkg-divert --quiet --local --rename --divert /usr/lib/os-release.debian --add /usr/lib/os-release
ln -sf freedom/os-release "$R/usr/lib/os-release"
printf 'Freedom Linux %s \\n \\l\n\n' "$VER" >"$R/etc/issue"
# boot splash: Plymouth's spinner with our eagle
P=$S/plymouth/themes; cp -r "$P/spinner" "$P/freedom"; mv "$P/freedom/spinner.plymouth" "$P/freedom/freedom.plymouth"
rsvg-convert -w 220 art/logo.svg -o "$P/freedom/watermark.png"
sed -i -e 's/^Name=.*/Name=Freedom/' -e 's/^Description=.*/Description=Freedom Linux/' -e 's#^ImageDir=.*#ImageDir=/usr/share/plymouth/themes/freedom#' -e 's/^WatermarkVerticalAlignment=.*/WatermarkVerticalAlignment=.4/' "$P/freedom/freedom.plymouth"
c plymouth-set-default-theme freedom
c systemctl enable freedom-live NetworkManager sddm bluetooth systemd-timesyncd >/dev/null 2>&1; c systemctl set-default graphical.target >/dev/null 2>&1
c gtk-update-icon-cache -qf /usr/share/icons/hicolor 2>/dev/null || true
c update-initramfs -u -k all >"$W/initramfs.log" 2>&1
c dpkg-query -W -f '${Package} ${Version} ${Section}\n' >"$OUT/freedom-$VER-$1-packages.txt"
if [[ $1 == free ]] && c dpkg-query -W -f '${Section} ${Package}\n' | grep -E '^(non-free|contrib)'; then echo "that's not free"; exit 1; fi
c apt-get clean; : >"$R/etc/machine-id"
umount "$R/dev" "$R/proc"; trap - EXIT

echo ":: packing"
cp "$R"/boot/vmlinuz-* "$I/live/vmlinuz"; cp "$R"/boot/initrd.img-* "$I/live/initrd"
mksquashfs "$R" "$I/live/filesystem.squashfs" -comp zstd -Xcompression-level ${ZSTD:-12} -b 1M -noappend -no-progress -quiet -wildcards \
  -e 'var/lib/apt/lists/*' 'tmp/*' 'run/*' 'var/log/*.log' etc/resolv.conf etc/hostname var/lib/dbus/machine-id
cp "$S/wallpapers/Freedom/contents/images/grub.png" "$I/boot/grub/bg.png"; cp "$S/grub/unicode.pf2" "$I/boot/grub/"
cat >"$I/boot/grub/grub.cfg" <<G
set default=0
set timeout=8
insmod all_video
insmod gfxterm
insmod png
loadfont /boot/grub/unicode.pf2
set gfxmode=auto
terminal_output gfxterm
background_image /boot/grub/bg.png
set color_normal=white/black
set color_highlight=black/light-gray
set L="boot=live components username=freedom hostname=freedom user-fullname=Freedom locales=en_US.UTF-8"
menuentry "Try or install Freedom Linux $VER ($name)" { linux /live/vmlinuz \$L quiet splash; initrd /live/initrd; }
menuentry "Same, but safe graphics" { linux /live/vmlinuz \$L nomodeset; initrd /live/initrd; }
if [ "\$grub_platform" = efi ]; then menuentry "BIOS settings" { fwsetup; }; fi
G
# UEFI: Microsoft-signed shim, then Debian's signed GRUB for discs. So Secure Boot can stay on
E=$B/efi.img; truncate -s 12M "$E"; mkfs.fat -n FREEDOM_EFI "$E" >/dev/null; mmd -i "$E" ::EFI ::EFI/BOOT ::EFI/debian ::boot ::boot/grub
cp "$R/usr/lib/shim/shimx64.efi.signed" "$I/EFI/BOOT/BOOTX64.EFI"; cp "$R/usr/lib/shim/mmx64.efi.signed" "$I/EFI/BOOT/mmx64.efi"; cp "$R/usr/lib/grub/x86_64-efi-signed/gcdx64.efi.signed" "$I/EFI/BOOT/grubx64.efi"
mcopy -i "$E" "$I"/EFI/BOOT/* ::EFI/BOOT/
printf 'search --file --set=root /live/filesystem.squashfs\nset prefix=($root)/boot/grub\nconfigfile /boot/grub/grub.cfg\n' >"$B/efi.cfg"; mcopy -i "$E" "$B/efi.cfg" ::EFI/debian/grub.cfg; mcopy -i "$E" "$B/efi.cfg" ::boot/grub/grub.cfg
cp "$E" "$I/boot/grub/efi.img"
# old BIOS
G=$R/usr/lib/grub/i386-pc; cp "$G"/*.mod "$G"/*.lst "$I/boot/grub/i386-pc/"
c grub-mkimage -O i386-pc-eltorito -p /boot/grub -o /tmp/el.img biosdisk iso9660 part_gpt part_msdos fat normal search configfile; mv "$R/tmp/el.img" "$I/boot/grub/eltorito.img"
iso=$OUT/freedom-$VER-$1-amd64.iso
xorriso -as mkisofs -quiet -iso-level 3 -r -J -joliet-long -V "FREEDOM" -o "$B/out.iso" --grub2-mbr "$G/boot_hybrid.img" -partition_offset 16 --mbr-force-bootable -append_partition 2 0xef "$E" -appended_part_as_gpt \
  -c /boot/grub/boot.cat -b /boot/grub/eltorito.img -no-emul-boot -boot-load-size 4 -boot-info-table --grub2-boot-info -eltorito-alt-boot -e '--interval:appended_partition_2:::' -no-emul-boot "$I" >"$W/xorriso.log" 2>&1 || { tail "$W/xorriso.log"; exit 1; }
mv "$B/out.iso" "$iso"
( cd "$OUT" && sha256sum "${iso##*/}" >"${iso##*/}.sha256" ); ls -lh "$iso"; echo "(the build folder is $B, delete it when you're done)"
